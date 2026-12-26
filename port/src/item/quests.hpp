#pragma once

#include <string>
#include <vector>

/**
 * What quests ask of the items picked up and used, kept in the quest's own numbers as the kills are (combat/quests.hpp): each
 * helper follows the pickups or the uses (vanilla:item.pickup's and vanilla:item.use's after handlers) from when it's called, as
 * the quest is registered.
 */
namespace dc::item {

/**
 * Adds to quest's var each item picked up (its count: a town box may give several) that is one of items (item numbers; any when
 * empty), while the quest is at one of while_at's stages (any when empty).
 */
void CountPickups(std::string quest, std::string var, std::vector<int> items = {}, std::vector<std::string> while_at = {});

/**
 * Adds 1 to quest's var for each item used (vanilla:item.use's after half: from a menu or a quick slot, once its item is spent)
 * that is one of items (item numbers; any when empty), while the quest is at one of while_at's stages (any when empty).
 */
void CountUses(std::string quest, std::string var, std::vector<int> items = {}, std::vector<std::string> while_at = {});

} // namespace dc::item
