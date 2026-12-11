#pragma once

#include <cstdint>
#include <string_view>

/**
 * Central client compatibility check (spec §9). Every module asks here instead of running its own
 * test. The supported client is identified by its PE header, the same identity Sunrise pins in
 * `state/build_data/items/catalysts/exotic_catalyst_generated.cpp`.
 */
namespace solstice::compatibility {

inline constexpr std::string_view kSupportedBuild = "86657.20.08.23.1800.d2_rc";
/** IMAGE_FILE_HEADER::TimeDateStamp of the supported destiny2.exe (checked on the installed file). */
inline constexpr std::uint32_t kSupportedTimestamp = 0x5F43138BU;
/** IMAGE_OPTIONAL_HEADER64::SizeOfImage of the supported destiny2.exe. */
inline constexpr std::uint32_t kSupportedImageSize = 0x08A5EA00U;

struct ClientIdentity {
    bool readable{false};
    std::uint32_t timestamp{};
    std::uint32_t imageSize{};
};

enum class Verdict : unsigned char {
    supported,
    unsupportedBuild,
    unreadable,
};

[[nodiscard]] std::string_view verdict_name(Verdict verdict) noexcept;

/** Pure decision, unit tested. */
[[nodiscard]] Verdict classify(const ClientIdentity& identity) noexcept;

/**
 * Reads the identity of a mapped PE image.
 * @param image Base address of the image (for the host, `GetModuleHandleW(nullptr)`).
 * @param size Readable bytes from `image`; the headers must lie inside them.
 */
[[nodiscard]] ClientIdentity read_image(const void* image, std::uint64_t size) noexcept;

} // namespace solstice::compatibility
