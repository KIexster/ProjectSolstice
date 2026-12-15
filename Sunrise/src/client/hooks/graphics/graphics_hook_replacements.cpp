#include "graphics_hook_replacements.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include "../../../core/logging/log.h"
#include "renderer/graphics_select_light.h"

#include "../../../core/ui/busy/busy.h"
#include "graphics_hook_lifecycle.h"

namespace sunrise::client::hooks::graphics::replacement {
namespace {

/**
 * Publishes one replacement call before it can wait behind hook teardown.
 * @return True when this call may enter the Sunrise renderer.
 */
__declspec(noinline) bool enter_hook_call() noexcept {
    if (g_hookCallDepth == 0) {
        // The count is published before the lock wait, so a queued writer cannot skip this call.
        g_activeHookCalls.fetch_add(1, std::memory_order_acq_rel);
        AcquireSRWLockShared(&g_hookLock);
    }
    const bool rendererEnabled = g_acceptRendererCalls;
    ++g_hookCallDepth;
    return rendererEnabled;
}

/** Releases the shared lifetime only after the outermost replacement call finishes. */
__declspec(noinline) void leave_hook_call() noexcept {
    --g_hookCallDepth;
    if (g_hookCallDepth == 0) {
        ReleaseSRWLockShared(&g_hookLock);
        g_activeHookCalls.fetch_sub(1, std::memory_order_acq_rel);
    }
}

// Rotate the warm character-select spotlight about the model's vertical axis.
// VS b12 uses world space. PS b0 uses positions relative to the eye.
bool rotate_light(float* data, UINT bytes) noexcept {
    const bool receiver = bytes == 1280;
    if (!receiver && bytes != 224) return false;
    float* m = data + (receiver ? 22*4 : 0);
    // Reject other projections, including the blue rim light and camera.
    auto near_value = [](float x, float target) {return std::abs(x-target) < 0.0001F;};
    if (!near_value(m[0],1.31903F) || !near_value(m[3],-0.584309F) ||
        !near_value(m[4],-1.68678F) || !near_value(m[7],-0.407986F) ||
        !near_value(m[9],-1.52375F) || !near_value(m[11],-0.70152F)) return false;
    if (!receiver && (!near_value(m[12],0.389803F) || !near_value(m[15],3.44458F))) return false;
    if (receiver && (!near_value(data[48],m[3]) || !near_value(data[49],m[7]) ||
        data[136]!=2048 || data[137]!=2048)) return false;

    // -76 degrees about Z. The two passes share the same world-space rotation.
    constexpr float cosine = 0.241921896F;
    constexpr float sine = -0.970295726F;
    auto rotate = [=](float& x, float& y) {
        const float old = x;
        x = cosine * old - sine * y;
        y = sine * old + cosine * y;
    };
    // Recover the camera origin from the camera-relative light position.
    constexpr float x = 1.517711F;
    constexpr float y = 1.212789F;
    const float eyeX = receiver ? x - data[28] : 0;
    const float eyeY = receiver ? y - data[29] : 0;
    for (unsigned i=0;i<4;++i) {
        const float oldX=m[i], oldY=m[4+i];
        rotate(m[i],m[4+i]);
        m[12+i] += eyeX*(m[i]-oldX) + eyeY*(m[4+i]-oldY);
    }
    if (receiver) {
        float newX=x, newY=y;
        rotate(newX,newY);
        for (unsigned row : {7U,9U}) {
            data[row*4] += newX-x;
            data[row*4+1] += newY-y;
        }
        rotate(data[48],data[49]);
    }
    static std::atomic_bool seen[2]{};
    if (!seen[receiver].exchange(true)) core::log::writef(core::log::Channel::client,core::log::Level::info,
        "ev=selector_key role=%s",receiver?"lighting":"depth");
    return true;
}

UINT size_of_light_buffer(ID3D11Resource* r) noexcept {
    if (r == nullptr || !renderer::select_light::selecting()) return 0;
    D3D11_RESOURCE_DIMENSION dim{};
    r->GetType(&dim);
    if (dim!=D3D11_RESOURCE_DIMENSION_BUFFER) return 0;
    D3D11_BUFFER_DESC d{};
    static_cast<ID3D11Buffer*>(r)->GetDesc(&d);
    return d.BindFlags==D3D11_BIND_CONSTANT_BUFFER && (d.ByteWidth==224 || d.ByteWidth==1280) ? d.ByteWidth : 0;
}

struct Upload {
    // WRITE_DISCARD lets the client populate a fresh, aligned CPU copy.
    // Only inspect that copy, never read write-combined GPU memory.
    ID3D11DeviceContext* context{};
    ID3D11Resource* buffer{};
    void* dest{};
    UINT bytes{};
    UINT padding{}; // Keep values aligned to 32 bytes on x64.
    float values[320]{};
};
alignas(32) thread_local Upload pending{};

__declspec(noinline) HRESULT STDMETHODCALLTYPE map_body(ID3D11DeviceContext* c, ID3D11Resource* r, UINT sub,
    D3D11_MAP mode, UINT flags, D3D11_MAPPED_SUBRESOURCE* out) noexcept {
    const bool active=enter_hook_call();
    auto call=original<HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,ID3D11Resource*,UINT,D3D11_MAP,UINT,D3D11_MAPPED_SUBRESOURCE*)>(HookSlot::mapBuffer);
    const HRESULT hr=call?call(c,r,sub,mode,flags,out):E_FAIL;
    if (active && SUCCEEDED(hr) && out && out->pData && !pending.dest && mode==D3D11_MAP_WRITE_DISCARD && sub==0) {
        const UINT bytes=size_of_light_buffer(r);
        if (bytes) {
            pending.context=c;
            pending.buffer=r;
            pending.dest=out->pData;
            pending.bytes=bytes;
            std::memset(pending.values,0,bytes);
            out->pData=pending.values;
        }
    }
    leave_hook_call();
    return hr;
}

__declspec(noinline) void STDMETHODCALLTYPE unmap_body(ID3D11DeviceContext* c, ID3D11Resource* r, UINT sub) noexcept {
    const bool active=enter_hook_call();
    auto call=original<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,ID3D11Resource*,UINT)>(HookSlot::unmapBuffer);
    if (pending.dest && pending.context==c && pending.buffer==r && sub==0) {
        if(active) rotate_light(pending.values,pending.bytes);
        std::memcpy(pending.dest,pending.values,pending.bytes);
        pending.dest=nullptr;
    }
    if(call)call(c,r,sub);
    leave_hook_call();
}

__declspec(noinline) void STDMETHODCALLTYPE update_body(ID3D11DeviceContext* c, ID3D11Resource* r, UINT sub,
    const D3D11_BOX* box, const void* src, UINT row, UINT slice) noexcept {
    const bool active=enter_hook_call();
    auto call=original<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,ID3D11Resource*,UINT,const D3D11_BOX*,const void*,UINT,UINT)>(HookSlot::updateBuffer);
    alignas(64) float values[320];
    if (active && !box && src && !sub) {
        if (UINT bytes=size_of_light_buffer(r)) {
            std::memcpy(values,src,bytes);
            if(rotate_light(values,bytes))src=values;
        }
    }
    if(call)call(c,r,sub,box,src,row,slice);
    leave_hook_call();
}

/**
 * Appends one optional Sunrise UI frame before the selected swap chain is presented.
 * @param swapChain SDK swap chain supplied by DXGI.
 * @param syncInterval Vertical-sync interval forwarded unchanged.
 * @param flags DXGI presentation flags forwarded unchanged.
 * @return Exact HRESULT returned by the original SDK method.
 */
__declspec(noinline) HRESULT STDMETHODCALLTYPE present_body(IDXGISwapChain* swapChain,
                                                            UINT syncInterval,
                                                            UINT flags) noexcept {
    HRESULT result = DXGI_ERROR_INVALID_CALL;
    const bool rendererEnabled = enter_hook_call();
    const auto call = original<Present>(HookSlot::present);
    if (call != nullptr) {
        if (rendererEnabled && (flags & DXGI_PRESENT_TEST) == 0) {
            // TEST probes presentation status and must not submit overlay draw work.
            renderer::present(swapChain);
        }
        result = call(swapChain, syncInterval, flags);
        if (rendererEnabled) {
            renderer::present_result(swapChain, result);
            // Work that stalls the game waits here for its overlay to reach the screen.
            core::ui::busy::confirm_presented();
        }
    }
    leave_hook_call();
    // Thread-affine capture release runs only after the hook lifetime lock is gone.
    renderer::dispatch_pending_input_release();
    return result;
}

/**
 * Drops and rebuilds the selected render target around a buffer resize.
 * @param swapChain SDK swap chain supplied by DXGI.
 * @return Exact HRESULT returned by the original SDK method.
 */
__declspec(noinline) HRESULT STDMETHODCALLTYPE resize_buffers_body(IDXGISwapChain* swapChain,
                                                                   UINT bufferCount,
                                                                   UINT width,
                                                                   UINT height,
                                                                   DXGI_FORMAT format,
                                                                   UINT flags) noexcept {
    const bool rendererEnabled = enter_hook_call();
    const auto call = original<ResizeBuffers>(HookSlot::resizeBuffers);
    HRESULT result = DXGI_ERROR_INVALID_CALL;
    if (call != nullptr) {
        if (rendererEnabled) {
            renderer::before_surface_change(swapChain);
        }
        result = call(swapChain, bufferCount, width, height, format, flags);
        if (rendererEnabled) {
            renderer::after_surface_change(swapChain, result);
        }
    }
    leave_hook_call();
    return result;
}

/**
 * Drops and rebuilds the selected render target around a mode change.
 * The change recreates the back buffers, so our view must not hold one across it.
 * @param swapChain SDK swap chain supplied by DXGI.
 * @return Exact HRESULT returned by the original SDK method.
 */
__declspec(noinline) HRESULT STDMETHODCALLTYPE set_fullscreen_state_body(
    IDXGISwapChain* swapChain, BOOL fullscreen, IDXGIOutput* target) noexcept {
    const bool rendererEnabled = enter_hook_call();
    const auto call = original<SetFullscreenState>(HookSlot::setFullscreenState);
    HRESULT result = DXGI_ERROR_INVALID_CALL;
    if (call != nullptr) {
        if (rendererEnabled) {
            renderer::before_surface_change(swapChain);
        }
        result = call(swapChain, fullscreen, target);
        if (rendererEnabled) {
            renderer::after_surface_change(swapChain, result);
        }
    }
    leave_hook_call();
    return result;
}

} // namespace

/** @return Direct internal-linkage bodies that cannot become linker thunks. */
EntryPoints entry_points() noexcept {
    return {reinterpret_cast<void*>(&present_body),
            reinterpret_cast<void*>(&resize_buffers_body),
            reinterpret_cast<void*>(&set_fullscreen_state_body),
            reinterpret_cast<void*>(&map_body),
            reinterpret_cast<void*>(&unmap_body),
            reinterpret_cast<void*>(&update_body)};
}

/** @return Every unwind-backed body that can own an admitted replacement call. */
ProtectedEntries protected_entries() noexcept {
    return {
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&present_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&resize_buffers_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&set_fullscreen_state_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&map_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&unmap_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&update_body)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&enter_hook_call)},
        hooking::detour::ProtectedCodeEntry{reinterpret_cast<void*>(&leave_hook_call)},
    };
}

} // namespace sunrise::client::hooks::graphics::replacement
