#pragma once

#include <string_view>

namespace sunrise::client::hooks::graphics::renderer::select_light {

/**
 * Adds the shaft of light that falls from the top left of character select (the stock dark theme of the user's
 * reference shots, 2026-12-11) to the current Dear ImGui frame's background draw list, while the client is in the
 * character-select state. Presentation thread, inside the active frame, under the renderer lock.
 * @return True when draw data was added.
 */
[[nodiscard]] bool draw() noexcept;

/**
 * Records a world-controller state the client entered: "character:signin" is character select, any other state
 * ends it. Safe from any thread.
 * @param name The state name, e.g. "character:signin".
 */
void note_state(std::string_view name) noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::select_light
