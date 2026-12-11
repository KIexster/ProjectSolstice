#include "title_music.h"

#include <Windows.h>
#include <audiosessiontypes.h>
#include <mfapi.h>
#include <mfmediaengine.h>
#include <oleauto.h>
#include <shlwapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../../../../resources/resource.h"
#include "../../../core/filesystem/path.h"
#include "../../../core/logging/log.h"
#include "../../hooking/call_gate.h"
#include "../../hooking/detour.h"

namespace sunrise::client::hooks::audio::title_music {
namespace {

/*
 * Two halves. The player: a Media Foundation media engine (audio only) on a thread of its own plays the user's file
 * in a loop, fading in at the BUNGIE logo and out when the title screen is left. The silencer: the
 * Wwise event post of build 86657 (AK::SoundEngine::PostEvent, RVA and prologue from Dawn's audio trace probe) is
 * detoured; during the boot flow it logs each distinct event id once (ev=title_music stage=event), so one launch
 * shows which events are the stock title music, and it drops the events listed in kStockTitleMusic (the call
 * returns the invalid playing id, as Wwise does for an unknown event). Everything else goes to the game untouched.
 */

/** The theme is embedded (IDR_TITLE_THEME); a file of this name in the runtime folder replaces it. */
constexpr std::wstring_view kThemeFile = L"title_theme.mp3";
/** Playback volume (0..1) and the fades. */
constexpr double kVolume = 0.85;
constexpr double kFadeInSeconds = 2.0;
constexpr double kFadeOutSeconds = 2.5;
constexpr DWORD kTickMs = 30;

/** AK::SoundEngine::PostEvent(eventId, gameObject, flags, callback, cookie, externals, playingId), build 86657. */
constexpr std::uintptr_t kPostEventRva = 0x19B3370;
constexpr std::array<std::uint8_t, 16> kPostEventPrologue{
    0x48, 0x89, 0x74, 0x24, 0x20, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x4C};
using PostEvent = std::uint32_t(__fastcall*)(std::uint32_t, std::uint64_t, std::uint32_t, void*, void*, const void*,
                                             std::uint32_t);
/** Wwise's AK_INVALID_PLAYING_ID. */
constexpr std::uint32_t kInvalidPlayingId = 0;

/** The stock boot music: launch 0.1.15 (2026-12-11) logged it 2 s after startup, under the BUNGIE logo, and only
 * B3120CAB (the title screen's own cue) after it. Posting it starts the theme in its place. */
constexpr std::array<std::uint32_t, 1> kStockTitleMusic{0x13B5F5DDU};

/** Distinct events logged per launch. */
constexpr std::size_t kSeenLimit = 512;

std::atomic<bool> g_title{false};
std::atomic<bool> g_bootFlow{true};
std::atomic<bool> g_playing{false};
/** The engine has the file loaded: from then on the stock music is dropped. */
std::atomic<bool> g_ready{false};
/** The title screen has been entered; the next state ends the theme. */
std::atomic<bool> g_titleSeen{false};

hooking::detour::Handle g_handle{};
hooking::CallGate g_gate{};
std::atomic<PostEvent> g_original{};

SRWLOCK g_seenLock{SRWLOCK_INIT};
std::array<std::uint32_t, kSeenLimit> g_seen{};
std::size_t g_seenCount{};
core::path::Buffer g_themePath{};
/** True when the runtime folder holds a replacement theme. */
bool g_themeFromFile{};

[[nodiscard]] bool is_stock_title_music(std::uint32_t id) noexcept {
    return std::find(kStockTitleMusic.begin(), kStockTitleMusic.end(), id) != kStockTitleMusic.end();
}

/** Logs an event id the first time the boot flow posts it. */
void note_event(std::uint32_t id, std::uint64_t gameObject, bool dropped) noexcept {
    bool fresh = false;
    AcquireSRWLockExclusive(&g_seenLock);
    if (std::find(g_seen.begin(), g_seen.begin() + static_cast<std::ptrdiff_t>(g_seenCount), id)
            == g_seen.begin() + static_cast<std::ptrdiff_t>(g_seenCount)
        && g_seenCount < kSeenLimit) {
        g_seen[g_seenCount++] = id;
        fresh = true;
    }
    ReleaseSRWLockExclusive(&g_seenLock);
    if (fresh) {
        core::log::writef(core::log::Channel::client,
                          core::log::Level::info,
                          "ev=title_music stage=event id=%08X object=%016llX title=%u dropped=%u",
                          static_cast<unsigned>(id),
                          static_cast<unsigned long long>(gameObject),
                          g_title.load(std::memory_order_relaxed) ? 1U : 0U,
                          dropped ? 1U : 0U);
    }
}

__declspec(noinline) std::uint32_t __fastcall post_event(std::uint32_t id,
                                                         std::uint64_t gameObject,
                                                         std::uint32_t flags,
                                                         void* callback,
                                                         void* cookie,
                                                         const void* externals,
                                                         std::uint32_t playingId) noexcept {
    hooking::CallGate::Scope call(g_gate);
    const PostEvent next = hooking::await_original(g_original);
    if (call.accepts_side_effects() && g_bootFlow.load(std::memory_order_acquire)) {
        const bool drop = g_ready.load(std::memory_order_acquire) && is_stock_title_music(id);
        if (drop) {
            // The BUNGIE logo: the theme starts where the stock music would have.
            g_title.store(true, std::memory_order_release);
        }
        note_event(id, gameObject, drop);
        if (drop) {
            return kInvalidPlayingId;
        }
    }
    return next(id, gameObject, flags, callback, cookie, externals, playingId);
}

/** The media engine's notifications: none is needed (the loop and the volume are driven from the thread). */
class Notify final : public IMFMediaEngineNotify {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (object == nullptr) {
            return E_POINTER;
        }
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify)) {
            *object = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_references; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG left = --m_references;
        if (left == 0) {
            delete this;
        }
        return left;
    }
    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR first, DWORD /*second*/) override {
        if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
            core::log::writef(core::log::Channel::client,
                              core::log::Level::warn,
                              "ev=title_music stage=play result=fail error=%llu",
                              static_cast<unsigned long long>(first));
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> m_references{1};
};

[[nodiscard]] HMODULE owning_module() noexcept {
    HMODULE module = nullptr;
    (void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR>(&owning_module),
                             &module);
    return module;
}

/** The embedded theme's bytes, owned by the module. */
[[nodiscard]] bool embedded_theme(const BYTE*& bytes, UINT& size) noexcept {
    const HMODULE module = owning_module();
    const HRSRC resource =
        module != nullptr ? FindResourceW(module, MAKEINTRESOURCEW(IDR_TITLE_THEME), RT_RCDATA) : nullptr;
    const HGLOBAL loaded = resource != nullptr ? LoadResource(module, resource) : nullptr;
    size = resource != nullptr ? SizeofResource(module, resource) : 0U;
    bytes = loaded != nullptr ? static_cast<const BYTE*>(LockResource(loaded)) : nullptr;
    return bytes != nullptr && size != 0U;
}

template <typename T> void release(T*& object) noexcept {
    if (object != nullptr) {
        object->Release();
        object = nullptr;
    }
}

/** The player thread: creates the engine, follows g_title with the volume, and ends with the boot flow. */
DWORD WINAPI play(void* /*unused*/) noexcept {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        core::log::write(core::log::Channel::client, core::log::Level::warn, "ev=title_music stage=mf result=fail");
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return 0;
    }
    IMFMediaEngineClassFactory* factory = nullptr;
    IMFAttributes* attributes = nullptr;
    IMFMediaEngine* engine = nullptr;
    IMFMediaEngineEx* engineEx = nullptr;
    IStream* memory = nullptr;
    IMFByteStream* stream = nullptr;
    auto* notify = new (std::nothrow) Notify();
    // The URL names the file, or for the embedded theme only gives the byte stream its type.
    BSTR url = SysAllocString(g_themeFromFile ? g_themePath.chars.data() : L"title_theme.mp3");
    const BYTE* bytes = nullptr;
    UINT size = 0;
    bool ready = notify != nullptr && url != nullptr
                 && SUCCEEDED(CoCreateInstance(CLSID_MFMediaEngineClassFactory,
                                               nullptr,
                                               CLSCTX_INPROC_SERVER,
                                               IID_PPV_ARGS(&factory)))
                 && SUCCEEDED(MFCreateAttributes(&attributes, 2))
                 && SUCCEEDED(attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify))
                 && SUCCEEDED(attributes->SetUINT32(MF_MEDIA_ENGINE_AUDIO_CATEGORY, AudioCategory_GameMedia))
                 && SUCCEEDED(factory->CreateInstance(MF_MEDIA_ENGINE_AUDIOONLY, attributes, &engine))
                 && SUCCEEDED(engine->SetLoop(TRUE)) && SUCCEEDED(engine->SetVolume(0.0));
    if (ready && g_themeFromFile) {
        ready = SUCCEEDED(engine->SetSource(url));
    } else if (ready) {
        memory = embedded_theme(bytes, size) ? SHCreateMemStream(bytes, size) : nullptr;
        ready = memory != nullptr && SUCCEEDED(MFCreateMFByteStreamOnStream(memory, &stream))
                && SUCCEEDED(engine->QueryInterface(IID_PPV_ARGS(&engineEx)))
                && SUCCEEDED(engineEx->SetSourceFromByteStream(stream, url));
    }
    core::log::writef(core::log::Channel::client,
                      ready ? core::log::Level::info : core::log::Level::warn,
                      "ev=title_music stage=engine result=%s source=%s",
                      ready ? "ok" : "fail",
                      g_themeFromFile ? "file" : "embedded");
    g_ready.store(ready, std::memory_order_release);
    double volume = 0.0;
    bool started = false;
    while (ready) {
        Sleep(kTickMs);
        const bool title = g_title.load(std::memory_order_acquire);
        const double target = title ? kVolume : 0.0;
        const double step =
            kVolume * static_cast<double>(kTickMs) / 1000.0 / (title ? kFadeInSeconds : kFadeOutSeconds);
        volume = volume < target ? (std::min)(target, volume + step) : (std::max)(target, volume - step);
        if (title && !started) {
            started = SUCCEEDED(engine->Play());
            g_playing.store(started, std::memory_order_release);
            core::log::writef(core::log::Channel::client,
                              started ? core::log::Level::info : core::log::Level::warn,
                              "ev=title_music stage=play result=%s",
                              started ? "ok" : "fail");
        }
        (void)engine->SetVolume(volume);
        if (started && !title && volume <= 0.0) {
            (void)engine->Pause();
            started = false;
            g_playing.store(false, std::memory_order_release);
            if (!g_bootFlow.load(std::memory_order_acquire)) {
                break;
            }
        }
    }
    g_ready.store(false, std::memory_order_release);
    g_playing.store(false, std::memory_order_release);
    if (engine != nullptr) {
        (void)engine->Shutdown();
    }
    release(engineEx);
    release(engine);
    release(stream);
    release(memory);
    release(attributes);
    release(factory);
    if (notify != nullptr) {
        notify->Release();
    }
    if (url != nullptr) {
        SysFreeString(url);
    }
    (void)MFShutdown();
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    core::log::write(core::log::Channel::client, core::log::Level::info, "ev=title_music stage=end result=ok");
    return 0;
}

} // namespace

bool install() noexcept {
    g_themeFromFile = core::path::artifact_file(kThemeFile, g_themePath)
                      && GetFileAttributesW(g_themePath.chars.data()) != INVALID_FILE_ATTRIBUTES;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    auto* const target = reinterpret_cast<std::byte*>(base + kPostEventRva);
    bool hooked = base != 0 && std::memcmp(target, kPostEventPrologue.data(), kPostEventPrologue.size()) == 0;
    if (hooked) {
        const hooking::detour::Spec spec{target, reinterpret_cast<void*>(&post_event)};
        hooked = hooking::detour::install(spec, g_handle);
    }
    if (hooked) {
        hooking::publish_original(g_original, reinterpret_cast<PostEvent>(g_handle.original));
        g_gate.accept();
    }
    // The theme plays without the hook too (over the stock music); the hook only silences.
    const HANDLE thread = CreateThread(nullptr, 0, &play, nullptr, 0, nullptr);
    if (thread != nullptr) {
        CloseHandle(thread);
    }
    core::log::writef(core::log::Channel::client,
                      hooked && thread != nullptr ? core::log::Level::info : core::log::Level::warn,
                      "ev=title_music stage=install hook=%s player=%s",
                      hooked ? "ok" : "fail",
                      thread != nullptr ? "ok" : "fail");
    return thread != nullptr;
}

void note_state(std::string_view name) noexcept {
    // The theme runs from the BUNGIE logo (or the title screen, if the stock music never posted) until the client
    // leaves the title screen; a later return to the title screen stays silent.
    if (!g_bootFlow.load(std::memory_order_acquire)) {
        return;
    }
    if (name == "bootflow:start") {
        g_titleSeen.store(true, std::memory_order_release);
        g_title.store(true, std::memory_order_release);
    } else if (g_titleSeen.load(std::memory_order_acquire)) {
        g_title.store(false, std::memory_order_release);
        g_bootFlow.store(false, std::memory_order_release);
    }
}

} // namespace sunrise::client::hooks::audio::title_music
