/**
 * Project Solstice launcher window (phase 2): Steam account, required expansions, installed release and Play.
 *
 * Usage: SolsticeLauncher.exe [--game <Destiny 2 folder>] [--simulate missing|nosteam] [--screenshot <file.png>]
 * --simulate shows a fixed test state with Play disabled; --screenshot saves the window once the check settles, then
 * exits (the reproducible check for docs/TESTING.md).
 */
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wincodec.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include "launcher_model.h"
#include "launcher_resources.h"
#include "launcher_ui.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

namespace {

namespace launcher = solstice::launcher;

constexpr int kWidth = 960;
constexpr int kHeight = 600;
constexpr float kBodySize = 17.0F;
constexpr float kTitleSize = 25.0F;
constexpr float kButtonSize = 20.0F;
/** --screenshot waits at most this long for the Steam check before it captures anyway. */
constexpr auto kScreenshotTimeout = std::chrono::seconds(20);

ID3D11Device* g_device{};
ID3D11DeviceContext* g_context{};
IDXGISwapChain* g_swapChain{};
ID3D11RenderTargetView* g_target{};

template <typename T> void release(T*& object) {
    if (object != nullptr) {
        object->Release();
        object = nullptr;
    }
}

void create_target() {
    ID3D11Texture2D* back = nullptr;
    if (SUCCEEDED(g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        (void)g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}

[[nodiscard]] bool create_device(HWND window) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level{};
    HRESULT result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                                   D3D11_SDK_VERSION, &desc, &g_swapChain, &g_device, &level, &g_context);
    if (result == DXGI_ERROR_UNSUPPORTED) {
        result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                               &desc, &g_swapChain, &g_device, &level, &g_context);
    }
    if (FAILED(result)) {
        return false;
    }
    create_target();
    return g_target != nullptr;
}

void destroy_device() {
    release(g_target);
    release(g_swapChain);
    release(g_context);
    release(g_device);
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam) != 0) {
        return 1;
    }
    switch (message) {
    case WM_SIZE:
        if (g_device != nullptr && wParam != SIZE_MINIMIZED) {
            release(g_target);
            (void)g_swapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            create_target();
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0U) == SC_KEYMENU) {
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

/** Decodes the embedded logo PNG into a shader resource the window can draw. */
[[nodiscard]] ID3D11ShaderResourceView* load_logo(IWICImagingFactory* factory) {
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(IDR_LAUNCHER_LOGO), RT_RCDATA);
    const HGLOBAL loaded = resource != nullptr ? LoadResource(module, resource) : nullptr;
    const auto* bytes = loaded != nullptr ? static_cast<const BYTE*>(LockResource(loaded)) : nullptr;
    const DWORD size = resource != nullptr ? SizeofResource(module, resource) : 0U;
    if (bytes == nullptr || size == 0U) {
        return nullptr;
    }
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    ID3D11ShaderResourceView* view = nullptr;
    UINT width = 0;
    UINT height = 0;
    if (SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes), size))
        && SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder))
        && SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter))
        && SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                           WICBitmapPaletteTypeCustom))
        && SUCCEEDED(converter->GetSize(&width, &height))) {
        std::string pixels(static_cast<std::size_t>(width) * height * 4U, '\0');
        if (SUCCEEDED(converter->CopyPixels(nullptr, width * 4U, static_cast<UINT>(pixels.size()),
                                            reinterpret_cast<BYTE*>(pixels.data())))) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const D3D11_SUBRESOURCE_DATA data{pixels.data(), width * 4U, 0};
            ID3D11Texture2D* texture = nullptr;
            if (SUCCEEDED(g_device->CreateTexture2D(&desc, &data, &texture))) {
                (void)g_device->CreateShaderResourceView(texture, nullptr, &view);
                texture->Release();
            }
        }
    }
    release(converter);
    release(frame);
    release(decoder);
    release(stream);
    return view;
}

/** Saves the back buffer as a PNG (for the --screenshot check). */
[[nodiscard]] bool save_screenshot(IWICImagingFactory* factory, const std::filesystem::path& file) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    back->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    bool saved = false;
    if (SUCCEEDED(g_device->CreateTexture2D(&desc, nullptr, &staging))) {
        g_context->CopyResource(staging, back);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
            IWICStream* stream = nullptr;
            IWICBitmapEncoder* encoder = nullptr;
            IWICBitmapFrameEncode* frame = nullptr;
            // The PNG encoder takes BGRA; the back buffer is RGBA, so the rows are copied with red and blue swapped.
            std::string pixels(static_cast<std::size_t>(desc.Width) * desc.Height * 4U, '\0');
            for (UINT row = 0; row < desc.Height; ++row) {
                const auto* source = static_cast<const unsigned char*>(mapped.pData) + static_cast<std::size_t>(row) * mapped.RowPitch;
                auto* target = reinterpret_cast<unsigned char*>(pixels.data()) + static_cast<std::size_t>(row) * desc.Width * 4U;
                for (UINT column = 0; column < desc.Width; ++column) {
                    target[column * 4U + 0U] = source[column * 4U + 2U];
                    target[column * 4U + 1U] = source[column * 4U + 1U];
                    target[column * 4U + 2U] = source[column * 4U + 0U];
                    target[column * 4U + 3U] = 255U;
                }
            }
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
            saved = SUCCEEDED(factory->CreateStream(&stream))
                    && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE))
                    && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
                    && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
                    && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr))
                    && SUCCEEDED(frame->SetSize(desc.Width, desc.Height)) && SUCCEEDED(frame->SetPixelFormat(&format))
                    && IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)
                    && SUCCEEDED(frame->WritePixels(desc.Height, desc.Width * 4U, static_cast<UINT>(pixels.size()),
                                                    reinterpret_cast<BYTE*>(pixels.data())))
                    && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
            release(frame);
            release(encoder);
            release(stream);
            g_context->Unmap(staging, 0);
        }
        staging->Release();
    }
    back->Release();
    return saved;
}

[[nodiscard]] ImFont* add_font(const wchar_t* fileName, float size) {
    wchar_t windows[MAX_PATH]{};
    const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (length == 0U || length >= MAX_PATH) {
        return nullptr;
    }
    const std::filesystem::path font = std::filesystem::path(windows) / L"Fonts" / fileName;
    std::error_code error;
    if (!std::filesystem::exists(font, error)) {
        return nullptr;
    }
    const std::u8string path = font.u8string();
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(path.c_str()), size);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE /*previous*/, PWSTR /*commandLine*/, int show) {
    std::filesystem::path gameRoot;
    std::filesystem::path screenshot;
    launcher::Simulation simulation = launcher::Simulation::none;
    for (int index = 1; index + 1 < __argc; index += 2) {
        const std::wstring_view option = __wargv[index];
        const wchar_t* value = __wargv[index + 1];
        if (option == L"--game") {
            gameRoot = value;
        } else if (option == L"--screenshot") {
            screenshot = value;
        } else if (option == L"--simulate") {
            const std::wstring_view state = value;
            simulation = state == L"missing" ? launcher::Simulation::missing
                         : state == L"nosteam" ? launcher::Simulation::noSteam
                                               : launcher::Simulation::none;
        }
    }
    if (gameRoot.empty()) {
        gameRoot = launcher::find_game_root();
    }

    ImGui_ImplWin32_EnableDpiAwareness();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* wic = nullptr;
    (void)CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));

    WNDCLASSEXW windowClass{sizeof(windowClass)};
    windowClass.style = CS_CLASSDC;
    windowClass.lpfnWndProc = window_proc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_LAUNCHER_ICON));
    windowClass.lpszClassName = L"ProjectSolsticeLauncher";
    RegisterClassExW(&windowClass);
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT frame{0, 0, static_cast<LONG>(kWidth * scale), static_cast<LONG>(kHeight * scale)};
    AdjustWindowRectEx(&frame, style, FALSE, 0);
    const HWND window = CreateWindowExW(0, windowClass.lpszClassName, L"Project Solstice", style, CW_USEDEFAULT,
                                        CW_USEDEFAULT, frame.right - frame.left, frame.bottom - frame.top, nullptr,
                                        nullptr, instance, nullptr);
    if (window == nullptr || !create_device(window)) {
        destroy_device();
        return 1;
    }
    ShowWindow(window, show);
    UpdateWindow(window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    launcher::ui::Assets assets{};
    assets.body = add_font(L"segoeui.ttf", kBodySize * scale);
    assets.title = add_font(L"segoeuib.ttf", kTitleSize * scale);
    assets.button = add_font(L"segoeuib.ttf", kButtonSize * scale);
    if (assets.body == nullptr) {
        assets.body = io.Fonts->AddFontDefault();
    }
    if (assets.title == nullptr) {
        assets.title = assets.body;
    }
    if (assets.button == nullptr) {
        assets.button = assets.body;
    }
    launcher::ui::apply_theme(scale);
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(g_device, g_context);
    ID3D11ShaderResourceView* logo = wic != nullptr ? load_logo(wic) : nullptr;
    assets.logo = reinterpret_cast<ImTextureID>(logo);

    launcher::Model model(gameRoot, simulation);
    model.start_check();
    const auto started = std::chrono::steady_clock::now();
    auto lastRefresh = started;
    int frames = 0;
    bool done = false;
    int exitCode = 0;
    while (!done) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) {
                done = true;
            }
        }
        if (done) {
            break;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - lastRefresh > std::chrono::seconds(2)) {
            model.refresh_game();
            lastRefresh = now;
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        const launcher::Snapshot state = model.snapshot();
        const launcher::ui::Actions actions = launcher::ui::draw(state, assets, scale);
        ImGui::Render();
        const float clear[4] = {0.035F, 0.040F, 0.075F, 1.0F};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        ++frames;
        const bool settled = state.phase == launcher::CheckPhase::done || state.phase == launcher::CheckPhase::failed;
        if (!screenshot.empty() && frames > 30 && (settled || now - started > kScreenshotTimeout)) {
            exitCode = wic != nullptr && save_screenshot(wic, screenshot) ? 0 : 3;
            done = true;
        }
        (void)g_swapChain->Present(1, 0);
        if (actions.retry) {
            model.start_check();
        }
        if (actions.play) {
            model.play();
        }
        if (actions.chooseFolder) {
            const std::filesystem::path chosen = launcher::pick_folder(window);
            if (!chosen.empty() && !model.set_game_root(chosen)) {
                MessageBoxW(window, L"Esa carpeta no tiene destiny2.exe. Elige la carpeta del juego.", L"Project Solstice",
                            MB_OK | MB_ICONWARNING);
            }
        }
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release(logo);
    destroy_device();
    DestroyWindow(window);
    UnregisterClassW(windowClass.lpszClassName, instance);
    release(wic);
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return exitCode;
}
