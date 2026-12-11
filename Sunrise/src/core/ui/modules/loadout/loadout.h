// Project Rising: ported from Project Dawn (github.com/isinternets/Dawn, GPL-3.0), commit f58981c.
#pragma once
#include <Windows.h>
namespace sunrise::core::ui::modules::loadout {
bool initialize() noexcept;
void shutdown() noexcept;
void draw() noexcept;
/**
 * Writes the copy the editor queued, if any, to the Windows clipboard.
 * @param owner Game output window, called on its own thread once the presentation locks unwind.
 */
void dispatch_pending_copy(HWND owner) noexcept;
}
