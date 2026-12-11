#pragma once

#include <string_view>

namespace sunrise::client::hooks::audio::title_music {

/**
 * Plays the user's own title theme (embedded; composed for Project Solstice)
 * from the BUNGIE logo through the title screen in place of the game's music, fading out when the title screen is
 * left. The Wwise event-post hook logs every distinct event posted during the boot flow and drops the stock boot
 * music, whose post starts the theme. A title_theme.mp3 in
 * bin\x64\Sunrise replaces the embedded theme.
 * @return True when the player thread started.
 */
[[nodiscard]] bool install() noexcept;

/**
 * Records a world-controller state the client entered: "bootflow:start" (the title screen) starts the theme, the
 * next state after it fades it out for good. Safe from any thread.
 * @param name The state name.
 */
void note_state(std::string_view name) noexcept;

} // namespace sunrise::client::hooks::audio::title_music
