#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include <vector>

#include "mod_manager.h"
#include "campaign_content.h"
#include "update_client.h"
#include "steam_ownership.h"

namespace solstice::launcher {

/** Where the ownership check stands. */
enum class CheckPhase : std::uint8_t {
    idle,
    awaitingSteam,
    running,
    done,
    failed,
};

/** Test-only states for screenshots: the launcher shows them and never lets Play through. */
enum class Simulation : std::uint8_t {
    none,
    missing,  ///< An account that lacks Shadowkeep.
    noSteam,  ///< Steam closed.
};

/** Where the launcher's own update stands. */
enum class UpdatePhase : std::uint8_t {
    idle,
    checking,
    upToDate,
    available,
    downloading,
    starting,  ///< The verified setup is starting; the launcher closes so the setup can replace it.
    failed,
};

/** A copy of everything the window shows, taken once per frame. */
struct Snapshot final {
    std::filesystem::path gameRoot;
    bool gameFound{};
    bool gameRunning{};
    /** Release recorded in <game>\.solstice\release.json, empty when Project Solstice is not installed. */
    std::string installedRelease;
    /** Runtime identity from the receipt. Older installations only have the package number. */
    std::string solsticeVersion;
    CheckPhase phase{CheckPhase::idle};
    Failure failure{Failure::none};
    OwnershipReport report;
    Simulation simulation{Simulation::none};
    /** Last launch error, empty when none. */
    std::string launchError;
    /** The game's language: "steam.language" in bin\x64\Sunrise\settings.json. */
    std::string language{"english"};
    std::string languageError;
    /** In-game name: the Steam account's (default) or the custom one below. */
    bool useSteamName{true};
    std::string customName;
    /** Why the name preference could not be saved, empty when it was. */
    std::string nameError;
    UpdatePhase updatePhase{UpdatePhase::idle};
    /** The newest published release, once checked. */
    update::Release latest;
    update::Installed installed;
    update::Choice recommended{update::Choice::automatic};
    bool checkAtStartup{true};
    update::Preferences updates;
    bool prefetched{};
    campaigns::Report campaignContent;
    std::string campaignMessage;
    std::string updateError;
    /** Mods in bin\x64\Sunrise\mods, enabled and disabled. */
    std::vector<mods::Mod> mods;
    /** The result of the last mod action, shown on the Mods page. */
    std::string modMessage;
    bool modMessageIsError{};
    bool modBusy{};
    bool hideModWarning{};
};

/**
 * The launcher's state: the game folder, the Steam check (on a worker thread, so the window never waits on Steam)
 * and the launch. The check holds the Steam API only while it runs, then shuts it down.
 */
class Model final {
public:
    Model(std::filesystem::path gameRoot, Simulation simulation);
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    ~Model();

    /** Starts a fresh ownership check unless one is running. */
    void start_check();
    /** Forget local account data while the user manages the session in Steam. */
    void await_steam_session();
    /** Re-reads the installed release and whether the game is running. */
    void refresh_game();
    [[nodiscard]] Snapshot snapshot() const;
    /** True when Play may be pressed: requirements met, Project Solstice installed, game folder found, game closed. */
    [[nodiscard]] static bool can_play(const Snapshot& state) noexcept;
    /** Starts destiny2.exe from the game folder after re-checking can_play. */
    void play();
    /** Uses another game folder (remembered for next time) and checks again. @return False when it has no destiny2.exe. */
    bool set_game_root(const std::filesystem::path& root);
    /** Saves the game's language for the next start. */
    void set_language(const std::string& token);
    /** Saves which name the game shows; it is written into settings.json when Play is pressed. */
    void set_player_name(bool useSteamName, const std::string& customName);
    /** Asks GitHub (or a test feed) for the newest release, on a worker thread. */
    void start_update_check(std::wstring feed);
    /** Downloads and verifies the newest setup, then starts it; the window closes once updatePhase is starting. */
    void start_update(update::Choice choice = update::Choice::automatic, bool downloadOnly = false);
    [[nodiscard]] bool change_preferences(update::Preferences value);
    [[nodiscard]] bool set_check_at_startup(bool enabled);
    /** Re-reads the mods folder. */
    void refresh_mods();
    void check_campaigns(const std::filesystem::path& source = {});
    void set_mod_warning_hidden(bool hidden);
    void set_mod_enabled(const std::string& id, bool enabled);
    /** Installs a mod from a .zip or a folder, on a worker thread. */
    void install_mod(const std::filesystem::path& source);
    void remove_mod(const std::string& id);
    /** Extra arguments for the setup an update starts (tests pass --test so no shortcuts are made). */
    void set_setup_arguments(std::wstring extra) { m_setupExtra = std::move(extra); }

private:
    mutable std::mutex m_lock;
    Snapshot m_state;
    std::thread m_worker;
    std::thread m_updateWorker;
    std::thread m_modWorker;
    std::wstring m_feed;
    std::wstring m_setupExtra;
};

/**
 * Finds the Destiny 2 folder: the one chosen last time (remembered in %LOCALAPPDATA%\ProjectSolstice\launcher.txt),
 * then a folder at or above the launcher, then "steamapps\common\Destiny 2" in each Steam library.
 * @return The folder holding destiny2.exe, else an empty path.
 */
[[nodiscard]] std::filesystem::path find_game_root();

/** Saves the game folder for the launcher's next start (one line in %LOCALAPPDATA%\ProjectSolstice\launcher.txt). */
[[nodiscard]] bool remember_channel(bool nightly);
void remember_game_root(const std::filesystem::path& root);

/** @return destiny2.exe's FileVersion string, such as 86657.20.08.23.1800.d2_rc, or empty when unreadable. */
[[nodiscard]] std::string game_file_version(const std::filesystem::path& root);

/** @return True while a destiny2.exe process is running. */
[[nodiscard]] bool destiny_running();

/** @return The release recorded in <root>\.solstice\release.json, or empty when Project Solstice is not installed. */
[[nodiscard]] std::string read_installed_release(const std::filesystem::path& root, bool nightly = false);

/** Opens the Windows folder picker. @return The chosen folder, or an empty path when cancelled. */
[[nodiscard]] std::filesystem::path pick_folder(void* owner, bool scripts = false);

/** Opens the Windows file picker for a .zip. @return The chosen file, or an empty path when cancelled. */
[[nodiscard]] std::filesystem::path pick_zip(void* owner);

} // namespace solstice::launcher
