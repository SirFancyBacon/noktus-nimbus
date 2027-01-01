// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "tags/tags.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "enemies/species.hpp"
#include "fishing/framework.hpp"
#include "item/framework.hpp"
#include "platform/datapacks.hpp"
#include "platform/native_config.hpp"
#include "platform/vfs.hpp"

namespace dc::tags {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr native_config::Kind kKind{.name = "tag"};
constexpr std::string_view    kFolder = "tags";

// What the documents gave a tag, before its includes are expanded and its IDs checked.
struct Given {
    std::string value; /**< An ID, or "#" and a tag's ID. */
    bool        optional = false;
    std::string source; /**< The document that gave it. */
};

struct Raw {
    Of                 of = Of::Item;
    std::vector<Given> values;
    bool               published = false;
};

std::map<std::string, Raw, std::less<>>                      g_raw;
std::map<std::string, std::vector<std::string>, std::less<>> g_members;
std::map<std::string, std::unordered_set<int>, std::less<>>  g_item_numbers; // An item tag's members by number, for the rules.

bool ValidTagId(std::string_view id) {
    static const std::regex pattern("^[a-z0-9_]+:[a-z0-9_]+(/[a-z0-9_]+)*$");
    return std::regex_match(id.begin(), id.end(), pattern);
}

std::string_view OfName(Of of) {
    return of == Of::Item ? "item" : of == Of::Monster ? "monster"
                                                       : "fish";
}

Of OfFrom(const Json &value) {
    if (value == "item") {
        return Of::Item;
    }
    if (value == "species" || value == "monster") { // species, as script attachments name them; monster, as tags did first
        return Of::Monster;
    }
    if (value == "fish") {
        return Of::Fish;
    }
    throw std::runtime_error(std::format("of must be item, species (or monster) or fish, not {}", value.dump()));
}

// Whether a loaded item or species of the kind has the ID.
bool Exists(Of of, std::string_view id) {
    switch (of) {
        case Of::Item:
            return item::Find(id) != nullptr;
        case Of::Monster:
            return enemies::SpeciesEntry(id) >= 0;
        case Of::Fish:
            return fishing::FindSpecies(id) != nullptr;
    }
    return false;
}

// The game's own tags: each of the items' traits (docs/ITEM_FRAMEWORK.md, "Traits"), its items in number order.
void Publish() {
    const auto publish = [](std::string_view name, const std::vector<const item::Def *> &items) {
        Raw raw{.of = Of::Item, .published = true};
        for (const item::Def *item : items) {
            raw.values.push_back({.value = item->id, .source = "the game"});
        }
        g_raw[std::format("vanilla:trait/{}", name)] = std::move(raw);
    };
    publish("consumable", item::With<item::Consumable>());
    publish("throwable", item::With<item::Throwable>());
    publish("kept", item::With<item::Kept>());
    publish("quick_slot", item::With<item::QuickSlot>());
    publish("attachment", item::With<item::Attachment>());
    publish("weapon", item::With<item::Weapon>());
    publish("bait", item::With<item::Bait>());
    publish("rod", item::With<item::Rod>());
    publish("fish", item::With<item::Fish>());
    publish("sellable", item::With<item::Sellable>());
    publish("key_item", item::With<item::KeyItem>());
    publish("quest_item", item::With<item::QuestItem>());
    publish("dungeon_key", item::With<item::DungeonKey>());
}

// A document's list of values: IDs, or references to tags.
std::vector<std::string> Values(const Json &document, const char *key) {
    if (!document.contains(key)) {
        return {};
    }
    const Json              &list = native_config::Array(document, key);
    std::vector<std::string> out;
    for (const Json &value : list) {
        if (!value.is_string()) {
            throw std::runtime_error(std::format("{} must hold IDs and #tags, not {}", key, value.dump()));
        }
        const std::string &text = value.get_ref<const std::string &>();
        const bool         valid = text.starts_with('#') ? ValidTagId(std::string_view(text).substr(1)) : item::ValidId(text);
        if (!valid) {
            throw std::runtime_error(std::format("{} holds {}, which is neither namespace:name nor #namespace:name", key, value.dump()));
        }
        out.push_back(text);
    }
    return out;
}

void Read(const std::string &file, native_config::Changes &changes) {
    native_config::ReadEach(std::format("{}/{}", kFolder, file), kKind, [&](const Json &document, std::string_view source) {
        const Json &id_value = native_config::At(document, "id");
        if (!id_value.is_string() || !ValidTagId(id_value.get_ref<const std::string &>())) {
            throw std::runtime_error(std::format("id {} must be namespace:name (with / between a name's parts)", id_value.dump()));
        }
        const std::string id = id_value.get<std::string>();
        std::string       named = id;
        std::ranges::replace(named, ':', '.');
        std::ranges::replace(named, '/', '.');
        std::string stem = std::filesystem::path(file).stem().string();
        std::ranges::transform(stem, stem.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (stem != named) {
            throw std::runtime_error(std::format("a tag's file must be named for its ID: {} is {}.json", id, named));
        }
        const Of of = OfFrom(native_config::At(document, "of"));
        bool     replace = false;
        if (document.contains("replace")) {
            const Json &value = native_config::At(document, "replace");
            if (!value.is_boolean()) {
                throw std::runtime_error("replace must be true or false");
            }
            replace = value.get<bool>();
        }
        const std::vector<std::string> values = Values(document, "values");
        const std::vector<std::string> optional = Values(document, "optional");
        native_config::NoteUnknown(document, {"schema_version", "kind", "id", "of", "replace", "values", "optional"});

        const auto found = g_raw.find(id);
        if (id.starts_with("vanilla:")) {
            // The game's own namespace, as for items and fish: a later version may publish a tag of any name in it. A pack may add to
            // the traits' tags, which the game's rules ask (docs/DOCUMENTS.md, "Tags"), but never take the game's members out.
            if (found == g_raw.end() || !found->second.published) {
                throw std::runtime_error(std::format("{}: vanilla: is the game's own; name the tag in your pack's namespace (it may include #vanilla: tags)", id));
            }
            if (replace) {
                throw std::runtime_error(std::format("{}: a pack adds to the game's tags; it can't replace them", id));
            }
        }
        if (found != g_raw.end() && found->second.of != of) {
            throw std::runtime_error(std::format("{} groups {}s, not {}s", id, OfName(found->second.of), OfName(of)));
        }
        Raw tag = found != g_raw.end() ? found->second : Raw{.of = of};
        if (replace) {
            tag.values.clear();
        }
        for (const std::string &value : values) {
            tag.values.push_back({.value = value, .source = std::string(source)});
        }
        for (const std::string &value : optional) {
            tag.values.push_back({.value = value, .optional = true, .source = std::string(source)});
        }
        Json given = Json::array();
        for (const Given &value : tag.values) {
            given.push_back(value.value);
        }
        const std::string part = std::format("tag {}", id);
        if (replace) {
            changes.Set(part, given);
        } else {
            changes.Edit(part);
        }
        g_raw[id] = std::move(tag);
        changes.Commit();
    });
}

// Each tag's members: its includes expanded in their place, IDs no loaded thing has said (unless optional) and left out, each once.
void Resolve() {
    // Each tag worked out on its own, from scratch (start-up, a few tags): one inside a loop gets the same members whichever tag the
    // loop is first met from. Each mistake said once.
    std::set<std::string> said;
    const auto            report = [&said](const std::string &source, std::string message) {
        if (said.insert(source + message).second) {
            native_config::Report(source, message);
        }
    };
    std::set<std::string, std::less<>>                                   visiting;
    std::function<void(const std::string &, std::vector<std::string> &)> gather = [&](const std::string &id, std::vector<std::string> &out) {
        const Raw &raw = g_raw.at(id);
        visiting.insert(id);
        for (const Given &given : raw.values) {
            if (given.value.starts_with('#')) {
                const std::string included = given.value.substr(1);
                const auto        target = g_raw.find(included);
                if (target == g_raw.end() || target->second.of != raw.of) {
                    if (!given.optional) {
                        report(given.source, std::format("{}: no tag of {}s is {}; left out", id, OfName(raw.of), included));
                    }
                } else if (visiting.contains(included)) {
                    report(given.source, std::format("{}: including {} makes a loop; left out", id, included));
                } else {
                    gather(included, out);
                }
                continue;
            }
            if (!Exists(raw.of, given.value)) {
                if (!given.optional) {
                    report(given.source, std::format("{}: no {} is {}; left out", id, OfName(raw.of), given.value));
                }
                continue;
            }
            if (std::ranges::find(out, given.value) == out.end()) {
                out.push_back(given.value);
            }
        }
        visiting.erase(id);
    };
    for (const auto &[id, raw] : g_raw) {
        std::vector<std::string> out;
        gather(id, out);
        if (raw.of == Of::Item) {
            std::unordered_set<int> &numbers = g_item_numbers[id];
            for (const std::string &member : out) {
                numbers.insert(item::Find(member)->number);
            }
        }
        g_members[id] = std::move(out);
    }
}

} // namespace

void Clear() {
    g_raw.clear();
    g_members.clear();
    g_item_numbers.clear();
}

void Load() {
    Clear();
    Publish();
    native_config::Changes changes;
    for (const std::string &file : platform::datapacks::Members(std::format("gameplay/{}", kFolder))) {
        if (vfs::FoldKey(file).ends_with(".json")) {
            Read(file, changes);
        }
    }
    Resolve();
}

bool IsReference(const Json &value) {
    return value.is_string() && value.get_ref<const std::string &>().starts_with('#');
}

const std::vector<std::string> *Members(std::string_view id, Of of) {
    const auto raw = g_raw.find(id);
    if (raw == g_raw.end() || raw->second.of != of) {
        return nullptr;
    }
    const auto found = g_members.find(id);
    return found != g_members.end() ? &found->second : nullptr;
}

const std::unordered_set<int> *ItemNumbers(std::string_view id) {
    const auto found = g_item_numbers.find(id);
    return found != g_item_numbers.end() ? &found->second : nullptr;
}

Json Expand(const Json &list, Of of, std::string_view where) {
    const auto expand = [&](const Json &array) {
        Json out = Json::array();
        for (const Json &value : array) {
            if (!IsReference(value)) {
                out.push_back(value);
                continue;
            }
            const std::string_view          id = std::string_view(value.get_ref<const std::string &>()).substr(1);
            const std::vector<std::string> *members = Members(id, of);
            if (members == nullptr) {
                throw std::runtime_error(std::format("{} names #{}, which is no tag of {}s", where, id, OfName(of)));
            }
            for (const std::string &member : *members) {
                // A floor's list loads each species once, so a tag's species already listed isn't put in again; lists whose copies
                // count (a box list, where an item listed twice is drawn twice as often) take every one.
                if (of != Of::Monster || std::ranges::find(out, Json(member)) == out.end()) {
                    out.push_back(member);
                }
            }
        }
        return out;
    };
    if (list.is_array()) {
        return expand(list);
    }
    if (list.is_object() && (list.contains("add") || list.contains("remove"))) {
        Json out = list;
        for (const char *key : {"add", "remove"}) {
            if (list.contains(key) && list[key].is_array()) {
                out[key] = expand(list[key]);
            }
        }
        return out;
    }
    return list;
}

} // namespace dc::tags
