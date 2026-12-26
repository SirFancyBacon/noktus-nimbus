#pragma once

#include <functional>
#include <span>
#include <string_view>

#include "hooks/hooks.hpp"

/**
 * The enemies' hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::enemies {

/**
 * What places a monster on a floor.
 */
enum class SpawnSource {
    Floor,       /**< The floor's random monsters as it starts (_LOAD_MONSTOR). */
    BackFloor,   /**< The back floor's, as the player goes down to it. */
    FloorReturn, /**< The floor's again, new ones, as the player comes back up from the back floor. */
    Script,      /**< A dungeon's program (_SET_MONSTOR_ID): a story or boss fight. */
    Debug,       /**< The debug menu's monsters. */
};

/**
 * vanilla:enemy.spawn: a monster about to be placed on a dungeon floor, after the game has drawn its place and kind
 * (CMonstorUnit::ArrangementPos) or a dungeon's program has named it (_SET_MONSTOR_ID), before it takes its place among the
 * floor's monsters. Before handlers may change its species (among the floor's loaded kinds), its position and four stats, or
 * cancel it where the spawn allows; after handlers hear it once it stands on the floor, its program 1 run and its stats applied.
 */
struct EnemySpawn {
    /** The dungeon, numbered as selectMapNo numbers them. */
    int dungeon = -1;
    /** The floor, counted from 1. */
    int floor = 0;
    /** On the back floor; otherwise the floor itself. The declaration's side: front or back. */
    bool        back = false;
    SpawnSource source = SpawnSource::Floor;
    /** The monster's place on the floor it will take, 0 to 15. */
    int slot = -1;
    /** The floor's loaded kind it is (0 to 8): the game's, not declared. */
    int kind = -1;
    /** Its species table entry: what before handlers change, to another of the floor's loaded kinds (SpawnGoesAhead). The stats
        follow a changed species only once every before handler has run: the handlers after one that changes it still see the drawn
        kind's, so a handler that changes the species sets the stats it wants too. */
    int species = -1;
    /** The species the game drew or its program named. */
    int drawn_species = -1;
    /** The program its death runs (a program's spawn); -1 none. */
    int event_flag = -1;
    /** Whether the game gave it a position; a program that gives none leaves it to the monster's own program 1. */
    bool has_position = true;
    /** Where it stands: what before handlers change, where it has one. A spawn given none has 0, also for its after handlers,
        though its program 1 has placed it by then. */
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    /** Its stats, the kind's: what before handlers change. Its HP starts at max_hp. After handlers hear the spawn's, not anything
        its program 1 may have set since. */
    int max_hp = 0;
    int defense = 0;
    /** The experience a weapon that defeats it gains. */
    int reward_exp = 0;
    /** The least money it drops. */
    int reward_money = 0;
    /** Whether a cancel stands (WhyNoCancel), for handlers to read. */
    bool can_cancel = false;
    /** Whether its species may change, for handlers to read. */
    bool can_change = false;
    /** Whether its position may change, for handlers to read: where it has one, and not a story or boss spawn. */
    bool can_move = false;
    /** The placements still to come after this one in the same placing; 0 for a program's. */
    int  remaining = 0;
    bool cancelled = false;
};

/**
 * One of the floor's loaded kinds, as the hook checks a spawn against it.
 */
struct SpawnKind {
    int  species = -1;    /**< Its species table entry. */
    bool boss = false;    /**< A boss, a boss's part, or another monster that can't be locked on to (MONSTER_KIND_NO_LOCK_ON). */
    bool repeats = false; /**< A kind the floor may place more than once (MONSTER_KIND_NORMAL or MIMIC_SMALL); a King Mimic isn't. */
    int  max_hp = 0;
    int  defense = 0;
    int  reward_exp = 0;
    int  reward_money = 0;
};

/**
 * What the game knows of the floor a spawn is placed on.
 */
struct SpawnFloor {
    std::span<const SpawnKind> kinds;      /**< The floor's loaded kinds, by kind. */
    int                        placed = 0; /**< Monsters placed so far (alive_count), which the floor's key carrier is drawn from. */
    int                        needed = 0; /**< The monsters the key carrier needs (CarriersNeeded). */
    /** Whether the game itself could place a monster at a position (its placement boxes and their ground, clear of boxes, Atla, trap
        circles and the monsters standing); empty when no position may change. */
    std::function<bool(float x, float y, float z)> stands;
};

/**
 * Why a cancel is refused.
 */
enum class CancelRefusal {
    None,     /**< It may be cancelled. */
    Story,    /**< A program's spawn (a story or boss fight), or one whose death runs a program. */
    Boss,     /**< A boss, or another monster that can't be locked on to. */
    Carriers, /**< The floor would be left too few monsters for its key carrier. */
};

/**
 * The keys CMonstorUnit::SetKey hands out to a floor's monsters: none on a back floor and the Shipwreck's 17th floor, three in the
 * Wise Owl Forest, else one. floor_index counts from 0, as cur_floor.
 */
int FloorKeys(int dungeon, int floor_index, bool back);

/**
 * The monsters CMonstorUnit::SetKey needs to hand out a floor's keys (FloorKeys): 0 where it has none, 3 in the Wise Owl Forest (a
 * key each), else 2 (with one or none it gives no key at all).
 */
int CarriersNeeded(int dungeon, int floor_index, bool back);

/**
 * Why a spawn can't be cancelled on a floor, or CancelRefusal::None. Carriers: placed and the placements still to come, without
 * this one, would be fewer than needed.
 */
CancelRefusal WhyNoCancel(const EnemySpawn &spawn, const SpawnFloor &floor);

/**
 * Whether a spawn's species may change from one loaded kind to another: never a program's spawn, never to or from a boss, and
 * only to a kind the floor may place more than once.
 */
bool SpeciesChangeAllowed(const SpawnKind &from, const SpawnKind &to, SpawnSource source);

/**
 * Whether a spawn's position may change: one the game gave, of neither a program's spawn nor a boss.
 */
bool MoveAllowed(const EnemySpawn &spawn, const SpawnKind &kind);

/**
 * The floor's kind of a species, or -1 where the floor didn't load it.
 */
int KindOf(std::span<const SpawnKind> kinds, int species);

/**
 * What the handlers left (told) checked against the game's spawn: only species, position and the four stats come back, each
 * kept as the game's where it can't change (a species the floor didn't load, or that SpeciesChangeAllowed refuses; a position
 * MoveAllowed refuses, not a number, or where floor.stands says the game couldn't place a monster). A changed species gives its
 * kind's stats, but for any of the four handlers changed. Stats are clamped: max_hp 1 to 1,000,000, defense and reward_exp 0 to
 * 32,767, reward_money 0 to 65,535. The cancel stands only where can_cancel.
 */
EnemySpawn Checked(const EnemySpawn &game, const EnemySpawn &told, const SpawnFloor &floor);

hooks::Event<EnemySpawn> &EnemySpawnHook();

/**
 * Runs the before handlers on a spawn and checks what they leave (can_cancel, can_change and can_move set first, from the
 * floor). True when
 * it goes ahead, with spawn holding the species, kind, position and stats to place it with. Otherwise the cancelled handlers have
 * heard it. A refused cancel is said once in the mod report, for each reason.
 */
bool SpawnGoesAhead(EnemySpawn &spawn, const SpawnFloor &floor);

/**
 * Tells the after handlers of a monster placed, once its program 1 has run and its stats are applied.
 */
void MonsterWasSpawned(const EnemySpawn &spawn);

} // namespace dc::enemies
