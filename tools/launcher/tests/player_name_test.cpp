// Compile with player_name.cpp and game_language.cpp. Checks the in-game name the launcher writes for Sunrise.
#include "../src/player_name.h"

#include <cstdio>
#include <string>

using namespace solstice::launcher;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += ok ? 0 : 1;
}

} // namespace

int main() {
    check(clean_player_name("Romeo") == "Romeo", "a plain name is kept");
    check(clean_player_name("  Rom\xC3\xA9o   \xC3\xB1  ") == "Rom\xC3\xA9o \xC3\xB1", "spaces trimmed and collapsed, accents kept");
    check(clean_player_name("a\tb\nc") == "a bc", "tab becomes a space, newline dropped");
    check(clean_player_name("x\xE2\x80\x8By\xE2\x80\xAEz") == "xyz", "zero-width and direction marks dropped");
    check(clean_player_name("bad\xFF\xC3name") == "badname", "invalid UTF-8 dropped");
    check(clean_player_name("\xE3\x80\x80\xE5\x85\x89") == "\xE5\x85\x89", "ideographic space trimmed");
    check(clean_player_name(std::string(40, 'a')) == std::string(32, 'a'), "cut to 32 characters");
    std::string wide;
    for (int index = 0; index < 30; ++index) {
        wide += "\xE5\x85\x89";
    }
    const std::string cut = clean_player_name(wide);
    check(cut.size() == 63 && cut == wide.substr(0, 63), "cut to 63 bytes on a character boundary");
    check(clean_player_name("abc" + std::string(30, ' ') + "d").size() == 5, "inner runs of spaces count once");
    check(clean_player_name(std::string(31, 'a') + " b") == std::string(31, 'a'), "no trailing space after the cut");
    check(clean_player_name(" \xE2\x80\x8B ").empty(), "nothing printable left");

    check(ascii_player_name("Rom\xC3\xA9o \xC3\xB1") == "Romeo n", "Latin-1 accents folded");
    check(ascii_player_name("Stra\xC3\x9F" "e \xC5\x81\xC3\xB3" "d\xC5\xBA") == "Strasse Lodz", "sharp s and Latin Extended-A folded");
    check(ascii_player_name("\xC4\x8C\xC4\x8D\xC4\xB9\xC4\xBA\xC5\xB8") == "CcLlY", "upper and lower case follow each pair");
    check(ascii_player_name("\xE5\x85\x89") == "Player", "no ASCII left falls back to Player");
    check(ascii_player_name("A \xE5\x85\x89 B") == "A B", "dropped characters do not leave double spaces");

    check(game_player_name("Steamer", false, "Custom") == "Steamer", "Steam name by default");
    check(game_player_name("Steamer", true, " Custom ") == "Custom", "custom name when chosen");
    check(game_player_name("Steamer", true, "  ") == "Steamer", "blank custom name falls back to Steam");
    check(game_player_name("", false, "") == "Player", "nothing known gives Player");

    std::string settings = "{\r\n  \"steam\": {\r\n    \"language\": \"spanish\",\r\n    \"user\": {\r\n      \"persona_name\": \"Player\"\r\n    }\r\n  }\r\n}\r\n";
    check(set_player_name_in_settings(settings, "Rom\xC3\xA9o \"Q\""), "first write");
    check(settings == "{\r\n  \"steam\": {\r\n    \"language\": \"spanish\",\r\n    \"user\": {\r\n      \"persona_name\": \"Romeo \\\"Q\\\"\",\r\n"
                      "      \"persona_name_utf8\": \"Rom\xC3\xA9o \\\"Q\\\"\"\r\n    }\r\n  }\r\n}\r\n",
          "both keys written, escaped, same indentation and line endings");
    check(set_player_name_in_settings(settings, "\xE5\x85\x89"), "second write");
    check(settings.find("\"persona_name\": \"Player\"") != std::string::npos
              && settings.find("\"persona_name_utf8\": \"\xE5\x85\x89\"") != std::string::npos
              && settings.find("persona_name_utf8") == settings.rfind("persona_name_utf8"),
          "existing keys replaced, not duplicated");
    std::string inline_settings = R"({"steam":{"user":{"persona_name":"Player"}}})";
    check(set_player_name_in_settings(inline_settings, "A") && inline_settings == R"({"steam":{"user":{"persona_name":"A", "persona_name_utf8": "A"}}})",
          "one-line settings");
    std::string missing = R"({"steam":{"language":"english"}})";
    check(!set_player_name_in_settings(missing, "A"), "no persona_name: refused");

    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
