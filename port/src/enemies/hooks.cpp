// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "enemies/hooks.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <print>
#include <string>
#include <string_view>

#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "monstorunit.hpp"
#include "platform/mod_report.hpp"
#include "world/ids.hpp"

namespace dc::enemies {

namespace {

constexpr std::string_view kHookId = "vanilla:enemy.spawn";
constexpr int              kMostHp = 1000000;         // pr16's entities.set_stats range
constexpr int              kMostDefense = 32767;      // MONSTOR::defense is 16 bits
constexpr int              kMostExp = 32767;          // the kind's exp is 16 bits (MONSTOR_MODEL::exp), as pr16's range
constexpr int              kMostMoney = 0xFFFF;       // the wallet's most, as enemy.drops keeps it
constexpr int              kShipwreckNoKeyFloor = 16; // the Shipwreck's 17th floor, counted from 0, which SetKey gives no key
constexpr int              kForestKeys = 3;           // the Wise Owl Forest's three keys a floor

hooks::Declaration EnemySpawnDeclared() {
    return {
        .id = std::string(kHookId),
        .kind = hooks::Kind::Event,
        .input = {{.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "number"},
                  {.name = "side", .type = "floor_side"},
                  {.name = "source", .type = "spawn_source"},
                  {.name = "slot", .type = "number"},
                  {.name = "species", .type = "species"},
                  {.name = "drawn_species", .type = "species"},
                  {.name = "event_flag", .type = "number"},
                  {.name = "has_position", .type = "flag"},
                  {.name = "x", .type = "number"},
                  {.name = "y", .type = "number"},
                  {.name = "z", .type = "number"},
                  {.name = "max_hp", .type = "number"},
                  {.name = "defense", .type = "number"},
                  {.name = "reward_exp", .type = "number"},
                  {.name = "reward_money", .type = "number"},
                  {.name = "can_cancel", .type = "flag"},
                  {.name = "can_change", .type = "flag"},
                  {.name = "can_move", .type = "flag"},
                  {.name = "remaining", .type = "number"}},
        .output = {{.name = "species", .type = "species"},
                  {.name = "x", .type = "number"},
                  {.name = "y", .type = "number"},
                  {.name = "z", .type = "number"},
                  {.name = "max_hp", .type = "number"},
                  {.name = "defense", .type = "number"},
                  {.name = "reward_exp", .type = "number"},
                  {.name = "reward_money", .type = "number"}},
        .cancellable = true,
        .summary = "A monster about to be placed on a dungeon floor, after the game has drawn its place and kind or a dungeon's program "
                   "named it. Before handlers may change its species (among the floor's loaded kinds), position and four stats, or "
                   "cancel it where it allows; after handlers hear it on the floor, its stats applied.",
    };
}

// What a script's before handler sees of a spawn, and what it may change: the species (one the game has; SpawnGoesAhead keeps it to
// the floor's loaded kinds), the position and the four stats (kept in range there too; held here to a number the members take).
std::vector<hooks::FieldAccess<EnemySpawn>> EnemySpawnFields() {
    const auto words = [](std::string name, std::string type, std::function<std::string(const EnemySpawn &)> seen) {
        hooks::FieldAccess<EnemySpawn> access{
            .field = {.name = std::move(name), .type = std::move(type)}
        };
        access.seen = std::move(seen);
        return access;
    };
    const auto flag = [](std::string name, bool EnemySpawn::*member) {
        hooks::FieldAccess<EnemySpawn> access{
            .field = {.name = std::move(name), .type = "flag"}
        };
        access.flag = [member](const EnemySpawn &spawn) { return spawn.*member; };
        return access;
    };
    static constexpr double kMostCoordinate = 1000000.0;
    const auto              place = [](std::string name, float EnemySpawn::*member) {
        hooks::FieldAccess<EnemySpawn> access = hooks::NumberField(std::move(name), member);
        access.set = [member](EnemySpawn &spawn, double value) { spawn.*member = static_cast<float>(std::clamp(value, -kMostCoordinate, kMostCoordinate)); };
        return access;
    };
    const auto stat = [](std::string name, int EnemySpawn::*member) {
        hooks::FieldAccess<EnemySpawn> access = hooks::NumberField(std::move(name), member);
        access.set = [member](EnemySpawn &spawn, double value) { spawn.*member = static_cast<int>(std::lround(std::clamp(value, -1.0, static_cast<double>(kMostHp) * 2))); };
        return access;
    };
    const auto                     species_id = [](int entry) { return entry >= 0 ? SpeciesId(entry) : std::string("none"); };
    hooks::FieldAccess<EnemySpawn> species{
        .field = {.name = "species", .type = "species"}
    };
    species.text = [species_id](const EnemySpawn &spawn) { return species_id(spawn.species); };
    // A custom species no loaded pack has is another pack's (said, and left out of the match); a retail one the game lacks is a mistake.
    species.fits = [](const std::string &value) {
        return SpeciesEntry(value) >= 0 ? hooks::Fit::Fits : CouldBeCustomSpecies(value) ? hooks::Fit::Unknown : hooks::Fit::Wrong;
    };
    species.set_id = [](EnemySpawn &spawn, const std::string &value) {
        if (const int entry = SpeciesEntry(value); entry >= 0) {
            spawn.species = entry;
        }
    };
    constexpr std::array<std::string_view, 5> kSources = {"floor", "back_floor", "floor_return", "script", "debug"};
    return {words("dungeon", "dungeon",
                  [](const EnemySpawn &spawn) {
                      const std::string_view id = world::DungeonId(spawn.dungeon);
                      return id.empty() ? std::string("none") : std::string(id);
                  }),
            hooks::NumberField("floor", &EnemySpawn::floor),
            words("side", "floor_side", [](const EnemySpawn &spawn) { return std::string(spawn.back ? "back" : "front"); }),
            words("source", "spawn_source",
                  [kSources](const EnemySpawn &spawn) {
                      const auto at = static_cast<std::size_t>(spawn.source);
                      return std::string(at < kSources.size() ? kSources[at] : "none");
                  }),
            hooks::NumberField("slot", &EnemySpawn::slot),
            std::move(species),
            words("drawn_species", "species", [species_id](const EnemySpawn &spawn) { return species_id(spawn.drawn_species); }),
            hooks::NumberField("event_flag", &EnemySpawn::event_flag),
            flag("has_position", &EnemySpawn::has_position),
            place("x", &EnemySpawn::x),
            place("y", &EnemySpawn::y),
            place("z", &EnemySpawn::z),
            stat("max_hp", &EnemySpawn::max_hp),
            stat("defense", &EnemySpawn::defense),
            stat("reward_exp", &EnemySpawn::reward_exp),
            stat("reward_money", &EnemySpawn::reward_money),
            flag("can_cancel", &EnemySpawn::can_cancel),
            flag("can_change", &EnemySpawn::can_change),
            flag("can_move", &EnemySpawn::can_move),
            hooks::NumberField("remaining", &EnemySpawn::remaining)};
}

hooks::Event<EnemySpawn> g_enemy_spawn(EnemySpawnDeclared(), EnemySpawnFields());

// The kind at index, or none past the floor's.
const SpawnKind *KindAt(std::span<const SpawnKind> kinds, int kind) {
    return kind >= 0 && kind < static_cast<int>(kinds.size()) ? &kinds[static_cast<std::size_t>(kind)] : nullptr;
}

void TakeStats(EnemySpawn &spawn, const SpawnKind &kind) {
    spawn.max_hp = kind.max_hp;
    spawn.defense = kind.defense;
    spawn.reward_exp = kind.reward_exp;
    spawn.reward_money = kind.reward_money;
}

// A refused cancel, said once in the mod report for each reason (as long as the report holds it).
void SayRefused(CancelRefusal why, int needed) {
    std::string reason;
    switch (why) {
        case CancelRefusal::Story:
            reason = "a monster a dungeon's program places (a story or boss fight) can't be cancelled";
            break;
        case CancelRefusal::Boss:
            reason = "a boss, or another monster that can't be locked on to, can't be cancelled";
            break;
        case CancelRefusal::Carriers:
            reason = std::format("the floor keeps at least {} monsters, for its key", needed);
            break;
        case CancelRefusal::None:
            return;
    }
    const std::string message = std::format("{}: a handler cancelled a monster's spawn, and it was placed: {}", kHookId, reason);
    const auto       &entries = platform::mod_report::Entries();
    if (std::ranges::any_of(entries, [&message](const platform::mod_report::Entry &entry) { return entry.message == message; })) {
        return;
    }
    std::println(stderr, "hooks: {}", message);
    platform::mod_report::Add(platform::mod_report::Kind::Problem, kHookId, message);
}

} // namespace

int FloorKeys(int dungeon, int floor_index, bool back) {
    if (back || (dungeon == game::DUNGEON_SHIPWRECK && floor_index == kShipwreckNoKeyFloor)) {
        return 0;
    }
    return dungeon == game::DUNGEON_WISE_OWL_FOREST ? kForestKeys : 1;
}

int CarriersNeeded(int dungeon, int floor_index, bool back) {
    // SetKey gives no key to a floor with one monster or none.
    const int keys = FloorKeys(dungeon, floor_index, back);
    return keys == 0 ? 0 : std::max(keys, 2);
}

CancelRefusal WhyNoCancel(const EnemySpawn &spawn, const SpawnFloor &floor) {
    if (spawn.source == SpawnSource::Script || spawn.event_flag != -1) {
        return CancelRefusal::Story;
    }
    if (const SpawnKind *kind = KindAt(floor.kinds, spawn.kind); kind == nullptr || kind->boss) {
        return CancelRefusal::Boss;
    }
    if (floor.placed + spawn.remaining < floor.needed) {
        return CancelRefusal::Carriers;
    }
    return CancelRefusal::None;
}

bool SpeciesChangeAllowed(const SpawnKind &from, const SpawnKind &to, SpawnSource source) {
    return source != SpawnSource::Script && !from.boss && !to.boss && to.repeats;
}

bool MoveAllowed(const EnemySpawn &spawn, const SpawnKind &kind) {
    return spawn.has_position && spawn.source != SpawnSource::Script && !kind.boss;
}

int KindOf(std::span<const SpawnKind> kinds, int species) {
    if (species < 0) {
        return -1;
    }
    const auto found = std::ranges::find(kinds, species, &SpawnKind::species);
    return found != kinds.end() ? static_cast<int>(found - kinds.begin()) : -1;
}

EnemySpawn Checked(const EnemySpawn &game, const EnemySpawn &told, const SpawnFloor &floor) {
    EnemySpawn       checked = game;
    const SpawnKind *from = KindAt(floor.kinds, game.kind);
    if (from == nullptr) {
        return checked;
    }

    // The species: another of the floor's loaded kinds, where the spawn and both kinds allow it.
    if (told.species != game.species) {
        const int kind = KindOf(floor.kinds, told.species);
        if (kind >= 0 && SpeciesChangeAllowed(*from, floor.kinds[static_cast<std::size_t>(kind)], game.source)) {
            checked.kind = kind;
            checked.species = told.species;
            TakeStats(checked, floor.kinds[static_cast<std::size_t>(kind)]);
        }
    }

    // The stats: those handlers changed stand (over a changed species' own), in range.
    if (told.max_hp != game.max_hp) {
        checked.max_hp = std::clamp(told.max_hp, 1, kMostHp);
    }
    if (told.defense != game.defense) {
        checked.defense = std::clamp(told.defense, 0, kMostDefense);
    }
    if (told.reward_exp != game.reward_exp) {
        checked.reward_exp = std::clamp(told.reward_exp, 0, kMostExp);
    }
    if (told.reward_money != game.reward_money) {
        checked.reward_money = std::clamp(told.reward_money, 0, kMostMoney);
    }

    // The position: numbers, where the floor's stands check says the game could place a monster (its placement boxes).
    const bool moved = told.x != game.x || told.y != game.y || told.z != game.z;
    if (moved && MoveAllowed(game, *from) && floor.stands && std::isfinite(told.x) && std::isfinite(told.y) && std::isfinite(told.z) && floor.stands(told.x, told.y, told.z)) {
        checked.x = told.x;
        checked.y = told.y;
        checked.z = told.z;
    }

    checked.cancelled = told.cancelled && game.can_cancel;
    return checked;
}

hooks::Event<EnemySpawn> &EnemySpawnHook() {
    return g_enemy_spawn;
}

bool SpawnGoesAhead(EnemySpawn &spawn, const SpawnFloor &floor) {
    const SpawnKind    *kind = KindAt(floor.kinds, spawn.kind);
    const CancelRefusal why = WhyNoCancel(spawn, floor);
    spawn.can_cancel = why == CancelRefusal::None;
    spawn.can_change = kind != nullptr && spawn.source != SpawnSource::Script && !kind->boss;
    spawn.can_move = kind != nullptr && MoveAllowed(spawn, *kind) && static_cast<bool>(floor.stands);
    spawn.cancelled = false;

    EnemySpawn told = spawn;
    g_enemy_spawn.RunBefore(told);
    if (told.cancelled && !spawn.can_cancel) {
        SayRefused(why, floor.needed);
    }
    spawn = Checked(spawn, told, floor);
    if (spawn.cancelled) {
        g_enemy_spawn.RunCancelled(spawn);
        return false;
    }
    return true;
}

void MonsterWasSpawned(const EnemySpawn &spawn) {
    g_enemy_spawn.RunAfter(spawn);
}

} // namespace dc::enemies
