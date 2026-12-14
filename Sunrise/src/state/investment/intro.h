#pragma once

#include "../account/account_state.h"

namespace sunrise::state {

// Only the family-zero banner may use this temporary character.
[[nodiscard]] AccountState banner_account_snapshot() noexcept;

namespace investment::store {

enum class IntroStage : int { none, newLight, tower };
[[nodiscard]] bool begin_intro(std::uint64_t character, std::size_t slot) noexcept;
[[nodiscard]] bool clear_intro(std::uint64_t character) noexcept;
[[nodiscard]] IntroStage intro_stage(std::uint64_t character) noexcept;
[[nodiscard]] bool advance_intro(std::uint64_t character, IntroStage stage) noexcept;

} // namespace investment::store
} // namespace sunrise::state
