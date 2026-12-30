// nlohmann/json (through world/ids) before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/hooks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "platform/mod_report.hpp"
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

// The most floors a dungeon has (the Gallery of Time's 25), as res_limit_zone_id keeps them.
constexpr int kMostFloor = 25;

// The limits by the words a rule and a script name them with, as ResLimitZone numbers them (userstatus.hpp).
struct LimitWord {
    std::string_view word;
    int              limit;
};
constexpr std::array<LimitWord, 9> kLimitWords = {
    {{"none", -1},
     {"toan", 0},
     {"xiao", 1},
     {"goro", 2},
     {"ruby", 3},
     {"ungaga", 4},
     {"osmond", 5},
     {"no_weapon_change", 10},
     {"thirst", 11}}
};

std::string LimitText(int limit) {
    const auto found = std::ranges::find(kLimitWords, limit, &LimitWord::limit);
    return std::string(found != kLimitWords.end() ? found->word : "none");
}

hooks::Declaration FloorLimitDeclared() {
    return {
        .id = "vanilla:dungeon.floor_limit",
        .kind = hooks::Kind::Value,
        .input = {{.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "dungeon_floor"},
                  {.name = "source", .type = "limit_source"},
                  {.name = "limit", .type = "floor_limit"}},
        .output = {{.name = "limit", .type = "floor_limit"}},
        .summary = "A dungeon floor's limit on the party, asked once as the floor starts and before it's built: the script's fixed limit "
                   "(source fixed) or the game's roll (rolled; none on most floors), none, a character's (toan to osmond: only they may "
                   "fight), no_weapon_change or thirst. Handlers may lift it, or give no_weapon_change or thirst; a character's limit "
                   "only as the game gives it.",
    };
}

std::vector<hooks::FieldAccess<FloorLimitAsk>> FloorLimitFields() {
    hooks::FieldAccess<FloorLimitAsk> dungeon{
        .field = {.name = "dungeon", .type = "dungeon"}
    };
    dungeon.text = [](const FloorLimitAsk &ask) { return std::string(world::DungeonId(ask.dungeon)); };
    dungeon.fits = hooks::OneOf(DungeonIds());

    hooks::FieldAccess<FloorLimitAsk> source{
        .field = {.name = "source", .type = "limit_source"}
    };
    source.text = [](const FloorLimitAsk &ask) { return std::string(ask.fixed ? "fixed" : "rolled"); };
    source.fits = hooks::OneOf({"fixed", "rolled"});

    std::vector<std::string_view> words;
    for (const LimitWord &each : kLimitWords) {
        words.push_back(each.word);
    }
    hooks::FieldAccess<FloorLimitAsk> limit{
        .field = {.name = "limit", .type = "floor_limit"}
    };
    limit.text = [](const FloorLimitAsk &ask) { return LimitText(ask.limit); };
    limit.fits = hooks::OneOf(words);
    limit.set_id = [](FloorLimitAsk &ask, const std::string &value) {
        if (const auto found = std::ranges::find(kLimitWords, value, &LimitWord::word); found != kLimitWords.end()) {
            ask.limit = found->limit;
        }
    };

    // The floor as a whole number a rule may name (the floor select asks each row, where a condition would read the party's floor).
    return {std::move(dungeon), hooks::WholeNumberField("floor", "dungeon_floor", &FloorLimitAsk::floor, 1, kMostFloor), std::move(source),
            std::move(limit)};
}

hooks::Point<FloorLimitAsk> g_floor_limit(FloorLimitDeclared(), FloorLimitFields());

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

hooks::Point<FloorLimitAsk> &FloorLimitHook() {
    return g_floor_limit;
}

int RunFloorLimit(const FloorLimitAsk &ask) {
    FloorLimitAsk told = ask;
    g_floor_limit.Run(told);
    // Only one of the game's limits comes back.
    if (!std::ranges::contains(kLimitWords, told.limit, &LimitWord::limit)) {
        return ask.limit;
    }
    // A character's limit only as the game gives it: the floor's script makes that character the one fighting before it sets its
    // fixed limit, which a handler's can't; and Xiao's puts Toan's door.
    const bool character = told.limit >= 0 && told.limit <= 5;
    if (character && told.limit != ask.limit) {
        // Said once, as long as the mod report holds it.
        const std::string text = std::format("{}: a character's limit other than the game's is refused; the floor keeps the game's",
                                             g_floor_limit.Declared().id);
        const auto       &entries = platform::mod_report::Entries();
        if (std::ranges::none_of(entries, [&text](const platform::mod_report::Entry &entry) { return entry.message == text; })) {
            std::println(stderr, "hooks: {}", text);
            platform::mod_report::Add(platform::mod_report::Kind::Problem, g_floor_limit.Declared().id, text);
        }
        return ask.limit;
    }
    return told.limit;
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
