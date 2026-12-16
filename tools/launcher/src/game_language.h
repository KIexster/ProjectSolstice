#pragma once

#include <filesystem>
#include <span>
#include <string>

namespace solstice::launcher {

/** A language this Destiny 2 build ships, as Sunrise answers Steam's GetCurrentGameLanguage. */
struct GameLanguage final {
    const char* token;  ///< Steam API language code, the value of "steam.language" in settings.json.
    const char* label;  ///< Shown in the window (Latin script, so the window's font can draw it).
};

/** @return bin\x64\Sunrise\settings.json under the game folder. */
[[nodiscard]] std::filesystem::path settings_path(const std::filesystem::path& gameRoot);

/** Reads a whole file as bytes. @return False when it cannot be opened. */
[[nodiscard]] bool read_text(const std::filesystem::path& file, std::string& text);

/**
 * @param exists Set when the game's settings.json was read; otherwise the text is Sunrise's own default settings
 * (embedded in this program), as Sunrise would write them on its first start.
 * @return The text, or empty when neither is available.
 */
[[nodiscard]] std::string read_settings(const std::filesystem::path& gameRoot, bool& exists);

/** Replaces settings.json in one step, so a failure leaves the old one. @return Empty on success, else the reason. */
[[nodiscard]] std::string replace_settings(const std::filesystem::path& gameRoot, const std::string& text);

/** The 13 languages Sunrise accepts (Sunrise/src/core/settings/steam/steam_settings_parser.cpp). */
[[nodiscard]] std::span<const GameLanguage> game_languages();

/** @return The index of token in game_languages(), or 0 (English) when it is not one of them. */
[[nodiscard]] std::size_t language_index(const std::string& token);

/** @return The language the game will start in: "steam.language" in bin\x64\Sunrise\settings.json, else "english". */
[[nodiscard]] std::string read_game_language(const std::filesystem::path& gameRoot);

/**
 * Sets "steam.language" in bin\x64\Sunrise\settings.json, changing nothing else in the file. When the file does not
 * exist yet, Sunrise's own default settings (embedded in this program) are written first, as Sunrise would on its
 * first start. The file is replaced in one step, so a failure leaves the old one.
 * @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string write_game_language(const std::filesystem::path& gameRoot, const std::string& token);

} // namespace solstice::launcher
