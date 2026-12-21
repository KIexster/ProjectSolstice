#include "red_war.h"

#include <Windows.h>

#include <array>
#include <atomic>
#include <cstdio>

#include "../../core/filesystem/path.h"
#include "../../core/logging/log.h"
#include "../../solstice/red_war.h"
#include "../../state/build_data/activities/activity_catalog.h"
#include "../../state/investment/intro.h"
#include "../../state/runtime/runtime.h"
#include "mission_launch.h"

namespace sunrise::client::activity::red_war {
namespace {

namespace campaign = solstice::red_war;
namespace log = core::log;
namespace launch = mission_launch;
namespace store = state::investment::store;
using Stage = store::IntroStage;

struct Quest {
    std::uint64_t account{};
    std::uint64_t character{};
    std::uint64_t instance{};
    Stage intro{};
    bool operator==(const Quest&) const = default;
};

[[nodiscard]] Quest selected_quest() noexcept {
    const auto account = state::bound_account_snapshot();
    for (const auto& character : account.characters) {
        if (!character.selected || !character.soid) {
            continue;
        }
        const auto intro = store::intro_stage(character.soid);
        if (intro != Stage::none) {
            return {account.primarySoid, character.soid, 0, intro};
        }
        for (std::size_t i = 0; i < character.inventory.count; ++i) {
            const auto& item = character.inventory.values[i];
            if (item.definitionHash == campaign::kQuest && item.quantity > 0 && item.instanceSoid) {
                return {account.primarySoid, character.soid, item.instanceSoid};
            }
        }
    }
    return {};
}

// Only the game thread touches this state. The quest itself stays in the native inventory.
Quest g_quest{};
campaign::Progress g_progress{};
core::path::Buffer g_file{};
std::array<wchar_t, 80> g_key{};
std::uint64_t g_due{};
bool g_checked{};
bool g_launching{};
unsigned g_retries{};

// The player can be back in orbit before the State writer confirms the end of the mission they
// left. That attempt stays accepted until a new attempt arrives or another quest is selected.
struct Attempt {
    std::uint64_t session{};
    std::uint64_t revision{};
};
Attempt g_late{};

// A confirmed step that is not on disk yet. Nothing launches until it is written, so a failed
// save can neither drop the step nor send the player back into the mission they finished.
enum class Save { none, newLight, tower, homecoming, redWar };
struct Unsaved {
    Save kind{};
    unsigned next{};
    std::uint64_t retryAt{};
    bool reported{};
};
Unsaved g_unsaved{};
std::atomic<Countdown> g_hint{};
std::atomic<Notice> g_notice{};
unsigned g_readRetries{};

void request_activity(std::uint16_t index) noexcept {
    g_launching = launch::request(index);
    if (!g_launching) {
        g_notice.store(Notice::launchFailed);
    }
}
Countdown g_pending{};

void clear_hint() noexcept {
    if (g_pending.seconds) {
        g_pending = {};
        g_hint.store({});
    }
}

[[nodiscard]] bool load(Quest quest) noexcept {
    if (!core::path::artifact_file(L"campaigns.ini", g_file)) {
        return false;
    }
    swprintf_s(g_key.data(), g_key.size(), L"%llu-%llu-%llu",
               quest.account, quest.character, quest.instance);
    if (!(quest == g_quest)) {
        g_late = {};
    }
    g_progress = {};
    g_progress.next = GetPrivateProfileIntW(L"RedWar", g_key.data(), 0, g_file.chars.data());
    g_quest = quest;
    return g_progress.next < campaign::kRoute.size();
}

[[nodiscard]] bool write_unsaved() noexcept {
    switch (g_unsaved.kind) {
    case Save::homecoming:
        return store::advance_intro(g_quest.character, Stage::homecoming);
    case Save::newLight:
        return store::advance_intro(g_quest.character, Stage::newLight);
    case Save::tower:
        return store::advance_intro(g_quest.character, Stage::tower);
    case Save::redWar: {
        wchar_t value[16]{};
        swprintf_s(value, L"%u", g_unsaved.next);
        return WritePrivateProfileStringW(L"RedWar", g_key.data(), value, g_file.chars.data()) != FALSE;
    }
    case Save::none:
        break;
    }
    return true;
}

void save(std::uint64_t now) noexcept {
    if (write_unsaved()) {
        if (g_unsaved.kind == Save::redWar) {
            log::writef(log::Channel::client, log::Level::info, "ev=red_war completed=%u", g_unsaved.next);
        }
        g_unsaved = {};
        if (g_notice.load() == Notice::saveFailed) {
            g_notice.store(Notice::none);
        }
        return;
    }
    if (!g_unsaved.reported) {
        g_unsaved.reported = true;
        log::write(log::Channel::client, log::Level::warn,
                   g_unsaved.kind == Save::redWar ? "ev=red_war result=save_failed retry=1"
                                                  : "ev=new_light result=save_failed retry=1");
    }
    g_unsaved.retryAt = now + 1000;
}

void accept(const campaign::Completion& event, std::uint64_t now) noexcept {
    if (g_unsaved.kind != Save::none) {
        return;
    }
    auto updated = g_progress;
    if (!updated.complete(event.session, event.revision)) {
        // Once a new launch is under way the late confirmation would advance past it.
        campaign::Progress late{g_progress.next, g_late.session, g_late.revision};
        if (g_launching || !late.complete(event.session, event.revision)) {
            return;
        }
        updated = late;
    }
    g_late = {};
    if (g_quest.intro == Stage::homecoming) {
        g_progress = {};
        g_unsaved = {Save::homecoming};
    } else if (g_quest.intro == Stage::newLight) {
        g_progress = {};
        g_unsaved = {Save::newLight};
    } else {
        g_progress = updated;
        g_unsaved = {Save::redWar, updated.next};
    }
    save(now);
}

void check_completion(std::uint64_t now) noexcept {
    campaign::completed.drain([now](const campaign::Completion& event) noexcept { accept(event, now); });
    if (g_unsaved.kind != Save::none && now >= g_unsaved.retryAt) {
        save(now);
    }
}

[[nodiscard]] bool has_script(std::string_view package) noexcept {
    core::path::Buffer path{};
    if (!core::path::scripts_directory(path)) {
        return false;
    }
    wchar_t suffix[128]{};
    if (swprintf_s(suffix, L"\\%hs\\%hs.lua", package.data(), package.data()) < 0
        || !core::path::append(path, suffix)) {
        return false;
    }
    WIN32_FILE_ATTRIBUTE_DATA file{};
    return GetFileAttributesExW(path.chars.data(), GetFileExInfoStandard, &file)
           && !(file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (file.nFileSizeLow || file.nFileSizeHigh);
}

} // namespace

Countdown countdown() noexcept {
    return g_hint.load();
}

Notice notice() noexcept {
    return g_notice.load();
}

void poll(bool orbit, bool busy, std::uint64_t now, bool cancel, bool retry) noexcept {
    check_completion(now);
    if (!orbit) {
        g_notice.store(Notice::none);
        g_readRetries = 0;
        clear_hint();
        g_due = 0;
        g_checked = false;
        g_retries = 0;
        return;
    }
    if (g_unsaved.kind != Save::none) {
        g_notice.store(Notice::saveFailed);
        clear_hint();
        return;
    }
    if (cancel && (g_pending.seconds || g_notice.load() != Notice::none)) {
        clear_hint();
        g_notice.store(Notice::none);
        g_checked = true;
        return;
    }
    if (busy || g_launching) {
        // A manual choice during the countdown wins. An occupied Director before
        // the first orbit check only delays the check until the Director is idle.
        if (g_pending.seconds) {
            clear_hint();
            g_checked = true;
        }
        g_due = 0;
        return;
    }
    if (retry && g_notice.load() != Notice::none) {
        g_notice.store(Notice::none);
        g_checked = false;
        g_due = now;
        g_retries = g_readRetries = 0;
    }
    if (g_checked) {
        return;
    }
    if (!g_due) {
        g_due = now + 1000;
        return;
    }
    if (now < g_due) {
        if (g_pending.seconds) {
            const auto seconds = static_cast<std::uint8_t>((g_due - now + 999) / 1000);
            if (seconds != g_pending.seconds) {
                g_pending.seconds = seconds;
                g_hint.store(g_pending);
            }
        }
        return;
    }
    if (g_pending.seconds) {
        const auto index = g_pending.index;
        clear_hint();
        g_checked = true;
        const auto rows = state::build_data::activities::entries();
        const auto selected = selected_quest();
        if (selected.intro == Stage::unavailable) {
            g_notice.store(Notice::readFailed);
        } else if (selected == g_quest) {
            if (index >= rows.size() || !g_progress.matches(rows[index].hash, rows[index].name())) {
                g_notice.store(Notice::noActivity);
            } else if (!has_script(rows[index].name())) {
                g_notice.store(Notice::missingScript);
            } else {
                request_activity(index);
            }
        }
        return;
    }
    g_checked = true;
    const Quest quest = selected_quest();
    if (quest.intro == Stage::unavailable) {
        if (!g_readRetries) {
            log::write(log::Channel::client, log::Level::warn, "ev=new_light result=read_failed");
        }
        g_notice.store(Notice::readFailed);
        if (g_readRetries++ < 3) {
            g_checked = false;
            g_due = now + 1000;
        }
        return;
    }
    g_readRetries = 0;
    g_notice.store(Notice::none);
    if (g_progress.session && quest == g_quest) {
        // Leaving an unfinished mission must not immediately put the player back in it. Its
        // confirmation may still be on the way, so keep accepting that attempt.
        g_late = {g_progress.session, g_progress.revision};
        g_progress.session = g_progress.revision = 0;
        return;
    }
    // The first trip uses the same validated Director request as the campaign. No Hub or quest
    // acquisition is required. A failed request never consumes the saved introduction.
    if (quest.intro != Stage::none) {
        const bool homecoming = quest.intro == Stage::homecoming;
        // On a cold start the SDK can take longer than the Director launch timeout.
        // Wait in orbit without occupying the Director or consuming the introduction.
        if (homecoming && !launch::catalog_ready()) {
            g_checked = false;
            g_due = now + 1000;
            return;
        }
        const std::string_view package = homecoming ? campaign::kRoute.front().package
            : quest.intro == Stage::newLight ? "mission_launchpad" : "city_tower_social_d2";
        const state::build_data::activities::Definition* match = nullptr;
        for (const auto& row : state::build_data::activities::entries()) {
            if (row.name() != package || (homecoming && row.hash != campaign::kRoute.front().hash)
                || state::build_data::activities::plays_movie(row)) {
                continue;
            }
            if (match) {
                g_notice.store(Notice::ambiguous);
                log::writef(log::Channel::client, log::Level::warn,
                            "ev=new_light ambiguous_activity=%s", package.data());
                return;
            }
            match = &row;
        }
        if (!match) {
            g_notice.store(Notice::noActivity);
            log::writef(log::Channel::client, log::Level::warn,
                        "ev=new_light missing_activity=%s", package.data());
            return;
        }
        if (quest.intro != Stage::tower && !has_script(package)) {
            g_notice.store(Notice::missingScript);
            log::write(log::Channel::client, log::Level::warn, "ev=new_light result=missing_script");
            return;
        }
        if (!(quest == g_quest)) {
            g_late = {};
        }
        g_progress = {};
        g_quest = quest;
        request_activity(match->index);
        return;
    }
    if (!quest.instance || !load(quest)) {
        return;
    }
    const auto rows = state::build_data::activities::entries();
    for (const auto& row : rows) {
        if (!g_progress.matches(row.hash, row.name())) {
            continue;
        }
        if (!has_script(row.name())) {
            g_notice.store(Notice::missingScript);
            log::writef(log::Channel::client, log::Level::warn,
                        "ev=red_war missing_script=%s", row.package.data());
            return;
        }
        if (g_retries) {
            request_activity(row.index);
        } else {
            g_pending = {row.index, static_cast<std::uint8_t>(g_progress.next + 1), 4};
            g_hint.store(g_pending);
            g_due = now + 4000;
            g_checked = false;
        }
        return;
    }
    g_notice.store(Notice::noActivity);
    log::writef(log::Channel::client, log::Level::warn, "ev=red_war missing_activity=%u",
                g_progress.next);
}

void result(launch::Status status, const state::activity::SessionBinding& binding) noexcept {
    if (!g_launching || status == launch::Status::queued) {
        return;
    }
    g_launching = false;
    if (status == launch::Status::arrived) {
        // A new attempt replaces the one the player left.
        g_late = {};
        if (g_quest.intro == Stage::tower) {
            g_unsaved = {Save::tower};
            save(GetTickCount64());
            return;
        }
        g_progress.session = binding.sessionId;
        g_progress.revision = binding.createdRevision;
    } else if (status == launch::Status::notReady && g_retries++ < 10) {
        g_checked = false;
        g_due = GetTickCount64() + 1000;
    } else {
        g_notice.store(Notice::launchFailed);
    }
}

} // namespace sunrise::client::activity::red_war
