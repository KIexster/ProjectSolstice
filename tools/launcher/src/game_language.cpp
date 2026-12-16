#include "interface_language.h"
#include "game_language.h"

#include <Windows.h>

#include <array>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>

#include "launcher_resources.h"

namespace solstice::launcher {
namespace {

constexpr std::array<GameLanguage, 13> kLanguages{{
    {"english", "Inglés"},
    {"spanish", "Español (España)"},
    {"latam", "Español (Latinoamérica)"},
    {"french", "Francés"},
    {"german", "Alemán"},
    {"italian", "Italiano"},
    {"brazilian", "Portugués (Brasil)"},
    {"polish", "Polaco"},
    {"russian", "Ruso"},
    {"japanese", "Japonés"},
    {"koreana", "Coreano"},
    {"schinese", "Chino simplificado"},
    {"tchinese", "Chino tradicional"},
}};

/** The value of the first "language" key after the "steam" key: where Sunrise reads it. */
[[nodiscard]] bool find_language(const std::string& text, std::size_t& valueStart, std::size_t& valueEnd) {
    const std::size_t steam = text.find("\"steam\"");
    if (steam == std::string::npos) {
        return false;
    }
    static const std::regex kLanguage(R"re("language"\s*:\s*"([^"]*)")re");
    std::smatch match;
    const auto from = text.begin() + static_cast<std::ptrdiff_t>(steam);
    if (!std::regex_search(from, text.end(), match, kLanguage)) {
        return false;
    }
    valueStart = steam + static_cast<std::size_t>(match.position(1));
    valueEnd = valueStart + static_cast<std::size_t>(match.length(1));
    return true;
}

} // namespace

std::filesystem::path settings_path(const std::filesystem::path& gameRoot) {
    return gameRoot / L"bin" / L"x64" / L"Sunrise" / L"settings.json";
}

bool read_text(const std::filesystem::path& file, std::string& text) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

std::string read_settings(const std::filesystem::path& gameRoot, bool& exists) {
    std::string text;
    exists = read_text(settings_path(gameRoot), text);
    if (exists) {
        return text;
    }
    const HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_DEFAULT_SETTINGS), RT_RCDATA);
    const HGLOBAL loaded = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
    const char* bytes = loaded != nullptr ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    const DWORD size = resource != nullptr ? SizeofResource(nullptr, resource) : 0U;
    return bytes != nullptr ? std::string(bytes, size) : std::string();
}

std::string replace_settings(const std::filesystem::path& gameRoot, const std::string& text) {
    const std::filesystem::path file = settings_path(gameRoot);
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    const std::filesystem::path temporary = file.wstring() + L".solstice-tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out) {
            return tr("No se pudo escribir settings.json.", "Could not write settings.json.");
        }
    }
    if (!MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(temporary, error);
        return tr("No se pudo reemplazar settings.json (¿está abierto el juego?).", "Could not replace settings.json. Is the game running?");
    }
    return {};
}

std::span<const GameLanguage> game_languages() {
    static constexpr auto english = [] {
        auto languages = kLanguages;
        constexpr std::array labels{"English", "Spanish (Spain)", "Spanish (Latin America)", "French", "German",
                                    "Italian", "Portuguese (Brazil)", "Polish", "Russian", "Japanese", "Korean",
                                    "Simplified Chinese", "Traditional Chinese"};
        static_assert(labels.size() == languages.size());
        for (std::size_t i = 0; i < labels.size(); ++i) {
            languages[i].label = labels[i];
        }
        return languages;
    }();
    return interfaceLanguage.load() == InterfaceLanguage::english ? english : kLanguages;
}

std::size_t language_index(const std::string& token) {
    for (std::size_t index = 0; index < kLanguages.size(); ++index) {
        if (token == kLanguages.at(index).token) {
            return index;
        }
    }
    return 0;
}

std::string read_game_language(const std::filesystem::path& gameRoot) {
    std::string text;
    std::size_t start = 0;
    std::size_t end = 0;
    if (!read_text(settings_path(gameRoot), text) || !find_language(text, start, end)) {
        return "english";
    }
    return kLanguages.at(language_index(text.substr(start, end - start))).token;
}

std::string write_game_language(const std::filesystem::path& gameRoot, const std::string& token) {
    if (language_index(token) == 0 && token != "english") {
        return tr("Idioma no admitido.", "Unsupported language.");
    }
    bool exists = false;
    std::string text = read_settings(gameRoot, exists);
    if (text.empty()) {
        return tr("No se encontraron los ajustes por defecto de Sunrise.", "Sunrise default settings not found.");
    }
    std::size_t start = 0;
    std::size_t end = 0;
    if (!find_language(text, start, end)) {
        return tr("settings.json no tiene \"steam.language\"; no lo he tocado.", "Missing steam.language in settings.json. No changes made.");
    }
    if (text.compare(start, end - start, token) == 0 && exists) {
        return {};
    }
    text.replace(start, end - start, token);
    return replace_settings(gameRoot, text);
}

} // namespace solstice::launcher
