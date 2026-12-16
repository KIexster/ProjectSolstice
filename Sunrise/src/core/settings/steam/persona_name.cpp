#include "persona_name.h"

#include <cstddef>

namespace sunrise::core::settings::steam {
namespace {

/** First code point after the C0 controls. */
constexpr char32_t kFirstPrintable = 0x20;
/** DEL, then the C1 controls up to 0x9F. */
constexpr char32_t kFirstControlAfterAscii = 0x7F;
constexpr char32_t kLastC1Control = 0x9F;
constexpr char32_t kFirstSurrogate = 0xD800;
constexpr char32_t kFirstLowSurrogate = 0xDC00;
constexpr char32_t kLastSurrogate = 0xDFFF;
constexpr char32_t kLastCodePoint = 0x10FFFF;
/** A JSON Unicode escape carries 4 hex digits. */
constexpr std::size_t kEscapeDigits = 4;

[[nodiscard]] bool hex_digit(char digit, char32_t& value) noexcept {
    if (digit >= '0' && digit <= '9') {
        value = static_cast<char32_t>(digit - '0');
    } else if (digit >= 'A' && digit <= 'F') {
        value = static_cast<char32_t>(digit - 'A' + 10);
    } else if (digit >= 'a' && digit <= 'f') {
        value = static_cast<char32_t>(digit - 'a' + 10);
    } else {
        return false;
    }
    return true;
}

/** Reads the 4 hex digits of one `\u` escape. */
[[nodiscard]] bool escape_unit(std::string_view encoded, std::size_t& position, char32_t& unit) noexcept {
    if (encoded.size() - position < kEscapeDigits) {
        return false;
    }
    unit = 0;
    for (std::size_t index = 0; index < kEscapeDigits; ++index) {
        char32_t digit = 0;
        if (!hex_digit(encoded[position + index], digit)) {
            return false;
        }
        unit = (unit << 4U) | digit;
    }
    position += kEscapeDigits;
    return true;
}

/** Reads one escape after its backslash. A high surrogate must be followed by an escaped low one. */
[[nodiscard]] bool read_escape(std::string_view encoded, std::size_t& position, char32_t& output) noexcept {
    if (position >= encoded.size()) {
        return false;
    }
    switch (encoded[position++]) {
    case '"':
        output = U'"';
        return true;
    case '\\':
        output = U'\\';
        return true;
    case '/':
        output = U'/';
        return true;
    case 'u':
        break;
    default:
        // \b \f \n \r \t are controls, which a name may not hold.
        return false;
    }
    char32_t unit = 0;
    if (!escape_unit(encoded, position, unit)) {
        return false;
    }
    if (unit < kFirstSurrogate || unit > kLastSurrogate) {
        output = unit;
        return true;
    }
    if (unit >= kFirstLowSurrogate || encoded.size() - position < 2 || encoded[position] != '\\'
        || encoded[position + 1] != 'u') {
        return false;
    }
    position += 2;
    char32_t low = 0;
    if (!escape_unit(encoded, position, low) || low < kFirstLowSurrogate || low > kLastSurrogate) {
        return false;
    }
    output = 0x10000 + ((unit - kFirstSurrogate) << 10U) + (low - kFirstLowSurrogate);
    return true;
}

/** Reads one raw UTF-8 sequence, refusing overlong forms, surrogates and values past U+10FFFF. */
[[nodiscard]] bool read_utf8(std::string_view encoded, std::size_t& position, char32_t& output) noexcept {
    const auto lead = static_cast<unsigned char>(encoded[position++]);
    std::size_t trailing = 0;
    char32_t minimum = 0;
    if (lead < 0x80U) {
        output = lead;
        return true;
    }
    if ((lead & 0xE0U) == 0xC0U) {
        trailing = 1;
        minimum = 0x80;
        output = lead & 0x1FU;
    } else if ((lead & 0xF0U) == 0xE0U) {
        trailing = 2;
        minimum = 0x800;
        output = lead & 0x0FU;
    } else if ((lead & 0xF8U) == 0xF0U) {
        trailing = 3;
        minimum = 0x10000;
        output = lead & 0x07U;
    } else {
        return false;
    }
    if (encoded.size() - position < trailing) {
        return false;
    }
    for (std::size_t index = 0; index < trailing; ++index) {
        const auto next = static_cast<unsigned char>(encoded[position++]);
        if ((next & 0xC0U) != 0x80U) {
            return false;
        }
        output = (output << 6U) | (next & 0x3FU);
    }
    return output >= minimum && (output < kFirstSurrogate || output > kLastSurrogate);
}

/** Appends one code point as UTF-8, leaving room for the trailing null. */
[[nodiscard]] bool append_utf8(char32_t value,
                               std::array<char, kPersonaNameCapacity>& output,
                               std::size_t& length) noexcept {
    std::array<unsigned char, 4> bytes{};
    std::size_t count = 0;
    if (value < 0x80) {
        bytes[count++] = static_cast<unsigned char>(value);
    } else if (value < 0x800) {
        bytes[count++] = static_cast<unsigned char>(0xC0U | (value >> 6U));
        bytes[count++] = static_cast<unsigned char>(0x80U | (value & 0x3FU));
    } else if (value < 0x10000) {
        bytes[count++] = static_cast<unsigned char>(0xE0U | (value >> 12U));
        bytes[count++] = static_cast<unsigned char>(0x80U | ((value >> 6U) & 0x3FU));
        bytes[count++] = static_cast<unsigned char>(0x80U | (value & 0x3FU));
    } else {
        bytes[count++] = static_cast<unsigned char>(0xF0U | (value >> 18U));
        bytes[count++] = static_cast<unsigned char>(0x80U | ((value >> 12U) & 0x3FU));
        bytes[count++] = static_cast<unsigned char>(0x80U | ((value >> 6U) & 0x3FU));
        bytes[count++] = static_cast<unsigned char>(0x80U | (value & 0x3FU));
    }
    if (length + count > kMaximumPersonaNameBytes) {
        return false;
    }
    for (std::size_t index = 0; index < count; ++index) {
        output[length++] = static_cast<char>(bytes[index]);
    }
    return true;
}

} // namespace

bool decode_persona_name(std::string_view encoded,
                         std::array<char, kPersonaNameCapacity>& output) noexcept {
    std::array<char, kPersonaNameCapacity> candidate{};
    std::size_t length = 0;
    for (std::size_t position = 0; position < encoded.size();) {
        char32_t value = 0;
        if (encoded[position] == '\\') {
            ++position;
            if (!read_escape(encoded, position, value)) {
                return false;
            }
        } else if (!read_utf8(encoded, position, value)) {
            return false;
        }
        const bool control = value < kFirstPrintable
                             || (value >= kFirstControlAfterAscii && value <= kLastC1Control);
        if (control || value > kLastCodePoint || !append_utf8(value, candidate, length)) {
            return false;
        }
    }
    if (length == 0) {
        return false;
    }
    output = candidate;
    return true;
}

} // namespace sunrise::core::settings::steam
