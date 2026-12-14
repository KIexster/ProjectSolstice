#include "interface_language.h"
#include "mod_manager.h"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iterator>
#include <regex>

namespace solstice::launcher::mods {
namespace {

constexpr const wchar_t* kDisabled = L".disabled";
constexpr const wchar_t* kRemoved = L".removed";
/**
 * Sundial installs one main mod with this id and one importer mod per converted model graph, and it checks the whole
 * set against parhelion-install.json before its next build (Sundial src/package_runtime/mods.rs). The family is
 * therefore moved as one unit, so a re-enabled family is exactly what Sundial installed.
 */
constexpr std::string_view kSundialMain = "dev.kylethmpsn.parhelion";

[[nodiscard]] std::string narrow(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string text(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), text.data(), size, nullptr, nullptr);
    return text;
}

[[nodiscard]] std::wstring widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

[[nodiscard]] std::string string_field(const std::string& json, const char* key) {
    const std::regex pattern(std::string("\"") + key + R"re("\s*:\s*"((?:[^"\\]|\\.)*)")re");
    std::smatch match;
    return std::regex_search(json, match, pattern) ? match[1].str() : std::string();
}

/** The quoted strings inside the array named key: ["a", "b"]. */
[[nodiscard]] std::vector<std::string> string_array(const std::string& json, const char* key) {
    std::vector<std::string> values;
    const std::regex pattern(std::string("\"") + key + R"re("\s*:\s*\[([^\]]*)\])re");
    std::smatch match;
    if (std::regex_search(json, match, pattern)) {
        const std::string body = match[1].str();
        static const std::regex kItem(R"re("((?:[^"\\]|\\.)*)")re");
        for (auto it = std::sregex_iterator(body.begin(), body.end(), kItem); it != std::sregex_iterator(); ++it) {
            values.push_back((*it)[1].str());
        }
    }
    return values;
}

/** The "id" of each object in "dependencies". */
[[nodiscard]] std::vector<std::string> dependency_ids(const std::string& json) {
    std::vector<std::string> ids;
    const std::size_t start = json.find("\"dependencies\"");
    if (start == std::string::npos) {
        return ids;
    }
    const std::size_t open = json.find('[', start);
    if (open == std::string::npos) {
        return ids;
    }
    int depth = 0;
    std::size_t close = open;
    for (; close < json.size(); ++close) {
        depth += json[close] == '[' ? 1 : json[close] == ']' ? -1 : 0;
        if (depth == 0) {
            break;
        }
    }
    const std::string body = json.substr(open, close - open);
    static const std::regex kId(R"re("id"\s*:\s*"([^"]+)")re");
    for (auto it = std::sregex_iterator(body.begin(), body.end(), kId); it != std::sregex_iterator(); ++it) {
        ids.push_back((*it)[1].str());
    }
    return ids;
}

[[nodiscard]] bool read_text(const std::filesystem::path& file, std::string& text) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

[[nodiscard]] std::uint64_t folder_bytes(const std::filesystem::path& folder) {
    std::uint64_t total = 0;
    std::error_code error;
    for (auto it = std::filesystem::recursive_directory_iterator(folder, error); !error && it != std::filesystem::recursive_directory_iterator();
         it.increment(error)) {
        if (it->is_regular_file(error)) {
            total += it->file_size(error);
        }
    }
    return total;
}

/**
 * Weapons and maps are told apart by what the mod ships: a map brings map-diagnostics.json or a destination's
 * packages (any package that is not assets, investment, UI or a shared manifest); a mod of assets only is a weapon or
 * gear. A mod that others depend on and that patches the game's own packages is a base pack.
 */
[[nodiscard]] Category classify(const std::filesystem::path& folder, const std::string& json) {
    std::error_code error;
    if (std::filesystem::exists(folder / L"map-diagnostics.json", error)) {
        return dependency_ids(json).empty() ? Category::map : Category::base;
    }
    bool destination = false;
    bool assets = false;
    for (const wchar_t* sub : {L"packages", L"patches"}) {
        for (auto it = std::filesystem::directory_iterator(folder / sub, error); !error && it != std::filesystem::directory_iterator();
             it.increment(error)) {
            const std::string name = narrow(it->path().filename().wstring());
            if (it->path().extension() != L".pkg") {
                continue;
            }
            if (name.find("_assets_") != std::string::npos || name.find("_investment") != std::string::npos) {
                assets = true;
            } else if (name.rfind("w64_ui_", 0) != 0 && name.find("shared_manifest") == std::string::npos) {
                destination = true;
            }
        }
        error.clear();
    }
    if (destination) {
        return Category::map;
    }
    return assets ? Category::weapon : Category::other;
}

[[nodiscard]] bool valid_folder_name(const std::string& name) {
    if (name.empty() || name.front() == '.' || name.size() > 96) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](char character) {
        return std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '.' || character == '-' || character == '_';
    });
}

void read_folder(const std::filesystem::path& folder, bool enabled, std::vector<Mod>& out) {
    Mod mod;
    mod.folder = narrow(folder.filename().wstring());
    mod.enabled = enabled;
    std::string json;
    mod.manifestRead = read_text(folder / L"mod.json", json);
    if (mod.manifestRead) {
        mod.id = string_field(json, "id");
        mod.name = string_field(json, "name");
        mod.version = string_field(json, "version");
        mod.description = string_field(json, "description");
        mod.source = string_field(json, "src");
        const auto authors = string_array(json, "authors");
        for (const auto& author : authors) {
            mod.authors += (mod.authors.empty() ? "" : ", ") + author;
        }
        mod.dependencies = dependency_ids(json);
        mod.category = classify(folder, json);
    }
    if (mod.id.empty()) {
        mod.id = mod.folder;
    }
    if (mod.id == kSundialMain || mod.id.rfind(std::string(kSundialMain) + "-", 0) == 0) {
        mod.family = std::string(kSundialMain);
        mod.familyMain = mod.id == kSundialMain;
    }
    if (mod.name.empty()) {
        mod.name = mod.folder;
    }
    mod.bytes = folder_bytes(folder);
    out.push_back(std::move(mod));
}

[[nodiscard]] std::string stamp() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    char text[32]{};
    std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &local);
    return text;
}

/** A free name in mods\.removed for this folder: folder-time, then folder-time-2, -3... */
[[nodiscard]] std::filesystem::path removed_slot(const std::filesystem::path& base, const std::string& folder) {
    const std::string first = folder + "-" + stamp();
    std::filesystem::path slot = base / kRemoved / widen(first);
    std::error_code error;
    for (int index = 2; std::filesystem::exists(slot, error) && index < 1000; ++index) {
        slot = base / kRemoved / widen(first + "-" + std::to_string(index));
    }
    return slot;
}

[[nodiscard]] std::string move_folder(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::error_code error;
    std::filesystem::create_directories(to.parent_path(), error);
    if (std::filesystem::exists(to, error)) {
        return tr("Ya existe ", "Already exists: ") + narrow(to.wstring()) + tr("; no he movido nada.", ". No files were moved.");
    }
    std::filesystem::rename(from, to, error);
    return error ? tr("No se pudo mover ", "Could not move ") + narrow(from.filename().wstring()) + tr(" (¿está abierto el juego o algún archivo del mod?).", ". Close the game and any open mod files.")
                 : std::string();
}

[[nodiscard]] const Mod* find(const std::vector<Mod>& all, const std::string& id) {
    for (const Mod& mod : all) {
        if (mod.id == id) {
            return &mod;
        }
    }
    return nullptr;
}

[[nodiscard]] std::filesystem::path location(const std::filesystem::path& gameRoot, const Mod& mod) {
    const auto base = mods_folder(gameRoot);
    return mod.enabled ? base / widen(mod.folder) : base / kDisabled / widen(mod.folder);
}

/** Finds the folder holding mod.json: the source itself or its single subfolder. */
[[nodiscard]] std::filesystem::path manifest_root(const std::filesystem::path& folder) {
    std::error_code error;
    if (std::filesystem::exists(folder / L"mod.json", error)) {
        return folder;
    }
    std::filesystem::path found;
    for (auto it = std::filesystem::directory_iterator(folder, error); !error && it != std::filesystem::directory_iterator();
         it.increment(error)) {
        if (it->is_directory(error) && std::filesystem::exists(it->path() / L"mod.json", error)) {
            if (!found.empty()) {
                return {};
            }
            found = it->path();
        }
    }
    return found;
}

[[nodiscard]] bool extract_zip(const std::filesystem::path& zip, const std::filesystem::path& folder) {
    // Windows' own tar (bsdtar) reads ZIP files.
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(system) + L"\\tar.exe\" -xf \"" + zip.wstring() + L"\" -C \"" + folder.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return false;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code == 0U;
}

} // namespace

const char* category_label(Category category) {
    switch (category) {
    case Category::weapon:
        return tr("Arma", "Weapon");
    case Category::map:
        return tr("Mapa", "Map");
    case Category::base:
        return tr("Paquete base", "Base package");
    case Category::other:
        break;
    }
    return tr("Otro", "Other");
}

std::filesystem::path mods_folder(const std::filesystem::path& gameRoot) {
    return gameRoot / L"bin" / L"x64" / L"Sunrise" / L"mods";
}

std::vector<Mod> scan(const std::filesystem::path& gameRoot) {
    std::vector<Mod> all;
    const auto base = mods_folder(gameRoot);
    std::error_code error;
    for (const auto& [folder, enabled] : {std::pair{base, true}, std::pair{base / kDisabled, false}}) {
        for (auto it = std::filesystem::directory_iterator(folder, error); !error && it != std::filesystem::directory_iterator();
             it.increment(error)) {
            const std::wstring name = it->path().filename().wstring();
            if (it->is_directory(error) && !name.empty() && name.front() != L'.') {
                read_folder(it->path(), enabled, all);
            }
        }
        error.clear();
    }
    std::stable_sort(all.begin(), all.end(), [](const Mod& a, const Mod& b) {
        if (a.enabled != b.enabled) {
            return a.enabled;
        }
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return all;
}

std::string set_enabled(const std::filesystem::path& gameRoot, const std::string& id, bool enabled,
                        std::vector<std::string>& changed) {
    changed.clear();
    const std::vector<Mod> all = scan(gameRoot);
    const Mod* target = find(all, id);
    if (target == nullptr) {
        return tr("No encuentro ese mod.", "Mod not found.");
    }
    // Everything that has to move with it: its dependencies when enabling, its dependents when disabling.
    std::vector<std::string> group{id};
    if (!target->family.empty()) {
        for (const Mod& other : all) {
            if (other.family == target->family && other.id != id) {
                group.push_back(other.id);
            }
        }
    }
    for (std::size_t index = 0; index < group.size(); ++index) {
        const Mod* current = find(all, group[index]);
        if (current == nullptr) {
            continue;
        }
        if (enabled) {
            for (const auto& dependency : current->dependencies) {
                if (find(all, dependency) == nullptr) {
                    return tr("Falta ", "Missing ") + dependency + tr(", que ", ", required by ") + current->name + tr(" necesita. Instálalo primero.", ". Install it first.");
                }
                if (std::find(group.begin(), group.end(), dependency) == group.end()) {
                    group.push_back(dependency);
                }
            }
        } else {
            for (const Mod& other : all) {
                if (other.enabled && std::find(other.dependencies.begin(), other.dependencies.end(), current->id) != other.dependencies.end()
                    && std::find(group.begin(), group.end(), other.id) == group.end()) {
                    group.push_back(other.id);
                }
            }
        }
    }
    const auto base = mods_folder(gameRoot);
    for (const auto& member : group) {
        const Mod* mod = find(all, member);
        if (mod == nullptr || mod->enabled == enabled) {
            continue;
        }
        const auto from = location(gameRoot, *mod);
        const auto to = enabled ? base / widen(mod->folder) : base / kDisabled / widen(mod->folder);
        if (std::string failure = move_folder(from, to); !failure.empty()) {
            return failure;
        }
        if (member != id) {
            changed.push_back(mod->name);
        }
    }
    return {};
}

std::string install(const std::filesystem::path& gameRoot, const std::filesystem::path& source, std::string& installed) {
    const auto base = mods_folder(gameRoot);
    std::error_code error;
    std::filesystem::create_directories(base, error);
    const std::filesystem::path staging = base / (L".installing-" + widen(stamp()));
    std::filesystem::remove_all(staging, error);
    std::filesystem::create_directories(staging, error);
    const auto cleanup = [&staging] {
        std::error_code ignored;
        std::filesystem::remove_all(staging, ignored);
    };

    std::filesystem::path unpacked;
    if (std::filesystem::is_directory(source, error)) {
        unpacked = source;
    } else {
        std::string extension = narrow(source.extension().wstring());
        std::transform(extension.begin(), extension.end(), extension.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        if (extension != ".zip") {
            cleanup();
            return tr("Elige un .zip o una carpeta con mod.json.", "Choose a ZIP or a folder containing mod.json.");
        }
        unpacked = staging / L"unpacked";
        std::filesystem::create_directories(unpacked, error);
        if (!extract_zip(source, unpacked)) {
            cleanup();
            return tr("No se pudo abrir el .zip.", "Could not open the ZIP.");
        }
    }
    const std::filesystem::path root = manifest_root(unpacked);
    if (root.empty()) {
        cleanup();
        return tr("No encuentro mod.json (debe estar arriba del todo o dentro de una sola carpeta).", "mod.json must be at the root or inside a single folder.");
    }
    std::string json;
    if (!read_text(root / L"mod.json", json)) {
        cleanup();
        return tr("No se pudo leer mod.json.", "Could not read mod.json.");
    }
    const std::string id = string_field(json, "id");
    const std::string name = string_field(json, "name");
    if (string_field(json, "version").empty() || name.empty() || json.find("\"manifestVersion\"") == std::string::npos) {
        cleanup();
        return tr("mod.json no es de un mod de Sunrise (faltan manifestVersion, id, version o name).", "Invalid Sunrise mod.json (missing manifestVersion, id, version or name).");
    }
    if (!valid_folder_name(id)) {
        cleanup();
        return tr("El id del mod (", "Mod ID (") + id + tr(") tiene caracteres que Sunrise no admite.", ") contains unsupported characters.");
    }
    const std::filesystem::path copy = staging / L"mod";
    std::filesystem::copy(root, copy, std::filesystem::copy_options::recursive, error);
    if (error) {
        cleanup();
        return tr("No se pudo copiar el mod: ", "Could not copy mod: ") + narrow(widen(error.message()));
    }
    // An installed copy of the same mod, enabled or disabled, is kept in .removed.
    const std::vector<Mod> all = scan(gameRoot);
    const Mod* existing = find(all, id);
    bool enable = true;
    if (existing != nullptr) {
        enable = existing->enabled;
        if (std::string failure = move_folder(location(gameRoot, *existing), removed_slot(base, existing->folder));
            !failure.empty()) {
            cleanup();
            return failure;
        }
    }
    const auto target = enable ? base / widen(id) : base / kDisabled / widen(id);
    std::string failure = move_folder(copy, target);
    cleanup();
    if (failure.empty()) {
        installed = name;
    }
    return failure;
}

std::string remove(const std::filesystem::path& gameRoot, const std::string& id) {
    const std::vector<Mod> all = scan(gameRoot);
    const Mod* mod = find(all, id);
    if (mod == nullptr) {
        return tr("No encuentro ese mod.", "Mod not found.");
    }
    if (!mod->family.empty() && !mod->familyMain) {
        return mod->name + tr(" es parte de Parhelion (Sundial): se quita junto con Parhelion.", " is part of Parhelion (Sundial) and must be removed with it.");
    }
    const auto removing = [mod](const Mod& candidate) {
        return &candidate == mod || (mod->familyMain && candidate.family == mod->family);
    };
    for (const Mod& other : all) {
        if (!other.enabled || removing(other)) {
            continue;
        }
        for (const auto& dependency : other.dependencies) {
            const Mod* required = find(all, dependency);
            if (required != nullptr && removing(*required)) {
                return other.name + tr(" necesita ", " requires ") + required->name + tr(". Desactiva o quita ", ". Disable or remove ") + other.name + tr(" primero.", " first.");
            }
        }
    }
    const auto base = mods_folder(gameRoot);
    if (mod->familyMain) {
        // The whole family goes into one folder, so it can be put back as Sundial installed it.
        const auto slot = removed_slot(base, mod->folder + "-familia");
        for (const Mod& member : all) {
            if (removing(member)) {
                if (std::string failure = move_folder(location(gameRoot, member), slot / widen(member.folder)); !failure.empty()) {
                    return failure;
                }
            }
        }
        return {};
    }
    return move_folder(location(gameRoot, *mod), removed_slot(base, mod->folder));
}

} // namespace solstice::launcher::mods
