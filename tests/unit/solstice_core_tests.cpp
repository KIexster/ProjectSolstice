// Unit tests for the pure parts of Solstice Core: module registry, solstice.json and the client
// identity check. No game, no DLL, no third-party test framework. Run with scripts/run-unit-tests.ps1.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../../Sunrise/src/client/hooks/graphics/renderer/select_key_light_math.h"
#include "../../Sunrise/src/core/settings/steam/persona_name.h"
#include "../../Sunrise/src/solstice/compatibility/client_identity.h"
#include "../../Sunrise/src/solstice/config/solstice_config.h"
#include "../../Sunrise/src/solstice/core/module_registry.h"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        ++g_checks;                                                                      \
        if (!(condition)) {                                                              \
            ++g_failures;                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);             \
        }                                                                                \
    } while (false)

// ---------------------------------------------------------------- module registry

std::vector<std::string> g_events;

bool start_a(void*) noexcept { g_events.emplace_back("start:a"); return true; }
bool start_b(void*) noexcept { g_events.emplace_back("start:b"); return true; }
bool start_c(void*) noexcept { g_events.emplace_back("start:c"); return true; }
bool start_fail(void*) noexcept { g_events.emplace_back("start:fail"); return false; }
void stop_a(void*) noexcept { g_events.emplace_back("stop:a"); }
void stop_b(void*) noexcept { g_events.emplace_back("stop:b"); }
void stop_c(void*) noexcept { g_events.emplace_back("stop:c"); }

using namespace solstice::core;

ModuleSpec spec(std::string_view name, StartFunction start, StopFunction stop,
                std::initializer_list<std::string_view> deps = {}, bool enabled = true) {
    ModuleSpec s{};
    s.name = name;
    s.start = start;
    s.stop = stop;
    s.enabled = enabled;
    for (std::string_view d : deps) s.dependencies[s.dependencyCount++] = d;
    return s;
}

void test_registry_orders_dependencies_first() {
    g_events.clear();
    ModuleRegistry r;
    // Registered in reverse dependency order on purpose: c needs b, b needs a.
    CHECK(r.add(spec("c", start_c, stop_c, {"b"})) == Status::ok);
    CHECK(r.add(spec("b", start_b, stop_b, {"a"})) == Status::ok);
    CHECK(r.add(spec("a", start_a, stop_a)) == Status::ok);
    CHECK(r.resolve() == Status::ok);
    CHECK(r.start(nullptr) == Status::ok);
    r.stop(nullptr);
    const std::vector<std::string> expected{"start:a", "start:b", "start:c",
                                            "stop:c",  "stop:b",  "stop:a"};
    CHECK(g_events == expected);
    CHECK(r.state_of("a") == ModuleState::stopped);
}

void test_registry_stable_order_without_dependencies() {
    g_events.clear();
    ModuleRegistry r;
    CHECK(r.add(spec("b", start_b, nullptr)) == Status::ok);
    CHECK(r.add(spec("a", start_a, nullptr)) == Status::ok);
    CHECK(r.resolve() == Status::ok);
    CHECK(r.name_at(r.order_at(0)) == "b");
    CHECK(r.name_at(r.order_at(1)) == "a");
}

void test_registry_rejects_bad_graphs() {
    {
        ModuleRegistry r;
        CHECK(r.add(spec("a", start_a, nullptr)) == Status::ok);
        CHECK(r.add(spec("a", start_b, nullptr)) == Status::duplicate);
    }
    {
        ModuleRegistry r;
        CHECK(r.add(spec("a", start_a, nullptr, {"ghost"})) == Status::ok);
        CHECK(r.resolve() == Status::missingDependency);
        CHECK(r.failed_module() == "ghost");
    }
    {
        ModuleRegistry r;
        CHECK(r.add(spec("a", start_a, nullptr, {"b"})) == Status::ok);
        CHECK(r.add(spec("b", start_b, nullptr, {"a"})) == Status::ok);
        CHECK(r.resolve() == Status::cycle);
    }
    {
        ModuleRegistry r;
        CHECK(r.add(spec("a", start_a, nullptr, {"a"})) == Status::invalidSpec);
        CHECK(r.add(spec("", start_a, nullptr)) == Status::invalidSpec);
        CHECK(r.add(spec("x", nullptr, nullptr)) == Status::invalidSpec);
    }
    {
        ModuleRegistry r;
        CHECK(r.start(nullptr) == Status::notResolved);
    }
    {
        ModuleRegistry r;
        std::array<std::string, kMaxModules + 1> names{};
        Status last = Status::ok;
        for (std::size_t i = 0; i < names.size(); ++i) {
            names[i] = "m" + std::to_string(i);
            last = r.add(spec(names[i], start_a, nullptr));
        }
        CHECK(last == Status::full);
        CHECK(r.size() == kMaxModules);
    }
}

void test_registry_skips_disabled_and_dependents() {
    g_events.clear();
    ModuleRegistry r;
    CHECK(r.add(spec("a", start_a, stop_a)) == Status::ok);
    CHECK(r.add(spec("b", start_b, stop_b, {"a"}, false)) == Status::ok);
    CHECK(r.add(spec("c", start_c, stop_c, {"b"})) == Status::ok);
    CHECK(r.resolve() == Status::ok);
    CHECK(r.start(nullptr) == Status::ok);
    CHECK(r.state_of("b") == ModuleState::skipped);
    CHECK(r.state_of("c") == ModuleState::skipped);
    CHECK(g_events == std::vector<std::string>{"start:a"});
}

void test_registry_unwinds_on_failure() {
    g_events.clear();
    ModuleRegistry r;
    CHECK(r.add(spec("a", start_a, stop_a)) == Status::ok);
    CHECK(r.add(spec("b", start_b, stop_b, {"a"})) == Status::ok);
    CHECK(r.add(spec("fail", start_fail, stop_c, {"b"})) == Status::ok);
    CHECK(r.add(spec("c", start_c, stop_c, {"fail"})) == Status::ok);
    CHECK(r.resolve() == Status::ok);
    CHECK(r.start(nullptr) == Status::startFailed);
    CHECK(r.failed_module() == "fail");
    const std::vector<std::string> expected{"start:a", "start:b", "start:fail", "stop:b", "stop:a"};
    CHECK(g_events == expected);
    CHECK(r.state_of("fail") == ModuleState::failed);
    CHECK(r.state_of("c") == ModuleState::registered);
    // A second stop does nothing.
    r.stop(nullptr);
    CHECK(g_events.size() == expected.size());
}

// ---------------------------------------------------------------- solstice.json

using namespace solstice::config;

void test_config_round_trip() {
    Config original{};
    original.features.loadoutStudio = false;
    original.enforceClientCheck = false;
    Config parsed{};
    const ParseResult result = parse(serialize(original), parsed);
    CHECK(result.status == ParseStatus::ok);
    CHECK(parsed == original);
    CHECK(result.unknownKeys == 0);
}

void test_config_defaults_and_unknown_keys() {
    Config parsed{};
    const ParseResult result = parse(
        "\xEF\xBB\xBF{ \"schemaVersion\": 1, \"future\": {\"x\": [1, 2, {\"y\": null}]},"
        " \"features\": { \"thirdPersonCamera\": false, \"later\": \"text\" } }",
        parsed);
    CHECK(result.status == ParseStatus::ok);
    CHECK(result.unknownKeys == 2);
    CHECK(!parsed.features.thirdPersonCamera);
    CHECK(parsed.features.loadoutStudio);          // default kept
    CHECK(parsed.features.movementWithoutCheats);  // default kept
    CHECK(parsed.features.sortedIndexMerge);       // default kept
    CHECK(parsed.enforceClientCheck);
}

void test_config_invalid_inputs() {
    Config parsed{};
    parsed.features.loadoutStudio = false;
    CHECK(parse("", parsed).status == ParseStatus::invalid);
    CHECK(parsed == Config{});  // left at defaults
    CHECK(parse("{", parsed).status == ParseStatus::invalid);
    CHECK(parse("{\"features\": {}}", parsed).status == ParseStatus::invalid);  // no schema
    const ParseResult typed = parse("{\"schemaVersion\": 1, \"enforceClientCheck\": \"yes\"}", parsed);
    CHECK(typed.status == ParseStatus::invalid);
    CHECK(typed.key == "enforceClientCheck");
    CHECK(parse("{\"schemaVersion\": 0}", parsed).status == ParseStatus::invalid);
    CHECK(parse("{\"schemaVersion\": 1} trailing", parsed).status == ParseStatus::invalid);
    CHECK(parse(std::string(kMaxFileBytes + 1, ' '), parsed).status == ParseStatus::invalid);
}

void test_config_character_select() {
    Config parsed{};
    CHECK(parse("{\"schemaVersion\": 1}", parsed).status == ParseStatus::ok);
    CHECK(parsed.characterSelect.keyLightYawDegrees == -76.0F);  // default
    CHECK(parse("{\"schemaVersion\": 1, \"characterSelect\": {\"keyLightYawDegrees\": 0, \"later\": 1}}", parsed)
              .status
          == ParseStatus::ok);
    CHECK(parsed.characterSelect.keyLightYawDegrees == 0.0F);
    CHECK(parse("{\"schemaVersion\": 1, \"characterSelect\": {\"keyLightYawDegrees\": -42.5}}", parsed).status
          == ParseStatus::ok);
    CHECK(parsed.characterSelect.keyLightYawDegrees == -42.5F);
    Config original{};
    original.characterSelect.keyLightYawDegrees = 12.25F;
    CHECK(parse(serialize(original), parsed).status == ParseStatus::ok);
    CHECK(parsed == original);
    const ParseResult range =
        parse("{\"schemaVersion\": 1, \"characterSelect\": {\"keyLightYawDegrees\": 181}}", parsed);
    CHECK(range.status == ParseStatus::invalid);
    CHECK(range.key == "keyLightYawDegrees");
    CHECK(parse("{\"schemaVersion\": 1, \"characterSelect\": {\"keyLightYawDegrees\": \"-76\"}}", parsed).status
          == ParseStatus::invalid);
}

void test_config_newer_schema_is_left_alone() {
    Config parsed{};
    const ParseResult result =
        parse("{\"schemaVersion\": 99, \"features\": {\"loadoutStudio\": false}}", parsed);
    CHECK(result.status == ParseStatus::newerSchema);
    CHECK(parsed == Config{});
}

// ---------------------------------------------------------------- character-select key light

namespace light = sunrise::client::hooks::graphics::renderer::select_key_light::math;

/** A spotlight view-projection in the layout of the game's buffers, looking along direction from centre. */
std::array<float, 16> make_light(const float (&centre)[3], const float (&direction)[3]) {
    const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
    const float d[3] = {direction[0] / length, direction[1] / length, direction[2] / length};
    // Right = d x up, up' = right x d, with z up.
    float right[3] = {d[1], -d[0], 0.0F};
    const float rightLength = std::sqrt(right[0] * right[0] + right[1] * right[1]);
    right[0] /= rightLength;
    right[1] /= rightLength;
    const float up[3] = {right[1] * d[2] - right[2] * d[1], right[2] * d[0] - right[0] * d[2],
                         right[0] * d[1] - right[1] * d[0]};
    const float* axes[4] = {right, up, d, d};
    const float scale[4] = {2.0F, 2.0F, 1.001F, 1.0F};
    const float offset[4] = {0.0F, 0.0F, -0.1F, 0.0F};
    std::array<float, 16> m{};
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t k = 0; k < 3; ++k) {
            m[k * 4 + i] = scale[i] * axes[i][k];
        }
        m[12 + i] = -scale[i] * (axes[i][0] * centre[0] + axes[i][1] * centre[1] + axes[i][2] * centre[2]) + offset[i];
    }
    return m;
}

std::array<float, 4> apply(const float* m, const float (&p)[3]) {
    std::array<float, 4> out{};
    for (std::size_t i = 0; i < 4; ++i) {
        out[i] = p[0] * m[i] + p[1] * m[4 + i] + p[2] * m[8 + i] + m[12 + i];
    }
    return out;
}

bool close(float a, float b) {
    return std::abs(a - b) < 1e-3F;
}

void test_key_light_turn() {
    const float centre[3] = {1.5F, 1.2F, 2.0F};
    const float eye[3] = {3.0F, -2.0F, 1.7F};
    const std::array<float, 16> key = make_light(centre, light::kKeyDirection);
    CHECK(light::is_light(key.data()));
    CHECK(light::is_key(key.data()));
    float found[3];
    CHECK(light::centre(key.data(), found));
    CHECK(close(found[0], centre[0]) && close(found[1], centre[1]) && close(found[2], centre[2]));

    // The depth buffer holds the world-space matrix, the lighting buffer the camera-relative one.
    std::array<float, 56> depth{};
    std::copy(key.begin(), key.end(), depth.begin());
    std::array<float, 320> lighting{};
    for (std::size_t i = 0; i < 16; ++i) {
        lighting[light::kLightingMatrix + i] = key[i];
    }
    const std::array<float, 4> atEye = apply(key.data(), eye);
    for (std::size_t i = 0; i < 4; ++i) {
        lighting[light::kLightingMatrix + 12 + i] = atEye[i];
    }
    for (std::size_t k = 0; k < 3; ++k) {
        lighting[light::kLightingDirection + k] = key[k * 4 + 3];
        lighting[light::kLightingPositions[0] + k] = centre[k] - eye[k];
        lighting[light::kLightingPositions[1] + k] = centre[k] - eye[k];
    }
    lighting[light::kLightingPositions[1] + 3] = 7.0F;  // the rest of a row is left alone
    float solved[3];
    CHECK(light::eye(key.data(), lighting.data() + light::kLightingMatrix, solved));
    CHECK(close(solved[0], eye[0]) && close(solved[1], eye[1]) && close(solved[2], eye[2]));

    const light::Yaw yaw = light::yaw(-76.0F);
    CHECK(light::turn_depth(depth.data(), yaw));
    CHECK(light::turn_lighting(lighting.data(), key.data(), yaw));
    // Turned, it no longer looks like the key light, so a buffer is never turned twice.
    CHECK(!light::is_key(depth.data()));

    // A point turned with the light projects where the original point did, in both passes.
    const float point[3] = {0.3F, -0.4F, 1.1F};
    const float turned[3] = {yaw.cosine * point[0] - yaw.sine * point[1], yaw.sine * point[0] + yaw.cosine * point[1],
                             point[2]};
    const float relative[3] = {turned[0] - eye[0], turned[1] - eye[1], turned[2] - eye[2]};
    const std::array<float, 4> before = apply(key.data(), point);
    const std::array<float, 4> afterDepth = apply(depth.data(), turned);
    const std::array<float, 4> afterLighting = apply(lighting.data() + light::kLightingMatrix, relative);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(close(afterDepth[i], before[i]));
        CHECK(close(afterLighting[i], before[i]));
    }
    const float turnedCentre[2] = {yaw.cosine * centre[0] - yaw.sine * centre[1],
                                   yaw.sine * centre[0] + yaw.cosine * centre[1]};
    for (const std::size_t row : light::kLightingPositions) {
        CHECK(close(lighting[row] + eye[0], turnedCentre[0]));
        CHECK(close(lighting[row + 1] + eye[1], turnedCentre[1]));
        CHECK(close(lighting[row + 2] + eye[2], centre[2]));
    }
    CHECK(lighting[light::kLightingPositions[1] + 3] == 7.0F);
    CHECK(close(lighting[light::kLightingDirection], depth[3]));
    CHECK(close(lighting[light::kLightingDirection + 1], depth[7]));

    // The fill light points elsewhere and is left alone.
    const float fillDirection[3] = {0.6F, -0.5F, -0.3F};
    const std::array<float, 16> fill = make_light(centre, fillDirection);
    std::array<float, 56> fillDepth{};
    std::copy(fill.begin(), fill.end(), fillDepth.begin());
    CHECK(!light::turn_depth(fillDepth.data(), yaw));
    CHECK(std::equal(fill.begin(), fill.end(), fillDepth.begin()));
    // Other buffers of the same size are left alone too.
    std::array<float, 56> other{};
    other[0] = 1.0F;
    CHECK(!light::turn_depth(other.data(), yaw));
    std::array<float, 320> otherLighting{};
    CHECK(!light::turn_lighting(otherLighting.data(), key.data(), yaw));
}

void test_creation_rig_turn() {
    // Character creation's rig is aimed at the figure, away from the origin: it turns about the point it aims at.
    const float centre[3] = {-0.62F, 0.65F, 2.72F};
    const float eye[3] = {0.25F, 0.43F, 1.61F};
    const float direction[3] = {-0.403F, -0.484F, -0.777F};
    const std::array<float, 16> key = make_light(centre, direction);
    CHECK(light::is_spot(key.data()));
    light::Pivot pivot{};
    CHECK(light::aim(key.data(), eye[2], pivot));
    const float along = (eye[2] - centre[2]) / key[11];
    CHECK(close(pivot.x, centre[0] + key[3] * along) && close(pivot.y, centre[1] + key[7] * along));

    std::array<float, 56> depth{};
    std::copy(key.begin(), key.end(), depth.begin());
    std::array<float, 320> lighting{};
    const std::array<float, 4> atEye = apply(key.data(), eye);
    for (std::size_t i = 0; i < 16; ++i) {
        lighting[light::kLightingMatrix + i] = i >= 12 ? atEye[i - 12] : key[i];
    }
    for (std::size_t k = 0; k < 3; ++k) {
        lighting[light::kLightingDirection + k] = key[k * 4 + 3];
        lighting[light::kLightingPositions[0] + k] = centre[k] - eye[k];
    }
    lighting[light::kLightingPositions[1]] = 9.0F;  // not the light's position: left alone

    const light::Yaw yaw = light::yaw(60.0F);
    light::turn_depth_about(depth.data(), yaw, pivot);
    CHECK(light::turn_lighting_about(lighting.data(), yaw, eye, pivot));

    // A point turned about the pivot projects where the original point did, in both passes.
    const float point[3] = {0.3F, -0.4F, 1.1F};
    const float dx = point[0] - pivot.x;
    const float dy = point[1] - pivot.y;
    const float turned[3] = {pivot.x + yaw.cosine * dx - yaw.sine * dy, pivot.y + yaw.sine * dx + yaw.cosine * dy,
                             point[2]};
    const float relative[3] = {turned[0] - eye[0], turned[1] - eye[1], turned[2] - eye[2]};
    const std::array<float, 4> before = apply(key.data(), point);
    const std::array<float, 4> afterDepth = apply(depth.data(), turned);
    const std::array<float, 4> afterLighting = apply(lighting.data() + light::kLightingMatrix, relative);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(close(afterDepth[i], before[i]));
        CHECK(close(afterLighting[i], before[i]));
    }
    // The pivot stays where the light aims; the light's position turns about it.
    light::Pivot still{};
    CHECK(light::aim(depth.data(), eye[2], still));
    CHECK(close(still.x, pivot.x) && close(still.y, pivot.y));
    const float cx = centre[0] - pivot.x;
    const float cy = centre[1] - pivot.y;
    CHECK(close(lighting[light::kLightingPositions[0]] + eye[0], pivot.x + yaw.cosine * cx - yaw.sine * cy));
    CHECK(close(lighting[light::kLightingPositions[0] + 1] + eye[1], pivot.y + yaw.sine * cx + yaw.cosine * cy));
    CHECK(lighting[light::kLightingPositions[1]] == 9.0F);
    CHECK(close(lighting[light::kLightingDirection], depth[3]));
    CHECK(close(lighting[light::kLightingDirection + 1], depth[7]));

    // A point light's shadow faces point along an axis: they are not spotlights.
    const float down[3] = {0.0F, 0.0001F, -1.0F};
    CHECK(!light::is_spot(make_light(centre, down).data()));
    std::array<float, 320> empty{};
    CHECK(!light::turn_lighting_about(empty.data(), yaw, eye, pivot));
}

// ---------------------------------------------------------------- client identity

using namespace solstice::compatibility;

std::array<unsigned char, 0x400> make_image(std::uint32_t timestamp, std::uint32_t size,
                                            std::uint16_t magic = 0x020B) {
    std::array<unsigned char, 0x400> image{};
    const std::uint32_t pe = 0x100;
    image[0] = 'M';
    image[1] = 'Z';
    std::memcpy(&image[0x3C], &pe, 4);
    image[pe] = 'P';
    image[pe + 1] = 'E';
    std::memcpy(&image[pe + 8], &timestamp, 4);
    std::memcpy(&image[pe + 24], &magic, 2);
    std::memcpy(&image[pe + 24 + 56], &size, 4);
    return image;
}

void test_client_identity() {
    const auto good = make_image(kSupportedTimestamp, kSupportedImageSize);
    const ClientIdentity id = read_image(good.data(), good.size());
    CHECK(id.readable);
    CHECK(classify(id) == Verdict::supported);

    const auto other = make_image(0x60000000U, kSupportedImageSize);
    CHECK(classify(read_image(other.data(), other.size())) == Verdict::unsupportedBuild);

    const auto pe32 = make_image(kSupportedTimestamp, kSupportedImageSize, 0x010B);
    CHECK(classify(read_image(pe32.data(), pe32.size())) == Verdict::unreadable);

    CHECK(classify(read_image(good.data(), 0x120)) == Verdict::unreadable);  // truncated headers
    CHECK(classify(read_image(nullptr, 0)) == Verdict::unreadable);
    std::array<unsigned char, 0x400> garbage{};
    garbage.fill(0xAB);
    CHECK(classify(read_image(garbage.data(), garbage.size())) == Verdict::unreadable);
}

void test_persona_name() {
    using sunrise::core::settings::steam::decode_persona_name;
    using sunrise::core::settings::steam::kPersonaNameCapacity;
    std::array<char, kPersonaNameCapacity> name{"Player"};
    const auto decoded = [&](const char* encoded) {
        return decode_persona_name(encoded, name) ? std::string(name.data()) : std::string("<refused>");
    };
    CHECK(decoded("Romeo") == "Romeo");
    CHECK(decoded("Rom\xC3\xA9o \xC3\xB1") == "Rom\xC3\xA9o \xC3\xB1");           // raw UTF-8
    CHECK(decoded("Ni\\u00f1o") == "Ni\xC3\xB1o");                               // escape
    CHECK(decoded("\\u5149") == "\xE5\x85\x89");                                 // CJK
    CHECK(decoded("a\\ud83d\\ude00") == "a\xF0\x9F\x98\x80");                    // surrogate pair
    CHECK(decoded("\\\"q\\\\") == "\"q\\");
    CHECK(decoded("") == "<refused>");
    CHECK(decoded("tab\\t") == "<refused>");                                    // control escape
    CHECK(decoded("x\\u0007") == "<refused>");
    CHECK(decoded("x\xC2\x85") == "<refused>");                                 // C1 control
    CHECK(decoded("\xC0\xAF") == "<refused>");                                  // overlong
    CHECK(decoded("\xED\xA0\x80") == "<refused>");                              // raw surrogate
    CHECK(decoded("\\ud83d") == "<refused>");                                   // lone high surrogate
    CHECK(decoded("\\ude00") == "<refused>");                                   // lone low surrogate
    CHECK(decoded("\xC3") == "<refused>");                                      // truncated
    CHECK(decoded("\xFF") == "<refused>");
    CHECK(std::string(name.data()) == "\"q\\");                                 // refusals leave it alone
    const std::string longest(63, 'a');
    CHECK(decoded(longest.c_str()) == longest);
    CHECK(decoded((longest + "a").c_str()) == "<refused>");
    std::string wide;
    for (int index = 0; index < 21; ++index) {
        wide += "\xE5\x85\x89";  // 63 bytes
    }
    CHECK(decoded(wide.c_str()) == wide);
    CHECK(decoded((wide + "\xC3\xB1").c_str()) == "<refused>");
}

} // namespace

int main() {
    test_registry_orders_dependencies_first();
    test_registry_stable_order_without_dependencies();
    test_registry_rejects_bad_graphs();
    test_registry_skips_disabled_and_dependents();
    test_registry_unwinds_on_failure();
    test_config_round_trip();
    test_config_defaults_and_unknown_keys();
    test_config_invalid_inputs();
    test_config_newer_schema_is_left_alone();
    test_config_character_select();
    test_key_light_turn();
    test_creation_rig_turn();
    test_client_identity();
    test_persona_name();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
