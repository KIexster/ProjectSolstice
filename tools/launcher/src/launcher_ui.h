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

// Building blocks shared with the setup program, so both windows look the same.

/** Starts the full-window page: the glow, the logo column with subtitle under the name, and the right column. */
void begin_page(const char* subtitle, const Assets& assets, float scale);
/** Closes what begin_page opened. */
void end_page();
/** A bordered card of the given height; always pair with ImGui::EndChild(). */
[[nodiscard]] bool begin_card(const char* id, float height, float scale);
/** The gold heading of a card. */
void card_title(const char* text);
/** The space between two cards. */
void card_gap(float scale);
/** A green tick (ok) or a red cross, followed by SameLine. */
void status_mark(bool ok, float scale);
/** The large gold button. */
[[nodiscard]] bool gold_button(const char* label, const Assets& assets, ImVec2 size);
/** Wrapped red text. */
void error_text(const char* text);
/** The y where the status line above the foot buttons starts. */
[[nodiscard]] float foot_y(float buttonHeight, float scale);

/** Draws the whole launcher window for one frame. */
[[nodiscard]] Actions draw(const Snapshot& state, const Assets& assets, float scale);

} // namespace solstice::launcher::ui
