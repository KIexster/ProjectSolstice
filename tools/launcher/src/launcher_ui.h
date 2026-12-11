#pragma once

#include <imgui.h>

#include "launcher_model.h"

namespace solstice::launcher::ui {

/** Fonts and the logo texture the window draws with. */
struct Assets final {
    ImFont* body{};
    ImFont* title{};
    ImFont* button{};
    ImTextureID logo{};
};

/** Applies the Project Solstice colours (Sunrise's gold-on-navy theme) at the given DPI scale. */
void apply_theme(float scale);

/** What the user asked for this frame. */
struct Actions final {
    bool play{};
    bool retry{};
    bool chooseFolder{};
};

/** Draws the whole launcher window for one frame. */
[[nodiscard]] Actions draw(const Snapshot& state, const Assets& assets, float scale);

} // namespace solstice::launcher::ui
