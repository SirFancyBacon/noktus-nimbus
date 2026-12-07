#pragma once

/**
 * @file
 * Combat actions (docs/COMBAT_ACTIONS.md): what each of a character's actions does at which of its frames, an event track an action, as
 * the game's own `gameplay/combat/actions.json` says and a pack may replace: its attacks (spheres at the weapon's points, their size,
 * damage and knockback) and the sounds its timing plays. An event's frames are the action's own, from its first frame in the character's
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

/** One event of an action's track. */
struct Event {
    enum class Type { Attack, Sound };
    Type        type = Type::Attack;
    int         action = 0; /**< Its action's number in the character's key table. */
    std::string name;       /**< Its action's name, as the key table has it, for the reader. */
    double      from = 0.0; /**< Its first frame, from its action's first. */
    double      to = 0.0;   /**< Its last frame, from its action's first: included, or not where `until`. */
    bool        until = false;

    // An attack: a sphere of `radius` at each of the held weapon's `points`, in turn.
    std::vector<std::string> points;
    float                    radius = 0.0f;
    float                    damage = 1.0f; /**< What the attack's damage is multiplied by, from this event on in the tick. */
    int                      attack = 0;    /**< The hit's attack number (0 a swing, 1 a charge's run, 2 a charge, 3 a special). */
    std::optional<Knockback> knockback;

    // A sound.
    int sound = 0;
};

/** Reads the actions' document (gameplay/combat/actions.json), the highest-priority pack's or the data's; with none, no events. */
void LoadActions();

/**
 * The events of `character`'s actions whose frames hold `time` (the character's motion time, on its whole timeline), in the document's
 * order, each action placed at `start(action)` (its key table's first frame; none for an action the character hasn't).
 */
std::vector<const Event *> ActiveEvents(Character character, float time, const std::function<std::optional<float>(int action)> &start);

/** Reads an actions' document from its text (for tests and tools); false, with `why`, where it isn't one, the events then none. */
bool LoadActionsText(std::string_view text, std::string *why = nullptr);

/** Every event of `character`'s, for tests and tools. */
const std::vector<Event> &Events(Character character);

/** The character's name in the document ("toan"). */
std::string_view CharacterName(Character character);

} // namespace dc::combat
