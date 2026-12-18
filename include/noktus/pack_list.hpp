#pragma once

// Which packs the game turns on by itself for a player who already has a list of their own (docs/ITEM_FRAMEWORK.md,
// "Datapacks"). The game's own list, assets/datapacks/datapacks.json, names the packs on by default; until a player writes
// datapacks/datapacks.json it alone counts. After that the player's list counts, but a pack the game newly ships on by default
// is turned on for them once, before their own packs as on a fresh setup, so theirs still win over it. Their list records the
// defaults it has been offered ("defaults_seen", which the launcher writes as it saves the list), so a default they turn off
// stays off; one since dropped from the game's list stays recorded, and isn't offered again should it come back. A list
// written before lists recorded that has been offered the defaults the game's own list names in
// "defaults_seen_by_older_lists", or every default if it names none. A pack the game renames is read by its new name in the
// player's list (WithRenames), and a folder of the game's by the old name, left by an older copy, isn't listed (RenamedAway).
// The game and the launcher both ask this, so the launcher shows what the game loads.

#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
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
 * A player's list with each pack the game has renamed (its own list's "renamed": {"old folder": "new folder"}) named as it is
 * now, in its place, in its load_order and its defaults_seen, each name once. A list that named the old folder keeps the pack
 * where it was, and one that had seen it has seen the new one. An old name the player has a folder of their own by (`own`: their
 * datapacks folder holds one, as a copy for trying changes to the game's pack) is theirs, and stays as it is.
 */
inline nlohmann::json WithRenames(nlohmann::json player, const nlohmann::json &shipped,
                                  const std::function<bool(const std::string &)> &own = {}) {
    const auto renamed = shipped.is_object() ? shipped.find("renamed") : shipped.end();
    if (!player.is_object() || renamed == shipped.end() || !renamed->is_object()) {
        return player;
    }
    for (const char *key : {"load_order", "defaults_seen"}) {
        const auto list = player.find(key);
        if (list == player.end() || !list->is_array()) {
            continue;
        }
        nlohmann::json now = nlohmann::json::array();
        for (const nlohmann::json &entry : *list) {
            nlohmann::json name = entry;
            if (entry.is_string()) {
                if (const auto to = renamed->find(entry.get<std::string>());
                    to != renamed->end() && to->is_string() && !(own && own(entry.get<std::string>()))) {
                    name = *to;
                }
            }
            if (std::ranges::find(now, name) == now.end()) {
                now.push_back(std::move(name));
            }
        }
        *list = std::move(now);
    }
    return player;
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

/**
 * Whether a folder by this name among the game's own packs is one the game has renamed (its own list's "renamed" names it as
 * an old name): left behind by an older copy unpacked over this one, it isn't one of the game's packs now, and a list naming it
 * loads the new one.
 */
inline bool RenamedAway(const nlohmann::json &shipped, const std::string &folder) {
    const auto renamed = shipped.is_object() ? shipped.find("renamed") : shipped.end();
    return renamed != shipped.end() && renamed->is_object() && renamed->contains(folder);
}

} // namespace noktus::packs
