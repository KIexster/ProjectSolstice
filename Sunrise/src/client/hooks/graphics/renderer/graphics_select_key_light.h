#pragma once

#include <dxgi.h>

namespace sunrise::client::hooks::graphics::renderer::select_key_light {

/**
 * Turns the character-select key light about the vertical axis by `characterSelect.keyLightYawDegrees` from
 * `solstice.json`. The three D3D11 constant-buffer upload calls (Map, Unmap, UpdateSubresource) of the game's own
 * device are detoured only while character select is open, and released as soon as it closes. Presentation thread,
 * once per frame, before the overlay draws.
 * @param swapChain The swap chain being presented.
 */
void update(IDXGISwapChain* swapChain) noexcept;

/**
 * Removes the upload detours for good, before the graphics hooks are removed.
 * @return True when no detour is left attached. False asks the caller to retry later.
 */
[[nodiscard]] bool shutdown() noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light
