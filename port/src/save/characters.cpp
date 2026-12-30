#include "save/characters.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
#include <print>
#include <string>
#include <system_error>
#include <utility>

#include "platform/files.hpp"
#include "platform/paths.hpp"
#include "save/save_slots.hpp"

namespace dc::save {

namespace fs = std::filesystem;

namespace {

using Json = nlohmann::ordered_json;

int       g_character_in_play = 0;
int       g_played_aside = -1; // CharacterPlayed's while the load screen browses; -1 none kept aside
Character g_new_character;

// Far more than the files ever hold; larger ones are refused.
constexpr std::size_t kMaxSize = 0x40000;
// Nine digits always fit an int.
constexpr std::size_t kMaxDigits = 9;
constexpr int         kMaxCharacter = 999999999;

std::string ReadText(const fs::path &path) {
    std::string text(kMaxSize + 1, '\0');
    text.resize(FilesRead(path, text.data(), text.size()));
    return text.size() > kMaxSize ? std::string() : text;
}

bool WriteJson(const fs::path &path, const Json &json) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error) {
        return false;
    }
    const std::string text = json.dump(4) + "\n";
    return FilesWrite(path, text.data(), text.size(), true) == FilesResult::kWritten;
}

fs::path CharactersStatePath() {
    return CharactersRoot() / "state.json";
}

std::string NameOf(const fs::path &path) {
    const std::u8string name = path.filename().u8string();
    return {reinterpret_cast<const char *>(name.data()), name.size()};
}

} // namespace

fs::path SaveTopRoot() {
    return PathsSaveRoot() / "saves";
}

fs::path CharactersRoot() {
    return SaveTopRoot() / "characters";
}

fs::path CharacterDirectory(int character) {
    return CharactersRoot() / std::to_string(character);
}

// From 1, with no leading zero, as a save's folder.
int CharacterNumber(std::string_view name) {
    if (name.empty() || name.size() > kMaxDigits || name[0] == '0') {
        return 0;
    }
    int number = 0;
    for (const char digit : name) {
        if (digit < '0' || digit > '9') {
            return 0;
        }
        number = number * 10 + (digit - '0');
    }
    return number;
}

std::vector<int> CharacterNumbers() {
    std::vector<int> numbers;
    std::error_code  error;
    for (const fs::directory_entry &entry : fs::directory_iterator(CharactersRoot(), error)) {
        if (const int number = CharacterNumber(NameOf(entry.path())); number > 0 && entry.is_directory(error)) {
            numbers.push_back(number);
        }
    }
    std::ranges::sort(numbers);
    return numbers;
}

int CharacterInPlay() {
    return g_character_in_play;
}

int CharacterPlayed() {
    return g_played_aside >= 0 ? g_played_aside : g_character_in_play;
}

void SetPlayedAside(int character) {
    g_played_aside = std::clamp(character, 0, kMaxCharacter);
}

void ClearPlayedAside() {
    g_played_aside = -1;
}

void SetCharacterInPlay(int character) {
    g_character_in_play = std::clamp(character, 0, kMaxCharacter);
}

bool CharacterRead(int character, Character &out) {
    if (character <= 0) {
        return false;
    }
    const Json json = Json::parse(ReadText(CharacterDirectory(character) / "character.json"), nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        return false;
    }
    if (const auto name = json.find("name"); name != json.end() && name->is_string()) {
        out.name = name->get<std::string>();
    }
    if (const auto settings = json.find("settings"); settings != json.end() && settings->is_object()) {
        out.settings = settings->dump();
    }
    return true;
}

bool CharacterWrite(int character, const Character &character_data) {
    if (character <= 0) {
        return false;
    }
    Json json;
    json["name"] = character_data.name;
    Json settings = Json::parse(character_data.settings, nullptr, false);
    json["settings"] = settings.is_object() ? std::move(settings) : Json::object();
    return WriteJson(CharacterDirectory(character) / "character.json", json);
}

Character &NewCharacter() {
    return g_new_character;
}

bool CharacterEnsure() {
    std::error_code error;
    if (g_character_in_play > 0) {
        // Its folder, made again if it's gone (or never was: a character put in play by hand, as tests do), with a character.json.
        fs::create_directories(CharacterDirectory(g_character_in_play), error);
        if (!error && !fs::exists(CharacterDirectory(g_character_in_play) / "character.json", error)) {
            CharacterWrite(g_character_in_play, Character{}); // Not the last New Game's: this one's own aren't known here.
        }
        return fs::is_directory(CharacterDirectory(g_character_in_play), error);
    }
    fs::create_directories(CharactersRoot(), error);
    if (error) {
        return false;
    }
    // The first free number, claimed by making its folder: one another copy took moves on to the next.
    std::vector<int> taken = CharacterNumbers();
    for (int attempt = 0; attempt < 100; ++attempt) {
        int number = 1;
        for (const int used : taken) {
            if (used != number) {
                break;
            }
            ++number;
        }
        const FilesResult made = FilesCreateDirectory(CharacterDirectory(number));
        if (made == FilesResult::kWritten) {
            if (!CharacterWrite(number, g_new_character)) {
                std::println(stderr, "characters: could not write {}", PathsDisplay(CharacterDirectory(number) / "character.json"));
            }
            g_character_in_play = number;
            return true;
        }
        if (made == FilesResult::kFailed) {
            return false;
        }
        taken.insert(std::ranges::upper_bound(taken, number), number);
    }
    return false;
}

int LastCharacter() {
    const Json json = Json::parse(ReadText(CharactersStatePath()), nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        return 0;
    }
    const auto last = json.find("last_character");
    if (last == json.end() || !last->is_number_integer()) {
        return 0;
    }
    const auto value = last->get<long long>();
    return value > 0 && value <= kMaxCharacter ? static_cast<int>(value) : 0;
}

bool SetLastCharacter(int character) {
    if (character <= 0) {
        return false;
    }
    Json json;
    json["last_character"] = character;
    return WriteJson(CharactersStatePath(), json);
}

// Made as a move begins, naming the character it moves into, and taken away once it's done: an interrupted one is finished into that same
// character at the next start.
fs::path MovingMarker() {
    return CharactersRoot() / "moving.json";
}

int MovingInto() {
    const Json json = Json::parse(ReadText(MovingMarker()), nullptr, false);
    const auto into = json.is_object() ? json.find("into") : json.end();
    if (!json.is_object() || into == json.end() || !into->is_number_integer()) {
        return 0;
    }
    const auto value = into->get<long long>();
    return value > 0 && value <= kMaxCharacter ? static_cast<int>(value) : 0;
}

bool CharactersMigrate(std::string &error) {
    std::error_code   code;
    std::vector<fs::path> legacy;
    for (const fs::directory_entry &entry : fs::directory_iterator(SaveTopRoot(), code)) {
        const std::string name = NameOf(entry.path());
        const bool        save_folder = entry.is_directory(code) && (SaveSlotFileNo(name) >= 0 || name == "autosave");
        const bool        state = name == "state.json" && entry.is_regular_file(code);
        if (save_folder || state) {
            legacy.push_back(entry.path());
        }
    }
    if (legacy.empty()) {
        fs::remove(MovingMarker(), code);
        return true;
    }
    // The first move, or one interrupted, goes to character 1; saves of the old kind turning up after that (from an older copy of the game,
    // or copied in) are a game of their own: a new character, not mixed into one.
    int target_number = MovingInto();
    if (target_number == 0) {
        target_number = 1;
        for (const int used : CharacterNumbers()) {
            if (used != target_number) {
                break;
            }
            ++target_number;
        }
    }
    const fs::path target = CharacterDirectory(target_number);
    fs::create_directories(target, code);
    if (code) {
        error = std::format("could not make {}", PathsDisplay(target));
        return false;
    }
    Json marker;
    marker["into"] = target_number;
    WriteJson(MovingMarker(), marker);
    if (!fs::exists(target / "character.json", code)) {
        CharacterWrite(target_number, Character{});
    }
    bool moved_all = true;
    bool failed = false; // A move that failed, as against a name taken: left to the next start, into this same character.
    for (const fs::path &from : legacy) {
        const fs::path to = target / from.filename();
        if (fs::exists(to, code)) {
            error += std::format("{}{} is already in {}", error.empty() ? "" : "; ", NameOf(from), PathsDisplay(target));
            moved_all = false;
            continue;
        }
        fs::rename(from, to, code);
        if (code) {
            error += std::format("{}could not move {}", error.empty() ? "" : "; ", PathsDisplay(from));
            moved_all = false;
            failed = true;
        }
    }
    if (LastCharacter() == 0) {
        SetLastCharacter(target_number);
    }
    // Done with all it could move: a save whose name was taken stays, said, and is a character of its own at the next start; one that
    // couldn't be moved (a folder held open a moment) is tried again into this character.
    if (!failed) {
        fs::remove(MovingMarker(), code);
    }
    return moved_all;
}

void CharactersStart() {
    std::string error;
    if (!CharactersMigrate(error)) {
        std::println(stderr, "characters: saves from before characters not all moved into character 1: {}", error);
    }
    const int last = LastCharacter();
    std::error_code code;
    SetCharacterInPlay(last > 0 && fs::is_directory(CharacterDirectory(last), code) ? last : 0);
}

} // namespace dc::save
