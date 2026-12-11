#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "steam_ownership.h"

namespace solstice::launcher {

/** Where the ownership check stands. */
enum class CheckPhase : std::uint8_t {
    idle,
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

/** A copy of everything the window shows, taken once per frame. */
struct Snapshot final {
    std::filesystem::path gameRoot;
    bool gameFound{};
    bool gameRunning{};
    /** Release recorded in <game>\.solstice\release.json, empty when Project Solstice is not installed. */
    std::string installedRelease;
    CheckPhase phase{CheckPhase::idle};
    Failure failure{Failure::none};
    OwnershipReport report;
    Simulation simulation{Simulation::none};
    /** Last launch error, empty when none. */
    std::string launchError;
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
    /** Re-reads the installed release and whether the game is running. */
    void refresh_game();
    [[nodiscard]] Snapshot snapshot() const;
    /** True when Play may be pressed: requirements met, Project Solstice installed, game folder found, game closed. */
    [[nodiscard]] static bool can_play(const Snapshot& state) noexcept;
    /** Starts destiny2.exe from the game folder after re-checking can_play. */
    void play();
    /** Uses another game folder (remembered for next time) and checks again. @return False when it has no destiny2.exe. */
    bool set_game_root(const std::filesystem::path& root);

private:
    mutable std::mutex m_lock;
    Snapshot m_state;
    std::thread m_worker;
};

/**
 * Finds the Destiny 2 folder: the one chosen last time (remembered in %LOCALAPPDATA%\ProjectSolstice\launcher.txt),
 * then a folder at or above the launcher, then "steamapps\common\Destiny 2" in each Steam library.
 * @return The folder holding destiny2.exe, else an empty path.
 */
[[nodiscard]] std::filesystem::path find_game_root();

/** Saves the game folder for the launcher's next start (one line in %LOCALAPPDATA%\ProjectSolstice\launcher.txt). */
void remember_game_root(const std::filesystem::path& root);

/** @return destiny2.exe's FileVersion string, such as 86657.20.08.23.1800.d2_rc, or empty when unreadable. */
[[nodiscard]] std::string game_file_version(const std::filesystem::path& root);

/** @return True while a destiny2.exe process is running. */
[[nodiscard]] bool destiny_running();

/** @return The release recorded in <root>\.solstice\release.json, or empty when Project Solstice is not installed. */
[[nodiscard]] std::string read_installed_release(const std::filesystem::path& root);

/** Opens the Windows folder picker. @return The chosen folder, or an empty path when cancelled. */
[[nodiscard]] std::filesystem::path pick_folder(void* owner);

} // namespace solstice::launcher
