#pragma once

#include "update_client.h"

#include <array>
#include <filesystem>
#include <string_view>

namespace solstice::launcher::campaigns {

struct File {
    const char* path;
    std::string_view digest;
};

// SHA-256 of the unmodified Git blobs in stanuwu/SunriseMissions at
// f360baf2b49f2da0840140c994d28adfa62f50f4. No scripts are embedded.
inline constexpr std::array<File, 6> files{{
    {"lib/campaign.lua", "3f4addde413226b344006c5b45a5794e044f65e97bd7711dd4958508fabdf5ed"},
    {"lib/flow.lua", "dcc6469ab8a162f391a36ea646cab93badffecd979a14e9686ff47e68016f8a6"},
    {"lib/mission_lib.lua", "8be1c291fe8e4f1d398914023e3f7e3e000e716303fc5ff4e4d993e4345053a9"},
    {"mission_launchpad/mission_launchpad.lua", "b2f99331acae0e06bcf2499ccc5cd17a542d4fc644bb3d98ad2559afa558fdf3"},
    {"mission_towerfall/mission_towerfall.lua", "1b58575fdfd39100b31b0da25b21b28c33efaeb93f662a0452c07185c78be489"},
    {"mission_journey/mission_journey.lua", "c6e7664825a065cca2727c4cc5f1cf52ffa91489844acf54374132a1cd47f56a"},
}};

enum class Status { missing, different, verified };
struct Report {
    std::array<Status, files.size()> status{};

    // Unrelated missions never prevent New Light from starting.
    [[nodiscard]] std::size_t issue(std::size_t mission) const noexcept {
        for (const auto problem : {Status::missing, Status::different}) {
            for (std::size_t i = 0; i < 3; ++i) {
                if (status[i] == problem) {
                    return i;
                }
            }
            if (status[mission] == problem) {
                return mission;
            }
        }
        return files.size();
    }
};

/**
 * The folder the runtime reads: bin\x64\Solstice\scripts, or the legacy bin\x64\Sunrise\scripts while
 * only that one exists. Same rule as core::path::scripts_directory in the DLL.
 */
[[nodiscard]] inline std::filesystem::path scripts(const std::filesystem::path& root) {
    const auto bin = root / "bin" / "x64";
    std::error_code ec;
    if (!std::filesystem::is_directory(bin / "Solstice" / "scripts", ec)
        && std::filesystem::is_directory(bin / "Sunrise" / "scripts", ec)) {
        return bin / "Sunrise" / "scripts";
    }
    return bin / "Solstice" / "scripts";
}

[[nodiscard]] inline Status inspect(const std::filesystem::path& path, std::string_view digest) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return Status::missing;
    }
    const auto bytes = std::filesystem::file_size(path, ec);
    if (ec || !bytes) {
        return Status::missing;
    }
    return bytes <= 1024 * 1024 && update::sha256_hex(path) == digest ? Status::verified : Status::different;
}

[[nodiscard]] inline Report check(const std::filesystem::path& folder) {
    Report report;
    for (std::size_t i = 0; i < files.size(); ++i) {
        report.status[i] = inspect(folder / files[i].path, files[i].digest);
    }
    return report;
}

/** Only known, missing files are eligible. No recursive copying or replacement of user scripts. */
[[nodiscard]] std::size_t import_missing(const std::filesystem::path& root, const std::filesystem::path& source);

} // namespace solstice::launcher::campaigns
