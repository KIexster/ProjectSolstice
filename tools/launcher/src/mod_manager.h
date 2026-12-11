#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace solstice::launcher::mods {

/** What a mod mainly adds, for the Mods page filters. */
enum class Category : std::uint8_t { weapon, map, base, other };

/**
 * One mod folder under bin\x64\Sunrise\mods. Sunrise loads every folder there whose name does not start with a dot
 * (Sunrise/src/state/mods/discovery/mod_discovery.cpp), so a disabled mod is kept in mods\.disabled\<folder>, and a
 * removed one in mods\.removed\<folder>-<time>: neither is ever deleted.
 */
struct Mod final {
    std::string folder;
    std::string id;
    std::string name;
    std::string version;
    std::string description;
    std::string authors;
    std::string source;
    std::vector<std::string> dependencies;
    Category category{Category::other};
    /** Set for a Sundial family (main mod dev.kylethmpsn.parhelion and its parhelion-* importers): the main mod's id. */
    std::string family;
    /** True for the family's main mod, which holds every definition; the importers only hold converted models. */
    bool familyMain{};
    bool enabled{};
    bool manifestRead{};
    std::uint64_t bytes{};
};

[[nodiscard]] const char* category_label(Category category);

/** @return Every enabled and disabled mod, enabled first, then by name. */
[[nodiscard]] std::vector<Mod> scan(const std::filesystem::path& gameRoot);

/**
 * Enables or disables a mod. Enabling also enables what it needs; disabling also disables what needs it, because
 * Sunrise refuses a mod whose dependency is missing.
 * @param changed Receives the names of the other mods that changed with it.
 * @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string set_enabled(const std::filesystem::path& gameRoot, const std::string& id, bool enabled,
                                      std::vector<std::string>& changed);

/**
 * Installs a mod from a folder or a .zip that holds mod.json at its top or one folder down. A mod with the same id is
 * moved to mods\.removed first. The copy is written to a dot-prefixed staging folder, which Sunrise ignores, and
 * renamed into place at the end.
 * @param installed Receives the installed mod's name.
 * @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string install(const std::filesystem::path& gameRoot, const std::filesystem::path& source,
                                  std::string& installed);

/**
 * Moves a mod to mods\.removed. A Sundial family is removed whole from its main mod; its importers cannot be removed
 * alone. @return Empty on success, else the reason in Spanish.
 */
[[nodiscard]] std::string remove(const std::filesystem::path& gameRoot, const std::string& id);

/** @return bin\x64\Sunrise\mods in that game folder. */
[[nodiscard]] std::filesystem::path mods_folder(const std::filesystem::path& gameRoot);

} // namespace solstice::launcher::mods
