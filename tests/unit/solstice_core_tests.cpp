// Unit tests for the pure parts of Solstice Core: module registry, solstice.json and the client
// identity check. No game, no DLL, no third-party test framework. Run with scripts/run-unit-tests.ps1.

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

void test_config_newer_schema_is_left_alone() {
    Config parsed{};
    const ParseResult result =
        parse("{\"schemaVersion\": 99, \"features\": {\"loadoutStudio\": false}}", parsed);
    CHECK(result.status == ParseStatus::newerSchema);
    CHECK(parsed == Config{});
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
    test_client_identity();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
