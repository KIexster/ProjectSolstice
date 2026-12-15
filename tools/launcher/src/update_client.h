#pragma once

#include <filesystem>
#include <string>

namespace solstice::launcher::update {

/** The GitHub releases the launcher reads: public, so no token is needed or stored. */
inline constexpr const wchar_t* kDefaultFeed = L"https://api.github.com/repos/KIexster/ProjectSolstice/releases/latest";

inline constexpr const wchar_t* kNightlyFeed = L"https://api.github.com/repos/KIexster/ProjectSolstice/releases/tags/nightly";

[[nodiscard]] bool backup(const std::filesystem::path& root, bool binaries);
struct Preferences {
    bool nightly{};
    bool autoDownload{};
    bool keepPrevious{true};
};
[[nodiscard]] Preferences preferences(const std::filesystem::path& ini, bool installedNightly);
[[nodiscard]] bool save_preferences(const std::filesystem::path& ini, Preferences value);

[[nodiscard]] std::string sha256_hex(const std::filesystem::path& file);

/** Stored separately from the game settings. A missing preference enables checks. */
[[nodiscard]] bool check_on_startup(const std::filesystem::path& ini);
[[nodiscard]] bool save_startup_check(const std::filesystem::path& ini, bool enabled);

enum class Choice { automatic, launcher, solstice, full };

struct Component final {
    std::string url;
    std::string version;
    std::string minimumPeer;
    std::string sha256;
    unsigned long long bytes{};
    bool available{};
};

struct Installed final {
    std::string launcher;
    std::string solstice;
    std::string runtimeRelease;
    bool nightly{};
    std::string launcherSource;
    std::string runtimeSource;
};

/** The newest published release, as far as the launcher needs it. */
struct Release final {
    bool nightly{};
    std::string launcherSource;
    std::string runtimeSource;
    Component launcher;
    Component solstice;
    std::string version;      ///< "0.2.3", from the tag "v0.2.3".
    std::string setupUrl;     ///< ProjectSolstice-Setup-<version>.exe
    std::string checksumUrl;  ///< ProjectSolstice-Setup-<version>.exe.sha256 (both empty when the release lacks them)
};

/**
 * Reads the latest release. feed may be an https URL or, for tests, a local JSON file path; asset URLs in a local
 * feed may be local paths too.
 * @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string fetch_latest(const std::wstring& feed, Release& release);

/** -1, 0 or 1 as a is older than, equal to or newer than b ("0.2.10" > "0.2.9"). */
[[nodiscard]] int compare_versions(const std::string& a, const std::string& b);

/** Resolve independent upgrades, or use the complete installer for migration and incompatible pairs. */
[[nodiscard]] Choice plan(Release& release, const Installed& installed, const std::string& package);

/**
 * Downloads the release's setup into folder and checks it against the published SHA-256. A file that does not match
 * is deleted.
 * @param setup Receives the verified setup's path.
 * @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string download_setup(const Release& release, const std::filesystem::path& folder,
                                         std::filesystem::path& setup, Choice choice = Choice::full);

} // namespace solstice::launcher::update
