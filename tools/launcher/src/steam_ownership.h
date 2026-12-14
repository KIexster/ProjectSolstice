#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace solstice::launcher {

/** Destiny 2's Steam app. The base game is free, so owning it proves nothing by itself. */
inline constexpr std::uint32_t kDestinyAppId = 1085660U;

/** A paid expansion the account must own to play Project Solstice. */
struct Requirement final {
    std::uint32_t appId;
    const char* name;
};

/**
 * The paid expansions out when build 86657 shipped (August 2020): both are required (the user's decision,
 * 2026-12-11). The base game is free on Steam and is not enough on its own.
 */
inline constexpr Requirement kRequirements[] = {
    {1090150U, "Destiny 2: Forsaken"},
    {1090200U, "Destiny 2: Shadowkeep"},
};

/** One downloadable content entry Steam lists for Destiny 2, with this account's ownership of it. */
struct DlcEntry final {
    std::uint32_t appId{};
    std::string name;
    /** Steam lists it as available in this account's region. */
    bool available{};
    /** This account owns it (Steam's BIsSubscribedApp). */
    bool owned{};
};

struct SteamAvatar final {
    std::uint32_t width{}, height{};
    std::vector<std::uint8_t> rgba;
};

/** What the Steam client on this PC reports for the signed-in account. */
struct OwnershipReport final {
    /** Display name of the signed-in account, as Steam shows it to its owner. */
    std::string personaName;
    // Share immutable pixels across snapshots without copying them on every frame.
    std::shared_ptr<const SteamAvatar> avatar;
    /** The last four digits of the SteamID64: enough to tell accounts apart in logs, not to identify one. */
    std::string steamIdTail;
    bool ownsBaseGame{};
    /** The base game comes from Steam Family Sharing rather than this account. */
    bool familyShared{};
    std::vector<DlcEntry> dlc;
    /** Extra app ids asked for on the command line, with this account's ownership of each. */
    std::vector<std::pair<std::uint32_t, bool>> probes;
    /** Ownership of each entry of kRequirements, in the same order. */
    std::vector<bool> requirements;
    /** True when the account owns every required expansion. */
    [[nodiscard]] bool meets_requirements() const noexcept {
        return !requirements.empty() && std::find(requirements.begin(), requirements.end(), false) == requirements.end();
    }
};

/** Why a check could not run. */
enum class Failure : std::uint8_t {
    none,
    dllNotFound,     ///< No Valve-signed steam_api64.dll in the game folder or its backups.
    dllUnsigned,     ///< The DLL named on the command line is not signed by Valve.
    dllLoad,         ///< LoadLibrary failed or an export is missing.
    steamNotRunning, ///< SteamAPI_Init failed: Steam is closed, signed out, or the account lacks the app.
    interfaces,      ///< The Steam client did not hand out the user, apps or friends interface.
};

[[nodiscard]] const char* describe(Failure failure) noexcept;

/**
 * Finds the game's original Steamworks DLL: bin\x64\steam_api64.dll when it is Valve's own, otherwise a Valve-signed
 * copy kept by an installer under .solstice, .dawn or .runtime-backups. Every candidate's Authenticode signature
 * must verify and name Valve before it is used.
 * @param gameRoot The Destiny 2 folder (the one holding destiny2.exe).
 * @return The DLL path, or an empty path when none qualifies.
 */
[[nodiscard]] std::filesystem::path find_steam_api(const std::filesystem::path& gameRoot);

/** @return True when the file's Authenticode signature verifies and its signer's organisation is Valve. */
[[nodiscard]] bool signed_by_valve(const std::filesystem::path& file);

/**
 * Asks the Steam client on this PC, through the given Steamworks DLL, who is signed in and which Destiny 2
 * content that account owns. Reads only; it never sees or stores a password, token or session.
 * @param steamApi A Valve-signed steam_api64.dll.
 * @param probes Further app ids to check (any app, not only Destiny 2 content).
 * @param report Receives the result on success.
 * @return Failure::none on success.
 */
[[nodiscard]] Failure check_ownership(const std::filesystem::path& steamApi,
                                     const std::vector<std::uint32_t>& probes,
                                     OwnershipReport& report);

} // namespace solstice::launcher
