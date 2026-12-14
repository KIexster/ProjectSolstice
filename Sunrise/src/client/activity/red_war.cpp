#include "red_war.h"

#include <Windows.h>

#include <array>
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
    const auto account = state::account_snapshot();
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
            if (item.definitionHash == campaign::kQuest && item.quantity > 0) {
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
std::atomic<Countdown> g_hint{};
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
    g_progress = {};
    g_progress.next = GetPrivateProfileIntW(L"RedWar", g_key.data(), 0, g_file.chars.data());
    g_quest = quest;
    return g_progress.next < campaign::kRoute.size();
}

void check_completion() noexcept {
    if (!g_progress.session) {
        return;
    }
    const auto event = campaign::completed.load();
    auto updated = g_progress;
    if (!updated.complete(event.session, event.revision)) {
        return;
    }
    if (g_quest.intro == Stage::newLight) {
        g_progress = {};
        if (!store::advance_intro(g_quest.character, Stage::newLight)) {
            log::write(log::Channel::client, log::Level::warn, "ev=new_light result=save_failed");
        }
        return;
    }
    wchar_t value[16]{};
    swprintf_s(value, L"%u", updated.next);
    if (!WritePrivateProfileStringW(L"RedWar", g_key.data(), value, g_file.chars.data())) {
        log::write(log::Channel::client, log::Level::warn, "ev=red_war result=save_failed");
        g_progress.session = 0;
        g_checked = true;
        return;
    }
    g_progress = updated;
    log::writef(log::Channel::client, log::Level::info, "ev=red_war completed=%u", updated.next);
}

[[nodiscard]] bool has_script(std::string_view package) noexcept {
    core::path::Buffer path{};
    if (!core::path::artifact_file(L"scripts", path)) {
        return false;
    }
    wchar_t suffix[128]{};
    if (swprintf_s(suffix, L"\\%hs\\%hs.lua", package.data(), package.data()) < 0
        || !core::path::append(path, suffix)) {
        return false;
    }
    const auto attributes = GetFileAttributesW(path.chars.data());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

} // namespace

Countdown countdown() noexcept {
    return g_hint.load();
}

void poll(bool orbit, bool busy, std::uint64_t now, bool cancel) noexcept {
    check_completion();
    if (!orbit) {
        clear_hint();
        g_due = 0;
        g_checked = false;
        g_retries = 0;
        return;
    }
    if (busy || (cancel && g_pending.seconds)) {
        clear_hint();
        g_checked = true;
        return;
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
        if (index < rows.size() && g_progress.matches(rows[index].hash, rows[index].name())
            && selected_quest() == g_quest && has_script(rows[index].name())) {
            g_launching = launch::request(index);
        }
        return;
    }
    g_checked = true;
    const Quest quest = selected_quest();
    if (g_progress.session && quest == g_quest) {
        // Leaving an unfinished mission must not immediately put the player back in it.
        g_progress = {};
        return;
    }
    // The first trip uses the same validated Director request as the campaign. No Hub or quest
    // acquisition is required. A failed request never consumes the saved introduction.
    if (quest.intro != Stage::none) {
        const std::string_view package = quest.intro == Stage::newLight
                                             ? "mission_launchpad" : "city_tower_social_d2";
        for (const auto& row : state::build_data::activities::entries()) {
            if (row.name() != package || state::build_data::activities::plays_movie(row)) {
                continue;
            }
            if (quest.intro == Stage::newLight && !has_script(package)) {
                log::write(log::Channel::client, log::Level::warn, "ev=new_light result=missing_script");
                return;
            }
            g_progress = {};
            g_quest = quest;
            g_launching = launch::request(row.index);
            return;
        }
        log::writef(log::Channel::client, log::Level::warn,
                    "ev=new_light missing_activity=%s", package.data());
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
            log::writef(log::Channel::client, log::Level::warn,
                        "ev=red_war missing_script=%s", row.package.data());
            return;
        }
        if (g_retries) {
            g_launching = launch::request(row.index);
        } else {
            g_pending = {row.index, static_cast<std::uint8_t>(g_progress.next + 1), 4};
            g_hint.store(g_pending);
            g_due = now + 4000;
            g_checked = false;
        }
        return;
    }
    log::writef(log::Channel::client, log::Level::warn, "ev=red_war missing_activity=%u",
                g_progress.next);
}

void result(launch::Status status, const state::activity::SessionBinding& binding) noexcept {
    if (!g_launching || status == launch::Status::queued) {
        return;
    }
    g_launching = false;
    if (status == launch::Status::arrived) {
        if (g_quest.intro == Stage::tower) {
            if (!store::advance_intro(g_quest.character, Stage::tower)) {
                log::write(log::Channel::client, log::Level::warn, "ev=new_light result=tower_save_failed");
            }
            return;
        }
        g_progress.session = binding.sessionId;
        g_progress.revision = binding.createdRevision;
    } else if (status == launch::Status::notReady && g_retries++ < 10) {
        g_checked = false;
        g_due = GetTickCount64() + 1000;
    }
}

} // namespace sunrise::client::activity::red_war
