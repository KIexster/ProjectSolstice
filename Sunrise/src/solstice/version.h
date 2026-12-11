#pragma once

#include <cstdint>
#include <string_view>

/** Project Solstice identity. Sunrise's own version macros stay untouched so its tools keep working. */
namespace solstice {

inline constexpr std::string_view kProductName = "Project Solstice";
inline constexpr std::string_view kVersion = "0.1.0-dev";
inline constexpr std::uint32_t kVersionMajor = 0;
inline constexpr std::uint32_t kVersionMinor = 1;
inline constexpr std::uint32_t kVersionPatch = 0;

/** Upstream base this build integrates (ADR-002). */
inline constexpr std::string_view kSunriseBase = "ec2df8bd (0.6.0)";

} // namespace solstice
