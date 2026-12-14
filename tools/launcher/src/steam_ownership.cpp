#include "interface_language.h"
#include "steam_ownership.h"

#include <Windows.h>
#include <SoftPub.h>
#include <WinTrust.h>
#include <wincrypt.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <system_error>

namespace solstice::launcher {
namespace {

/*
 * The Steamworks DLL that ships with build 86657 predates the versioned flat accessors: the interfaces come from
 * SteamInternal_FindOrCreateUserInterface by version string, and every flat call takes the interface pointer first.
 * Only these exports are used; nothing is written to Steam.
 */
using Init = bool (*)();
using Shutdown = void (*)();
using GetUser = std::int32_t (*)();
using FindInterface = void* (*)(std::int32_t, const char*);
using AppsOwnsApp = bool (*)(std::intptr_t, std::uint32_t);
using AppsFlag = bool (*)(std::intptr_t);
using AppsDlcCount = int (*)(std::intptr_t);
using AppsDlcData = bool (*)(std::intptr_t, int, std::uint32_t*, bool*, char*, int);
using UserSteamId = std::uint64_t (*)(std::intptr_t);
using FriendsName = const char* (*)(std::intptr_t);

constexpr const char* kAppsVersion = "STEAMAPPS_INTERFACE_VERSION008";
constexpr const char* kUserVersion = "SteamUser020";
constexpr const char* kFriendsVersion = "SteamFriends017";
/** Valve's DLL is about 0.3 MB; the runtime proxies that replace it are tens of MB. */
constexpr std::uintmax_t kSteamApiSizeLimit = 4U * 1024U * 1024U;
constexpr int kDlcNameCapacity = 256;

template <typename Function> [[nodiscard]] bool resolve(HMODULE module, const char* name, Function& out) noexcept {
    out = reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(module, name)));
    return out != nullptr;
}

/** Optional Steamworks features must never affect the ownership result. */
std::shared_ptr<const SteamAvatar> read_avatar(HMODULE module, FindInterface find,
                                               std::intptr_t friends, std::uint64_t id) {
    int (*medium)(std::intptr_t, std::uint64_t){};
    bool (*size)(std::intptr_t, int, std::uint32_t*, std::uint32_t*){};
    bool (*pixels)(std::intptr_t, int, std::uint8_t*, int){};
    if (!resolve(module, "SteamAPI_ISteamFriends_GetMediumFriendAvatar", medium)
        || !resolve(module, "SteamAPI_ISteamUtils_GetImageSize", size)
        || !resolve(module, "SteamAPI_ISteamUtils_GetImageRGBA", pixels)) {
        return {};
    }
    // SteamUtils is a global interface. The older bundled DLL uses version 009.
    void* (*getUtils)(){};
    const auto utils = reinterpret_cast<std::intptr_t>(
        resolve(module, "SteamAPI_SteamUtils_v010", getUtils) ? getUtils() : find(0, "SteamUtils009"));
    if (!utils) {
        return {};
    }
    const int image = medium(friends, id);
    std::uint32_t w{}, h{};
    if (image <= 0 || !size(utils, image, &w, &h) || !w || w != h || w > 256) {
        return {};
    }
    auto result = std::make_shared<SteamAvatar>();
    result->width = w;
    result->height = h;
    result->rgba.resize(w * h * 4U);
    if (!pixels(utils, image, result->rgba.data(), static_cast<int>(result->rgba.size()))) {
        return {};
    }
    return result;
}

/** Runs SteamAPI_Shutdown and frees the DLL when the check leaves, whatever the path. */
class Session final {
public:
    explicit Session(HMODULE module) noexcept : m_module(module) {}
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() {
        if (m_shutdown != nullptr) {
            m_shutdown();
        }
        if (m_module != nullptr) {
            FreeLibrary(m_module);
        }
    }
    void started(Shutdown shutdown) noexcept { m_shutdown = shutdown; }

private:
    HMODULE m_module{};
    Shutdown m_shutdown{};
};

[[nodiscard]] bool is_steam_api(const std::filesystem::path& file) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    return !error && size > 0U && size < kSteamApiSizeLimit && signed_by_valve(file);
}

} // namespace

const char* describe(Failure failure) noexcept {
    switch (failure) {
    case Failure::none:
        return "ok";
    case Failure::dllNotFound:
        return tr("No se encontró la steam_api64.dll original de Valve en la carpeta del juego ni en sus copias de seguridad.",
                  "The original Valve steam_api64.dll was not found in the game folder or its backups.");
    case Failure::dllUnsigned:
        return tr("La DLL indicada no está firmada por Valve.", "The specified DLL is not signed by Valve.");
    case Failure::dllLoad:
        return tr("No se pudo cargar la DLL de Steam o le faltan funciones.", "Could not load the Steam DLL or required functions.");
    case Failure::steamNotRunning:
        return tr("Steam no respondió: abre Steam e inicia sesión con la cuenta que tiene Destiny 2.", "Steam did not respond. Sign in with the account that owns Destiny 2.");
    case Failure::interfaces:
        return tr("El cliente de Steam no entregó las interfaces necesarias.", "The Steam client did not provide the required interfaces.");
    }
    return tr("error desconocido", "unknown error");
}

bool signed_by_valve(const std::filesystem::path& file) {
    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = file.c_str();
    WINTRUST_DATA data{};
    data.cbStruct = sizeof(data);
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &fileInfo;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG verdict = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    bool valve = false;
    if (verdict == ERROR_SUCCESS) {
        CRYPT_PROVIDER_DATA* provider = WTHelperProvDataFromStateData(data.hWVTStateData);
        CRYPT_PROVIDER_SGNR* signer = provider != nullptr ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0)
                                                          : nullptr;
        if (signer != nullptr && signer->csCertChain > 0U && signer->pasCertChain != nullptr) {
            std::array<wchar_t, 128> organisation{};
            const DWORD length = CertGetNameStringW(signer->pasCertChain[0].pCert,
                                                    CERT_NAME_ATTR_TYPE,
                                                    0,
                                                    const_cast<char*>(szOID_ORGANIZATION_NAME),
                                                    organisation.data(),
                                                    static_cast<DWORD>(organisation.size()));
            valve = length > 1U && std::wstring_view(organisation.data()) == L"Valve";
        }
    }
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    (void)WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    return valve;
}

std::filesystem::path find_steam_api(const std::filesystem::path& gameRoot) {
    const std::filesystem::path live = gameRoot / L"bin" / L"x64" / L"steam_api64.dll";
    if (is_steam_api(live)) {
        return live;
    }
    // Installers move the original aside before placing a runtime; newest backup first.
    std::vector<std::filesystem::path> found;
    for (const wchar_t* folder : {L".solstice", L".dawn", L".runtime-backups"}) {
        std::error_code error;
        const std::filesystem::path base = gameRoot / folder;
        if (!std::filesystem::is_directory(base, error)) {
            continue;
        }
        for (std::filesystem::recursive_directory_iterator it(
                 base, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             it != end;
             it.increment(error)) {
            if (error) {
                break;
            }
            if (it->is_regular_file(error) && _wcsicmp(it->path().filename().c_str(), L"steam_api64.dll") == 0) {
                found.push_back(it->path());
            }
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a > b; });
    for (const auto& candidate : found) {
        if (is_steam_api(candidate)) {
            return candidate;
        }
    }
    return {};
}

Failure check_ownership(const std::filesystem::path& steamApi,
                        const std::vector<std::uint32_t>& probes,
                        OwnershipReport& report) {
    if (!signed_by_valve(steamApi)) {
        return Failure::dllUnsigned;
    }
    // Steam reads the app from these variables when there is no steam_appid.txt beside the launcher.
    const std::wstring app = std::to_wstring(kDestinyAppId);
    SetEnvironmentVariableW(L"SteamAppId", app.c_str());
    SetEnvironmentVariableW(L"SteamGameId", app.c_str());
    const HMODULE module = LoadLibraryExW(steamApi.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (module == nullptr) {
        return Failure::dllLoad;
    }
    Session session(module);
    Init init{};
    Shutdown shutdown{};
    GetUser user{};
    FindInterface find{};
    AppsOwnsApp ownsApp{};
    AppsFlag subscribed{};
    AppsFlag familyShared{};
    AppsDlcCount dlcCount{};
    AppsDlcData dlcData{};
    UserSteamId steamId{};
    FriendsName personaName{};
    if (!resolve(module, "SteamAPI_Init", init) || !resolve(module, "SteamAPI_Shutdown", shutdown)
        || !resolve(module, "SteamAPI_GetHSteamUser", user)
        || !resolve(module, "SteamInternal_FindOrCreateUserInterface", find)
        || !resolve(module, "SteamAPI_ISteamApps_BIsSubscribedApp", ownsApp)
        || !resolve(module, "SteamAPI_ISteamApps_BIsSubscribed", subscribed)
        || !resolve(module, "SteamAPI_ISteamApps_BIsSubscribedFromFamilySharing", familyShared)
        || !resolve(module, "SteamAPI_ISteamApps_GetDLCCount", dlcCount)
        || !resolve(module, "SteamAPI_ISteamApps_BGetDLCDataByIndex", dlcData)
        || !resolve(module, "SteamAPI_ISteamUser_GetSteamID", steamId)
        || !resolve(module, "SteamAPI_ISteamFriends_GetPersonaName", personaName)) {
        return Failure::dllLoad;
    }
    if (!init()) {
        return Failure::steamNotRunning;
    }
    session.started(shutdown);
    const std::int32_t handle = user();
    const auto apps = reinterpret_cast<std::intptr_t>(find(handle, kAppsVersion));
    const auto steamUser = reinterpret_cast<std::intptr_t>(find(handle, kUserVersion));
    const auto friends = reinterpret_cast<std::intptr_t>(find(handle, kFriendsVersion));
    if (apps == 0 || steamUser == 0 || friends == 0) {
        return Failure::interfaces;
    }
    const char* name = personaName(friends);
    report.personaName = name != nullptr ? name : "";
    const auto accountId = steamId(steamUser);
    const std::string id = std::to_string(accountId);
    report.steamIdTail = id.size() > 4U ? id.substr(id.size() - 4U) : id;
    report.ownsBaseGame = subscribed(apps);
    report.familyShared = familyShared(apps);
    report.dlc.clear();
    const int count = dlcCount(apps);
    for (int index = 0; index < count; ++index) {
        DlcEntry entry{};
        std::array<char, kDlcNameCapacity> buffer{};
        bool available = false;
        if (!dlcData(apps, index, &entry.appId, &available, buffer.data(), kDlcNameCapacity)) {
            continue;
        }
        entry.available = available;
        entry.name.assign(buffer.data(), strnlen(buffer.data(), buffer.size()));
        entry.owned = ownsApp(apps, entry.appId);
        report.dlc.push_back(std::move(entry));
    }
    report.requirements.clear();
    for (const Requirement& requirement : kRequirements) {
        report.requirements.push_back(ownsApp(apps, requirement.appId));
    }
    report.probes.clear();
    for (const std::uint32_t probe : probes) {
        report.probes.emplace_back(probe, ownsApp(apps, probe));
    }
    report.avatar = read_avatar(module, find, friends, accountId);
    return Failure::none;
}

} // namespace solstice::launcher
