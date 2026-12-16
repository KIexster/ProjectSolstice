#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace solstice::launcher {

/** Steam's own limit for a profile name, in characters. */
inline constexpr std::size_t kMaximumPlayerNameCharacters = 32;
/** Sunrise keeps the name in 64 bytes, one of them the trailing null. */
inline constexpr std::size_t kMaximumPlayerNameBytes = 63;
/** What Sunrise answers when nothing else is known. */
inline constexpr std::string_view kDefaultPlayerName = "Player";

/**
 * Makes a name safe to show in the game: invalid UTF-8, control and invisible formatting characters (zero-width
 * and text-direction marks) are dropped, other spaces become one plain space, ends are trimmed, and the result is
 * cut to kMaximumPlayerNameCharacters characters and kMaximumPlayerNameBytes bytes without splitting a character.
 * @return The clean name, empty when nothing printable is left.
 */
[[nodiscard]] std::string clean_player_name(std::string_view utf8);

/**
 * The name for Sunrise builds that only read printable ASCII: Latin letters lose their accents (á → a, ñ → n,
 * ß → ss) and every other character is dropped.
 * @param cleaned A name from clean_player_name.
 * @return The ASCII name, or kDefaultPlayerName when no ASCII character is left.
 */
[[nodiscard]] std::string ascii_player_name(std::string_view cleaned);

/**
 * The name the game will show: the custom one when chosen and not empty once cleaned, else the Steam account's,
 * else kDefaultPlayerName.
 */
[[nodiscard]] std::string game_player_name(std::string_view steamName, bool useCustom, std::string_view customName);

/**
 * Writes a name into bin\x64\Sunrise\settings.json: "steam.user.persona_name" gets the ASCII form, which every
 * Sunrise build accepts, and "steam.user.persona_name_utf8" the full name, which newer Solstice builds show and
 * older ones skip. Nothing else in the file changes.
 * @param name A name from game_player_name.
 * @return Empty on success, else the reason.
 */
[[nodiscard]] std::string write_game_player_name(const std::filesystem::path& gameRoot, const std::string& name);

/** Applies the same edit to settings.json text. @return False when the text has no "steam.user.persona_name". */
[[nodiscard]] bool set_player_name_in_settings(std::string& text, const std::string& name);

} // namespace solstice::launcher
