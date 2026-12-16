// Compile with campaign_content.cpp. Synthetic files stand in for external mission scripts.
#include "../src/campaign_content.h"

#include <cassert>
#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;
namespace content = solstice::launcher::campaigns;

// Digest fixture. The production SHA-256 implementation has separate tests in component_updates_test.cpp.
std::string solstice::launcher::update::sha256_hex(const fs::path& path) {
    std::string key;
    std::ifstream(path) >> key;
    for (const auto& file : content::files) {
        if (key == file.path) {
            return std::string(file.digest);
        }
    }
    return "other";
}

int main() {
    const auto root = fs::current_path() / "game";
    const auto source = fs::current_path() / "source";
    assert(fs::create_directory(root) && fs::create_directory(source));
    const auto scripts = content::scripts(root);
    const auto write = [&](std::size_t index) {
        const auto path = source / content::files[index].path;
        fs::create_directories(path.parent_path());
        std::ofstream(path) << content::files[index].path;
    };
    for (std::size_t i = 0; i < 4; ++i) {
        write(i);
    }
    std::ofstream(source / "other.lua") << "unlisted";
    assert(content::import_missing(root, source) == 4);
    assert(!fs::exists(scripts / "other.lua"));
    const auto initial = content::check(scripts);
    assert(initial.issue(3) == content::files.size() && initial.issue(4) == 4 && initial.issue(5) == 5);
    assert(content::import_missing(root, source) == 0);
    write(4);
    write(5);
    std::ofstream(source / content::files[5].path) << "changed";
    assert(content::import_missing(root, source) == 1);
    write(5);
    const auto custom = scripts / content::files[3].path;
    std::ofstream(custom) << "custom";
    assert(content::import_missing(root, source) == 1);
    const auto report = content::check(scripts);
    assert(report.status[3] == content::Status::different);
    assert(report.issue(4) == content::files.size() && report.issue(5) == content::files.size());
    assert(fs::file_size(custom) == 6 && !fs::exists(custom.wstring() + L".solstice-part"));
    std::ofstream(scripts / content::files[0].path).close();
    const auto empty = content::check(scripts);
    assert(empty.issue(3) == 0 && empty.issue(4) == 0 && empty.issue(5) == 0);
    assert(scripts == root / "bin" / "x64" / "Solstice" / "scripts");

    // An installation not yet migrated keeps using its legacy folder, also for imports.
    const auto legacyRoot = fs::current_path() / "legacy";
    const auto legacy = legacyRoot / "bin" / "x64" / "Sunrise" / "scripts";
    fs::create_directories(legacy);
    assert(content::scripts(legacyRoot) == legacy);
    assert(content::import_missing(legacyRoot, source) == content::files.size());
    assert(content::check(legacy).issue(5) == content::files.size());
    assert(!fs::exists(legacyRoot / "bin" / "x64" / "Solstice"));
    fs::create_directories(legacyRoot / "bin" / "x64" / "Solstice" / "scripts");
    assert(content::scripts(legacyRoot) == legacyRoot / "bin" / "x64" / "Solstice" / "scripts");
    std::puts("PASS independent checks, partial import, missing libraries, changed files and custom scripts");
    std::puts("PASS Solstice script folder, legacy Sunrise folder until migrated");
}
