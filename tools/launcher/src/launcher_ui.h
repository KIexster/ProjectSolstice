#pragma once

#include <imgui.h>

#include <string>

#include "launcher_model.h"

namespace solstice::launcher::ui {

/** Fonts and the logo texture the window draws with. */
struct Assets final {
    ImFont* body{};
    ImFont* title{};
    ImFont* button{};
    /** Light display face for the large title. */
    ImFont* display{};
    /** Small bold face for captions and tags. */
    ImFont* caption{};
    /** Semibold face for row headings. */
    ImFont* strong{};
    ImTextureID logo{};
    ImTextureID avatar{};
    bool capture{};
};

/** Applies the Project Solstice colours (Sunrise's gold-on-navy theme) at the given DPI scale. */
void apply_theme(float scale);

/** What the user asked for this frame. */
struct Actions final {
    bool play{};
    bool retry{};
    bool steamLogin{};
    bool steamLogout{};
    bool chooseFolder{};
    bool minimize{};
    bool close{};
    /** The user pressed on an empty part of the title bar: move the window. */
    bool drag{};
    bool openBackups{};
    /** Index in game_languages() the user picked, or -1. */
    int language{-1};
    /** The in-game name choice changed: save useSteamName and customName. */
    bool setPlayerName{};
    bool useSteamName{true};
    std::string customName;
    bool checkCampaigns{};
    bool importCampaigns{};
    bool checkUpdates{};
    bool update{};
    bool toggleStartupCheck{};
    bool changePreferences{};
    update::Preferences preferences;
    update::Choice component{update::Choice::automatic};
    /** Mods page: the mod to switch, and to which state. */
    std::string modToggle;
    bool modEnable{};
    bool hideModWarning{};
    bool restoreModWarning{};
    std::string modRemove;
    bool modInstallZip{};
    bool modInstallFolder{};
    bool openMods{};
    bool refreshMods{};
};

/** Setup defers saving the choice until installation succeeds. */
void interface_language_combo(float width, bool persist);

/** A combo box listing the game's languages; returns the picked index or -1. */
[[nodiscard]] int language_combo(const char* id, const std::string& token, float width);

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

/** Opens a page: 0 Play, 1 Expansions, 2 Installation, 3 Mods, 4 Settings, 5 News (for --tab). */
void set_page(int page);

/** Draws the whole launcher window for one frame. */
[[nodiscard]] Actions draw(const Snapshot& state, const Assets& assets, float scale);

} // namespace solstice::launcher::ui
