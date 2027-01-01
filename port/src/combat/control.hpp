#pragma once

/**
 * @file
 * Enemy control (docs/COMBAT_FRAMEWORK.md, "Enemy control"): the framework takes a monster from its script, plays a sequence of its own
 * motions by name (a knockdown, a stagger, a pack's own), and hands it back, the script then starting its loop again, as after its hit
 * handler. This keeps each of the floor's 16 monsters' hold, its handle (which a later monster in the place doesn't answer to), and what a
 * script or pack has asked of it; port/src/game/monster_control.cpp plays what it says. This header includes no PS2 headers.
 */

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dc::combat {

/** The monsters a floor holds at once (CMonstorUnit's places). */
inline constexpr int kMonsterSlots = 16;

/** A motion of a model's key table: its name, first frame, the frame after its last, and the frames it plays a tick (0 unsaid). */
struct MotionKey {
    std::string name;
    int         start = 0;
    int         end = 0;
    float       speed = 0.0f;
};

/**
 * A model's motions, in its key table's order, which is how its script numbers them: the KEY commands of its converted configuration
 * (dun/monstor/<model>.game.json, its info profile), read once a model. Empty for a model without one.
 */
const std::vector<MotionKey> &MotionKeys(const std::string &model);

/** The number of model's motion called name, or -1. */
int MotionIndex(const std::string &model, std::string_view name);

/** Forgets the motions read (the data or the packs changed; tests). */
void ForgetMotionKeys();

/** Gives model these motions, as if read (tests). */
void UseMotionKeys(const std::string &model, std::vector<MotionKey> keys);

/** One motion of a reaction. */
struct MotionStep {
    std::string motion;           /**< The motion's name in the model's key table. */
    int         loop_ticks = 0;   /**< 0 plays it once; otherwise it loops for this many ticks. */
    float       speed = -1.0f;    /**< Frames a tick; below 0, the key table's own. */
    int         until = -1;       /**< Played once: ends at this frame from the motion's first; below 0, at its last. */
    bool        carry_on = false; /**< Goes on with the motion the step before left playing, at this speed. */
};

/** The state a held monster is in: down (lying on the ground, hit as columns of its standing height: ReachesDowned), or staggered. */
enum class State { Downed, Staggered };

/** The state's name in events and calls: "downed", "staggered". */
std::string_view StateName(State state);

/** What a monster does while the framework holds it. */
struct Reaction {
    std::string             name;                     /**< "down", "stagger", or a pack's own name: what events and the trace call it. */
    std::vector<MotionStep> steps;                    /**< Played in order. */
    std::string             lock_on;                  /**< A frame the lock-on aims at meanwhile ("face"), or empty. */
    State                   state = State::Staggered; /**< The state it puts the monster in. */
};

/** Where a down's frames are: where its fall (damage_2) reaches the ground and lies still, and where its get-up (get_up) is upright. */
struct DownMarks {
    int ground = 0;
    int still = 0;
    int upright = 0;
};

/** What the game does for a held monster this tick. */
enum class HoldAction {
    None,    /**< Nothing new: the step plays on. */
    Play,    /**< Start HoldTick::step. */
    Release, /**< The reaction is over: give the monster back to its script. */
};

struct HoldTick {
    HoldAction  action = HoldAction::None;
    std::size_t step = 0;
};

/** Starts holding slot with reaction, replacing a hold it had: its first step, or Release for a reaction with none. */
HoldTick Hold(int slot, Reaction reaction);

/** Whether slot is held. */
bool Held(int slot);

/** The reaction slot is held with, or null. */
const Reaction *HeldReaction(int slot);

/** The step of slot's hold now playing (0 for none). */
std::size_t HeldStep(int slot);

/**
 * One tick of slot's hold. frame: how far the motion has played, in frames from its first; motion_ended: it has reached its last. A step
 * played once ends at its until frame or at its motion's end, whichever comes first, but not on the tick it started, whose motion the
 * character has yet to take up.
 */
HoldTick StepHold(int slot, float frame, bool motion_ended);

/** Stops holding slot. */
void Release(int slot);

/** Stops holding every slot, and forgets every request: the floor's monsters are gone. */
void ReleaseAll();

/**
 * A knockdown from a model's key table: its heavy hit (damage_2), then its get-up (get_up). With marks, the fall and the get-up play at
 * their own speed and only the time on the ground gives way, so the down lasts `ticks`: the roll on the ground sped up (at most 3x), the
 * lying still left out, and the monster back to its script once on its feet. Without them both play whole. None when it lacks either:
 * many models keep both keys as placeholders on their idle's frames (the Dasher, the Golem, the Lich...), which can't fall, so a key
 * counts only with frames of its own: some, and not its idle's (the table's first) or the other's.
 */
std::optional<Reaction> DownReaction(std::span<const MotionKey> keys, const DownMarks *marks, int ticks);

/**
 * A stagger for a monster that can't fall: its own hit reaction, then a moment standing without attacking. Master Utan (c14a) kneels and
 * pants, as he does in retail when hit on a foot, with the lock-on on his face. None when the model has no hit reaction.
 */
std::optional<Reaction> StaggerReaction(std::string_view model, std::span<const MotionKey> keys);

/**
 * Whether a hit's sphere reaches a lying monster's sphere. Its spheres lie on the floor, under most swings, so while it's down each is a
 * column, as the player's body is: as near across the ground as the two radii, at any height from low to high, the span it stood in.
 */
bool ReachesDowned(const float *hit, float hit_radius, const float *sphere, float sphere_radius, float low, float high);

/** A live monster as the framework knows it. */
struct Enemy {
    int         handle = -1;  /**< What scripts know it by: no later monster in its place answers to it. */
    int         slot = -1;    /**< Its place on the floor, 0 to 15. */
    int         species = -1; /**< Its species table entry. */
    std::string model;        /**< Its model ("e03a"), to name its motions. */
};

/** A monster takes slot (SetupViewMonstor): a new handle. */
void MonsterStarted(int slot, int species, std::string model);

/** The monster in slot is gone (defeated, or the floor cleared): its handle answers no more, its hold and request are dropped. */
void MonsterGone(int slot);

/** The live monster in slot, or null. */
const Enemy *EnemyAt(int slot);

/** The live monster a handle names, or null: a stale handle (its monster gone) names none. */
const Enemy *EnemyOf(int handle);

/** Every live monster, by slot. */
std::vector<Enemy> Enemies();

/** What a script or pack may ask of a monster, which the game takes up as the monster's next tick starts. */
struct Request {
    enum class Kind { Hold, Release };
    Kind     kind = Kind::Hold;
    Reaction reaction; /**< A hold's. */
};

/** Asks slot's live monster for request, replacing what it was asked before. False for a slot with none. */
bool Ask(int slot, Request request);

/** Whether slot's monster has been asked something not yet taken up. */
bool Asked(int slot);

/** What slot's monster was asked, taken: none where nothing was. */
std::optional<Request> TakeRequest(int slot);

/** The most damage scripts may have waiting for a monster at once (game.combat.damage's most, which a frame's calls add up to). */
inline constexpr int kMostScriptDamage = 1000000;

/** Damage a script dealt slot's live monster (game.combat.damage), taken as its next tick starts, added to any waiting (to
    kMostScriptDamage): what waits now, 0 for a slot with none. Dropped with the monster. */
int AskDamage(int slot, int amount);

/** The damage waiting for slot's monster, taken: 0 where none. */
int TakeDamage(int slot);

/** Ticks left of the slow a script gave slot's monster (game.combat.status_add), 0 for none: retail's own slow lasts until a stop,
    poison or anger ends it, so the port counts a script's down (CMonstorUnit's tick) and ends it. */
int ScriptSlow(int slot);

/** Sets the ticks left of a script's slow on slot's live monster; 0 for none. */
void SetScriptSlow(int slot, int ticks);

/** The colour a script draws a monster in (game.entities.tint): each channel, 0 to 1, multiplies the lights it's drawn in (1, 1, 1
    leaves it as it is), for frames more ticks it's drawn. */
struct Tint {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    int   frames = 0;
};

/** Sets slot's live monster's tint, replacing any; frames 0 ends it. False where the slot has no monster. Dropped with the monster. */
bool SetTint(int slot, Tint tint);

/** Slot's tint while it lasts (frames above 0), else nothing. */
std::optional<Tint> TintOf(int slot);

/** One tick of slot's monster: its tint's frames counted down. */
void StepTint(int slot);

/** The size a pack's script draws a monster at (game.entities.scale_set): factor times its own size, model and shadow. */
struct Scale {
    double      factor = 1.0; /**< As the script gave it: the character is drawn at its float. */
    std::string owner; /**< The pack whose it is: another pack's script can't change it. */
};

/** Sets slot's live monster's scale, or with nothing gives it back its own size. False where the slot has no monster. Dropped with the
    monster; port/src/game/monster_control.cpp applies it on the monster's tick and puts its own size back. */
bool SetScale(int slot, std::optional<Scale> scale);

/** Slot's scale, or nullptr where none is asked. */
const Scale *ScaleOf(int slot);

/** A pack's scales given back (its scripts suspended): each monster it scaled drawn at its own size again. */
void ForgetScalesOf(std::string_view owner);

} // namespace dc::combat
