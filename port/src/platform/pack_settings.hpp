#pragma once

/**
 * @file
 * Pack settings (docs/DOCUMENTS.md, "Pack settings"): what a loaded pack lets the player choose (its modpack.json's settings), and
 * what the player's choices write into its documents as they're read (native_config). The datapacks layer keeps them as packs load.
 */

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

#include "noktus/pack_manifest.hpp"

namespace dc::platform::datapacks {

/** A loaded pack's settings (docs/DOCUMENTS.md, "Pack settings"), for the Options' Mods page. */
struct PackSettings {
    std::string                         id;   /**< The pack's ID: config.json's packs.<id>. */
    std::string                         name; /**< As its manifest names it. */
    std::vector<noktus::packs::Setting> settings;
};

/** The loaded packs that offer settings, in their load order (the lowest priority first). */
const std::vector<PackSettings> &Settings();

/** A field of a pack's document a setting writes, and the value it writes there. */
struct SettingField {
    std::string    setting; /**< The setting's ID, for what's said. */
    std::string    field;   /**< A JSON pointer. */
    nlohmann::json value;
};

/**
 * What the pack settings write into the document read from file (a pack's file as the log names it): for each setting of that pack that
 * sets it, the player's choice from config.json where the setting takes it, else its default. Nothing for a file of no pack's.
 */
std::vector<SettingField> SettingsFor(std::string_view file);

/**
 * A setting's value now, as its documents would be given it (a choice's value, a switch's true or false, a number): the player's choice from
 * config.json where the setting takes it, else its default. For a live setting (`"live": true`), read where the game asks it; null where no
 * loaded pack `pack` offers setting `setting`.
 */
nlohmann::json SettingNow(std::string_view pack, std::string_view setting);

/** A setting a loaded pack holds (its manifest's "holds"), as it gave it: checked against the character settings as they're begun. */
struct Hold {
    std::string    pack;  /**< The pack's ID. */
    std::string    name;  /**< As its manifest names it. */
    std::string    where; /**< Its folder as the log names it, for what's said. */
    std::string    key;   /**< A config key: game.element_quick_select, packs.<pack>.<setting>. */
    nlohmann::json value;
};

/** The settings the loaded packs hold, in their load order (the lowest priority first: a later one holding a key too wins). */
const std::vector<Hold> &Holds();

/** Whether a pack's character setting may set the document (a path from its folder): one the game reads again as a character loads. */
bool CharacterDocument(std::string_view document);

/** The loaded packs' character settings (`"character": true`), as config.json keys: packs.<pack>.<setting>. */
std::vector<std::string> CharacterSettingKeys();

/**
 * Takes the settings in play (config.json's, or a character's laid over them) as the ones documents read from now on are given: before
 * documents are read again for a character (save/character_settings.hpp).
 */
void RefreshChosen();

} // namespace dc::platform::datapacks
