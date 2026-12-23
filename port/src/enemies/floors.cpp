// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "enemies/floors.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "enemies/species.hpp"
#include "monstorunit.hpp"
#include "platform/native_config.hpp"
#include "platform/paths.hpp"
#include "tags/tags.hpp"
#include "world/ids.hpp"

namespace dc::enemies {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char *kPath = "enemies/floors.json";
constexpr const char *kPatchPath = "enemies/floors.patch.json";
constexpr native_config::Kind kKind{.name = "enemy_floors"};
constexpr native_config::Kind kPatchKind{.name = "enemy_floors_patch"};
constexpr int         kDungeons = 7;
// How many floors each dungeon's compiled lists have (monstorunit_floor_data.inc): the Gallery of Time's one
// more than its floor select shows.
constexpr std::array<int, kDungeons> kCompiledFloors = {15, 17, 18, 18, 15, 26, 100};

// A dungeon's lists, front and back, each floor's the table entries it lays out.
struct DungeonFloors {
    std::array<std::vector<std::vector<int>>, 2> sides;
};

std::array<DungeonFloors, kDungeons> g_floors;

std::array<DungeonFloors, kDungeons> Compiled() {
    std::array<DungeonFloors, kDungeons> floors;
    for (int dungeon = 0; dungeon < kDungeons; dungeon++) {
        for (int back = 0; back < 2; back++) {
            const game::BT_ENEMY_FLOOR *lists = back == 0 ? game::BtEnemyLayoutList[dungeon] : game::BtUraEnemyLayoutList[dungeon];
            auto                       &out = floors[dungeon].sides[back];
            out.resize(kCompiledFloors[dungeon]);
            for (int floor = 0; floor < kCompiledFloors[dungeon]; floor++) {
                for (const game::BT_ENEMY_LAYOUT &entry : lists[floor].monster) {
                    if (entry.monster_no == -1) {
                        break;
                    }
                    out[floor].push_back(entry.monster_no);
                }
            }
        }
    }
    return floors;
}

Json SideJson(const std::vector<std::vector<int>> &floors) {
    Json out = Json::array();
    for (const std::vector<int> &floor : floors) {
        Json ids = Json::array();
        for (int entry : floor) {
            ids.push_back(SpeciesId(entry));
        }
        out.push_back(std::move(ids));
    }
    return out;
}

Json Document(const std::array<DungeonFloors, kDungeons> &floors) {
    Json dungeons = Json::array();
    for (int dungeon = 0; dungeon < kDungeons; dungeon++) {
        dungeons.push_back({
            {"dungeon",     world::DungeonId(dungeon)         },
            {"floors",      SideJson(floors[dungeon].sides[0])},
            {"back_floors", SideJson(floors[dungeon].sides[1])}
        });
    }
    return {
        {"schema_version", kKind.version      },
        {"kind",           kKind.name         },
        {"dungeons",       std::move(dungeons)}
    };
}

// Reads documents' species IDs, noting the ones no species has; those are left out.
struct Reader {
    std::set<std::string>   missing;
    native_config::Changes *changes = nullptr; /**< A patch's: which lists it replaces or edits. */

    // A species' entry by its ID, or nothing for one no species has (noted).
    std::optional<int> Entry(const Json &id, std::string_view where) {
        if (!id.is_string()) {
            throw std::runtime_error(std::format("{} names {}, which is not a species ID", where, id.dump()));
        }
        const int entry = SpeciesEntry(id.get_ref<const std::string &>());
        if (entry < 0) {
            missing.insert(id.get<std::string>());
            return std::nullopt;
        }
        return entry;
    }

    std::vector<int> Floor(const Json &given, std::string_view where) {
        if (!given.is_array()) {
            throw std::runtime_error(std::format("{} must be a list of species IDs", where));
        }
        // A tag (#namespace:name) stands for its species, in its order (docs/DOCUMENTS.md, "Tags").
        const Json ids = tags::Expand(given, tags::Of::Monster, where);
        if (ids.size() > kMostFloorSpecies) {
            throw std::runtime_error(std::format("{} holds more than {} species", where, kMostFloorSpecies));
        }
        std::vector<int> entries;
        for (const Json &id : ids) {
            if (const std::optional<int> entry = Entry(id, where)) {
                entries.push_back(*entry);
            }
        }
        return entries;
    }

    // A side's every floor, which must be the dungeon's whole count.
    std::vector<std::vector<int>> Side(const Json &floors, int dungeon, std::string_view side) {
        const std::string where = std::format("dungeon {} {}", dungeon, side);
        if (!floors.is_array() || std::cmp_not_equal(floors.size(), kCompiledFloors[dungeon])) {
            throw std::runtime_error(std::format("{} must list each of its {} floors", where, kCompiledFloors[dungeon]));
        }
        std::vector<std::vector<int>> out;
        for (std::size_t floor = 0; floor < floors.size(); floor++) {
            out.push_back(Floor(floors[floor], std::format("{} floor {}", where, floor + 1)));
        }
        return out;
    }

    // A patch's floors of a side, by their numbers from one: each named floor's list is replaced, or added to and taken from.
    void PatchSide(const Json &floors, int dungeon, std::string_view side, std::vector<std::vector<int>> &out) {
        const std::string where = std::format("dungeon {} {}", dungeon, side);
        if (!floors.is_object()) {
            throw std::runtime_error(std::format("{} must map floor numbers to lists", where));
        }
        for (const auto &[key, given] : floors.items()) {
            int floor = 0;
            const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), floor);
            if (error != std::errc() || end != key.data() + key.size() || floor < 1 || floor > kCompiledFloors[dungeon]) {
                throw std::runtime_error(std::format("{} floor {} is not one from 1 to {}", where, key, kCompiledFloors[dungeon]));
            }
            const std::string at = std::format("{} floor {}", where, floor);
            const Json        ids = tags::Expand(given, tags::Of::Monster, at);
            std::vector<int> &list = out[static_cast<std::size_t>(floor - 1)];
            // A whole list longer than a floor takes is refused before the IDs no species has are left out of it, as a
            // full document's is.
            if (ids.is_array() && ids.size() > kMostFloorSpecies) {
                throw std::runtime_error(std::format("{} holds more than {} species", at, kMostFloorSpecies));
            }
            native_config::EditList<int>(list, ids, true, [&](const Json &id) { return Entry(id, at); }, at, std::format("{}.{}", side, key));
            const std::string part = std::format("{} {} floor {}", world::DungeonId(dungeon), side, floor);
            given.is_array() ? changes->Set(part, given) : changes->Edit(part); // as the pack wrote it, tags unexpanded
            if (list.size() > kMostFloorSpecies) {
                throw std::runtime_error(std::format("{} holds more than {} species", at, kMostFloorSpecies));
            }
        }
    }

    static void Unknown(const Json &row) { native_config::NoteUnknown(row, {"dungeon", "floors", "back_floors"}); }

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
        native_config::Report(native_config::Current(), std::format("no species is {}; left out", id));
    }
}

} // namespace

void LoadFloors() {
    std::optional<std::array<DungeonFloors, kDungeons>> floors;
    native_config::Read(kPath, kKind, [&](const Json &document) {
        Reader                               attempt;
        std::array<DungeonFloors, kDungeons> parsed;
        const auto                           rows = Reader::Rows(document);
        for (int dungeon = 0; dungeon < kDungeons; dungeon++) {
            const auto found = rows.find(dungeon);
            if (found == rows.end()) {
                throw std::runtime_error(std::format("dungeon {} is missing", dungeon));
            }
            const Json &row = *found->second;
            parsed[dungeon].sides[0] = attempt.Side(native_config::At(row, "floors"), dungeon, "floors");
            parsed[dungeon].sides[1] = attempt.Side(native_config::At(row, "back_floors"), dungeon, "back_floors");
            attempt.Unknown(row);
        }
        floors = std::move(parsed);
        Report(attempt);
    });
    g_floors = floors ? std::move(*floors) : Compiled();

    // Every pack's patch over that, the lowest priority's first; one is applied whole or not at all.
    native_config::Changes changes;
    native_config::ReadEach(kPatchPath, kPatchKind, [&](const Json &document) {
        Reader     attempt{.changes = &changes};
        auto       patched = g_floors;
        const auto rows = Reader::Rows(document);
        for (const auto &[dungeon, row] : rows) {
            if (const auto found = row->find("floors"); found != row->end()) {
                attempt.PatchSide(*found, dungeon, "floors", patched[dungeon].sides[0]);
            }
            if (const auto found = row->find("back_floors"); found != row->end()) {
                attempt.PatchSide(*found, dungeon, "back_floors", patched[dungeon].sides[1]);
            }
            attempt.Unknown(*row);
        }
        g_floors = std::move(patched);
        Report(attempt);
        changes.Commit();
    });
}

int FloorCount(int dungeon) {
    return dungeon >= 0 && dungeon < kDungeons ? static_cast<int>(g_floors[dungeon].sides[0].size()) : 0;
}

std::span<const int> FloorSpecies(int dungeon, int floor, bool back) {
    if (dungeon < 0 || dungeon >= kDungeons) {
        return {};
    }
    const std::vector<std::vector<int>> &side = g_floors[dungeon].sides[back ? 1 : 0];
    return floor >= 0 && std::cmp_less(floor, side.size()) ? std::span<const int>(side[static_cast<std::size_t>(floor)]) : std::span<const int>();
}

bool ExportFloors(const std::filesystem::path &directory) {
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

} // namespace dc::enemies
