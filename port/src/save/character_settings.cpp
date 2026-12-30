#include "save/character_settings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <map>
#include <print>
#include <string>

#include "item/host.hpp"
#include "platform/config.hpp"
#include "platform/mod_report.hpp"
#include "platform/pack_settings.hpp"
#include "qol/features.hpp"
#include "save/characters.hpp"

namespace dc::save {

namespace {

using Json = nlohmann::json;

// What the documents were last read with, for the packs' character settings that set them: by key, as JSON text.
std::map<std::string, std::string> g_read_with;

// The packs' character settings that set documents (not live ones, which the game asks where it needs them).
std::vector<std::string> DocumentKeys() {
    std::vector<std::string> keys;
    for (const platform::datapacks::PackSettings &pack : platform::datapacks::Settings()) {
        for (const noktus::packs::Setting &setting : pack.settings) {
            if (setting.character && !setting.live) {
                keys.push_back(std::format("packs.{}.{}", pack.id, setting.id));
            }
        }
    }
    return keys;
}

// Settings the player never chose are absent from config.json; a character keeps each of its pack settings' values whatever it is, the
// default too, so it doesn't follow the player's later choice.
std::string Completed(const std::string &values_text) {
    Json values = Json::parse(values_text, nullptr, false);
    if (!values.is_object()) {
        values = Json::object();
    }
    for (const platform::datapacks::PackSettings &pack : platform::datapacks::Settings()) {
        for (const noktus::packs::Setting &setting : pack.settings) {
            const std::string key = std::format("packs.{}.{}", pack.id, setting.id);
            if (setting.character && !values.contains(key)) {
                values[key] = setting.fallback;
            }
        }
    }
    return values.dump();
}

// The values those keys have in play now.
std::map<std::string, std::string> DocumentValues() {
    std::map<std::string, std::string> values;
    const Json                         now = Json::parse(platform::ConfigCharacterValuesInPlay());
    for (const std::string &key : DocumentKeys()) {
        values[key] = now.contains(key) ? now[key].dump() : std::string();
    }
    return values;
}

// The documents read again where what their settings give them changed since they were last read.
void RereadDocuments() {
    std::map<std::string, std::string> now = DocumentValues();
    if (now == g_read_with) {
        return;
    }
    g_read_with = std::move(now);
    platform::datapacks::RefreshChosen();
    qol::Load();
    item::ReapplyVanillaTables();
}

// Options changed a character key: the character in play keeps it (one not yet saved, in what its first save writes).
void KeepInCharacter() {
    const std::string values = Completed(platform::ConfigCharacterValues());
    if (const int character = CharacterInPlay(); character > 0) {
        Character kept;
        CharacterRead(character, kept);
        kept.settings = values;
        if (!CharacterWrite(character, kept)) {
            std::println(stderr, "characters: could not keep character {}'s settings", character);
        }
    } else {
        NewCharacter().settings = values;
    }
    RereadDocuments();
}

// Whether value is one a character key can take: a pack setting's as its manifest says, a game option's as config.json writes it.
bool KeyAccepts(const std::string &key, const Json &value) {
    if (key.starts_with("packs.")) {
        for (const platform::datapacks::PackSettings &pack : platform::datapacks::Settings()) {
            for (const noktus::packs::Setting &setting : pack.settings) {
                if (key == std::format("packs.{}.{}", pack.id, setting.id)) {
                    return noktus::packs::SettingAccepts(setting, value);
                }
            }
        }
        return false;
    }
    // The game's own, as config.json writes them (platform/config.cpp).
    if (key == "game.element_quick_select") {
        return value.is_boolean();
    }
    if (key == "input.controls") {
        return value == "type_a" || value == "type_b";
    }
    if (key == "input.camera") {
        return value == "original" || value == "modern";
    }
    return false;
}

// The packs' holds (their manifests' "holds"), checked: only a character's settings, at a value each can take; two packs holding one key
// at different values a conflict, the later winning. Each one left out is said.
void TakeHolds() {
    Json                               values = Json::object();
    std::map<std::string, std::string> holders;
    std::map<std::string, platform::datapacks::Hold> winners;
    const std::vector<std::string>    &keys = platform::ConfigCharacterKeys();
    for (const platform::datapacks::Hold &hold : platform::datapacks::Holds()) {
        std::string why;
        if (!std::ranges::contains(keys, hold.key)) {
            why = std::format("holds {}, which isn't one of a character's settings (only those can be held); left out", hold.key);
        } else if (!KeyAccepts(hold.key, hold.value)) {
            why = std::format("holds {} at {}, which it can't take; left out", hold.key, hold.value.dump());
        }
        if (!why.empty()) {
            std::println(stderr, "datapacks: {}: {}", hold.where, why);
            platform::mod_report::Add(platform::mod_report::Kind::Problem, hold.where, why);
            continue;
        }
        if (const auto earlier = winners.find(hold.key); earlier != winners.end() && earlier->second.value != hold.value) {
            const std::string message = std::format("{} and {} both hold {}; {}'s is used", earlier->second.name, hold.name, hold.key, hold.name);
            std::println(stderr, "datapacks: {}", message);
            platform::mod_report::AddConflict(hold.key, {.source = earlier->second.where, .value = earlier->second.value.dump()},
                                              {.source = hold.where, .value = hold.value.dump()}, message);
        }
        winners.insert_or_assign(hold.key, hold);
        values[hold.key] = hold.value;
        holders[hold.key] = hold.name;
    }
    platform::ConfigSetHolds(values.dump(), std::move(holders));
}

} // namespace

std::vector<std::string> CoreCharacterKeys() {
    return {"game.element_quick_select", "input.controls", "input.camera"};
}

void CharacterSettingsStart() {
    std::vector<std::string> keys = CoreCharacterKeys();
    for (std::string &key : platform::datapacks::CharacterSettingKeys()) {
        keys.push_back(std::move(key));
    }
    platform::ConfigSetCharacterKeys(std::move(keys));
    platform::ConfigSetCharacterHook(KeepInCharacter);
    TakeHolds();
    g_read_with = DocumentValues(); // As the packs' documents were read at start-up.
}

void ApplyCharacterSettings(std::string_view settings) {
    platform::ConfigApplyCharacter(settings);
    RereadDocuments();
}

void BeginNewCharacter() {
    ClearCharacterSettings();
    SetCharacterInPlay(0);
    NewCharacter() = Character{};
    NewCharacter().settings = CharacterSettingsNow();
    ApplyCharacterSettings(NewCharacter().settings);
}

void ClearCharacterSettings() {
    platform::ConfigClearCharacter();
    RereadDocuments();
}

std::string CharacterSettingsNow() {
    return Completed(platform::ConfigCharacterValues());
}

std::string CharacterSettingsOf(int character) {
    if (character <= 0) {
        return NewCharacter().settings;
    }
    Character read;
    CharacterRead(character, read);
    return read.settings;
}

} // namespace dc::save
