#pragma once

#include <string>
#include <vector>

/**
 * What quests ask of combat, kept in the quest's own numbers as fishing's are (fishing/quests.hpp): each helper follows the kills
 * (vanilla:combat.monster_killed's after handlers) from when it's called, as the quest is registered.
 */
namespace dc::combat {

/**
 * Adds 1 to quest's var for each kill of a monster of species (table entries; any when empty) while the quest is at one of while_at's
 * stages (any when empty).
 */
void CountKills(std::string quest, std::string var, std::vector<int> species = {}, std::vector<std::string> while_at = {});

} // namespace dc::combat
