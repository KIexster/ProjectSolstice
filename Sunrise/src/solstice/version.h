#pragma once

#include "solstice_revision.h"

#define SOLSTICE_MAJOR 0
#define SOLSTICE_MINOR 2
#define SOLSTICE_PATCH 8
#define SOLSTICE_STR_IMPL(x) #x
#define SOLSTICE_STR(x) SOLSTICE_STR_IMPL(x)
#define SOLSTICE_VERSION SOLSTICE_STR(SOLSTICE_MAJOR) "." SOLSTICE_STR(SOLSTICE_MINOR) "." SOLSTICE_STR(SOLSTICE_PATCH) "-" SOLSTICE_REVISION

#ifndef RC_INVOKED
#include <cstdint>
#include <string_view>

/** Project Solstice identity. Sunrise's own version macros stay untouched so its tools keep working. */
namespace solstice {

inline constexpr std::string_view kProductName = "Project Solstice";
inline constexpr std::string_view kVersion = SOLSTICE_VERSION;
inline constexpr std::uint32_t kVersionMajor = SOLSTICE_MAJOR;
inline constexpr std::uint32_t kVersionMinor = SOLSTICE_MINOR;
inline constexpr std::uint32_t kVersionPatch = SOLSTICE_PATCH;

/** Upstream base this build integrates (ADR-002). */
inline constexpr std::string_view kSunriseBase = "ec2df8bd (0.6.0)";

} // namespace solstice
#endif
