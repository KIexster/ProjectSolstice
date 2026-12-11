#pragma once
// Project Rising: the account functions Dawn's Loadout Studio editor calls, kept under Dawn's names
// (github.com/isinternets/Dawn, GPL-3.0) and implemented on Sunrise's investment store, the same
// save Sundial edits.

#include <cstdint>

#include "../account/account_state.h"

namespace sunrise::state::persistence {

/**
 * Copies the open investment save to Sunrise\editor-backups before the editor's first apply.
 * @return True when the copy finished, or the session runs on an in-memory copy and has no file.
 */
[[nodiscard]] bool backup_for_editor() noexcept;

/** What committing an edited account came to. */
enum class CommitResult : std::uint8_t {
    /** The store now holds the edited account. */
    committed,
    /** The game changed the account since the draft was taken; nothing was written. */
    stale,
    /** The edited account is invalid or the write failed; nothing was written. */
    failed,
};

/**
 * Writes the editor's account through the investment store, under the store's own lock.
 * @param before The account the editor's draft started from. The store must still hold exactly
 *        this account, or the commit is refused as stale, so a draft never overwrites progress the
 *        game made meanwhile.
 * @param after The edited account.
 */
[[nodiscard]] CommitResult commit_account(const AccountState& before, const AccountState& after) noexcept;

/**
 * Arms every signed-in peer to rebuild its inventory, appearance and roster from the store on its
 * next service poll, so a commit shows in game with no restart.
 */
void publish_account() noexcept;

/** @return True with the next free item instance SOID for `account`. */
[[nodiscard]] bool next_item_instance_soid(const AccountState& account, std::uint64_t& output) noexcept;

/** @return True with the next free profile-item instance SOID for `account`. */
[[nodiscard]] bool next_profile_item_instance_soid(const AccountState& account,
                                                   std::uint64_t& output) noexcept;

} // namespace sunrise::state::persistence
