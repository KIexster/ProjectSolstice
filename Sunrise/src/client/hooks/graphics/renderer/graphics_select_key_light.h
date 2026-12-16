#pragma once

#include <dxgi.h>

struct ID3D11ShaderResourceView;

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
 * The scene depth of this frame's character screen, copied when the game's lighting pass ran (it reads the depth
 * buffer there, and later passes may reuse it). Only while the key light turn is attached. Presentation thread. The
 * view stays owned by this module and lives until shutdown.
 * @return The depth view (R32_FLOAT, reversed: 0 is the far plane), or null when this frame has no copy.
 */
[[nodiscard]] ID3D11ShaderResourceView* scene_depth() noexcept;

/**
 * Removes the upload detours for good, before the graphics hooks are removed.
 * @return True when no detour is left attached. False asks the caller to retry later.
 */
[[nodiscard]] bool shutdown() noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light
