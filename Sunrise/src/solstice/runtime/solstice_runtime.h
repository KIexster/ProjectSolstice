#pragma once

#include "../config/solstice_config.h"

/**
 * Solstice Core boot. Runs inside Sunrise's Core initialization, right after settings and logging,
 * and before any feature that Solstice flags. It is not a second runtime: it owns the Solstice
 * configuration, the client compatibility verdict and the feature flags, and nothing else yet.
 */
namespace solstice::runtime {

/**
 * Loads `Sunrise\solstice.json` (creating it with defaults, or setting an invalid one aside),
 * checks the client and publishes the feature flags.
 * @param module Loaded DLL module.
 * @return False only when the client is not supported and the check is enforced; the user has
 *         then already been shown why.
 */
[[nodiscard]] bool initialize(void* module) noexcept;

void shutdown() noexcept;

/** @return The active flags; the defaults before `initialize`. Safe from any thread after boot. */
[[nodiscard]] const config::Features& features() noexcept;

/** @return The whole active configuration. */
[[nodiscard]] const config::Config& active() noexcept;

} // namespace solstice::runtime
