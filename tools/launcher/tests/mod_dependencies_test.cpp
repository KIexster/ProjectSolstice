#include "../src/mod_manager.h"

#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;
namespace mods = solstice::launcher::mods;

static void add_mod(const fs::path& root, const std::string& id, const std::string& dependency = {}) {
    const auto folder = mods::mods_folder(root) / id;
    fs::create_directories(folder);
    std::ofstream out(folder / "mod.json");
    out << R"({"id":")" << id << R"(","name":")" << id << '"';
    if (!dependency.empty()) {
        out << R"(,"dependencies":[{"id":")" << dependency << R"("}])";
    }
    out << '}';
}

int main() {
    const auto root = fs::temp_directory_path() / "solstice-dependency-test";
    if (!fs::create_directory(root)) {
        return 2;
    }
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        failures += ok ? 0 : 1;
    };
    const std::string mainId = "dev.kylethmpsn.parhelion";
    const auto member = mainId + "-example";
    add_mod(root, "base");
    add_mod(root, "addon", "base");
    add_mod(root, mainId);
    add_mod(root, member, mainId);
    add_mod(root, "external", member);
    check(mods::remove(root, "base").find("addon") != std::string::npos, "standalone dependency");
    check(mods::remove(root, mainId).find("external") != std::string::npos, "external dependency on member");
    check(mods::scan(root).size() == 5, "blocked removals leave all mods in place");
    std::vector<std::string> changed;
    check(mods::set_enabled(root, "addon", false, changed).empty() && mods::remove(root, "base").empty(),
          "disabled dependent permits removal");
    check(mods::remove(root, "external").empty() && mods::remove(root, mainId).empty(),
          "internal dependency permits family removal");
    fs::remove_all(root);
    return failures;
}
