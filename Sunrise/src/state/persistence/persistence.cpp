// Project Rising: Dawn's editor persistence calls on Sunrise's investment store.
#include "persistence.h"

#include <Windows.h>

#include <atomic>
#include <cwchar>
#include <memory>
#include <mutex>
#include <sqlite3.h>

#include "../../core/filesystem/path.h"
#include "../../core/logging/log.h"
#include "../../server/bap/internal.h"
#include "../investment/store_internal.h"
#include "../runtime/state_account_transaction_helpers.h"

namespace sunrise::state::persistence {
namespace {

namespace store = investment::store;

/** The first apply of a process copies the save aside; later applies share that restore point. */
std::atomic_bool g_backedUp{};

/** @return True when both images name the same account and the same characters, in order. */
[[nodiscard]] bool same_identity(const AccountState& left, const AccountState& right) noexcept {
    if (left.primarySoid != right.primarySoid || left.characterCount != right.characterCount) {
        return false;
    }
    for (std::size_t index = 0; index < left.characterCount; ++index) {
        if (left.characters[index].soid != right.characters[index].soid) {
            return false;
        }
    }
    return true;
}

} // namespace

bool backup_for_editor() noexcept {
    if (g_backedUp.load(std::memory_order_acquire)) {
        return true;
    }
    std::lock_guard lock(store::g_mutex);
    if (store::g_database == nullptr) {
        return false;
    }
    // An in-memory session copy has no file to protect.
    const char* const file = sqlite3_db_filename(store::g_database, "main");
    if (file == nullptr || file[0] == '\0') {
        g_backedUp.store(true, std::memory_order_release);
        return true;
    }
    SYSTEMTIME now{};
    GetSystemTime(&now);
    wchar_t name[128]{};
    (void)swprintf_s(name,
                     L"editor-backups\\investment-%04u%02u%02u-%02u%02u%02u-%03u.sqlite3",
                     now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
                     now.wMilliseconds);
    core::path::Buffer target{};
    core::path::Buffer folder{};
    if (!core::path::artifact_file(L"editor-backups", folder) || !core::path::artifact_file(name, target)) {
        return false;
    }
    (void)CreateDirectoryW(folder.chars.data(), nullptr);
    sqlite3* backup{};
    if (sqlite3_open16(target.chars.data(), &backup) != SQLITE_OK) {
        if (backup != nullptr) {
            (void)sqlite3_close(backup);
        }
        return false;
    }
    // The online backup API copies a consistent image of the open save.
    sqlite3_backup* job = sqlite3_backup_init(backup, "main", store::g_database, "main");
    const int copied = job != nullptr ? sqlite3_backup_step(job, -1) : SQLITE_ERROR;
    const int finished = job != nullptr ? sqlite3_backup_finish(job) : SQLITE_ERROR;
    const int closed = sqlite3_close(backup);
    const bool ok = copied == SQLITE_DONE && finished == SQLITE_OK && closed == SQLITE_OK;
    core::log::write(core::log::Channel::state,
                     ok ? core::log::Level::info : core::log::Level::warn,
                     ok ? "ev=editor stage=backup result=ok" : "ev=editor stage=backup result=fail");
    if (ok) {
        g_backedUp.store(true, std::memory_order_release);
    }
    return ok;
}

CommitResult commit_account(const AccountState& before, const AccountState& after) noexcept {
    if (!account::valid(after) || !same_identity(before, after)) {
        return CommitResult::failed;
    }
    std::lock_guard lock(store::g_mutex);
    // Large enough that a second image on the stack is avoided.
    const auto current = std::make_unique<AccountState>(store::account());
    if (*current != before) {
        core::log::write(core::log::Channel::state,
                         core::log::Level::info,
                         "ev=editor stage=commit result=refused reason=stale");
        return CommitResult::stale;
    }
    if (!store::write_account(after)) {
        core::log::write(core::log::Channel::state,
                         core::log::Level::warn,
                         "ev=editor stage=commit result=fail");
        return CommitResult::failed;
    }
    core::log::write(core::log::Channel::state, core::log::Level::info, "ev=editor stage=commit result=ok");
    return CommitResult::committed;
}

void publish_account() noexcept {
    server::bap::arm_account_resync_everywhere();
}

bool next_item_instance_soid(const AccountState& account, std::uint64_t& output) noexcept {
    return runtime::detail::next_item_instance_soid(account, output);
}

bool next_profile_item_instance_soid(const AccountState& account, std::uint64_t& output) noexcept {
    return runtime::detail::next_profile_item_instance_soid(account, output);
}

} // namespace sunrise::state::persistence
