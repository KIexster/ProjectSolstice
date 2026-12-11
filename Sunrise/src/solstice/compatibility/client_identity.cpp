#include "client_identity.h"

#include <cstring>

namespace solstice::compatibility {
namespace {

constexpr std::uint16_t kDosMagic = 0x5A4D;          // "MZ"
constexpr std::uint32_t kPeSignature = 0x00004550;   // "PE\0\0"
constexpr std::uint16_t kPe32PlusMagic = 0x020B;
constexpr std::uint64_t kDosLfanewOffset = 0x3C;
constexpr std::uint64_t kFileHeaderSize = 20;
constexpr std::uint64_t kTimestampOffset = 4 + 4;    // signature, machine + section count
constexpr std::uint64_t kSizeOfImageOffset = 56;     // inside IMAGE_OPTIONAL_HEADER64

template <typename T>
[[nodiscard]] bool read(const unsigned char* base, std::uint64_t size, std::uint64_t offset,
                        T& value) noexcept {
    if (offset > size || size - offset < sizeof(T)) {
        return false;
    }
    std::memcpy(&value, base + offset, sizeof(T));
    return true;
}

} // namespace

std::string_view verdict_name(Verdict verdict) noexcept {
    switch (verdict) {
    case Verdict::supported: return "supported";
    case Verdict::unsupportedBuild: return "unsupported_build";
    case Verdict::unreadable: return "unreadable";
    }
    return "unknown";
}

Verdict classify(const ClientIdentity& identity) noexcept {
    if (!identity.readable) {
        return Verdict::unreadable;
    }
    return identity.timestamp == kSupportedTimestamp && identity.imageSize == kSupportedImageSize
               ? Verdict::supported
               : Verdict::unsupportedBuild;
}

ClientIdentity read_image(const void* image, std::uint64_t size) noexcept {
    ClientIdentity identity{};
    if (image == nullptr) {
        return identity;
    }
    const auto* base = static_cast<const unsigned char*>(image);
    std::uint16_t dosMagic = 0;
    std::uint32_t peOffset = 0;
    std::uint32_t signature = 0;
    std::uint16_t optionalMagic = 0;
    if (!read(base, size, 0, dosMagic) || dosMagic != kDosMagic
        || !read(base, size, kDosLfanewOffset, peOffset)
        || !read(base, size, peOffset, signature) || signature != kPeSignature
        || !read(base, size, peOffset + kTimestampOffset, identity.timestamp)
        || !read(base, size, peOffset + 4 + kFileHeaderSize, optionalMagic)
        || optionalMagic != kPe32PlusMagic
        || !read(base, size, peOffset + 4 + kFileHeaderSize + kSizeOfImageOffset,
                 identity.imageSize)) {
        return ClientIdentity{};
    }
    identity.readable = true;
    return identity;
}

} // namespace solstice::compatibility
