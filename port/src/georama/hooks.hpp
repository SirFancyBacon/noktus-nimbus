#pragma once

#include "hooks/hooks.hpp"

/**
 * The Georama's hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::georama {

/**
 * vanilla:georama.place: a part the player is about to set down in the Georama (CEditGround::SetMapParts from the edit cursor), once
 * the game has found it fits and has a copy and a place for it. Before handlers may cancel it; after handlers hear it set down. A
 * town rebuilt from its save, or cleared, places its parts without asking.
 */
struct PartPlace {
    /** The town, MapNo 0 Norune to 4 Yellow Drops. */
    int town = -1;
    /** The part chosen, 0 to 23 (docs/GEORAMA.md, "Parts"). */
    int part = -1;
    /** Where it's set down, in the town's units. */
    float x = 0.0f;
    float z = 0.0f;
    /** Its turn, as the game keeps it: -1, 0, 1 or 2 quarter turns (a bridge takes the river's). */
    int rotation = 0;
    /** The copies set down before this one, and the copies held (0 for a part the game doesn't count; a bridge's are those of the
        part the game counts for the river's bridge piece). */
    int placed = 0;
    int stock = 0;
    /** A part the player picked up to move (the edit menu's replace), set down again: its copy came back as it was picked up, and
        a cancel is refused, which would take a part the town has out of it. */
    bool moved = false;
    bool cancelled = false;
};

hooks::Event<PartPlace> &PlaceHook();

/**
 * While one is alive, CEditGround::SetMapParts places the player's own part (the edit cursor's Cross), which the hook hears.
 */
class PlayerPlacing {
public:
    PlayerPlacing(int town, int part, bool moved);
    ~PlayerPlacing();
    PlayerPlacing(const PlayerPlacing &) = delete;
    PlayerPlacing &operator=(const PlayerPlacing &) = delete;
};

/**
 * Asks the before handlers, in the player's placement (PlayerPlacing), once the game has found it can set the part down: false where
 * one cancelled it (a moved part's cancel refused). Outside a placement of the player's, a second time in one, or with no handler,
 * true.
 */
bool PlaceGoesAhead(float x, float z, int rotation, int placed, int stock);

/**
 * Tells the after handlers of the player's placement that PlaceGoesAhead let through and the game set down.
 */
void PartWasPlaced();

} // namespace dc::georama
