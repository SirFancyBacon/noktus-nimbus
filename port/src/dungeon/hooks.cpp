// nlohmann/json (through world/ids) before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/hooks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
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
        .summary = "A random floor about to be built, after the game has drawn its seed (0 to 21,474, or one a script kept with "
                   "game.dungeons.set_seed) and before it seeds the random numbers with it: the seed, 0 to 2,147,483,647. Its rooms and stairs are the seed's; the rest is only while the party, "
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

// The most water a tick's drain may take: a full gauge.
constexpr double kMostDrain = 100.0;
// The most floors any dungeon has: the Demon Shaft's 100.
constexpr int kMostAnyFloor = 100;

constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};

hooks::Declaration ThirstDrainDeclared() {
    return {
        .id = "vanilla:player.thirst_drain",
        .kind = hooks::Kind::Value,
        .input = {{.name = "character", .type = "party_character"},
                  {.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "any_floor"},
                  {.name = "limit", .type = "floor_limit"},
                  {.name = "weapon", .type = "item"},
                  {.name = "drain", .type = "number"}},
        .output = {{.name = "drain", .type = "number"}},
        .summary = "The water the active character loses each tick in a dungeon while the gauge isn't empty, after the game's rule (the "
                   "dungeon's, five times on a thirst floor, less with Quench, more with Thirst): the character, the dungeon, the floor, "
                   "its limit, the weapon, and the drain, 0 to 100 (the game's least is 0.0024). A per-tick rule kept as a value: asked "
                   "again only once one of these, the weapon's Quench or Thirst, or the handlers change, so a handler reading other "
                   "state, or a rule's condition, sees it as it was then.",
    };
}

std::vector<hooks::FieldAccess<ThirstDrain>> ThirstDrainFields() {
    hooks::FieldAccess<ThirstDrain> character{
        .field = {.name = "character", .type = "party_character"}
    };
    character.text = [](const ThirstDrain &ask) {
        return ask.character >= 0 && ask.character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(ask.character)]) : std::string();
    };
    character.fits = hooks::OneOf(std::vector<std::string_view>(kCharacters.begin(), kCharacters.end()));
    hooks::FieldAccess<ThirstDrain> dungeon{
        .field = {.name = "dungeon", .type = "dungeon"}
    };
    dungeon.text = [](const ThirstDrain &ask) { return std::string(world::DungeonId(ask.dungeon)); };
    dungeon.fits = hooks::OneOf(DungeonIds());
    std::vector<std::string_view> words;
    for (const LimitWord &each : kLimitWords) {
        words.push_back(each.word);
    }
    hooks::FieldAccess<ThirstDrain> limit{
        .field = {.name = "limit", .type = "floor_limit"}
    };
    limit.text = [](const ThirstDrain &ask) { return LimitText(ask.limit); };
    limit.fits = hooks::OneOf(words);
    hooks::FieldAccess<ThirstDrain> weapon{
        .field = {.name = "weapon", .type = "item"},
        .tags = tags::Of::Item
    };
    weapon.text = [](const ThirstDrain &ask) {
        const item::Def *def = ask.weapon >= 0 ? item::Find(ask.weapon) : nullptr;
        return def != nullptr ? def->id : std::string();
    };
    weapon.fits = [](const std::string &value) {
        if (!item::ValidId(value)) {
            return hooks::Fit::Wrong;
        }
        const item::Def *def = item::Find(value);
        if (def == nullptr) {
            return hooks::Fit::Unknown;
        }
        return def->Has<item::Weapon>() ? hooks::Fit::Fits : hooks::Fit::Wrong;
    };
    hooks::FieldAccess<ThirstDrain> drain = hooks::NumberField("drain", &ThirstDrain::drain);
    drain.set = [](ThirstDrain &ask, double value) {
        if (std::isfinite(value)) {
            ask.drain = static_cast<float>(std::clamp(value, 0.0, kMostDrain));
        }
    };
    return {std::move(character), std::move(dungeon), hooks::WholeNumberField("floor", "any_floor", &ThirstDrain::floor, 1, kMostAnyFloor),
            std::move(limit), std::move(weapon), std::move(drain)};
}

hooks::Point<ThirstDrain> g_thirst_drain(ThirstDrainDeclared(), ThirstDrainFields());

// The handlers' answer, with what it was asked and the handlers it was asked of.
struct DrainAsked {
    ThirstDrain   ask;
    std::uint64_t signature = 0;
    float         answer = 0.0f;
};
std::optional<DrainAsked> g_drain_asked;

// The seed a script kept for the next floor built (SetKeptSeed).
std::optional<int> g_kept_seed;

bool SameDrainAsk(const ThirstDrain &a, const ThirstDrain &b) {
    return a.character == b.character && a.dungeon == b.dungeon && a.floor == b.floor && a.limit == b.limit && a.weapon == b.weapon &&
           a.drain == b.drain;
}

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

void SetKeptSeed(std::optional<int> seed) {
    g_kept_seed = seed;
}

std::optional<int> KeptSeed() {
    return g_kept_seed;
}

std::optional<int> TakeKeptSeed() {
    return std::exchange(g_kept_seed, std::nullopt);
}

hooks::Point<ThirstDrain> &ThirstDrainHook() {
    return g_thirst_drain;
}

float ThirstDrainAnswer(const ThirstDrain &ask) {
    if (!g_thirst_drain.Active()) {
        return ask.drain;
    }
    const std::uint64_t signature = g_thirst_drain.Signature();
    if (g_drain_asked && g_drain_asked->signature == signature && SameDrainAsk(g_drain_asked->ask, ask)) {
        return g_drain_asked->answer;
    }
    ThirstDrain told = ask;
    g_thirst_drain.Run(told);
    // Only the drain comes back, in range (a handler that wrote nothing leaves the game's).
    const float answer = std::isfinite(told.drain) ? std::clamp(told.drain, 0.0f, static_cast<float>(kMostDrain)) : ask.drain;
    g_drain_asked = DrainAsked{.ask = ask, .signature = signature, .answer = answer};
    return answer;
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
