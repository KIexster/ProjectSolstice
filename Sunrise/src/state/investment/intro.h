#pragma once

#include "../account/account_state.h"

namespace sunrise::state {

// Only the family-zero banner may use this temporary character.
[[nodiscard]] AccountState banner_account_snapshot() noexcept;

namespace investment::store {

// Only a successful query with no row means a veteran or a completed introduction.
enum class IntroStage : int { unavailable = -1, none = 0, newLight = 1, tower = 2, homecoming = 3 };
[[nodiscard]] bool begin_intro(std::uint64_t character, std::size_t slot) noexcept;
[[nodiscard]] bool clear_intro(std::uint64_t character) noexcept;
[[nodiscard]] IntroStage intro_stage(std::uint64_t character) noexcept;
[[nodiscard]] bool advance_intro(std::uint64_t character, IntroStage stage) noexcept;

} // namespace investment::store
} // namespace sunrise::state
