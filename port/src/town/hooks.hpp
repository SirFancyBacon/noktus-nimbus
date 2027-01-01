#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "hooks/hooks.hpp"

/**
 * The town framework's hooks (docs/HOOKS.md, "The hooks"): a town's or an interior's event programs.
 */
namespace dc::town {

/**
 * Why a town's or an interior's event program was asked for: what asked for it (docs/HOOKS.md, "town.event_start").
 */
enum class EventReason {
    Arrival,         /**< Entering the town: the map's start program, else 128, which places the player by the map before. */
    InteriorArrival, /**< Entering an interior: its start program, else 128. */
    LeaveInterior,   /**< Back in the town from an interior, the program the interior's own program named. */
    Talk,            /**< Cross by a villager: 0x100, which opens the talk. */
    AutoTalk,        /**< A villager's own talk program, asked each frame the player is near (the map script's TALK_EVENT). */
    TalkChoice,      /**< The program a talk's choice runs. */
    ItemShown,       /**< The port's item-get program (kEventItemGet), a quest showing an item received at the end of a talk. */
    Hour,            /**< The hour turning: 0x84. */
    Gate,            /**< Standing at the dungeon's gate: 130, asked each frame there. */
    Door,            /**< Cross at a door with a program of its own. */
    Spot,            /**< An event point in range, asked each frame until its completion flag is set. */
    Ladder,          /**< Cross at a ladder: the system script's program 1. */
    Ground,          /**< Landing on ground with a program (an interior's: each frame on it). */
    Poly,            /**< Cross at a polygon with a program. */
    PartCompleted,   /**< A Georama part completed: 200 and its number, asked each frame until its program marks it. */
    GeoramaMenu,     /**< A part's event picked in the Georama menu: 200 and its number. */
    TownComplete,    /**< Every request of the town met: 0x83. */
    StoryRequest,    /**< Matataki's story request: 0xB. */
    Chain,           /**< The program an event's end fades out to. */
    MapJump,         /**< The town menu's jump on the world map, or a script's transition: the system script's program 2, the jump already asked. */
    Fishing,         /**< A fishing menu (the fishing framework's Circle and Square: 0x85, 0x86). */
    Debug,           /**< The debug menu, the second pad's Square, or --town-event. */
};

/**
 * What a program did on its first tick, for after handlers.
 */
enum class EventOutcome {
    Running, /**< It waits: the event plays on. */
    Ended,   /**< It ran to its end at once (nothing to show, or a talk opening). */
    Missing, /**< The script has no such program. */
};

/**
 * vanilla:town.event_start: a town's or an interior's event program about to start (EdEventInit, from the town's or interior's
 * take), with the reason it was asked for. Before handlers may cancel it or give another program of the same script, where the
 * reason allows (CancelAllowed, ChangeAllowed); after handlers hear it once its first tick has run.
 */
struct EventStart {
    /** MapNo: a town 0 Norune to 4 Yellow Drops (the declaration's town; none for another map), or another map. */
    int map = -1;
    /** In an interior; otherwise the town or map itself. */
    bool interior = false;
    /** The interior's name (EdInteriorName); empty outside one. The declaration's interior: its name, or none. */
    std::string interior_name;
    /** The system script (gedit/system); otherwise the map's. The declaration's script: map or system. */
    bool        system = false;
    EventReason reason = EventReason::Debug;
    /** The program: what before handlers may change, where the reason allows, to what it allows (CheckChange). */
    int program = 0;
    /** The villager talked to (talk_chara_info_id) for talk, auto_talk, talk_choice and item_shown; -1 for the rest. */
    int villager = -1;
    /** The item shown for item_shown; -1 for the rest. */
    int item = -1;
    /** Whether the reason takes a cancel (CancelAllowed). */
    bool can_cancel = false;
    /** Whether the reason takes another program (ChangeAllowed). */
    bool can_change = false;
    /** What the program did on its first tick, as after handlers hear it; Running before. */
    EventOutcome outcome = EventOutcome::Running;
    bool         cancelled = false;
};

hooks::Event<EventStart> &EventStartHook();

/** A reason's word, as the hook's declaration and docs/HOOKS.md write it: door, talk, debug... */
std::string_view ReasonWord(EventReason reason);

/**
 * Whether a cancel is kept for a reason: not for what the story or the player's place needs (arrival, an interior's arrival or
 * leaving, a chained event, the Matataki request, town complete, a completed part, the map jump, a ladder, the hour, a fishing
 * menu), nor for a villager speaking first (an auto talk, mostly the story's; as vanilla:dialog.talk refuses it).
 */
bool CancelAllowed(EventReason reason);

/**
 * Whether another program is kept for a reason: only for a door (another door's program) and the debug paths. Never for what
 * CancelAllowed refuses; nor for a talk (its program opens the talk the game has set up), a talk's choice or an
 * item shown; nor for what's asked each frame the player stands there (the gate, a spot, ground), whose changed program would
 * start again the frame it ended, before the player could step away; nor for a place (its programs lie on the ground's
 * polygons, of which the game gathers only those around the player, so the others can't be offered) or the Georama menu.
 */
bool ChangeAllowed(EventReason reason);

/**
 * Programs the debug paths may not be changed to, as other reasons start them: 128 (arrival), 0x83 (town complete), 0xB (the
 * Matataki request), 0x84 (the hour), 0x85 and 0x86 (the fishing menus), 0x100 (a talk), 200 to 299 (the Georama's parts). A
 * villager's own talk program is asked of the map (EventPrograms::talk). Not every other reason's program: a door may be
 * changed only to what EventPrograms::door allows.
 */
bool ReservedProgram(int program);

/**
 * What a change is checked against: the loaded script's programs.
 */
struct EventPrograms {
    std::function<bool(int program)> has;  /**< The script has it (CRunScript::check_program). */
    std::function<bool(int program)> talk; /**< It's a villager's own talk program on this map (VILLAGER_INFO's talk_event_no). */
    std::function<bool(int program)> door; /**< A door point of the map, open as the take reads it, starts it. */
};

/**
 * What became of a handler's program.
 */
enum class ChangeCheck {
    Same,      /**< No change. */
    Kept,      /**< The program starts in the game's place. */
    Refused,   /**< The reason takes no change. */
    NoProgram, /**< 0 or less, the port's item-get program, or one the script lacks. */
    NotADoors, /**< For a door: no other door of the map starts it. */
    Reserved,  /**< For the debug paths: another reason's program (ReservedProgram, a villager's talk program). */
};

/**
 * Checks a handler's program (told) against the game's start: kept only where the reason allows a change, the script has the
 * program, more than 0, it isn't the port's item-get program, and it's what the reason may change to: for a door another door's
 * program, for the debug paths any program but a reserved one.
 */
ChangeCheck CheckChange(const EventStart &game, int told, const EventPrograms &programs);

/**
 * Runs the before handlers on a start and checks what they leave: only the program and the cancel come back. A cancel the
 * reason refuses, or a program CheckChange doesn't keep, is reported once a session for each reason and kind and left out. True
 * when the start goes ahead, with start.program the program; otherwise the cancelled handlers have heard it.
 */
bool EventStartGoesAhead(EventStart &start, const EventPrograms &programs);

/**
 * Tells the after handlers of a start that went ahead, with its outcome.
 */
void EventStarted(const EventStart &start);

/**
 * One asking for a program, as the latch compares them.
 */
struct Asked {
    EventReason reason = EventReason::Debug;
    bool        system = false;
    bool        interior = false;
    int         map = -1;      /**< MapNo. */
    int         villager = -1; /**< The villager talked to, for the talks (EventStart's villager). */
    int         program = 0;   /**< As asked, before handlers. */

    bool operator==(const Asked &) const = default;
};

/**
 * Holds the decision on an asking while the same asking comes again on consecutive frames (the gate, a spot, an auto talk and an
 * interior's ground are asked each frame), so its handlers run once for it. A frame without it ends it. The decision is the
 * handlers' of that first frame: while any handler remains, one added or taken away while it holds changes nothing until the
 * asking ends (with none left, the game asks nothing and its own path runs).
 */
class EventLatch {
public:
    /**
     * The decision kept for now, if the same was asked on the frame before; it's then kept for the next frame too. Null otherwise.
     */
    const EventStart *Held(const Asked &now, std::int64_t frame);

    /**
     * Keeps the decision taken on now in this frame.
     */
    void Keep(const Asked &now, std::int64_t frame, const EventStart &decided);

    /**
     * Forgets the decision.
     */
    void Clear() { kept_ = false; }

private:
    Asked        asked_;
    std::int64_t frame_ = 0;
    EventStart   decided_;
    bool         kept_ = false;
};

/**
 * What a town's or an interior's take asks EdEventInit to start, besides the program: why, and from which script.
 */
struct EventAsk {
    EventReason reason = EventReason::Debug;
    bool        system = false;
    bool        interior = false;
};

/**
 * The game's side of the hook in EdEventInit, after the script is loaded and before the program runs; the caller asks only where
 * a handler is (EventStartHook().Active()). An asking the latch holds takes its decision again without handlers; otherwise the
 * before handlers run on it (on the map, interior, villager and item in play). False when the start is cancelled: a talk's hold
 * on the Mayor's supplies is released and an item shown's item forgotten, and the caller takes the game's path for a program
 * with nothing to show. Otherwise program is the one to run.
 */
bool EventStartTakes(const EventAsk &ask, int &program);

/**
 * Forgets the decision the latch holds and which refusals have been said (each test starts afresh).
 */
void ForgetEventStarts();

/**
 * Tells the after handlers of the start EventStartTakes last let go ahead, with what its first tick returned (1 running, 0
 * ended, -1 missing); nothing for an asking they've heard already.
 */
void EventStartRan(int run);

} // namespace dc::town
