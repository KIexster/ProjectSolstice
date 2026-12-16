#include "player_name.h"

#include <regex>
#include <vector>

#include "game_language.h"
#include "interface_language.h"

namespace solstice::launcher {
namespace {

/** Reads one UTF-8 character. @return False for a byte that does not start a valid, shortest-form sequence. */
[[nodiscard]] bool next_code_point(std::string_view text, std::size_t& position, char32_t& output) {
    const auto lead = static_cast<unsigned char>(text[position++]);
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
    if (text.size() - position < trailing) {
        position = text.size();
        return false;
    }
    for (std::size_t index = 0; index < trailing; ++index) {
        const auto next = static_cast<unsigned char>(text[position]);
        if ((next & 0xC0U) != 0x80U) {
            return false;  // Leave the stray byte to be read again as a lead.
        }
        ++position;
        output = (output << 6U) | (next & 0x3FU);
    }
    return output >= minimum && output <= 0x10FFFF && (output < 0xD800 || output > 0xDFFF);
}

void append_utf8(char32_t value, std::string& output) {
    if (value < 0x80) {
        output += static_cast<char>(value);
    } else if (value < 0x800) {
        output += static_cast<char>(0xC0U | (value >> 6U));
        output += static_cast<char>(0x80U | (value & 0x3FU));
    } else if (value < 0x10000) {
        output += static_cast<char>(0xE0U | (value >> 12U));
        output += static_cast<char>(0x80U | ((value >> 6U) & 0x3FU));
        output += static_cast<char>(0x80U | (value & 0x3FU));
    } else {
        output += static_cast<char>(0xF0U | (value >> 18U));
        output += static_cast<char>(0x80U | ((value >> 12U) & 0x3FU));
        output += static_cast<char>(0x80U | ((value >> 6U) & 0x3FU));
        output += static_cast<char>(0x80U | (value & 0x3FU));
    }
}

[[nodiscard]] bool is_control(char32_t value) noexcept {
    return value < 0x20 || (value >= 0x7F && value <= 0x9F);
}

/** Zero-width characters, text-direction marks and the byte order mark: they hide or reorder the name. */
[[nodiscard]] bool is_invisible(char32_t value) noexcept {
    return value == 0x00AD || value == 0x034F || value == 0x061C || value == 0x180E || (value >= 0x200B && value <= 0x200F)
           || (value >= 0x202A && value <= 0x202E) || (value >= 0x2060 && value <= 0x206F) || value == 0xFEFF
           || (value >= 0xFE00 && value <= 0xFE0F) || (value >= 0xFFF0 && value <= 0xFFFB)
           || (value >= 0xE0000 && value <= 0xE0FFF);
}

[[nodiscard]] bool is_space(char32_t value) noexcept {
    return value == U' ' || value == 0x00A0 || value == 0x1680 || (value >= 0x2000 && value <= 0x200A) || value == 0x2028
           || value == 0x2029 || value == 0x202F || value == 0x205F || value == 0x3000;
}

/** ASCII spelling of the Latin-1 letters U+00C0 to U+00FF; empty for × and ÷. */
constexpr const char* kLatin1Folding[64] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O", "O", "O", "",  "O", "U", "U", "U", "U", "Y", "TH", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "",  "o", "u", "u", "u", "u", "y", "th", "y",
};

/** Latin Extended-A letters most names use; anything else in that block is dropped. */
[[nodiscard]] const char* fold_extended(char32_t value) noexcept {
    switch (value) {
    case 0x0141: return "L";
    case 0x0142: return "l";
    case 0x0152: return "OE";
    case 0x0153: return "oe";
    case 0x0131: return "i";
    case 0x0110: return "D";
    case 0x0111: return "d";
    default: break;
    }
    if (value < 0x0100 || value > 0x017F) {
        return "";
    }
    // The block pairs an upper-case letter with its lower case; spell each pair by its base letter.
    static constexpr struct { char32_t first, last; char upper; } kRanges[] = {
        {0x0100, 0x0105, 'A'}, {0x0106, 0x010D, 'C'}, {0x010E, 0x010F, 'D'}, {0x0112, 0x011B, 'E'},
        {0x011C, 0x0123, 'G'}, {0x0124, 0x0127, 'H'}, {0x0128, 0x0130, 'I'}, {0x0134, 0x0135, 'J'},
        {0x0136, 0x0137, 'K'}, {0x0139, 0x0140, 'L'}, {0x0143, 0x0148, 'N'}, {0x014C, 0x0151, 'O'},
        {0x0154, 0x0159, 'R'}, {0x015A, 0x0161, 'S'}, {0x0162, 0x0167, 'T'}, {0x0168, 0x0173, 'U'},
        {0x0174, 0x0175, 'W'}, {0x0176, 0x0178, 'Y'}, {0x0179, 0x017E, 'Z'},
    };
    static constexpr const char* kUpper[] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                                             "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
    static constexpr const char* kLower[] = {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
                                             "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z"};
    for (const auto& range : kRanges) {
        if (value >= range.first && value <= range.last) {
            const auto letter = static_cast<std::size_t>(range.upper - 'A');
            // Upper case sits on the even code point of each pair, except where the pairs start on an odd one.
            const bool oddStart = (range.first & 1U) != 0;
            const bool upper = ((value & 1U) == 0) != oddStart;
            if (value == 0x0178) {
                return "Y";
            }
            return upper ? kUpper[letter] : kLower[letter];
        }
    }
    return "";
}

[[nodiscard]] std::string json_escape(std::string_view text) {
    std::string output;
    output.reserve(text.size());
    for (const char value : text) {
        if (value == '"' || value == '\\') {
            output += '\\';
        }
        output += value;
    }
    return output;
}

/** Finds a string value under "steam", by key, from the "steam" key on. */
[[nodiscard]] bool find_value(const std::string& text, const char* key, std::size_t& start, std::size_t& end,
                              std::size_t& keyStart) {
    const std::size_t steam = text.find("\"steam\"");
    if (steam == std::string::npos) {
        return false;
    }
    const std::regex pattern(std::string("\"") + key + R"re("\s*:\s*"((?:[^"\\]|\\.)*)")re");
    std::smatch match;
    if (!std::regex_search(text.begin() + static_cast<std::ptrdiff_t>(steam), text.end(), match, pattern)) {
        return false;
    }
    keyStart = steam + static_cast<std::size_t>(match.position(0));
    start = steam + static_cast<std::size_t>(match.position(1));
    end = start + static_cast<std::size_t>(match.length(1));
    return true;
}

} // namespace

std::string clean_player_name(std::string_view utf8) {
    std::vector<char32_t> kept;
    for (std::size_t position = 0; position < utf8.size();) {
        char32_t value = 0;
        if (!next_code_point(utf8, position, value) || is_invisible(value)) {
            continue;
        }
        if (is_space(value) || value == U'\t') {
            value = U' ';
        } else if (is_control(value)) {
            continue;
        }
        if (value == U' ' && (kept.empty() || kept.back() == U' ')) {
            continue;
        }
        kept.push_back(value);
    }
    while (!kept.empty() && kept.back() == U' ') {
        kept.pop_back();
    }
    std::string output;
    std::size_t characters = 0;
    for (const char32_t value : kept) {
        std::string next;
        append_utf8(value, next);
        if (characters == kMaximumPlayerNameCharacters || output.size() + next.size() > kMaximumPlayerNameBytes) {
            break;
        }
        output += next;
        ++characters;
    }
    while (!output.empty() && output.back() == ' ') {
        output.pop_back();
    }
    return output;
}

std::string ascii_player_name(std::string_view cleaned) {
    std::string folded;
    for (std::size_t position = 0; position < cleaned.size();) {
        char32_t value = 0;
        if (!next_code_point(cleaned, position, value)) {
            continue;
        }
        if (value >= 0x20 && value <= 0x7E) {
            folded += static_cast<char>(value);
        } else if (value >= 0xC0 && value <= 0xFF) {
            folded += kLatin1Folding[value - 0xC0];
        } else {
            folded += fold_extended(value);
        }
    }
    std::string output = clean_player_name(folded);
    return output.empty() ? std::string(kDefaultPlayerName) : output;
}

std::string game_player_name(std::string_view steamName, bool useCustom, std::string_view customName) {
    if (useCustom) {
        if (std::string custom = clean_player_name(customName); !custom.empty()) {
            return custom;
        }
    }
    std::string steam = clean_player_name(steamName);
    return steam.empty() ? std::string(kDefaultPlayerName) : steam;
}

bool set_player_name_in_settings(std::string& text, const std::string& name) {
    const std::string unicode = json_escape(name);
    const std::string ascii = json_escape(ascii_player_name(name));
    std::size_t start = 0;
    std::size_t end = 0;
    std::size_t keyStart = 0;
    if (!find_value(text, "persona_name", start, end, keyStart)) {
        return false;
    }
    text.replace(start, end - start, ascii);
    if (find_value(text, "persona_name_utf8", start, end, keyStart)) {
        text.replace(start, end - start, unicode);
        return true;
    }
    // First write: add the key on its own line after "persona_name", with the same indentation.
    if (!find_value(text, "persona_name", start, end, keyStart)) {
        return false;
    }
    const std::size_t lineStart = text.rfind('\n', keyStart);
    const std::string indent = lineStart == std::string::npos ? std::string() : text.substr(lineStart + 1, keyStart - lineStart - 1);
    const bool ownLine = indent.find_first_not_of(" \t") == std::string::npos && lineStart != std::string::npos;
    const std::string newline = lineStart != std::string::npos && lineStart > 0 && text[lineStart - 1] == '\r' ? "\r\n" : "\n";
    const std::string separator = ownLine ? "," + newline + indent : ", ";
    text.insert(end + 1, separator + "\"persona_name_utf8\": \"" + unicode + "\"");
    return true;
}

std::string write_game_player_name(const std::filesystem::path& gameRoot, const std::string& name) {
    bool exists = false;
    std::string text = read_settings(gameRoot, exists);
    if (text.empty()) {
        return tr("No se encontraron los ajustes por defecto de Sunrise.", "Sunrise default settings not found.");
    }
    const std::string before = text;
    if (!set_player_name_in_settings(text, name)) {
        return tr("settings.json no tiene \"steam.user.persona_name\"; no lo he tocado.",
                  "Missing steam.user.persona_name in settings.json. No changes made.");
    }
    if (exists && text == before) {
        return {};
    }
    return replace_settings(gameRoot, text);
}

} // namespace solstice::launcher
