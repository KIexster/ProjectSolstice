/**
 * Project Solstice setup: finds the Destiny 2 folder, installs or updates the runtime and the launcher from the
 * release embedded in this executable, and adds shortcuts to the launcher.
 *
 * Usage: SolsticeSetup.exe [--game <Destiny 2 folder>] [--install] [--relaunch] [--test] [--screenshot <file.png>]
 * --relaunch opens the launcher and closes this window once the install succeeds (used by the launcher
 * --install starts at once; --test skips shortcuts and the remembered folder (for a scratch game folder);
 * --screenshot saves the window once it settles, then exits (the reproducible check for docs/TESTING.md).
 */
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
        return "Instalando… no cierres esta ventana.";
    case setup::Phase::done:
        return "Listo. Abre el launcher para comprobar tu cuenta de Steam y jugar.";
    case setup::Phase::failed:
        return "La instalación no terminó. Revisa el mensaje y vuelve a intentarlo.";
    case setup::Phase::ready:
        break;
    }
    if (!state.gameFound) {
        return "No se encontró Destiny 2: pulsa Elegir carpeta y selecciona la que tiene destiny2.exe.";
    }
    if (!state.version_ok()) {
        return "Esta copia del juego no es la build 86657.";
    }
    if (state.gameRunning) {
        return "Cierra Destiny 2 para instalar.";
    }
    if (state.installed_vs_package() == 1) {
        return "Ya tienes una versión más nueva instalada.";
    }
    return "Todo listo para instalar.";
}

Actions draw(const setup::Snapshot& state, const ui::Assets& assets, float scale) {
    Actions actions{};
    const std::string subtitle = "Instalador  ·  versión " + state.packageRelease;
    ui::begin_page(subtitle.c_str(), assets, scale);
    const bool busy = state.phase == setup::Phase::installing;

    if (ui::begin_card("folder", 104.0F * scale, scale)) {
        const float titleY = ImGui::GetCursorPosY();
        ui::card_title("CARPETA DE DESTINY 2");
        const float afterTitle = ImGui::GetCursorPosY();
        const float changeWidth = 150.0F * scale;
        ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - changeWidth, titleY - 4.0F * scale});
        ImGui::BeginDisabled(busy);
        if (ImGui::Button(state.gameFound ? "Cambiar carpeta" : "Elegir carpeta", {changeWidth, 0.0F})) {
            actions.chooseFolder = true;
        }
        ImGui::EndDisabled();
        ImGui::SetCursorPosY(afterTitle);
        const bool ok = state.gameFound && state.version_ok() && !state.gameRunning;
        ui::status_mark(ok, scale);
        ImGui::TextUnformatted(state.gameFound ? path_text(state.gameRoot).c_str() : "No encontrada");
        if (!state.gameFound) {
            ImGui::TextDisabled("Busqué en tus bibliotecas de Steam y en las carpetas habituales.");
        } else if (!state.version_ok()) {
            ImGui::TextDisabled("destiny2.exe es la versión %s; se necesita %s.",
                                state.gameVersion.empty() ? "desconocida" : state.gameVersion.c_str(), setup::kGameVersion);
        } else if (state.gameRunning) {
            ImGui::TextDisabled("Destiny 2 está abierto.");
        } else {
            ImGui::TextDisabled("Build 86657 correcta.");
        }
    }
    ImGui::EndChild();
    ui::card_gap(scale);

    if (ui::begin_card("contents", 184.0F * scale, scale)) {
        ui::card_title("SE INSTALARÁ");
        ImGui::Text("Project Solstice %s y su launcher", state.packageRelease.c_str());
        if (state.phase == setup::Phase::done) {
            ImGui::TextDisabled("Instalado correctamente en esta carpeta.");
        } else if (state.installedRelease.empty()) {
            ImGui::TextDisabled("Primera instalación en esta carpeta.");
        } else {
            ImGui::TextDisabled("Ahora tienes la %s. Tus ajustes, mods y cuenta se conservan.", state.installedRelease.c_str());
        }
        ImGui::BeginDisabled(busy || state.phase == setup::Phase::done);
        bool desktop = state.desktopShortcut;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {3.0F * scale, 3.0F * scale});
        const bool toggled = ImGui::Checkbox("Acceso directo en el escritorio (y siempre en el menú Inicio)", &desktop);
        ImGui::PopStyleVar();
        if (toggled) {
            actions.toggleDesktop = true;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Idioma del juego");
        ImGui::SameLine(0.0F, 12.0F * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.0F * scale, 5.0F * scale});
        if (const int picked = ui::language_combo("##setup-language", state.language, 240.0F * scale); picked >= 0) {
            actions.language = picked;
        }
        ImGui::PopStyleVar();
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    ui::card_gap(scale);

    const float buttonHeight = 52.0F * scale;
    const float footTop = ui::foot_y(buttonHeight, scale);
    const float logHeight = footTop - ImGui::GetCursorPosY() - 16.0F * scale;
    if (ui::begin_card("progress", logHeight, scale)) {
        ui::card_title("PROGRESO");
        if (state.log.empty() && state.error.empty()) {
            ImGui::TextDisabled("Antes de reemplazar nada se guarda una copia en .solstice\\release-backups.");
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
        if (ui::gold_button("ABRIR LAUNCHER", assets, {220.0F * scale, buttonHeight})) {
            actions.openLauncher = true;
        }
        ImGui::SameLine(0.0F, 12.0F * scale);
        if (ImGui::Button("Cerrar", {120.0F * scale, buttonHeight})) {
            actions.close = true;
        }
    } else {
        const int compare = state.installed_vs_package();
        const char* label = busy ? "INSTALANDO…" : compare == 2 ? "INSTALAR" : compare == 0 ? "REINSTALAR" : "ACTUALIZAR";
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
    std::filesystem::path gameRoot;
    launcher::host::Options options{L"ProjectSolsticeSetup", L"Instalar Project Solstice", {}};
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
        const Actions actions = draw(state, frame.assets, frame.scale);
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
                MessageBoxW(frame.window, L"Esa carpeta no tiene destiny2.exe. Elige la carpeta del juego.",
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
