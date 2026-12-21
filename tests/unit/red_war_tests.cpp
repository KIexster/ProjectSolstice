// Run in an empty output directory. Only the account, catalog, clock and launch client are simulated.
#include "client/activity/red_war.h"
#include "core/filesystem/path.h"
#include "core/logging/log.h"
#include "solstice/red_war.h"
#include "state/build_data/activities/activity_catalog.h"
#include "state/runtime/runtime.h"
#include "state/build_data/runtime.h"
#include "state/runtime/state_account_transaction_helpers.h"
#include "state/investment/intro.h"
#include "state/investment/store_internal.h"

#include <Windows.h>

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace campaign = solstice::red_war;
namespace client = sunrise::client::activity::red_war;
namespace launch = sunrise::client::activity::mission_launch;
namespace state = sunrise::state;
namespace fs = std::filesystem;

static state::AccountState account;
static std::array<state::build_data::activities::Definition, 18> rows;
static int requested = -1;

namespace sunrise::state {
AccountState bound_account_snapshot() noexcept { return ::account; }
bool local_account_access() noexcept { return true; }

// The package catalog is unavailable offline. Exercise the real SQLite roster with a single
// equipment slot per class and the class-specific hashes from character_starter.sql.
namespace build_data {
bool find_item_definition_hash(std::uint32_t, items::Definition&) noexcept { return true; }
bool find_configured_item_detail(std::uint16_t, items::details::Definition& item) noexcept {
    item.equipmentSlot = std::int8_t{0};
    return true;
}
bool find_item_definition_index(std::uint16_t, items::Definition&) noexcept { return false; }
bool find_starter_set(std::uint8_t, starter_sets::Definition&) noexcept { return true; }
void invalidate_ability_buckets() noexcept {}
}
namespace account::profiles {
void local_changed() noexcept {}
}
namespace runtime::detail {
bool semantic_equipment_slot(std::uint8_t, std::size_t& slot) noexcept {
    slot = 0;
    return true;
}
bool next_item_instance_soid(const AccountState&, std::uint64_t& output, std::uint64_t) noexcept {
    static std::uint64_t next = 1000;
    output = ++next;
    return true;
}
std::int32_t acquisition_level(const CharacterState&) noexcept { return 1; }
}
namespace build_data::activities {
std::span<const Definition> entries() noexcept { return rows; }
const Presentation& presentation(std::uint16_t) noexcept {
    static const Presentation value{};
    return value;
}
}
}

namespace sunrise::core::log {
void write(Channel, Level, std::string_view) noexcept {}
void writef(Channel, Level, const char*, ...) noexcept {}
}

static bool catalogReady = true;
bool launch::catalog_ready() noexcept {
    return catalogReady;
}

bool launch::request(std::uint16_t index) noexcept {
    assert(requested == -1);
    requested = index;
    return true;
}

static void orbit(int expected) {
    requested = -1;
    client::poll(false, false, 0);
    client::poll(true, false, 1);
    client::poll(true, false, 1001);
    assert(client::countdown().seconds == (expected < 0 ? 0U : 4U));
    client::poll(true, false, 5000);
    assert(requested == -1);
    client::poll(true, false, 5001);
    client::poll(true, false, 6000);
    assert(!client::countdown().seconds);
    assert(requested == expected);
}

static void arrive(unsigned generation) {
    state::activity::SessionBinding binding{};
    binding.sessionId = 123;
    binding.createdRevision = generation;
    client::result(launch::Status::queued, {});
    client::result(launch::Status::arrived, binding);
    client::poll(false, false, 0);
}

namespace db = state::investment::store;
using Stage = db::IntroStage;

static void open_save(const fs::path& database) {
    const auto sql = [&](const char* file) {
        std::ifstream input(database / file);
        assert(input);
        return std::string(std::istreambuf_iterator<char>(input), {});
    };
    assert(db::open("test.db", sql("investment_schema.sql"), sql("investment_defaults.sql"),
                    sql("account_settings_schema.sql"), sql("account_settings_defaults.sql"),
                    sql("character_starter.sql")));
}

static int scalar(const char* sql) {
    db::Statement query(sql);
    int value = 0;
    assert(query.step() == SQLITE_ROW && query.column(0, value));
    return value;
}

static void test_migrations(const fs::path& database) {
    const auto root = fs::current_path();
    // 7: an upstream save from before mission flags. 6: a development save that kept the header
    // validity flag and has none of the starter or introduction tables yet.
    for (const int version : {7, 6}) {
        const auto folder = root / std::to_string(version);
        fs::create_directory(folder);
        fs::current_path(folder);
        open_save(database);
        state::AppearanceHeader face{};
        std::uint64_t id{};
        assert(state::create_character(0, 0, 0, face, id));
        const auto before = db::account().characters[0];
        assert(before.equipment.slots[0]);
        // Reconstruct the older schema around an actual roster and its inventory.
        assert(db::execute("DROP TABLE mission_flags; PRAGMA user_version=7;"));
        if (version == 6) {
            assert(db::execute("DROP TABLE solstice_intro; DROP TABLE solstice_starter_unlocks;"
                               "DROP TABLE starter_unlocks; DROP TABLE starter_items;"
                               "DROP TABLE starter_character; DROP TABLE character_objective_values;"
                               "ALTER TABLE characters ADD COLUMN appearance_header_valid INTEGER "
                               "NOT NULL DEFAULT 0 CHECK (appearance_header_valid IN (0, 1));"
                               "PRAGMA user_version=6;"));
        }
        db::shutdown();
        for (int pass = 0; pass < 2; ++pass) {
            open_save(database);
            assert(scalar("PRAGMA user_version") == 8);
            assert(scalar("SELECT count(*) FROM sqlite_schema WHERE name='mission_flags'") == 1);
            assert(scalar("SELECT count(*) FROM pragma_table_info('characters') "
                          "WHERE name='appearance_header_valid'")
                   == 0);
            assert(scalar("SELECT count(*) FROM starter_items") == 3);
            assert(scalar("SELECT count(*) FROM solstice_starter_unlocks") > 0);
            assert(db::intro_stage(id) == (version == 6 ? Stage::none : Stage::homecoming));
            const auto saved = db::account();
            assert(saved.characterCount == 1 && saved.characters[0].soid == id);
            assert(saved.characters[0].equipment.slots[0]);
            assert(saved.characters[0].equipment.slots[0]->instanceSoid == before.equipment.slots[0]->instanceSoid);
            db::shutdown();
        }
        fs::current_path(root);
    }
    std::puts("PASS upgrades from schemas 7 and 6, two opens, veteran identity and inventory");
}

static void test_intro(const fs::path& database) {
    open_save(database);
    assert(scalar("SELECT count(*) FROM characters") == 0);
    assert(scalar("SELECT count(*) FROM starter_items") == 3);
    assert(scalar("SELECT count(*) FROM unlocks WHERE character_slot>=0") == 0);
    assert(state::banner_account_snapshot().characterCount == 1);
    assert(db::account().characterCount == 0);
    std::array<std::uint64_t, 3> ids{};
    // A failed intro insert must roll back the entire creation, including the starter kit.
    assert(db::execute("CREATE TRIGGER block_intro BEFORE INSERT ON solstice_homecoming "
                       "BEGIN SELECT RAISE(ABORT,'test failure'); END"));
    std::uint64_t refused = 0;
    assert(!state::create_character(0, 0, 0, {}, refused) && !refused);
    assert(db::account().characterCount == 0);
    assert(scalar("SELECT count(*) FROM characters") == 0);
    assert(scalar("SELECT count(*) FROM solstice_intro") == 0);
    assert(scalar("SELECT count(*) FROM unlocks WHERE character_slot>=0") == 0);
    assert(db::execute("DROP TRIGGER block_intro"));
    const std::array<std::uint32_t, 3> hashes{3105935002U, 3635991036U, 3481861797U};
    for (std::uint8_t i = 0; i < 3; ++i) {
        state::AppearanceHeader face{};
        face.fill(static_cast<std::uint8_t>(11 + i));
        assert(state::create_character(i, i % 2, i, face, ids[i]));
        const auto saved = db::account();
        assert(saved.characterCount == static_cast<std::size_t>(i) + 1);
        assert(saved.characters[i].selected && saved.characters[i].appearanceHeader == face);
        assert(saved.characters[i].equipment.slots[0]->definitionHash == hashes[i]);
        assert(db::intro_stage(ids[i]) == Stage::homecoming);
    }
    assert(!state::create_character(0, 0, 0, {}, refused) && !refused);
    assert(db::account().characterCount == 3 && db::account().characters[2].selected);
    assert(scalar("SELECT count(*) FROM solstice_homecoming") == 3);
    std::puts("PASS creation rollback and full roster refusal");
    db::shutdown();
    open_save(database);
    bool selectionMoved = false;
    assert(state::delete_character(ids[1], selectionMoved));
    assert(db::intro_stage(ids[1]) == Stage::none);
    const auto survivor = db::account().characters[1];
    assert(survivor.soid == ids[2] && survivor.appearanceHeader[0] == 13);
    std::uint64_t reused{};
    assert(state::create_character(1, 0, 1, {}, reused));
    assert(reused == ids[1] && db::intro_stage(reused) == Stage::homecoming);
    for (const auto id : ids) {
        assert(state::delete_character(id, selectionMoved));
    }
    assert(db::account().characterCount == 0 && state::banner_account_snapshot().characterCount == 1);
    // Simulate opening a Sunrise save, without Solstice tables, holding a character with a
    // non-default 36-byte appearance.
    assert(db::execute("DROP TABLE solstice_intro; DROP TABLE solstice_starter_unlocks;"
                       "INSERT INTO characters VALUES(0,7,2,1,0,50,1,1.0,308080871,1,65535,-1,57,"
                       "randomblob(36)); CREATE TABLE old AS SELECT * FROM characters;"));
    db::shutdown();
    open_save(database);
    assert(scalar("SELECT count(*) FROM (SELECT * FROM old EXCEPT SELECT * FROM characters)") == 0);
    assert(db::intro_stage(7) == Stage::none);
    {
        db::Transaction rollback;
        assert(db::begin_intro(8, 1));
    }
    assert(db::intro_stage(8) == Stage::none);
    assert(scalar("SELECT count(*) FROM unlocks WHERE character_slot=1") == 0);
    assert(db::begin_intro(8, 1));
    assert(scalar("SELECT count(*) FROM unlocks WHERE character_slot=1") == 161);
    db::shutdown();
    open_save(database);
    assert(db::intro_stage(8) == Stage::homecoming);
    // Simulate a pending New Light character created by the previous release.
    assert(db::execute("DELETE FROM solstice_homecoming WHERE character_soid=8"));
    assert(db::intro_stage(8) == Stage::newLight);
    assert(db::intro_stage(7) == Stage::none);
    auto& guardian = account.characters[0];
    guardian.soid = 8;
    rows[16].index = 16;
    rows[16].movieRoute = true; // A route without an actual movie remains playable.
    rows[17].index = 17;
    std::string("mission_launchpad").copy(rows[16].package.data(), 17);
    std::string("city_tower_social_d2").copy(rows[17].package.data(), 20);
    orbit(-1); // Missing script leaves the intro pending.
    assert(client::notice() == client::Notice::missingScript);
    // Once Solstice\scripts exists, a script left in the legacy folder is not read.
    fs::create_directories("Sunrise/scripts/mission_launchpad");
    std::ofstream("Sunrise/scripts/mission_launchpad/mission_launchpad.lua") << "-- legacy";
    orbit(-1);
    assert(client::notice() == client::Notice::missingScript);
    fs::remove_all("Sunrise/scripts");
    fs::create_directories("Solstice/scripts/mission_launchpad");
    std::ofstream("Solstice/scripts/mission_launchpad/mission_launchpad.lua").close();
    orbit(-1);
    assert(client::notice() == client::Notice::missingScript);
    std::ofstream("Solstice/scripts/mission_launchpad/mission_launchpad.lua") << "-- test";
    const auto automatic = [](int index) {
        requested = -1;
        client::poll(false, false, 0);
        client::poll(true, false, 1);
        client::poll(true, false, 1001);
        assert(requested == index && !client::countdown().seconds);
    };
    const auto tower = rows[17];
    rows[17] = rows[16];
    rows[17].index = 17;
    orbit(-1);
    assert(client::notice() == client::Notice::ambiguous);
    rows[17] = tower;

    guardian.inventory.count = 1;
    auto& quest = guardian.inventory.values[0];
    quest.definitionHash = campaign::kQuest;
    quest.quantity = 1;
    quest.instanceSoid = 100;
    assert(db::execute("ALTER TABLE solstice_intro RENAME TO paused_intro"));
    assert(db::intro_stage(8) == Stage::unavailable);
    orbit(-1);
    assert(client::notice() == client::Notice::readFailed);
    assert(db::execute("ALTER TABLE paused_intro RENAME TO solstice_intro"));
    client::poll(true, false, 6001, false, true);
    assert(requested == 16 && client::notice() == client::Notice::none);
    client::result(launch::Status::descriptorRejected, {});
    assert(client::notice() == client::Notice::launchFailed);
    requested = -1;
    client::poll(true, false, 6002, true);
    client::poll(true, false, 9000);
    assert(requested == -1 && client::notice() == client::Notice::none);

    client::poll(false, false, 0);
    client::poll(true, true, 1);
    client::poll(true, false, 2001);
    assert(requested == -1);
    client::poll(true, false, 3001);
    assert(requested == 16);
    arrive(100);
    campaign::completed.store({123, 99});
    orbit(-1);
    assert(db::intro_stage(8) == Stage::newLight);
    automatic(16);
    arrive(101);
    assert(db::execute("CREATE TRIGGER block_progress BEFORE UPDATE ON solstice_intro BEGIN SELECT RAISE(IGNORE); END"));
    campaign::completed.store({123, 101});
    requested = -1;
    client::poll(true, false, 0);
    assert(db::intro_stage(8) == Stage::newLight && client::notice() == client::Notice::saveFailed);
    assert(db::execute("DROP TRIGGER block_progress"));
    client::poll(true, false, 999);
    assert(requested == -1 && db::intro_stage(8) == Stage::newLight);
    client::poll(false, false, 1000);
    assert(db::intro_stage(8) == Stage::tower);
    db::shutdown();
    open_save(database);
    automatic(17);
    assert(db::execute("CREATE TRIGGER block_tower BEFORE DELETE ON solstice_intro BEGIN SELECT RAISE(IGNORE); END"));
    arrive(102);
    assert(db::intro_stage(8) == Stage::tower);
    assert(db::execute("DROP TRIGGER block_tower"));
    client::poll(false, false, GetTickCount64() + 2000);
    assert(db::intro_stage(8) == Stage::none);
    // The same character can now use the native quest without opening the Hub.
    orbit(0);
    arrive(103);
    campaign::completed.store({123, 103});
    client::poll(false, false, 0);
    orbit(1);
    client::result(launch::Status::descriptorRejected, {});
    guardian.inventory.count = 0;
    orbit(-1);
    std::puts("PASS intro read failure, retry, ambiguous route, interrupted saves, Tower to Homecoming to Adieu");
    assert(db::begin_intro(9, 2) && db::clear_intro(9));
    assert(db::intro_stage(9) == Stage::none);
    assert(db::begin_intro(9, 2));
    guardian.soid = 9;
    const auto display = rows[16];
    rows[16] = rows[0];
    rows[16].hash = 0;
    rows[16].index = 16;
    fs::rename("Solstice/scripts/mission_towerfall", "Solstice/scripts/paused");
    orbit(-1);
    assert(client::notice() == client::Notice::missingScript);
    assert(db::intro_stage(9) == Stage::homecoming);
    fs::rename("Solstice/scripts/paused", "Solstice/scripts/mission_towerfall");
    catalogReady = false;
    orbit(-1);
    client::poll(true, false, 180000);
    assert(requested == -1 && db::intro_stage(9) == Stage::homecoming);
    catalogReady = true;
    client::poll(true, false, 181000);
    assert(requested == 0);
    client::result(launch::Status::descriptorRejected, {});
    assert(db::intro_stage(9) == Stage::homecoming);
    automatic(0);
    arrive(104);
    campaign::completed.store({123, 103});
    client::poll(false, false, 0);
    assert(db::intro_stage(9) == Stage::homecoming);
    orbit(-1); // Returning before completion must not immediately launch a second time.
    assert(db::execute("CREATE TRIGGER block_finish BEFORE DELETE ON solstice_intro "
                       "BEGIN SELECT RAISE(IGNORE); END"));
    campaign::completed.store({123, 104});
    client::poll(true, false, 6001); // The error notice is only visible in orbit.
    assert(client::notice() == client::Notice::saveFailed);
    assert(db::intro_stage(9) == Stage::homecoming);
    assert(db::execute("DROP TRIGGER block_finish"));
    client::poll(false, false, GetTickCount64() + 3000);
    assert(db::intro_stage(9) == Stage::none);
    assert(scalar("SELECT count(*) FROM solstice_homecoming") == 0);
    orbit(-1);
    rows[16] = display;
    guardian.soid = 7;
    std::puts("PASS Homecoming: automatic launch, display row, retry, completion and cleanup");
    std::puts("PASS New Light: empty save, upgrade, appearance, rollback, resume, Tower and deletion");
}

// Regressions from docs/AUDIT_0_2_8.md (A2 and A3), on a fresh quest instance.
static void test_late_and_unsaved() {
    auto& item = account.characters[0].inventory.values[0];
    item.instanceSoid = 11;
    // A2: the confirmation arrives after the return to orbit was handled.
    orbit(0);
    arrive(77);
    orbit(-1); // Left unfinished: no relaunch during this visit.
    campaign::completed.store({123, 77});
    client::poll(false, false, 0);
    orbit(1); // Adieu, not Homecoming again.
    // A2: a second confirmation arrives before the game thread reads the first.
    arrive(78);
    campaign::completed.store({123, 78});
    campaign::completed.store({999, 79});
    client::poll(false, false, 0);
    orbit(2);
    // A late confirmation cannot advance past a launch that is already under way.
    arrive(80);
    orbit(-1);
    orbit(2);
    campaign::completed.store({123, 80});
    client::poll(false, false, 0);
    arrive(81);
    campaign::completed.store({123, 81});
    client::poll(false, false, 0);
    orbit(3);
    // A3: a failed save keeps the step and blocks launches until it is written.
    arrive(82);
    const auto ini = fs::current_path() / "Sunrise" / "campaigns.ini";
    assert(fs::exists(ini));
    assert(SetFileAttributesW(ini.c_str(), FILE_ATTRIBUTE_READONLY));
    campaign::completed.store({123, 82});
    client::poll(false, false, 0);
    orbit(-1);
    assert(SetFileAttributesW(ini.c_str(), FILE_ATTRIBUTE_NORMAL));
    client::poll(false, false, 10000);
    orbit(4);
    item.instanceSoid = 9;
    std::puts("PASS Red War: late and queued confirmations, failed save retried");
}

/** Solstice\scripts wins; Sunrise\scripts is read only while it is the only one. */
static void test_script_folder() {
    const auto resolved = [] {
        sunrise::core::path::Buffer folder{};
        assert(sunrise::core::path::scripts_directory(folder));
        return std::wstring(folder.chars.data(), folder.length);
    };
    assert(resolved().ends_with(L"\\Solstice\\scripts") && !fs::exists("Solstice"));
    fs::create_directories("Sunrise/scripts");
    assert(resolved().ends_with(L"\\Sunrise\\scripts"));
    fs::create_directories("Solstice/scripts");
    assert(resolved().ends_with(L"\\Solstice\\scripts"));
    fs::remove_all("Sunrise");
    std::puts("PASS script folder: Solstice first, legacy Sunrise fallback");
}

int main(int argc, char** argv) {
    assert(argc == 2);
    assert(!fs::exists("Sunrise"));
    test_script_folder();
    account.primarySoid = 42;
    account.characterCount = 1;
    auto& guardian = account.characters[0];
    guardian.selected = true;
    guardian.soid = 7;
    for (std::uint16_t i = 0; i < campaign::kRoute.size(); ++i) {
        auto& row = rows[i];
        row.hash = campaign::kRoute[i].hash;
        row.index = i;
        const std::string name(campaign::kRoute[i].package);
        name.copy(row.package.data(), row.package.size() - 1);
        const auto folder = fs::path("Solstice/scripts") / name;
        fs::create_directories(folder);
        std::ofstream(folder / (name + ".lua")) << "-- test";
    }
    orbit(-1);
    test_migrations(argv[1]);
    test_intro(argv[1]);
    guardian.inventory.count = 1;
    auto& item = guardian.inventory.values[0];
    item.instanceSoid = 9;
    item.definitionHash = campaign::kQuest;
    item.quantity = 1;
    fs::rename("Solstice/scripts/mission_towerfall", "Solstice/scripts/paused");
    orbit(-1);
    fs::rename("Solstice/scripts/paused", "Solstice/scripts/mission_towerfall");
    rows[0].hash = 0xF07A75D3U;
    orbit(-1);
    rows[0].hash = campaign::kRoute[0].hash;
    client::poll(false, false, 0);
    client::poll(true, false, 1);
    client::poll(true, false, 1001);
    assert(client::countdown().seconds == 4);
    client::poll(true, false, 1002, true);
    client::poll(true, false, 6000);
    assert(!client::countdown().seconds && requested == -1);
    client::poll(false, false, 0);
    client::poll(true, false, 1);
    client::poll(true, false, 1001);
    client::poll(true, true, 2001);
    client::poll(true, false, 7001);
    assert(!client::countdown().seconds && requested == -1);
    client::poll(false, false, 0);
    client::poll(true, false, 1);
    client::poll(true, false, 1001);
    guardian.selected = false;
    client::poll(true, false, 5001);
    assert(!client::countdown().seconds && requested == -1);
    guardian.selected = true;
    orbit(0);
    arrive(1);
    campaign::completed.store({123, 2});
    orbit(-1); // Cancelled. A different generation cannot advance it.
    for (unsigned i = 0; i < campaign::kRoute.size(); ++i) {
        if (i == 1) {
            item.quantity = 0;
            orbit(-1);
            item.quantity = 1;
        }
        orbit(static_cast<int>(i));
        arrive(i + 10);
        campaign::completed.store({123, i + 10});
        client::poll(false, false, 0);
        client::poll(false, false, 1);
    }
    orbit(-1);
    guardian.soid = 8;
    orbit(0);
    client::result(launch::Status::entryUnavailable, {});
    guardian.soid = 7;
    orbit(-1);
    item.instanceSoid = 10;
    orbit(0);
    client::result(launch::Status::descriptorRejected, {});
    item.instanceSoid = 9;
    orbit(-1);
    test_late_and_unsaved();
    db::shutdown();
    std::puts("PASS Red War: 16 launches, cancellation, session identity, persistence, character isolation");
}