#pragma once

#include <Windows.h>

#include <filesystem>
#include <functional>

#include "launcher_ui.h"

namespace solstice::launcher::host {

/** What each frame gets: the window (for dialogs), the DPI scale and the fonts and logo. */
struct Frame final {
    HWND window{};
    float scale{1.0F};
    const ui::Assets& assets;
};

struct Options final {
    const wchar_t* className{};
    const wchar_t* title{};
    /** When set, the window is saved here as a PNG once a frame reports it settled (or after 20 s), then closes. */
    std::filesystem::path screenshot;
    /** No system frame: the page draws its own title bar (rounded corners on Windows 11). */
    bool borderless{};
};

/** Uploads a new profile picture only when the account snapshot changes. Render thread only. */
[[nodiscard]] ImTextureID avatar_texture(const std::shared_ptr<const SteamAvatar>& image);

/** Starts moving the window as if its title bar were dragged. */
void begin_drag(HWND window);

/**
 * Opens the DPI-scaled Project Solstice window and calls frame once per frame between ImGui's NewFrame and Render.
 * @param frame Draws the frame; returns true when the content has settled (used by the screenshot option).
 * @return 0 on a normal close or a saved screenshot, 1 when the window could not open, 3 when the screenshot failed.
 */
int run(HINSTANCE instance, int show, const Options& options, const std::function<bool(const Frame&)>& frame);

} // namespace solstice::launcher::host
