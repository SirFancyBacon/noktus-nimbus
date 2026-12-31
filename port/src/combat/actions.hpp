#pragma once

/**
 * @file
 * Combat actions (docs/COMBAT_ACTIONS.md): what each of a character's actions does at which of its frames, an event track an action, as
 * the game's own `gameplay/combat/actions.json` says and a pack may replace: its attacks (spheres at the weapon's points, their size,
 * damage and knockback), shots, sounds, weapon trails, moves, leaps, camera shakes and weapon wear. An event's frames are the action's own, from its first frame in the character's
 * key table (`KEY`), so an action moved or lengthened keeps its events where they belong in it. The game's own document holds retail's
 * events, frame for frame. This header includes no PS2 headers.
 */

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dc::combat {

/** The characters, in the game's order (its party numbers). */
enum class Character { Toan, Xiao, Goro, Ruby, Ungaga, Osmond };

/** How hard a hit throws what it hits back. */
struct Knockback {
    float speed = 0.0f;
    float decay = 0.0f;
};

/** The shots an event can fire: retail's, each its character's way of placing and aiming it (docs/COMBAT_ACTIONS.md). */
enum class Shot {
    Pebble,    /**< Xiao's: from a weapon point, forward, at the locked target or along the aimed view, at `speed`. */
    Spell,     /**< Ruby's: from the character's `weapon` frame, forward or at the target; `twin` fires its echo after it. */
    Shockwave, /**< Goro's: from a weapon point, up, with its knockback on the last hit record. */
};

/** Which of a charge an event plays on: Ruby's spell, held its full 60 ticks or let go short. */
enum class Charge { Any, Full, Short };

/** One event of an action's track. */
struct Event {
    enum class Type { Attack, Sound, Trail, Move, Shake, Leap, Wear, Shot, EndChargeGlow, Armor, Invincible };
    Type        type = Type::Attack;
    int         action = 0; /**< Its action's number in the character's key table. */
    std::string name;       /**< Its action's name, as the key table has it, for the reader. */
    double      from = 0.0; /**< Its first frame, from its action's first: included, or not where `after`. */
    double      to = 0.0;   /**< Its last frame, from its action's first: included, or not where `until`. */
    bool        after = false;
    bool        until = false;
    bool        in_action = false; /**< Plays only while the character's logic is in its action (its number), not just its frames. */
    Charge      charge = Charge::Any;

    // An attack: a sphere of `radius` at each of the held weapon's `points`, in turn, then a capsule of `radius` along each of its
    // `capsules` (two points, its ends; docs/COMBAT_ACTIONS.md, "Capsules"). A shot: from `points[0]` (pebble, shockwave).
    std::vector<std::string>                points;
    std::vector<std::array<std::string, 2>> capsules;
    float                    radius = 0.0f;
    float                    damage = 1.0f; /**< An attack's: what damage is multiplied by from then on in the tick; a shot's: its own. */
    int                      attack = 0;    /**< The hit's attack number (0 a swing, 1 a charge's run, 2 a charge, 3 a special). */
    std::optional<Knockback> knockback;
    // What an attack's or a shot's hits are (combat/hits.hpp): its move's name, where it isn't retail's for the action ("combo",
    // "finisher", "charged", "special", "shot"), and its step; the poise and stamina damage each hit deals.
    std::string        move;
    std::optional<int> step;
    float              poise = 0.0f;
    float              stamina = 0.0f;

    // A sound.
    int sound = 0;

    // A weapon trail: held `hold` ticks, fading by `fade`, then by `fade_out`.
    int   hold = 0;
    float fade = 0.0f;
    float fade_out = 0.0f;

    // A move: the push the character's action carries it along by, and what a tick takes from it.
    float power = 0.0f;
    float power_decay = 0.0f;

    // A camera shake: its height, what a tick takes from it, its ticks.
    float shake = 0.0f;
    float shake_decay = 0.0f;
    int   shake_frames = 0;

    // A leap: straight up, landing after `leap_frames` ticks under `gravity`.
    float gravity = 0.0f;
    float leap_frames = 0.0f;

    // Wear on the held weapon.
    float wear = 0.0f;

    // Armour: while it's live, hits on the character come to vanilla:combat.player_damage with this armour (docs/COMBAT_FRAMEWORK.md,
    // "Armour"). An invincible event has none: while it's live, no hit lands.
    float armor = 0.0f;

    // A shot.
    Shot  shot = Shot::Pebble;
    float speed = 0.0f;
    bool  twin = false;
};

/**
 * An event's frame on the character's timeline: its action's first plus its own, as retail's literal frames are (a double rounded to the
 * float the game compares with, so 820 and 5.3 make 825.3f).
 */
float Placed(float start, double frame);

/**
 * The joint a character's upper body tilts at toward a locked-on target standing higher or lower (docs/COMBAT_ACTIONS.md, "Pivot"): it
 * and all under it (arms, head, weapon) tilt up or down about the character's side, never turning, so a swing follows.
 */
struct Pivot {
    std::string point;         /**< The joint, by its frame's name. */
    float       most = 30.0f;  /**< The most it tilts, in degrees. */
    float       level = 8.0f;  /**< How high over the character's feet a target needs no tilt (retail's lock-on point over a monster). */
};

/**
 * A character's body as a target (the player's "hurtbox"): an upright cylinder from its feet, `height` tall, `radius` around (retail's
 * a line: radius 0). Hits test it; monsters aim at its top. And where it tilts toward its target, if it does.
 */
struct Body {
    float                height = 0.0f;
    float                radius = 0.0f;
    std::optional<Pivot> pivot;
};

/** `character`'s body as the document gives it; none where it doesn't (the game's own heights then). */
std::optional<Body> BodyOf(Character character);

/** Reads the actions' document (gameplay/combat/actions.json), the highest-priority pack's or the data's; with none, no events. */
void LoadActions();

/**
 * The events of `character`'s actions whose frames hold `time` (the character's motion time, on its whole timeline), in the document's
 * order, each action placed at `start(action)` (its key table's first frame; none for an action the character hasn't): its actions', or
 * where `aimed` its aimed view's (the first-person hands', their own key table).
 */
std::vector<const Event *> ActiveEvents(Character character, bool aimed, float time, const std::function<std::optional<float>(int action)> &start);

/** Reads an actions' document from its text (for tests and tools); false, with `why`, where it isn't one, the events then none. */
bool LoadActionsText(std::string_view text, std::string *why = nullptr);

/** Every event of `character`'s actions, or where `aimed` its aimed view's, for tests and tools. */
const std::vector<Event> &Events(Character character, bool aimed = false);

/** The character's name in the document ("toan"). */
std::string_view CharacterName(Character character);

} // namespace dc::combat
