#include "launcher_model.h"

#include <Windows.h>
#include <TlHelp32.h>

#include <fstream>
#include <regex>
#include <sstream>
#include <utility>

namespace solstice::launcher {
namespace {

[[nodiscard]] std::filesystem::path module_directory() {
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

[[nodiscard]] bool game_running() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return false;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    for (BOOL more = Process32FirstW(snapshot, &entry); more != FALSE && !found;
         more = Process32NextW(snapshot, &entry)) {
        found = _wcsicmp(entry.szExeFile, L"destiny2.exe") == 0;
    }
    CloseHandle(snapshot);
    return found;
}

/** The "release" field of the installer's receipt; the receipt is the installer's own JSON, so a pattern suffices. */
[[nodiscard]] std::string installed_release(const std::filesystem::path& gameRoot) {
    std::ifstream file(gameRoot / L".solstice" / L"release.json", std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream text;
    text << file.rdbuf();
    static const std::regex kRelease(R"re("release"\s*:\s*"([0-9]+(\.[0-9]+){1,3})")re");
    std::smatch match;
    const std::string content = text.str();
    return std::regex_search(content, match, kRelease) ? match[1].str() : std::string{};
}

/** The fixed results shown for --simulate. */
void simulate(Simulation simulation, Snapshot& state) {
    if (simulation == Simulation::noSteam) {
        state.phase = CheckPhase::failed;
        state.failure = Failure::steamNotRunning;
        return;
    }
    state.phase = CheckPhase::done;
    state.report = {};
    state.report.personaName = "Guardian";
    state.report.steamIdTail = "0000";
    state.report.ownsBaseGame = true;
    state.report.requirements = {true, false};
}

} // namespace

std::filesystem::path find_game_root() {
    std::filesystem::path folder = module_directory();
    for (int level = 0; level < 3 && !folder.empty(); ++level) {
        std::error_code error;
        if (std::filesystem::exists(folder / L"destiny2.exe", error)) {
            return folder;
        }
        const auto parent = folder.parent_path();
        if (parent == folder) {
            break;
        }
        folder = parent;
    }
    return {};
}

Model::Model(std::filesystem::path gameRoot, Simulation simulation) {
    m_state.gameRoot = std::move(gameRoot);
    m_state.simulation = simulation;
    refresh_game();
}

Model::~Model() {
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void Model::refresh_game() {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        root = m_state.gameRoot;
    }
    std::error_code error;
    const bool found = !root.empty() && std::filesystem::exists(root / L"destiny2.exe", error);
    std::string release = found ? installed_release(root) : std::string{};
    const bool running = game_running();
    const std::scoped_lock lock(m_lock);
    m_state.gameFound = found;
    m_state.installedRelease = std::move(release);
    m_state.gameRunning = running;
}

void Model::start_check() {
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.phase == CheckPhase::running) {
            return;
        }
        if (m_state.simulation != Simulation::none) {
            simulate(m_state.simulation, m_state);
            return;
        }
        m_state.phase = CheckPhase::running;
    }
    if (m_worker.joinable()) {
        m_worker.join();
    }
    m_worker = std::thread([this] {
        std::filesystem::path root;
        {
            const std::scoped_lock lock(m_lock);
            root = m_state.gameRoot;
        }
        OwnershipReport report{};
        Failure failure = Failure::dllNotFound;
        const std::filesystem::path steamApi = root.empty() ? std::filesystem::path{} : find_steam_api(root);
        if (!steamApi.empty()) {
            failure = check_ownership(steamApi, {}, report);
        }
        const std::scoped_lock lock(m_lock);
        m_state.failure = failure;
        m_state.report = std::move(report);
        m_state.phase = failure == Failure::none ? CheckPhase::done : CheckPhase::failed;
    });
}

Snapshot Model::snapshot() const {
    const std::scoped_lock lock(m_lock);
    return m_state;
}

bool Model::can_play(const Snapshot& state) noexcept {
    return state.simulation == Simulation::none && state.gameFound && !state.gameRunning
           && !state.installedRelease.empty() && state.phase == CheckPhase::done
           && state.report.meets_requirements();
}

void Model::play() {
    refresh_game();
    Snapshot state = snapshot();
    if (!can_play(state)) {
        return;
    }
    const std::filesystem::path exe = state.gameRoot / L"destiny2.exe";
    std::wstring commandLine = L"\"" + exe.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(exe.c_str(),
                                        commandLine.data(),
                                        nullptr,
                                        nullptr,
                                        FALSE,
                                        0,
                                        nullptr,
                                        state.gameRoot.c_str(),
                                        &startup,
                                        &process);
    const std::scoped_lock lock(m_lock);
    if (started == FALSE) {
        m_state.launchError = "No se pudo iniciar destiny2.exe (error " + std::to_string(GetLastError()) + ").";
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    m_state.launchError.clear();
    m_state.gameRunning = true;
}

} // namespace solstice::launcher
