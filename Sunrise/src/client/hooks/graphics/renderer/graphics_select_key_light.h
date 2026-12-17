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
 * The stencil of the scene's depth buffer (the one its lighting pass reads). On character creation bit 6 (0x40) is
 * 1 on the figure and 0 on the floor, per pixel, as the game drew them; the far wall has no surface (depth 0). Only
 * while the key light turn is attached. The view stays owned by this module and lives until shutdown.
 * @return The stencil view (X32_TYPELESS_G8X24_UINT: the stencil is in green), or null before the first one.
 */
[[nodiscard]] ID3D11ShaderResourceView* scene_stencil() noexcept;

/**
 * @return True when character creation's dark backdrop was drawn before the interface of the frame being presented
 * (splash_invert::draw_backdrop()), so the presented frame needs no backdrop of its own.
 */
[[nodiscard]] bool backdrop_drawn() noexcept;

/**
 * @return The depth to draw character creation's dark backdrop from, over the finished frame being presented, when
 * its scene reached the back buffer but no interface was drawn over it (the game hides the interface for a few frames
 * as the class turns), so no backdrop was drawn under one; the presented frame is then the scene. Null otherwise.
 * It is the game's depth buffer, also when this frame's lighting pass was not seen. Read it with scene_stencil().
 */
[[nodiscard]] ID3D11ShaderResourceView* bare_creation_depth() noexcept;

/**
 * Removes the upload detours for good, before the graphics hooks are removed.
 * @return True when no detour is left attached. False asks the caller to retry later.
 */
[[nodiscard]] bool shutdown() noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light
