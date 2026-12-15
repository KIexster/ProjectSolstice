#include "solstice_config.h"

#include <cstdio>

#include "../../core/json/reader.h"

namespace solstice::config {
namespace {

using sunrise::core::json::Reader;

/** Reads `{ "key": value, ... }`, calling `field` for every key. */
template <typename Field>
[[nodiscard]] bool object(Reader& reader, Field&& field) {
    if (!reader.consume('{')) {
        return false;
    }
    reader.whitespace();
    if (reader.consume('}')) {
        return true;
    }
    for (;;) {
        std::string_view key;
        if (!reader.string(key) || !reader.consume(':') || !field(key)) {
            return false;
        }
        if (reader.consume(',')) {
            continue;
        }
        return reader.consume('}');
    }
}

void append_bool(std::string& out, std::string_view indent, std::string_view key, bool value,
                 bool last) {
    out.append(indent).append("\"").append(key).append("\": ").append(value ? "true" : "false");
    out.append(last ? "\n" : ",\n");
}

} // namespace

std::string_view status_name(ParseStatus status) noexcept {
    switch (status) {
    case ParseStatus::ok: return "ok";
    case ParseStatus::invalid: return "invalid";
    case ParseStatus::newerSchema: return "newer_schema";
    }
    return "unknown";
}

ParseResult parse(std::string_view text, Config& output) noexcept {
    output = Config{};
    ParseResult result{};
    if (text.size() > kMaxFileBytes) {
        return result;
    }
    // A UTF-8 byte order mark is tolerated because Windows editors add one.
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    Reader reader(text);
    Config parsed{};
    bool sawSchema = false;
    std::string_view refused{};

    auto boolean = [&](std::string_view key, bool& target) {
        if (!reader.boolean(target)) {
            refused = key;
            return false;
        }
        return true;
    };
    auto skip = [&]() {
        ++result.unknownKeys;
        // Unknown values sit at most two objects deep; the reader caps their own nesting.
        return reader.skip_value(2);
    };

    const bool ok = object(reader, [&](std::string_view key) {
        if (key == "schemaVersion") {
            std::uint64_t value = 0;
            if (!reader.unsigned_integer(value) || value == 0 || value > 0xFFFFFFFFULL) {
                refused = key;
                return false;
            }
            parsed.schemaVersion = static_cast<std::uint32_t>(value);
            sawSchema = true;
            return true;
        }
        if (key == "enforceClientCheck") {
            return boolean(key, parsed.enforceClientCheck);
        }
        if (key == "features") {
            return object(reader, [&](std::string_view feature) {
                if (feature == "thirdPersonCamera") {
                    return boolean(feature, parsed.features.thirdPersonCamera);
                }
                if (feature == "loadoutStudio") {
                    return boolean(feature, parsed.features.loadoutStudio);
                }
                if (feature == "movementWithoutCheats") {
                    return boolean(feature, parsed.features.movementWithoutCheats);
                }
                if (feature == "sortedIndexMerge") {
                    return boolean(feature, parsed.features.sortedIndexMerge);
                }
                return skip();
            });
        }
        if (key == "characterSelect") {
            return object(reader, [&](std::string_view field) {
                if (field == "keyLightYawDegrees") {
                    float degrees = 0.0F;
                    if (!reader.floating_point(degrees) || !(degrees >= -180.0F && degrees <= 180.0F)) {
                        refused = field;
                        return false;
                    }
                    parsed.characterSelect.keyLightYawDegrees = degrees;
                    return true;
                }
                return skip();
            });
        }
        return skip();
    });

    if (!ok || !reader.at_end() || !sawSchema) {
        result.status = ParseStatus::invalid;
        result.offset = reader.position();
        result.key = sawSchema ? refused : std::string_view("schemaVersion");
        return result;
    }
    if (parsed.schemaVersion > kSchemaVersion) {
        result.status = ParseStatus::newerSchema;
        return result;
    }
    // Schema 1 is the first one, so there is no older layout to migrate yet. Later schemas add
    // their migration steps here, oldest first, before the version is bumped.
    parsed.schemaVersion = kSchemaVersion;
    output = parsed;
    result.status = ParseStatus::ok;
    return result;
}

std::string serialize(const Config& config) {
    std::string out;
    out.reserve(256);
    out.append("{\n");
    out.append("  \"schemaVersion\": ").append(std::to_string(kSchemaVersion)).append(",\n");
    append_bool(out, "  ", "enforceClientCheck", config.enforceClientCheck, false);
    out.append("  \"features\": {\n");
    append_bool(out, "    ", "thirdPersonCamera", config.features.thirdPersonCamera, false);
    append_bool(out, "    ", "loadoutStudio", config.features.loadoutStudio, false);
    append_bool(out, "    ", "movementWithoutCheats", config.features.movementWithoutCheats, false);
    append_bool(out, "    ", "sortedIndexMerge", config.features.sortedIndexMerge, true);
    out.append("  },\n");
    out.append("  \"characterSelect\": {\n");
    char degrees[32];
    std::snprintf(degrees, sizeof(degrees), "%g", static_cast<double>(config.characterSelect.keyLightYawDegrees));
    out.append("    \"keyLightYawDegrees\": ").append(degrees).append("\n");
    out.append("  }\n");
    out.append("}\n");
    return out;
}

} // namespace solstice::config
