// Project Rising: ported from Project Dawn (github.com/isinternets/Dawn, GPL-3.0), commit f58981c.
#pragma once

#include <cstdint>

namespace sunrise::client::hooks::camera {

[[nodiscard]] bool install() noexcept;
void quiesce() noexcept;
[[nodiscard]] bool uninstall() noexcept;
[[nodiscard]] bool is_installed() noexcept;
/** Called once per local camera frame by the existing teleport camera hook. */
void poll_toggle(std::uint32_t playerIndex) noexcept;

} // namespace sunrise::client::hooks::camera
