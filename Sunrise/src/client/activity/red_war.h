#pragma once

#include "../../state/activity/definition.h"
#include "mission_launch.h"

namespace sunrise::client::activity::red_war {

struct Countdown {
    std::uint16_t index{};
    std::uint8_t number{};
    std::uint8_t seconds{};
};

// The HUD reads an immutable copy. Cancellation only affects the current visit to orbit.
[[nodiscard]] Countdown countdown() noexcept;
void poll(bool orbit, bool busy, std::uint64_t now, bool cancel = false) noexcept;
void result(mission_launch::Status status, const state::activity::SessionBinding& binding) noexcept;

} // namespace sunrise::client::activity::red_war
