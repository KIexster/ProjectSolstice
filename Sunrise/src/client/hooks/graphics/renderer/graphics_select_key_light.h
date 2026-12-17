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
 * This frame's character screen just before the game's interface drew over it, copied from the back buffer at the
 * first sprite or text drawn after the scene. Only while the key light turn is attached. Presentation thread. The view stays owned by
 * this module and lives until shutdown.
 * @return The colour view, or null when this frame has no copy.
 */
[[nodiscard]] ID3D11ShaderResourceView* scene_color() noexcept;

/**
 * @return True when character creation's dark backdrop was drawn before the interface of the frame being presented
 * (splash_invert::draw_backdrop()), so the presented frame needs no backdrop of its own.
 */
[[nodiscard]] bool backdrop_drawn() noexcept;

/**
 * @return The depth to draw character creation's dark backdrop from, over the finished frame being presented, when
 * its scene reached the back buffer but no interface was drawn over it (the game hides the interface for a few frames
 * as the class turns), so no backdrop was drawn under one; the presented frame is then the scene. Null otherwise.
 * It may be the last frame's depth, as when the lighting pass is late.
 */
[[nodiscard]] ID3D11ShaderResourceView* bare_creation_depth() noexcept;

/**
 * Removes the upload detours for good, before the graphics hooks are removed.
 * @return True when no detour is left attached. False asks the caller to retry later.
 */
[[nodiscard]] bool shutdown() noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light
