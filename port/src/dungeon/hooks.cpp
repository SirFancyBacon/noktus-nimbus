// nlohmann/json (through world/ids) before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/hooks.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "world/ids.hpp"

namespace dc::dungeon {

namespace {

constexpr double kMostSeed = std::numeric_limits<int>::max();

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
    std::vector<std::string_view> dungeons;
    for (int dungeon = 0; dungeon < world::kDungeons; dungeon++) {
        dungeons.push_back(world::DungeonId(dungeon));
    }
    hooks::FieldAccess<FloorGenerating> dungeon{
        .field = {.name = "dungeon", .type = "dungeon"}
    };
    dungeon.text = [](const FloorGenerating &floor) { return std::string(world::DungeonId(floor.dungeon)); };
    dungeon.fits = hooks::OneOf(std::move(dungeons));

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

} // namespace dc::dungeon
