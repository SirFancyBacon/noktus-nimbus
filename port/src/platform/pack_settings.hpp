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

} // namespace dc::platform::datapacks
