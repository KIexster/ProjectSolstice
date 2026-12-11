/**
 * Project Solstice launcher, phase 1: a console check of what the signed-in Steam account owns.
 *
 * Usage: SolsticeLauncher.exe [--game <Destiny 2 folder>] [--steam-api <steam_api64.dll>] [--app <app id>]...
 * Without --game it uses the folder above the launcher when that folder holds destiny2.exe.
 * Exit code: 0 when the account owns every required expansion, 1 when it lacks one, 2 when the check could not run.
 */
#include <Windows.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "steam_ownership.h"

namespace {

namespace launcher = solstice::launcher;

[[nodiscard]] std::filesystem::path launcher_directory() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length < buffer.size()) {
            buffer.resize(length);
            break;
        }
        buffer.resize(buffer.size() * 2U);
    }
    return std::filesystem::path(buffer).parent_path();
}

[[nodiscard]] std::filesystem::path default_game_root() {
    for (std::filesystem::path folder = launcher_directory(); !folder.empty(); folder = folder.parent_path()) {
        std::error_code error;
        if (std::filesystem::exists(folder / L"destiny2.exe", error)) {
            return folder;
        }
        if (folder == folder.root_path()) {
            break;
        }
    }
    return {};
}

int fail(const char* message) {
    std::printf("ERROR: %s\n", message);
    return 2;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::filesystem::path gameRoot;
    std::filesystem::path steamApi;
    std::vector<std::uint32_t> probes;
    for (int index = 1; index + 1 < argc; index += 2) {
        const std::wstring_view option = argv[index];
        if (option == L"--game") {
            gameRoot = argv[index + 1];
        } else if (option == L"--app") {
            probes.push_back(static_cast<std::uint32_t>(std::wcstoul(argv[index + 1], nullptr, 10)));
        } else if (option == L"--steam-api") {
            steamApi = argv[index + 1];
        } else {
            return fail("Opcion desconocida. Uso: SolsticeLauncher.exe [--game <carpeta>] [--steam-api <dll>]");
        }
    }
    if (steamApi.empty()) {
        if (gameRoot.empty()) {
            gameRoot = default_game_root();
        }
        if (gameRoot.empty()) {
            return fail("No se encontro destiny2.exe: indica la carpeta del juego con --game.");
        }
        steamApi = launcher::find_steam_api(gameRoot);
        if (steamApi.empty()) {
            return fail(launcher::describe(launcher::Failure::dllNotFound));
        }
    }
    const std::u8string dllPath = steamApi.u8string();
    std::printf("DLL de Steam: %s\n", reinterpret_cast<const char*>(dllPath.c_str()));
    launcher::OwnershipReport report{};
    const launcher::Failure failure = launcher::check_ownership(steamApi, probes, report);
    if (failure != launcher::Failure::none) {
        return fail(launcher::describe(failure));
    }
    std::printf("Cuenta: %s (SteamID ...%s)\n", report.personaName.c_str(), report.steamIdTail.c_str());
    std::printf("Destiny 2 (%u): %s%s\n",
                launcher::kDestinyAppId,
                report.ownsBaseGame ? "en la biblioteca" : "NO",
                report.familyShared ? " (prestado por Steam Family)" : "");
    std::printf("Contenido descargable que Steam lista (%zu):\n", report.dlc.size());
    for (const auto& entry : report.dlc) {
        std::printf("  [%s] %7u  %s%s\n",
                    entry.owned ? "x" : " ",
                    entry.appId,
                    entry.name.c_str(),
                    entry.available ? "" : " (no disponible)");
    }
    for (const auto& [appId, owned] : report.probes) {
        std::printf("App %u: %s\n", appId, owned ? "en propiedad" : "NO");
    }
    std::printf("\nRequisitos de Project Solstice:\n");
    for (std::size_t index = 0; index < report.requirements.size(); ++index) {
        std::printf("  [%s] %s\n", report.requirements.at(index) ? "x" : " ", launcher::kRequirements[index].name);
    }
    const bool meets = report.meets_requirements();
    std::printf("%s\n", meets ? "CUMPLE: puedes jugar." : "NO CUMPLE: compra en Steam las expansiones que faltan.");
    return meets ? 0 : 1;
}
