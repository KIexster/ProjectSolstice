/**
 * Project Solstice launcher window: Steam account, required expansions, installed release and Play.
 *
 * Usage: SolsticeLauncher.exe [--game <Destiny 2 folder>] [--simulate missing|nosteam] [--tab play|expansions|install]
 *        [--update-feed <URL or local JSON>] [--screenshot <file.png>]
 * --simulate shows a fixed test state with Play disabled; --screenshot saves the window once the check settles, then
 * exits (the reproducible check for docs/TESTING.md).
 */
#include "interface_language.h"
#include <Windows.h>
#include <shellapi.h>

#include <chrono>
#include <filesystem>
#include <string_view>

#include "game_language.h"
#include "gui_host.h"
#include "launcher_model.h"
#include "launcher_ui.h"
#include "update_client.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE /*previous*/, PWSTR /*commandLine*/, int show) {
    namespace launcher = solstice::launcher;
    using solstice::launcher::tr;
    launcher::load_interface_language();
    std::filesystem::path gameRoot;
    launcher::host::Options options{L"ProjectSolsticeLauncher", L"Project Solstice", {}, true};
    launcher::Simulation simulation = launcher::Simulation::none;
    std::wstring feed = launcher::update::kDefaultFeed;
    bool autoUpdate = false;
    std::wstring model_setup_extra;
    for (int index = 1; index + 1 < __argc; index += 2) {
        const std::wstring_view option = __wargv[index];
        const wchar_t* value = __wargv[index + 1];
        if (option == L"--game") {
            gameRoot = value;
        } else if (option == L"--screenshot") {
            options.screenshot = value;
        } else if (option == L"--auto-update") {
            // Test only: starts the update as soon as one is found; the value is passed on to the setup.
            autoUpdate = true;
            model_setup_extra = std::wstring(L" ") + value;
        } else if (option == L"--update-feed") {
            feed = value;
        } else if (option == L"--tab") {
            const std::wstring_view page = value;
            launcher::ui::set_page(page == L"expansions" ? 1 : page == L"install" ? 2 : page == L"mods" ? 3 : page == L"settings" ? 4 : page == L"news" ? 5 : page == L"campaigns" ? 6 : 0);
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
    launcher::Model model(gameRoot, simulation);
    model.set_setup_arguments(model_setup_extra);
    model.start_check();
    if ((simulation == launcher::Simulation::none || feed != launcher::update::kDefaultFeed) && model.snapshot().checkAtStartup) {
        model.start_update_check(feed);
    }
    auto lastRefresh = std::chrono::steady_clock::now();
    int modTicks = 0;
    return launcher::host::run(instance, show, options, [&](const launcher::host::Frame& frame) {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastRefresh > std::chrono::seconds(2)) {
            model.refresh_game();
            if (++modTicks % 3 == 0) {
                model.refresh_mods();
            }
            lastRefresh = now;
        }
        const launcher::Snapshot state = model.snapshot();
        auto assets = frame.assets;
        assets.avatar = launcher::host::avatar_texture(state.phase == launcher::CheckPhase::done ? state.report.avatar : nullptr);
        const launcher::ui::Actions actions = launcher::ui::draw(state, assets, frame.scale);
        if (actions.drag) {
            launcher::host::begin_drag(frame.window);
        }
        if (actions.minimize) {
            ShowWindow(frame.window, SW_MINIMIZE);
        }
        if (actions.close) {
            PostMessageW(frame.window, WM_CLOSE, 0, 0);
        }
        if (actions.openBackups && state.gameFound) {
            const std::filesystem::path backups = state.gameRoot / L".solstice" / L"release-backups";
            std::error_code error;
            const std::filesystem::path target = std::filesystem::exists(backups, error) ? backups : state.gameRoot;
            ShellExecuteW(frame.window, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (!actions.modToggle.empty()) {
            model.set_mod_enabled(actions.modToggle, actions.modEnable);
        }
        if (!actions.modRemove.empty()) {
            model.remove_mod(actions.modRemove);
        }
        if (actions.hideModWarning || actions.restoreModWarning) {
            model.set_mod_warning_hidden(actions.hideModWarning);
        }
        if (actions.modInstallZip) {
            if (const std::filesystem::path zip = launcher::pick_zip(frame.window); !zip.empty()) {
                model.install_mod(zip);
            }
        }
        if (actions.modInstallFolder) {
            if (const std::filesystem::path folder = launcher::pick_folder(frame.window); !folder.empty()) {
                model.install_mod(folder);
            }
        }
        if (actions.openMods && state.gameFound) {
            const std::filesystem::path folder = launcher::mods::mods_folder(state.gameRoot);
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            ShellExecuteW(frame.window, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (actions.setPlayerName) {
            model.set_player_name(actions.useSteamName, actions.customName);
        }
        if (actions.language >= 0) {
            model.set_language(launcher::game_languages()[static_cast<std::size_t>(actions.language)].token);
        }
        if (actions.toggleStartupCheck && !model.set_check_at_startup(!state.checkAtStartup)) {
            MessageBoxW(frame.window, tr(L"No se pudo guardar la preferencia.", L"Could not save this preference."),
                        L"Project Solstice", MB_OK | MB_ICONWARNING);
        }
        if (actions.changePreferences) {
            if (!model.change_preferences(actions.preferences)) {
                MessageBoxW(frame.window, tr(L"No se pudo guardar el ajuste de actualizaciones.", L"Could not save update settings."),
                            L"Project Solstice", MB_OK | MB_ICONWARNING);
            } else if (state.updates.nightly != actions.preferences.nightly && state.checkAtStartup
                       && simulation == launcher::Simulation::none) {
                model.start_update_check(feed);
            }
        }
        if (actions.checkCampaigns) {
            model.check_campaigns();
        }
        if (actions.importCampaigns) {
            const auto source = launcher::pick_folder(frame.window, true);
            if (!source.empty()) {
                model.check_campaigns(source);
            }
        }
        if (actions.checkUpdates) {
            model.start_update_check(feed);
        }
        if (actions.update || (autoUpdate && state.updatePhase == launcher::UpdatePhase::available)) {
            model.start_update(actions.component);
        } else if (!actions.changePreferences && !actions.checkUpdates && state.updates.autoDownload && !state.prefetched
                   && state.gameFound && state.updatePhase == launcher::UpdatePhase::available) {
            model.start_update(launcher::update::Choice::automatic, true);
        }
        if (state.updatePhase == launcher::UpdatePhase::starting) {
            PostMessageW(frame.window, WM_CLOSE, 0, 0);
        }
        if ((actions.steamLogin || actions.steamLogout) && !state.gameRunning
            && state.phase != launcher::CheckPhase::running) {
            const wchar_t* instructions = actions.steamLogout
                ? tr(L"En Steam, abre el menú de tu perfil y confirma el cierre de sesión.", L"In Steam, open your profile menu and confirm sign-out.")
                : state.phase == launcher::CheckPhase::done
                    ? tr(L"En Steam, abre el menú de tu perfil y selecciona Cambiar de cuenta.", L"In Steam, open your profile menu and select Change Account.")
                    : tr(L"Inicia sesión en el cliente de Steam.", L"Sign in using the Steam client.");
            const std::wstring message = std::wstring(instructions)
                + tr(L"\n\nSolstice olvidará los datos de la cuenta actual. Al volver, pulsa Verificar para actualizar tu perfil y tus expansiones.\n\n¿Abrir Steam?", L"\n\nSolstice will clear the current profile. When you return, select Verify to refresh your account and expansions.\n\nOpen Steam?");
            if (MessageBoxW(frame.window, message.c_str(), L"Project Solstice · Steam",
                            MB_OKCANCEL | MB_ICONINFORMATION) == IDOK) {
                if (simulation != launcher::Simulation::none) {
                    model.await_steam_session();
                } else if (reinterpret_cast<INT_PTR>(ShellExecuteW(frame.window, L"open", L"steam://open/main",
                                                                   nullptr, nullptr, SW_SHOWNORMAL)) > 32) {
                    model.await_steam_session();
                } else {
                    MessageBoxW(frame.window, tr(L"No se pudo abrir Steam. Abre el cliente manualmente y vuelve a verificar la cuenta.", L"Could not open Steam. Open it manually and verify your account again."),
                                L"Project Solstice", MB_OK | MB_ICONWARNING);
                }
            }
        }
        if (actions.retry) {
            model.start_check();
        }
        if (actions.play) {
            model.play();
        }
        if (actions.chooseFolder) {
            const std::filesystem::path chosen = launcher::pick_folder(frame.window);
            if (!chosen.empty() && !model.set_game_root(chosen)) {
                MessageBoxW(frame.window, tr(L"Esa carpeta no tiene destiny2.exe. Elige la carpeta del juego.", L"That folder does not contain destiny2.exe. Choose the game folder."),
                            L"Project Solstice", MB_OK | MB_ICONWARNING);
            }
        }
        const bool updateSettled = state.updatePhase != launcher::UpdatePhase::checking && state.updatePhase != launcher::UpdatePhase::downloading;
        return (state.phase == launcher::CheckPhase::done || state.phase == launcher::CheckPhase::failed) && updateSettled;
    });
}
