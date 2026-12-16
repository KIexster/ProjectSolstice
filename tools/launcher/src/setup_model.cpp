#include "interface_language.h"
#include "setup_model.h"
#include "setup_release.h"

#include <Windows.h>
#include <ShlObj.h>
#include <TlHelp32.h>
#include <shobjidl.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <utility>

#include "game_language.h"
#include "launcher_model.h"
#include "launcher_resources.h"

namespace solstice::launcher::setup {
namespace {

[[nodiscard]] std::vector<int> parse_version(const std::string& text) {
    std::vector<int> parts;
    std::stringstream stream(text);
    for (std::string part; std::getline(stream, part, '.');) {
        parts.push_back(std::atoi(part.c_str()));
    }
    parts.resize(4, 0);
    return parts;
}

[[nodiscard]] std::string to_utf8(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string text(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), text.data(), size, nullptr, nullptr);
    return text;
}

/** Windows PowerShell writes to a pipe in the console's OEM code page. */
[[nodiscard]] std::string oem_to_utf8(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_OEMCP, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_OEMCP, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return to_utf8(wide);
}

/** The installer script's progress lines, in the window's language; lines it does not know pass through. */
[[nodiscard]] std::string translate(const std::string& line) {
    if (interfaceLanguage.load() == InterfaceLanguage::english) {
        return line.rfind("Launch destiny2.exe", 0) == 0 ? std::string{} : line;
    }
    static const std::pair<const char*, const char*> kPrefixes[] = {
        {"Release:", "Versión:"},
        {"Game:", "Juego:"},
        {"Backup:", "Copia de seguridad:"},
        {"Installed Project Solstice", "Instalado Project Solstice"},
    };
    if (line.rfind("Kept:", 0) == 0) {
        return "Se conservan: bin\\x64\\Sunrise (cuenta, mods y ajustes), las carpetas de Dawn y la configuración de pantalla.";
    }
    if (line.rfind("Move:", 0) == 0) {
        return "Se moverá bin\\x64\\Sunrise\\scripts entera a bin\\x64\\Solstice\\scripts (con su clon de git, si lo hay).";
    }
    if (line.rfind("Moved bin\\x64\\Sunrise\\scripts", 0) == 0) {
        return "bin\\x64\\Sunrise\\scripts se ha movido a bin\\x64\\Solstice\\scripts.";
    }
    if (line.rfind("Root:", 0) == 0) {
        return "La steam_api64.dll de la raíz del juego se mueve a la copia de seguridad para que cargue la de bin\\x64.";
    }
    if (line.rfind("Launch destiny2.exe", 0) == 0) {
        return {};
    }
    for (const auto& [english, spanish] : kPrefixes) {
        if (line.rfind(english, 0) == 0) {
            return spanish + line.substr(std::char_traits<char>::length(english));
        }
    }
    return line;
}

[[nodiscard]] std::wstring powershell_exe() {
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    return std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
}

/** Single-quoted PowerShell literal. */
[[nodiscard]] std::wstring ps_quote(const std::wstring& text) {
    std::wstring quoted = L"'";
    for (const wchar_t character : text) {
        quoted += character;
        if (character == L'\'') {
            quoted += L'\'';
        }
    }
    return quoted + L"'";
}

[[nodiscard]] std::filesystem::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::filesystem::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) {
        folder = path;
    }
    CoTaskMemFree(path);
    return folder;
}

bool create_shortcut(const std::filesystem::path& link, const std::filesystem::path& target) {
    IShellLinkW* shell = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell)))) {
        return false;
    }
    (void)shell->SetPath(target.c_str());
    (void)shell->SetWorkingDirectory(target.parent_path().c_str());
    (void)shell->SetDescription(tr(L"Project Solstice para Destiny 2 (build 86657)", L"Project Solstice for Destiny 2 (build 86657)"));
    (void)shell->SetIconLocation(target.c_str(), 0);
    IPersistFile* file = nullptr;
    bool saved = false;
    if (SUCCEEDED(shell->QueryInterface(IID_PPV_ARGS(&file)))) {
        std::error_code error;
        std::filesystem::create_directories(link.parent_path(), error);
        saved = SUCCEEDED(file->Save(link.c_str(), TRUE));
        file->Release();
    }
    shell->Release();
    return saved;
}

/**
 * Ids of SolsticeLauncher.exe processes started from <root>\.solstice\launcher (the update replaces that folder, so they
 * must be closed). A process whose path cannot be read, such as one running as administrator, is counted too.
 */
[[nodiscard]] std::vector<DWORD> launcher_processes(const std::filesystem::path& root) {
    const std::wstring folder = (root / L".solstice" / L"launcher").wstring() + L"\\";
    std::vector<DWORD> ids;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return ids;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more != FALSE; more = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"SolsticeLauncher.exe") != 0) {
            continue;
        }
        bool inside = true;
        if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID)) {
            wchar_t path[MAX_PATH * 2]{};
            DWORD length = static_cast<DWORD>(std::size(path));
            if (QueryFullProcessImageNameW(process, 0, path, &length)) {
                inside = _wcsnicmp(path, folder.c_str(), folder.size()) == 0;
            }
            CloseHandle(process);
        }
        if (inside) {
            ids.push_back(entry.th32ProcessID);
        }
    }
    CloseHandle(snapshot);
    return ids;
}

/** Asks those launchers' windows to close, as their own close button would, and waits up to ten seconds. */
bool close_launchers(const std::filesystem::path& root) {
    std::vector<DWORD> ids = launcher_processes(root);
    if (ids.empty()) {
        return true;
    }
    EnumWindows(
        [](HWND window, LPARAM context) -> BOOL {
            const auto& targets = *reinterpret_cast<const std::vector<DWORD>*>(context);
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            wchar_t name[64]{};
            if (std::find(targets.begin(), targets.end(), owner) != targets.end() && GetClassNameW(window, name, 64) > 0
                && wcscmp(name, L"ProjectSolsticeLauncher") == 0) {
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ids));
    for (int attempt = 0; attempt < 50; ++attempt) {
        if (launcher_processes(root).empty()) {
            return true;
        }
        Sleep(200);
    }
    return false;
}

/** A first guess from the Windows display language, for a game that has never started. */
[[nodiscard]] std::string windows_language() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) == 0) {
        return "english";
    }
    const std::wstring locale = name;
    const auto starts = [&locale](const wchar_t* prefix) { return locale.rfind(prefix, 0) == 0; };
    if (starts(L"es-ES")) {
        return "spanish";
    }
    if (starts(L"es")) {
        return "latam";
    }
    if (starts(L"pt-BR") || starts(L"pt")) {
        return "brazilian";
    }
    if (starts(L"zh-TW") || starts(L"zh-HK") || starts(L"zh-MO")) {
        return "tchinese";
    }
    if (starts(L"zh")) {
        return "schinese";
    }
    static const std::pair<const wchar_t*, const char*> kSimple[] = {
        {L"fr", "french"}, {L"de", "german"}, {L"it", "italian"}, {L"pl", "polish"},
        {L"ru", "russian"}, {L"ja", "japanese"}, {L"ko", "koreana"},
    };
    for (const auto& [prefix, token] : kSimple) {
        if (starts(prefix)) {
            return token;
        }
    }
    return "english";
}

} // namespace

int Snapshot::installed_vs_package() const {
    if (installedRelease.empty()) {
        return 2;
    }
    const auto installed = parse_version(installedRelease);
    const auto package = parse_version(packageRelease);
    return installed < package ? -1 : installed == package ? 0 : 1;
}

bool Snapshot::can_install() const {
    return phase == Phase::ready && gameFound && version_ok() && !gameRunning && installed_vs_package() != 1;
}

Model::Model(std::filesystem::path gameRoot, std::string packageRelease, bool testMode) : m_testMode(testMode) {
    m_state.gameRoot = std::move(gameRoot);
    m_state.packageRelease = std::move(packageRelease);
    m_state.desktopShortcut = !testMode;
    refresh();
}

Model::~Model() {
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void Model::refresh() {
    std::filesystem::path root;
    {
        const std::scoped_lock lock(m_lock);
        root = m_state.gameRoot;
    }
    std::error_code error;
    const bool found = !root.empty() && std::filesystem::exists(root / L"destiny2.exe", error);
    std::string version = found ? game_file_version(root) : std::string();
    std::string installed = found ? read_installed_release(root, SETUP_NIGHTLY != 0) : std::string();
    const bool running = destiny_running();
    std::error_code settingsError;
    const bool hasSettings = found && std::filesystem::exists(root / L"bin" / L"x64" / L"Sunrise" / L"settings.json", settingsError);
    std::string language = hasSettings ? read_game_language(root) : windows_language();
    const std::scoped_lock lock(m_lock);
    if (m_state.gameRoot != root) {
        return;
    }
    if (!m_languageChosen) {
        m_state.language = std::move(language);
    }
    m_state.gameFound = found;
    m_state.gameVersion = std::move(version);
    m_state.gameRunning = running;
    if (m_state.phase != Phase::installing) {
        m_state.installedRelease = std::move(installed);
    }
}

Snapshot Model::snapshot() const {
    const std::scoped_lock lock(m_lock);
    return m_state;
}

bool Model::set_game_root(const std::filesystem::path& root) {
    std::error_code error;
    if (root.empty() || !std::filesystem::exists(root / L"destiny2.exe", error)) {
        return false;
    }
    {
        const std::scoped_lock lock(m_lock);
        if (m_state.phase == Phase::installing) {
            return false;
        }
        m_state.gameRoot = root;
        m_state.phase = Phase::ready;
        m_state.log.clear();
        m_state.error.clear();
    }
    refresh();
    return true;
}

void Model::set_desktop_shortcut(bool enabled) {
    const std::scoped_lock lock(m_lock);
    m_state.desktopShortcut = enabled;
}

void Model::set_language(const std::string& token) {
    const std::scoped_lock lock(m_lock);
    m_state.language = token;
    m_languageChosen = true;
}

void Model::start_install() {
    std::filesystem::path root;
    bool desktop = false;
    {
        const std::scoped_lock lock(m_lock);
        if (!m_state.can_install()) {
            return;
        }
        m_state.phase = Phase::installing;
        m_state.log.clear();
        m_state.error.clear();
        root = m_state.gameRoot;
        desktop = m_state.desktopShortcut;
        m_installLanguage = m_state.language;
    }
    if (m_worker.joinable()) {
        m_worker.join();
    }
    m_worker = std::thread([this, root, desktop] { run_install(root, desktop); });
}

void Model::append(const std::string& line) {
    const std::scoped_lock lock(m_lock);
    m_state.log.push_back(line);
}

void Model::fail(const std::string& message) {
    const std::scoped_lock lock(m_lock);
    m_state.error = message;
    m_state.phase = Phase::failed;
}

void Model::run_install(std::filesystem::path root, bool desktop) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::filesystem::path stage = root / L".solstice" / L"setup";
    std::error_code error;
    std::filesystem::remove_all(stage, error);
    std::filesystem::create_directories(stage, error);
    const std::filesystem::path zip = stage / L"release.zip";

    // 1. The release ZIP embedded in this executable.
    append(tr("Preparando los archivos…", "Preparing files…"));
    const HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_SETUP_RELEASE), RT_RCDATA);
    const HGLOBAL loaded = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
    const void* bytes = loaded != nullptr ? LockResource(loaded) : nullptr;
    const DWORD size = resource != nullptr ? SizeofResource(nullptr, resource) : 0U;
    bool ok = bytes != nullptr && size != 0U;
    if (ok) {
        std::ofstream out(zip, std::ios::binary | std::ios::trunc);
        out.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(size));
        ok = static_cast<bool>(out);
    }
    if (!ok) {
        fail(tr("No se pudo escribir el paquete en ", "Could not write the package to ") + to_utf8(stage.wstring()) + tr(". ¿Tienes permiso de escritura en la carpeta del juego?", ". Do you have permission to write to the game folder?"));
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return;
    }

    // 2. Unpack it and run its installer, which verifies every file's hash, backs up what it replaces and rolls back
    // on any failure. The PowerShell script is the one shipped and tested with the release, not a copy in this exe.
    const std::filesystem::path package = stage / L"package";
    // Errors come back as one "ERROR: message" line, which the window shows as the reason.
    const std::wstring script = L"$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; try { "
                                L"Add-Type -AssemblyName System.IO.Compression.FileSystem; "
                                L"[IO.Compression.ZipFile]::ExtractToDirectory("
                                + ps_quote(zip.wstring()) + L", " + ps_quote(package.wstring()) + L"); & "
                                + ps_quote((package / L"Install-Solstice.ps1").wstring()) + L" -GameRoot "
                                + ps_quote(root.wstring()) + L" -Confirm:$false } catch { "
                                L"Write-Output ('ERROR: ' + $_.Exception.Message); exit 1 }";
    std::wstring command = L"\"" + powershell_exe() + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + script + L"\"";
    if (!launcher_processes(root).empty()) {
        append(tr("Cerrando el launcher de Project Solstice para poder actualizarlo…", "Closing the Project Solstice launcher for the update…"));
        if (!close_launchers(root)) {
            std::filesystem::remove_all(stage, error);
            fail(tr("El launcher de Project Solstice sigue abierto (si lo abriste como administrador, no puedo cerrarlo yo). Ciérralo y pulsa el botón otra vez; no se ha cambiado nada.", "Close the Project Solstice launcher and try again. No changes were made."));
            if (SUCCEEDED(com)) {
                CoUninitialize();
            }
            return;
        }
    }
    append(tr("Instalando Project Solstice (se guarda copia de todo lo que se reemplaza)…", "Installing Project Solstice and backing up replaced files…"));

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    CreatePipe(&readPipe, &writePipe, &inherit, 0);
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                        stage.c_str(), &startup, &process);
    CloseHandle(writePipe);
    std::string pending;
    std::string lastLine;
    DWORD exitCode = 1;
    if (started) {
        char buffer[4096];
        DWORD read = 0;
        while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0U) {
            pending.append(buffer, read);
            for (std::size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
                std::string line = pending.substr(0, end);
                pending.erase(0, end + 1);
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
                    line.pop_back();
                }
                if (line.rfind("ERROR: ", 0) == 0) {
                    lastLine = oem_to_utf8(line.substr(7));
                } else if (const std::string text = translate(oem_to_utf8(line)); !text.empty()) {
                    append(text);
                }
            }
        }
        WaitForSingleObject(process.hProcess, INFINITE);
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(readPipe);
    if (pending.rfind("ERROR: ", 0) == 0) {
        lastLine = oem_to_utf8(pending.substr(7));
    } else if (!pending.empty()) {
        append(oem_to_utf8(pending));
    }
    std::filesystem::remove_all(stage, error);
    if (!started || exitCode != 0U) {
        fail(started ? tr("La instalación se detuvo y el juego quedó como estaba. ", "Installation stopped. The game was left unchanged. ") + lastLine
                     : std::string(tr("No se pudo iniciar PowerShell.", "Could not start PowerShell.")));
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return;
    }

    const std::filesystem::path launcherExe = root / L".solstice" / L"launcher" / L"SolsticeLauncher.exe";
    if (std::string_view(SETUP_COMPONENT) == "Setup") {
        // 3. The game language the player chose.
        std::string language;
        {
            const std::scoped_lock lock(m_lock);
            language = m_installLanguage;
        }
        if (const std::string failure = write_game_language(root, language); failure.empty()) {
            append(tr("Idioma del juego: ", "Game language: ") + std::string(game_languages()[language_index(language)].label) + ".");
        } else {
            append(tr("No se pudo guardar el idioma: ", "Could not save the language: ") + failure);
        }

        // 4. Shortcuts and the remembered folder, so the launcher opens on this copy of the game.
        if (!m_testMode) {
            if (!save_interface_language(interfaceLanguage.load())) {
                append(tr("No se pudo guardar el idioma del launcher.", "Could not save the launcher language."));
            }
            if (!remember_channel(SETUP_NIGHTLY != 0)) {
                append(tr("No se pudo guardar el canal.", "Could not save the update channel."));
            }
            remember_game_root(root);
            const bool menu = create_shortcut(known_folder(FOLDERID_Programs) / L"Project Solstice.lnk", launcherExe);
            append(menu ? tr("Acceso directo creado en el menú Inicio.", "Start menu shortcut created.") : tr("No se pudo crear el acceso directo del menú Inicio.", "Could not create Start menu shortcut."));
            if (desktop) {
                const bool made = create_shortcut(known_folder(FOLDERID_Desktop) / L"Project Solstice.lnk", launcherExe);
                append(made ? tr("Acceso directo creado en el escritorio.", "Desktop shortcut created.") : tr("No se pudo crear el acceso directo del escritorio.", "Could not create desktop shortcut."));
            }
        }
    }
    {
        const std::scoped_lock lock(m_lock);
        m_state.launcherPath = launcherExe;
        m_state.phase = Phase::done;
    }
    refresh();
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
}

void Model::open_launcher() const {
    std::filesystem::path launcherExe;
    {
        const std::scoped_lock lock(m_lock);
        launcherExe = m_state.launcherPath;
    }
    if (launcherExe.empty()) {
        return;
    }
    std::wstring command = L"\"" + launcherExe.wstring() + L"\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, launcherExe.parent_path().c_str(),
                       &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

} // namespace solstice::launcher::setup
