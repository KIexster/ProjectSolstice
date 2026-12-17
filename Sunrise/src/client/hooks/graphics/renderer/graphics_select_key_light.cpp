#include "graphics_select_key_light.h"

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <atomic>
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
 * The copy of the scene depth (32-bit depth and 8-bit stencil) the lighting pass reads, made once per presented
 * frame. The game's thread writes it under the lock; the presentation thread only reads the view.
 */
SRWLOCK g_copyLock{SRWLOCK_INIT};
ID3D11Texture2D* g_copy{};
ID3D11ShaderResourceView* g_copyDepth{};
D3D11_TEXTURE2D_DESC g_copyDesc{};
/** Presented frames, and the frame of the last copy. */
std::atomic_uint g_frame{};
std::atomic_uint g_copyFrame{};
std::atomic_bool g_loggedCopy{};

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

/** Releases the copy and its views. Under g_copyLock. */
void release_copy() noexcept {
    release_com(g_copyDepth);
    release_com(g_copy);
    g_copyDesc = {};
    release_com(g_sceneView);
    release_com(g_scene);
    g_sceneDesc = {};
    release_com(g_colourCopy);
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

/** Makes the copy for this depth buffer shape. Under g_copyLock. @return True when it is ready. */
[[nodiscard]] bool ensure_copy(ID3D11Texture2D* source, const D3D11_TEXTURE2D_DESC& shape) noexcept {
    if (g_copy != nullptr && g_copyDesc.Width == shape.Width && g_copyDesc.Height == shape.Height) {
        return true;
    }
    release_copy();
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
    bool ready = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &g_copy)) && g_copy != nullptr;
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = 1;
    view.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    ready = ready && SUCCEEDED(device->CreateShaderResourceView(g_copy, &view, &g_copyDepth));
    device->Release();
    if (!ready) {
        release_copy();
        return false;
    }
    g_copyDesc = desc;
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
 * Copies the depth buffer the lighting pass reads, once per frame. Game thread, inside an upload. The light shaders
 * read it from a pixel-shader slot; the slot varies with the light, so all of them are searched.
 */
void capture_depth(ID3D11DeviceContext* context) noexcept {
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    if (g_copyFrame.load(std::memory_order_acquire) == frame + 1U) {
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
        if (ensure_copy(texture, shape)) {
            context->CopyResource(g_copy, texture);
            g_copyFrame.store(frame + 1U, std::memory_order_release);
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
    if (seen == nullptr || !dark_colour(colour, stride, width, height)) {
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

/**
 * Turns the key light in one upload, in place.
 * @return True when the data changed.
 */
bool turn(float* data, UINT bytes) noexcept {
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
    // On character creation the first frames of a class turning have no lighting pass of their own: the depth of the
    // last one still serves the backdrop.
    const bool lit = g_copyFrame.load(std::memory_order_acquire) == frame + 1U
                     || (creation() && g_copyDepth != nullptr);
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
            if (creation()) {
                t_ownDraw = true;
                if (splash_invert::draw_backdrop(context, g_sceneView, g_copyDepth, shape.Width, shape.Height)) {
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
    ID3D11Buffer* colour = recolour(context);
    original<DrawIndexedFn>(3)(context, count, start, base);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}
__declspec(noinline) void STDMETHODCALLTYPE draw_body(ID3D11DeviceContext* context, UINT count, UINT start) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    ID3D11Buffer* colour = recolour(context);
    original<DrawFn>(4)(context, count, start);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}
__declspec(noinline) void STDMETHODCALLTYPE draw_indexed_instanced_body(ID3D11DeviceContext* context, UINT count,
                                                                         UINT instances, UINT start, INT base,
                                                                         UINT first) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    ID3D11Buffer* colour = recolour(context);
    original<DrawIndexedInstancedFn>(5)(context, count, instances, start, base, first);
    restore_colour(context, colour);
    arm_scene(context);
    g_calls.fetch_sub(1, std::memory_order_acq_rel);
}
__declspec(noinline) void STDMETHODCALLTYPE draw_instanced_body(ID3D11DeviceContext* context, UINT count,
                                                                 UINT instances, UINT start, UINT first) noexcept {
    g_calls.fetch_add(1, std::memory_order_acq_rel);
    capture_scene(context);
    ID3D11Buffer* colour = recolour(context);
    original<DrawInstancedFn>(6)(context, count, instances, start, first);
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

ID3D11ShaderResourceView* scene_depth() noexcept {
    // A copy made during the frame being presented (the counter moved on at the start of its present).
    if (!attached() || g_copyFrame.load(std::memory_order_acquire) != g_frame.load(std::memory_order_acquire)) {
        return nullptr;
    }
    return g_copyDepth;
}

ID3D11ShaderResourceView* scene_color() noexcept {
    if (!attached() || g_sceneFrame.load(std::memory_order_acquire) != g_frame.load(std::memory_order_acquire)
        || g_copyFrame.load(std::memory_order_acquire) != g_frame.load(std::memory_order_acquire)) {
        return nullptr;
    }
    return g_sceneView;
}

bool backdrop_drawn() noexcept {
    return attached() && g_backdropFrame.load(std::memory_order_acquire) == g_frame.load(std::memory_order_acquire);
}

ID3D11ShaderResourceView* bare_creation_depth() noexcept {
    // While the class turns the game hides the whole interface for a few frames, so no shield marks them as
    // creation: a shield within the last second is enough, as only a frame without any interface gets here.
    constexpr unsigned kCreationGrace = 60;
    const unsigned frame = g_frame.load(std::memory_order_acquire);
    const unsigned seen = g_creationFrame.load(std::memory_order_acquire);
    if (!attached() || seen == 0 || seen + kCreationGrace < frame
        || g_armedFrame.load(std::memory_order_acquire) != frame
        || g_sceneFrame.load(std::memory_order_acquire) == frame
        || g_backdropFrame.load(std::memory_order_acquire) == frame) {
        return nullptr;
    }
    return g_copyDepth;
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
