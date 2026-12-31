#pragma once

#include <filesystem>
#include <string_view>

namespace dc::enemies {

/**
 * Reads the species' stats (docs/ENEMIES.md, "Stats"): gameplay/enemies/species.json (kind enemy_species), every species' stats
 * whole, then each pack's species.patch.json (kind enemy_species_patch) over it, the lowest priority's first, each whole or not at all;
 * the result goes into retail's monster table (MonstorTable), which every monster is made from. A species' model, script, kind and name
 * stay as compiled. Each call starts again from the table as compiled, so it can be called again as the packs change.
 */
void LoadSpeciesStats();

/**
 * Throws where a custom species' stats (docs/ENEMIES.md, "Custom species": the species document's fields, each optional, poise among them)
 * can't stand over its base's, the retail species base.
 */
void CheckCustomStats(std::string_view stats, int base);

/**
 * Writes gameplay/enemies/species.json, every species' stats as compiled, under directory; false where it can't.
 */
bool ExportSpeciesStats(const std::filesystem::path &directory);

} // namespace dc::enemies
