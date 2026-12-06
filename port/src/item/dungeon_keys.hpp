#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <string>

#include "item/framework.hpp"

namespace dc::item {

/**
 * The dungeon keys by item ID, and the file they were read from, as the log names it.
 */
struct DungeonKeys {
    std::map<std::string, DungeonKey, std::less<>> keys;
    std::string                                    source;
};

/**
 * The dungeon keys from gameplay/items/dungeon_keys.json: the highest-priority usable document, then the
 * data's own, or as compiled. Load gives each item its DungeonKey trait, and reports an ID no loaded item
 * has, naming source.
 */
DungeonKeys LoadDungeonKeys();

/**
 * Writes gameplay/items/dungeon_keys.json as compiled under directory. False when it cannot be written.
 */
bool ExportDungeonKeys(const std::filesystem::path &directory);

} // namespace dc::item
