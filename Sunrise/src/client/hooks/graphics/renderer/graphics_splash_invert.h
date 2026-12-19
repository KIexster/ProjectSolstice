#pragma once

#include <string_view>

struct IDXGISwapChain;
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;
struct D3D11_TEXTURE2D_DESC;

namespace sunrise::client::hooks::graphics::renderer::splash_invert {

/**
 * Adds the boot-screen inversion to the current Dear ImGui frame when a bright boot screen is
 * on the back buffer. Presentation thread, inside the active frame, under the renderer lock.
 * @param swapChain Chosen swap chain, whose back buffer is sampled.
 * @param device Device that owns the back buffer; creates the layer's objects on first use.
 * @param context Immediate context of that device.
 * @return True when draw data was added.
 */
[[nodiscard]] bool
draw(IDXGISwapChain* swapChain, ID3D11Device* device, ID3D11DeviceContext* context) noexcept;

/**
 * Draws character creation's dark backdrop into the bound render target, before the game draws its interface over
 * it (called by select_key_light once the scene passes are done, at the first sprite or text). Saves and restores
 * the state it changes.
 * @param scene The scene as composited, before the interface.
 * @param depth The scene depth.
 * @param stencilView The scene stencil, with the figure bit (select_key_light::scene_stencil()).
 * @param wallDark The room was drawn dark this frame (its light scaled as the game drew it).
 * @return True when it was drawn; false before the first selection frame or without the shader.
 */
[[nodiscard]] bool draw_backdrop(ID3D11DeviceContext* context, ID3D11ShaderResourceView* scene,
                                 ID3D11ShaderResourceView* depth, ID3D11ShaderResourceView* stencilView, unsigned width,
                                 unsigned height, bool wallDark) noexcept;

/**
 * Scales character creation's ambient light on the figure to the dark room's, brighter and warm where the shaft
 * falls (called by select_key_light right after the game's ambient light pass, into its targets). Saves and
 * restores the state it changes.
 * @param targets The ambient pass's render targets; each is multiplied in turn.
 * @param depth The scene depth.
 * @param stencilView The scene stencil, with the figure bit (select_key_light::scene_stencil()).
 * @return True when it was drawn; false before the first selection frame or without the shader.
 */
[[nodiscard]] bool draw_ambient(ID3D11DeviceContext* context, ID3D11RenderTargetView* const* targets,
                                unsigned targetCount, ID3D11ShaderResourceView* depth,
                                ID3D11ShaderResourceView* stencilView, unsigned width, unsigned height) noexcept;

/** Frees the layer's device objects. Presentation thread, before the device is released. */
void release() noexcept;

/** Records that the client entered the title-screen state. Safe from any thread. */
void note_title_screen() noexcept;

/**
 * Records a world-controller state the client entered: "bootflow:start" is the title screen, the
 * sign-in states under it ("bootflow:...") and character select ("character:...") keep the layer
 * armed for the bright loading screen between them, anything else (the world loading) ends it.
 * Safe from any thread.
 * @param name The state name, e.g. "bootflow:start".
 */
void note_state(std::string_view name) noexcept;

/** @return True once the layer has let go of the title screen (armed for the menus, or over). */
[[nodiscard]] bool released() noexcept;

/** @return True when the frame just drawn was a bright screen the layer inverted (not a dim-only touch). */
[[nodiscard]] bool covering() noexcept;

/** @return True when the layer changed the brightness of the frame just drawn (inverted or dimmed it). */
[[nodiscard]] bool acting() noexcept;

/**
 * Reads the layer's texel grid off a back buffer and returns its mean brightness. Presentation
 * thread, under the renderer lock; used by the title filigree's bright-frame guard.
 * @return False when the back buffer cannot be sampled.
 */
[[nodiscard]] bool sample_mean(ID3D11Device* device,
                               ID3D11DeviceContext* context,
                               ID3D11Texture2D* backBuffer,
                               const D3D11_TEXTURE2D_DESC& shape,
                               float& mean) noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::splash_invert
