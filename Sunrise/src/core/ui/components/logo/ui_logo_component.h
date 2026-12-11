#pragma once

namespace sunrise::core::ui::components::logo {

/**
 * Draws the current frame of the animated Project Solstice logo at the cursor. The art carries its
 * own gold and cream (tools/branding/make_logo_sheet.py), so it is drawn untinted.
 * @param extent Final framebuffer size of the square logo.
 * @return True when the sheet is uploaded and a frame was drawn. Nothing is drawn otherwise.
 */
[[nodiscard]] bool draw(float extent) noexcept;

} // namespace sunrise::core::ui::components::logo
