#pragma once

#include <filesystem>
#include <string>

namespace solstice::launcher::update {

/** The GitHub releases the launcher reads: public, so no token is needed or stored. */
inline constexpr const wchar_t* kDefaultFeed = L"https://api.github.com/repos/KIexster/ProjectSolstice/releases/latest";

/** The newest published release, as far as the launcher needs it. */
struct Release final {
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

/**
 * Downloads the release's setup into folder and checks it against the published SHA-256. A file that does not match
 * is deleted.
 * @param setup Receives the verified setup's path.
 * @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string download_setup(const Release& release, const std::filesystem::path& folder,
                                         std::filesystem::path& setup);

} // namespace solstice::launcher::update
