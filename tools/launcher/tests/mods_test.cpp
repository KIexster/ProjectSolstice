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
    check(get(all, "dev.kylethmpsn.parhelion")->familyMain && get(all, "dev.kylethmpsn.parhelion-rising_furias")->family == "dev.kylethmpsn.parhelion", "Sundial family recognised");
    check(mods::set_enabled(root, "dev.kylethmpsn.parhelion", false, changed).empty(), "disable Parhelion");
    all = mods::scan(root);
    check(changed.size() == 3 && !get(all, "dev.kylethmpsn.parhelion-rising_furias")->enabled && !get(all, "dev.kylethmpsn.parhelion-rising_haven")->enabled
          && !get(all, "dev.kylethmpsn.parhelion-rising_mahamayuri")->enabled, "the whole family went off together");
    check(std::filesystem::exists(root / L"bin/x64/Sunrise/mods/.disabled/dev.kylethmpsn.parhelion-rising_furias/mod.json"), "kept in .disabled (Sunrise skips dot folders)");
    check(mods::set_enabled(root, "dev.kylethmpsn.parhelion-rising_furias", true, changed).empty(), "enable through a member");
    all = mods::scan(root);
    check(get(all, "dev.kylethmpsn.parhelion")->enabled && get(all, "dev.kylethmpsn.parhelion-rising_haven")->enabled
          && get(all, "dev.kylethmpsn.parhelion-rising_mahamayuri")->enabled, "the whole family came back");
    check(!mods::remove(root, "dev.kylethmpsn.parhelion-rising_haven").empty(), "a member cannot be removed alone");    std::string name;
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
    check(mods::remove(root, "dev.kylethmpsn.parhelion").empty(), "remove Parhelion with its family");
    all = mods::scan(root);
    check(all.empty(), "no mod left in the list");
    std::filesystem::path family;
    for (auto& e : std::filesystem::directory_iterator(root / L"bin/x64/Sunrise/mods/.removed")) if (e.path().filename().wstring().find(L"-familia") != std::wstring::npos) family = e.path();
    std::size_t members = 0; if (!family.empty()) for (auto& e : std::filesystem::directory_iterator(family)) members += std::filesystem::exists(e.path() / L"parhelion-install.json");
    check(members == 4, "all four kept together in .removed, receipts included");
    std::printf("%d failure(s)\n", failures);
    return failures;
}

