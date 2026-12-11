#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace solstice::launcher::setup {

/** The Destiny 2 build Project Solstice runs on, as destiny2.exe reports it. */
inline constexpr const char* kGameVersion = "86657.20.08.23.1800.d2_rc";

enum class Phase { ready, installing, done, failed };

/** One consistent copy of the setup state for drawing a frame. */
struct Snapshot final {
    Phase phase{Phase::ready};
    std::filesystem::path gameRoot;
    bool gameFound{};
    std::string gameVersion;
    bool gameRunning{};
    std::string installedRelease;
    std::string packageRelease;
    bool desktopShortcut{true};
    /** The game language to set after installing (Steam API token, see game_language.h). */
    std::string language{"english"};
    std::vector<std::string> log;
    std::string error;
    std::filesystem::path launcherPath;

    [[nodiscard]] bool version_ok() const { return gameVersion == kGameVersion; }
    /** -1 older than the package, 0 the same, 1 newer (the setup never downgrades), 2 not installed. */
    [[nodiscard]] int installed_vs_package() const;
    /** True when Install may be pressed. */
    [[nodiscard]] bool can_install() const;
};

/**
 * The setup program: unpacks the release ZIP embedded in this executable into <game>\.solstice\setup, runs its
 * Install-Solstice.ps1 (which backs up everything it replaces and refuses to run while the game is open), then adds
 * Start-menu and desktop shortcuts to the launcher. Nothing outside the game folder, the shortcuts and the
 * remembered game folder is written.
 */
class Model final {
public:
    /** @param testMode No shortcuts and no remembered folder: for the automated check on a scratch game folder. */
    Model(std::filesystem::path gameRoot, std::string packageRelease, bool testMode);
    ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;

    void refresh();
    [[nodiscard]] Snapshot snapshot() const;
    bool set_game_root(const std::filesystem::path& root);
    void set_desktop_shortcut(bool enabled);
    void set_language(const std::string& token);
    void start_install();
    /** Opens the installed launcher. */
    void open_launcher() const;

private:
    void run_install(std::filesystem::path root, bool desktop);
    void append(const std::string& line);
    void fail(const std::string& message);

    mutable std::mutex m_lock;
    Snapshot m_state;
    bool m_testMode{};
    /** True once the user picked a language, so a folder change no longer replaces it. */
    bool m_languageChosen{};
    std::string m_installLanguage;
    std::thread m_worker;
};

} // namespace solstice::launcher::setup
