#pragma once

/**
 * @file
 * What each hit is (docs/COMBAT_FRAMEWORK.md, "Hits"). The game's hit records (CCollisionData's 96 slots) carry damage, owner, kind and
 * knockback, but not the move that made them: Toan's finisher has the same attack number as the rest of his combo, and a monster's is the
 * order its script made its spheres in. A Hit kept beside each slot says so: who dealt it, with which move, from which action and event of
 * its track (docs/COMBAT_ACTIONS.md) or which of a monster's spheres, and the poise and stamina damage it deals. A shot carries its firing
 * event's description to the records it makes as it flies. This header includes no PS2 headers.
 */

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "combat/actions.hpp"

namespace dc::combat::hits {

/** The hit records CCollisionData holds. */
inline constexpr int kSlots = 96;

/** What dealt a hit. */
enum class Attacker {
    None,      /**< A hit no site described. */
    Character, /**< A party member: `who` is the character, 0 Toan to 5 Osmond. */
    Monster,   /**< A monster: `who` is its place on the floor, 0 to 15. */
    Item,      /**< A thrown item or a gem's effect. */
    Bomb,      /**< A bomb's blast. */
    Floor,     /**< A trap, or the floor's own script. */
};

/** The move that made a hit. */
enum class Move {
    Unknown,  /**< Not described, or an action retail's moves don't name. */
    Combo,    /**< A step of a combo: `step` from 1. */
    Finisher, /**< A combo's last step: `step` its place in the combo. */
    Charged,  /**< A charged attack or spell: `step` its level, from 1. */
    Special,  /**< A pack's own kind of move, named so by its event. */
    Shot,     /**< A shot, a spell or a weapon's effect. */
    Thrown,   /**< A thrown item. */
    Blast,    /**< A bomb's blast. */
    Trap,     /**< A trap. */
    Attack,   /**< A monster's attack: its action and the point its sphere rides on. */
};

/** The names moves go by in documents, events and hooks ("combo"); "" for Unknown. */
std::string_view MoveName(Move move);

/** The move a name stands for, or none. */
std::optional<Move> MoveNamed(std::string_view name);

/** One hit's description. */
struct Hit {
    Attacker    attacker = Attacker::None;
    int         who = -1; /**< The character (0 to 5) or the monster's place, or -1. */
    Move        move = Move::Unknown;
    int         step = 0;      /**< The combo step or charge level, or 0. */
    int         action = -1;   /**< The action that made it, by its key table's number: a character's, or the one a monster's sphere is live in. */
    bool        aimed = false; /**< A character's action of the aimed view (its own table). */
    int         event = -1;    /**< A character's: its event's place in its track (Events(character, aimed)); -1 none. */
    int         species = -1;  /**< A monster's species table entry; -1 none. */
    int         sphere = -1;   /**< A monster's attack sphere, 0 to 15; -1 a shot or none. */
    std::string point;         /**< The frame the hit rides on: a weapon's point, a monster's sphere's; empty for none. */
    float       poise = 0.0f;   /**< Poise damage it deals. */
    float       stamina = 0.0f; /**< Stamina damage it deals to a guard. */
};

/** A move and its step. */
struct MoveStep {
    Move move = Move::Unknown;
    int  step = 0;
};

/**
 * The move retail's code makes with `character`'s `action` (its key table's number), as the game's own actions play them: Toan's combo
 * 36 to 39 and finisher 40, his charged 3 and 24; Goro's swing 36 and charge 14; Ungaga's combo 37 and 38, finisher 39 and charge 14;
 * Xiao's and Ruby's shots, Ruby's charged spell 16. Unknown for another.
 */
MoveStep RetailMove(Character character, int action, bool aimed);

/** A character's hit from an event of its track: its move (the event's own `move`, else retail's), its action, place, values and point. */
Hit FromEvent(Character character, bool aimed, const Event &event, std::string_view point);

/** Forgets slot's description: the slot holds a new record. */
void Reset(int slot);

/** Describes the record in slot. A slot out of range (a record the game couldn't make, -1) is ignored. */
void Describe(int slot, Hit hit);

/** The description of the record in slot: Attacker::None where no site described it. Null for a slot out of range. */
const Hit *Find(int slot);

/**
 * Forgets every description, and every shot's (tests). The game needn't: each record's is reset as the record is made, each shot's as the
 * shot starts.
 */
void Clear();

/**
 * While a firing is set, a shot that starts (`Load`) carries it. An event that fires a shot sets it around the call that starts the shot;
 * a shot that starts with none set carries nothing and is described by its owner alone.
 */
void BeginFiring(const Hit &hit);
void EndFiring();

/** The shot in `shooter`'s `slot` starts: it carries the firing set now, or nothing. */
void Load(const void *shooter, int slot);

/** What the shot in `shooter`'s `slot` carries, or none. */
const Hit *Carried(const void *shooter, int slot);

/** A party member's name for a trace: "Toan" for 0, up to "Osmond" for 5. */
std::string_view CharacterTitle(int character);

/** The hit for a trace: "Toan finisher 5 (action 40)", "monster 3 attack (action 12, dcol0)", "bomb blast". */
std::string Name(const Hit &hit);

} // namespace dc::combat::hits
