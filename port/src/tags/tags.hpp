#pragma once

/**
 * @file
 * Tags (docs/DOCUMENTS.md, "Tags"): named groups of items, monster species or fish species that any pack can add to, which documents name
 * instead of listing IDs (`#mypack:gems`). A tag is a document, gameplay/tags/<id with ':' and '/' as '.'>.json, kind `tag`; every pack's
 * file of one tag is merged in load order, `replace` throwing away what earlier ones gave. The game publishes the items' traits as tags of
 * its own (`vanilla:trait/rod` and the rest), read-only.
 */

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace dc::tags {

/** What a tag groups. */
enum class Of {
    Item,
    Monster,
    Fish
};

/** Reads every pack's tags, after the items and the fish species (the IDs they name), before the documents that name tags. */
void Load();

/** Forgets every tag. */
void Clear();

/** Whether value is a reference to a tag: a string "#namespace:name". */
bool IsReference(const nlohmann::json &value);

/**
 * A tag's members, by ID, in the order its documents gave them (includes in their place, each ID once), or null for no such tag. Every
 * member is one a loaded item or species has.
 */
const std::vector<std::string> *Members(std::string_view id, Of of);

/**
 * An item tag's members by number, for the game's rules (item::KindIs), or null for no item tag of that ID (or before Load).
 */
const std::unordered_set<int> *ItemNumbers(std::string_view id);

/**
 * A document's list with each tag reference in it replaced by the tag's members, in their order; the rest as it was. A list given as an
 * object (a patch's {"add": [...], "remove": [...]}) has both lists expanded. Anything else comes back as it was. Throws
 * std::runtime_error, naming where, for a reference to no tag of this kind.
 */
nlohmann::json Expand(const nlohmann::json &list, Of of, std::string_view where);

} // namespace dc::tags
