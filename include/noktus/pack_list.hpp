#pragma once

// Which packs the game turns on by itself for a player who already has a list of their own (docs/ITEM_FRAMEWORK.md,
// "Datapacks"). The game's own list, assets/datapacks/datapacks.json, names the packs on by default; until a player writes
// datapacks/datapacks.json it alone counts. After that the player's list counts, but a pack the game newly ships on by default
// is turned on for them once, before their own packs as on a fresh setup, so theirs still win over it. Their list records the
// defaults it has been offered ("defaults_seen", which the launcher writes as it saves the list), so a default they turn off
// stays off; one since dropped from the game's list stays recorded, and isn't offered again should it come back. A list
// written before lists recorded that has been offered the defaults the game's own list names in
// "defaults_seen_by_older_lists", or every default if it names none. The game and the launcher both ask this, so the launcher
// shows what the game loads.

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace noktus::packs {

/**
 * The strings of a document's list at `key`, in order; empty where it has none or the list holds anything else.
 */
inline std::vector<std::string> NamesAt(const nlohmann::json &document, const char *key) {
    std::vector<std::string> names;
    const auto               found = document.is_object() ? document.find(key) : document.end();
    if (found == document.end() || !found->is_array()) {
        return names;
    }
    for (const nlohmann::json &entry : *found) {
        if (!entry.is_string()) {
            return {};
        }
        names.push_back(entry.get<std::string>());
    }
    return names;
}

/**
 * The game's defaults (its own list's load_order) a player's list hasn't been offered and doesn't name, in the game's order:
 * the packs to turn on for that player, before those their list names (the lowest priority, as on a fresh setup).
 */
inline std::vector<std::string> NewDefaults(const nlohmann::json &player, const nlohmann::json &shipped) {
    const std::vector<std::string> defaults = NamesAt(shipped, "load_order");
    const std::vector<std::string> listed = NamesAt(player, "load_order");
    std::vector<std::string>       seen;
    if (player.is_object() && player.contains("defaults_seen")) {
        seen = NamesAt(player, "defaults_seen");
    } else if (shipped.is_object() && shipped.contains("defaults_seen_by_older_lists")) {
        seen = NamesAt(shipped, "defaults_seen_by_older_lists");
    } else {
        seen = defaults;
    }
    std::vector<std::string> added;
    for (const std::string &pack : defaults) {
        if (std::ranges::find(seen, pack) == seen.end() && std::ranges::find(listed, pack) == listed.end() &&
            std::ranges::find(added, pack) == added.end()) {
            added.push_back(pack);
        }
    }
    return added;
}

/**
 * What a player's list records as offered once it is saved: what it had seen, then the game's defaults now.
 */
inline std::vector<std::string> DefaultsSeen(const nlohmann::json &player, const nlohmann::json &shipped) {
    std::vector<std::string> seen;
    if (player.is_object() && player.contains("defaults_seen")) {
        seen = NamesAt(player, "defaults_seen");
    } else if (shipped.is_object() && shipped.contains("defaults_seen_by_older_lists")) {
        seen = NamesAt(shipped, "defaults_seen_by_older_lists");
    }
    for (const std::string &pack : NamesAt(shipped, "load_order")) {
        if (std::ranges::find(seen, pack) == seen.end()) {
            seen.push_back(pack);
        }
    }
    return seen;
}

} // namespace noktus::packs
