#include "graphics_select_key_light.h"

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

#include "../../../../core/logging/log.h"
#include "../../../../solstice/runtime/solstice_runtime.h"
#include "../../../hooking/detour.h"
#include "graphics_select_light.h"
#include "graphics_splash_invert.h"
#include "select_key_light_math.h"

namespace sunrise::client::hooks::graphics::renderer::select_key_light {
namespace {

/*
 * The detours exist only while character select is open: update() attaches them on the first frame of character
 * select and removes them on the first frame after it. Outside it the game's uploads run untouched, and a failed
 * attachment only leaves the stock light. They are attached to the game's own immediate context methods, whatever
 * module those live in, so an overlay that wraps them is wrapped in turn rather than refused.
 */

using Map = HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT,
                                        D3D11_MAPPED_SUBRESOURCE*);
using Unmap = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT);
using UpdateSubresource = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, const D3D11_BOX*,
                                                   const void*, UINT, UINT);
using DrawIndexedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
using DrawFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);
using DrawIndexedInstancedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
using DrawInstancedFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);

/** ID3D11DeviceContext vtable slots. */
constexpr std::size_t kMapSlot = 14;
constexpr std::size_t kUnmapSlot = 15;
constexpr std::size_t kUpdateSlot = 48;
constexpr std::size_t kDrawIndexedSlot = 12;
constexpr std::size_t kDrawSlot = 13;
constexpr std::size_t kDrawIndexedInstancedSlot = 20;
constexpr std::size_t kDrawInstancedSlot = 21;
constexpr std::size_t kHookCount = 7;
/** After this many failed attachments the turn stays off for the session. */
constexpr unsigned kMaxAttempts = 3;

/** Serialises attach, detach and shutdown. */
SRWLOCK g_lock{SRWLOCK_INIT};
std::array<hooking::detour::Handle, kHookCount> g_handles{};
/** Calls inside a replacement body; removal waits for zero. */
std::atomic_uint g_calls{};
/** The turn applied by the bodies, published before attachment. */
std::atomic<float> g_cosine{1.0F};
std::atomic<float> g_sine{0.0F};
bool g_closed{};
unsigned g_attempts{};

/** The latest depth matrix of the key light, before its turn, for the lighting pass. */
SRWLOCK g_depthLock{SRWLOCK_INIT};
float g_depth[16]{};
bool g_haveDepth{};

/**
 * The scene depth buffer (32-bit depth and 8-bit stencil) the lighting pass reads, with two views of our own on it:
 * its depth and its stencil. They are read in place, in the frame that wrote them, after the game has unbound it.
 * The game's thread replaces them under the lock; the presentation thread only reads the views.
 */
SRWLOCK g_copyLock{SRWLOCK_INIT};
ID3D11Texture2D* g_depthTexture{};
ID3D11ShaderResourceView* g_depthView{};
ID3D11ShaderResourceView* g_stencilView{};
/** Presented frames, and the frame (plus one) the lighting pass last read the depth buffer in. */
std::atomic_uint g_frame{};
std::atomic_uint g_depthFrame{};
std::atomic_bool g_loggedCopy{};

/**
 * Character creation's floor, told from the figure in the scene's own stencil. On creation every draw that writes
 * the scene's depth also writes bit 6 of its stencil, which no pass of the game writes or tests: 0 for the floor (one
 * quad among the opaque surfaces) and 1 for anything else (the figure's parts, and effects drawn later with depth,
 * such as the Warlock's energy). A pixel's bit is that of the draw that wrote its depth last, so it is exact per
 * pixel; the far wall has no surface and no depth. The backdrop reads it instead of guessing the floor from depth.
 */
constexpr UINT8 kFigureBit = 0x40U;
/** A depth-stencil state of the game's and our copy of it that also writes the figure bit. */
struct Tagged {
    ID3D11DepthStencilState* game{};
    ID3D11DepthStencilState* ours{};
};
constexpr std::size_t kTaggedCount = 32;
std::array<Tagged, kTaggedCount> g_tagged{};
/** frame + 1 of the last frame whose floor was drawn with the bit: the stencil can be read for that frame. */
std::atomic_uint g_floorFrame{};
/** frame + 1 of the last frame whose ambient light was scaled on the figure (once a frame). */
unsigned g_ambientFrame{};
/** Frame (plus one) whose room quads were drawn dark (dim_wall()). Game thread. */
unsigned g_wallFrame{};
/** Frame (plus one) whose room quads are done: an effect other than them was drawn. Game thread. */
unsigned g_wallDone{};
/** Frame (plus one) whose first effect after the room quads was seen (skip_fog()). Game thread. */
unsigned g_fogFrame{};
/** Our copy of the room quads' blend state, with their light scaled, and the game state it copies. */
ID3D11BlendState* g_wallBlend{};
const ID3D11BlendState* g_wallBlendFor{};
std::atomic_bool g_loggedAmbient{};
std::atomic_bool g_loggedWall{};
std::atomic_bool g_loggedCreation{};

/**
 * The game's frame just before its interface draws: the scene composite and the passes after it, copied at the first
 * sprite or text drawn after them; the shields, the class symbol and the text are drawn over it afterwards. Written
 * by the game's thread under g_copyLock, read by the presentation thread.
 */
ID3D11Texture2D* g_scene{};
ID3D11ShaderResourceView* g_sceneView{};
D3D11_TEXTURE2D_DESC g_sceneDesc{};
std::atomic_uint g_sceneFrame{};
/** The swap chain's back buffer, compared by address only (not referenced). */
std::atomic<ID3D11Resource*> g_backBuffer{};
std::atomic_bool g_loggedScene{};

/**
 * Character creation's interface, recoloured as it is drawn. The game draws each piece of it (a sprite or a run of
 * text) with its colour in a 16-byte pixel shader constant buffer (slot 11), mapped and written just before the
 * draw; the shields' plain fields, the text and the class symbol are drawn for a light wall. On the dark backdrop the
 * fields take the Warlock's own charcoal and the text and the symbol turn light, by binding a changed copy of the
 * colour for that one draw. The cursor and anything drawn later blend over the result as the game drew them.
 */
constexpr UINT kColourSlot = 11;
constexpr UINT kColourBytes = 16;
/** What the game last wrote to each of its 16-byte constant buffers on character creation (the game's thread). */
struct Written {
    ID3D11Resource* resource{};
    std::array<float, 4> values{};
};
constexpr std::size_t kWrittenCount = 8;
std::array<Written, kWrittenCount> g_written{};
std::size_t g_writtenNext{};

/** Records what was written to a small constant buffer. */
void note_written(ID3D11Resource* resource, const void* data) noexcept {
    for (Written& entry : g_written) {
        if (entry.resource == resource) {
            std::memcpy(entry.values.data(), data, kColourBytes);
            return;
        }
    }
    Written& entry = g_written[g_writtenNext];
    g_writtenNext = (g_writtenNext + 1U) % kWrittenCount;
    entry.resource = resource;
    std::memcpy(entry.values.data(), data, kColourBytes);
}

/** @return What was last written to this buffer, or null when it was not seen. */
[[nodiscard]] const std::array<float, 4>* written(ID3D11Resource* resource) noexcept {
    for (const Written& entry : g_written) {
        if (entry.resource == resource) {
            return &entry.values;
        }
    }
    return nullptr;
}
/** The changed colour, bound in place of the game's. */
ID3D11Buffer* g_colourCopy{};
/** A Map of a colour buffer, awaiting its Unmap. */
thread_local ID3D11Resource* t_colourResource{};
thread_local void* t_colourData{};
/** The frame (plus one) whose scene composite reached the back buffer. */
std::atomic_uint g_armedFrame{};
/** frame + 1 of the last frame that drew a class shield's tip (an 85x57 sprite): character creation. */
std::atomic_uint g_creationFrame{};
/** The last frame that drew a class shield (g_creationFrame is also set by the intro). */
std::atomic_uint g_shieldFrame{};
/** The last frame that lit creation's right spotlight, and the frame its scene started (see note_creation_spot()). */
std::atomic_uint g_spotFrame{};
std::atomic_uint g_introFrame{};
/** frame + 1 of the last frame whose backdrop was drawn before its interface. */
std::atomic_uint g_backdropFrame{};
/** Set while our own backdrop pass draws, which the draw hooks leave alone. */
thread_local bool t_ownDraw{};

template <typename Object> void release_com(Object*& object) noexcept {
    if (object != nullptr) {
        object->Release();
        object = nullptr;
    }
}

/** Releases the depth views, the scene copy and our state copies. Under g_copyLock. */
void release_copy() noexcept {
    release_com(g_stencilView);
    release_com(g_depthView);
    release_com(g_depthTexture);
    for (Tagged& entry : g_tagged) {
        release_com(entry.game);
        release_com(entry.ours);
    }
    release_com(g_sceneView);
    release_com(g_scene);
    g_sceneDesc = {};
    release_com(g_colourCopy);
    release_com(g_wallBlend);
    g_wallBlendFor = nullptr;
}

/** @return The colour format a view of this back buffer format reads. */
[[nodiscard]] DXGI_FORMAT view_format(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default:
        return format;
    }
}

/** Makes the scene copy for this back buffer shape. Under g_copyLock. @return True when it is ready. */
[[nodiscard]] bool ensure_scene(ID3D11Texture2D* source, const D3D11_TEXTURE2D_DESC& shape) noexcept {
    if (g_scene != nullptr && g_sceneDesc.Width == shape.Width && g_sceneDesc.Height == shape.Height
        && g_sceneDesc.Format == shape.Format) {
        return true;
    }
    release_com(g_sceneView);
    release_com(g_scene);
    g_sceneDesc = {};
    ID3D11Device* device = nullptr;
    source->GetDevice(&device);
    if (device == nullptr) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc = shape;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    bool ready = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &g_scene)) && g_scene != nullptr;
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = 1;
    view.Format = view_format(desc.Format);
    ready = ready && SUCCEEDED(device->CreateShaderResourceView(g_scene, &view, &g_sceneView));
    device->Release();
    if (!ready) {
        release_com(g_sceneView);
        release_com(g_scene);
        return false;
    }
    g_sceneDesc = desc;
    return true;
}

/** Makes our views of this depth buffer. Under g_copyLock. @return True when they are ready. */
[[nodiscard]] bool ensure_views(ID3D11Texture2D* texture) noexcept {
    if (texture == g_depthTexture && g_depthView != nullptr && g_stencilView != nullptr) {
        return true;
    }
    release_com(g_stencilView);
    release_com(g_depthView);
    release_com(g_depthTexture);
    ID3D11Device* device = nullptr;
    texture->GetDevice(&device);
    if (device == nullptr) {
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = 1;
    view.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    bool ready = SUCCEEDED(device->CreateShaderResourceView(texture, &view, &g_depthView));
    view.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
    ready = ready && SUCCEEDED(device->CreateShaderResourceView(texture, &view, &g_stencilView));
    device->Release();
    if (!ready) {
        release_com(g_stencilView);
        release_com(g_depthView);
        return false;
    }
    texture->AddRef();
    g_depthTexture = texture;
    return true;
}

/** @return The scene depth texture (32-bit depth, 8-bit stencil, one sample and level), or null; add-referenced. */
[[nodiscard]] ID3D11Texture2D* depth_texture(ID3D11Resource* resource) noexcept {
    if (resource == nullptr) {
        return nullptr;
    }
    D3D11_RESOURCE_DIMENSION dimension{};
    resource->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        return nullptr;
    }
    auto* texture = static_cast<ID3D11Texture2D*>(resource);
    D3D11_TEXTURE2D_DESC shape{};
    texture->GetDesc(&shape);
    if (shape.Format != DXGI_FORMAT_R32G8X24_TYPELESS || shape.SampleDesc.Count != 1 || shape.MipLevels != 1
        || shape.ArraySize != 1) {
        return nullptr;
    }
    texture->AddRef();
    return texture;
}

/**
 * Finds the depth buffer the lighting pass reads, once per frame, and keeps views of it. Game thread, inside an
 * upload. The light shaders read it from a pixel-shader slot; the slot varies with the light, so all of them are
 * searched.
 */
void capture_depth(ID3D11DeviceContext* context) noexcept {
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    if (g_depthFrame.load(std::memory_order_acquire) == frame + 1U) {
        return;
    }
    constexpr UINT kSlots = 16;
    std::array<ID3D11ShaderResourceView*, kSlots> views{};
    context->PSGetShaderResources(0, kSlots, views.data());
    ID3D11Texture2D* texture = nullptr;
    for (ID3D11ShaderResourceView*& view : views) {
        if (view == nullptr) {
            continue;
        }
        if (texture == nullptr) {
            ID3D11Resource* resource = nullptr;
            view->GetResource(&resource);
            texture = depth_texture(resource);
            if (resource != nullptr) {
                resource->Release();
            }
        }
        view->Release();
    }
    if (texture == nullptr) {
        return;
    }
    if (TryAcquireSRWLockExclusive(&g_copyLock)) {
        D3D11_TEXTURE2D_DESC shape{};
        texture->GetDesc(&shape);
        if (ensure_views(texture)) {
            g_depthFrame.store(frame + 1U, std::memory_order_release);
            if (!g_loggedCopy.exchange(true)) {
                core::log::writef(core::log::Channel::client, core::log::Level::info,
                                  "ev=select_key_light stage=depth width=%u height=%u result=ok", shape.Width,
                                  shape.Height);
            }
        }
        ReleaseSRWLockExclusive(&g_copyLock);
    }
    texture->Release();
}

/** A Map of a candidate buffer, awaiting its Unmap on the same thread. */
struct Pending {
    ID3D11DeviceContext* context{};
    ID3D11Resource* resource{};
    void* data{};
    UINT bytes{};
};
thread_local Pending t_pending{};

std::atomic_bool g_loggedDepth{};
std::atomic_bool g_loggedLighting{};
std::atomic_bool g_loggedIntro{};

template <typename Function> [[nodiscard]] Function original(std::size_t index) noexcept {
    return reinterpret_cast<Function>(g_handles[index].original);
}

/** @return True on character creation: this frame or the one before drew a class shield. */
[[nodiscard]] bool creation() noexcept {
    const unsigned seen = g_creationFrame.load(std::memory_order_acquire);
    return seen != 0 && seen + 1U >= g_frame.load(std::memory_order_acquire) + 1U;
}

/** @return The size of the texture a view shows, or 0 by 0. */
void texture_size(ID3D11ShaderResourceView* view, UINT& width, UINT& height) noexcept {
    width = 0;
    height = 0;
    if (view == nullptr) {
        return;
    }
    ID3D11Resource* resource = nullptr;
    view->GetResource(&resource);
    if (resource == nullptr) {
        return;
    }
    D3D11_RESOURCE_DIMENSION dimension{};
    resource->GetType(&dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        D3D11_TEXTURE2D_DESC desc{};
        static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
        width = desc.Width;
        height = desc.Height;
    }
    resource->Release();
}

/**
 * The dark theme of one piece of character creation's interface, by what the game draws it with: sprites have
 * 16-byte vertices, text 20-byte ones; a shield's field is a 1 by 1 sprite stretched over its body and an 85 by 57
 * sprite for its tip. Coloured pieces (rims, emblems, the prompt's icon), light ones and black shadows are kept.
 * @param colour The game's colour; changed in place.
 * @return True when it changed.
 */
[[nodiscard]] bool dark_colour(std::array<float, 4>& colour, UINT stride, UINT width, UINT height) noexcept {
    const float high = (std::max)({colour[0], colour[1], colour[2]});
    const float low = (std::min)({colour[0], colour[1], colour[2]});
    const float luma = 0.299F * colour[0] + 0.587F * colour[1] + 0.114F * colour[2];
    if (high - low > 0.05F) {
        return false;
    }
    const auto grey = [&colour](float level) noexcept {
        colour[0] = level;
        colour[1] = level;
        colour[2] = level;
    };
    const bool sprite = stride == 16U;
    if (sprite && ((width == 1U && height == 1U) || (width == 85U && height == 57U)) && luma > 0.45F) {
        // The Hunter's grey (0.61) and the white of a shield under the cursor (0.97) take the Warlock's own
        // charcoal (0.23); the shield under the cursor stays a step lighter. The alpha (the fade) is kept.
        grey(0.227F + 0.08F * std::clamp((luma - 0.6F) / 0.37F, 0.0F, 1.0F));
        return true;
    }
    if (luma < 0.1F || luma > 0.45F) {
        return false;
    }
    if (stride == 20U) {
        // Text: the title, the class name and its description.
        colour[0] = 0.80F;
        colour[1] = 0.79F;
        colour[2] = 0.77F;
        return true;
    }
    if (sprite && width >= 200U && height >= 200U) {
        // The class symbol behind the description: a faint grey on the dark wall.
        grey(0.55F);
        colour[3] = (std::min)(1.0F, colour[3] * 1.5F);
        return true;
    }
    return false;
}

/**
 * Before one draw of the interface: notes character creation, and binds a dark-theme copy of the piece's colour.
 * @return The game's colour buffer to put back after the draw (referenced), or null when nothing was bound.
 */
[[nodiscard]] ID3D11Buffer* recolour(ID3D11DeviceContext* context) noexcept {
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    if (t_ownDraw || g_sceneFrame.load(std::memory_order_acquire) != frame + 1U) {
        return nullptr;
    }
    ID3D11ShaderResourceView* view = nullptr;
    context->PSGetShaderResources(0, 1, &view);
    UINT width = 0;
    UINT height = 0;
    texture_size(view, width, height);
    release_com(view);
    if (width == 85U && height == 57U) {
        g_shieldFrame.store(frame + 1U, std::memory_order_release);
        g_creationFrame.store(frame + 1U, std::memory_order_release);
    }
    if (!creation()) {
        return nullptr;
    }
    ID3D11Buffer* source = nullptr;
    context->PSGetConstantBuffers(kColourSlot, 1, &source);
    if (source == nullptr) {
        return nullptr;
    }
    const std::array<float, 4>* seen = written(source);
    std::array<float, 4> colour = seen != nullptr ? *seen : std::array<float, 4>{};
    ID3D11Buffer* vertices = nullptr;
    UINT stride = 0;
    UINT offset = 0;
    context->IAGetVertexBuffers(0, 1, &vertices, &stride, &offset);
    release_com(vertices);
    // Creation's intro fades in under a light grey veil (a 1 by 1 sprite and a 128 by 1 gradient stretched over the
    // screen), before any shield: on the dark room it fades from black instead.
    const bool intro = g_shieldFrame.load(std::memory_order_acquire) < g_introFrame.load(std::memory_order_acquire);
    const bool fade = intro && seen != nullptr && stride == 16U && height == 1U && (width == 1U || width == 128U)
                      && (std::min)({colour[0], colour[1], colour[2]}) > 0.45F;
    if (fade) {
        colour[0] = 0.0F;
        colour[1] = 0.0F;
        colour[2] = 0.0F;
    }
    if (seen == nullptr || (!fade && !dark_colour(colour, stride, width, height))) {
        source->Release();
        return nullptr;
    }
    if (g_colourCopy == nullptr) {
        ID3D11Device* device = nullptr;
        context->GetDevice(&device);
        if (device != nullptr) {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = kColourBytes;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            (void)device->CreateBuffer(&desc, nullptr, &g_colourCopy);
            device->Release();
        }
        if (g_colourCopy == nullptr) {
            source->Release();
            return nullptr;
        }
    }
    context->UpdateSubresource(g_colourCopy, 0, nullptr, colour.data(), 0, 0);
    context->PSSetConstantBuffers(kColourSlot, 1, &g_colourCopy);
    return source;
}

/** After one draw of the interface: puts the game's colour buffer back. */
void restore_colour(ID3D11DeviceContext* context, ID3D11Buffer* source) noexcept {
    if (source != nullptr) {
        context->PSSetConstantBuffers(kColourSlot, 1, &source);
        source->Release();
    }
}

/** @return The size of a constant buffer the turn may apply to, or 0. */
[[nodiscard]] UINT candidate_bytes(ID3D11Resource* resource) noexcept {
    if (resource == nullptr) {
        return 0;
    }
    D3D11_RESOURCE_DIMENSION dimension{};
    resource->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) {
        return 0;
    }
    D3D11_BUFFER_DESC desc{};
    static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
    if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0) {
        return 0;
    }
    return desc.ByteWidth == math::kDepthBytes || desc.ByteWidth == math::kLightingBytes ? desc.ByteWidth : 0;
}

/** @return True for a 16-byte constant buffer the interface's colour may be in. */
[[nodiscard]] bool colour_buffer(ID3D11Resource* resource) noexcept {
    if (resource == nullptr) {
        return false;
    }
    D3D11_RESOURCE_DIMENSION dimension{};
    resource->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) {
        return false;
    }
    D3D11_BUFFER_DESC desc{};
    static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
    return (desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 && desc.ByteWidth == kColourBytes;
}

[[nodiscard]] bool creation_recent() noexcept;
[[nodiscard]] bool customize() noexcept;

/**
 * Character creation's shaft falls from the top left, but the game lights the figure from the right, so its visor and
 * armour shone on the side away from the shaft. Its light rig (the key light and the other spotlights aimed at the
 * figure) is turned by kCreationTurnDegrees about the figure: the vertical axis through the point the key light aims
 * at, at the camera's height. Turned about the world's origin, as on character select, it missed the figure. The
 * angle and the gains were chosen in the game, with the three classes, against the shaft (2026-12-18): the key light
 * comes from the figure's left as seen, and the ambient light is shaded across the figure in graphics_splash_invert.
 */
constexpr float kCreationTurnDegrees = -115.0F;
/**
 * The key light's colour is scaled by this: on the dark room the figure is lit by it alone, without the white room's
 * light and reflections. Floats kKeyColourFirst..kKeyColourLast of its lighting buffer hold its colour, scaled by its
 * intensity (two rows, 80 and a warm 80, 67, 55 on character creation).
 */
constexpr float kCreationKeyGain = 1.85F;
/**
 * The other spotlights of the rig fill the figure's right side, which is to stay dark: their colour is scaled by this.
 * Light the figure gives off (the Warlock's orb) is not theirs and is left alone.
 */
constexpr float kCreationFillGain = 0.18F;
constexpr std::size_t kKeyColourFirst = 56;
constexpr std::size_t kKeyColourLast = 62;
/** Directions of the rig's other spotlights this visit, as the game gives them, to know their depth buffers. */
constexpr std::size_t kRigLights = 8;
/** Two buffers of one light, a frame apart, may differ this much in direction (summed per axis): the rig moves. */
constexpr float kRigMatch = 0.05F;

/** Under g_depthLock. */
struct CreationRig {
    math::Pivot pivot{};
    math::Pivot nextPivot{};
    unsigned depthFrame{};
    bool depthTurned{};
    std::array<float, 3> eye{};
    bool ready{};
    std::array<std::array<float, 3>, kRigLights> lights{};
    std::size_t count{};
    std::size_t next{};
};
CreationRig g_rig{};

/** @return The direction of a light matrix: (m[3], m[7], m[11]). */
[[nodiscard]] std::array<float, 3> light_direction(const float* matrix) noexcept {
    return {matrix[3], matrix[7], matrix[11]};
}

/** @return The index of the rig light within kRigMatch of a direction, or kRigLights. Under g_depthLock. */
[[nodiscard]] std::size_t rig_light(const std::array<float, 3>& direction) noexcept {
    for (std::size_t index = 0; index < g_rig.count; ++index) {
        const std::array<float, 3>& light = g_rig.lights[index];
        if (std::abs(light[0] - direction[0]) + std::abs(light[1] - direction[1]) + std::abs(light[2] - direction[2])
            < kRigMatch) {
            return index;
        }
    }
    return kRigLights;
}

/** Notes a rig light's direction from its lighting buffer. Under g_depthLock. */
void note_rig_light(const std::array<float, 3>& direction) noexcept {
    std::size_t index = rig_light(direction);
    if (index == kRigLights) {
        index = g_rig.count < kRigLights ? g_rig.count++ : (g_rig.next++ % kRigLights);
    }
    g_rig.lights[index] = direction;
}

/**
 * Turns character creation's light rig in one upload, in place. The key light's lighting buffer gives the camera and
 * the pivot; its depth buffer comes first in a frame, so the depth buffers use the latest pivot.
 * @return True when the data changed.
 */
bool turn_creation(float* data, UINT bytes) noexcept {
    static const math::Yaw yaw = math::yaw(kCreationTurnDegrees);
    AcquireSRWLockExclusive(&g_depthLock);
    bool turned = false;
    if (bytes == math::kDepthBytes) {
        // Freeze the pivot before the first shadow map, including fill lights
        // uploaded before the key. The lighting pass estimates next frame's pivot.
        const unsigned frame = g_frame.load(std::memory_order_acquire) + 1U;
        if (g_rig.depthFrame != frame) {
            g_rig.depthFrame = frame;
            g_rig.pivot = g_rig.nextPivot;
            g_rig.depthTurned = g_rig.ready;
        }
        if (math::is_key(data)) {
            std::memcpy(g_depth, data, sizeof(g_depth));
            g_haveDepth = true;
            turned = g_rig.depthTurned;
        } else {
            turned = g_rig.depthTurned && math::is_spot(data) && rig_light(light_direction(data)) != kRigLights;
        }
        if (turned) {
            math::turn_depth_about(data, yaw, g_rig.pivot);
        }
    } else {
        const float* matrix = data + math::kLightingMatrix;
        if (math::is_key(matrix)) {
            float eye[3];
            math::Pivot pivot{};
            if (g_haveDepth && math::eye(g_depth, matrix, eye) && math::aim(g_depth, eye[2], pivot)) {
                g_rig.eye = {eye[0], eye[1], eye[2]};
                g_rig.nextPivot = pivot;
                g_rig.ready = true;
                turned = g_rig.depthTurned
                         && math::turn_lighting_about(data, yaw, eye, g_rig.pivot);
                for (std::size_t index = kKeyColourFirst; turned && index <= kKeyColourLast; ++index) {
                    data[index] *= kCreationKeyGain;
                }
            }
        } else if (g_rig.depthTurned && math::is_spot(matrix)) {
            const std::array<float, 3> direction = light_direction(matrix);
            turned = math::turn_lighting_about(data, yaw, g_rig.eye.data(), g_rig.pivot);
            for (std::size_t index = kKeyColourFirst; turned && index <= kKeyColourLast; ++index) {
                data[index] *= kCreationFillGain;
            }
            if (turned) {
                note_rig_light(direction);
            }
        }
    }
    ReleaseSRWLockExclusive(&g_depthLock);
    if (turned && !g_loggedCreation.exchange(true)) {
        core::log::writef(core::log::Channel::client, core::log::Level::info,
                          "ev=select_key_light stage=creation degrees=%.1f gain=%.1f pivot=%.2f,%.2f",
                          kCreationTurnDegrees, kCreationKeyGain, g_rig.pivot.x, g_rig.pivot.y);
    }
    return turned;
}

/**
 * Character creation opens with the camera closing in on the figure, a second and a half before the class shields
 * show, and the room was left white for those frames. Its rig's spotlight on the right (kCreationSpot) is lit from
 * the scene's first frame, so a scene that starts with it is creation's: it is treated as creation until its shields
 * show, for at most kCreationIntroFrames. Customize keeps the same lights, but it is never a scene's start: it opens
 * from creation, with the spotlight lit throughout.
 */
constexpr std::array<float, 3> kCreationSpot{0.964F, -0.031F, -0.263F};
constexpr float kCreationSpotTolerance = 0.03F;
/** A gap this long without the spotlight starts a new scene. */
constexpr unsigned kCreationSceneGap = 30;
constexpr unsigned kCreationIntroFrames = 240;

/** Notes creation's spotlight in a lighting upload, and marks the frame as creation while its intro runs. */
void note_creation_spot(const float* data, UINT bytes) noexcept {
    if (bytes == math::kDepthBytes) {
        return;
    }
    const float* matrix = data + math::kLightingMatrix;
    if (!math::is_light(matrix) || std::abs(matrix[3] - kCreationSpot[0]) > kCreationSpotTolerance
        || std::abs(matrix[7] - kCreationSpot[1]) > kCreationSpotTolerance
        || std::abs(matrix[11] - kCreationSpot[2]) > kCreationSpotTolerance) {
        return;
    }
    const unsigned frame = g_frame.load(std::memory_order_acquire) + 1U;
    const unsigned before = g_spotFrame.exchange(frame, std::memory_order_acq_rel);
    if (before == 0U || before + kCreationSceneGap < frame) {
        g_introFrame.store(frame, std::memory_order_release);
    }
    const unsigned intro = g_introFrame.load(std::memory_order_acquire);
    const unsigned shield = g_shieldFrame.load(std::memory_order_acquire);
    if (intro != 0U && frame < intro + kCreationIntroFrames && shield < intro) {
        g_creationFrame.store(frame, std::memory_order_release);
        if (!g_loggedIntro.exchange(true)) {
            core::log::write(core::log::Channel::client, core::log::Level::info, "ev=select_key_light stage=intro");
        }
    }
}

/**
 * Turns the key light in one upload, in place.
 * @return True when the data changed.
 */
bool turn(float* data, UINT bytes) noexcept {
    note_creation_spot(data, bytes);
    if (creation_recent()) {
        return turn_creation(data, bytes);
    }
    const math::Yaw yaw{g_cosine.load(std::memory_order_relaxed), g_sine.load(std::memory_order_relaxed)};
    if (bytes == math::kDepthBytes) {
        float before[16];
        std::memcpy(before, data, sizeof(before));
        if (!math::turn_depth(data, yaw)) {
            return false;
        }
        AcquireSRWLockExclusive(&g_depthLock);
        std::memcpy(g_depth, before, sizeof(g_depth));
        g_haveDepth = true;
        ReleaseSRWLockExclusive(&g_depthLock);
        if (!g_loggedDepth.exchange(true)) {
            core::log::writef(core::log::Channel::client, core::log::Level::info,
                              "ev=select_key_light pass=depth dir=%.3f,%.3f,%.3f", before[3], before[7],
                              before[11]);
        }
        return true;
    }
    float depth[16];
    AcquireSRWLockShared(&g_depthLock);
    const bool haveDepth = g_haveDepth;
    std::memcpy(depth, g_depth, sizeof(depth));
    ReleaseSRWLockShared(&g_depthLock);
    if (!haveDepth || !math::turn_lighting(data, depth, yaw)) {
        return false;
    }
    if (!g_loggedLighting.exchange(true)) {
        core::log::writef(core::log::Channel::client, core::log::Level::info, "ev=select_key_light pass=lighting");
    }
    return true;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE map_body(ID3D11DeviceContext* context, ID3D11Resource* resource,
                                                        UINT subresource, D3D11_MAP type, UINT flags,
                                                        D3D11_MAPPED_SUBRESOURCE* mapped) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    const HRESULT result = original<Map>(0)(context, resource, subresource, type, flags, mapped);
    if (SUCCEEDED(result) && mapped != nullptr && mapped->pData != nullptr && subresource == 0) {
        const UINT bytes = type == D3D11_MAP_WRITE_DISCARD ? candidate_bytes(resource) : 0;
        t_pending = bytes != 0 ? Pending{context, resource, mapped->pData, bytes} : Pending{};
        // The interface's colours matter on character creation only.
        const bool colour = bytes == 0 && type != D3D11_MAP_READ && creation() && colour_buffer(resource);
        t_colourResource = colour ? resource : nullptr;
        t_colourData = colour ? mapped->pData : nullptr;
    }
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}

__declspec(noinline) void STDMETHODCALLTYPE unmap_body(ID3D11DeviceContext* context, ID3D11Resource* resource,
                                                       UINT subresource) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    if (t_pending.data != nullptr && t_pending.context == context && t_pending.resource == resource
        && subresource == 0) {
        // Work on a cached copy: the mapped memory may be write-combined, so it is read once and written once.
        alignas(16) float values[math::kLightingBytes / sizeof(float)];
        std::memcpy(values, t_pending.data, t_pending.bytes);
        if (turn(values, t_pending.bytes)) {
            std::memcpy(t_pending.data, values, t_pending.bytes);
            if (t_pending.bytes == math::kLightingBytes) {
                capture_depth(context);
            }
        }
    }
    t_pending = {};
    if (t_colourData != nullptr && t_colourResource == resource && subresource == 0) {
        note_written(resource, t_colourData);
    }
    t_colourResource = nullptr;
    t_colourData = nullptr;
    original<Unmap>(1)(context, resource, subresource);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}

__declspec(noinline) void STDMETHODCALLTYPE update_body(ID3D11DeviceContext* context, ID3D11Resource* resource,
                                                        UINT subresource, const D3D11_BOX* box, const void* source,
                                                        UINT rowPitch, UINT depthPitch) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    alignas(16) float values[math::kLightingBytes / sizeof(float)];
    if (box == nullptr && source != nullptr && subresource == 0) {
        if (const UINT bytes = candidate_bytes(resource); bytes != 0) {
            std::memcpy(values, source, bytes);
            if (turn(values, bytes)) {
                source = values;
                if (bytes == math::kLightingBytes) {
                    capture_depth(context);
                }
            }
        }
    }
    original<UpdateSubresource>(2)(context, resource, subresource, box, source, rowPitch, depthPitch);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}

/** @return The back buffer when it is the first render target bound, referenced; else null. */
[[nodiscard]] ID3D11Resource* bound_back_buffer(ID3D11DeviceContext* context) noexcept {
    ID3D11RenderTargetView* target = nullptr;
    context->OMGetRenderTargets(1, &target, nullptr);
    if (target == nullptr) {
        return nullptr;
    }
    ID3D11Resource* resource = nullptr;
    target->GetResource(&resource);
    target->Release();
    if (resource != nullptr && resource != g_backBuffer.load(std::memory_order_acquire)) {
        resource->Release();
        return nullptr;
    }
    return resource;
}

/** @return True for interface vertices: 16-byte sprites and 20-byte glyph runs. */
[[nodiscard]] bool interface_draw(ID3D11DeviceContext* context) noexcept {
    ID3D11Buffer* buffer = nullptr;
    UINT stride = 0;
    UINT offset = 0;
    context->IAGetVertexBuffers(0, 1, &buffer, &stride, &offset);
    if (buffer == nullptr) {
        return false;
    }
    buffer->Release();
    return stride == 16U || stride == 20U;
}

/** While the class turns the game hides its whole interface for a few frames: a shield within a second is enough. */
constexpr unsigned kCreationGrace = 60;

/** @return True on character creation, or within a second of its last shield. */
[[nodiscard]] bool creation_recent() noexcept {
    const unsigned seen = g_creationFrame.load(std::memory_order_acquire);
    return seen != 0 && seen + kCreationGrace >= g_frame.load(std::memory_order_acquire) + 1U;
}

/**
 * @return True on Customize: creation's room (its right spotlight lit this frame or the one before) with no class
 * shield for a second. Only its backdrop is darkened there; the figure's lights, which light the face, are the game's.
 */
[[nodiscard]] bool customize() noexcept {
    const unsigned spot = g_spotFrame.load(std::memory_order_acquire);
    return spot != 0 && spot + 2U >= g_frame.load(std::memory_order_acquire) + 1U && !creation_recent();
}

/** @return Our copy of a game depth-stencil state, as described, cached per state, or null. Game thread. */
[[nodiscard]] ID3D11DepthStencilState* tagged_state(ID3D11DeviceContext* context, ID3D11DepthStencilState* game,
                                                    const D3D11_DEPTH_STENCIL_DESC& ours) noexcept {
    for (const Tagged& entry : g_tagged) {
        if (entry.game == game) {
            return entry.ours;
        }
    }
    Tagged* free = nullptr;
    for (Tagged& entry : g_tagged) {
        if (entry.game == nullptr) {
            free = &entry;
            break;
        }
    }
    if (free == nullptr || !TryAcquireSRWLockExclusive(&g_copyLock)) {
        return nullptr;
    }
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    if (device != nullptr && SUCCEEDED(device->CreateDepthStencilState(&ours, &free->ours)) && free->ours != nullptr) {
        game->AddRef();
        free->game = game;
    }
    release_com(device);
    ReleaseSRWLockExclusive(&g_copyLock);
    return free->ours;
}

/** Makes a stencil face write only the figure bit where the draw passes, leaving the rest of the stencil alone. */
void bit_only(D3D11_DEPTH_STENCILOP_DESC& face) noexcept {
    face.StencilFailOp = D3D11_STENCIL_OP_KEEP;
    face.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
    face.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
}

/**
 * Changes a game state's description so that it also writes the figure bit.
 * @return False when it cannot: a state that writes no depth, or whose stencil use would change.
 */
[[nodiscard]] bool tag_desc(D3D11_DEPTH_STENCIL_DESC& desc) noexcept {
    if (!desc.DepthEnable || desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL
        || (desc.StencilReadMask & kFigureBit) != 0 || (desc.StencilWriteMask & kFigureBit) != 0) {
        return false;
    }
    if (desc.StencilEnable && desc.StencilWriteMask != 0) {
        // The surfaces: they replace their bits where they pass; ours rides along.
        if (desc.FrontFace.StencilPassOp != D3D11_STENCIL_OP_REPLACE
            || desc.BackFace.StencilPassOp != D3D11_STENCIL_OP_REPLACE) {
            return false;
        }
        desc.StencilWriteMask = static_cast<UINT8>(desc.StencilWriteMask | kFigureBit);
        return true;
    }
    if (!desc.StencilEnable) {
        desc.StencilEnable = TRUE;
        desc.StencilReadMask = 0;
        desc.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        desc.BackFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    }
    desc.StencilWriteMask = kFigureBit;
    bit_only(desc.FrontFace);
    bit_only(desc.BackFace);
    return true;
}

/** @return True when a depth view is of the scene's depth buffer. Game thread. */
[[nodiscard]] bool scene_depth_target(ID3D11DepthStencilView* view) noexcept {
    ID3D11Resource* resource = nullptr;
    view->GetResource(&resource);
    const bool scene = resource != nullptr && resource == g_depthTexture;
    release_com(resource);
    return scene;
}

/** The game's depth-stencil state, put back after a tagged draw. */
struct Untag {
    ID3D11DepthStencilState* state{};
    UINT reference{};
};

/**
 * Before a draw on character creation: a draw that writes the depth of the scene (its surface buffers, three
 * targets with an sRGB colour first, or the depth buffer the lighting pass reads) also writes the figure bit: 0 for
 * the floor, 1 for anything else.
 * @param floor True for the floor's quad (an indexed draw of 4 indices; the figure's meshes are far larger).
 * @return What to put back after the draw; its state is null when nothing changed.
 */
[[nodiscard]] Untag tag_surface(ID3D11DeviceContext* context, bool floor) noexcept {
    Untag untag{};
    if (t_ownDraw || (!creation_recent() && !customize())) {
        return untag;
    }
    std::array<ID3D11RenderTargetView*, 3> targets{};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
    D3D11_RENDER_TARGET_VIEW_DESC first{};
    if (targets[0] != nullptr) {
        targets[0]->GetDesc(&first);
    }
    const bool surfaces = depth != nullptr && targets[2] != nullptr && targets[1] != nullptr
                          && first.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const bool scene = surfaces || (depth != nullptr && scene_depth_target(depth));
    for (ID3D11RenderTargetView*& target : targets) {
        release_com(target);
    }
    release_com(depth);
    if (!scene) {
        return untag;
    }
    ID3D11DepthStencilState* state = nullptr;
    UINT reference = 0;
    context->OMGetDepthStencilState(&state, &reference);
    if (state == nullptr) {
        return untag;
    }
    D3D11_DEPTH_STENCIL_DESC desc{};
    state->GetDesc(&desc);
    const bool own = desc.StencilEnable && desc.StencilWriteMask != 0;
    ID3D11DepthStencilState* ours = tag_desc(desc) ? tagged_state(context, state, desc) : nullptr;
    if (ours == nullptr) {
        state->Release();
        return untag;
    }
    const bool isFloor = floor && surfaces && own;
    context->OMSetDepthStencilState(ours, isFloor ? (reference & ~UINT{kFigureBit}) : (reference | kFigureBit));
    if (isFloor) {
        g_floorFrame.store(g_frame.load(std::memory_order_acquire) + 1U, std::memory_order_release);
    }
    untag.state = state;
    untag.reference = reference;
    return untag;
}

/** The game's ambient light pass found before a draw: its two targets, to scale after it. */
struct Ambient {
    std::array<ID3D11RenderTargetView*, 2> targets{};
    UINT width{};
    UINT height{};
};

/** Releases what find_ambient() holds. */
void release_ambient(Ambient& ambient) noexcept {
    for (ID3D11RenderTargetView*& target : ambient.targets) {
        release_com(target);
    }
}

/**
 * Before a full-screen draw on character creation, once the figure bit is in this frame's stencil: the game's ambient
 * light pass, which lights every surface from the room's environment (a cube map, in pixel-shader slot 6), into two
 * full-size R11G11B10 targets (its diffuse and specular light) with no depth buffer bound. The pass before it, with a
 * third target, is overwritten by it.
 * @return Its targets, or none.
 */
[[nodiscard]] Ambient find_ambient(ID3D11DeviceContext* context, UINT count) noexcept {
    Ambient ambient{};
    constexpr UINT kAmbientSlot = 6;
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    if (t_ownDraw || count != 4U || g_ambientFrame == frame + 1U || !creation_recent()
        || g_floorFrame.load(std::memory_order_acquire) != frame + 1U || g_depthView == nullptr
        || g_stencilView == nullptr) {
        return ambient;
    }
    std::array<ID3D11RenderTargetView*, 3> targets{};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
    bool found = depth == nullptr && targets[0] != nullptr && targets[1] != nullptr && targets[2] == nullptr;
    D3D11_TEXTURE2D_DESC scene{};
    if (found && g_depthTexture != nullptr) {
        g_depthTexture->GetDesc(&scene);
    }
    for (std::size_t index = 0; found && index < 2; ++index) {
        D3D11_RENDER_TARGET_VIEW_DESC view{};
        targets[index]->GetDesc(&view);
        ID3D11Resource* resource = nullptr;
        targets[index]->GetResource(&resource);
        D3D11_TEXTURE2D_DESC shape{};
        D3D11_RESOURCE_DIMENSION dimension{};
        if (resource != nullptr) {
            resource->GetType(&dimension);
        }
        if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
            static_cast<ID3D11Texture2D*>(resource)->GetDesc(&shape);
        }
        release_com(resource);
        found = view.Format == DXGI_FORMAT_R11G11B10_FLOAT && shape.Width == scene.Width
                && shape.Height == scene.Height && shape.Width != 0;
    }
    if (found) {
        ID3D11ShaderResourceView* environment = nullptr;
        context->PSGetShaderResources(kAmbientSlot, 1, &environment);
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        if (environment != nullptr) {
            environment->GetDesc(&view);
        }
        release_com(environment);
        found = view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBE;
    }
    release_com(depth);
    release_com(targets[2]);
    if (!found) {
        release_com(targets[0]);
        release_com(targets[1]);
        return ambient;
    }
    g_ambientFrame = frame + 1U;
    ambient.targets = {targets[0], targets[1]};
    ambient.width = scene.Width;
    ambient.height = scene.Height;
    return ambient;
}

/** After the ambient light pass: scales it on the figure (splash_invert::draw_ambient()). */
void scale_ambient(ID3D11DeviceContext* context, Ambient& ambient) noexcept {
    if (ambient.targets[0] == nullptr) {
        return;
    }
    t_ownDraw = true;
    const bool drawn = splash_invert::draw_ambient(context, ambient.targets.data(),
                                                   static_cast<unsigned>(ambient.targets.size()), g_depthView,
                                                   g_stencilView, ambient.width, ambient.height);
    t_ownDraw = false;
    release_ambient(ambient);
    if (drawn && !g_loggedAmbient.exchange(true)) {
        core::log::writef(core::log::Channel::client, core::log::Level::info,
                          "ev=select_key_light stage=ambient width=%u height=%u result=ok", ambient.width,
                          ambient.height);
    }
}

/**
 * Character creation's white room is painted into the scene's light buffer by two blended quads, the first effects
 * drawn once the room and the figure are lit (one R11G11B10 target the depth buffer's size, with the depth bound,
 * pre-multiplied blending). Drawn as they are, the Warlock's energy and its glow land on a white wall, and the
 * backdrop drawn later could only guess them back. Their light is scaled down as they are drawn instead, so the game
 * draws the energy, its glow and its bloom over a dark room itself.
 */
struct WallPaint {
    ID3D11BlendState* game{};
    std::array<float, 4> factor{};
    UINT mask{};
};

/** Before an indexed draw: when it is one of the room's quads, draws it with its light scaled (kWallLight). */
[[nodiscard]] WallPaint dim_wall(ID3D11DeviceContext* context, UINT count) noexcept {
    WallPaint paint{};
    constexpr float kWallLight = 0.03F;
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    // After this frame's ambient light pass, and only the quads before the first other effect.
    if (t_ownDraw || g_wallDone == frame + 1U || g_ambientFrame != frame + 1U || !creation_recent()
        || g_depthTexture == nullptr) {
        return paint;
    }
    ID3D11BlendState* blend = nullptr;
    std::array<float, 4> factor{};
    UINT mask = 0;
    context->OMGetBlendState(&blend, factor.data(), &mask);
    D3D11_BLEND_DESC blending{};
    if (blend != nullptr) {
        blend->GetDesc(&blending);
    }
    if (blending.RenderTarget[0].BlendEnable == FALSE) {
        release_com(blend);
        return paint;
    }
    std::array<ID3D11RenderTargetView*, 2> targets{};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
    D3D11_TEXTURE2D_DESC scene{};
    g_depthTexture->GetDesc(&scene);
    D3D11_TEXTURE2D_DESC shape{};
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    if (targets[0] != nullptr) {
        targets[0]->GetDesc(&view);
        ID3D11Resource* resource = nullptr;
        targets[0]->GetResource(&resource);
        D3D11_RESOURCE_DIMENSION dimension{};
        if (resource != nullptr) {
            resource->GetType(&dimension);
        }
        if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
            static_cast<ID3D11Texture2D*>(resource)->GetDesc(&shape);
        }
        release_com(resource);
    }
    const bool lightBuffer = targets[0] != nullptr && targets[1] == nullptr && depth != nullptr
                             && view.Format == DXGI_FORMAT_R11G11B10_FLOAT && shape.Width == scene.Width
                             && shape.Height == scene.Height;
    release_com(targets[0]);
    release_com(targets[1]);
    release_com(depth);
    if (!lightBuffer) {
        release_com(blend);
        return paint;
    }
    const D3D11_RENDER_TARGET_BLEND_DESC& room = blending.RenderTarget[0];
    if (count != 4U || room.SrcBlend != D3D11_BLEND_ONE || room.DestBlend != D3D11_BLEND_INV_SRC_ALPHA) {
        // The first other effect: the room is done for this frame.
        g_wallDone = frame + 1U;
        release_com(blend);
        return paint;
    }
    if (g_wallBlend == nullptr || g_wallBlendFor != blend) {
        release_com(g_wallBlend);
        D3D11_BLEND_DESC scaled = blending;
        scaled.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
        ID3D11Device* device = nullptr;
        context->GetDevice(&device);
        if (device != nullptr) {
            (void)device->CreateBlendState(&scaled, &g_wallBlend);
            device->Release();
        }
        g_wallBlendFor = blend;
    }
    if (g_wallBlend == nullptr) {
        release_com(blend);
        return paint;
    }
    const std::array<float, 4> light{kWallLight, kWallLight, kWallLight, 1.0F};
    context->OMSetBlendState(g_wallBlend, light.data(), mask);
    paint.game = blend;
    paint.factor = factor;
    paint.mask = mask;
    g_wallFrame = frame + 1U;
    if (!g_loggedWall.exchange(true)) {
        core::log::writef(core::log::Channel::client, core::log::Level::info,
                          "ev=select_key_light stage=wall width=%u height=%u result=ok", shape.Width, shape.Height);
    }
    return paint;
}

/**
 * Before an instanced draw: the first effect drawn into the scene's light buffer after the room quads is the room's
 * ground fog (6 indices, a few hundred instances). Invisible on the white room, it showed as grey smoke at the
 * figure's feet on the dark one: it is not drawn.
 * @return True to skip the draw.
 */
[[nodiscard]] bool skip_fog(ID3D11DeviceContext* context, UINT count, UINT instances) noexcept {
    constexpr UINT kFogIndices = 6;
    constexpr UINT kFogInstances = 100;
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    if (t_ownDraw || g_wallFrame != frame + 1U || g_fogFrame == frame + 1U) {
        return false;
    }
    std::array<ID3D11RenderTargetView*, 2> targets{};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    if (targets[0] != nullptr) {
        targets[0]->GetDesc(&view);
    }
    const bool lightBuffer = targets[0] != nullptr && targets[1] == nullptr && depth != nullptr
                             && view.Format == DXGI_FORMAT_R11G11B10_FLOAT;
    release_com(targets[0]);
    release_com(targets[1]);
    release_com(depth);
    if (!lightBuffer) {
        return false;
    }
    g_fogFrame = frame + 1U;
    return count == kFogIndices && instances >= kFogInstances;
}

/** After a room quad: puts the game's blend state back. */
void restore_wall(ID3D11DeviceContext* context, WallPaint& paint) noexcept {
    if (paint.game != nullptr) {
        context->OMSetBlendState(paint.game, paint.factor.data(), paint.mask);
        release_com(paint.game);
    }
}

/** After a tagged draw: puts the game's depth-stencil state back. */
void untag_surface(ID3D11DeviceContext* context, Untag& untag) noexcept {
    if (untag.state != nullptr) {
        context->OMSetDepthStencilState(untag.state, untag.reference);
        release_com(untag.state);
    }
}

/**
 * After a draw: the first draw into the back buffer once the lighting pass has run, other than the interface's own
 * sprites and text (a few glyph runs can come first while a class turns), is the scene composite. It only arms the
 * copy: more scene passes follow it (a copy of the frame, then a full-screen pass that blends the lit room back in),
 * so the copy waits for the interface.
 */
void arm_scene(ID3D11DeviceContext* context) noexcept {
    if (t_ownDraw) {
        return;
    }
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    // On character creation the first frames of a class turning have no lighting pass of their own: the depth buffer
    // found by the last one is still the scene's.
    const bool lit = g_depthFrame.load(std::memory_order_acquire) == frame + 1U
                     || ((creation() || customize()) && g_depthView != nullptr);
    if (!lit || g_armedFrame.load(std::memory_order_acquire) == frame + 1U || interface_draw(context)) {
        return;
    }
    ID3D11Resource* resource = bound_back_buffer(context);
    if (resource == nullptr) {
        return;
    }
    resource->Release();
    g_armedFrame.store(frame + 1U, std::memory_order_release);
}

/**
 * Before a draw: the first interface draw after the composite copies the finished scene and, on character creation,
 * draws the dark backdrop into the frame under the interface.
 */
void capture_scene(ID3D11DeviceContext* context) noexcept {
    if (t_ownDraw) {
        return;
    }
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    if (g_armedFrame.load(std::memory_order_acquire) != frame + 1U
        || g_sceneFrame.load(std::memory_order_acquire) == frame + 1U || !interface_draw(context)) {
        return;
    }
    ID3D11Resource* resource = bound_back_buffer(context);
    if (resource == nullptr) {
        return;
    }
    auto* texture = static_cast<ID3D11Texture2D*>(resource);
    D3D11_TEXTURE2D_DESC shape{};
    texture->GetDesc(&shape);
    bool copied = false;
    if (shape.SampleDesc.Count == 1 && TryAcquireSRWLockExclusive(&g_copyLock)) {
        if (ensure_scene(texture, shape)) {
            context->CopyResource(g_scene, texture);
            copied = true;
            // The figure bit is only there once this frame's floor was drawn with it.
            if ((creation() || customize()) && g_floorFrame.load(std::memory_order_acquire) == frame + 1U) {
                t_ownDraw = true;
                if (splash_invert::draw_backdrop(context, g_sceneView, g_depthView, g_stencilView, shape.Width,
                                                 shape.Height, g_wallFrame == frame + 1U)) {
                    g_backdropFrame.store(frame + 1U, std::memory_order_release);
                }
                t_ownDraw = false;
            }
        }
        ReleaseSRWLockExclusive(&g_copyLock);
    }
    resource->Release();
    // Once a frame, copied or not: this draw and later ones are the interface.
    g_sceneFrame.store(frame + 1U, std::memory_order_release);
    if (copied && !g_loggedScene.exchange(true)) {
        core::log::writef(core::log::Channel::client, core::log::Level::info,
                          "ev=select_key_light stage=scene width=%u height=%u format=%u result=ok", shape.Width,
                          shape.Height, static_cast<unsigned>(shape.Format));
    }
}

__declspec(noinline) void STDMETHODCALLTYPE draw_indexed_body(ID3D11DeviceContext* context, UINT count, UINT start,
                                                               INT base) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    WallPaint wall = dim_wall(context, count);
    ID3D11Buffer* colour = recolour(context);
    Untag untag = tag_surface(context, count == 4U);
    original<DrawIndexedFn>(3)(context, count, start, base);
    untag_surface(context, untag);
    restore_wall(context, wall);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}
__declspec(noinline) void STDMETHODCALLTYPE draw_body(ID3D11DeviceContext* context, UINT count, UINT start) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    ID3D11Buffer* colour = recolour(context);
    Untag untag = tag_surface(context, false);
    Ambient ambient = find_ambient(context, count);
    original<DrawFn>(4)(context, count, start);
    scale_ambient(context, ambient);
    untag_surface(context, untag);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}
__declspec(noinline) void STDMETHODCALLTYPE draw_indexed_instanced_body(ID3D11DeviceContext* context, UINT count,
                                                                         UINT instances, UINT start, INT base,
                                                                         UINT first) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    if (skip_fog(context, count, instances)) {
        g_calls.fetch_sub(1, std::memory_order_acq_rel);
        return;
    }
    ID3D11Buffer* colour = recolour(context);
    Untag untag = tag_surface(context, false);
    original<DrawIndexedInstancedFn>(5)(context, count, instances, start, base, first);
    untag_surface(context, untag);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}
__declspec(noinline) void STDMETHODCALLTYPE draw_instanced_body(ID3D11DeviceContext* context, UINT count,
                                                                 UINT instances, UINT start, UINT first) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    ID3D11Buffer* colour = recolour(context);
    Untag untag = tag_surface(context, false);
    original<DrawInstancedFn>(6)(context, count, instances, start, first);
    untag_surface(context, untag);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}

[[nodiscard]] bool idle() noexcept {
    return g_calls.load(std::memory_order_acquire) == 0;
}

[[nodiscard]] bool attached() noexcept {
    return g_handles[0].attached;
}

/** @return The configured turn in degrees; 0 leaves the light alone. */
[[nodiscard]] float configured_degrees() noexcept {
    const float degrees = solstice::runtime::active().characterSelect.keyLightYawDegrees;
    return degrees >= -180.0F && degrees <= 180.0F ? degrees : 0.0F;
}

/** Attaches the detours to the methods of the swap chain's own immediate context. Under g_lock. */
void attach(IDXGISwapChain* swapChain, float degrees) noexcept {
    ++g_attempts;
    ID3D11Device* device = nullptr;
    if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)))
        || device == nullptr) {
        // Not a D3D11 swap chain: nothing to do for the rest of the session.
        g_attempts = kMaxAttempts;
        return;
    }
    ID3D11DeviceContext* context = nullptr;
    device->GetImmediateContext(&context);
    device->Release();
    if (context == nullptr) {
        return;
    }
    void** methods = *reinterpret_cast<void***>(context);
    const std::array specs{
        hooking::detour::Spec{methods[kMapSlot], reinterpret_cast<void*>(&map_body)},
        hooking::detour::Spec{methods[kUnmapSlot], reinterpret_cast<void*>(&unmap_body)},
        hooking::detour::Spec{methods[kUpdateSlot], reinterpret_cast<void*>(&update_body)},
        hooking::detour::Spec{methods[kDrawIndexedSlot], reinterpret_cast<void*>(&draw_indexed_body)},
        hooking::detour::Spec{methods[kDrawSlot], reinterpret_cast<void*>(&draw_body)},
        hooking::detour::Spec{methods[kDrawIndexedInstancedSlot],
                              reinterpret_cast<void*>(&draw_indexed_instanced_body)},
        hooking::detour::Spec{methods[kDrawInstancedSlot], reinterpret_cast<void*>(&draw_instanced_body)},
    };
    context->Release();
    const math::Yaw yaw = math::yaw(degrees);
    g_cosine.store(yaw.cosine, std::memory_order_relaxed);
    g_sine.store(yaw.sine, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&g_depthLock);
    g_haveDepth = false;
    g_rig = {};
    ReleaseSRWLockExclusive(&g_depthLock);
    const bool installed = hooking::detour::install(specs, g_handles);
    core::log::writef(core::log::Channel::client, installed ? core::log::Level::info : core::log::Level::warn,
                      "ev=select_key_light stage=attach degrees=%.1f result=%s", degrees,
                      installed ? "ok" : "failed");
}

/** @return True when the detours are gone. Under g_lock. */
bool detach() noexcept {
    if (!attached()) {
        return true;
    }
    const std::array protectedEntries{
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&map_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&unmap_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&update_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&draw_indexed_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&draw_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&draw_indexed_instanced_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&draw_instanced_body)},
    };
    const hooking::detour::UninstallResult result =
        hooking::detour::uninstall(g_handles, protectedEntries, {}, &idle);
    if (result != hooking::detour::UninstallResult::removed) {
        return false;
    }
    core::log::writef(core::log::Channel::client, core::log::Level::info, "ev=select_key_light stage=detach");
    return true;
}

} // namespace

void update(IDXGISwapChain* swapChain) noexcept {
    if (swapChain == nullptr) {
        return;
    }
    g_frame.fetch_add(1, std::memory_order_acq_rel);
    const bool wanted = select_light::selecting();
    if (wanted) {
        ID3D11Resource* backBuffer = nullptr;
        if (SUCCEEDED(swapChain->GetBuffer(0, __uuidof(ID3D11Resource), reinterpret_cast<void**>(&backBuffer)))
            && backBuffer != nullptr) {
            g_backBuffer.store(backBuffer, std::memory_order_release);
            backBuffer->Release();
        }
    }
    // Cheap test first: nothing to do in the common case.
    if (wanted == attached() || (wanted && g_attempts >= kMaxAttempts)) {
        return;
    }
    if (!TryAcquireSRWLockExclusive(&g_lock)) {
        return;
    }
    if (!g_closed) {
        if (wanted && !attached() && g_attempts < kMaxAttempts) {
            const float degrees = configured_degrees();
            if (degrees != 0.0F) {
                attach(swapChain, degrees);
            } else {
                g_attempts = kMaxAttempts;
            }
        } else if (!wanted && attached()) {
            // A call still inside a body retries on a later frame.
            (void)detach();
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

ID3D11ShaderResourceView* scene_stencil() noexcept {
    return attached() ? g_stencilView : nullptr;
}

bool backdrop_drawn() noexcept {
    return attached() && g_backdropFrame.load(std::memory_order_acquire) == g_frame.load(std::memory_order_acquire);
}

ID3D11ShaderResourceView* bare_creation_depth() noexcept {
    // While the class turns the game hides the whole interface for a few frames, so no shield marks them as
    // creation: a shield within the last second is enough, as only a frame without any interface gets here.
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    const unsigned seen = g_creationFrame.load(std::memory_order_acquire);
    if (!attached() || seen == 0 || seen + kCreationGrace < frame
        || g_armedFrame.load(std::memory_order_acquire) != frame
        || g_sceneFrame.load(std::memory_order_acquire) == frame
        || g_backdropFrame.load(std::memory_order_acquire) == frame
        || g_floorFrame.load(std::memory_order_acquire) != frame) {
        return nullptr;
    }
    return g_depthView;
}

bool shutdown() noexcept {
    AcquireSRWLockExclusive(&g_lock);
    g_closed = true;
    const bool removed = detach();
    ReleaseSRWLockExclusive(&g_lock);
    if (removed) {
        AcquireSRWLockExclusive(&g_copyLock);
        release_copy();
        ReleaseSRWLockExclusive(&g_copyLock);
    }
    return removed;
}

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light
