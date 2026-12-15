/**
 * Project Solstice setup: finds the Destiny 2 folder, installs or updates the runtime and the launcher from the
 * release embedded in this executable, and adds shortcuts to the launcher.
 *
 * Usage: SolsticeSetup.exe [--game <Destiny 2 folder>] [--install] [--relaunch] [--test] [--screenshot <file.png>]
 * --relaunch opens the launcher and closes this window once the install succeeds (used by the launcher
 * --install starts at once; --test skips shortcuts and the remembered folder (for a scratch game folder);
 * --screenshot saves the window once it settles, then exits (the reproducible check for docs/TESTING.md).
 */
#include "interface_language.h"
#include <Windows.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>

#include "game_language.h"
#include "gui_host.h"
#include "launcher_model.h"
#include "launcher_ui.h"
#include "setup_model.h"
#include "setup_release.h"

namespace {

namespace launcher = solstice::launcher;
using solstice::launcher::tr;
namespace setup = solstice::launcher::setup;
namespace ui = solstice::launcher::ui;

struct Actions final {
    bool install{};
    bool chooseFolder{};
    bool openLauncher{};
    bool close{};
    bool toggleDesktop{};
    int language{-1};
};

[[nodiscard]] std::string path_text(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {reinterpret_cast<const char*>(text.c_str()), text.size()};
}

/** Why Install is disabled, or what happened; one line above the buttons. */
[[nodiscard]] std::string status_line(const setup::Snapshot& state) {
    switch (state.phase) {
    case setup::Phase::installing:
        return tr("Instalando… no cierres esta ventana.", "Installing… Keep this window open.");
    case setup::Phase::done:
        return tr("Listo. Abre el launcher para comprobar tu cuenta de Steam y jugar.", "Done. Open the launcher to verify your Steam account and play.");
    case setup::Phase::failed:
        return tr("La instalación no terminó. Revisa el mensaje y vuelve a intentarlo.", "Installation failed. Review the message and try again.");
    case setup::Phase::ready:
        break;
    }
    if (!state.gameFound) {
        return tr("No se encontró Destiny 2: pulsa Elegir carpeta y selecciona la que tiene destiny2.exe.", "Destiny 2 not found. Select Choose folder and locate the folder containing destiny2.exe.");
    }
    if (!state.version_ok()) {
        return tr("Esta copia del juego no es la build 86657.", "This copy of Destiny 2 is not build 86657.");
    }
    if (state.gameRunning) {
        return tr("Cierra Destiny 2 para instalar.", "Close Destiny 2 before installing.");
    }
    if (state.installed_vs_package() == 1) {
        return tr("Ya tienes una versión más nueva instalada.", "A newer version is already installed.");
    }
    return tr("Todo listo para instalar.", "Ready to install.");
}

Actions draw(const setup::Snapshot& state, const ui::Assets& assets, float scale) {
    Actions actions{};
    const std::string subtitle = std::string(SETUP_NIGHTLY ? "Nightly  ·  " : "Stable  ·  ") + state.packageRelease;
    ui::begin_page(subtitle.c_str(), assets, scale);
    const bool busy = state.phase == setup::Phase::installing;

    if (ui::begin_card("folder", 104.0F * scale, scale)) {
        const float titleY = ImGui::GetCursorPosY();
        ui::card_title(tr("CARPETA DE DESTINY 2", "DESTINY 2 FOLDER"));
        const float afterTitle = ImGui::GetCursorPosY();
        const float changeWidth = 150.0F * scale;
        ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - changeWidth, titleY - 4.0F * scale});
        ImGui::BeginDisabled(busy);
        if (ImGui::Button(state.gameFound ? tr("Cambiar carpeta", "Change folder") : tr("Elegir carpeta", "Choose folder"), {changeWidth, 0.0F})) {
            actions.chooseFolder = true;
        }
        ImGui::EndDisabled();
        ImGui::SetCursorPosY(afterTitle);
        const bool ok = state.gameFound && state.version_ok() && !state.gameRunning;
        ui::status_mark(ok, scale);
        ImGui::TextUnformatted(state.gameFound ? path_text(state.gameRoot).c_str() : tr("No encontrada", "Not found"));
        if (!state.gameFound) {
            ImGui::TextDisabled(tr("Busqué en tus bibliotecas de Steam y en las carpetas habituales.", "Searched your Steam libraries and common installation folders."));
        } else if (!state.version_ok()) {
            ImGui::TextDisabled(tr("destiny2.exe es la versión %s; se necesita %s.", "destiny2.exe version %s. Version %s required."),
                                state.gameVersion.empty() ? tr("desconocida", "unknown") : state.gameVersion.c_str(), setup::kGameVersion);
        } else if (state.gameRunning) {
            ImGui::TextDisabled(tr("Destiny 2 está abierto.", "Destiny 2 is running."));
        } else {
            ImGui::TextDisabled(tr("Build 86657 correcta.", "Build 86657 verified."));
        }
    }
    ImGui::EndChild();
    ui::card_gap(scale);

    if (ui::begin_card("contents", 184.0F * scale, scale)) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.0F * scale, 5.0F * scale});
        ui::card_title(tr("SE INSTALARÁ", "INSTALLATION"));
        const std::string_view component(SETUP_COMPONENT);
        if (component == "Launcher") {
            ImGui::TextUnformatted("Launcher " SETUP_LAUNCHER_VERSION);
        } else if (component == "Solstice") {
            ImGui::TextUnformatted("Solstice " SETUP_SOLSTICE_VERSION);
        } else {
            ImGui::TextUnformatted("Solstice " SETUP_SOLSTICE_VERSION "  ·  Launcher " SETUP_LAUNCHER_VERSION);
        }
        if (state.phase == setup::Phase::done) {
            ImGui::TextDisabled(tr("Instalado correctamente en esta carpeta.", "Installed successfully in this folder."));
        } else if (state.installedRelease.empty()) {
            ImGui::TextDisabled(tr("Primera instalación en esta carpeta.", "First installation in this folder."));
        } else {
            ImGui::TextDisabled(tr("Ahora tienes la %s. Tus ajustes, mods y cuenta se conservan.", "Currently installed: %s. Settings, mods and account data will be kept."), state.installedRelease.c_str());
        }
        if (component == "Setup") {
            ImGui::BeginDisabled(busy || state.phase == setup::Phase::done);
            bool desktop = state.desktopShortcut;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {3.0F * scale, 3.0F * scale});
            const bool toggled = ImGui::Checkbox(tr("Acceso directo en el escritorio (y siempre en el menú Inicio)", "Create a desktop shortcut (a Start menu shortcut is always created)"), &desktop);
            ImGui::PopStyleVar();
            if (toggled) {
                actions.toggleDesktop = true;
            }
            const float gap = 20.0F * scale;
            const float column = (ImGui::GetContentRegionAvail().x - gap) * 0.5F;
            const float second = ImGui::GetCursorPosX() + column + gap;
            ImGui::TextUnformatted(tr("Idioma del launcher", "Launcher language"));
            ImGui::SameLine(second);
            ImGui::TextUnformatted(tr("Idioma del juego", "Game language"));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0F * scale, 5.0F * scale});
            ui::interface_language_combo(column, false);
            ImGui::SameLine(second);
            if (const int picked = ui::language_combo("##setup-language", state.language, column); picked >= 0) {
                actions.language = picked;
            }
            ImGui::PopStyleVar(2);
            ImGui::EndDisabled();
        } else {
            ImGui::TextDisabled(tr("Se conserva el otro componente y tus ajustes.", "Your other component and settings will be preserved."));
        }
    }
    ImGui::EndChild();
    ui::card_gap(scale);

    const float buttonHeight = 52.0F * scale;
    const float footTop = ui::foot_y(buttonHeight, scale);
    const float logHeight = footTop - ImGui::GetCursorPosY() - 16.0F * scale;
    if (ui::begin_card("progress", logHeight, scale)) {
        ui::card_title(tr("PROGRESO", "PROGRESS"));
        if (state.log.empty() && state.error.empty()) {
            ImGui::TextDisabled(tr("Antes de reemplazar nada se guarda una copia en .solstice\\release-backups.", "Files are backed up in .solstice\\release-backups before replacement."));
        } else {
            ImGui::BeginChild("log", {0.0F, 0.0F}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            for (const auto& line : state.log) {
                ImGui::TextWrapped("%s", line.c_str());
            }
            ImGui::PopStyleColor();
            if (!state.error.empty()) {
                ui::error_text(state.error.c_str());
            }
            if (busy || !state.error.empty()) {
                ImGui::SetScrollHereY(1.0F);
            }
            ImGui::EndChild();
        }
    }
    ImGui::EndChild();

    ImGui::SetCursorPosY(footTop);
    ImGui::TextDisabled("%s", status_line(state).c_str());
    if (state.phase == setup::Phase::done) {
        if (ui::gold_button(tr("ABRIR LAUNCHER", "OPEN LAUNCHER"), assets, {220.0F * scale, buttonHeight})) {
            actions.openLauncher = true;
        }
        ImGui::SameLine(0.0F, 12.0F * scale);
        if (ImGui::Button(tr("Cerrar", "Close"), {120.0F * scale, buttonHeight})) {
            actions.close = true;
        }
    } else {
        const int compare = state.installed_vs_package();
        const char* label = busy ? tr("INSTALANDO…", "INSTALLING…") : compare == 2 ? tr("INSTALAR", "INSTALL") : compare == 0 && std::string_view(SETUP_COMPONENT) == "Setup" ? tr("REINSTALAR", "REINSTALL") : tr("ACTUALIZAR", "UPDATE");
        ImGui::BeginDisabled(!state.can_install() && state.phase != setup::Phase::failed);
        if (ui::gold_button(label, assets, {220.0F * scale, buttonHeight})) {
            actions.install = true;
        }
        ImGui::EndDisabled();
    }
    ui::end_page();
    return actions;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE /*previous*/, PWSTR /*commandLine*/, int show) {
    launcher::load_interface_language();
    std::filesystem::path gameRoot;
    launcher::host::Options options{L"ProjectSolsticeSetup", tr(L"Instalar Project Solstice", L"Install Project Solstice"), {}};
    bool autoInstall = false;
    bool testMode = false;
    bool relaunch = false;
    bool relaunched = false;
    for (int index = 1; index < __argc; ++index) {
        const std::wstring_view option = __wargv[index];
        const bool hasValue = index + 1 < __argc;
        if (option == L"--game" && hasValue) {
            gameRoot = __wargv[++index];
        } else if (option == L"--screenshot" && hasValue) {
            options.screenshot = __wargv[++index];
        } else if (option == L"--install") {
            autoInstall = true;
        } else if (option == L"--test") {
            testMode = true;
        } else if (option == L"--relaunch") {
            relaunch = true;
        }
    }
    if (gameRoot.empty()) {
        gameRoot = launcher::find_game_root();
    }
    setup::Model model(gameRoot, SOLSTICE_SETUP_RELEASE, testMode);
    if (autoInstall) {
        model.start_install();
    }
    auto lastRefresh = std::chrono::steady_clock::now();
    const int result = launcher::host::run(instance, show, options, [&](const launcher::host::Frame& frame) {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastRefresh > std::chrono::seconds(2)) {
            model.refresh();
            lastRefresh = now;
        }
        const setup::Snapshot state = model.snapshot();
        const auto before = launcher::interfaceLanguage.load();
        const Actions actions = draw(state, frame.assets, frame.scale);
        if (before != launcher::interfaceLanguage.load()) {
            SetWindowTextW(frame.window, tr(L"Instalar Project Solstice", L"Install Project Solstice"));
        }
        if (actions.language >= 0) {
            model.set_language(launcher::game_languages()[static_cast<std::size_t>(actions.language)].token);
        }
        if (relaunch && state.phase == setup::Phase::done && !relaunched) {
            relaunched = true;
            model.open_launcher();
            PostMessageW(frame.window, WM_CLOSE, 0, 0);
        }
        if (actions.toggleDesktop) {
            model.set_desktop_shortcut(!state.desktopShortcut);
        }
        if (actions.install) {
            if (state.phase == setup::Phase::failed) {
                (void)model.set_game_root(state.gameRoot);
            }
            model.start_install();
        }
        if (actions.chooseFolder) {
            const std::filesystem::path chosen = launcher::pick_folder(frame.window);
            if (!chosen.empty() && !model.set_game_root(chosen)) {
                MessageBoxW(frame.window, tr(L"Esa carpeta no tiene destiny2.exe. Elige la carpeta del juego.", L"That folder does not contain destiny2.exe. Choose the game folder."),
                            L"Project Solstice", MB_OK | MB_ICONWARNING);
            }
        }
        if (actions.openLauncher) {
            model.open_launcher();
        }
        if (actions.openLauncher || actions.close) {
            PostMessageW(frame.window, WM_CLOSE, 0, 0);
        }
        // Settled: idle without --install, or the install has finished either way.
        return autoInstall ? (state.phase == setup::Phase::done || state.phase == setup::Phase::failed)
                           : state.phase != setup::Phase::installing;
    });
    return result;
}
