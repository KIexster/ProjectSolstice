#include "solstice_runtime.h"

#include <Windows.h>

#include <string>

#include "../../client/runtime/host/game_host_classification.h"
#include "../../core/filesystem/path.h"
#include "../../core/logging/log.h"
#include "../../middleware/content/packages/table_merge/table_merge.h"
#include "../compatibility/client_identity.h"
#include "../core/module_registry.h"
#include "../version.h"

namespace solstice::runtime {
namespace {

namespace log = sunrise::core::log;
namespace path = sunrise::core::path;
namespace host = sunrise::client::runtime::host;

constexpr wchar_t kConfigFile[] = L"solstice.json";
constexpr wchar_t kInvalidSuffix[] = L".invalid";
constexpr wchar_t kTemporarySuffix[] = L".tmp";
/** The DOS and NT headers of a mapped image lie within its first page. */
constexpr std::uint64_t kHeaderBytes = 0x1000;

config::Config g_config{};

enum class ReadResult { ok, missing, failed };

[[nodiscard]] ReadResult read_file(const wchar_t* file, std::string& output) noexcept {
    const HANDLE handle = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? ReadResult::missing
                                                                              : ReadResult::failed;
    }
    LARGE_INTEGER size{};
    ReadResult result = ReadResult::failed;
    if (GetFileSizeEx(handle, &size) && size.QuadPart >= 0
        && static_cast<std::uint64_t>(size.QuadPart) <= config::kMaxFileBytes) {
        try {
            output.resize(static_cast<std::size_t>(size.QuadPart));
        } catch (...) {
            CloseHandle(handle);
            return ReadResult::failed;
        }
        DWORD read = 0;
        if (output.empty()
            || (ReadFile(handle, output.data(), static_cast<DWORD>(output.size()), &read, nullptr)
                && read == output.size())) {
            result = ReadResult::ok;
        }
    } else if (GetFileSizeEx(handle, &size)) {
        // Too large: hand back a marker the parser refuses, so the file is set aside.
        output.assign(config::kMaxFileBytes + 1, ' ');
        result = ReadResult::ok;
    }
    CloseHandle(handle);
    return result;
}

/** Writes through a temporary file so a crash never leaves a half-written configuration. */
[[nodiscard]] bool write_file(const std::wstring& file, const std::string& text) noexcept {
    try {
        const std::wstring temporary = file + kTemporarySuffix;
        const HANDLE handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return false;
        }
        DWORD written = 0;
        const bool ok =
            WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)
            && written == text.size() && FlushFileBuffers(handle);
        CloseHandle(handle);
        if (!ok) {
            DeleteFileW(temporary.c_str());
            return false;
        }
        return MoveFileExW(temporary.c_str(), file.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
               != FALSE;
    } catch (...) {
        return false;
    }
}

struct BootContext {
    void* module{};
};

bool start_config(void*) noexcept {
    g_config = config::Config{};
    path::Buffer buffer;
    if (!path::artifact_file(kConfigFile, buffer)) {
        log::write(log::Channel::core, log::Level::warn,
                   "ev=solstice stage=config result=defaults reason=path");
        return true;
    }
    std::wstring file;
    std::string text;
    try {
        file.assign(buffer.chars.data(), buffer.length);
    } catch (...) {
        return true;
    }
    switch (read_file(file.c_str(), text)) {
    case ReadResult::missing:
        log::writef(log::Channel::core, log::Level::info,
                    "ev=solstice stage=config result=created written=%d",
                    write_file(file, config::serialize(g_config)) ? 1 : 0);
        return true;
    case ReadResult::failed:
        // Never block the boot on the configuration: defaults are always valid.
        log::write(log::Channel::core, log::Level::warn,
                   "ev=solstice stage=config result=defaults reason=read");
        return true;
    case ReadResult::ok:
        break;
    }
    config::Config parsed{};
    const config::ParseResult result = config::parse(text, parsed);
    switch (result.status) {
    case config::ParseStatus::ok:
        g_config = parsed;
        log::writef(log::Channel::core, log::Level::info,
                    "ev=solstice stage=config result=ok schema=%u unknown_keys=%zu",
                    g_config.schemaVersion, result.unknownKeys);
        return true;
    case config::ParseStatus::newerSchema:
        // Written by a newer Solstice: keep it untouched for that version.
        log::write(log::Channel::core, log::Level::warn,
                   "ev=solstice stage=config result=defaults reason=newer_schema");
        return true;
    case config::ParseStatus::invalid: {
        bool setAside = false;
        try {
            const std::wstring invalid = file + kInvalidSuffix;
            setAside = MoveFileExW(file.c_str(), invalid.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
        } catch (...) {
        }
        const bool written = setAside && write_file(file, config::serialize(g_config));
        const std::string key(result.key);
        log::writef(log::Channel::core, log::Level::error,
                    "ev=solstice stage=config result=recovered offset=%zu key=%s set_aside=%d "
                    "written=%d",
                    result.offset, key.c_str(), setAside ? 1 : 0, written ? 1 : 0);
        return true;
    }
    }
    return true;
}

bool start_compatibility(void*) noexcept {
    // Tools that load the DLL outside the game have no client to check.
    if (host::current_requirement() == host::NetworkRequirement::notApplicable) {
        log::write(log::Channel::core, log::Level::info,
                   "ev=solstice stage=compatibility result=skipped reason=not_game_host");
        return true;
    }
    const compatibility::ClientIdentity identity =
        compatibility::read_image(GetModuleHandleW(nullptr), kHeaderBytes);
    const compatibility::Verdict verdict = compatibility::classify(identity);
    log::writef(log::Channel::core,
                verdict == compatibility::Verdict::supported ? log::Level::info : log::Level::error,
                "ev=solstice stage=compatibility result=%s timestamp=0x%08X image_size=0x%08X "
                "enforced=%d",
                compatibility::verdict_name(verdict).data(), identity.timestamp, identity.imageSize,
                g_config.enforceClientCheck ? 1 : 0);
    if (verdict == compatibility::Verdict::supported || !g_config.enforceClientCheck) {
        return true;
    }
    MessageBoxW(nullptr,
                L"Project Solstice no es compatible con este cliente de Destiny 2.\n\n"
                L"Se necesita la build 86657.20.08.23.1800.d2_rc. Solstice no se cargará para "
                L"evitar un cierre inesperado.\n\n"
                L"Revisa el registro en bin\\x64\\Sunrise\\logs o desactiva la comprobación con "
                L"\"enforceClientCheck\": false en solstice.json.",
                L"Project Solstice", MB_OK | MB_ICONERROR);
    return false;
}

bool start_features(void*) noexcept {
    const config::Features& f = g_config.features;
    log::writef(log::Channel::core, log::Level::info,
                "ev=solstice stage=features third_person_camera=%d loadout_studio=%d "
                "movement_without_cheats=%d sorted_index_merge=%d",
                f.thirdPersonCamera ? 1 : 0, f.loadoutStudio ? 1 : 0,
                f.movementWithoutCheats ? 1 : 0, f.sortedIndexMerge ? 1 : 0);
    sunrise::middleware::content::packages::table_merge::set_sorted_index_enabled(
        f.sortedIndexMerge);
    return true;
}

core::ModuleRegistry g_registry{};

} // namespace

bool initialize(void* module) noexcept {
    g_registry = core::ModuleRegistry{};
    core::ModuleSpec configSpec{};
    configSpec.name = "solstice.config";
    configSpec.start = &start_config;

    core::ModuleSpec compatibilitySpec{};
    compatibilitySpec.name = "solstice.compatibility";
    compatibilitySpec.dependencies[0] = "solstice.config";
    compatibilitySpec.dependencyCount = 1;
    compatibilitySpec.start = &start_compatibility;

    core::ModuleSpec featuresSpec{};
    featuresSpec.name = "solstice.features";
    featuresSpec.dependencies[0] = "solstice.compatibility";
    featuresSpec.dependencyCount = 1;
    featuresSpec.start = &start_features;

    BootContext context{module};
    core::Status status = g_registry.add(configSpec);
    if (status == core::Status::ok) status = g_registry.add(compatibilitySpec);
    if (status == core::Status::ok) status = g_registry.add(featuresSpec);
    if (status == core::Status::ok) status = g_registry.resolve();
    if (status == core::Status::ok) status = g_registry.start(&context);

    const std::string version(kVersion);
    const std::string failed(g_registry.failed_module());
    log::writef(log::Channel::core,
                status == core::Status::ok ? log::Level::info : log::Level::error,
                "ev=solstice stage=boot version=%s result=%s module=%s", version.c_str(),
                core::status_name(status).data(), failed.c_str());
    if (status != core::Status::ok) {
        g_config = config::Config{};
    }
    return status == core::Status::ok;
}

void shutdown() noexcept {
    g_registry.stop(nullptr);
    g_config = config::Config{};
}

const config::Features& features() noexcept {
    return g_config.features;
}

const config::Config& active() noexcept {
    return g_config;
}

} // namespace solstice::runtime
