#include "lua.h"
#include "lualib.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "app/gameloop.hpp"
#include "combat/control.hpp"
#include "dungeon/layout.hpp"
#include "dialog/script_choice.hpp"
#include "hooks/hooks.hpp"
#include "input/pack_actions.hpp"
#include "noktus/pack_manifest.hpp"
#include "platform/datapacks.hpp"
#include "platform/hitches.hpp"
#include "platform/mod_report.hpp"
#include "platform/vfs.hpp"
#include "quest/framework.hpp"
#include "script/attach.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "script/vm.hpp"
#include "script/watchdog.hpp"
#include "ui/boss_caption.hpp"
#include "ui/script_hud.hpp"

namespace dc::script {

namespace {

namespace datapacks = platform::datapacks;
namespace mod_report = platform::mod_report;
using Clock = std::chrono::steady_clock;

constexpr std::array<EventInfo, static_cast<std::size_t>(Event::Count)> kEvents = {
    {
     {.name = "game.runtime.started", .alias = "runtime.started", .summary = "Every pack's main script has run: on the first tick after start-up.", .payload = "{game: string, api_major: number}"},
     {.name = "game.runtime.stopping", .alias = "runtime.stopping", .summary = "The game is closing: the last thing scripts hear.", .payload = "{game: string, frame: number}"},
     {.name = "game.enemy_defeated", .summary = "A monster was killed.", .payload = "{enemy: number, slot: number, species: string, character: string, weapon: string, element: string, cause: string, max_hp: number, overkill: number, frame: number}"},
     {.name = "game.enemy_spawned", .summary = "A monster was placed on a dungeon floor.", .payload = "{enemy: number, slot: number, species: string, source: string, dungeon: string, floor: number, side: string, x: number, y: number, z: number, max_hp: number, defense: number, reward_exp: number, reward_money: number, story: boolean, frame: number}"},
     {.name = "game.item_picked_up", .summary = "An item came into the bag from the world: a floor, a monster stolen from, a treasure box, a town's box.", .payload = "{item: string, count: number, source: string, dungeon: string, floor: number, side: string, size: string, character: string, frame: number}"},
     {.name = "game.chest.opened", .summary = "A dungeon's treasure box was opened and its item taken.", .payload = "{item: string, count: number, source: string, dungeon: string, floor: number, side: string, size: string, character: string, frame: number}"},
     {.name = "game.item_used", .summary = "An item was used: eaten, drunk, thrown, a powder on a weapon.", .payload = "{item: string, source: string, action: string, character: string, target: string, weapon: string, place: string, stamina_cost: number, frame: number}"},
     {.name = "game.npc.talk", .summary = "A villager's talk began.", .payload = "{town: string, villager: number, interior: boolean, reason: string, frame: number}"},
     {.name = "game.town.event_started", .summary = "A town's or an interior's event program started.", .payload = "{map: number, town: string, interior: string, reason: string, program: number, villager: number, item: string, outcome: string, frame: number}"},
     {.name = "game.dungeon.generated", .summary = "A random dungeon floor was built.", .payload = "{dungeon: string, floor: number, side: string, seed: number, rooms: number, boxes: number, atla: number, gate_key: string, frame: number}"},
     {.name = "game.fishing.caught", .summary = "A fish was landed and given.", .payload = "{species: string, size: number, points: number, place: string, bait: string, rod: string, time: string, kept: boolean, frame: number}"},
     {.name = "game.fishing.lost", .summary = "A fish got away.", .payload = "{species: string, place: string, bait: string, cause: string, bait_lost: boolean, frame: number}"},
     {.name = "game.scene.left", .summary = "The game moved to another map: the old area is gone, the new one not yet loaded.", .payload = "{from: number, to: number, event: number, reason: string, frame: number}"},
     {.name = "game.georama.piece_placed", .summary = "The player set a part down in the Georama.", .payload = "{town: string, part: number, x: number, z: number, rotation: number, placed: number, stock: number, moved: boolean, frame: number}"},
     {.name = "game.scene.entered", .summary = "A town or a dungeon was loaded and handed to the player.", .payload = "{map: number, context: string, town: string, dungeon: string, frame: number}"},
     {.name = "game.dungeon.floor_entered", .summary = "A dungeon floor was begun.", .payload = "{dungeon: string, floor: number, frame: number}"},
     {.name = "game.time.day_passed", .summary = "The save's day counted on.", .payload = "{day: number, frame: number}"},
     {.name = "game.time.period_changed", .summary = "A town's time of day turned: morning, day, evening or night.", .payload = "{map: number, town: string, previous: string, period: string, frame: number}"},
     {.name = "game.save.loaded", .summary = "A save was read.", .payload = "{slot: number, autosave: boolean, character: number, frame: number}"},
     {.name = "game.session.new_game", .summary = "A new game was begun.", .payload = "{frame: number}"},
     {.name = "game.quest.stage_changed", .summary = "A quest document's stage was set.", .payload = "{id: string, stage: string, previous: string, frame: number}"},
     {.name = "game.quest.started", .alias = "quests.started", .summary = "A quest left its first stage.", .payload = "{id: string, stage: string, previous: string, frame: number}"},
     {.name = "game.enemy_hit", .summary = "A monster was hit for damage.", .payload = "{enemy: number, slot: number, species: string, character: string, weapon: string, element: string, damage: number, hp: number, max_hp: number, critical: boolean, move: string, step: number, action: number, point: string, poise: number, stamina: number, frame: number}"},
     {.name = "game.party.active_changed", .summary = "The character being played changed: the player's change, the one a knock-out makes, a script's.", .payload = "{previous: string, active: string, source: string, pack: string, frame: number}"},
     {.name = "game.ui.choice_made", .alias = "ui.choice_made", .summary = "A pack's question (ui.choice_open) was answered, or backed out of.", .payload = "{id: string, choice: number, cancelled: boolean, pack: string, frame: number}"},
     {.name = "game.save.written", .summary = "A save was written: a numbered one, or the autosave.", .payload = "{slot: number, autosave: boolean, character: number, frame: number}"},
     {.name = "game.party.joined", .summary = "A character joined the party.", .payload = "{character: string, party_size: number, frame: number}"},
     {.name = "game.georama.part_obtained", .summary = "A Georama part's copies were gained: from an Atla, or a town's program.", .payload = "{town: string, part: number, stock: number, frame: number}"},
     {.name = "game.dungeon.floor_reached", .summary = "A dungeon floor deeper than any before was reached.", .payload = "{dungeon: string, floor: number, frame: number}"},
     {.name = "game.player.knocked_out", .summary = "The character being played was knocked out in a dungeon.", .payload = "{character: string, dungeon: string, floor: number, frame: number}"},
     {.name = "game.world.interior_entered", .summary = "The player went into a building in a town.", .payload = "{town: string, interior: string, entrance: number, frame: number}"},
     {.name = "game.world.interior_left", .summary = "The player left a building: outside to the town, or on to another map.", .payload = "{town: string, interior: string, reason: string, frame: number}"},
     {.name = "game.player.revived", .summary = "A knocked-out character was brought back by a Revival Powder: from a quick slot as they fell, or the item menu.", .payload = "{character: string, item: string, source: string, frame: number}"},
     {.name = "game.weapon.broken", .summary = "A weapon was lost: its durability run out, or turned into a Synthesis Sphere.", .payload = "{weapon: string, character: string, cause: string, frame: number}"},
     {.name = "game.story_flag_changed", .summary = "A story flag (the game's) was set or cleared.", .payload = "{id: number, previous: boolean, value: boolean, frame: number}"},
     {.name = "game.story_value_changed", .summary = "One of the game's 32 numbers changed.", .payload = "{slot: number, previous: number, value: number, frame: number}"},
     {.name = "game.map_flag_changed", .summary = "A map's flag was set or cleared.", .payload = "{map_id: number, flag_id: number, previous: boolean, value: boolean, frame: number}"},
     {.name = "game.item_given", .summary = "Items were given: by a town's program, a quest's step or a script.", .payload = "{item: string, count: number, source: string, frame: number}"},
     {.name = "game.item_removed", .summary = "Items were taken: by a town's program, a quest's step or a script, sold to a shop, or thrown away.", .payload = "{item: string, count: number, source: string, frame: number}"},
     {.name = "game.shop.closed", .summary = "The player left a shop.", .payload = "{shop: string, keeper: string, frame: number}"},
     {.name = "game.player.thirst_changed", .summary = "The character's water ran low, or ran out.", .payload = "{character: string, water: number, max_water: number, state: string, frame: number}"},
     {.name = "game.dungeon.defeated", .summary = "Every character was down: the party goes back to town, half its money lost (less any change by vanilla:economy.spend).", .payload = "{dungeon: string, floor: number, money: number, money_left: number, frame: number}"},
     {.name = "game.dungeon.event_ended", .summary = "A dungeon's program ended: a floor's start, a clear, a boss's scene.", .payload = "{program: number, dungeon: string, floor: number, frame: number}"},
     {.name = "game.weapon.upgraded", .summary = "A weapon levelled up: in the weapon menu, or by Powerup Powder from the item menu.", .payload = "{weapon: string, character: string, previous_level: number, level: number, how: string, frame: number}"},
     {.name = "game.weapon.synthesized", .summary = "A weapon was turned into a Synthesis Sphere.", .payload = "{weapon: string, character: string, level: number, frame: number}"},
     {.name = "game.town.event_ended", .summary = "A town's or an interior's event program ended, and what it led to.", .payload = "{map: number, town: string, interior: string, program: number, result: string, frame: number}"},
     {.name = "game.dungeon.back_floor", .summary = "The party went through a floor's gate down to its back side, or back up.", .payload = "{dungeon: string, floor: number, entered: boolean, frame: number}"},
     {.name = "game.scene.will_enter", .summary = "The game started a mode (a town, a dungeon, the title, a movie), posted before it loaded; heard before its game.scene.entered.", .payload = "{map: number, mode: string, frame: number}"},
     {.name = "game.dungeon.floor_cleared", .summary = "The last monster left a floor whose clear program then starts (boss and story floors).", .payload = "{dungeon: string, floor: number, program: number, frame: number}"},
     {.name = "game.georama.part_completed", .summary = "An Atla part's last piece was set on its board: the part is complete.", .payload = "{town: string, part: number, frame: number}"},
     {.name = "game.fishing.exchanged", .summary = "A prize was taken for fishing points at the exchange.", .payload = "{item: string, points: number, left: number, frame: number}"},
     {.name = "game.weapon.abs_gained", .summary = "A weapon gained ABS: from a kill by its owner, or filled by a dungeon circle.", .payload = "{weapon: string, character: string, previous_abs: number, abs: number, abs_max: number, added: number, source: string, frame: number}"},
     {.name = "game.shop.sold", .summary = "The player sold an item to a shop, alone or in a deal.", .payload = "{shop: string, keeper: string, item: string, price: number, how: string, frame: number}"},
     {.name = "game.weapon.equipped", .summary = "A character's equipped weapon changed: chosen on the weapon menu, put back to the starting weapon, or the starting weapon taking the place of one broken, synthesized or thrown away.", .payload = "{character: string, weapon: string, previous: string, slot: number, source: string, frame: number}"},
     {.name = "game.world.location_changed", .summary = "The party's place changed: a town, a building in it, a dungeon floor or its back side. Each field also as it was, as previous_*.", .payload = "{context: string, map: number, town: string, dungeon: string, interior: string, floor: number, side: string, previous_context: string, previous_map: number, previous_town: string, previous_dungeon: string, previous_interior: string, previous_floor: number, previous_side: string, frame: number}"},
     {.name = "game.money.changed", .summary = "The party's money changed, by any of the game's ways: shops, pick-ups, a thief's hit, the dungeon circles, the escape fee, quests.", .payload = "{previous: number, money: number, change: number, source: string, frame: number}"},
     {.name = "game.georama.piece_removed", .summary = "The player put a part away in the Georama, or picked it up to move (moved true).", .payload = "{town: string, part: number, x: number, z: number, rotation: number, moved: boolean, frame: number}"},
     {.name = "game.georama.element_changed", .summary = "An element was set on a part's Atla board (enabled true), or taken off it.", .payload = "{town: string, part: number, slot: number, element: number, enabled: boolean, frame: number}"},
     {.name = "game.georama.atla_collected", .summary = "An Atla was collected in a dungeon: a part or an element for a town's Georama.", .payload = "{town: string, dungeon: string, floor: number, kind: string, part: number, element: number, frame: number}"},
     {.name = "game.player.hit", .summary = "A hit landed on the active character in a dungeon and its damage was taken (a guarded one's chip too).", .payload = "{character: string, slot: number, species: string, source: string, hit_kind: string, guard: string, guard_timing: string, damage: number, hp: number, move: string, step: number, action: number, point: string, poise: number, stamina: number, frame: number}"},
     {.name = "game.georama.request_changed", .summary = "A villager's request for a part of a town's Georama was met by what stands there, or no longer is.", .payload = "{town: string, part: number, met: boolean, frame: number}"},
     {.name = "game.shop.purchased", .summary = "The player bought an item from a shop, alone or in a deal.", .payload = "{shop: string, keeper: string, item: string, price: number, how: string, frame: number}"},
     {.name = "game.weapon.built_up", .summary = "A weapon was built up into its next form in the weapon menu.", .payload = "{weapon: string, previous: string, previous_level: number, character: string, slot: number, frame: number}"},
     {.name = "game.dungeon.door_opened", .summary = "A locked room door was opened with its key: chosen in the door's item window, or used as Cross opens it (the auto-open switch).", .payload = "{dungeon: string, floor: number, door: string, key: string, frame: number}"},
     {.name = "game.dungeon.door_locked", .summary = "A locked room door was tried and left shut: its item window closed without one of the dungeon's door keys, or Cross pressed there without one.", .payload = "{dungeon: string, floor: number, door: string, item: string, frame: number}"},
     {.name = "game.enemy_downed", .summary = "A monster was knocked down: taken from its script to lie on the ground, a down or a pack's own reaction.", .payload = "{enemy: number, slot: number, species: string, reaction: string, frame: number}"},
     {.name = "game.enemy_staggered", .summary = "A monster was staggered: taken from its script to reel, a stagger or a pack's own reaction.", .payload = "{enemy: number, slot: number, species: string, reaction: string, frame: number}"},
     {.name = "game.enemy_recovered", .summary = "A downed or staggered monster's state ended: played out (back to its script), released, replaced by another, the monster killed or taken off the floor, or its floor left.", .payload = "{enemy: number, slot: number, species: string, state: string, reaction: string, how: string, frame: number}"},
     }
};

// The game, as the runtime events' payloads name it.
constexpr std::string_view kGame = "noktus-nimbus";
// A pack's subscriptions to one event (as Jeffie's API allows), and to every name together.
constexpr std::size_t kMostSubscriptions = 128;
constexpr std::size_t kMostPackSubscriptions = 1024;
// A pack's handlers on hooks (game.hooks.add), across every hook.
constexpr std::size_t kMostHookHandlers = 256;
// A hook handler's priority, as a hook_rule's.
constexpr double kMostHookPriority = 1000.0;
// The places a pack's errors are reported from, past which the rest aren't.
constexpr std::size_t kMostReports = 32;
// The longest wait, in ticks: a day at 60 a second.
constexpr double kMostWait = 60.0 * 60.0 * 60.0 * 24.0;
// Memory categories: 0 is the game's own (the libraries, the payloads); each pack's scripts take one of the rest.
constexpr std::size_t kMostPacks = 255;

// An event's name as Jeffie's API takes it: 2 to 96 of a-z, 0-9, '_', '.' and '-'.
bool WellFormed(std::string_view name) {
    return name.size() >= 2 && name.size() <= 96 && std::ranges::all_of(name, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
           });
}

// A pack written for MoonFactory (its manifest's "compat"): the names whose MoonFactory event means something else here, and the name of
// the event that means what MoonFactory's does (docs/SCRIPTING.md, "Packs written for MoonFactory"). Two of those the game doesn't send
// yet: such a pack hears nothing by them, never ours.
struct NameRoute {
    std::string_view theirs;
    std::string_view ours;
};
constexpr std::array<NameRoute, 3> kMoonFactoryNames = {
    {{"game.shop.purchased", "game.shop.stock_changed"},
     {"game.weapon.built_up", "game.weapon.synthesized"},
     {"game.floor.cleared", "game.dungeon.floor_rules_changed"}}
};

std::string_view CompatName(bool moonfactory, std::string_view name) {
    if (moonfactory) {
        if (const auto found = std::ranges::find(kMoonFactoryNames, name, &NameRoute::theirs); found != kMoonFactoryNames.end()) {
            return found->ours;
        }
    }
    return name;
}

// The event a name subscribes to, by its name or its alias; Count for one the game doesn't send (a name nobody posts never fires).
Event Catalogued(std::string_view name) {
    for (std::size_t i = 0; i < kEvents.size(); i++) {
        if (kEvents[i].name == name || (!kEvents[i].alias.empty() && kEvents[i].alias == name)) {
            return static_cast<Event>(i);
        }
    }
    return Event::Count;
}

double Ms(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}

/**
 * DC_PERF_SCRIPTS=1: the scripts' time in play, a line on stderr every 300 ticks with a tick's mean and worst, and each part's: the packs'
 * turns (Deliver), hook handlers (as the game decides) and posts (an event's payload made a table). A part inside another (a post from a
 * call a script makes, a hook a turn reaches) counts as the outer one. The performance baseline reads it (tools/harness/baseline.py). Off,
 * a span is one test of a flag.
 */
class PerfTrace {
public:
    enum Part : std::uint8_t {
        Turns,
        Hooks,
        Posts,
        PartCount,
    };

    static constexpr std::uint32_t kTicks = 300;

    PerfTrace() {
        const char *setting = std::getenv("DC_PERF_SCRIPTS");
        on_ = setting != nullptr && std::string_view(setting) == "1";
    }

    [[nodiscard]] bool On() const { return on_; }

    // One part's time, unless it's inside another.
    class Span {
    public:
        Span(PerfTrace &trace, Part part) : trace_(trace.on_ ? &trace : nullptr), part_(part) {
            if (trace_ != nullptr && trace_->depth_++ == 0) {
                timed_ = true;
                start_ = Clock::now();
            }
        }

        ~Span() {
            if (trace_ == nullptr) {
                return;
            }
            if (timed_) {
                trace_->tick_[part_] += Ms(Clock::now() - start_);
            }
            trace_->depth_--;
        }

        Span(const Span &) = delete;
        Span &operator=(const Span &) = delete;

    private:
        PerfTrace        *trace_;
        Part              part_;
        bool              timed_ = false;
        Clock::time_point start_{};
    };

    // The tick ends (Deliver's own span closed): its parts join the period's, and the period's line once it's 300 ticks.
    void EndTick() {
        double total = 0.0;
        for (std::size_t part = 0; part < PartCount; part++) {
            total += tick_[part];
            sum_[part] += tick_[part];
            worst_[part] = std::max(worst_[part], tick_[part]);
            tick_[part] = 0.0;
        }
        sum_total_ += total;
        worst_total_ = std::max(worst_total_, total);
        if (++ticks_ < kTicks) {
            return;
        }
        const double n = ticks_;
        std::println(stderr, "perf scripts: {} ticks, mean {:.4f} ms, worst {:.4f} ms; turns {:.4f}/{:.4f}, hooks {:.4f}/{:.4f}, posts {:.4f}/{:.4f} (mean/worst ms)",
                     ticks_, sum_total_ / n, worst_total_, sum_[Turns] / n, worst_[Turns], sum_[Hooks] / n, worst_[Hooks], sum_[Posts] / n, worst_[Posts]);
        ticks_ = 0;
        sum_total_ = 0.0;
        worst_total_ = 0.0;
        sum_ = {};
        worst_ = {};
    }

private:
    bool                          on_ = false;
    std::uint32_t                 depth_ = 0;
    std::uint32_t                 ticks_ = 0;
    std::array<double, PartCount> tick_{};
    std::array<double, PartCount> sum_{};
    std::array<double, PartCount> worst_{};
    double                        sum_total_ = 0.0;
    double                        worst_total_ = 0.0;
};

// Where an error was raised, for saying it once: its message up to "<chunk>:<line>:", or the whole message where it names no line.
std::string_view Site(std::string_view message) {
    for (std::size_t colon = message.find(':'); colon != std::string_view::npos; colon = message.find(':', colon + 1)) {
        std::size_t end = colon + 1;
        while (end < message.size() && message[end] >= '0' && message[end] <= '9') {
            end++;
        }
        if (end > colon + 1 && end < message.size() && message[end] == ':') {
            return message.substr(0, end + 1);
        }
    }
    return message;
}

// A memory size as messages say it: in MB where it's a whole number of them, else in KB.
std::string Size(std::size_t bytes) {
    return bytes % (1 << 20) == 0 ? std::format("{} MB", bytes >> 20) : std::format("{} KB", bytes >> 10);
}

} // namespace

std::span<const EventInfo> Events() {
    return kEvents;
}

struct Host::Impl {
    struct Attaching; // an attach as it runs (Attach, AttachBody)

    // An event's payload, a read-only table every pack's handlers share, held until the last of them has run.
    struct Payload {
        lua_State *state;
        int        table;

        Payload(lua_State *owner, int ref) : state(owner), table(ref) {}

        Payload(const Payload &) = delete;
        Payload &operator=(const Payload &) = delete;

        ~Payload() { lua_unref(state, table); }
    };

    struct Subscription {
        int         token;
        std::string event; // its name, an alias made the name it stands for
        Event       catalogued;
        int         function; // a reference to the function
    };

    // A handler suspended by game.runtime.wait, and the tick it resumes on.
    struct Waiter {
        lua_State    *thread;
        int           ref;
        std::uint64_t due;
    };

    // A handler waiting for its pack's turn: the subscription by token (one unsubscribed meanwhile doesn't run), and the payload.
    struct Queued {
        int                            token; // a subscription's; 0 for an attached script's handler
        std::shared_ptr<const Payload> payload;
        int                            instance = -1; // an attached script's handler, by its place in Pack::instances
    };

    // A thing's handler of an attached script (script/attach.hpp): the method, and the thing's self it's called on.
    struct Instance {
        Event event;
        int   function;
        int   self;
    };

    // A script's handler on a hook (game.hooks.add): the hook, the function, and the owner the hook knows it by.
    struct HookHandler {
        int          token;
        hooks::Hook *hook;
        int          function;
        std::string  owner;
    };

    // A thing's decide_ handler of an attached script (script/attach.hpp, AttachDecision): the method, the thing's self, the thing.
    struct Decision {
        int         function;
        int         self;
        std::string thing;
        bool        off = false; // switched off for the session
    };

    // A pack's decide_ handlers of one kind on one hook: one handler the hook knows, which routes each run to the thing's, one lookup.
    // Kept (retired) once its pack is disabled, as the hook may still call it until its run ends.
    struct DecisionBridge {
        const AttachDecision                                     *kind = nullptr;
        hooks::Hook                                              *hook = nullptr;
        std::string                                               owner;
        std::vector<Decision>                                     decisions;
        std::unordered_map<std::string, std::vector<std::size_t>> routes;  // by the thing's routing key
        std::vector<std::pair<std::string_view, std::size_t>>     writers; // this run's last decision to change each output: the hook refusing one switches it off
        bool                                                      retired = false;
    };

    struct Pack {
        std::string                                  id;
        std::string                                  chunk; // its main script, as messages name it
        std::string                                  file;  // and as the log names the file
        int                                          memcat = 0;
        lua_State                                   *thread = nullptr; // its sandboxed thread, whose globals its scripts share
        int                                          thread_ref = LUA_NOREF;
        bool                                         on = false;
        bool                                         moonfactory = false; // its names mean MoonFactory's (CompatName)
        int                                          next_token = 1;
        std::vector<Subscription>                    subscriptions;
        std::vector<Waiter>                          waiters;
        std::deque<Queued>                           queued;
        double                                       spent_ms = 0.0;        // this tick
        std::deque<std::uint64_t>                    overruns;              // the ticks it ran past its time on, within Limits::overrun_ticks
        std::size_t                                  reports = 0;           // places its errors were reported from
        std::vector<Instance>                        instances;             // its attached scripts' handlers
        std::vector<int>                             held;                  // the things' selves, held while their instances are
        std::vector<HookHandler>                     hook_handlers;         // its handlers on hooks, by token (from next_token, as subscriptions)
        std::vector<std::unique_ptr<DecisionBridge>> decision_bridges;      // its attached scripts' decide_ handlers, a bridge a kind of decision
        double                                       hook_spent_ms = 0.0;   // its hook handlers' time this tick (Limits::hook_tick_ms)
        bool                                         hook_skipping = false; // their time this tick is spent: the rest skipped until the next
        std::unordered_map<std::string, int>         scripts;               // its attached scripts' tables, by path: each run once, however many documents attach it
        std::uint64_t                                counted_tick = 0;      // the tick counted holds calls of (CountThisTick)
        std::unordered_map<std::string, int>         counted;               // its calls this tick, of the kinds a call counts, by kind
        // By event, each routing key ("<payload field>\n<thing's ID>") to the instances it reaches: one lookup a post.
        std::array<std::unordered_map<std::string, std::vector<std::size_t>>, static_cast<std::size_t>(Event::Count)> routes;
    };

    enum class Stop : std::uint8_t {
        None,
        Time,
        Memory,
    };

    // The script running now, which the interrupt and the calls ask about.
    // What an allocation asked the interrupt to check at the next safepoint, where a collection can run.
    enum class Check : std::uint8_t {
        None,
        PackCap, // the pack's scripts past their memory
        Total,   // every pack's past the line
    };

    struct Running {
        Pack         *pack = nullptr;
        lua_State    *thread = nullptr;
        Stop          stop = Stop::None;
        Check         check = Check::None;
        std::string   why;            // a stop's message, decided once and raised at every safepoint after
        std::uint64_t wait_ticks = 0; // set by game.runtime.wait as it yields
        bool          sync = false;   // a hook's handler, the game waiting on its answer: it can't wait, nor change the save
    };

    Limits                                                  limits;
    PrintSink                                               print;
    ListenSink                                              watch;
    Vm                                                      vm;
    Watchdog                                                watchdog; // after vm: its thread stops before the VM closes
    std::vector<std::unique_ptr<Pack>>                      packs;    // in load order; after vm, so they let go of their references before it closes
    std::array<int, static_cast<std::size_t>(Event::Count)> listeners{};
    std::size_t                                             on = 0;
    std::uint64_t                                           ticks = 0;
    double                                                  spent_ms = 0.0;          // every pack's, this tick
    std::size_t                                             first = 0;               // the pack whose turn comes first next tick
    Pack                                                   *heaviest = nullptr;      // to suspend once the run ends: every pack's memory past the line
    std::size_t                                             total_recheck = 0;       // what the VM must reach before every pack's line is checked again (a check that found it under)
    bool                                                    collecting = false;      // a collection for a check is running
    std::size_t                                             attached = 0;            // instances of attached scripts, across the packs: none, and a post routes nothing
    Attaching                                              *attaching_now = nullptr; // the attach running, the only one AttachBody serves: its top level may not subscribe
    std::size_t                                             collections = 0;         // full collections made for packs' memory
    Running                                                 running;
    Stop                                                    last_stop = Stop::None; // how the last Run's script was stopped, if it was
    std::string                                             last_error;             // and the error it raised, if it did
    std::set<std::string>                                   said;                   // the places errors were reported from, by pack
    PerfTrace                                               perf;                   // DC_PERF_SCRIPTS
    std::vector<std::unique_ptr<DecisionBridge>>            retired_bridges;        // disabled packs' bridges, which a hook's run may still reach

    Impl(Limits chosen, PrintSink sink) : limits(chosen), print(std::move(sink)), vm(chosen.total_bytes), watchdog(vm.State(), Interrupt) {
        lua_State *state = vm.State();
        lua_callbacks(state)->userdata = this;
        lua_callbacks(state)->onallocate = Allocated;
        // The game's own globals, before they're read-only again: print to the log, and game, a table of each domain's calls (script/api.hpp),
        // every one read-only.
        lua_setreadonly(state, LUA_GLOBALSINDEX, false);
        lua_pushcfunction(state, Print, "print");
        lua_setglobal(state, "print");
        lua_newtable(state);
        for (const Call &call : Calls()) {
            const std::string domain(call.domain);
            const std::string name(call.name);
            lua_getfield(state, -1, domain.c_str());
            if (lua_isnil(state, -1)) {
                lua_pop(state, 1);
                lua_newtable(state);
                lua_pushvalue(state, -1);
                lua_setfield(state, -3, domain.c_str());
            }
            lua_pushlightuserdata(state, const_cast<Call *>(&call));
            lua_pushcclosure(state, Dispatch, name.c_str(), 1);
            lua_setfield(state, -2, name.c_str());
            lua_pop(state, 1);
        }
        lua_pushnil(state);
        while (lua_next(state, -2) != 0) {
            lua_setreadonly(state, -1, true);
            lua_pop(state, 1);
        }
        lua_setreadonly(state, -1, true);
        lua_setglobal(state, "game");
        lua_setreadonly(state, LUA_GLOBALSINDEX, true);
    }

    ~Impl() {
        // The references go before the VM closes (it would free them anyway, but a payload unreferences as it's destroyed), and the VM stops
        // calling back into the host, whose members go before it.
        for (const std::unique_ptr<Pack> &pack : packs) {
            Disable(*pack);
        }
        lua_callbacks(vm.State())->onallocate = nullptr;
        lua_callbacks(vm.State())->userdata = nullptr;
    }

    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;

    static Impl &Of(lua_State *thread) { return *static_cast<Impl *>(lua_callbacks(thread)->userdata); }

    /**
     * Set only once a script must stop or its memory be checked (the watchdog sets it as the pack's time runs out, Allocated as memory goes past
     * a line): a check is made once, with a full collection; a stop is raised at every call and loop's turn from then, so a pcall can't keep the
     * script going, until the pack's turn ends.
     */
    static void Interrupt(lua_State *thread, int gc) {
        if (gc >= 0) {
            return; // a collector's step, where an error can't be raised
        }
        Impl    &host = Of(thread);
        Running &running = host.running;
        if (running.pack == nullptr) {
            return; // the time ran out between two of the turn's scripts: the next isn't started
        }
        // The time first, once it has run out: memory checks asked between every two safepoints mustn't keep a script past it.
        if (running.stop == Stop::None && running.check != Check::None && host.watchdog.Fired()) {
            running.check = Check::None;
        }
        if (running.check != Check::None) {
            if (std::optional<std::string> why = host.Judge(thread, *running.pack, std::exchange(running.check, Check::None))) {
                running.stop = Stop::Memory;
                running.why = std::move(*why);
            } else {
                host.watchdog.Lower(); // kept set if the time has run out meanwhile: the next safepoint stops it for that
                return;
            }
        } else if (running.stop == Stop::None) {
            running.stop = Stop::Time;
            running.why = running.sync ? "ran past its time as a hook's handler" : "ran past the pack's time this tick";
        }
        // Where the running function is (level 0 here, as the interrupt makes no call of its own), as an error raised by the script would say.
        lua_rawcheckstack(thread, 2); // at a safepoint the frame's top may be the stack's: room for the two pushes
        luaL_where(thread, 0);
        lua_pushlstring(thread, running.why.data(), running.why.size());
        lua_concat(thread, 2);
        lua_error(thread);
    }

    /**
     * What an allocation asked about a pack's memory: one full collection (what scripts hold counts their garbage), then the rule for its
     * cause. Returns why the pack's script must stop, or nothing. At a safepoint of the pack's script, or after its run (thread the VM's).
     */
    std::optional<std::string> Judge(lua_State *thread, Pack &pack, Check check) {
        collecting = true; // the collection's own reallocations (a stack shrunk, the strings' table) ask nothing
        lua_gc(thread, LUA_GCCOLLECT, 0);
        collecting = false;
        collections++;
        if (check == Check::PackCap) {
            // Left below three quarters of its memory, the script goes on: the pack's next collection waits until it has allocated another
            // quarter, as a full collection of the VM costs.
            const std::size_t cap = limits.pack_bytes;
            if (lua_totalbytes(thread, pack.memcat) > cap - (cap / 4)) {
                return std::format("the pack's scripts held more than their {}, and more than {} of it live", Size(cap), Size(cap - (cap / 4)));
            }
            // Every pack's line in the same pass, where it would be asked at the next allocation.
            if (!TotalDue()) {
                return std::nullopt;
            }
        }
        // Every pack's together, by what the packs hold (not the VM's pages, nor the game's own): past the line, the pack holding the most is
        // suspended, at once if it's this one, else once the run ends. The line isn't asked about again until the VM has grown a sixteenth,
        // short of where it refuses an allocation outright.
        // Past that, it isn't asked about again until the VM falls back under it: the outright refusal is left to stop what grows on.
        const std::size_t again = vm.Bytes() + (limits.total_bytes / 16);
        total_recheck = again < limits.total_bytes - (limits.total_bytes / 32) ? again : limits.total_bytes;
        if (PacksBytes() <= SoftTotal()) {
            return std::nullopt;
        }
        Pack *most = Heaviest();
        if (most == &pack) {
            return std::format("every pack's scripts together hold more than {}, this pack's the most", Size(SoftTotal()));
        }
        heaviest = most;
        return std::nullopt;
    }

    // Whether every pack's line is to be asked about: the VM past it, and past where the last answer said to ask again.
    [[nodiscard]] bool TotalDue() const { return heaviest == nullptr && vm.Bytes() > std::max(SoftTotal(), total_recheck); }

    // Past this, every pack's scripts are checked, below where the VM refuses an allocation outright (Limits::total_bytes), which can't collect.
    [[nodiscard]] std::size_t SoftTotal() const { return limits.total_bytes - (limits.total_bytes / 8); }

    // What every running pack's scripts hold.
    [[nodiscard]] std::size_t PacksBytes() const {
        std::size_t held = 0;
        for (const std::unique_ptr<Pack> &pack : packs) {
            held += pack->on ? lua_totalbytes(vm.State(), pack->memcat) : 0;
        }
        return held;
    }

    // The running pack holding the most memory.
    [[nodiscard]] Pack *Heaviest() const {
        Pack       *heaviest = nullptr;
        std::size_t most = 0;
        for (const std::unique_ptr<Pack> &pack : packs) {
            const std::size_t held = pack->on ? lua_totalbytes(vm.State(), pack->memcat) : 0;
            if (held > most) {
                most = held;
                heaviest = pack.get();
            }
        }
        return heaviest;
    }

    // After each allocation: memory past a line is checked at the script's next call or loop's turn (an allocation can't collect or raise).
    static void Allocated(lua_State *thread, void * /*block*/, std::size_t /*old_size*/, std::size_t /*new_size*/, std::uint8_t memcat, int /*type*/, int /*tag*/) {
        Impl    &host = Of(thread);
        Running &running = host.running;
        if (running.pack == nullptr || running.stop != Stop::None || running.check != Check::None || host.collecting) {
            return;
        }
        if (memcat == running.pack->memcat && lua_totalbytes(thread, memcat) > host.limits.pack_bytes) {
            running.check = Check::PackCap;
        } else if (host.TotalDue()) {
            running.check = Check::Total;
        } else {
            if (host.vm.Bytes() <= host.SoftTotal()) {
                host.total_recheck = 0;
            }
            return;
        }
        host.watchdog.Raise();
    }

    // Every call goes through here: one that needs a save in play fails without one (as the game starts, on the title), one that changes
    // the save while the player isn't walking freely, and one given what it doesn't take.
    static int Dispatch(lua_State *thread) {
        const auto *call = static_cast<const Call *>(lua_touserdata(thread, lua_upvalueindex(1)));
        if (call->permission == Permission::Write && Of(thread).running.sync) {
            return Fail(thread, std::format("game.{}.{} changes the save, which a hook's handler doesn't: the game is partway through deciding", call->domain, call->name),
                        "phase_violation");
        }
        if (call->phase == Phase::Play || call->phase == Phase::Free) {
            const quest::IGame *game = quest::Game();
            if (game == nullptr || !game->InPlay()) {
                return Fail(thread, std::format("game.{}.{} needs a save being played: not on the title, nor as the game starts", call->domain, call->name),
                            "phase_violation");
            }
            if (call->phase == Phase::Free && !game->FreePlay()) {
                return Fail(thread, std::format("game.{}.{} changes the save only while the player walks freely: not in a menu, a talk, an event, "
                                                "fishing or a game over",
                                                call->domain, call->name),
                            "phase_violation");
            }
        }
        if (std::optional<std::string> wrong = WrongArguments(thread, *call)) {
            return Fail(thread, *wrong, "invalid_argument");
        }
        return call->function(thread);
    }

    // What's wrong with the arguments a call was given, by how it takes them, or nothing.
    static std::optional<std::string> WrongArguments(lua_State *thread, const Call &call) {
        const int given = lua_gettop(thread);
        switch (call.args) {
            case Args::Positional:
                return std::nullopt;
            case Args::None:
                return given == 0 ? std::nullopt : std::optional(std::format("game.{}.{} takes nothing", call.domain, call.name));
            case Args::OptionalTable:
                if (given == 0 || (given == 1 && lua_isnil(thread, 1))) {
                    return std::nullopt;
                }
                [[fallthrough]];
            case Args::Table:
                break;
        }
        if (given != 1 || !lua_istable(thread, 1)) {
            return std::format("game.{}.{} takes one table: {{{}}}", call.domain, call.name, call.fields);
        }
        // Every key one of the fields: a misspelt one would otherwise be ignored, and the call do something it wasn't asked.
        lua_pushnil(thread);
        while (lua_next(thread, 1) != 0) {
            lua_pop(thread, 1);
            const char       *key = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : nullptr;
            const bool        known = key != nullptr && HasWord(call.fields, key);
            const std::string name = key != nullptr ? key : "a key that isn't a name";
            if (!known) {
                lua_pop(thread, 1);
                return std::format("game.{}.{} doesn't take {}: it takes {{{}}}", call.domain, call.name, name, call.fields);
            }
        }
        return std::nullopt;
    }

    // Whether a space-separated list has the word.
    static bool HasWord(std::string_view list, std::string_view word) {
        for (std::size_t start = 0; start < list.size();) {
            const std::size_t end = std::min(list.find(' ', start), list.size());
            if (list.substr(start, end - start) == word) {
                return true;
            }
            start = end + 1;
        }
        return false;
    }

    static int Print(lua_State *thread) {
        const Impl    &host = Of(thread);
        const Running &running = host.running;
        std::string    text;
        const int      count = lua_gettop(thread);
        for (int i = 1; i <= count; i++) {
            std::size_t length = 0;
            const char *piece = luaL_tolstring(thread, i, &length);
            text += i > 1 ? "\t" : "";
            text.append(piece, length);
            lua_pop(thread, 1);
        }
        const std::string_view pack = running.pack != nullptr ? std::string_view(running.pack->id) : std::string_view("?");
        if (host.print) {
            host.print(pack, text);
        } else {
            std::println(stderr, "luau: {}: {}", pack, text);
        }
        return 0;
    }

    static int Subscribe(lua_State *thread) {
        Impl &host = Of(thread);
        Pack *pack = host.running.pack;
        if (pack == nullptr) {
            luaL_error(thread, "game.events.subscribe called with no pack's script running");
        }
        if (host.attaching_now != nullptr) {
            return Fail(thread, "an attached script subscribes nothing as it's attached: its handlers hear its things' events", "phase_violation");
        }
        std::size_t      length = 0;
        const char      *chars = lua_type(thread, 1) == LUA_TSTRING ? lua_tolstring(thread, 1, &length) : nullptr;
        std::string_view name = chars != nullptr ? std::string_view(chars, length) : std::string_view();
        if (!WellFormed(name)) {
            return Fail(thread, "game.events.subscribe takes an event's name: 2 to 96 of a-z, 0-9, _, . and -", "invalid_argument");
        }
        if (!lua_isfunction(thread, 2)) {
            return Fail(thread, "game.events.subscribe takes a function, which is called with the event's payload", "invalid_argument");
        }
        // A pack written for MoonFactory names three events by their meaning there (a limit is said by the name it used).
        const std::string_view used = name;
        name = CompatName(pack->moonfactory, name);
        const Event       event = Catalogued(name);
        const std::string canonical(event != Event::Count ? kEvents[static_cast<std::size_t>(event)].name : name);
        if (std::ranges::count(pack->subscriptions, canonical, &Subscription::event) >= static_cast<std::ptrdiff_t>(kMostSubscriptions)) {
            return Fail(thread, std::format("a pack may subscribe to {} at most {} times", used, kMostSubscriptions), "invalid_argument");
        }
        if (pack->subscriptions.size() >= kMostPackSubscriptions) {
            return Fail(thread, std::format("a pack may hold at most {} subscriptions", kMostPackSubscriptions), "invalid_argument");
        }
        const int token = pack->next_token++;
        pack->subscriptions.push_back({.token = token, .event = canonical, .catalogued = event, .function = lua_ref(thread, 2)});
        if (event != Event::Count) {
            host.Listen(event);
        }
        lua_pushinteger(thread, token);
        return 1;
    }

    static int Unsubscribe(lua_State *thread) {
        Impl &host = Of(thread);
        Pack *pack = host.running.pack;
        if (pack == nullptr) {
            luaL_error(thread, "game.events.unsubscribe called with no pack's script running");
        }
        // A number, whole: not text that reads as one, nor one a fraction off a token.
        const double number = lua_type(thread, 1) == LUA_TNUMBER ? lua_tonumber(thread, 1) : 0.0;
        const auto   found = number == std::floor(number) && number >= 1.0 && number <= static_cast<double>(pack->next_token)
                                 ? std::ranges::find(pack->subscriptions, static_cast<int>(number), &Subscription::token)
                                 : pack->subscriptions.end();
        if (found == pack->subscriptions.end()) {
            return Fail(thread, "game.events.unsubscribe takes a token the pack's game.events.subscribe returned, not yet unsubscribed", "invalid_argument");
        }
        host.Forget(*found);
        pack->subscriptions.erase(found);
        lua_pushboolean(thread, 1);
        return 1;
    }

    static int Wait(lua_State *thread) {
        Impl        &host = Of(thread);
        const bool   is_number = lua_type(thread, 1) == LUA_TNUMBER;
        const double ticks = is_number ? lua_tonumber(thread, 1) : 0.0;
        if (!is_number || ticks != std::floor(ticks) || ticks < 1.0 || ticks > kMostWait) {
            return Fail(thread, std::format("game.runtime.wait takes a whole number of ticks, 1 to {}", static_cast<std::int64_t>(kMostWait)), "invalid_argument");
        }
        if (host.running.sync) {
            return Fail(thread, "game.runtime.wait doesn't wait in a hook's handler: the game waits on its answer", "phase_violation");
        }
        if (thread != host.running.thread || lua_isyieldable(thread) == 0) {
            return Fail(thread, "game.runtime.wait waits only in the thread the game runs a handler or a main script in: not in a coroutine of the script's own, a "
                                "metamethod or a library's callback",
                        "phase_violation");
        }
        host.running.wait_ticks = static_cast<std::uint64_t>(ticks);
        return lua_yield(thread, 0);
    }

    static int AddHook(lua_State *thread) {
        Impl &host = Of(thread);
        Pack *pack = host.running.pack;
        if (pack == nullptr) {
            luaL_error(thread, "game.hooks.add called with no pack's script running");
        }
        if (host.attaching_now != nullptr) {
            return Fail(thread, "an attached script adds no hook handlers as it's attached", "phase_violation");
        }
        std::size_t       length = 0;
        const char       *chars = lua_type(thread, 1) == LUA_TSTRING ? lua_tolstring(thread, 1, &length) : nullptr;
        const std::string id = chars != nullptr ? std::string(chars, length) : std::string();
        hooks::Hook      *hook = hooks::Find(id);
        if (hook == nullptr) {
            return Fail(thread, "game.hooks.add takes a hook's ID, as tools/datapacks/hooks.json lists them", "invalid_argument");
        }
        if (!hook->TakesScripts()) {
            return Fail(thread, std::format("{} takes no scripts' handlers: an event scripts only hear (game.events.subscribe)", id), "invalid_argument");
        }
        if (!lua_isfunction(thread, 2)) {
            return Fail(thread, "game.hooks.add takes a function, called with the hook's fields", "invalid_argument");
        }
        double priority = 0.0;
        if (!lua_isnoneornil(thread, 3)) {
            bool fits = lua_istable(thread, 3);
            if (fits) {
                lua_pushnil(thread);
                while (lua_next(thread, 3) != 0) {
                    const bool known = lua_type(thread, -2) == LUA_TSTRING && std::string_view(lua_tostring(thread, -2)) == "priority";
                    fits = fits && known && lua_type(thread, -1) == LUA_TNUMBER;
                    lua_pop(thread, 1);
                }
                lua_rawgetfield(thread, 3, "priority");
                priority = lua_isnumber(thread, -1) != 0 ? lua_tonumber(thread, -1) : 0.0;
                lua_pop(thread, 1);
            }
            if (!fits || priority != std::floor(priority) || std::abs(priority) > kMostHookPriority) {
                return Fail(thread, "game.hooks.add's options are {priority}, a whole number from -1000 to 1000", "invalid_argument");
            }
        }
        if (pack->hook_handlers.size() >= kMostHookHandlers) {
            return Fail(thread, std::format("a pack may hold at most {} hook handlers", kMostHookHandlers), "invalid_argument");
        }
        const int   token = pack->next_token++;
        std::string owner = std::format("{} (hook handler {})", pack->file, token);
        pack->hook_handlers.push_back({.token = token, .hook = hook, .function = lua_ref(thread, 2), .owner = owner});
        hook->AddScript([&host, pack, token](std::vector<hooks::ScriptValue> &values) { host.RunHook(*pack, token, values); },
                        [&host, pack, token](const std::string &why, std::string_view) { host.SwitchOff(*pack, token, why); }, static_cast<int>(priority),
                        std::move(owner));
        lua_pushinteger(thread, token);
        return 1;
    }

    static int RemoveHook(lua_State *thread) {
        Impl &host = Of(thread);
        Pack *pack = host.running.pack;
        if (pack == nullptr) {
            luaL_error(thread, "game.hooks.remove called with no pack's script running");
        }
        const double number = lua_type(thread, 1) == LUA_TNUMBER ? lua_tonumber(thread, 1) : 0.0;
        const auto   found = number == std::floor(number) && number >= 1.0 && number <= static_cast<double>(pack->next_token)
                                 ? std::ranges::find(pack->hook_handlers, static_cast<int>(number), &HookHandler::token)
                                 : pack->hook_handlers.end();
        if (found == pack->hook_handlers.end()) {
            return Fail(thread, "game.hooks.remove takes a token the pack's game.hooks.add returned, not yet removed", "invalid_argument");
        }
        host.DropHook(*pack, found);
        lua_pushboolean(thread, 1);
        return 1;
    }

    // A hook handler let go: the hook forgets it (once its run ends, if it's running), and its function goes.
    void DropHook(Pack &pack, std::vector<HookHandler>::iterator handler) {
        handler->hook->RemoveOwner(handler->owner);
        lua_unref(vm.State(), handler->function);
        pack.hook_handlers.erase(handler);
    }

    // A hook handler switched off for the session, said with why: found by its token, as a suspension during its run lets go of every
    // handler the pack had.
    void SwitchOff(Pack &pack, int token, std::string_view why) {
        const auto handler = std::ranges::find(pack.hook_handlers, token, &HookHandler::token);
        if (handler == pack.hook_handlers.end()) {
            return;
        }
        Report(pack, std::format("{}: its handler {} on {} is switched off for the session: {}", pack.chunk, token, handler->hook->Declared().id, why), {}, true);
        DropHook(pack, handler);
    }

    // A list's rows (hooks::ScriptValue::list) as a list of tables, each row's fields text or numbers.
    static void PushRows(lua_State *thread, const std::vector<std::vector<hooks::ScriptValue>> &rows) {
        lua_createtable(thread, static_cast<int>(rows.size()), 0);
        for (std::size_t r = 0; r < rows.size(); r++) {
            lua_createtable(thread, 0, static_cast<int>(rows[r].size()));
            for (const hooks::ScriptValue &field : rows[r]) {
                lua_pushlstring(thread, field.name.data(), field.name.size());
                if (field.text) {
                    lua_pushlstring(thread, field.word.data(), field.word.size());
                } else {
                    lua_pushnumber(thread, field.number);
                }
                lua_rawset(thread, -3);
            }
            lua_rawseti(thread, -2, static_cast<int>(r + 1));
        }
    }

    // The rows a handler left in a list (on the stack's top), each a table of the row's fields and nothing else, of their types; or what's
    // wrong. At most kMostRows, so a runaway list stops here: the hook's own checks say what it takes.
    static std::optional<std::string> ReadRows(lua_State *state, const hooks::ScriptValue &value, std::vector<std::vector<hooks::ScriptValue>> &rows) {
        constexpr int kMostRows = 1024;
        if (!lua_istable(state, -1)) {
            return std::format("it left {} {}, not a list", value.name, luaL_typename(state, -1));
        }
        const int count = lua_objlen(state, -1);
        if (count > kMostRows) {
            return std::format("it left {} {} rows, more than {}", value.name, count, kMostRows);
        }
        int keys = 0;
        lua_pushnil(state);
        while (lua_next(state, -2) != 0) {
            lua_pop(state, 1);
            if (++keys > count) {
                lua_pop(state, 1); // the key: the walk ends here
                break;
            }
        }
        if (keys != count) {
            return std::format("it left {} a table that isn't a list (keys 1 to n, no hole, nothing else)", value.name);
        }
        const std::vector<hooks::ScriptField> &fields = *value.row_fields;
        for (int r = 1; r <= count; r++) {
            lua_rawgeti(state, -1, r);
            if (!lua_istable(state, -1)) {
                const std::string why = std::format("it left {}[{}] {}, not a table", value.name, r, luaL_typename(state, -1));
                lua_pop(state, 1);
                return why;
            }
            lua_pushnil(state);
            while (lua_next(state, -2) != 0) {
                lua_pop(state, 1);
                std::size_t length = 0;
                const char *chars = lua_type(state, -1) == LUA_TSTRING ? lua_tolstring(state, -1, &length) : nullptr;
                const bool  named = chars != nullptr && std::ranges::contains(fields, std::string_view(chars, length), &hooks::ScriptField::name);
                if (!named) {
                    // A name as it is; another key in brackets ([1]: a row written as a list, { "vanilla:bread", 30 }).
                    const std::string key = chars != nullptr                     ? std::string(chars, length)
                                            : lua_type(state, -1) == LUA_TNUMBER ? std::format("[{}]", lua_tonumber(state, -1))
                                                                                 : std::format("a {} key", luaL_typename(state, -1));
                    lua_pop(state, 2);
                    return std::format("it left {}[{}] with {}, which a row doesn't have", value.name, r, key);
                }
            }
            std::vector<hooks::ScriptValue> row;
            for (const hooks::ScriptField &field : fields) {
                lua_rawgetfield(state, -1, field.name.c_str());
                const bool text = field.type == "string";
                if (lua_type(state, -1) != (text ? LUA_TSTRING : LUA_TNUMBER)) {
                    const std::string why = std::format("it left {}[{}].{} {}, not {}", value.name, r, field.name, luaL_typename(state, -1), text ? "text" : "a number");
                    lua_pop(state, 2);
                    return why;
                }
                hooks::ScriptValue each{.name = field.name, .text = text};
                if (text) {
                    std::size_t length = 0;
                    const char *chars = lua_tolstring(state, -1, &length);
                    each.word.assign(chars, length);
                } else {
                    each.number = lua_tonumber(state, -1);
                }
                row.push_back(std::move(each));
                lua_pop(state, 1);
            }
            rows.push_back(std::move(row));
            lua_pop(state, 1);
        }
        return std::nullopt;
    }

    // How a script's handler on a hook ended (CallHandler).
    struct HandlerEnd {
        std::vector<std::string_view> changed;        // it ran, and left these outputs changed, which are kept
        bool                          failed = false; // it raised an error or left an output of the wrong type: nothing kept, and it's to be switched off
        std::string                   why;            // and why
    };

    /**
     * A hook's run reaching a script's handler: the fields as a table, the handler called on it at once (after self, for an attached
     * script's: LUA_NOREF for none), the game waiting on it, within Limits::hook_ms and what's left of the pack's Limits::hook_tick_ms,
     * and the outputs it left read back into values for the hook to check. Not called inside another script's run (a call of a script's
     * reaching a hook), as the VM runs one script at a time, nor once the pack's hook time this tick is spent. A handler that fails or
     * leaves an output of the wrong type changes nothing (failed: its caller switches it off); one stopped for its time changes nothing
     * and counts as an overrun.
     */
    HandlerEnd CallHandler(Pack &pack, int function, int self, std::vector<hooks::ScriptValue> &values) {
        HandlerEnd end;
        if (!pack.on || running.pack != nullptr) {
            return end;
        }
        // The tick's budget is a backstop against a stall, not a handler's fault: spent, the pack's handlers are skipped for the tick
        // (reported once a session), counting no overrun.
        const double left_ms = limits.hook_tick_ms - pack.hook_spent_ms;
        if (left_ms <= 0.0) {
            if (!std::exchange(pack.hook_skipping, true)) {
                Report(pack, std::format("{}: its hook handlers took their {} ms of a tick, and the rest were skipped until the next", pack.chunk, limits.hook_tick_ms),
                       {}, true);
            }
            return end;
        }
        const bool call_bound = limits.hook_ms <= left_ms;
        const auto [thread, ref] = NewThread(pack);
        lua_getref(thread, function);
        int arguments = 1;
        if (self != LUA_NOREF) {
            lua_getref(thread, self);
            arguments = 2;
        }
        lua_createtable(thread, 0, static_cast<int>(values.size()));
        for (const hooks::ScriptValue &value : values) {
            lua_pushlstring(thread, value.name.data(), value.name.size());
            if (value.list) {
                PushRows(thread, value.rows);
            } else if (value.flag) {
                lua_pushboolean(thread, value.truth ? 1 : 0);
            } else if (value.text) {
                lua_pushlstring(thread, value.word.data(), value.word.size());
            } else {
                lua_pushnumber(thread, value.number);
            }
            lua_rawset(thread, -3);
        }
        lua_pushvalue(thread, -1);
        const int table = lua_ref(thread, -1);
        lua_pop(thread, 1);
        const Clock::time_point start = Clock::now();
        watchdog.Arm(After(call_bound ? limits.hook_ms : left_ms));
        const bool ran = Run(pack, thread, ref, arguments, true);
        watchdog.Disarm();
        pack.hook_spent_ms += Ms(Clock::now() - start);
        // The outputs it left, each of its field's type, kept only if all are.
        std::optional<std::string>                              wrong;
        std::vector<std::pair<std::size_t, hooks::ScriptValue>> left;
        if (ran) {
            lua_State *state = vm.State();
            lua_getref(state, table);
            for (std::size_t i = 0; i < values.size() && !wrong; i++) {
                const hooks::ScriptValue &value = values[i];
                if (!value.output) {
                    continue;
                }
                lua_rawgetfield(state, -1, value.name.data());
                if (value.list) {
                    std::vector<std::vector<hooks::ScriptValue>> rows;
                    if (std::optional<std::string> bad = ReadRows(state, value, rows)) {
                        wrong = std::move(bad);
                    } else if (!hooks::SameRows(rows, value.rows)) {
                        left.emplace_back(i, hooks::ScriptValue{.name = value.name, .output = true, .list = true, .rows = std::move(rows), .row_fields = value.row_fields});
                    }
                } else if (value.flag && lua_type(state, -1) == LUA_TBOOLEAN) {
                    if (const bool truth = lua_toboolean(state, -1) != 0; truth != value.truth) {
                        left.emplace_back(i, hooks::ScriptValue{.name = value.name, .output = true, .flag = true, .truth = truth});
                    }
                } else if (value.flag) {
                    wrong = std::format("it left {} {}, not true or false", value.name, luaL_typename(state, -1));
                } else if (value.text && lua_type(state, -1) == LUA_TSTRING) {
                    std::size_t length = 0;
                    const char *text = lua_tolstring(state, -1, &length);
                    if (std::string_view(text, length) != value.word) {
                        left.emplace_back(i, hooks::ScriptValue{.name = value.name, .text = true, .word = std::string(text, length), .output = true});
                    }
                } else if (!value.text && lua_type(state, -1) == LUA_TNUMBER) {
                    if (const double number = lua_tonumber(state, -1); number != value.number) {
                        left.emplace_back(i, hooks::ScriptValue{.name = value.name, .number = number, .output = true});
                    }
                } else {
                    wrong = std::format("it left {} {}, not {}", value.name, luaL_typename(state, -1), value.text ? "text" : "a number");
                }
                lua_pop(state, 1);
            }
            lua_pop(state, 1);
        }
        lua_unref(vm.State(), table);
        if (ran && !wrong) {
            for (auto &[i, value] : left) {
                end.changed.push_back(value.name);
                values[i] = std::move(value);
            }
            return end;
        }
        if (last_stop == Stop::Time) {
            // The handler stays; an overrun only where its own time stopped it, not the tick's budget running out.
            if (call_bound) {
                Overran(pack);
            }
            return end;
        }
        end.failed = true;
        end.why = wrong ? *wrong : last_error;
        return end;
    }

    // A script's handler on a hook (game.hooks.add), found by its token as the hook runs.
    void RunHook(Pack &pack, int token, std::vector<hooks::ScriptValue> &values) {
        const PerfTrace::Span span(perf, PerfTrace::Hooks);
        const auto            handler = std::ranges::find(pack.hook_handlers, token, &HookHandler::token);
        if (handler == pack.hook_handlers.end()) {
            return;
        }
        if (const HandlerEnd end = CallHandler(pack, handler->function, LUA_NOREF, values); end.failed) {
            SwitchOff(pack, token, end.why);
        }
    }

    // The bridge for a kind of decision in a pack, made with its handler on the hook as the first of its decisions is attached. Null for a
    // hook that takes no scripts (attach_test keeps every decision's hook one that does).
    DecisionBridge *BridgeFor(Pack &pack, const AttachDecision &kind) {
        for (const std::unique_ptr<DecisionBridge> &bridge : pack.decision_bridges) {
            if (bridge->kind == &kind) {
                return bridge.get();
            }
        }
        hooks::Hook *hook = hooks::Find(kind.hook);
        if (hook == nullptr || !hook->TakesScripts()) {
            return nullptr;
        }
        auto bridge = std::make_unique<DecisionBridge>();
        bridge->kind = &kind;
        bridge->hook = hook;
        bridge->owner = std::format("{} (attached {} {})", pack.file, OfWord(kind.of), kind.name);
        DecisionBridge *made = bridge.get();
        hook->AddScript([this, &pack, made](std::vector<hooks::ScriptValue> &values) { RunDecisions(pack, *made, values); },
                        [this, &pack, made](const std::string &why, std::string_view field) { RefuseDecisions(pack, *made, why, field); }, 0, made->owner);
        pack.decision_bridges.push_back(std::move(bridge));
        return made;
    }

    // A decision reaching a pack's bridge: the thing the hook's field names, and its decide_ handlers, each on the outputs the last left.
    void RunDecisions(Pack &pack, DecisionBridge &bridge, std::vector<hooks::ScriptValue> &values) {
        const PerfTrace::Span span(perf, PerfTrace::Hooks);
        if (bridge.retired) {
            return;
        }
        bridge.writers.clear();
        const AttachDecision &kind = *bridge.kind;
        const auto            named = std::ranges::find(values, kind.routed_by, &hooks::ScriptValue::name);
        if (named == values.end() || !named->text) {
            return;
        }
        std::int64_t number = 0;
        if (!kind.also_by.empty()) {
            const auto second = std::ranges::find(values, kind.also_by, &hooks::ScriptValue::name);
            if (second == values.end() || second->text || second->flag || second->number != std::floor(second->number) || std::abs(second->number) > 1e9) {
                return;
            }
            number = static_cast<std::int64_t>(second->number);
        }
        const auto found = bridge.routes.find(RouteKey(named->word, kind.also_by.empty() ? nullptr : &number));
        if (found == bridge.routes.end()) {
            return;
        }
        // A copy: the run may disable the pack, after which the bridge is left alone.
        const std::vector<std::size_t> reached = found->second;
        for (const std::size_t i : reached) {
            if (!pack.on || bridge.retired) {
                return;
            }
            Decision &decision = bridge.decisions[i];
            if (decision.off) {
                continue;
            }
            const HandlerEnd end = CallHandler(pack, decision.function, decision.self, values);
            if (!pack.on || bridge.retired) {
                return;
            }
            if (end.failed) {
                SwitchOffDecision(pack, bridge, i, end.why);
            }
            for (const std::string_view field : end.changed) {
                const auto writer = std::ranges::find(bridge.writers, field, &std::pair<std::string_view, std::size_t>::first);
                if (writer != bridge.writers.end()) {
                    writer->second = i;
                } else {
                    bridge.writers.emplace_back(field, i);
                }
            }
        }
    }

    // The hook refused what the run's decisions left (its own checks), a field of it: the decision that left it is switched off. As for
    // any handler, nothing the run's decisions left is kept this time.
    void RefuseDecisions(Pack &pack, DecisionBridge &bridge, std::string_view why, std::string_view field) {
        if (bridge.retired) {
            return;
        }
        const auto writer = std::ranges::find(bridge.writers, field, &std::pair<std::string_view, std::size_t>::first);
        // Only a decision of the run can have changed what the hook checks; were none noted for the field, every writer of the run.
        std::vector<std::size_t> blamed;
        if (writer != bridge.writers.end()) {
            blamed.push_back(writer->second);
        } else {
            for (const auto &[changed, i] : bridge.writers) {
                blamed.push_back(i);
            }
        }
        for (const std::size_t i : blamed) {
            if (bridge.retired) {
                break;
            }
            SwitchOffDecision(pack, bridge, i, why);
        }
        if (!bridge.retired) {
            bridge.writers.clear();
        }
    }

    void SwitchOffDecision(Pack &pack, DecisionBridge &bridge, std::size_t i, std::string_view why) {
        Decision &decision = bridge.decisions[i];
        if (decision.off) {
            return;
        }
        decision.off = true;
        Report(pack, std::format("{}: its {} for {} on {} is switched off for the session: {}", pack.chunk, bridge.kind->name, decision.thing, bridge.hook->Declared().id, why),
               {}, true);
        // Every one off, the hook forgets the bridge, so its runs cost what they did before it (Disable's RemoveOwner again does nothing).
        if (std::ranges::all_of(bridge.decisions, &Decision::off)) {
            Retire(pack, bridge);
        }
    }

    // A bridge let go of (every decision off, or its pack disabled): the hook forgets it (once its run ends, if it's running), its
    // functions go, and it's kept, retired, as a run may still reach it. A later attach of the kind makes a new one (BridgeFor).
    void Retire(Pack &pack, DecisionBridge &bridge) {
        bridge.hook->RemoveOwner(bridge.owner);
        for (const Decision &decision : bridge.decisions) {
            lua_unref(vm.State(), decision.function);
        }
        bridge.decisions.clear();
        bridge.routes.clear();
        bridge.writers.clear();
        bridge.retired = true;
        const auto held = std::ranges::find(pack.decision_bridges, &bridge, &std::unique_ptr<DecisionBridge>::get);
        if (held != pack.decision_bridges.end()) {
            retired_bridges.push_back(std::move(*held));
            pack.decision_bridges.erase(held);
        }
    }

    // One more of an event's listeners (a subscription, an attached handler), and one fewer: the watcher hears the first and the last.
    void Listen(Event event) {
        if (listeners[static_cast<std::size_t>(event)]++ == 0 && watch) {
            watch(event, true);
        }
    }

    void Unlisten(Event event) {
        if (--listeners[static_cast<std::size_t>(event)] == 0 && watch) {
            watch(event, false);
        }
    }

    // A subscription dropped: its function's reference, and its count for Listens.
    void Forget(const Subscription &subscription) {
        lua_unref(vm.State(), subscription.function);
        if (subscription.catalogued != Event::Count) {
            Unlisten(subscription.catalogued);
        }
    }

    // Said in the log and the mod report, once for each place a pack's scripts go wrong.
    // always: said past the cap on places too (a suspension, events dropped), so a pack never stops without its reason.
    void Report(Pack &pack, std::string_view message, std::string_view trace = {}, bool always = false) {
        if ((pack.reports >= kMostReports && !always) || !said.insert(std::format("{}\n{}", pack.id, Site(message))).second) {
            return;
        }
        std::println(stderr, "luau: {}", message);
        for (std::size_t start = 0; start < trace.size();) {
            const std::size_t end = std::min(trace.find('\n', start), trace.size());
            if (end > start) {
                std::println(stderr, "luau:   {}", trace.substr(start, end - start));
            }
            start = end + 1;
        }
        mod_report::Add(mod_report::Kind::Problem, pack.file, message);
        if (++pack.reports == kMostReports) {
            const std::string rest = std::format("{}: its scripts went wrong in {} places; the rest aren't reported", pack.id, kMostReports);
            std::println(stderr, "luau: {}", rest);
            mod_report::Add(mod_report::Kind::Problem, pack.file, rest);
        }
    }

    // A pack's scripts stop for the session: what they subscribed, the handlers waiting, those queued, and its thread are let go.
    void Disable(Pack &pack) {
        if (pack.on) {
            pack.on = false;
            on--;
        }
        // What it put on the HUD goes with it, as Jeffie's API takes a mod's away as it unloads.
        ui::script_hud::RemovePack(pack.id);
        input::pack_actions::RemovePack(pack.id);
        dialog::script_choice::RemovePack(pack.id);
        ui::boss_caption::RemovePack(pack.id);
        combat::ForgetScalesOf(pack.id); // its monsters drawn at their own size again, as Jeffie's API gives a mod's back as it unloads
        dungeon::ForgetRequestsOf(pack.id); // and the floors built from now on its layout and modifiers no more
        for (const Subscription &subscription : pack.subscriptions) {
            Forget(subscription);
        }
        pack.subscriptions.clear();
        for (const Waiter &waiter : pack.waiters) {
            lua_unref(vm.State(), waiter.ref);
        }
        pack.waiters.clear();
        pack.queued.clear();
        for (const Instance &instance : pack.instances) {
            lua_unref(vm.State(), instance.function);
            Unlisten(instance.event);
        }
        attached -= pack.instances.size();
        pack.instances.clear();
        for (const auto &[path, script] : pack.scripts) {
            lua_unref(vm.State(), script);
        }
        pack.scripts.clear();
        for (const int held : pack.held) {
            lua_unref(vm.State(), held);
        }
        pack.held.clear();
        for (auto &routes : pack.routes) {
            routes.clear();
        }
        while (!pack.hook_handlers.empty()) {
            DropHook(pack, pack.hook_handlers.begin());
        }
        while (!pack.decision_bridges.empty()) {
            Retire(pack, *pack.decision_bridges.back());
        }
        if (pack.thread_ref != LUA_NOREF) {
            lua_unref(vm.State(), pack.thread_ref);
            pack.thread_ref = LUA_NOREF;
            pack.thread = nullptr;
        }
    }

    void Suspend(Pack &pack, std::string_view why) {
        Report(pack, std::format("{}: its scripts are suspended for the session: {}", pack.id, why), {}, true);
        Disable(pack);
        // What it held goes now, not as the collector comes to it: another pack shouldn't run out of memory on it.
        lua_gc(vm.State(), LUA_GCCOLLECT, 0);
    }

    // A pack's scripts stopped for running past their time: often enough within Limits::overrun_ticks, and they're suspended.
    void Overran(Pack &pack) {
        pack.overruns.push_back(ticks);
        while (!pack.overruns.empty() && ticks - pack.overruns.front() >= limits.overrun_ticks) {
            pack.overruns.pop_front();
        }
        if (static_cast<int>(pack.overruns.size()) >= limits.overruns) {
            Suspend(pack, std::format("stopped for running past their time {} times within {} ticks", pack.overruns.size(), limits.overrun_ticks));
        }
    }

    // What's left of a pack's own time this tick: every pack's together decides only whether a pack's turn comes (Deliver), so no pack's
    // script is stopped for time another pack took.
    [[nodiscard]] double Allowance(const Pack &pack) const { return limits.pack_ms - pack.spent_ms; }

    static Clock::time_point After(double ms) {
        return Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(ms));
    }

    /**
     * Starts or resumes thread, a pack's (held by ref), with arguments on its stack, within the deadline the watchdog was armed with, and deals
     * with how it stopped: a wait keeps it until its tick, an error is reported, its time or memory overrun counted or the pack suspended. False
     * for an error.
     */
    bool Run(Pack &pack, lua_State *thread, int ref, int arguments, bool sync = false) {
        last_stop = Stop::None;
        last_error.clear();
        const Clock::time_point start = Clock::now();
        running = {.pack = &pack, .thread = thread, .sync = sync};
        vm.Arm(true);
        const int status = lua_resume(thread, nullptr, arguments);
        vm.Arm(false);
        Running ran = std::exchange(running, {});
        // A check asked after the script's last safepoint (an error raised, a C function as the handler) is answered here, outside it, so
        // the interrupt left set doesn't stop the next script for time it didn't take.
        if (ran.check != Check::None) {
            watchdog.Lower();
            if (ran.stop == Stop::None) {
                if (std::optional<std::string> why = Judge(vm.State(), pack, ran.check)) {
                    Report(pack, std::format("{}: {}", pack.chunk, *why));
                    ran.stop = Stop::Memory;
                }
            }
        }
        const double ms = Ms(Clock::now() - start);
        pack.spent_ms += ms;
        spent_ms += ms;
        platform::HitchScriptTime(pack.id, ms / 1000.0);

        if (status == LUA_YIELD && ran.wait_ticks > 0 && ran.stop == Stop::None) {
            pack.waiters.push_back({.thread = thread, .ref = ref, .due = ticks + ran.wait_ticks});
            return true;
        }
        bool failed = status != LUA_OK;
        if (status == LUA_YIELD && ran.wait_ticks == 0) {
            last_error = std::format("{}: a handler yielded other than by game.runtime.wait, and was stopped", pack.chunk);
            Report(pack, last_error);
        } else if (status != LUA_OK && status != LUA_YIELD) {
            const char *trace = lua_debugtrace(thread);
            last_error = status == LUA_ERRMEM ? std::format("{}: the scripts ran out of memory", pack.chunk) : ErrorText(thread);
            Report(pack, last_error, trace != nullptr ? trace : "");
        }
        lua_unref(vm.State(), ref);
        last_stop = ran.stop;
        // A script that caught the stop in a pcall and ended has still run past its time or memory.
        if (ran.stop == Stop::Memory || status == LUA_ERRMEM) {
            Suspend(pack, "they ran out of memory");
            failed = true;
        } else if (ran.stop == Stop::Time) {
            if (!sync) {
                Overran(pack); // a hook's handler: RunHook decides
            }
            failed = true;
        }
        if (Pack *heaviest = std::exchange(this->heaviest, nullptr); heaviest != nullptr && heaviest->on) {
            Suspend(*heaviest, std::format("every pack's scripts together held more than {}, this pack's the most", Size(SoftTotal())));
        }
        return !failed;
    }

    // A new thread of a pack's, held by a reference: a handler's or its main script's, sharing the pack's globals and memory category.
    std::pair<lua_State *, int> NewThread(const Pack &pack) {
        lua_State *thread = lua_newthread(pack.thread);
        const int  ref = lua_ref(pack.thread, -1);
        lua_pop(pack.thread, 1);
        return {thread, ref};
    }

    // A pack's place in the host: its thread, sandboxed, and its memory category. Null past the most packs (said).
    Pack *MakePack(std::string_view id, std::string_view chunk, std::string_view file) {
        auto &pack = *packs.emplace_back(std::make_unique<Pack>(Pack{.id = std::string(id), .chunk = std::string(chunk), .file = std::string(file)}));
        pack.moonfactory = datapacks::CompatOf(id) == "moonfactory";
        if (packs.size() > kMostPacks) {
            Report(pack, std::format("{}: more than {} packs have scripts; this one's don't run", id, kMostPacks));
            return nullptr;
        }
        lua_State *state = vm.State();
        pack.memcat = static_cast<int>(packs.size());
        pack.thread = lua_newthread(state);
        // The category first: the pack's globals table, which luaL_sandboxthread makes, is the pack's memory too.
        lua_setmemcat(pack.thread, pack.memcat);
        luaL_sandboxthread(pack.thread);
        pack.thread_ref = lua_ref(state, -1);
        lua_pop(state, 1);
        return &pack;
    }

    bool AddPack(std::string_view id, std::string_view chunk, std::string_view source, std::string_view file) {
        Pack *made = MakePack(id, chunk, file);
        if (made == nullptr) {
            return false;
        }
        Pack      &pack = *made;
        lua_State *state = vm.State();
        const auto [thread, ref] = NewThread(pack);
        vm.Arm(true);
        const std::optional<std::string> error = Vm::Load(thread, chunk, source);
        vm.Arm(false);
        if (error) {
            Report(pack, *error);
            lua_unref(state, ref);
            Disable(pack);
            return false;
        }
        pack.on = true;
        on++;
        watchdog.Arm(After(limits.start_ms));
        const bool ran = Run(pack, thread, ref, 0);
        watchdog.Disarm();
        if (!ran && pack.on) {
            Disable(pack);
        }
        pack.spent_ms = 0.0;
        spent_ms = 0.0;
        return pack.on;
    }

    // An attached script's pack: the one script::Load made for it in load order (off if its main script failed: its attachments don't
    // run), or one made here (a test's host).
    Pack *PackFor(const Attachment &attachment, std::string_view file) {
        for (const std::unique_ptr<Pack> &pack : packs) {
            if (pack->id == attachment.pack) {
                return pack->on ? pack.get() : nullptr;
            }
        }
        Pack *pack = MakePack(attachment.pack, std::format("{}/scripts", attachment.pack), file);
        if (pack != nullptr) {
            pack->on = true;
            on++;
        }
        return pack;
    }

    // Why a document's property doesn't suit the script's declared one, or nothing. The script's properties table is at index.
    static std::optional<std::string> WrongProperty(lua_State *thread, int properties, const Field &property) {
        if (property.name == "id") {
            return std::string("properties.id: id is the thing's own");
        }
        if (properties == 0) {
            return std::format("properties.{}: the script declares no properties", property.name);
        }
        lua_getfield(thread, properties, property.name.c_str());
        const int declared = lua_type(thread, -1);
        lua_pop(thread, 1);
        const int given = std::holds_alternative<bool>(property.value) ? LUA_TBOOLEAN : std::holds_alternative<std::string>(property.value) ? LUA_TSTRING
                                                                                                                                            : LUA_TNUMBER;
        if (declared == LUA_TNIL) {
            return std::format("properties.{}: the script declares no such property", property.name);
        }
        if (declared != given) {
            return std::format("properties.{}: the script declares a {}, not a {}", property.name, lua_typename(thread, declared), lua_typename(thread, given));
        }
        return std::nullopt;
    }

    static void PushValue(lua_State *thread, const Value &value) {
        std::visit(
            [thread]<typename T>(const T &held) {
                if constexpr (std::is_same_v<T, bool>) {
                    lua_pushboolean(thread, held ? 1 : 0);
                } else if constexpr (std::is_same_v<T, std::int64_t>) {
                    lua_pushnumber(thread, static_cast<double>(held));
                } else if constexpr (std::is_same_v<T, double>) {
                    lua_pushnumber(thread, held);
                } else {
                    lua_pushlstring(thread, held.data(), held.size());
                }
            },
            value);
    }

    // What an attach makes as it runs (AttachBody), each reference noted as it's taken: kept by Commit once the attach has run without
    // error, let go of by Release otherwise.
    struct Attaching {
        Pack                                               *pack;
        const Attachment                                   *attachment;
        std::string_view                                    source;
        std::string                                         chunk;
        bool                                                started = false; // AttachBody has begun on it: it's never run twice
        bool                                                made = false;    // it ran the script and the pack took its table
        std::vector<std::pair<const AttachHandler *, int>>  handlers;        // the script's methods for the kind, each referenced
        std::vector<std::pair<const AttachDecision *, int>> decisions;       // and its decide_ methods, each referenced
        std::vector<int>                                    selves;          // the things' selves, in attachment->things' order
    };

    /**
     * The attach, run by Run as any script is, so the script's own code in it (its module, a metamethod its table has) is protected,
     * timed and held to its memory: the script's table (run once a pack, however many documents attach it), the document's properties
     * checked against the declared ones, the methods for the kind, and each thing's self: the declared properties, the document's over
     * them, its id last, and the script's table behind. Raises an error, the document's file first, for what can't be attached.
     */
    static int AttachBody(lua_State *thread) {
        // Only for the attach running, on its own thread, once: a script can reach this function (debug.info gives a running function)
        // and keep it, and its context lives only while Attach runs.
        Impl       &host = Of(thread);
        const void *context = lua_touserdata(thread, lua_upvalueindex(1));
        if (host.attaching_now == nullptr || context != host.attaching_now || thread != host.running.thread || host.attaching_now->started) {
            luaL_error(thread, "attaching is the game's own");
        }
        Attaching &attaching = *host.attaching_now;
        attaching.started = true;
        const Attachment &attachment = *attaching.attachment;
        const char       *where = attachment.source.c_str();
        if (const auto cached = attaching.pack->scripts.find(attachment.script); cached != attaching.pack->scripts.end()) {
            lua_getref(thread, cached->second);
        } else {
            if (std::optional<std::string> error = Vm::Load(thread, attaching.chunk, attaching.source)) {
                luaL_error(thread, "%s: %s", where, error->c_str());
            }
            lua_call(thread, 0, 1);
            if (!lua_istable(thread, -1)) {
                luaL_error(thread, "%s: %s returns its table (local Script = {} ... return Script)", where, attaching.chunk.c_str());
            }
            // The pack's from here, whatever becomes of this attach: a script runs once for the pack.
            attaching.pack->scripts.emplace(attachment.script, lua_ref(thread, -1));
            attaching.made = true;
        }
        const int module = lua_gettop(thread);
        lua_getfield(thread, module, "properties");
        const int properties = lua_istable(thread, -1) ? lua_gettop(thread) : 0;
        for (const Field &property : attachment.properties) {
            if (std::optional<std::string> wrong = WrongProperty(thread, properties, property)) {
                luaL_error(thread, "%s: %s", where, wrong->c_str());
            }
        }
        std::string names;
        for (const AttachHandler &handler : AttachHandlers()) {
            if (handler.of != attachment.of) {
                continue;
            }
            names += std::format("{}{}", names.empty() ? "" : ", ", handler.name);
            lua_getfield(thread, module, std::string(handler.name).c_str());
            if (lua_isfunction(thread, -1)) {
                attaching.handlers.emplace_back(&handler, lua_ref(thread, -1));
            }
            lua_pop(thread, 1);
        }
        for (const AttachDecision &decision : AttachDecisions()) {
            if (decision.of != attachment.of) {
                continue;
            }
            names += std::format("{}{}", names.empty() ? "" : ", ", decision.name);
            lua_getfield(thread, module, std::string(decision.name).c_str());
            if (lua_isfunction(thread, -1)) {
                attaching.decisions.emplace_back(&decision, lua_ref(thread, -1));
            }
            lua_pop(thread, 1);
        }
        if (attaching.handlers.empty() && attaching.decisions.empty()) {
            luaL_error(thread, "%s: %s has none of the handlers its things get (%s)", where, attaching.chunk.c_str(), names.c_str());
        }
        for (const std::string &thing : attachment.things) {
            lua_createtable(thread, 0, 4);
            if (properties != 0) {
                lua_pushnil(thread);
                while (lua_next(thread, properties) != 0) {
                    lua_pushvalue(thread, -2);
                    lua_insert(thread, -2);
                    lua_settable(thread, -4);
                }
            }
            for (const Field &property : attachment.properties) {
                PushValue(thread, property.value);
                lua_setfield(thread, -2, property.name.c_str());
            }
            lua_pushlstring(thread, thing.data(), thing.size());
            lua_setfield(thread, -2, "id"); // last: a declared property of that name doesn't hide it
            lua_createtable(thread, 0, 1);
            lua_pushvalue(thread, module);
            lua_setfield(thread, -2, "__index");
            lua_setmetatable(thread, -2);
            attaching.selves.push_back(lua_ref(thread, -1));
            lua_pop(thread, 1);
        }
        return 0;
    }

    // An attach that ran: the script's table kept for the pack, the selves held, and an instance for each thing's handler, routed.
    void Commit(Attaching &attaching) {
        Pack      &pack = *attaching.pack;
        lua_State *state = vm.State();
        for (std::size_t i = 0; i < attaching.selves.size(); i++) {
            const std::string &thing = attaching.attachment->things[i];
            for (const auto &[handler, function] : attaching.handlers) {
                lua_getref(state, function);
                const int held = lua_ref(state, -1); // each instance its own reference, which Disable lets go of
                lua_pop(state, 1);
                pack.routes[static_cast<std::size_t>(handler->event)][std::format("{}\n{}", handler->routed_by, thing)].push_back(pack.instances.size());
                pack.instances.push_back({.event = handler->event, .function = held, .self = attaching.selves[i]});
                attached++;
                Listen(handler->event);
            }
            for (const auto &[kind, function] : attaching.decisions) {
                DecisionBridge *bridge = BridgeFor(pack, *kind);
                if (bridge == nullptr) {
                    continue;
                }
                lua_getref(state, function);
                const int held = lua_ref(state, -1);
                lua_pop(state, 1);
                bridge->routes[thing].push_back(bridge->decisions.size());
                bridge->decisions.push_back({.function = held, .self = attaching.selves[i], .thing = thing});
            }
            pack.held.push_back(attaching.selves[i]); // the thing's instances share it
        }
        attaching.selves.clear();
        Release(attaching);
    }

    // What an attach took and nobody keeps: all of it after an error, the handlers' own references after Commit.
    void Release(Attaching &attaching) {
        lua_State *state = vm.State();
        for (const auto &[handler, function] : attaching.handlers) {
            lua_unref(state, function);
        }
        attaching.handlers.clear();
        for (const auto &[decision, function] : attaching.decisions) {
            lua_unref(state, function);
        }
        attaching.decisions.clear();
        for (const int self : attaching.selves) {
            lua_unref(state, self);
        }
        attaching.selves.clear();
    }

    /**
     * Attaches a script to things (script/attach.hpp): AttachBody, run as a pack's script runs, within a main script's time. An error, a
     * stop for time or memory (a pack out of memory suspended, as anywhere) attaches nothing, said as any script's error is. The script's
     * top level can't subscribe (Subscribe refuses while attaching_now), so a failed attach leaves nothing behind but the script's
     * table, which the pack keeps.
     */
    bool Attach(const Attachment &attachment, std::string_view source, std::string_view file) {
        Pack *made = PackFor(attachment, file);
        if (made == nullptr) {
            return false;
        }
        Pack     &pack = *made;
        Attaching attaching{.pack = &pack, .attachment = &attachment, .source = source, .chunk = std::format("{}/{}", attachment.pack, attachment.script)};
        const auto [thread, ref] = NewThread(pack);
        lua_pushlightuserdata(thread, &attaching);
        lua_pushcclosure(thread, AttachBody, "attach", 1);
        attaching_now = &attaching;
        watchdog.Arm(After(limits.start_ms));
        const bool ran = Run(pack, thread, ref, 0);
        watchdog.Disarm();
        attaching_now = nullptr;
        pack.spent_ms = 0.0;
        spent_ms = 0.0;
        if (!ran || !pack.on) {
            // A table the failed attach made goes too (a script that caught its stop and returned it isn't attached by another document):
            // the next document attaching the script runs it again.
            if (const auto made = pack.scripts.find(attachment.script); attaching.made && made != pack.scripts.end()) {
                lua_unref(vm.State(), made->second);
                pack.scripts.erase(made);
            }
            Release(attaching);
            return false;
        }
        Commit(attaching);
        return true;
    }

    void Post(Event event, std::vector<Field> fields) {
        if (listeners[static_cast<std::size_t>(event)] == 0) {
            return;
        }
        const PerfTrace::Span span(perf, PerfTrace::Posts);
        // The payload is the game's, never refused for a script's memory: a framework may post while a script runs (a call it makes). The
        // limit and the stack come back as they were however this ends (an allocation failing throws).
        lua_State *state = vm.State();

        struct Restore {
            Vm  &vm;
            bool armed;
            int  top;

            explicit Restore(Vm &kept) : vm(kept), armed(kept.Armed()), top(lua_gettop(kept.State())) {}

            ~Restore() {
                lua_settop(vm.State(), top);
                vm.Arm(armed);
            }

            Restore(const Restore &) = delete;
            Restore &operator=(const Restore &) = delete;
        } const restore(vm);

        vm.Arm(false);
        lua_createtable(state, 0, static_cast<int>(fields.size()));
        for (const Field &field : fields) {
            std::visit(
                [state]<typename T>(const T &value) {
                    if constexpr (std::is_same_v<T, bool>) {
                        lua_pushboolean(state, value ? 1 : 0);
                    } else if constexpr (std::is_same_v<T, std::int64_t>) {
                        lua_pushnumber(state, static_cast<double>(value));
                    } else if constexpr (std::is_same_v<T, double>) {
                        lua_pushnumber(state, value);
                    } else {
                        lua_pushlstring(state, value.data(), value.size());
                    }
                },
                field.value);
            lua_setfield(state, -2, field.name.c_str());
        }
        lua_setreadonly(state, -1, true);
        const auto payload = std::make_shared<const Payload>(state, lua_ref(state, -1));
        for (const std::unique_ptr<Pack> &pack : packs) {
            for (const Subscription &subscription : pack->subscriptions) {
                if (subscription.catalogued != event) {
                    continue;
                }
                if (pack->queued.size() >= limits.queued) {
                    Report(*pack, std::format("{}: its scripts fell behind: past {} handlers waiting, its events are dropped", pack->id, limits.queued), {}, true);
                    break;
                }
                pack->queued.push_back({.token = subscription.token, .payload = payload});
            }
        }
        // The attached scripts' handlers of the thing the payload names (script/attach.hpp), one lookup a pack.
        for (const AttachHandler &handler : AttachHandlers()) {
            if (attached == 0 || handler.event != event) {
                continue;
            }
            const auto named = std::ranges::find(fields, handler.routed_by, &Field::name);
            if (named == fields.end() || !std::holds_alternative<std::string>(named->value)) {
                continue;
            }
            const std::int64_t *number = nullptr;
            if (!handler.also_by.empty()) {
                const auto second = std::ranges::find(fields, handler.also_by, &Field::name);
                if (second == fields.end() || !std::holds_alternative<std::int64_t>(second->value)) {
                    continue;
                }
                number = &std::get<std::int64_t>(second->value);
            }
            const std::string key = std::format("{}\n{}", handler.routed_by, RouteKey(std::get<std::string>(named->value), number));
            for (const std::unique_ptr<Pack> &pack : packs) {
                const auto &routes = pack->routes[static_cast<std::size_t>(event)];
                const auto  found = routes.find(key);
                if (found == routes.end()) {
                    continue;
                }
                for (const std::size_t instance : found->second) {
                    if (pack->queued.size() >= limits.queued) {
                        Report(*pack, std::format("{}: its scripts fell behind: past {} handlers waiting, its events are dropped", pack->id, limits.queued), {}, true);
                        break;
                    }
                    pack->queued.push_back({.token = 0, .payload = payload, .instance = static_cast<int>(instance)});
                }
            }
        }
    }

    // A pack's turn: the handlers whose wait is over (unless waits_end is false), then those queued, while its time lasts; the rest wait.
    void Turn(Pack &pack, bool waits_end = true) {
        const bool   woken = waits_end && std::ranges::any_of(pack.waiters, [this](const Waiter &waiter) { return waiter.due <= ticks; });
        const double allowance = Allowance(pack);
        if (!pack.on || (!woken && pack.queued.empty()) || allowance <= 0.0) {
            return;
        }
        // The watchdog once for the turn, not for each script: what a pack has left this tick is its time from here.
        const Clock::time_point deadline = After(allowance);
        watchdog.Arm(deadline);
        const auto in_time = [&pack, deadline] { return pack.on && Clock::now() < deadline; };
        for (std::size_t i = 0; woken && i < pack.waiters.size() && in_time();) {
            if (pack.waiters[i].due > ticks) {
                i++;
                continue;
            }
            const Waiter waiter = pack.waiters[i];
            pack.waiters.erase(pack.waiters.begin() + static_cast<std::ptrdiff_t>(i));
            Run(pack, waiter.thread, waiter.ref, 0);
        }
        while (!pack.queued.empty() && in_time()) {
            const Queued queued = std::move(pack.queued.front());
            pack.queued.pop_front();
            if (queued.instance >= 0) {
                // An attached script's handler: the method, called on the thing's self with the payload.
                const Instance &instance = pack.instances[static_cast<std::size_t>(queued.instance)];
                const auto [thread, ref] = NewThread(pack);
                lua_getref(thread, instance.function);
                lua_getref(thread, instance.self);
                lua_getref(thread, queued.payload->table);
                Run(pack, thread, ref, 2);
                continue;
            }
            const auto subscription = std::ranges::find(pack.subscriptions, queued.token, &Subscription::token);
            if (subscription == pack.subscriptions.end()) {
                continue; // unsubscribed since it was posted
            }
            const auto [thread, ref] = NewThread(pack);
            lua_getref(thread, subscription->function);
            lua_getref(thread, queued.payload->table);
            Run(pack, thread, ref, 1);
        }
        watchdog.Disarm();
    }

    void Deliver() {
        if (on == 0) {
            return;
        }
        {
            const PerfTrace::Span span(perf, PerfTrace::Turns);
            Turns();
        }
        if (perf.On()) {
            perf.EndTick();
        }
    }

    // Deliver's turns: a tick passes, and each pack's turn while every pack's time this tick lasts.
    void Turns() {
        ticks++;
        spent_ms = 0.0;
        for (const std::unique_ptr<Pack> &pack : packs) {
            pack->spent_ms = 0.0;
            pack->hook_spent_ms = 0.0;
            pack->hook_skipping = false;
        }
        // In load order; once every pack's time this tick is spent, those whose turn hasn't come wait, and the next tick starts with them.
        for (std::size_t n = 0; n < packs.size(); n++) {
            const std::size_t i = (first + n) % packs.size();
            if (spent_ms >= limits.total_ms) {
                first = i;
                return;
            }
            Turn(*packs[i]);
        }
        first = 0;
    }

    void Stop(std::int64_t frame) {
        // Only the stopping handlers: waits don't end, nor are events posted before delivered (and a full queue can't drop the stopping).
        for (const std::unique_ptr<Pack> &pack : packs) {
            pack->queued.clear();
        }
        Post(Event::RuntimeStopping, {
                                         {.name = "game",  .value = std::string(kGame)},
                                         {.name = "frame", .value = frame             }
        });
        for (const std::unique_ptr<Pack> &pack : packs) {
            pack->spent_ms = 0.0;
            Turn(*pack, false);
        }
        for (const std::unique_ptr<Pack> &pack : packs) {
            Disable(*pack);
        }
    }
};

std::string_view CallingPack(lua_State *thread) {
    const Host::Impl::Pack *pack = Host::Impl::Of(thread).running.pack;
    return pack != nullptr ? std::string_view(pack->id) : std::string_view(""); // never a null pointer: Lua copies from it
}

std::string_view SubscribedEvent(lua_State *thread, std::string_view name, bool &routed) {
    const Host::Impl::Pack *pack = Host::Impl::Of(thread).running.pack;
    const std::string_view  used = CompatName(pack != nullptr && pack->moonfactory, name);
    routed = used != name;
    const Event event = Catalogued(used);
    return event != Event::Count ? kEvents[static_cast<std::size_t>(event)].name : std::string_view();
}

int CountThisTick(lua_State *thread, std::string_view kind) {
    Host::Impl       &impl = Host::Impl::Of(thread);
    Host::Impl::Pack *pack = impl.running.pack;
    if (pack == nullptr) {
        return 0;
    }
    if (pack->counted_tick != impl.ticks) {
        pack->counted_tick = impl.ticks;
        pack->counted.clear();
    }
    return ++pack->counted[std::string(kind)];
}

std::span<const Call> RuntimeCalls() {
    static const std::array kCalls = {
        Call{.domain = "events",  .name = "subscribe",   .summary = "Calls a function with an event's payload each time the event is sent; returns a token.",                                                         .takes = "(event: string, callback: (payload: {[string]: any}) -> ())",                             .returns = "number", .phase = Phase::Any, .function = Host::Impl::Subscribe,   .args = Args::Positional},
        Call{.domain = "events",  .name = "unsubscribe", .summary = "Stops a subscription game.events.subscribe made.",                                                                                               .takes = "(token: number)",                                                                         .returns = "true",   .phase = Phase::Any, .function = Host::Impl::Unsubscribe, .args = Args::Positional},
        Call{.domain = "hooks",   .name = "add",         .summary = "Takes part in a hook's decision: calls a function with the hook's fields as the game decides, keeping the outputs it changes; returns a token.", .takes = "(hook: string, handler: (fields: {[string]: any}) -> (), options: {priority: number?}?)", .returns = "number", .phase = Phase::Any, .function = Host::Impl::AddHook,     .args = Args::Positional},
        Call{.domain = "hooks",   .name = "remove",      .summary = "Takes away a handler game.hooks.add added.",                                                                                                     .takes = "(token: number)",                                                                         .returns = "true",   .phase = Phase::Any, .function = Host::Impl::RemoveHook,  .args = Args::Positional},
        Call{.domain = "runtime", .name = "wait",        .summary = "Suspends the handler or main script for 1 to 5,184,000 ticks.",                                                                                  .takes = "(ticks: number)",                                                                         .returns = "()",     .phase = Phase::Any, .function = Host::Impl::Wait,        .args = Args::Positional},
    };
    return kCalls;
}

Host::Host(Limits limits, PrintSink print) : impl_(std::make_unique<Impl>(limits, std::move(print))) {}

Host::~Host() = default;

bool Host::AddPack(std::string_view pack, std::string_view chunk, std::string_view source, std::string_view file) {
    return impl_->AddPack(pack, chunk, source, file);
}

bool Host::Attach(const Attachment &attachment, std::string_view source, std::string_view file) {
    return impl_->Attach(attachment, source, file);
}

void Host::Watch(ListenSink sink) {
    impl_->watch = std::move(sink);
}

bool Host::Listens(Event event) const {
    return impl_->listeners[static_cast<std::size_t>(event)] > 0;
}

void Host::Post(Event event, std::vector<Field> payload) {
    impl_->Post(event, std::move(payload));
}

void Host::Deliver() {
    impl_->Deliver();
}

void Host::Stop(std::int64_t frame) {
    impl_->Stop(frame);
}

std::uint64_t Host::Ticks() const {
    return impl_->ticks;
}

bool Host::Running(std::string_view pack) const {
    return std::ranges::any_of(impl_->packs, [pack](const std::unique_ptr<Impl::Pack> &each) { return each->id == pack && each->on; });
}

std::size_t Host::Collections() const {
    return impl_->collections;
}

std::size_t Host::Waiting() const {
    std::size_t waiting = 0;
    for (const std::unique_ptr<Impl::Pack> &pack : impl_->packs) {
        waiting += pack->waiters.size();
    }
    return waiting;
}

namespace {

// The game's host; none until a pack has scripts. Its holder is never destroyed: a game ended without script::Stop (std::exit) doesn't
// destroy the host after the hooks it has bridges on, whose order of destruction across files is unspecified.
std::unique_ptr<Host> &g_host = *new std::unique_ptr<Host>();

} // namespace

void Load(PrintSink print, Limits limits) {
    g_host.reset();
    // Nothing of the scripts before is left on the keys (their packs' actions and contexts), nor a question or a boss card of theirs.
    input::pack_actions::Clear();
    dialog::script_choice::Clear();
    ui::boss_caption::ClearScript();
    const Clock::time_point                start = Clock::now();
    const std::vector<datapacks::PackFile> mains = datapacks::FindInEach("scripts/main.luau");
    const std::vector<Attachment>          attachments = ReadAttachments();

    // Every pack with scripts, in load order (so its handlers hear each event in its turn): its main script, or an empty one where it
    // has only scripts attached to things. Each with a file to say it by and to find its place in the order.
    struct Scripted {
        std::string                pack;
        std::string                file;
        const datapacks::PackFile *main = nullptr;
    };

    std::vector<Scripted> scripted;
    for (const datapacks::PackFile &main : mains) {
        scripted.push_back({.pack = main.pack, .file = main.file.Display(), .main = &main});
    }
    for (const Attachment &attachment : attachments) {
        if (!std::ranges::contains(scripted, attachment.pack, &Scripted::pack)) {
            scripted.push_back({.pack = attachment.pack, .file = attachment.source});
        }
    }
    std::ranges::stable_sort(scripted, {}, [](const Scripted &each) { return datapacks::PriorityOf(each.file); });
    if (scripted.empty()) {
        return;
    }
    g_host = std::make_unique<Host>(limits, print);
    // The hooks' events reach the scripts through bridges added only while a script listens.
    g_host->Watch([host = g_host.get()](Event event, bool listened) { Bridge(*host, event, listened); });

    std::size_t           running = 0;
    std::set<std::string> unread; // packs whose main script couldn't be read: as one that failed, they attach nothing
    for (const Scripted &each : scripted) {
        std::vector<std::uint8_t> bytes;
        if (each.main != nullptr && !vfs::Read(each.main->file, bytes)) {
            std::println(stderr, "luau: {}: can't be read", each.file);
            mod_report::Add(mod_report::Kind::Problem, each.file, "can't be read");
            unread.insert(each.pack);
            continue;
        }
        const std::string_view source(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        const std::string      chunk = each.main != nullptr ? std::format("{}/scripts/main.luau", each.pack) : std::format("{}/scripts", each.pack);
        running += g_host->AddPack(each.pack, chunk, source, each.file) ? 1 : 0;
    }
    // The scripts attached to things, each from its own pack's scripts/, after every main script.
    for (const Attachment &attachment : attachments) {
        if (unread.contains(attachment.pack)) {
            continue;
        }
        const std::vector<datapacks::PackFile> files = datapacks::FindInEach(attachment.script);
        const auto                             own = std::ranges::find(files, attachment.pack, &datapacks::PackFile::pack);
        std::vector<std::uint8_t>              bytes;
        if (own == files.end() || !vfs::Read(own->file, bytes)) {
            const std::string message = std::format("{}: the pack has no {} to attach", attachment.id, attachment.script);
            std::println(stderr, "luau: {}: {}", attachment.source, message);
            mod_report::Add(mod_report::Kind::Problem, attachment.source, message);
            continue;
        }
        g_host->Attach(attachment, std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()), own->file.Display());
    }
    g_host->Post(Event::RuntimeStarted, {
                                            {.name = "game",      .value = std::string(kGame)                  },
                                            {.name = "api_major", .value = std::int64_t{noktus::packs::kModApi}}
    });
    std::println(stderr, "scripts: {} of {} packs' scripts running, started in {:.1f} ms", running, scripted.size(), Ms(Clock::now() - start));
}

bool Listens(Event event) {
    return g_host && g_host->Listens(event);
}

void Post(Event event, std::vector<Field> payload) {
    if (!g_host || !g_host->Listens(event)) {
        return;
    }
    // From the game's own code, which mustn't unwind for a script's sake: a post that fails (out of memory) loses this one event.
    try {
        payload.push_back({.name = "frame", .value = static_cast<std::int64_t>(app::GameFrameCount())});
        g_host->Post(event, std::move(payload));
    } catch (const std::exception &error) {
        std::println(stderr, "luau: {} lost: {}", kEvents[static_cast<std::size_t>(event)].name, error.what());
    }
}

void Deliver() {
    // Packs' actions counted for the tick, before any handler reads them.
    const quest::IGame *game = quest::Game();
    input::pack_actions::Tick(game != nullptr && game->FreePlay());
    if (g_host) {
        g_host->Deliver();
    }
}

void Stop() {
    if (g_host) {
        g_host->Stop(app::GameFrameCount());
        g_host.reset();
    }
}

} // namespace dc::script
