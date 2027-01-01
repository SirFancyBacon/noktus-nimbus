#pragma once

#include <functional>
#include <optional>
#include <string_view>

#include "hooks/hooks.hpp"

/**
 * The world's hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::world {

/**
 * Why the game moves to another map. The declaration's reason.
 */
enum class JumpReason {
    WorldMap,     /**< world_map: a town's Move menu (the world map, or the dungeon question before it opens) or a town edge's world map. */
    DungeonGate,  /**< dungeon_gate: a town's dungeon gate said yes. */
    Event,        /**< event: an event program's _MAP_JUMP, in a town, an interior or a dungeon (story, a field's exits, a floor's way back). */
    Escape,       /**< escape: Escape Powder or half the money, from the dungeon menu (already spent). */
    LeaveDungeon, /**< leave_dungeon: the floor select's Leave. */
    GameOver,     /**< game_over: the party knocked out, or given up (the money already halved). */
    Load,         /**< load: a save loaded (the title's Load, the pause menu's, --jump load). */
    Title,        /**< title: the title, the attract movie, the opening, a new game, quitting to the title. */
    Reload,       /**< reload: the same map again, for a language change. */
    Developer,    /**< developer: the developer menu, its chords, --jump, the dungeon loader. */
    Script,       /**< script: a pack's script (game.world.transition), made as the Move menu makes a jump. */
    Other,        /**< other: a jump taken that no request was heard for. */
};

/**
 * A reason's name as the declaration writes it ("world_map").
 */
std::string_view JumpReasonName(JumpReason reason);

/**
 * vanilla:world.map_jump: the game moving to another map (a town, a field, a dungeon, the opening, the title). Before handlers hear
 * it where the game asks for it, while the old area still runs, and may cancel it or change the map where the reason lets them;
 * after handlers once it's taken (GameFollowMapJump), the old area gone and the new one not yet loaded. Maps are retail's numbers
 * (GameFollowMapJump): 0 to 199 towns and fields, 200 to 206 the dungeons, 400 the opening, 800 the title, 801 the attract movie,
 * 1000 the ending's save.
 */
struct MapJumpRequest {
    /** The map left (MapNo at the request); -1 none. */
    int from = -1;
    /** The map asked for: what before handlers may change, where the reason lets them (MapJumpRules). */
    int to = -1;
    /** The program the arrival runs (StartEventNo); -1 the map's own start. Never changed. */
    int        event = -1;
    JumpReason reason = JumpReason::Other;
    /** Whether this reason honours a cancel. */
    bool can_cancel = false;
    /** Whether this reason honours a changed to. */
    bool can_change = false;
    bool cancelled = false;
};

hooks::Event<MapJumpRequest> &MapJumpHook();

/**
 * What a reason lets before handlers do.
 */
struct JumpRules {
    bool cancel = false;
    bool change = false;
};

/**
 * Only the world map (both its paths) and a script's transition may be cancelled; only those and a dungeon gate may change their map. Every other
 * reason's before handlers are told, their cancel and change ignored. A town edge's cancel is retail's stay (StayAfterCancel).
 */
JumpRules MapJumpRules(JumpReason reason);

/**
 * A map's place on the world map (MenuGrobalMapNoTbl, 0 to 15), or -1 for a map that isn't one.
 */
int WorldPlace(int map);

/**
 * What the game makes of a request once its before handlers have run.
 */
struct JumpAnswer {
    bool go = true; /**< False: the jump is cancelled. */
    int  to = -1;   /**< The map it goes to. */
};

/**
 * Checks what the before handlers left (told) against the game's request (game): only the cancel and to come back. A cancel holds
 * where the reason lets it; a changed to where the reason lets it, the map is a world place and open says the world map offers it
 * now. Anything else leaves the game's.
 */
JumpAnswer ResolveMapJump(const MapJumpRequest &game, const MapJumpRequest &told, const std::function<bool(int map)> &open);

/**
 * Where the game asks for a jump, in place of MapJump: with no handler, MapJump at once. Otherwise runs the before handlers (unless
 * it's the jump already asked for, below), checks what they leave and calls MapJump with the map they leave, unless they cancel it.
 * False when cancelled, NextMapNo untouched. A request for the map and program an approved request named is the same jump, not
 * asked again (the town menu's world map, which its system program asks for again). A request made while this hook's handlers run
 * doesn't reach them, and is reported: from a before handler, one that can be cancelled is refused and any other made as asked;
 * from an after or a cancelled handler, every one is refused.
 */
bool RequestMapJump(int map, int event, JumpReason reason);

/**
 * Asks the before handlers about a jump an event program will make, without making it: the map it goes to, or none when cancelled.
 * The program's own _MAP_JUMP for that map is then the same jump. The town edge's world map, as it closes. With no handler, map.
 */
std::optional<int> AskMapJump(int map, int event, JumpReason reason);

/**
 * A jump the game makes without NextMapNo (a load from the pause menu or by --jump load, and the developer's --jump into a town,
 * move MapNo themselves): its before handlers are told, its cancel and change ignored, and its after handlers at NotedMapJumpTaken.
 */
void NoteMapJump(int from, int to, JumpReason reason);

/**
 * GameFollowMapJump, once it has followed NextMapNo: the after handlers, with the reason heard at its request (other where none
 * was heard). The request is then forgotten.
 */
void MapJumpTaken(int from, int to, int event);

/**
 * Tells the after handlers of a noted jump (NoteMapJump) and forgets it; nothing where none is noted. GameFollowMapJump with no
 * NextMapNo, and --jump load, which no follow comes after.
 */
void NotedMapJumpTaken();

/**
 * A town edge's world map can't be backed out of, and its program has walked the player and faded out before opening it, so a
 * cancel there is retail's own stay: the jump to the town the player is in, which loads it again (as choosing that town does).
 * Records it so the edge program's _MAP_JUMP isn't asked, and its after half isn't told: the cancelled handlers have heard it.
 * Returns the map, MapNo.
 */
int StayAfterCancel();

/**
 * Forgets a request that will never be taken (the developer menu drops NextMapNo).
 */
void ForgetMapJump();

} // namespace dc::world
