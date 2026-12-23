// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/loot.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "dungeonparts.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "platform/native_config.hpp"
#include "platform/paths.hpp"
#include "quest/documents.hpp"
#include "tags/tags.hpp"
#include "world/ids.hpp"

namespace dc::dungeon {

using namespace dc::game;
using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char *kPath = "dungeon/loot.json";
constexpr const char *kPatchPath = "dungeon/loot.patch.json";
constexpr native_config::Kind kKind{.name = "dungeon_loot"};
constexpr native_config::Kind kPatchKind{.name = "dungeon_loot_patch"};
constexpr int         kDungeons = 7;
// Retail's lists: the first dungeon's floors have four rows, every other three, each ended by floor -1.
constexpr int kMostRows = 4;
constexpr int kRateCount = 385;

std::array<DungeonLoot, kDungeons> g_loot;

// The tables as compiled: dungeonparts.cpp's lists, seven dungeons and then their back floors.
std::array<DungeonLoot, kDungeons> Compiled() {
    std::array<DungeonLoot, kDungeons> loot;
    for (int dungeon = 0; dungeon < kDungeons; dungeon++) {
        DungeonLoot  &out = loot[dungeon];
        std::set<int> drawn;
        for (int back = 0; back < 2; back++) {
            const ITEM_PUT_SET *rows = ItemPutListPtr[dungeon + (back * kDungeons)];
            for (int row = 0; row < kMostRows && rows[row].floor != -1; row++) {
                ChestList list{.floor = rows[row].floor};
                list.items.assign(rows[row].item, rows[row].item + rows[row].item_count);
                drawn.insert(list.items.begin(), list.items.end());
                out.chests[back].push_back(std::move(list));
            }
            const PIERO_ITEM_SET *clown = PieroItemListPtr[dungeon + (back * kDungeons)];
            for (int offer = 0; offer < 2; offer++) {
                out.clown[back].lower[offer].assign(clown[0].item[offer], clown[0].item[offer] + clown[0].count[offer]);
                out.clown[back].upper[offer].assign(clown[1].item[offer], clown[1].item[offer] + clown[1].count[offer]);
                drawn.insert(out.clown[back].lower[offer].begin(), out.clown[back].lower[offer].end());
                drawn.insert(out.clown[back].upper[offer].begin(), out.clown[back].upper[offer].end());
            }
        }
        // Only an item a list holds is ever drawn, so the rest of retail's 385 rates are left out.
        for (int item : drawn) {
            if (item > 0 && item <= kRateCount && ItemSetRateTbl[dungeon][item - 1] != 0) {
                out.turned_down[item] = ItemSetRateTbl[dungeon][item - 1];
            }
        }
    }
    return loot;
}

Json Ids(const std::vector<int> &items) {
    Json ids = Json::array();
    for (int item : items) {
        const item::Def *def = item::Find(item);
        ids.push_back(def != nullptr ? def->id : item::VanillaItemId(item));
    }
    return ids;
}

Json FloorName(int floor) {
    return floor == kLowerFloors ? Json("lower") : floor == kUpperFloors ? Json("upper")
                                                                         : Json(floor);
}

Json ChestsJson(const std::vector<ChestList> &lists) {
    Json out = Json::array();
    for (const ChestList &list : lists) {
        out.push_back({
            {"floor", FloorName(list.floor)},
            {"items", Ids(list.items)      }
        });
    }
    return out;
}

Json ClownJson(const ClownLists &clown) {
    return {
        {"lower", {Ids(clown.lower[0]), Ids(clown.lower[1])}},
        {"upper", {Ids(clown.upper[0]), Ids(clown.upper[1])}}
    };
}

Json Document(const std::array<DungeonLoot, kDungeons> &loot) {
    Json dungeons = Json::array();
    for (int dungeon = 0; dungeon < kDungeons; dungeon++) {
        const DungeonLoot &one = loot[dungeon];
        Json               turned_down = Json::object();
        for (const auto &[item, chance] : one.turned_down) {
            const item::Def *def = item::Find(item);
            turned_down[def != nullptr ? def->id : item::VanillaItemId(item)] = chance;
        }
        dungeons.push_back({
            {"dungeon",           world::DungeonId(dungeon)},
            {"turned_down",       std::move(turned_down)   },
            {"chests",            ChestsJson(one.chests[0])},
            {"back_floor_chests", ChestsJson(one.chests[1])},
            {"clown",             ClownJson(one.clown[0])  },
            {"back_floor_clown",  ClownJson(one.clown[1])  }
        });
    }
    return {
        {"schema_version", kKind.version      },
        {"kind",           kKind.name         },
        {"dungeons",       std::move(dungeons)}
    };
}

// Reads documents' item IDs, noting the ones no loaded item has; those are left out.
struct Reader {
    std::set<std::string>   missing;
    native_config::Changes *changes = nullptr; /**< A patch's: which lists and chances it replaces or edits. */

    int Item(const Json &id) {
        if (!id.is_string() || !item::ValidId(id.get_ref<const std::string &>())) {
            throw std::runtime_error(std::format("{} is not an item ID", id.dump()));
        }
        const item::Def *def = item::Find(id.get_ref<const std::string &>());
        if (def == nullptr) {
            missing.insert(id.get<std::string>());
            return -1;
        }
        return def->number;
    }

    std::vector<int> Items(const Json &given, std::string_view where) {
        if (!given.is_array()) {
            throw std::runtime_error(std::format("{} must be a list of item IDs", where));
        }
        // A tag (#namespace:name) stands for its items, in its order (docs/DOCUMENTS.md, "Tags").
        const Json       ids = tags::Expand(given, tags::Of::Item, where);
        std::vector<int> items;
        for (const Json &id : ids) {
            if (const int item = Item(id); item >= 0) {
                items.push_back(item);
            }
        }
        return items;
    }

    // A list with each entry given as {"item": ..., "when": ...} taken out of it, into out: its item's number (a tag's, each of its items')
    // with its condition. A list given as an edit ({"add", "remove"}) has its add taken apart so; remove names items alone.
    Json Conditioned(const Json &list, const std::string &where, std::vector<ChestList::Conditioned> &out) {
        const auto split = [&](const Json &array, bool conditions) {
            Json plain = Json::array();
            for (std::size_t index = 0; index < array.size(); index++) {
                const Json &entry = array[index];
                if (!entry.is_object()) {
                    plain.push_back(entry);
                    continue;
                }
                const std::string at = std::format("{}[{}]", where, index);
                if (!conditions) {
                    throw std::runtime_error(std::format("{}: remove names items, not conditions", at));
                }
                native_config::NoteUnknown(entry, {"item", "when"}, "chests.");
                const std::function<bool()> holds = quest::ParseWorldCondition(native_config::At(entry, "when"), at + ".when");
                for (const Json &id : tags::Expand(Json::array({native_config::At(entry, "item")}), tags::Of::Item, at)) {
                    if (const std::optional<int> item = Entry(id)) {
                        out.push_back({.item = *item, .when = holds});
                    }
                }
            }
            return plain;
        };
        if (list.is_array()) {
            return split(list, true);
        }
        if (list.is_object() && (list.contains("add") || list.contains("remove"))) {
            Json plain = list;
            if (list.contains("add") && list["add"].is_array()) {
                plain["add"] = split(list["add"], true);
            }
            if (list.contains("remove") && list["remove"].is_array()) {
                plain["remove"] = split(list["remove"], false);
            }
            return plain;
        }
        return list;
    }

    // An item's number for a list, or nothing for an ID no loaded item has (noted).
    std::optional<int> Entry(const Json &id) {
        const int item = Item(id);
        return item >= 0 ? std::optional<int>(item) : std::nullopt;
    }

    // The floor a box list names: "lower", "upper" or a floor from one.
    static int ChestFloor(const Json &floor, std::string_view where) {
        if (floor == "lower") {
            return kLowerFloors;
        }
        if (floor == "upper") {
            return kUpperFloors;
        }
        if (floor.is_number_integer() && floor.get<int>() >= 1 && floor.get<int>() < kUpperFloors) {
            return floor.get<int>();
        }
        throw std::runtime_error(std::format("{} floor {} is not \"lower\", \"upper\" or a floor from 1", where, floor.dump()));
    }

    std::vector<ChestList> Chests(const Json &lists, std::string_view where) {
        if (!lists.is_array()) {
            throw std::runtime_error(std::format("{} must be a list of box lists", where));
        }
        std::vector<ChestList> out;
        for (const Json &list : lists) {
            ChestList chest;
            chest.floor = ChestFloor(native_config::At(list, "floor"), where);
            chest.items = Items(Conditioned(native_config::At(list, "items"), std::string(where), chest.conditioned), where);
            if (chest.items.size() + chest.conditioned.size() > 128) {
                throw std::runtime_error(std::format("{} holds more than 128 items", where));
            }
            out.push_back(std::move(chest));
        }
        if (out.size() > kMostRows) {
            throw std::runtime_error(std::format("{} has more than {} lists", where, kMostRows));
        }
        return out;
    }

    ClownLists Clown(const Json &clown, std::string_view where) {
        ClownLists out;
        for (const auto &[half, lists] : {
                 std::pair{"lower", &out.lower},
                 std::pair{"upper", &out.upper}
        }) {
            const Json &both = native_config::At(clown, half);
            if (!both.is_array() || both.size() != 2) {
                throw std::runtime_error(std::format("{} {} must be the two offers' lists", where, half));
            }
            for (int offer = 0; offer < 2; offer++) {
                (*lists)[offer] = Items(both[offer], where);
                if ((*lists)[offer].empty() || (*lists)[offer].size() > 64) {
                    throw std::runtime_error(std::format("{} {} offer {} must hold from 1 to 64 items", where, half, offer + 1));
                }
            }
        }
        return out;
    }

    // A patch's box lists: a list of them replaces them all; an object, keyed "lower", "upper" or a floor's number, changes
    // only the lists it names, each replaced or added to and taken from. A floor without a list of its own draws from its
    // half's, so one a patch adds to or takes from starts as a copy of that; the halves are changed first, so one made by the
    // same patch starts from them as that patch leaves them.
    void PatchChests(const Json &lists, std::vector<ChestList> &out, int dungeon, std::string_view where, std::string_view name) {
        if (lists.is_array()) {
            out = Chests(lists, where);
            changes->Set(std::string(where), lists);
            return;
        }
        if (!lists.is_object()) {
            throw std::runtime_error(std::format("{} must be a list of box lists, or box lists by floor", where));
        }
        std::vector<std::pair<std::string, const Json *>> keyed;
        for (const auto &[key, change] : lists.items()) {
            keyed.emplace_back(key, &change);
        }
        std::ranges::stable_partition(keyed, [](const auto &entry) { return entry.first == "lower" || entry.first == "upper"; });
        for (const auto &[key, change] : keyed) {
            int floor = 0;
            if (key == "lower" || key == "upper") {
                floor = ChestFloor(Json(key), where);
            } else {
                const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), floor);
                if (error != std::errc() || end != key.data() + key.size()) {
                    throw std::runtime_error(std::format("{} floor {} is not \"lower\", \"upper\" or a floor from 1", where, key));
                }
                floor = ChestFloor(Json(floor), where);
            }
            auto found = std::ranges::find(out, floor, &ChestList::floor);
            if (found == out.end()) {
                ChestList made{.floor = floor};
                if (floor != kLowerFloors && floor != kUpperFloors) {
                    // As the draw picks the half (PresetSmallItemNo_Get): floors counted from 0 below floorNum are the lower.
                    const int  half = floor - 1 < floorNum[dungeon] ? kLowerFloors : kUpperFloors;
                    const auto from = std::ranges::find(out, half, &ChestList::floor);
                    if (from != out.end()) {
                        made.items = from->items;
                        made.conditioned = from->conditioned;
                    }
                }
                found = out.insert(out.end(), std::move(made));
            }
            const std::string at = std::format("{} floor {}", where, key);
            std::vector<ChestList::Conditioned> added;
            const Json                          plain = Conditioned(*change, at, added);
            if (change->is_array()) {
                found->conditioned.clear(); // a list replaced, its conditioned entries with it
            }
            native_config::EditList<int>(found->items, tags::Expand(plain, tags::Of::Item, at), false, [this](const Json &id) { return Entry(id); }, at,
                                         std::format("{}.{}", name, key));
            // remove takes every entry of an item it names, conditioned ones too; then add's conditioned entries go after.
            if (plain.is_object() && plain.contains("remove") && plain["remove"].is_array()) {
                for (const Json &id : tags::Expand(plain["remove"], tags::Of::Item, at)) {
                    if (const std::optional<int> item = Entry(id)) {
                        std::erase_if(found->conditioned, [&](const ChestList::Conditioned &entry) { return entry.item == *item; });
                    }
                }
            }
            found->conditioned.insert(found->conditioned.end(), added.begin(), added.end());
            change->is_array() ? changes->Set(at, *change) : changes->Edit(at);
            if (found->items.size() + found->conditioned.size() > 128) {
                throw std::runtime_error(std::format("{} holds more than 128 items", at));
            }
        }
        if (out.size() > kMostRows) {
            throw std::runtime_error(std::format("{} has more than {} lists", where, kMostRows));
        }
    }

    // A patch's clown offers: the halves it names, each offer replaced or added to and taken from.
    void PatchClown(const Json &clown, ClownLists &out, std::string_view where, std::string_view name) {
        if (!clown.is_object()) {
            throw std::runtime_error(std::format("{} {} must be an object", where, name));
        }
        native_config::NoteUnknown(clown, {"lower", "upper"}, std::format("{}.", name));
        for (const auto &[half, lists] : {
                 std::pair{"lower", &out.lower},
                 std::pair{"upper", &out.upper}
        }) {
            const auto found = clown.find(half);
            if (found == clown.end()) {
                continue;
            }
            if (!found->is_array() || found->size() != 2) {
                throw std::runtime_error(std::format("{} {} must be the two offers' lists", where, half));
            }
            for (int offer = 0; offer < 2; offer++) {
                const std::string at = std::format("{} {} {} offer {}", where, name, half, offer + 1);
                native_config::EditList<int>((*lists)[offer], tags::Expand((*found)[offer], tags::Of::Item, at), false, [this](const Json &id) { return Entry(id); }, at,
                                             std::format("{}.{}.{}", name, half, offer));
                (*found)[offer].is_array() ? changes->Set(at, (*found)[offer]) : changes->Edit(at);
                if ((*lists)[offer].empty() || (*lists)[offer].size() > 64) {
                    throw std::runtime_error(std::format("{} must hold from 1 to 64 items", at));
                }
            }
        }
    }

    void TurnedDown(const Json &chances, std::map<int, int> &out, std::string_view where) {
        if (!chances.is_object()) {
            throw std::runtime_error(std::format("{} turned_down must map item IDs to chances", where));
        }
        for (const auto &[id, chance] : chances.items()) {
            if (!chance.is_number_integer() || chance.get<int>() < 0 || chance.get<int>() > 100) {
                throw std::runtime_error(std::format("{} turned_down {} must be from 0 to 100", where, id));
            }
            if (const int item = Item(Json(id)); item >= 0) {
                out[item] = chance.get<int>();
                if (changes != nullptr) {
                    changes->Set(std::format("{} turned_down {}", where, id), chance);
                }
            }
        }
    }

    // A dungeon's row: every field for a full document, those it names for a patch.
    void Row(const Json &row, DungeonLoot &loot, bool every) {
        const int         dungeon = world::Dungeon(native_config::At(row, "dungeon"), "dungeon");
        const std::string where(world::DungeonId(dungeon));
        const auto        field = [&](const char *name) -> const Json        *{
            if (const auto found = row.find(name); found != row.end()) {
                return &*found;
            }
            if (every) {
                throw std::runtime_error(std::format("{} is missing {}", where, name));
            }
            return nullptr;
        };
        if (const Json *chances = field("turned_down")) {
            if (every) {
                loot.turned_down.clear();
            }
            TurnedDown(*chances, loot.turned_down, where);
        }
        for (const auto &[name, side] : {
                 std::pair{"chests",            0},
                 std::pair{"back_floor_chests", 1}
        }) {
            if (const Json *lists = field(name)) {
                if (every) {
                    loot.chests[side] = Chests(*lists, where);
                } else {
                    PatchChests(*lists, loot.chests[side], dungeon, std::format("{} {}", where, name), name);
                }
            }
        }
        for (const auto &[name, side] : {
                 std::pair{"clown",            0},
                 std::pair{"back_floor_clown", 1}
        }) {
            if (const Json *clown = field(name)) {
                if (every) {
                    loot.clown[side] = Clown(*clown, where);
                } else {
                    PatchClown(*clown, loot.clown[side], where, name);
                }
            }
        }
        native_config::NoteUnknown(row, {"dungeon", "turned_down", "chests", "back_floor_chests", "clown", "back_floor_clown"});
    }

    // The rows of a document by dungeon, each once.
    static std::map<int, const Json *> Rows(const Json &document) {
        std::map<int, const Json *> rows;
        for (const Json &row : native_config::Array(document, "dungeons")) {
            const int dungeon = world::Dungeon(native_config::At(row, "dungeon"), "dungeon");
            if (!rows.emplace(dungeon, &row).second) {
                throw std::runtime_error(std::format("dungeon {} is listed twice", dungeon));
            }
        }
        return rows;
    }
};

// Says which IDs a document just read named that nothing loaded has.
void Report(const Reader &reader) {
    for (const std::string &id : reader.missing) {
        native_config::Report(native_config::Current(), std::format("no loaded item is {}; left out", id));
    }
}

} // namespace

void LoadLoot() {
    std::optional<std::array<DungeonLoot, kDungeons>> loot;
    native_config::Read(kPath, kKind, [&](const Json &document) {
        Reader                             attempt;
        std::array<DungeonLoot, kDungeons> parsed;
        const auto                         rows = Reader::Rows(document);
        for (int dungeon = 0; dungeon < kDungeons; dungeon++) {
            const auto found = rows.find(dungeon);
            if (found == rows.end()) {
                throw std::runtime_error(std::format("dungeon {} is missing", dungeon));
            }
            attempt.Row(*found->second, parsed[dungeon], true);
        }
        loot = std::move(parsed);
        Report(attempt);
    });
    g_loot = loot ? std::move(*loot) : Compiled();

    // Every pack's patch over that, the lowest priority's first; one is applied whole or not at all.
    native_config::Changes changes;
    native_config::ReadEach(kPatchPath, kPatchKind, [&](const Json &document) {
        Reader     attempt{.changes = &changes};
        auto       patched = g_loot;
        const auto rows = Reader::Rows(document);
        for (const auto &[dungeon, row] : rows) {
            attempt.Row(*row, patched[dungeon], false);
        }
        g_loot = std::move(patched);
        Report(attempt);
        changes.Commit();
    });
}

const DungeonLoot &Loot(int dungeon) {
    return g_loot[dungeon >= 0 && dungeon < kDungeons ? dungeon : 0];
}

int TurnedDown(int dungeon, int item) {
    const DungeonLoot &loot = Loot(dungeon);
    const auto         found = loot.turned_down.find(item);
    return found != loot.turned_down.end() ? found->second : 0;
}

bool ExportLoot(const std::filesystem::path &directory) {
    const std::filesystem::path file = directory / "gameplay" / kPath;
    std::error_code             error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << Document(Compiled()).dump(2) << '\n';
    if (error || !stream) {
        std::println(stderr, "cannot write {}", PathsDisplay(file));
        return false;
    }
    return true;
}

std::vector<int> Drawable(const ChestList &list) {
    std::vector<int> items = list.items;
    for (const ChestList::Conditioned &entry : list.conditioned) {
        if (!entry.when || entry.when()) {
            items.push_back(entry.item);
        }
    }
    return items;
}

} // namespace dc::dungeon
