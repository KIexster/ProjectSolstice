#include "launcher_model.h"

#include <Windows.h>
#include <ShlObj.h>
#include <TlHelp32.h>

#include <fstream>
#include <regex>
#include <sstream>
#include <utility>
#include <vector>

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

[[nodiscard]] bool has_game(const std::filesystem::path& folder) {
    std::error_code error;
    return !folder.empty() && std::filesystem::exists(folder / L"destiny2.exe", error);
}

/** %LOCALAPPDATA%\ProjectSolstice\launcher.txt: one line, the game folder. Nothing else is stored. */
[[nodiscard]] std::filesystem::path settings_file() {
    PWSTR local = nullptr;
    std::filesystem::path file;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        file = std::filesystem::path(local) / L"ProjectSolstice" / L"launcher.txt";
    }
    CoTaskMemFree(local);
    return file;
}

[[nodiscard]] std::filesystem::path remembered_root() {
    const std::filesystem::path file = settings_file();
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (file.empty() || !in || !std::getline(in, line)) {
        return {};
    }
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
        line.pop_back();
    }
    return std::filesystem::path(std::u8string(line.begin(), line.end()));
}

void remember_root(const std::filesystem::path& root) {
    const std::filesystem::path file = settings_file();
    if (file.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    const std::u8string text = root.u8string();
    out.write(reinterpret_cast<const char*>(text.data()), static_cast<std::streamsize>(text.size()));
}

/** "steamapps\common\Destiny 2" under each library listed in Steam's libraryfolders.vdf. */
[[nodiscard]] std::filesystem::path steam_library_root() {
    HKEY key = nullptr;
    std::wstring steam(MAX_PATH, L'\0');
    DWORD bytes = static_cast<DWORD>(steam.size() * sizeof(wchar_t));
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return {};
    }
    const LONG read = RegQueryValueExW(key, L"SteamPath", nullptr, nullptr, reinterpret_cast<BYTE*>(steam.data()), &bytes);
    RegCloseKey(key);
    if (read != ERROR_SUCCESS) {
        return {};
    }
    steam.resize(wcsnlen(steam.c_str(), steam.size()));
    std::vector<std::filesystem::path> libraries{std::filesystem::path(steam)};
    std::ifstream vdf(std::filesystem::path(steam) / L"steamapps" / L"libraryfolders.vdf", std::ios::binary);
    static const std::regex kPath(R"re("path"\s+"([^"]+)")re");
    for (std::string line; std::getline(vdf, line);) {
        std::smatch match;
        if (std::regex_search(line, match, kPath)) {
            std::string value = match[1].str();
            std::string unescaped;
            for (std::size_t index = 0; index < value.size(); ++index) {
                if (value[index] == '\\' && index + 1 < value.size() && value[index + 1] == '\\') {
                    ++index;
                }
                unescaped.push_back(value[index]);
            }
            libraries.emplace_back(std::u8string(unescaped.begin(), unescaped.end()));
        }
    }
    for (const auto& library : libraries) {
        const auto candidate = library / L"steamapps" / L"common" / L"Destiny 2";
        if (has_game(candidate)) {
            return candidate;
        }
    }
    return {};
}

} // namespace

std::filesystem::path find_game_root() {
    if (const auto remembered = remembered_root(); has_game(remembered)) {
        return remembered;
    }
    std::filesystem::path folder = module_directory();
    for (int level = 0; level < 3 && !folder.empty(); ++level) {
        if (has_game(folder)) {
            return folder;
        }
        const auto parent = folder.parent_path();
        if (parent == folder) {
            break;
        }
        folder = parent;
    }
    return steam_library_root();
}

std::filesystem::path pick_folder(void* owner) {
    IFileOpenDialog* dialog = nullptr;
    std::filesystem::path chosen;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return chosen;
    }
    FILEOPENDIALOGOPTIONS options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        (void)dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    }
    (void)dialog->SetTitle(L"Elige la carpeta de Destiny 2 (la que tiene destiny2.exe)");
    IShellItem* item = nullptr;
    PWSTR path = nullptr;
    if (SUCCEEDED(dialog->Show(static_cast<HWND>(owner))) && SUCCEEDED(dialog->GetResult(&item))
        && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        chosen = path;
    }
    CoTaskMemFree(path);
    if (item != nullptr) {
        item->Release();
    }
    dialog->Release();
    return chosen;
}

bool Model::set_game_root(const std::filesystem::path& root) {
    if (!has_game(root)) {
        return false;
    }
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.phase == CheckPhase::running) {
            return false;
        }
        m_state.gameRoot = root;
        m_state.phase = CheckPhase::idle;
    }
    remember_root(root);
    refresh_game();
    start_check();
    return true;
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
