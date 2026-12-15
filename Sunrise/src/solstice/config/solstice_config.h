#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

/**
 * `solstice.json`: the versioned Project Solstice configuration.
 *
 * It holds what Solstice adds on top of Sunrise's own `settings.json` (which keeps its schema so
 * Sundial still recognises the runtime). Parsing and serialising are pure so they are unit tested;
 * file handling lives in the runtime.
 */
namespace solstice::config {

/** Current schema. Version 1 is the first; a missing file means "use the defaults". */
inline constexpr std::uint32_t kSchemaVersion = 1;
/** Larger files are refused as invalid. */
inline constexpr std::size_t kMaxFileBytes = 64 * 1024;

/** Feature flags for the functions ported from Dawn (ADR-001, step 2). */
struct Features {
    /** Dawn's third-person camera (F5/F6/F7). */
    bool thirdPersonCamera{true};
    /** Dawn's Loadout Studio page. */
    bool loadoutStudio{true};
    /** Dawn's rule: teleport, noclip and fly work without `client.cheats`. False restores Sunrise's rule. */
    bool movementWithoutCheats{true};
    /**
     * Solstice's table merge for standalone mods: rebuilds hash-sorted row indexes (sidecar op
     * kind 3) so several weapon mods can share one item table. False ignores such sidecars.
     */
    bool sortedIndexMerge{true};

    friend bool operator==(const Features&, const Features&) = default;
};

/** Character select. */
struct CharacterSelect {
    /**
     * Turns the scene's warm key light (and its shadows) about the vertical axis, in degrees, counterclockwise seen
     * from above, to match the light shaft drawn from the top left. 0 leaves the game's light alone. Values outside
     * -180..180 are refused.
     */
    float keyLightYawDegrees{-76.0F};

    friend bool operator==(const CharacterSelect&, const CharacterSelect&) = default;
};

struct Config {
    std::uint32_t schemaVersion{kSchemaVersion};
    Features features{};
    CharacterSelect characterSelect{};
    /** Refuse to run on a client other than build 86657 (the error is shown, not a crash). */
    bool enforceClientCheck{true};

    friend bool operator==(const Config&, const Config&) = default;
};

enum class ParseStatus : unsigned char {
    ok,
    /** Not JSON, wrong types or too large. The file should be set aside and replaced. */
    invalid,
    /** Written by a newer Solstice. Use defaults in memory and leave the file alone. */
    newerSchema,
};

struct ParseResult {
    ParseStatus status{ParseStatus::invalid};
    /** Byte offset of the first problem, for the log. */
    std::size_t offset{};
    /** Key whose value was refused, when known. */
    std::string_view key{};
    /** Keys that were not recognised and were skipped. */
    std::size_t unknownKeys{};
};

[[nodiscard]] std::string_view status_name(ParseStatus status) noexcept;

/**
 * Parses one document. Missing keys keep their defaults; unknown keys are skipped and counted.
 * @param text Whole file contents.
 * @param output Receives the configuration; reset to defaults first, left at defaults on failure.
 */
[[nodiscard]] ParseResult parse(std::string_view text, Config& output) noexcept;

/** Writes the canonical document for one configuration (always the current schema). */
[[nodiscard]] std::string serialize(const Config& config);

} // namespace solstice::config
