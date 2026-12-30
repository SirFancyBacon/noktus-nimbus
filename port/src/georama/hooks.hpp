#pragma once

#include <cstdint>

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

private:
    int previous_ = 0; // where part_allowed was asked before it, put back after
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

/**
 * vanilla:georama.part_allowed: whether a part may stand at a place in the Georama where the game's checks of the place found it may
 * (CEditArea::CheckParts), for the edit cursor's preview and as the player sets it down. Handlers may refuse it (allowed 0), never allow
 * what the game refuses. Not asked for a bridge or a part standing on the river (the river piece decides those), nor for a part
 * picked up to move.
 */
struct PartAllowedAsk {
    /** The town, MapNo 0 Norune to 4 Yellow Drops. */
    int town = -1;
    /** The part, 0 to 23, and its kind, CMapParts::subtype: 0 a building or the ground, 1 a road, 2 a river, 4 a lake. */
    int part = -1;
    int kind = 0;
    /** Where the cursor is, in the town's units (as vanilla:georama.place gives it), and the turn (-1 to 2 quarter turns). */
    float x = 0.0f;
    float z = 0.0f;
    int   rotation = 0;
    /** 1 allowed, 0 refused: what handlers change. */
    int allowed = 1;
};

hooks::Point<PartAllowedAsk> &PartAllowedHook();

/**
 * While one is alive, the edit cursor's preview asks whether its part may stand where it is (CEditGround::DrawPartsCursor): frame
 * the game's frame (the preview asks twice in one, which share an answer); moving, a part picked up to move, which isn't asked.
 */
class CursorPreview {
public:
    CursorPreview(std::int64_t frame, bool moving);
    ~CursorPreview();
    CursorPreview(const CursorPreview &) = delete;
    CursorPreview &operator=(const CursorPreview &) = delete;

private:
    int previous_ = 0; // where part_allowed was asked before it, put back after
};

/**
 * Whether handlers let a part stand where the game's checks found it may, in the player's placement (PlayerPlacing, asked afresh) or
 * the cursor's preview (CursorPreview, one answer a frame) only: a town rebuilt from its save, a part picked up to move, a bridge and
 * a part on the river are never asked. Otherwise, or with no handler, true.
 */
bool PartAllowed(int town, int part, int kind, float x, float z, int rotation);

/**
 * The town's requests as last checked are forgotten (a town loaded or set up again): the next CEditGround::RequestCheck only
 * notes them, posting no game.georama.request_changed for what the load brought.
 */
void ForgetRequests();

/**
 * After CEditGround::RequestCheck worked out a town's requests (0 or 1 per part): posts game.georama.request_changed for each part
 * whose request turned met or unmet since the last check, unless the requests were forgotten since or the town changed.
 */
void RequestsChecked(int town, const int (&requests)[24]);

} // namespace dc::georama
