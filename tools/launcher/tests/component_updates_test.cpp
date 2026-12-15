// Run in an empty test directory. Uses local files only.
#include "../src/update_client.h"

#include <cassert>
#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;
using namespace solstice::launcher::update;

int main() {
    const auto ini = fs::absolute("launcher.ini");
    assert(!fs::exists(ini));
    assert(check_on_startup(ini));
    assert(save_startup_check(ini, false) && !check_on_startup(ini));
    assert(save_startup_check(ini, true) && check_on_startup(ini));
    std::puts("PASS default, opt-out and opt-in");

    const std::string hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const auto app = "ProjectSolstice-Launcher-0.2.9-1.0.1-min0.2.8-3-" + hash + ".exe";
    const auto game = "ProjectSolstice-Solstice-0.2.9-0.2.8-abcdef0-min1.0.0-3-" + hash + ".exe";
    std::ofstream("feed.json") << R"({"tag_name":"v0.2.9","assets":[{"browser_download_url":")" << app
                               << R"("},{"browser_download_url":")" << game << R"("}]})";
    Release r;
    assert(fetch_latest(L"feed.json", r).empty());
    assert(r.launcher.version == "1.0.1" && r.solstice.version == "0.2.8-abcdef0");
    auto single = r;
    single.solstice = {};
    assert(plan(single, {"1.0.0", "0.2.8-1111111", "0.2.8"}, "0.2.8") == Choice::launcher);
    single = r;
    single.launcher = {};
    assert(plan(single, {"1.0.0", "0.2.8-1111111", "0.2.8"}, "0.2.8") == Choice::solstice);
    r.setupUrl = "full.exe";
    r.checksumUrl = "full.exe.sha256";
    assert(plan(r, {}, "0.2.8") == Choice::full);
    assert(plan(r, {"1.0.0", "0.2.8-1111111", "0.2.8"}, "0.2.8") == Choice::full);
    assert(r.launcher.available && r.solstice.available);
    assert(plan(r, {"1.0.1", "0.2.8-1111111", "0.2.8"}, "0.2.9") == Choice::solstice);
    assert(plan(r, {"1.0.0", "0.2.8-abcdef0", "0.2.9"}, "0.2.9") == Choice::launcher);
    assert(plan(r, {"1.0.1", "0.2.8-abcdef0", "0.2.9"}, "0.2.9") == Choice::automatic);
    assert(plan(r, {"1.0.2", "0.2.9-7777777", "0.2.10"}, "0.2.10") == Choice::automatic);
    assert(plan(r, {"0.9.0", "0.2.7-7777777", "0.2.7"}, "0.2.7") == Choice::full);
    assert(!r.launcher.available && !r.solstice.available);
    std::puts("PASS full migration, both orders, hash change, no repeat, downgrade and dependency checks");

    fs::path out;
    std::ofstream(app) << "abc";
    assert(download_setup(r, "downloads", out, Choice::launcher).empty());
    assert(fs::file_size(out) == 3);
    std::ofstream(game) << "bad";
    assert(!download_setup(r, "downloads", out, Choice::solstice).empty());
    assert(!fs::exists(out) && !fs::exists(out.string() + ".part"));
    std::ofstream(game) << "abc";
    assert(download_setup(r, "downloads", out, Choice::solstice).empty());
    r.solstice.bytes = 4;
    assert(!download_setup(r, "downloads", out, Choice::solstice).empty());
    std::puts("PASS isolated downloads, corrupt hash, retry and wrong length");

    assert(!preferences(ini, false).nightly && preferences(ini, true).nightly);
    assert(save_preferences(ini, {true, true, false}));
    auto prefs = preferences(ini, false);
    assert(prefs.nightly && prefs.autoDownload && !prefs.keepPrevious);
    const std::string source(40, 'a');
    std::ofstream("preview.json") << R"({"tag_name":"nightly","body":"<!-- solstice-nightly:0.2.9.7:)"
        << source << ":" << source << R"( -->","assets":[{"browser_download_url":")"
        << std::string(app).insert(app.find("-1.0.1"), ".7") << R"("},{"browser_download_url":")"
        << std::string(game).insert(game.find("-0.2.8"), ".7")
        << R"("},{"browser_download_url":"ProjectSolstice-Setup-0.2.9.7.exe"},)"
        << R"({"browser_download_url":"ProjectSolstice-Setup-0.2.9.7.exe.sha256"}]})";
    Release preview;
    assert(fetch_latest(L"preview.json", preview).empty() && preview.nightly);
    Installed local{"1.0.1", "0.2.8-abcdef0", "0.2.9.6", true, source, source};
    assert(plan(r, local, "0.2.9.6") == Choice::full);
    assert(plan(preview, {}, "0.2.8.1") == Choice::full);
    assert(plan(preview, local, "0.2.9.6") == Choice::automatic);
    local.launcherSource.clear();
    assert(plan(preview, local, "0.2.9.6") == Choice::launcher);
    local.runtimeSource.clear();
    assert(plan(preview, local, "0.2.9.6") == Choice::full);
    local.launcherSource = source;
    assert(plan(preview, local, "0.2.9.7") == Choice::solstice);
    assert(plan(preview, local, "0.2.9.8") == Choice::automatic);
    std::ofstream("broken.json") << R"({"tag_name":"nightly"})";
    assert(!fetch_latest(L"broken.json", preview).empty());
    fs::create_directories("bin/x64/Sunrise/data");
    std::ofstream("bin/x64/Sunrise/data/investment.sqlite3") << "abc";
    assert(backup(fs::current_path(), false));
    const auto saved = fs::directory_iterator(".solstice/channel-backups")->path();
    assert(sha256_hex(saved / "bin/x64/Sunrise/data/investment.sqlite3") == hash);
    std::puts("PASS Nightly metadata, transitions, independent builds, preferences and save backup");
}
