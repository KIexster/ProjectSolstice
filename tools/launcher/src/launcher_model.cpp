#include "interface_language.h"
#include "launcher_model.h"

#include "game_language.h"
#include "player_name.h"
#include "update_client.h"

#include <Windows.h>
#include <ShlObj.h>
#include <TlHelp32.h>

#include <fstream>
#include <regex>
#include <sstream>
#include <string_view>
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
[[nodiscard]] std::string installed_release(const std::filesystem::path& gameRoot, update::Installed* runtime = nullptr) {
    std::ifstream file(gameRoot / L".solstice" / L"release.json", std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream text;
    text << file.rdbuf();
    static const std::regex kRelease(R"re("release"\s*:\s*"([0-9]+(\.[0-9]+){1,3})")re");
    std::smatch match;
    const std::string content = text.str();
    if (!std::regex_search(content, match, kRelease)) {
        return {};
    }
    static const std::regex nightlyRelease(R"re("nightlyRelease"\s*:\s*"([0-9]+\.[0-9]+\.[0-9]+\.[0-9]+)")re");
    std::string release = match[1].str();
    const bool nightly = std::regex_search(content, match, nightlyRelease);
    if (nightly) {
        release = match[1].str();
    }
    if (runtime) {
        runtime->nightly = nightly;
        static const std::regex appId(R"re("launcherSource"\s*:\s*"([0-9a-f]{40})")re");
        static const std::regex gameId(R"re("runtimeSource"\s*:\s*"([0-9a-f]{40})")re");
        if (std::regex_search(content, match, appId)) {
            runtime->launcherSource = match[1].str();
        }
        if (std::regex_search(content, match, gameId)) {
            runtime->runtimeSource = match[1].str();
        }
        static const std::regex kRuntime(R"re("solsticeVersion"\s*:\s*"([0-9]+\.[0-9]+\.[0-9]+-[a-f0-9]{7,40})")re");
        static const std::regex kLauncher(R"re("launcherVersion"\s*:\s*"([0-9]+\.[0-9]+\.[0-9]+)")re");
        static const std::regex kRuntimeRelease(R"re("runtimeRelease"\s*:\s*"([0-9]+(\.[0-9]+){1,3})")re");
        if (std::regex_search(content, match, kRuntime)) {
            runtime->solstice = match[1].str();
        }
        if (std::regex_search(content, match, kLauncher)) {
            runtime->launcher = match[1].str();
        }
        runtime->runtimeRelease = std::regex_search(content, match, kRuntimeRelease) ? match[1].str() : release;
    }
    return release;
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

/** %LOCALAPPDATA%\ProjectSolstice\launcher.txt: one line, the game folder. */
[[nodiscard]] std::filesystem::path settings_file(const wchar_t* name = L"launcher.txt") {
    PWSTR local = nullptr;
    std::filesystem::path file;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        file = std::filesystem::path(local) / L"ProjectSolstice" / name;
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

/** %LOCALAPPDATA%\ProjectSolstice\player-name.txt: "steam" or "custom", then the custom name, in UTF-8. */
void load_player_name(Snapshot& state) {
    const std::filesystem::path file = settings_file(L"player-name.txt");
    std::ifstream in(file, std::ios::binary);
    std::string source;
    std::string name;
    if (file.empty() || !in || !std::getline(in, source)) {
        return;
    }
    std::getline(in, name);
    for (std::string* line : {&source, &name}) {
        while (!line->empty() && (line->back() == '\r' || line->back() == '\n')) {
            line->pop_back();
        }
    }
    state.useSteamName = source != "custom";
    state.customName = clean_player_name(name);
}

[[nodiscard]] bool save_player_name(bool useSteamName, const std::string& customName) {
    const std::filesystem::path file = settings_file(L"player-name.txt");
    if (file.empty()) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << (useSteamName ? "steam" : "custom") << '\n' << customName << '\n';
    return static_cast<bool>(out);
}

} // namespace

void load_interface_language() {
    const auto path = settings_file(L"launcher.ini");
    wchar_t code[16]{};
    if (!path.empty()) {
        GetPrivateProfileStringW(L"Interface", L"Language", L"", code, 16, path.c_str());
    }
    const std::wstring_view saved(code);
    const bool spanish = saved == L"es" || (saved != L"en" && PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_SPANISH);
    interfaceLanguage = spanish ? InterfaceLanguage::spanish : InterfaceLanguage::english;
}

bool save_interface_language(InterfaceLanguage language) {
    const auto path = settings_file(L"launcher.ini");
    std::error_code error;
    if (path.empty()) {
        return false;
    }
    std::filesystem::create_directories(path.parent_path(), error);
    return !error && WritePrivateProfileStringW(L"Interface", L"Language",
        language == InterfaceLanguage::english ? L"en" : L"es", path.c_str());
}

bool remember_channel(bool nightly) {
    const auto ini = settings_file(L"launcher.ini");
    auto value = update::preferences(ini, nightly);
    value.nightly = nightly;
    return update::save_preferences(ini, value);
}

void remember_game_root(const std::filesystem::path& root) {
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

namespace {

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
    if (auto steam = steam_library_root(); !steam.empty()) {
        return steam;
    }
    // Copies kept outside Steam, such as D:\Games\Destiny 2, on any fixed drive.
    const DWORD drives = GetLogicalDrives();
    for (wchar_t letter = L'C'; letter <= L'Z'; ++letter) {
        if ((drives & (1U << (letter - L'A'))) == 0U) {
            continue;
        }
        const std::wstring drive = std::wstring(1, letter) + L":\\";
        if (GetDriveTypeW(drive.c_str()) != DRIVE_FIXED) {
            continue;
        }
        for (const wchar_t* place : {L"Destiny 2", L"Games\\Destiny 2", L"SteamLibrary\\steamapps\\common\\Destiny 2",
                                      L"Program Files (x86)\\Steam\\steamapps\\common\\Destiny 2"}) {
            const std::filesystem::path candidate = std::filesystem::path(drive) / place;
            if (has_game(candidate)) {
                return candidate;
            }
        }
    }
    return {};
}

std::string game_file_version(const std::filesystem::path& root) {
    const std::wstring exe = (root / L"destiny2.exe").wstring();
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (size == 0U) {
        return {};
    }
    std::vector<std::byte> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) {
        return {};
    }
    struct Translation {
        WORD language;
        WORD codePage;
    };
    Translation* translations = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translations), &length)
        || length < sizeof(Translation)) {
        return {};
    }
    wchar_t key[64]{};
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileVersion", translations->language, translations->codePage);
    wchar_t* value = nullptr;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&value), &length) || length == 0U) {
        return {};
    }
    const std::wstring wide(value, wcsnlen(value, length));
    std::string narrow;
    for (const wchar_t character : wide) {
        narrow.push_back(character < 0x80 ? static_cast<char>(character) : '?');
    }
    return narrow;
}

bool destiny_running() { return game_running(); }

std::string read_installed_release(const std::filesystem::path& root, bool nightly) {
    update::Installed current;
    auto version = installed_release(root, &current);
    return !version.empty() && current.nightly != nightly ? "0.0.0" : version;
}

std::filesystem::path pick_folder(void* owner, bool scripts) {
    IFileOpenDialog* dialog = nullptr;
    std::filesystem::path chosen;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return chosen;
    }
    FILEOPENDIALOGOPTIONS options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        (void)dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    }
    (void)dialog->SetTitle(scripts
        ? tr(L"Elige la carpeta de SunriseMissions que contiene lib", L"Choose the SunriseMissions folder containing lib")
        : tr(L"Elige la carpeta de Destiny 2 (la que tiene destiny2.exe)", L"Choose the Destiny 2 folder containing destiny2.exe"));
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

std::filesystem::path pick_zip(void* owner) {
    IFileOpenDialog* dialog = nullptr;
    std::filesystem::path chosen;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return chosen;
    }
    const COMDLG_FILTERSPEC filter[] = {{tr(L"Mods en .zip", L"ZIP mods"), L"*.zip"}};
    (void)dialog->SetFileTypes(1, filter);
    (void)dialog->SetTitle(tr(L"Elige el .zip del mod", L"Choose a mod ZIP"));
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
        if (m_state.updatePhase == UpdatePhase::downloading || m_state.updatePhase == UpdatePhase::starting ||
            m_state.updatePhase == UpdatePhase::checking) {
            return false;
        }
        m_state.gameRoot = root;
        m_state.updatePhase = UpdatePhase::idle;
        m_state.latest = {};
        m_state.phase = CheckPhase::idle;
    }
    remember_game_root(root);
    refresh_game();
    check_campaigns();
    refresh_mods();
    start_check();
    return true;
}

Model::Model(std::filesystem::path gameRoot, Simulation simulation) {
    m_state.gameRoot = std::move(gameRoot);
    m_state.simulation = simulation;
    const auto preferences = settings_file(L"launcher.ini");
    m_state.checkAtStartup = update::check_on_startup(preferences);
    m_state.hideModWarning = !preferences.empty() &&
        GetPrivateProfileIntW(L"Mods", L"HideWarning", 0, preferences.c_str()) == 1;
    load_player_name(m_state);
    refresh_game();
    m_state.updates = update::preferences(preferences, m_state.installed.nightly);
    check_campaigns();
    refresh_mods();
}

Model::~Model() {
    if (m_worker.joinable()) {
        m_worker.join();
    }
    if (m_updateWorker.joinable()) {
        m_updateWorker.join();
    }
    if (m_modWorker.joinable()) {
        m_modWorker.join();
    }
}

bool Model::set_check_at_startup(bool enabled) {
    if (!update::save_startup_check(settings_file(L"launcher.ini"), enabled)) {
        return false;
    }
    const std::scoped_lock lock(m_lock);
    m_state.checkAtStartup = enabled;
    return true;
}

void Model::set_mod_warning_hidden(bool hidden) {
    const auto preferences = settings_file(L"launcher.ini");
    std::error_code error;
    if (!preferences.empty()) {
        std::filesystem::create_directories(preferences.parent_path(), error);
    }
    const bool saved = !preferences.empty() && !error &&
        WritePrivateProfileStringW(L"Mods", L"HideWarning", hidden ? L"1" : L"0", preferences.c_str());
    const std::scoped_lock lock(m_lock);
    if (saved) {
        m_state.hideModWarning = hidden;
    } else {
        m_state.modMessage += tr(" No se pudo guardar la preferencia del aviso.", " Could not save the warning preference.");
        m_state.modMessageIsError = true;
    }
}

void Model::check_campaigns(const std::filesystem::path& source) {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.gameFound) {
            root = m_state.gameRoot;
        }
    }
    std::string message;
    campaigns::Report report;
    if (!root.empty()) {
        if (!source.empty()) {
            if (game_running()) {
                message = tr("Cierra el juego antes de importar.", "Close the game before importing.");
            } else {
                const auto count = campaigns::import_missing(root, source);
                message = tr("Archivos añadidos: ", "Files added: ") + std::to_string(count)
                          + tr(". Se conservan los archivos existentes.", ". Existing files are preserved.");
            }
        }
        report = campaigns::check(campaigns::scripts(root));
    }
    const std::scoped_lock lock(m_lock);
    m_state.campaignContent = report;
    m_state.campaignMessage = std::move(message);
}

void Model::refresh_mods() {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        if (!m_state.gameFound || m_state.modBusy) {
            m_state.mods.clear();
            return;
        }
        root = m_state.gameRoot;
    }
    std::vector<mods::Mod> found = mods::scan(root);
    const std::scoped_lock lock(m_lock);
    m_state.mods = std::move(found);
}

void Model::set_mod_enabled(const std::string& id, bool enabled) {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.gameRunning || m_state.modBusy) {
            m_state.modMessage = tr("Cierra Destiny 2 para cambiar los mods: el juego los lee al arrancar.", "Close Destiny 2 before changing mods.");
            m_state.modMessageIsError = true;
            return;
        }
        root = m_state.gameRoot;
    }
    std::vector<std::string> changed;
    std::string failure = mods::set_enabled(root, id, enabled, changed);
    std::string message;
    if (failure.empty()) {
        message = enabled ? tr("Activado.", "Enabled.") : tr("Desactivado.", "Disabled.");
        if (!changed.empty()) {
            message += enabled ? tr(" También se activó lo que necesita: ", " Also enabled dependencies: ") : tr(" También se desactivó lo que lo necesita: ", " Also disabled dependent mods: ");
            for (std::size_t index = 0; index < changed.size(); ++index) {
                message += (index == 0 ? "" : ", ") + changed[index];
            }
            message += ".";
        }
    }
    {
        const std::scoped_lock lock(m_lock);
        m_state.modMessage = failure.empty() ? message : failure;
        m_state.modMessageIsError = !failure.empty();
    }
    refresh_mods();
}

void Model::install_mod(const std::filesystem::path& source) {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.gameRunning || m_state.modBusy || !m_state.gameFound) {
            m_state.modMessage = tr("Cierra Destiny 2 para instalar mods.", "Close Destiny 2 before installing mods.");
            m_state.modMessageIsError = true;
            return;
        }
        root = m_state.gameRoot;
        m_state.modBusy = true;
        m_state.modMessage = tr("Instalando el mod…", "Installing mod…");
        m_state.modMessageIsError = false;
    }
    if (m_modWorker.joinable()) {
        m_modWorker.join();
    }
    m_modWorker = std::thread([this, root, source] {
        std::string name;
        std::string failure = mods::install(root, source, name);
        {
            const std::scoped_lock lock(m_lock);
            m_state.modBusy = false;
            m_state.modMessage = failure.empty() ? tr("Instalado: ", "Installed: ") + name + "." : failure;
            m_state.modMessageIsError = !failure.empty();
        }
        refresh_mods();
    });
}

void Model::remove_mod(const std::string& id) {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.gameRunning || m_state.modBusy) {
            m_state.modMessage = tr("Cierra Destiny 2 para quitar mods.", "Close Destiny 2 before removing mods.");
            m_state.modMessageIsError = true;
            return;
        }
        root = m_state.gameRoot;
    }
    std::string failure = mods::remove(root, id);
    {
        const std::scoped_lock lock(m_lock);
        m_state.modMessage = failure.empty() ? tr("Quitado. Se guarda en mods\\.removed por si lo quieres recuperar.", "Removed. Restore it from mods\\.removed if needed.") : failure;
        m_state.modMessageIsError = !failure.empty();
    }
    refresh_mods();
}

void Model::set_language(const std::string& token) {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        root = m_state.gameRoot;
        if (!m_state.gameFound || m_state.gameRunning) {
            m_state.languageError = tr("Cierra Destiny 2 para cambiar el idioma.", "Close Destiny 2 to change the game language.");
            return;
        }
    }
    std::string failure = write_game_language(root, token);
    const std::scoped_lock lock(m_lock);
    m_state.languageError = std::move(failure);
    if (m_state.languageError.empty()) {
        m_state.language = token;
    }
}

void Model::set_player_name(bool useSteamName, const std::string& customName) {
    const std::string cleaned = clean_player_name(customName);
    const bool saved = save_player_name(useSteamName, cleaned);
    const std::scoped_lock lock(m_lock);
    if (!saved) {
        m_state.nameError = tr("No se pudo guardar el nombre.", "Could not save the name.");
        return;
    }
    m_state.nameError.clear();
    m_state.useSteamName = useSteamName;
    m_state.customName = cleaned;
}

bool Model::change_preferences(update::Preferences value) {
    const std::scoped_lock lock(m_lock);
    if (m_state.updatePhase == UpdatePhase::checking || m_state.updatePhase == UpdatePhase::downloading
        || m_state.updatePhase == UpdatePhase::starting || !update::save_preferences(settings_file(L"launcher.ini"), value)) {
        return false;
    }
    if (value.nightly != m_state.updates.nightly) {
        m_state.updatePhase = UpdatePhase::idle;
        m_state.latest = {};
        m_state.updateError.clear();
    }
    m_state.updates = value;
    return true;
}

void Model::start_update_check(std::wstring feed) {
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.updatePhase == UpdatePhase::checking || m_state.updatePhase == UpdatePhase::downloading
            || m_state.updatePhase == UpdatePhase::starting) {
            return;
        }
        m_state.updatePhase = UpdatePhase::checking;
        m_state.latest = {};
        m_state.recommended = update::Choice::automatic;
        m_state.updateError.clear();
        m_state.prefetched = false;
        m_feed = feed == update::kDefaultFeed && m_state.updates.nightly ? update::kNightlyFeed : std::move(feed);
    }
    if (m_updateWorker.joinable()) {
        m_updateWorker.join();
    }
    m_updateWorker = std::thread([this] {
        std::wstring source;
        {
            const std::scoped_lock lock(m_lock);
            source = m_feed;
        }
        update::Release release;
        std::string failure = update::fetch_latest(source, release);
        const std::scoped_lock lock(m_lock);
        if (!failure.empty()) {
            m_state.updatePhase = UpdatePhase::failed;
            m_state.updateError = std::move(failure);
            return;
        }
        const auto choice = update::plan(release, m_state.installed, m_state.installedRelease);
        if (choice == update::Choice::full && (release.setupUrl.empty() || release.checksumUrl.empty())) {
            m_state.updatePhase = UpdatePhase::failed;
            m_state.updateError = tr("Falta el instalador completo o su SHA-256.", "Missing full installer or checksum.");
            return;
        }
        m_state.recommended = choice;
        m_state.latest = std::move(release);
        m_state.updatePhase = choice == update::Choice::automatic ? UpdatePhase::upToDate : UpdatePhase::available;
    });
}

void Model::start_update(update::Choice choice, bool downloadOnly) {
    bool preserve = false;
    bool switching = false;
    update::Release release;
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.updatePhase != UpdatePhase::available || !m_state.gameFound) {
            return;
        }
        if (choice == update::Choice::automatic) {
            choice = m_state.recommended;
        }
        release = m_state.latest;
        if ((choice == update::Choice::launcher && !release.launcher.available)
            || (choice == update::Choice::solstice && !release.solstice.available)
            || (choice == update::Choice::full && m_state.recommended != choice)
            || choice == update::Choice::automatic) {
            return;
        }
        preserve = m_state.updates.keepPrevious;
        switching = m_state.installed.nightly != release.nightly;
        if (!downloadOnly && m_state.gameRunning) {
            m_state.updatePhase = UpdatePhase::failed;
            m_state.updateError = tr("Cierra Destiny 2 para actualizar.", "Close Destiny 2 before updating.");
            return;
        }
        root = m_state.gameRoot;
        m_state.updatePhase = UpdatePhase::downloading;
        m_state.updateError.clear();
    }
    if (m_updateWorker.joinable()) {
        m_updateWorker.join();
    }
    m_updateWorker = std::thread([this, release, root, choice, downloadOnly, preserve, switching, extra = m_setupExtra] {
        std::filesystem::path setup;
        std::string failure = update::download_setup(release, root / L".solstice" / L"update", setup, choice);
        if (failure.empty() && downloadOnly) {
            const std::scoped_lock lock(m_lock);
            m_state.prefetched = true;
            m_state.updatePhase = UpdatePhase::available;
            return;
        }
        if (failure.empty() && (game_running() || ((switching || preserve) && !update::backup(root, preserve)))) {
            failure = tr("Cierra el juego y comprueba el espacio para la copia de seguridad.",
                         "Close the game and check free space for the backup.");
        }
        if (failure.empty()) {
            // The setup closes this launcher, installs with backups, then opens the new launcher (--relaunch).
            std::wstring command = L"\"" + setup.wstring() + L"\" --game \"" + root.wstring() + L"\" --install --relaunch" + extra;
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, setup.parent_path().c_str(),
                               &startup, &process)) {
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
            } else {
                failure = tr("No se pudo abrir el instalador descargado.", "Could not open the downloaded installer.");
            }
        }
        const std::scoped_lock lock(m_lock);
        m_state.updatePhase = failure.empty() ? UpdatePhase::starting : UpdatePhase::failed;
        m_state.updateError = std::move(failure);
    });
}

void Model::refresh_game() {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        root = m_state.gameRoot;
    }
    std::error_code error;
    const bool found = !root.empty() && std::filesystem::exists(root / L"destiny2.exe", error);
    update::Installed runtime;
    std::string release = found ? installed_release(root, &runtime) : std::string{};
    const bool running = game_running();
    std::string language = found ? read_game_language(root) : std::string("english");
    const std::scoped_lock lock(m_lock);
    m_state.language = std::move(language);
    m_state.gameFound = found;
    m_state.installedRelease = std::move(release);
    m_state.installed = std::move(runtime);
    m_state.solsticeVersion = m_state.installed.solstice.empty() ? m_state.installedRelease : m_state.installed.solstice;
    m_state.gameRunning = running;
}

void Model::await_steam_session() {
    const std::scoped_lock lock(m_lock);
    if (m_state.phase != CheckPhase::running && !m_state.gameRunning) {
        m_state.report = {};
        m_state.failure = Failure::none;
        m_state.phase = CheckPhase::awaitingSteam;
    }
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
    // The game reads its name from settings.json at start, so it is written just before.
    const std::string name = game_player_name(state.report.personaName, !state.useSteamName, state.customName);
    if (std::string failure = write_game_player_name(state.gameRoot, name); !failure.empty()) {
        const std::scoped_lock lock(m_lock);
        m_state.launchError = std::move(failure);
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
        m_state.launchError = tr("No se pudo iniciar destiny2.exe (error ", "Could not start destiny2.exe (error ") + std::to_string(GetLastError()) + ").";
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    m_state.launchError.clear();
    m_state.gameRunning = true;
}

} // namespace solstice::launcher
