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

private:
    mutable std::mutex m_lock;
    Snapshot m_state;
    std::thread m_worker;
};

/** @return The folder above the launcher (or above it again) that holds destiny2.exe, else an empty path. */
[[nodiscard]] std::filesystem::path find_game_root();

} // namespace solstice::launcher
