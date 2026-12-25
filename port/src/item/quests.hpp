#pragma once

#include <string>
#include <vector>

/**
 * What quests ask of the items picked up, kept in the quest's own numbers as the kills are (combat/quests.hpp): each helper follows
 * the pickups (vanilla:item.pickup's after handlers) from when it's called, as the quest is registered.
 */
namespace dc::item {

/**
 * Adds to quest's var each item picked up (its count: a town box may give several) that is one of items (item numbers; any when
 * empty), while the quest is at one of while_at's stages (any when empty).
 */
void CountPickups(std::string quest, std::string var, std::vector<int> items = {}, std::vector<std::string> while_at = {});

} // namespace dc::item
