#include "mod_manager.h"
#include <cstdio>
#include <filesystem>
using namespace solstice::launcher;
static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); failures += ok ? 0 : 1; }
static const mods::Mod* get(const std::vector<mods::Mod>& all, const char* id) { for (auto& m : all) if (m.id == id) return &m; return nullptr; }
int wmain(int, wchar_t** argv) {
    const std::filesystem::path root = argv[1];
    const std::filesystem::path zip = argv[2];
    auto all = mods::scan(root);
    for (auto& m : all) std::printf("  %-14s %-12s %s (%s) deps=%zu %s\n", mods::category_label(m.category), m.enabled ? "on" : "off", m.name.c_str(), m.version.c_str(), m.dependencies.size(), m.folder.c_str());
    check(all.size() == 4, "four mods found");
    check(get(all, "dev.kylethmpsn.parhelion")->category == mods::Category::base, "Parhelion is the base pack");
    check(get(all, "dev.kylethmpsn.parhelion-rising_haven")->category == mods::Category::map, "Haven is a map");
    check(get(all, "dev.kylethmpsn.parhelion-rising_furias")->category == mods::Category::weapon, "Furias III is a weapon");
    check(get(all, "dev.kylethmpsn.parhelion-rising_mahamayuri")->category == mods::Category::weapon, "Mahamayuri is a weapon");
    std::vector<std::string> changed;
    check(mods::set_enabled(root, "dev.kylethmpsn.parhelion-rising_furias", false, changed).empty(), "disable Furias III");
    all = mods::scan(root);
    check(!get(all, "dev.kylethmpsn.parhelion-rising_furias")->enabled, "Furias III is off");
    check(!get(all, "dev.kylethmpsn.parhelion")->enabled && changed.size() == 1, "Parhelion, which needs it, went off too");
    check(get(all, "dev.kylethmpsn.parhelion-rising_haven")->enabled, "Haven stays on");
    check(std::filesystem::exists(root / L"bin/x64/Sunrise/mods/.disabled/dev.kylethmpsn.parhelion-rising_furias/mod.json"), "kept in .disabled (Sunrise skips dot folders)");
    check(mods::set_enabled(root, "dev.kylethmpsn.parhelion", true, changed).empty(), "enable Parhelion");
    all = mods::scan(root);
    check(get(all, "dev.kylethmpsn.parhelion")->enabled && get(all, "dev.kylethmpsn.parhelion-rising_furias")->enabled, "Furias III came back with it");
    check(!mods::remove(root, "dev.kylethmpsn.parhelion-rising_haven").empty(), "remove refused while Parhelion needs Haven");
    std::string name;
    check(mods::install(root, zip, name).empty() && name == "Test Weapon", "install from zip");
    all = mods::scan(root);
    check(get(all, "test.weapon") && get(all, "test.weapon")->enabled && get(all, "test.weapon")->category == mods::Category::weapon, "zip mod listed as weapon, on");
    check(mods::install(root, zip, name).empty(), "reinstall same id");
    check(mods::remove(root, "test.weapon").empty(), "remove test mod");
    all = mods::scan(root);
    check(get(all, "test.weapon") == nullptr && all.size() == 4, "test mod gone from list");
    std::size_t kept = 0; for (auto& e : std::filesystem::directory_iterator(root / L"bin/x64/Sunrise/mods/.removed")) kept += e.path().filename().wstring().rfind(L"test.weapon", 0) == 0;
    check(kept == 2, "both old copies kept in .removed");
    check(!mods::install(root, root / L"bin/x64/Sunrise/settings.json", name).empty(), "non-zip refused");
    bool staging = false; for (auto& e : std::filesystem::directory_iterator(root / L"bin/x64/Sunrise/mods")) staging |= e.path().filename().wstring().rfind(L".installing", 0) == 0;
    check(!staging, "no staging folder left");
    std::printf("%d failure(s)\n", failures);
    return failures;
}

