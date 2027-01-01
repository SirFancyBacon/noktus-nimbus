#include "script/bridges.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <format>
#include <iterator>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/gameloop.hpp"
#include "combat/control.hpp"
#include "combat/hits.hpp"
#include "combat/hooks.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "enemies/hooks.hpp"
#include "enemies/species.hpp"
#include "fishing/framework.hpp"
#include "fishing/hooks.hpp"
#include "georama/hooks.hpp"
#include "item/framework.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "town/hooks.hpp"
#include "world/hooks.hpp"
#include "world/ids.hpp"

namespace dc::script {

namespace {

// After every other after handler: the game's own (a quest's counters) have heard it first.
constexpr int kPriority = -100000;

// The words payloads use, as the hooks' declarations and docs/HOOKS.md write them.
constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};
constexpr std::array<std::string_view, 5> kSpawnSources = {"floor", "back_floor", "floor_return", "script", "debug"};
constexpr std::array<std::string_view, 4> kPickupSources = {"floor", "stolen", "chest", "town_box"};
constexpr std::array<std::string_view, 2> kUseSources = {"menu", "quick_slot"};
constexpr std::array<std::string_view, 6> kUseActions = {"use", "eat", "drink", "repair", "throw", "level_up"};
constexpr std::array<std::string_view, 2> kTalkReasons = {"talk", "auto_talk"};
constexpr std::array<std::string_view, 3> kOutcomes = {"running", "ended", "missing"};
constexpr std::array<std::string_view, 4> kTimes = {"day", "evening", "night", "morning"};
constexpr std::array<std::string_view, 4> kLossCauses = {"pressed_early", "let_go", "snapped", "refused"};

// A word of a list by an index or an enum's value, or none where it's out of the list.
template <std::size_t N, class Index>
std::string Word(const std::array<std::string_view, N> &words, Index index, std::string_view none = "none") {
    const auto at = static_cast<std::size_t>(index);
    return std::string(at < N ? words[at] : none);
}

// An item's ID; a copy with state of its own (a handle) as its item's.
std::string ItemId(int number) {
    const item::Def *item = number >= 0 ? item::Find(item::Definition(number)) : nullptr;
    return item != nullptr ? item->id : "none";
}

std::string SpeciesId(int entry) {
    return entry >= 0 ? enemies::SpeciesId(entry) : "none";
}

std::string DungeonId(int dungeon) {
    const std::string_view id = world::DungeonId(dungeon);
    return id.empty() ? "none" : std::string(id);
}

// One of the five towns with villagers (0 Norune to 4 Yellow Drops), as the hooks' town fields are; none for another map.
std::string TownId(int town) {
    constexpr int          kTowns = 5;
    const std::string_view id = town >= 0 && town < kTowns ? world::TownId(town) : std::string_view();
    return id.empty() ? "none" : std::string(id);
}

std::string OrNone(const std::string &text) {
    return text.empty() ? "none" : text;
}

// A character as the kill and the pickup hooks give them: 0 Toan to 5 Osmond, -1 an item, -2 none.
std::string Character(int character) {
    return character >= 0 ? Word(kCharacters, character) : character == -1 ? "item"
                                                                           : "none";
}

std::string Side(bool back) {
    return back ? "back" : "front";
}

// Adds or takes away an after handler of hook posting event to host with the payload a context gives (none: not this event's).
template <class Context, class Payload>
void Toggle(hooks::Event<Context> &hook, Host &host, Event event, bool listened, Payload payload) {
    // The host's own: another host's bridge of the event (a test's) is another owner.
    const std::string owner = std::format("script:{}:{}", Events()[static_cast<std::size_t>(event)].name, static_cast<const void *>(&host));
    if (!listened) {
        hook.RemoveOwner(owner);
        return;
    }
    hook.AddAfter(
        [&host, event, payload](const Context &context) {
            // A post that fails (out of memory) loses this one event, not the bridge: a handler that throws is taken away for good, and
            // the event would go quiet while scripts still listen.
            try {
                std::optional<std::vector<Field>> fields = payload(context);
                if (fields) {
                    fields->push_back({.name = "frame", .value = static_cast<std::int64_t>(app::GameFrameCount())});
                    host.Post(event, std::move(*fields));
                }
            } catch (const std::exception &error) {
                std::println(stderr, "luau: {} lost: {}", Events()[static_cast<std::size_t>(event)].name, error.what());
            }
        },
        kPriority, owner);
}

using Payload = std::optional<std::vector<Field>>;

// A live monster's handle (combat/control.hpp), -1 for a place none holds.
std::int64_t EnemyHandle(int slot) {
    const combat::Enemy *enemy = combat::EnemyAt(slot);
    return enemy != nullptr ? enemy->handle : -1;
}

Payload Kill(const combat::MonsterKilled &kill) {
    return std::vector<Field>{
        {.name = "enemy", .value = EnemyHandle(kill.slot)},
        {.name = "slot", .value = std::int64_t{kill.slot}},
        {.name = "species", .value = SpeciesId(kill.species)},
        {.name = "character", .value = Character(kill.character)},
        {.name = "weapon", .value = ItemId(kill.weapon)},
        {.name = "element", .value = Word(item::kWeaponElements, kill.element)},
        {.name = "cause", .value = std::string(kill.poison ? "poison" : kill.script ? "script" : "hit")},
        {.name = "max_hp", .value = std::int64_t{kill.max_hp}},
        {.name = "overkill", .value = std::int64_t{kill.overkill}},
    };
}

Payload Spawn(const enemies::EnemySpawn &spawn) {
    return std::vector<Field>{
        {.name = "enemy", .value = EnemyHandle(spawn.slot)},
        {.name = "slot", .value = std::int64_t{spawn.slot}},
        {.name = "species", .value = SpeciesId(spawn.species)},
        {.name = "source", .value = Word(kSpawnSources, spawn.source)},
        {.name = "dungeon", .value = DungeonId(spawn.dungeon)},
        {.name = "floor", .value = std::int64_t{spawn.floor}},
        {.name = "side", .value = Side(spawn.back)},
        {.name = "x", .value = static_cast<double>(spawn.x)},
        {.name = "y", .value = static_cast<double>(spawn.y)},
        {.name = "z", .value = static_cast<double>(spawn.z)},
        {.name = "max_hp", .value = std::int64_t{spawn.max_hp}},
        {.name = "defense", .value = std::int64_t{spawn.defense}},
        {.name = "reward_exp", .value = std::int64_t{spawn.reward_exp}},
        {.name = "reward_money", .value = std::int64_t{spawn.reward_money}},
        {.name = "story", .value = spawn.event_flag >= 0},
    };
}

std::vector<Field> PickupFields(const item::ItemPickup &pickup) {
    return {
        {.name = "item", .value = ItemId(pickup.item)},
        {.name = "count", .value = std::int64_t{pickup.count}},
        {.name = "source", .value = Word(kPickupSources, pickup.source)},
        {.name = "dungeon", .value = DungeonId(pickup.dungeon)},
        {.name = "floor", .value = std::int64_t{pickup.floor}},
        {.name = "side", .value = Side(pickup.back)},
        {.name = "size", .value = std::string(pickup.large ? "large" : "small")},
        {.name = "character", .value = Character(pickup.character)},
    };
}

Payload Pickup(const item::ItemPickup &pickup) {
    return PickupFields(pickup);
}

Payload Chest(const item::ItemPickup &pickup) {
    return pickup.source == item::PickupSource::Chest ? Payload(PickupFields(pickup)) : std::nullopt;
}

Payload Use(const item::ItemUse &use) {
    const bool on_weapon = use.action == item::UseAction::Repair || use.action == item::UseAction::LevelUp;
    return std::vector<Field>{
        {.name = "item", .value = ItemId(use.item)},
        {.name = "source", .value = Word(kUseSources, use.source)},
        {.name = "action", .value = Word(kUseActions, use.action)},
        {.name = "character", .value = Character(use.character)},
        {.name = "target", .value = std::string(on_weapon ? "weapon" : "character")},
        {.name = "weapon", .value = ItemId(use.weapon)},
        {.name = "place", .value = std::string(use.dungeon ? "dungeon" : "town")},
        {.name = "stamina_cost", .value = static_cast<double>(use.stamina_cost)},
    };
}

Payload Talk(const dialog::Talk &talk) {
    return std::vector<Field>{
        {.name = "town", .value = TownId(talk.town)},
        {.name = "villager", .value = std::int64_t{talk.villager}},
        {.name = "interior", .value = talk.interior},
        {.name = "reason", .value = Word(kTalkReasons, talk.reason)},
    };
}

Payload TownEvent(const town::EventStart &start) {
    return std::vector<Field>{
        {.name = "map", .value = std::int64_t{start.map}},
        {.name = "town", .value = TownId(start.map)},
        {.name = "interior", .value = OrNone(start.interior_name)},
        {.name = "reason", .value = std::string(town::ReasonWord(start.reason))},
        {.name = "program", .value = std::int64_t{start.program}},
        {.name = "villager", .value = std::int64_t{start.villager}},
        {.name = "item", .value = ItemId(start.item)},
        {.name = "outcome", .value = Word(kOutcomes, start.outcome)},
    };
}

Payload Floor(const dungeon::FloorGenerated &floor) {
    return std::vector<Field>{
        {.name = "dungeon",  .value = DungeonId(floor.dungeon) },
        {.name = "floor",    .value = std::int64_t{floor.floor}},
        {.name = "side",     .value = Side(floor.back)         },
        {.name = "seed",     .value = std::int64_t{floor.seed} },
        {.name = "rooms",    .value = std::int64_t{floor.rooms}},
        {.name = "boxes",    .value = std::int64_t{floor.boxes}},
        {.name = "atla",     .value = std::int64_t{floor.atla} },
        {.name = "gate_key", .value = ItemId(floor.gate_key)   },
    };
}

Payload Caught(const fishing::FishCatch &fish) {
    return std::vector<Field>{
        {.name = "species", .value = fish.species != nullptr ? fish.species->id : std::string("none")},
        {.name = "size", .value = std::int64_t{fish.size}},
        {.name = "points", .value = std::int64_t{fish.points}},
        {.name = "place", .value = fish.place != nullptr ? fish.place->id : std::string("none")},
        {.name = "bait", .value = OrNone(fish.bait)},
        {.name = "rod", .value = OrNone(fish.rod)},
        {.name = "time", .value = Word(kTimes, fish.time)},
        {.name = "kept", .value = fish.kept},
    };
}

Payload Lost(const fishing::FishLost &fish) {
    return std::vector<Field>{
        {.name = "species", .value = fish.species != nullptr ? fish.species->id : std::string("none")},
        {.name = "place", .value = fish.place != nullptr ? fish.place->id : std::string("none")},
        {.name = "bait", .value = OrNone(fish.bait)},
        {.name = "cause", .value = Word(kLossCauses, fish.why)},
        {.name = "bait_lost", .value = fish.bait_lost},
    };
}

Payload Left(const world::MapJumpRequest &jump) {
    return std::vector<Field>{
        {.name = "from",   .value = std::int64_t{jump.from}                        },
        {.name = "to",     .value = std::int64_t{jump.to}                          },
        {.name = "event",  .value = std::int64_t{jump.event}                       },
        {.name = "reason", .value = std::string(world::JumpReasonName(jump.reason))},
    };
}

Payload Placed(const georama::PartPlace &place) {
    return std::vector<Field>{
        {.name = "town",     .value = TownId(place.town)             },
        {.name = "part",     .value = std::int64_t{place.part}       },
        {.name = "x",        .value = static_cast<double>(place.x)   },
        {.name = "z",        .value = static_cast<double>(place.z)   },
        {.name = "rotation", .value = std::int64_t{place.rotation}   },
        {.name = "placed",   .value = std::int64_t{place.placed}     },
        {.name = "stock",    .value = std::int64_t{place.stock}      },
        {.name = "moved",    .value = place.moved                    },
    };
}

// From the game's own code (a hit, the clock, a quest's step), which mustn't unwind for a script's sake: an event whose payload can't be
// built (out of memory) is lost, and said.
template <class Build>
void Guarded(Event event, Build build) {
    try {
        build();
    } catch (const std::exception &error) {
        std::println(stderr, "luau: {} lost: {}", Events()[static_cast<std::size_t>(event)].name, error.what());
    }
}

} // namespace

void Bridge(Host &host, Event event, bool listened) {
    switch (event) {
        case Event::EnemyDefeated:
            Toggle(combat::MonsterKilledHook(), host, event, listened, Kill);
            break;
        case Event::EnemySpawned:
            Toggle(enemies::EnemySpawnHook(), host, event, listened, Spawn);
            break;
        case Event::ItemPickedUp:
            Toggle(item::ItemPickupHook(), host, event, listened, Pickup);
            break;
        case Event::ChestOpened:
            Toggle(item::ItemPickupHook(), host, event, listened, Chest);
            break;
        case Event::ItemUsed:
            Toggle(item::ItemUseHook(), host, event, listened, Use);
            break;
        case Event::NpcTalk:
            Toggle(dialog::TalkHook(), host, event, listened, Talk);
            break;
        case Event::TownEventStarted:
            Toggle(town::EventStartHook(), host, event, listened, TownEvent);
            break;
        case Event::DungeonGenerated:
            Toggle(dungeon::FloorGeneratedHook(), host, event, listened, Floor);
            break;
        case Event::FishingCaught:
            Toggle(fishing::CatchHook(), host, event, listened, Caught);
            break;
        case Event::FishingLost:
            Toggle(fishing::LostHook(), host, event, listened, Lost);
            break;
        case Event::SceneLeft:
            Toggle(world::MapJumpHook(), host, event, listened, Left);
            break;
        case Event::PiecePlaced:
            Toggle(georama::PlaceHook(), host, event, listened, Placed);
            break;
        // The runtime's own, which the host posts itself, and those the game posts where it does them (the Post functions below).
        case Event::RuntimeStarted:
        case Event::RuntimeStopping:
        case Event::SceneEntered:
        case Event::FloorEntered:
        case Event::DayPassed:
        case Event::PeriodChanged:
        case Event::SaveLoaded:
        case Event::NewGame:
        case Event::QuestStageChanged:
        case Event::QuestStarted:
        case Event::EnemyHit:
        case Event::PartyActiveChanged:
        case Event::UiChoiceMade:
        case Event::SaveWritten:
        case Event::PartyJoined:
        case Event::PartObtained:
        case Event::FloorReached:
        case Event::KnockedOut:
        case Event::InteriorEntered:
        case Event::InteriorLeft:
        case Event::PlayerRevived:
        case Event::WeaponBroken:
        case Event::StoryFlagChanged:
        case Event::StoryValueChanged:
        case Event::MapFlagChanged:
        case Event::ItemGiven:
        case Event::ItemRemoved:
        case Event::ShopClosed:
        case Event::ThirstChanged:
        case Event::DungeonDefeated:
        case Event::DungeonEventEnded:
        case Event::WeaponUpgraded:
        case Event::WeaponSynthesized:
        case Event::TownEventEnded:
        case Event::BackFloor:
        case Event::SceneWillEnter:
        case Event::FloorCleared:
        case Event::PartCompleted:
        case Event::FishExchanged:
        case Event::AbsGained:
        case Event::ShopSold:
        case Event::WeaponEquipped:
        case Event::LocationChanged:
        case Event::MoneyChanged:
        case Event::PieceRemoved:
        case Event::ElementChanged:
        case Event::AtlaCollected:
        case Event::PlayerHit:
        case Event::RequestChanged:
        case Event::ShopPurchased:
        case Event::WeaponBuiltUp:
        case Event::DoorOpened:
        case Event::DoorLocked:
        case Event::EnemyDowned:
        case Event::EnemyStaggered:
        case Event::EnemyRecovered:
        case Event::Count:
            break;
    }
}

void PostSceneEntered(int map, int dungeon) {
    Guarded(Event::SceneEntered, [&] {
        Post(Event::SceneEntered, {
                                      {.name = "map",     .value = std::int64_t{map}                             },
                                      {.name = "context", .value = std::string(dungeon >= 0 ? "dungeon" : "town")},
                                      {.name = "town",    .value = TownId(dungeon >= 0 ? -1 : map)               },
                                      {.name = "dungeon", .value = DungeonId(dungeon)                            },
        });
    });
}

void PostFloorEntered(int dungeon, int floor) {
    Guarded(Event::FloorEntered, [&] {
        Post(Event::FloorEntered, {
                                      {.name = "dungeon", .value = DungeonId(dungeon) },
                                      {.name = "floor",   .value = std::int64_t{floor}},
        });
    });
}

void PostPeriodChanged(int map, int previous, int period) {
    // As the game numbers them (ED_TIME_*): day, evening, night, morning.
    static constexpr std::array<std::string_view, 4> kPeriods = {"day", "evening", "night", "morning"};
    const auto word = [](int period) { return std::string(period >= 0 && period < 4 ? kPeriods[static_cast<std::size_t>(period)] : "none"); };
    Guarded(Event::PeriodChanged, [&] {
        Post(Event::PeriodChanged, {
                                       {.name = "map",      .value = std::int64_t{map}},
                                       {.name = "town",     .value = TownId(map)      },
                                       {.name = "previous", .value = word(previous)   },
                                       {.name = "period",   .value = word(period)     },
        });
    });
}

void PostSaveWritten(int slot, bool autosave, int character) {
    Guarded(Event::SaveWritten, [&] {
        Post(Event::SaveWritten, {
                                     {.name = "slot",      .value = std::int64_t{slot}     },
                                     {.name = "autosave",  .value = autosave               },
                                     {.name = "character", .value = std::int64_t{character}},
        });
    });
}

void PostPartyJoined(int character, int party_size) {
    Guarded(Event::PartyJoined, [&] {
        Post(Event::PartyJoined, {
                                     {.name = "character",  .value = Word(kCharacters, character)},
                                     {.name = "party_size", .value = std::int64_t{party_size}},
        });
    });
}

void PostPartObtained(int town, int part, int stock) {
    const std::string_view town_id = world::TownId(town);
    Guarded(Event::PartObtained, [&] {
        Post(Event::PartObtained, {
                                      // Any of the six Georamas, Dark Heaven Castle's too (the Gallery of Time's Atla).
                                      {.name = "town",  .value = town_id.empty() ? std::string("none") : std::string(town_id)},
                                      {.name = "part",  .value = std::int64_t{part}  },
                                      {.name = "stock", .value = std::int64_t{stock} },
        });
    });
}

void PostFloorReached(int dungeon, int floor) {
    Guarded(Event::FloorReached, [&] {
        Post(Event::FloorReached, {
                                      {.name = "dungeon", .value = DungeonId(dungeon) },
                                      {.name = "floor",   .value = std::int64_t{floor}},
        });
    });
}

void PostKnockedOut(int character, int dungeon, int floor) {
    Guarded(Event::KnockedOut, [&] {
        Post(Event::KnockedOut, {
                                    {.name = "character", .value = Word(kCharacters, character)},
                                    {.name = "dungeon",   .value = DungeonId(dungeon)          },
                                    {.name = "floor",     .value = std::int64_t{floor}         },
        });
    });
}

void PostInteriorEntered(int town, std::string_view interior, int entrance) {
    Guarded(Event::InteriorEntered, [&] {
        Post(Event::InteriorEntered, {
                                         {.name = "town",     .value = TownId(town)            },
                                         {.name = "interior", .value = std::string(interior)   },
                                         {.name = "entrance", .value = std::int64_t{entrance}  },
        });
    });
}

void PostInteriorLeft(int town, std::string_view interior, bool map_jump) {
    Guarded(Event::InteriorLeft, [&] {
        Post(Event::InteriorLeft, {
                                      {.name = "town",     .value = TownId(town)                                    },
                                      {.name = "interior", .value = std::string(interior)                           },
                                      {.name = "reason",   .value = std::string(map_jump ? "map_jump" : "outside")  },
        });
    });
}

void PostPlayerRevived(int character, int item, bool quick_slot) {
    Guarded(Event::PlayerRevived, [&] {
        Post(Event::PlayerRevived, {
                                       {.name = "character", .value = Word(kCharacters, character)                     },
                                       {.name = "item",      .value = ItemId(item)                                     },
                                       {.name = "source",    .value = std::string(quick_slot ? "quick_slot" : "menu")  },
        });
    });
}

void PostWeaponBroken(int weapon, int character, std::string_view cause) {
    Guarded(Event::WeaponBroken, [&] {
        Post(Event::WeaponBroken, {
                                      {.name = "weapon",    .value = ItemId(weapon)               },
                                      {.name = "character", .value = Word(kCharacters, character) },
                                      {.name = "cause",     .value = std::string(cause)           },
        });
    });
}

void PostStoryFlagChanged(int id, bool previous, bool value) {
    Guarded(Event::StoryFlagChanged, [&] {
        Post(Event::StoryFlagChanged, {
                                          {.name = "id",       .value = std::int64_t{id}},
                                          {.name = "previous", .value = previous        },
                                          {.name = "value",    .value = value           },
        });
    });
}

void PostStoryValueChanged(int id, int previous, int value) {
    Guarded(Event::StoryValueChanged, [&] {
        Post(Event::StoryValueChanged, {
                                           {.name = "slot",     .value = std::int64_t{id}      },
                                           {.name = "previous", .value = std::int64_t{previous}},
                                           {.name = "value",    .value = std::int64_t{value}   },
        });
    });
}

void PostMapFlagChanged(int map, int id, bool previous, bool value) {
    Guarded(Event::MapFlagChanged, [&] {
        Post(Event::MapFlagChanged, {
                                        {.name = "map_id",   .value = std::int64_t{map}},
                                        {.name = "flag_id",  .value = std::int64_t{id} },
                                        {.name = "previous", .value = previous         },
                                        {.name = "value",    .value = value            },
        });
    });
}

namespace {
// Inside a script's items.give or items.remove (ItemCallScope): the game's give and take it calls don't post, the call does, once.
int g_item_call = 0;
} // namespace

ItemCallScope::ItemCallScope() {
    g_item_call++;
}

ItemCallScope::~ItemCallScope() {
    g_item_call--;
}

bool InItemCall() {
    return g_item_call > 0;
}

void PostItemGiven(int item, int count, std::string_view source) {
    Guarded(Event::ItemGiven, [&] {
        Post(Event::ItemGiven, {
                                   {.name = "item",   .value = ItemId(item)       },
                                   {.name = "count",  .value = std::int64_t{count}},
                                   {.name = "source", .value = std::string(source)},
        });
    });
}

void PostItemRemoved(int item, int count, std::string_view source) {
    Guarded(Event::ItemRemoved, [&] {
        Post(Event::ItemRemoved, {
                                     {.name = "item",   .value = ItemId(item)       },
                                     {.name = "count",  .value = std::int64_t{count}},
                                     {.name = "source", .value = std::string(source)},
        });
    });
}

void PostShopClosed(std::string_view shop, std::string_view keeper) {
    Guarded(Event::ShopClosed, [&] {
        Post(Event::ShopClosed, {
                                    {.name = "shop",   .value = std::string(shop)                                    },
                                    {.name = "keeper", .value = keeper.empty() ? std::string("none") : std::string(keeper)},
        });
    });
}

void PostShopSold(std::string_view shop, std::string_view keeper, int item, int price, bool deal) {
    Guarded(Event::ShopSold, [&] {
        Post(Event::ShopSold, {
                                  {.name = "shop",   .value = std::string(shop)                                         },
                                  {.name = "keeper", .value = keeper.empty() ? std::string("none") : std::string(keeper)},
                                  {.name = "item",   .value = ItemId(item)                                              },
                                  {.name = "price",  .value = std::int64_t{price}                                       },
                                  {.name = "how",    .value = std::string(deal ? "deal" : "single")                     },
        });
    });
}

void PostWeaponEquipped(int character, int weapon, int previous, int slot, EquipSource source) {
    const auto word = [source] {
        switch (source) {
            case EquipSource::Menu: return "menu";
            case EquipSource::Default: return "default";
            case EquipSource::Broken: return "broken";
            case EquipSource::Lost: return "lost";
        }
        return "menu";
    };
    Guarded(Event::WeaponEquipped, [&] {
        Post(Event::WeaponEquipped, {
                                        {.name = "character", .value = Word(kCharacters, character)},
                                        {.name = "weapon",    .value = ItemId(weapon)              },
                                        {.name = "previous",  .value = ItemId(previous)            },
                                        {.name = "slot",      .value = std::int64_t{slot}          },
                                        {.name = "source",    .value = std::string(word())         },
        });
    });
}

namespace {

// Where the party is, for game.world.location_changed. Kept whether or not a script listens, so the first post after a script
// subscribes still says where the party came from.
struct Location {
    std::string context; // "town", "interior", "dungeon"; empty before the first place.
    int         map = -1;
    int         town = -1;
    int         dungeon = -1;
    std::string interior;
    int         floor = 0;
    bool        back = false;

    bool operator==(const Location &) const = default;
};

Location g_location;

void MoveTo(const Location &next) {
    if (next == g_location) {
        return;
    }
    const Location was = std::exchange(g_location, next);
    if (!Listens(Event::LocationChanged)) {
        return;
    }
    const auto fields = [](const Location &at, std::string_view prefix) {
        const auto name = [prefix](std::string_view field) { return std::string(prefix) + std::string(field); };
        return std::vector<Field>{
            {.name = name("context"),  .value = at.context.empty() ? std::string("none") : at.context                      },
            {.name = name("map"),      .value = std::int64_t{at.map}                                                       },
            {.name = name("town"),     .value = TownId(at.town)                                                             },
            {.name = name("dungeon"),  .value = DungeonId(at.dungeon)                                                       },
            {.name = name("interior"), .value = at.interior.empty() ? std::string("none") : at.interior                     },
            {.name = name("floor"),    .value = std::int64_t{at.floor}                                                     },
            {.name = name("side"),     .value = std::string(at.context != "dungeon" ? "none" : at.back ? "back" : "front")},
        };
    };
    Guarded(Event::LocationChanged, [&] {
        std::vector<Field> payload = fields(next, "");
        std::ranges::move(fields(was, "previous_"), std::back_inserter(payload));
        Post(Event::LocationChanged, std::move(payload));
    });
}

} // namespace

void LocationTown(int map) {
    MoveTo({.context = "town", .map = map, .town = map});
}

void LocationInterior(int map, std::string_view interior) {
    if (interior.empty()) {
        LocationTown(map);
        return;
    }
    MoveTo({.context = "interior", .map = map, .town = map, .interior = std::string(interior)});
}

void LocationFloor(int map, int dungeon, int floor) {
    MoveTo({.context = "dungeon", .map = map, .dungeon = dungeon, .floor = floor});
}

void LocationSide(bool back) {
    if (g_location.context != "dungeon") {
        return;
    }
    Location next = g_location;
    next.back = back;
    MoveTo(next);
}

void ForgetLocation() {
    g_location = {};
}

void PostMoneyChanged(int previous, int money, std::string_view source) {
    Guarded(Event::MoneyChanged, [&] {
        Post(Event::MoneyChanged, {
                                      {.name = "previous", .value = std::int64_t{previous}        },
                                      {.name = "money",    .value = std::int64_t{money}           },
                                      {.name = "change",   .value = std::int64_t{money - previous}},
                                      {.name = "source",   .value = std::string(source)           },
        });
    });
}

namespace {

// A Georama's town as world::TownId names them (Dark Heaven Castle's too), "none" past them.
std::string GeoramaTown(int town) {
    const std::string_view id = world::TownId(town);
    return id.empty() ? std::string("none") : std::string(id);
}

} // namespace

void PostPieceRemoved(int town, int part, double x, double z, int rotation, bool moved) {
    Guarded(Event::PieceRemoved, [&] {
        Post(Event::PieceRemoved, {
                                      {.name = "town",     .value = GeoramaTown(town)     },
                                      {.name = "part",     .value = std::int64_t{part}    },
                                      {.name = "x",        .value = x                     },
                                      {.name = "z",        .value = z                     },
                                      {.name = "rotation", .value = std::int64_t{rotation}},
                                      {.name = "moved",    .value = moved                 },
        });
    });
}

void PostElementChanged(int town, int part, int slot, int element, bool enabled) {
    Guarded(Event::ElementChanged, [&] {
        Post(Event::ElementChanged, {
                                        {.name = "town",    .value = GeoramaTown(town)    },
                                        {.name = "part",    .value = std::int64_t{part}   },
                                        {.name = "slot",    .value = std::int64_t{slot}   },
                                        {.name = "element", .value = std::int64_t{element}},
                                        {.name = "enabled", .value = enabled              },
        });
    });
}

void PostAtlaCollected(int georama, int floor, int atla) {
    constexpr int kFirstElement = 0x28;
    const bool    element = atla >= kFirstElement;
    Guarded(Event::AtlaCollected, [&] {
        Post(Event::AtlaCollected, {
                                       {.name = "town",    .value = GeoramaTown(georama)                                    },
                                       {.name = "dungeon", .value = DungeonId(georama)                                      },
                                       {.name = "floor",   .value = std::int64_t{floor}                                     },
                                       {.name = "kind",    .value = std::string(element ? "element" : "part")              },
                                       {.name = "part",    .value = std::int64_t{element ? -1 : atla}                       },
                                       {.name = "element", .value = std::int64_t{element ? atla - kFirstElement : -1}       },
        });
    });
}

namespace {

// What a hit's description adds to its event (combat/hits.hpp): its move ("none" undescribed), step, action (-1 none), point ("none"),
// poise and stamina damage.
void AddHit(std::vector<Field> &fields, const combat::hits::Hit *hit) {
    const combat::hits::Hit none;
    const combat::hits::Hit &h = hit != nullptr ? *hit : none;
    const std::string_view move = combat::hits::MoveName(h.move);
    fields.push_back({.name = "move", .value = std::string(move.empty() ? "none" : move)});
    fields.push_back({.name = "step", .value = std::int64_t{h.step}});
    fields.push_back({.name = "action", .value = std::int64_t{h.action}});
    fields.push_back({.name = "point", .value = h.point.empty() ? std::string("none") : h.point});
    fields.push_back({.name = "poise", .value = static_cast<double>(h.poise)});
    fields.push_back({.name = "stamina", .value = static_cast<double>(h.stamina)});
}

} // namespace

void PostPlayerHit(int character, int slot, int species, int source, int kind, int guard, int timing, int damage, int hp, const combat::hits::Hit *hit) {
    constexpr std::array<std::string_view, 3> kSources = {"blow", "shot", "other"};
    // The hit record's kinds 2 to 4, as vanilla:combat.player_damage names them.
    constexpr std::array<std::string_view, 3> kKinds = {"knockdown", "flinch", "brief"};
    constexpr std::array<std::string_view, 3> kGuards = {"open", "guarded", "broken"};
    constexpr std::array<std::string_view, 3> kTimings = {"none", "held", "perfect"};
    Guarded(Event::PlayerHit, [&] {
        std::vector<Field> fields = {
                                   {.name = "character", .value = Word(kCharacters, character)                                       },
                                   {.name = "slot",      .value = std::int64_t{slot}                                                 },
                                   {.name = "species",   .value = SpeciesId(species)                                                 },
                                   {.name = "source",    .value = std::string(source >= 0 && source < 3 ? kSources[static_cast<std::size_t>(source)] : "other")},
                                   {.name = "hit_kind",  .value = std::string(kind >= 2 && kind <= 4 ? kKinds[static_cast<std::size_t>(kind - 2)] : "knockdown")},
                                   {.name = "guard",     .value = std::string(guard >= 0 && guard < 3 ? kGuards[static_cast<std::size_t>(guard)] : "open")},
                                   {.name = "guard_timing", .value = std::string(timing >= 0 && timing < 3 ? kTimings[static_cast<std::size_t>(timing)] : "none")},
                                   {.name = "damage",    .value = std::int64_t{damage}                                               },
                                   {.name = "hp",        .value = std::int64_t{hp}                                                   },
        };
        AddHit(fields, hit);
        Post(Event::PlayerHit, fields);
    });
}

void PostShopPurchased(std::string_view shop, std::string_view keeper, int item, int price, bool deal) {
    Guarded(Event::ShopPurchased, [&] {
        Post(Event::ShopPurchased, {
                                       {.name = "shop",   .value = std::string(shop)                                         },
                                       {.name = "keeper", .value = keeper.empty() ? std::string("none") : std::string(keeper)},
                                       {.name = "item",   .value = ItemId(item)                                              },
                                       {.name = "price",  .value = std::int64_t{price}                                       },
                                       {.name = "how",    .value = std::string(deal ? "deal" : "single")                     },
        });
    });
}

void PostWeaponBuiltUp(int weapon, int previous, int previous_level, int character, int slot) {
    Guarded(Event::WeaponBuiltUp, [&] {
        Post(Event::WeaponBuiltUp, {
                                       {.name = "weapon",         .value = ItemId(weapon)              },
                                       {.name = "previous",       .value = ItemId(previous)            },
                                       {.name = "previous_level", .value = std::int64_t{previous_level}},
                                       {.name = "character",      .value = Word(kCharacters, character)},
                                       {.name = "slot",           .value = std::int64_t{slot}          },
        });
    });
}

void PostRequestChanged(int town, int part, bool met) {
    Guarded(Event::RequestChanged, [&] {
        Post(Event::RequestChanged, {
                                        {.name = "town", .value = GeoramaTown(town)},
                                        {.name = "part", .value = std::int64_t{part}},
                                        {.name = "met",  .value = met               },
        });
    });
}

void PostThirstChanged(int character, double water, double max_water, bool empty) {
    Guarded(Event::ThirstChanged, [&] {
        Post(Event::ThirstChanged, {
                                       {.name = "character", .value = Word(kCharacters, character)      },
                                       {.name = "water",     .value = water                             },
                                       {.name = "max_water", .value = max_water                         },
                                       {.name = "state",     .value = std::string(empty ? "empty" : "low")},
        });
    });
}

void PostDungeonDefeated(int dungeon, int floor, int money, int money_left) {
    Guarded(Event::DungeonDefeated, [&] {
        Post(Event::DungeonDefeated, {
                                         {.name = "dungeon",    .value = DungeonId(dungeon)      },
                                         {.name = "floor",      .value = std::int64_t{floor}     },
                                         {.name = "money",      .value = std::int64_t{money}     },
                                         {.name = "money_left", .value = std::int64_t{money_left}},
        });
    });
}

void PostDungeonEventEnded(int program, int dungeon, int floor) {
    Guarded(Event::DungeonEventEnded, [&] {
        Post(Event::DungeonEventEnded, {
                                           {.name = "program", .value = std::int64_t{program}},
                                           {.name = "dungeon", .value = DungeonId(dungeon)   },
                                           {.name = "floor",   .value = std::int64_t{floor}  },
        });
    });
}

void PostWeaponUpgraded(int weapon, int character, int previous_level, int level, bool powder) {
    Guarded(Event::WeaponUpgraded, [&] {
        Post(Event::WeaponUpgraded, {
                                        {.name = "weapon",         .value = ItemId(weapon)                         },
                                        {.name = "character",      .value = Word(kCharacters, character)           },
                                        {.name = "previous_level", .value = std::int64_t{previous_level}           },
                                        {.name = "level",          .value = std::int64_t{level}                    },
                                        {.name = "how",            .value = std::string(powder ? "powder" : "menu")},
        });
    });
}

void PostWeaponSynthesized(int weapon, int character, int level) {
    Guarded(Event::WeaponSynthesized, [&] {
        Post(Event::WeaponSynthesized, {
                                           {.name = "weapon",    .value = ItemId(weapon)              },
                                           {.name = "character", .value = Word(kCharacters, character)},
                                           {.name = "level",     .value = std::int64_t{level}         },
        });
    });
}

void PostTownEventEnded(int map, std::string_view interior, int program, int result) {
    // ED_EVENT_RETURN_*: what the program led to; the rest (1 to 3) back to walking.
    const auto word = [](int value) -> std::string {
        switch (value) {
            case 4: return "interior";
            case 5: return "dungeon";
            case 6: return "continue";
            case 7: return "outside";
            case 8: return "map_jump";
            case 9: return "talk";
            case 10: return "exit";
            case 11: return "fishing";
            default: return "walk";
        }
    };
    Guarded(Event::TownEventEnded, [&] {
        Post(Event::TownEventEnded, {
                                        {.name = "map",      .value = std::int64_t{map}                                        },
                                        {.name = "town",     .value = TownId(map)                                              },
                                        {.name = "interior", .value = interior.empty() ? std::string("none") : std::string(interior)},
                                        {.name = "program",  .value = std::int64_t{program}                                    },
                                        {.name = "result",   .value = word(result)                                             },
        });
    });
}

void PostBackFloor(int dungeon, int floor, bool entered) {
    Guarded(Event::BackFloor, [&] {
        Post(Event::BackFloor, {
                                   {.name = "dungeon", .value = DungeonId(dungeon) },
                                   {.name = "floor",   .value = std::int64_t{floor}},
                                   {.name = "entered", .value = entered            },
        });
    });
}

void PostDoorOpened(int dungeon, int floor, std::string_view door, int key) {
    Guarded(Event::DoorOpened, [&] {
        Post(Event::DoorOpened, {
                                    {.name = "dungeon", .value = DungeonId(dungeon) },
                                    {.name = "floor",   .value = std::int64_t{floor}},
                                    {.name = "door",    .value = std::string(door)  },
                                    {.name = "key",     .value = ItemId(key)        },
        });
    });
}

void PostDoorLocked(int dungeon, int floor, std::string_view door, int item) {
    Guarded(Event::DoorLocked, [&] {
        Post(Event::DoorLocked, {
                                    {.name = "dungeon", .value = DungeonId(dungeon)                                     },
                                    {.name = "floor",   .value = std::int64_t{floor}                                    },
                                    {.name = "door",    .value = std::string(door)                                      },
                                    {.name = "item",    .value = item >= 0 ? ItemId(item) : std::string("none")         },
        });
    });
}

void PostEnemyState(int handle, int slot, int species, std::string_view state, std::string_view reaction) {
    const Event event = state == "downed" ? Event::EnemyDowned : Event::EnemyStaggered;
    Guarded(event, [&] {
        Post(event, {
                                   {.name = "enemy",    .value = std::int64_t{handle}  },
                                   {.name = "slot",     .value = std::int64_t{slot}    },
                                   {.name = "species",  .value = SpeciesId(species)    },
                                   {.name = "reaction", .value = std::string(reaction) },
        });
    });
}

void PostEnemyRecovered(int handle, int slot, int species, std::string_view state, std::string_view reaction, std::string_view how) {
    Guarded(Event::EnemyRecovered, [&] {
        Post(Event::EnemyRecovered, {
                                       {.name = "enemy",    .value = std::int64_t{handle}  },
                                       {.name = "slot",     .value = std::int64_t{slot}    },
                                       {.name = "species",  .value = SpeciesId(species)    },
                                       {.name = "state",    .value = std::string(state)    },
                                       {.name = "reaction", .value = std::string(reaction) },
                                       {.name = "how",      .value = std::string(how)      },
        });
    });
}

void PostSceneWillEnter(int map, int mode) {
    // GameMode's numbers (main.hpp): the ones the game enters.
    const auto word = [](int value) -> std::string {
        switch (value) {
            case 0: return "title";
            case 1: return "movie";
            case 2: return "town";
            case 3: return "dungeon";
            case 5: return "opening";
            case 7: return "developer_menu";
            case 9: return "loader";
            case 10: return "memory_check";
            case 11: return "trial_end";
            case 13: return "save";
            case 14: return "language";
            default: return "other";
        }
    };
    Guarded(Event::SceneWillEnter, [&] {
        Post(Event::SceneWillEnter, {
                                        {.name = "map",  .value = std::int64_t{map}},
                                        {.name = "mode", .value = word(mode)        },
        });
    });
}

void PostFloorCleared(int dungeon, int floor, int program) {
    Guarded(Event::FloorCleared, [&] {
        Post(Event::FloorCleared, {
                                      {.name = "dungeon", .value = DungeonId(dungeon)   },
                                      {.name = "floor",   .value = std::int64_t{floor}  },
                                      {.name = "program", .value = std::int64_t{program}},
        });
    });
}

void PostPartCompleted(int town, int part) {
    const std::string_view town_id = world::TownId(town);
    Guarded(Event::PartCompleted, [&] {
        Post(Event::PartCompleted, {
                                       {.name = "town", .value = town_id.empty() ? std::string("none") : std::string(town_id)},
                                       {.name = "part", .value = std::int64_t{part}                                        },
        });
    });
}

void PostFishExchanged(int item, int points, int left) {
    Guarded(Event::FishExchanged, [&] {
        Post(Event::FishExchanged, {
                                       {.name = "item",   .value = ItemId(item)        },
                                       {.name = "points", .value = std::int64_t{points}},
                                       {.name = "left",   .value = std::int64_t{left}  },
        });
    });
}

void PostAbsGained(int weapon, int character, int previous_abs, int abs, int abs_max, bool trap_circle) {
    Guarded(Event::AbsGained, [&] {
        Post(Event::AbsGained, {
                                   {.name = "weapon",       .value = ItemId(weapon)                  },
                                   {.name = "character",    .value = Word(kCharacters, character)    },
                                   {.name = "previous_abs", .value = std::int64_t{previous_abs}      },
                                   {.name = "abs",          .value = std::int64_t{abs}               },
                                   {.name = "abs_max",      .value = std::int64_t{abs_max}           },
                                   {.name = "added",        .value = std::int64_t{abs - previous_abs}},
                                   {.name = "source",       .value = std::string(trap_circle ? "trap_circle" : "kill")},
        });
    });
}

void PostDayPassed(int day) {
    Guarded(Event::DayPassed, [&] {
        Post(Event::DayPassed, {
                                   {.name = "day", .value = std::int64_t{day}},
        });
    });
}

void PostSaveLoaded(int slot, bool autosave, int character) {
    Guarded(Event::SaveLoaded, [&] {
        Post(Event::SaveLoaded, {
                                    {.name = "slot",      .value = std::int64_t{slot}     },
                                    {.name = "autosave",  .value = autosave               },
                                    {.name = "character", .value = std::int64_t{character}},
        });
    });
}

void PostNewGame() {
    Guarded(Event::NewGame, [&] {
        Post(Event::NewGame, {});
    });
}

void PostQuestStage(std::string_view quest, std::string_view stage, std::string_view previous, std::string_view first) {
    Guarded(Event::QuestStageChanged, [&] {
        if (stage == previous) {
            return; // set to the stage it was at: no change
        }
        const std::vector<Field> fields{
            {.name = "id",       .value = std::string(quest)   },
            {.name = "stage",    .value = std::string(stage)   },
            {.name = "previous", .value = std::string(previous)},
        };
        Post(Event::QuestStageChanged, fields);
        if (previous == first) {
            Post(Event::QuestStarted, fields);
        }
    });
}

void PostEnemyHit(int slot, int species, int character, int weapon, int element, int damage, int hp, int max_hp, bool critical,
                  const combat::hits::Hit *hit) {
    Guarded(Event::EnemyHit, [&] {
        std::vector<Field> fields = {
                                  {.name = "enemy", .value = EnemyHandle(slot)},
                                  {.name = "slot", .value = std::int64_t{slot}},
                                  {.name = "species", .value = SpeciesId(species)},
                                  {.name = "character", .value = Character(character)},
                                  {.name = "weapon", .value = ItemId(weapon)},
                                  {.name = "element", .value = Word(item::kWeaponElements, element)},
                                  {.name = "damage", .value = std::int64_t{damage}},
                                  {.name = "hp", .value = std::int64_t{std::max(hp, 0)}},
                                  {.name = "max_hp", .value = std::int64_t{max_hp}},
                                  {.name = "critical", .value = critical},
        };
        AddHit(fields, hit);
        Post(Event::EnemyHit, fields);
    });
}

void PostActiveChanged(int previous, int active, std::string_view source, std::string_view pack) {
    Guarded(Event::PartyActiveChanged, [&] {
        Post(Event::PartyActiveChanged, {
                                            {.name = "previous", .value = Character(previous)                      },
                                            {.name = "active",   .value = Character(active)                        },
                                            {.name = "source",   .value = std::string(source)                      },
                                            {.name = "pack",     .value = std::string(pack.empty() ? "none" : pack)},
        });
    });
}

void PostChoiceMade(std::string_view id, int choice, bool cancelled, std::string_view pack) {
    Guarded(Event::UiChoiceMade, [&] {
        Post(Event::UiChoiceMade, {
                                      {.name = "id", .value = std::string(id)},
                                      {.name = "choice", .value = std::int64_t{choice}},
                                      {.name = "cancelled", .value = cancelled},
                                      {.name = "pack", .value = std::string(pack)},
        });
    });
}

} // namespace dc::script
