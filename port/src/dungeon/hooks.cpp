// nlohmann/json (through world/ids) before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/hooks.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "tags/tags.hpp"
#include "world/ids.hpp"

namespace dc::dungeon {

namespace {

constexpr double kMostSeed = std::numeric_limits<int>::max();

// The dungeons' IDs, which a dungeon field's match values must be.
std::vector<std::string_view> DungeonIds() {
    std::vector<std::string_view> dungeons;
    for (int dungeon = 0; dungeon < world::kDungeons; dungeon++) {
        dungeons.push_back(world::DungeonId(dungeon));
    }
    return dungeons;
}

hooks::Declaration FloorGeneratingDeclared() {
    return {
        .id = "vanilla:dungeon.floor_generating",
        .kind = hooks::Kind::Value,
        .input = {{.name = "dungeon", .type = "dungeon"}, {.name = "floor", .type = "number"}, {.name = "seed", .type = "number"}},
        .output = {{.name = "seed", .type = "number"}},
        .summary = "A random floor about to be built, after the game has drawn its seed (0 to 21,474) and before it seeds the random numbers "
                   "with it: the seed, 0 to 2,147,483,647. Its rooms and stairs are the seed's; the rest is only while the party, "
                   "floor limit, box lists, weapons held and Atla collected are the same.",
    };
}

std::vector<hooks::FieldAccess<FloorGenerating>> FloorGeneratingFields() {
    hooks::FieldAccess<FloorGenerating> dungeon{
        .field = {.name = "dungeon", .type = "dungeon"}
    };
    dungeon.text = [](const FloorGenerating &floor) { return std::string(world::DungeonId(floor.dungeon)); };
    dungeon.fits = hooks::OneOf(DungeonIds());

    hooks::FieldAccess<FloorGenerating> seed = hooks::NumberField("seed", &FloorGenerating::seed);
    seed.set = [](FloorGenerating &floor, double value) { floor.seed = static_cast<int>(std::lround(std::clamp(value, 0.0, kMostSeed))); };

    return {std::move(dungeon), hooks::NumberField("floor", &FloorGenerating::floor), std::move(seed)};
}

hooks::Point<FloorGenerating> g_floor_generating(FloorGeneratingDeclared(), FloorGeneratingFields());

hooks::Declaration FloorGeneratedDeclared() {
    return {
        .id = "vanilla:dungeon.floor_generated",
        .kind = hooks::Kind::Event,
        .input = {{.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "number"},
                  {.name = "side", .type = "floor_side"},
                  {.name = "seed", .type = "number"},
                  {.name = "rooms", .type = "number"},
                  {.name = "boxes", .type = "number"},
                  {.name = "atla", .type = "number"},
                  {.name = "gate_key", .type = "item"}},
        .summary = "A random floor and its back floor have been built, each told once (side front, then back): its seed, rooms, treasure "
                   "boxes, Atla and gate key. A notice: only after handlers hear it.",
    };
}

hooks::Event<FloorGenerated> g_floor_generated(FloorGeneratedDeclared());

constexpr int kMostTrap = 5;

hooks::Declaration ChestFillDeclared() {
    return {
        .id = "vanilla:dungeon.chest_fill",
        .kind = hooks::Kind::Value,
        .input = {{.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "number"},
                  {.name = "side", .type = "floor_side"},
                  {.name = "index", .type = "number"},
                  {.name = "size_roll", .type = "number"},
                  {.name = "size", .type = "box_size"},
                  {.name = "source", .type = "box_source"},
                  {.name = "item", .type = "item"},
                  {.name = "trap", .type = "number"}},
        .output = {{.name = "item", .type = "item"}, {.name = "trap", .type = "number"}},
        .summary = "A treasure box the game has filled on a random floor, after all its draws and before it's set down: the item (any "
                   "item; a weapon's box is large, the rest small) and the trap (0 none, 1 to 5; only a large box keeps one).",
    };
}

std::vector<hooks::FieldAccess<ChestFill>> ChestFillFields() {
    hooks::FieldAccess<ChestFill> dungeon{
        .field = {.name = "dungeon", .type = "dungeon"}
    };
    dungeon.text = [](const ChestFill &chest) { return std::string(world::DungeonId(chest.dungeon)); };
    dungeon.fits = hooks::OneOf(DungeonIds());

    hooks::FieldAccess<ChestFill> side{
        .field = {.name = "side", .type = "floor_side"}
    };
    side.text = [](const ChestFill &chest) { return std::string(chest.back ? "back" : "front"); };
    side.fits = hooks::OneOf({"front", "back"});

    hooks::FieldAccess<ChestFill> size{
        .field = {.name = "size", .type = "box_size"}
    };
    size.text = [](const ChestFill &chest) { return std::string(chest.large ? "large" : "small"); };
    size.fits = hooks::OneOf({"small", "large"});

    hooks::FieldAccess<ChestFill> source{
        .field = {.name = "source", .type = "box_source"}
    };
    source.text = [](const ChestFill &chest) { return std::string(chest.given ? "given" : "drawn"); };
    source.fits = hooks::OneOf({"drawn", "given"});

    hooks::FieldAccess<ChestFill> held{
        .field = {.name = "item", .type = "item"},
        .tags = tags::Of::Item
    };
    held.text = [](const ChestFill &chest) {
        const item::Def *def = chest.item >= 0 ? item::Find(chest.item) : nullptr;
        return def != nullptr ? def->id : std::string();
    };
    held.fits = [](const std::string &value) {
        if (!item::ValidId(value)) {
            return hooks::Fit::Wrong;
        }
        return item::Find(value) != nullptr ? hooks::Fit::Fits : hooks::Fit::Unknown;
    };
    // The box's size follows the item at once, so a later rule matching size sees the box it will be (a weapon's large).
    held.set_id = [](ChestFill &chest, const std::string &value) {
        if (const item::Def *def = item::Find(value); def != nullptr) {
            chest.item = def->number;
            chest.large = def->Has<item::Weapon>();
        }
    };

    hooks::FieldAccess<ChestFill> trap = hooks::NumberField("trap", &ChestFill::trap);
    trap.set = [](ChestFill &chest, double value) { chest.trap = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(kMostTrap)))); };

    return {std::move(dungeon),
            hooks::NumberField("floor", &ChestFill::floor),
            std::move(side),
            hooks::NumberField("index", &ChestFill::index),
            hooks::NumberField("size_roll", &ChestFill::size_roll),
            std::move(size),
            std::move(source),
            std::move(held),
            std::move(trap)};
}

hooks::Point<ChestFill> g_chest_fill(ChestFillDeclared(), ChestFillFields());

} // namespace

hooks::Point<FloorGenerating> &FloorGeneratingHook() {
    return g_floor_generating;
}

void RunFloorGenerating(FloorGenerating &floor) {
    FloorGenerating told = floor;
    g_floor_generating.Run(told);
    // Only the seed comes back, in range.
    floor.seed = std::clamp(told.seed, 0, std::numeric_limits<int>::max());
}

hooks::Event<FloorGenerated> &FloorGeneratedHook() {
    return g_floor_generated;
}

void FloorWasGenerated(const FloorGenerated &floor) {
    g_floor_generated.RunAfter(floor);
}

hooks::Point<ChestFill> &ChestFillHook() {
    return g_chest_fill;
}

void RunChestFill(ChestFill &chest) {
    ChestFill told = chest;
    g_chest_fill.Run(told);
    // Only the item and the trap come back: an item no pack has (or a save's placeholder for one) leaves the game's, and the trap is one of the game's.
    if (told.item >= 0 && item::Find(told.item) != nullptr && !item::IsOrphan(told.item)) {
        chest.item = told.item;
    }
    chest.trap = std::clamp(told.trap, 0, kMostTrap);
}

} // namespace dc::dungeon
