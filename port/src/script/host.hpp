#pragma once

/**
 * @file
 * The script host (docs/SCRIPTING.md; roadmap/MOD_API_LUAU.md, slice L2): packs' Luau scripts on the game's tick. Each pack's
 * scripts/main.luau runs once at start-up, in the packs' load order, in a sandboxed thread of its own; it subscribes functions to events
 * (game.events.subscribe), which the frameworks post as the tick runs and the host delivers once a tick, at its end (MGEndFrame), never
 * between ticks. A handler or a main script may wait some ticks (game.runtime.wait). Each pack has a time budget a tick and a memory cap;
 * a script error never stops the game: it is said in the log and, once for each place, in the mod report.
 */

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "script/api.hpp"

namespace dc::script {

struct Attachment;

/** The events the game sends scripts. */
enum class Event : std::uint8_t {
    RuntimeStarted,   /**< game.runtime.started: every pack's main script has run; delivered on the first tick. */
    RuntimeStopping,  /**< game.runtime.stopping: the game is closing; delivered at once, the last thing scripts hear. */
    EnemyDefeated,    /**< game.enemy_defeated: a monster killed (vanilla:combat.monster_killed's after half). */
    EnemySpawned,     /**< game.enemy_spawned: a monster placed on a dungeon floor (vanilla:enemy.spawn's). */
    ItemPickedUp,     /**< game.item_picked_up: an item come into the bag from the world (vanilla:item.pickup's). */
    ChestOpened,      /**< game.chest.opened: a dungeon's treasure box opened, its item taken (vanilla:item.pickup's, source chest). */
    ItemUsed,         /**< game.item_used: an item used, once spent (vanilla:item.use's). */
    NpcTalk,          /**< game.npc.talk: a villager's talk let through (vanilla:dialog.talk's). */
    TownEventStarted, /**< game.town.event_started: a town's or an interior's event program started (vanilla:town.event_start's). */
    DungeonGenerated, /**< game.dungeon.generated: a random floor built (vanilla:dungeon.floor_generated). */
    FishingCaught,    /**< game.fishing.caught: a fish landed and given (vanilla:fishing.catch's). */
    FishingLost,      /**< game.fishing.lost: a fish got away (vanilla:fishing.lost). */
    SceneLeft,        /**< game.scene.left: the game moving to another map, the old area gone (vanilla:world.map_jump's). */
    PiecePlaced,      /**< game.georama.piece_placed: a part the player set down in the Georama (vanilla:georama.place's). */
    // Posted where the game does it (script/bridges.hpp's Post functions), not from a hook.
    SceneEntered,       /**< game.scene.entered: a town or a dungeon loaded and handed to the player. */
    FloorEntered,       /**< game.dungeon.floor_entered: a dungeon floor begun. */
    DayPassed,          /**< game.time.day_passed: the save's day counted on. */
    PeriodChanged,      /**< game.time.period_changed: a town's time of day turned (morning, day, evening, night). */
    SaveLoaded,         /**< game.save.loaded: a save read. */
    NewGame,            /**< game.session.new_game: a new game begun. */
    QuestStageChanged,  /**< game.quest.stage_changed: a quest document's stage set. */
    QuestStarted,       /**< game.quest.started: a quest left its first stage. */
    EnemyHit,           /**< game.enemy_hit: a monster hit for damage. */
    PartyActiveChanged, /**< game.party.active_changed: the character being played changed. */
    UiChoiceMade,       /**< game.ui.choice_made: a pack's question answered or backed out of (dialog/script_choice.hpp). */
    SaveWritten,        /**< game.save.written: a save written, numbered or the autosave. */
    PartyJoined,        /**< game.party.joined: a character joined the party. */
    PartObtained,       /**< game.georama.part_obtained: a Georama part's copies gained (an Atla, a script). */
    FloorReached,       /**< game.dungeon.floor_reached: a dungeon's deepest floor reached so far. */
    KnockedOut,         /**< game.player.knocked_out: the character being played knocked out in a dungeon. */
    InteriorEntered,    /**< game.world.interior_entered: the player going into a building in a town. */
    InteriorLeft,       /**< game.world.interior_left: the player leaving a building. */
    PlayerRevived,      /**< game.player.revived: a knocked-out character brought back by a Revival Powder (a quick slot's or the menu's). */
    WeaponBroken,       /**< game.weapon.broken: a weapon's durability run out. */
    StoryFlagChanged,   /**< game.story_flag_changed: a story (game) flag set or cleared. */
    StoryValueChanged,  /**< game.story_value_changed: one of the game's 32 numbers changed. */
    MapFlagChanged,     /**< game.map_flag_changed: a map's flag set or cleared. */
    ItemGiven,          /**< game.item_given: items given by a town's program, a quest's step or a script. */
    ItemRemoved,        /**< game.item_removed: items taken by a town's program, a quest's step or a script, sold, or thrown away. */
    ShopClosed,         /**< game.shop.closed: the player left a shop. */
    ThirstChanged,      /**< game.player.thirst_changed: the character's water running low, or out. */
    DungeonDefeated,    /**< game.dungeon.defeated: the party gone back to town, every character down, half the money lost. */
    DungeonEventEnded,  /**< game.dungeon.event_ended: a dungeon's program (a floor's start, a clear, a boss scene) ended. */
    WeaponUpgraded,     /**< game.weapon.upgraded: a weapon levelled up. */
    WeaponSynthesized,  /**< game.weapon.synthesized: a weapon turned into a Synthesis Sphere. */
    TownEventEnded,     /**< game.town.event_ended: a town's or an interior's event program ended. */
    BackFloor,          /**< game.dungeon.back_floor: the party gone down to a floor's back side, or back up. */
    SceneWillEnter,     /**< game.scene.will_enter: the game about to start a mode (a town, a dungeon, the title...). */
    FloorCleared,       /**< game.dungeon.floor_cleared: the last monster gone from a floor with a clear program. */
    PartCompleted,      /**< game.georama.part_completed: an Atla part's last piece set on its board. */
    FishExchanged,      /**< game.fishing.exchanged: a prize taken for fishing points. */
    AbsGained,          /**< game.weapon.abs_gained: a weapon gained ABS (a kill or a dungeon circle). */
    ShopSold,           /**< game.shop.sold: the player sold an item to a shop. */
    WeaponEquipped,     /**< game.weapon.equipped: a character's equipped weapon changed. */
    LocationChanged,    /**< game.world.location_changed: the party's place changed (a town, an interior, a dungeon floor or side). */
    MoneyChanged,       /**< game.money.changed: the party's money changed. */
    PieceRemoved,       /**< game.georama.piece_removed: a part the player put away or picked up to move in the Georama. */
    ElementChanged,     /**< game.georama.element_changed: an element set on or taken off a part's Atla board. */
    AtlaCollected,      /**< game.georama.atla_collected: an Atla collected in a dungeon. */
    PlayerHit,          /**< game.player.hit: a monster's hit on the active character, after its damage was taken. */
    RequestChanged,     /**< game.georama.request_changed: a villager's request in a town met, or no longer. */
    ShopPurchased,      /**< game.shop.purchased: the player bought an item from a shop. */
    WeaponBuiltUp,      /**< game.weapon.built_up: a weapon built up into its next form. */
    DoorOpened,         /**< game.dungeon.door_opened: a locked room door opened with its key. */
    DoorLocked,         /**< game.dungeon.door_locked: a locked room door tried, and left shut. */
    EnemyDowned,        /**< game.enemy_downed: a monster knocked down, taken from its script (combat/control.hpp). */
    EnemyStaggered,     /**< game.enemy_staggered: a monster staggered, taken from its script. */
    EnemyRecovered,     /**< game.enemy_recovered: a downed or staggered monster's state over. */
    Count,
};

struct EventInfo {
    std::string_view name;  /**< As scripts subscribe to it: game.<area>.<event>. */
    std::string_view alias; /**< The name Jeffie's API (pr16) gives it where that differs, which subscribes to it too; empty where none. */
    std::string_view summary;
    /** The payload's fields as a Luau table type, every field always there ("none" where a word or an ID has none): the declarations and
     * the API's index are generated from it (tools/datapacks/script_api.json), and a test holds every payload posted to it. */
    std::string_view payload;
    std::string_view since = "1.0.0"; /**< The game's version it came in (X.Y.Z), as Call's. */
};

/** Every event the game sends, in Event's order. */
std::span<const EventInfo> Events();

/** A value of an event's payload. */
using Value = std::variant<bool, std::int64_t, double, std::string>;

/** One field of an event's payload: a script reads it as payload.<name>. */
struct Field {
    std::string name;
    Value       value;
};

/** What scripts may take of the game's time and memory. */
struct Limits {
    double        pack_ms = 1.0;           /**< A pack's scripts' time a tick. */
    double        total_ms = 4.0;          /**< Every pack's together, a tick: past it, the packs whose turn hasn't come wait for the next. */
    double        start_ms = 50.0;         /**< A pack's main script's, as it runs at start-up. */
    std::size_t   pack_bytes = 64 << 20;   /**< What a pack's scripts may hold, garbage collected before it's decided. */
    std::size_t   total_bytes = 256 << 20; /**< What the VM may hold, the game's libraries and payloads too. */
    int           overruns = 3;            /**< A pack whose scripts are stopped for running past their time this many times... */
    std::uint64_t overrun_ticks = 600;     /**< ...within this many ticks is suspended for the session. */
    std::size_t   queued = 4096;           /**< Handlers waiting for a pack's turn, past which more of its events are dropped. */
    double        hook_ms = 2.0;           /**< A hook handler's time, each call: the game waits on its answer. */
    double        hook_tick_ms = 8.0;      /**< A pack's hook handlers' time together, a tick: past it, they're skipped until the next. */
};

/** Where a script's print goes: by default the log, as "luau: <pack>: <text>". */
using PrintSink = std::function<void(std::string_view pack, std::string_view text)>;

/** Told when an event comes to have a script listening (true) and when it no longer has any (false): script::Bridge, for the game. */
using ListenSink = std::function<void(Event event, bool listened)>;

class Host {
public:
    explicit Host(Limits limits = {}, PrintSink print = {});
    ~Host();
    Host(const Host &) = delete;
    Host &operator=(const Host &) = delete;

    /**
     * Runs a pack's main script, source, named chunk in messages (its path as "<pack>/scripts/main.luau") and file in the mod report (as the
     * log names the file). Packs are added in load order, which is the order their scripts run and hear each event in. False when the script
     * didn't compile or stopped with an error: the pack's scripts stay off for the session, and what it had subscribed is dropped.
     */
    bool AddPack(std::string_view pack, std::string_view chunk, std::string_view source, std::string_view file);

    /**
     * Attaches a script to things (script/attach.hpp): source is the attaching pack's script, file it as the log names it. Its pack's
     * scripts run (a pack with no main script gets its place here); runs it once to get its table, checks the document's properties
     * against the script's, and makes each thing's instance. False when it can't (reported), nothing attached.
     */
    bool Attach(const Attachment &attachment, std::string_view source, std::string_view file);

    /** Whether any script listens for an event: a framework builds the payload only then. */
    [[nodiscard]] bool Listens(Event event) const;

    /** Tells sink as each event comes to have a listener and as it loses its last; before the packs are added. */
    void Watch(ListenSink sink);

    /** Queues an event for every handler subscribed to it now, each in its pack's turn at the next delivery. Nothing when none listens. */
    void Post(Event event, std::vector<Field> payload = {});

    /**
     * The tick's delivery point: a tick passes, then each pack in load order resumes the handlers whose wait is over, in the order they waited,
     * and runs its queued handlers, in the order posted, while its own time this tick lasts; once every pack's time is spent, the packs whose
     * turn hasn't come wait, and the next tick starts with them. What doesn't fit waits for the next tick.
     */
    void Deliver();

    /** The game is closing: game.runtime.stopping is delivered at once, with the frame it closes on, and every pack's scripts stop. */
    void Stop(std::int64_t frame);

    /** The ticks delivered so far. */
    [[nodiscard]] std::uint64_t Ticks() const;

    /** Whether a pack's scripts run: added, its main script ran, and not suspended. */
    [[nodiscard]] bool Running(std::string_view pack) const;

    /** Handlers suspended by game.runtime.wait, across every pack. */
    [[nodiscard]] std::size_t Waiting() const;

    /** Full collections made because a pack's scripts, or every pack's, went past their memory. */
    [[nodiscard]] std::size_t Collections() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    friend std::span<const Call> RuntimeCalls(); // its calls are the host's own
    friend std::string_view      CallingPack(lua_State *thread);
    friend int                   CountThisTick(lua_State *thread, std::string_view kind);
    friend std::string_view      SubscribedEvent(lua_State *thread, std::string_view name, bool &routed);
};

/**
 * The game's host: runs each loaded pack's scripts/main.luau, in load order, then posts game.runtime.started for the first tick. At start-up,
 * after the documents (a script reads what they made). Packs with no scripts cost nothing: no VM is made. print: where the scripts'
 * print goes (a test's); the log by default. limits: the game's own by default; a test's roomier ones, so a slow machine's turn doesn't cut
 * a test's handlers short.
 */
void Load(PrintSink print = {}, Limits limits = {});

/** Whether a script listens for an event (Host::Listens); false with no scripts. */
bool Listens(Event event);

/** Posts an event to the game's scripts (Host::Post). */
void Post(Event event, std::vector<Field> payload = {});

/** The tick's delivery point (Host::Deliver): MGEndFrame, before the tick's work is timed as ended. One check with no scripts. */
void Deliver();

/** As the game closes (Host::Stop): the scripts hear game.runtime.stopping, and the VM goes. */
void Stop();

} // namespace dc::script
