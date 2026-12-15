#include "interface_language.h"
#include "update_client.h"

#include <Windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <cctype>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <vector>

namespace solstice::launcher::update {
namespace {

[[nodiscard]] std::wstring widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

[[nodiscard]] bool is_web(const std::wstring& url) { return url.rfind(L"https://", 0) == 0; }

/** GET over HTTPS (redirects followed, as GitHub's asset links need), streamed to sink. */
template <typename Sink> [[nodiscard]] std::string http_get(const std::wstring& url, Sink&& sink) {
    URL_COMPONENTS parts{sizeof(parts)};
    wchar_t host[256]{};
    wchar_t path[2048]{};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    wchar_t extra[2048]{};
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        return tr("Dirección de actualización no válida.", "Invalid update URL.");
    }
    const std::wstring object = std::wstring(path) + extra;
    const HINTERNET session = WinHttpOpen(L"ProjectSolstice-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr) {
        return tr("No se pudo abrir la conexión.", "Could not open the connection.");
    }
    std::string failure;
    const HINTERNET connection = WinHttpConnect(session, host, parts.nPort, 0);
    const HINTERNET request = connection != nullptr
                                  ? WinHttpOpenRequest(connection, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                  : nullptr;
    const wchar_t* headers = L"Accept: application/vnd.github+json, application/octet-stream\r\n";
    if (request == nullptr || !WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || !WinHttpReceiveResponse(request, nullptr)) {
        failure = tr("Sin conexión con GitHub.", "Could not connect to GitHub.");
    } else {
        DWORD status = 0;
        DWORD size = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &size, WINHTTP_NO_HEADER_INDEX);
        if (status == 404U) {
            failure = tr("Todavía no hay versiones publicadas.", "No releases published yet.");
        } else if (status != 200U) {
            failure = tr("GitHub respondió ", "GitHub returned ") + std::to_string(status) + ".";
        } else {
            std::vector<char> buffer(64 * 1024);
            for (;;) {
                DWORD read = 0;
                if (!WinHttpReadData(request, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
                    failure = tr("La descarga se cortó.", "The download was interrupted.");
                    break;
                }
                if (read == 0U) {
                    break;
                }
                if (!sink(buffer.data(), read)) {
                    failure = tr("No se pudo guardar la descarga.", "Could not save the download.");
                    break;
                }
            }
        }
    }
    if (request != nullptr) {
        WinHttpCloseHandle(request);
    }
    if (connection != nullptr) {
        WinHttpCloseHandle(connection);
    }
    WinHttpCloseHandle(session);
    return failure;
}

[[nodiscard]] std::string get_text(const std::wstring& url, std::string& text) {
    text.clear();
    if (!is_web(url)) {
        std::ifstream in(std::filesystem::path(url), std::ios::binary);
        if (!in) {
            return tr("No se encontró el origen de actualizaciones.", "Update source not found.");
        }
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return {};
    }
    return http_get(url, [&text](const char* data, DWORD size) {
        text.append(data, size);
        return text.size() < 8U * 1024U * 1024U;
    });
}

[[nodiscard]] std::string get_file(const std::wstring& url, const std::filesystem::path& file) {
    std::error_code error;
    if (!is_web(url)) {
        std::filesystem::copy_file(std::filesystem::path(url), file, std::filesystem::copy_options::overwrite_existing, error);
        return error ? tr("No se pudo copiar la actualización.", "Could not copy the update.") : std::string();
    }
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) {
        return tr("No se pudo crear el archivo de la actualización.", "Could not create the update file.");
    }
    return http_get(url, [&out](const char* data, DWORD size) {
        out.write(data, static_cast<std::streamsize>(size));
        return static_cast<bool>(out);
    });
}

} // namespace

std::string sha256_hex(const std::filesystem::path& file) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return hex;
    }
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::ifstream in(file, std::ios::binary);
        std::vector<char> buffer(1 << 16);
        bool ok = static_cast<bool>(in);
        while (ok && in) {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto got = static_cast<ULONG>(in.gcount());
            if (got > 0U) {
                ok = BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), got, 0) == 0;
            }
        }
        unsigned char digest[32]{};
        if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            static const char* kDigits = "0123456789abcdef";
            for (const unsigned char byte : digest) {
                hex.push_back(kDigits[byte >> 4U]);
                hex.push_back(kDigits[byte & 0x0FU]);
            }
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return hex;
}

namespace {
[[nodiscard]] std::vector<int> parts_of(const std::string& version) {
    std::vector<int> parts;
    std::stringstream stream(version);
    for (std::string part; std::getline(stream, part, '.');) {
        parts.push_back(std::atoi(part.c_str()));
    }
    parts.resize(4, 0);
    return parts;
}

} // namespace

// Never restore user data implicitly. The installer also keeps its own transactional rollback.
bool backup(const std::filesystem::path& root, bool binaries) {
    namespace fs = std::filesystem;
    std::error_code error;
    const auto dest = root / L".solstice" / L"channel-backups"
                      / (std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(GetCurrentProcessId()));
    const auto copy = [&](const wchar_t* relative) {
        const auto source = root / relative;
        if (!fs::exists(source, error)) {
            return !error;
        }
        const auto target = dest / relative;
        fs::create_directories(target.parent_path(), error);
        if (error || !fs::copy_file(source, target, fs::copy_options::none, error)) {
            return false;
        }
        const auto digest = sha256_hex(source);
        return !digest.empty() && digest == sha256_hex(target);
    };
    return copy(L".solstice/release.json") && copy(L"bin/x64/Sunrise/campaigns.ini")
           && copy(L"bin/x64/Sunrise/data/investment.sqlite3")
           && copy(L"bin/x64/Sunrise/data/investment.sqlite3-wal")
           && copy(L"bin/x64/Sunrise/data/investment.sqlite3-shm")
           && copy(L"bin/x64/Sunrise/data/investment.sqlite3-journal")
           && (!binaries || (copy(L"bin/x64/steam_api64.dll") && copy(L".solstice/launcher/SolsticeLauncher.exe")
                            && copy(L".solstice/launcher/SolsticeCheck.exe")));
}

Preferences preferences(const std::filesystem::path& ini, bool installedNightly) {
    if (ini.empty()) {
        return {installedNightly, false, true};
    }
    return {GetPrivateProfileIntW(L"Updates", L"Nightly", installedNightly, ini.c_str()) != 0,
            GetPrivateProfileIntW(L"Updates", L"AutoDownload", 0, ini.c_str()) != 0,
            GetPrivateProfileIntW(L"Updates", L"KeepPrevious", 1, ini.c_str()) != 0};
}

bool save_preferences(const std::filesystem::path& ini, Preferences value) {
    if (ini.empty()) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(ini.parent_path(), error);
    const auto write = [&](const wchar_t* key, bool on) {
        return WritePrivateProfileStringW(L"Updates", key, on ? L"1" : L"0", ini.c_str()) != 0;
    };
    return !error && write(L"KeepPrevious", value.keepPrevious) && write(L"AutoDownload", value.autoDownload)
           && write(L"Nightly", value.nightly);
}

bool check_on_startup(const std::filesystem::path& ini) {
    return ini.empty() || GetPrivateProfileIntW(L"Updates", L"CheckAtStartup", 1, ini.c_str()) != 0;
}

bool save_startup_check(const std::filesystem::path& ini, bool enabled) {
    if (ini.empty()) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(ini.parent_path(), error);
    return !error && WritePrivateProfileStringW(L"Updates", L"CheckAtStartup", enabled ? L"1" : L"0", ini.c_str());
}

int compare_versions(const std::string& a, const std::string& b) {
    const auto left = parts_of(a);
    const auto right = parts_of(b);
    return left < right ? -1 : left == right ? 0 : 1;
}

Choice plan(Release& release, const Installed& installed, const std::string& package) {
    auto& app = release.launcher;
    auto& game = release.solstice;
    app.available = game.available = false;
    if (installed.nightly != release.nightly) {
        return Choice::full;
    }
    const bool newer = package.empty() || compare_versions(release.version, package) > 0;
    if (package.empty() || installed.launcher.empty() || installed.solstice.empty()
        || (app.url.empty() && game.url.empty())) {
        return newer ? Choice::full : Choice::automatic;
    }
    if (compare_versions(release.version, package) < 0) {
        return Choice::automatic;
    }
    const auto runtime = installed.solstice.substr(0, installed.solstice.find('-'));
    const int appOrder = app.url.empty() ? 0 : compare_versions(app.version, installed.launcher);
    const int gameOrder = game.url.empty() ? 0 : compare_versions(game.version.substr(0, game.version.find('-')), runtime);
    const bool needApp = release.nightly ? release.launcherSource != installed.launcherSource : appOrder > 0;
    const bool needGame = release.nightly ? release.runtimeSource != installed.runtimeSource
                          : !game.url.empty() && gameOrder >= 0 && game.version != installed.solstice
                          && compare_versions(release.version, installed.runtimeRelease) > 0;
    app.available = needApp && compare_versions(runtime, app.minimumPeer) >= 0;
    game.available = needGame && compare_versions(installed.launcher, game.minimumPeer) >= 0;
    if (app.available && !game.available) {
        return Choice::launcher;
    }
    if (game.available && !app.available) {
        return Choice::solstice;
    }
    if (app.available && game.available && (release.setupUrl.empty() || release.checksumUrl.empty())) {
        return Choice::launcher;
    }
    if ((needApp || needGame) && appOrder >= 0 && gameOrder >= 0) {
        return Choice::full;
    }
    return Choice::automatic;
}

std::string fetch_latest(const std::wstring& feed, Release& release) {
    std::string json;
    if (std::string failure = get_text(feed, json); !failure.empty()) {
        return failure;
    }
    static const std::regex kTag(R"re("tag_name"\s*:\s*"v?([0-9]+(\.[0-9]+){1,3})")re");
    std::smatch match;
    static const std::regex nightlyTag(R"re("tag_name"\s*:\s*"nightly")re");
    static const std::regex marker(R"(solstice-nightly:([0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6}\.[1-9][0-9]{0,8}):([0-9a-f]{40}):([0-9a-f]{40}))");
    release = {};
    if (std::regex_search(json, nightlyTag) && feed != kDefaultFeed && std::regex_search(json, match, marker)) {
        release.nightly = true;
        release.launcherSource = match[2].str();
        release.runtimeSource = match[3].str();
    } else if (feed == kNightlyFeed || !std::regex_search(json, match, kTag)) {
        return tr("La última versión publicada no tiene un número válido.", "The latest release has an invalid version number.");
    }
    release.version = match[1].str();
    const std::string setupName = "ProjectSolstice-Setup-" + release.version + ".exe";
    static const std::regex kUrl(R"re("browser_download_url"\s*:\s*"([^"]+)")re");
    for (auto it = std::sregex_iterator(json.begin(), json.end(), kUrl); it != std::sregex_iterator(); ++it) {
        std::string url = (*it)[1].str();
        for (std::size_t at = url.find("\\\\"); at != std::string::npos; at = url.find("\\\\", at + 1)) {
            url.erase(at, 1);
        }
        const std::size_t slash = url.find_last_of("/\\");
        const std::string name = slash == std::string::npos ? url : url.substr(slash + 1);
        if (is_web(feed) && url.rfind("https://", 0) != 0) {
            continue;
        }
        if (feed == kNightlyFeed && url != "https://github.com/KIexster/ProjectSolstice/releases/download/nightly/" + name) {
            continue;
        }
        if (feed == kDefaultFeed && url != "https://github.com/KIexster/ProjectSolstice/releases/download/v"
                                          + release.version + "/" + name) {
            continue;
        }
        // The release asset name carries the digest and size, so a check needs one API request.
        static const std::regex component(
            R"(ProjectSolstice-(Launcher|Solstice)-([0-9.]+)-([0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6})(-[a-f0-9]{7,40})?-min([0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6})-([1-9][0-9]{0,8})-([0-9a-f]{64})\.exe)");
        std::smatch fields;
        if (std::regex_match(name, fields, component) && fields[2].str() == release.version) {
            const bool app = fields[1].str() == "Launcher";
            auto& target = app ? release.launcher : release.solstice;
            if (!target.url.empty() || app == fields[4].matched) {
                return tr("Paquete de actualización ambiguo.", "Ambiguous update package.");
            }
            target.url = url;
            target.version = fields[3].str() + fields[4].str();
            target.minimumPeer = fields[5].str();
            target.bytes = std::stoull(fields[6].str());
            target.sha256 = fields[7].str();
        } else if (name == setupName) {
            release.setupUrl = url;
        } else if (name == setupName + ".sha256") {
            release.checksumUrl = url;
        }
    }
    if (release.nightly && (release.launcher.url.empty() || release.solstice.url.empty()
                            || release.setupUrl.empty() || release.checksumUrl.empty())) {
        return tr("Nightly incompleta. Reintenta en unos minutos.", "Incomplete Nightly. Try again in a few minutes.");
    }
    return {};
}

std::string download_setup(const Release& release, const std::filesystem::path& folder, std::filesystem::path& setup, Choice choice) {
    const Component* part = choice == Choice::launcher ? &release.launcher
                          : choice == Choice::solstice ? &release.solstice : nullptr;
    std::string checksum = part ? part->sha256 : std::string{};
    if (!part) {
        if (std::string failure = get_text(widen(release.checksumUrl), checksum); !failure.empty()) {
            return failure;
        }
    }
    std::string expected;
    for (const char character : checksum) {
        if (std::isxdigit(static_cast<unsigned char>(character)) != 0) {
            expected.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
        } else if (!expected.empty()) {
            break;
        }
    }
    if (expected.size() != 64U) {
        return tr("El SHA-256 publicado no es válido.", "Invalid SHA-256 checksum.");
    }
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const std::string prefix = choice == Choice::launcher ? "Launcher" : choice == Choice::solstice ? "Solstice" : "Setup";
    setup = folder / ("ProjectSolstice-" + prefix + "-" + release.version + ".exe");
    // Recheck a prefetched installer before use, even after restarting the launcher.
    if (std::filesystem::is_regular_file(setup, error)
        && (!part || std::filesystem::file_size(setup, error) == part->bytes) && sha256_hex(setup) == expected) {
        return {};
    }
    error.clear();
    const std::filesystem::path partial = setup.wstring() + L".part";
    if (std::string failure = get_file(widen(part ? part->url : release.setupUrl), partial); !failure.empty()) {
        std::filesystem::remove(partial, error);
        return failure;
    }
    if ((part && std::filesystem::file_size(partial, error) != part->bytes) || sha256_hex(partial) != expected) {
        std::filesystem::remove(partial, error);
        return tr("La descarga no coincide con el SHA-256 publicado; se ha borrado.", "The checksum did not match. The download was deleted.");
    }
    std::filesystem::remove(setup, error);
    std::filesystem::rename(partial, setup, error);
    return error ? tr("No se pudo preparar el instalador descargado.", "Could not prepare the downloaded installer.") : std::string();
}

} // namespace solstice::launcher::update
