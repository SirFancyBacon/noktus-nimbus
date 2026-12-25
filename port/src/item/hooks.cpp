#include "item/hooks.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <print>
#include <string_view>
#include <utility>

#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "menu_save.hpp"
#include "savedata.hpp"
#include "stealitem.hpp"

namespace dc::item {

namespace {

constexpr int kWeaponRow = 10;  // a character's row of weapons (CheckWeaponRot)
constexpr int kStealUnder = 10; // a steal's roll that steals (CMonstorUnit::CheckDmg)

hooks::Declaration ItemPickupDeclared() {
    return {
        .id = "vanilla:item.pickup",
        .kind = hooks::Kind::Event,
        .input = {{.name = "source", .type = "pickup_source"},
                  {.name = "item", .type = "item"},
                  {.name = "count", .type = "number"},
                  {.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "number"},
                  {.name = "side", .type = "floor_side"},
                  {.name = "size", .type = "box_size"},
                  {.name = "character", .type = "character"},
                  {.name = "roll", .type = "number"},
                  {.name = "volume", .type = "number"}},
        .output = {{.name = "item", .type = "item"}},
        .cancellable = true,
        .summary = "An item about to come into the bag from the world (a dungeon floor, a steal, a treasure box, a town item box), after "
                   "the game's room check. Cancelled, it stays where it is; after handlers hear it once it's in the bag, with its "
                   "attachment value.",
    };
}

hooks::Event<ItemPickup> g_item_pickup(ItemPickupDeclared());

// Why a handler's item can't take the game's place in this pickup; empty when it can.
std::string_view WhyNot(const ItemPickup &pickup, int item, const std::function<bool(int item)> &fits) {
    // A plain item a pack has: not a copy's handle, nor a save's placeholder.
    if (item < 0 || Find(item) == nullptr || IsOrphan(item)) {
        return "no pack has it";
    }
    // A key or a story item comes only where the game gives it: given early, it could break the floor or the story.
    if (IsProtectedPickup(item)) {
        return "a key or a story item";
    }
    // A box gives what its kind holds: a weapon a large box, anything else a small one.
    if (pickup.source == PickupSource::Chest && (KindOf(item) == Kind::Weapon) != pickup.large) {
        return "not of the box's kind";
    }
    // Only a small box sets the Map and the Magical Crystal; anywhere else they'd go into the bag as items.
    if ((item == game::ITEM_MAP || item == game::ITEM_MAGICAL_CRYSTAL) && (pickup.source != PickupSource::Chest || pickup.large)) {
        return "the Map and the Magical Crystal come only from a small box";
    }
    // The room check is for one: several weapons from a town box would overflow their owner's row, and the game would lose them.
    if (pickup.source == PickupSource::TownBox && pickup.count > 1 && KindOf(item) == Kind::Weapon) {
        return "a town box of several gives no weapon";
    }
    if (!fits(item)) {
        return "no room for it";
    }
    return {};
}

// The game's numbers for a pickup in the dungeon in play.
ItemPickup InDungeon(PickupSource source, int item) {
    const game::CDngStatusData *status = game::SaveData->GetDngStatus();
    return {.source = source,
            .item = item,
            .dungeon = game::selectMapNo,
            .floor = status->cur_floor + 1,
            .back = game::NowDngMap == &game::UraDungeonMap,
            .character = status->cur_chara};
}

ItemPickup InTown(int item, int count) {
    // A town box's count below 0 gives one (EdGetItem); the player walks a town as Toan.
    return {.source = PickupSource::TownBox, .item = game::TransWepNo(item), .count = count < 0 ? 1 : count, .character = 0};
}

// Each steal in flight, by CStealItem's slot: its pickup as the before handlers left it, for its after half.
std::array<std::optional<ItemPickup>, game::STEAL_ITEM_MAX> g_steals;

std::optional<ItemPickup> *StealKept(int slot) {
    return slot >= 0 && slot < static_cast<int>(g_steals.size()) ? &g_steals[static_cast<std::size_t>(slot)] : nullptr;
}

} // namespace

hooks::Event<ItemPickup> &ItemPickupHook() {
    return g_item_pickup;
}

bool IsProtectedPickup(int item) {
    const Def *def = Find(Definition(item));
    return def != nullptr && (def->Has<DungeonKey>() || def->Has<KeyItem>() || def->Has<QuestItem>());
}

bool ItemPickupGoesAhead(ItemPickup &pickup, const std::function<bool(int item)> &fits) {
    pickup.cancelled = false;
    pickup.volume = -1;
    ItemPickup told = pickup;
    g_item_pickup.RunBefore(told);
    // Only the outputs come back (the item, and the cancel); a key or a story item stays the game's, as the floor or the story needs it.
    if (IsProtectedPickup(pickup.item)) {
        return true;
    }
    if (told.cancelled) {
        pickup.cancelled = true;
        g_item_pickup.RunCancelled(pickup);
        return false;
    }
    if (told.item != pickup.item) {
        if (const std::string_view why = WhyNot(pickup, told.item, fits); why.empty()) {
            pickup.item = told.item;
        } else {
            std::println("item.pickup: {} can't be picked up in place of {} ({}); the game's stays", told.item, pickup.item, why);
        }
    }
    return true;
}

void ItemWasPickedUp(const ItemPickup &pickup) {
    g_item_pickup.RunAfter(pickup);
}

bool PickupFits(int item) {
    game::CDngStatusData *status = game::SaveData->GetDngStatus();
    if (KindOf(item) == Kind::Weapon) {
        const int row = status->CheckWeaponRot(item);
        return row >= 0 && row < kWeaponRow;
    }
    return status->CheckItemGet(item) == 0;
}

bool DungeonPickupGoesAhead(PickupSource source, int &item, bool large) {
    if (!g_item_pickup.Active()) {
        return true;
    }
    ItemPickup pickup = InDungeon(source, item);
    pickup.large = large;
    if (!ItemPickupGoesAhead(pickup, PickupFits)) {
        return false;
    }
    item = pickup.item;
    return true;
}

void DungeonItemPickedUp(PickupSource source, int item, int volume, bool large) {
    if (!g_item_pickup.Active()) {
        return;
    }
    ItemPickup pickup = InDungeon(source, item);
    pickup.large = large;
    pickup.volume = volume > 0 ? volume : -1;
    g_item_pickup.RunAfter(pickup);
}

bool StealGoesAhead(int &item, int roll, int slot) {
    // The game's order: the roll, then the room, as CheckDmg checked them.
    if (roll >= kStealUnder || static_cast<game::CDngStatusData *>(game::UserStatus)->CheckItemGet(item) != 0) {
        return false;
    }
    std::optional<ItemPickup> *kept = StealKept(slot);
    if (kept != nullptr) {
        kept->reset();
    }
    if (!g_item_pickup.Active()) {
        return true;
    }
    ItemPickup pickup = InDungeon(PickupSource::Stolen, item);
    pickup.roll = roll;
    if (!ItemPickupGoesAhead(pickup, PickupFits)) {
        return false;
    }
    item = pickup.item;
    if (kept != nullptr) {
        *kept = pickup;
    }
    return true;
}

void StolenItemPickedUp(int slot, int item, int volume) {
    std::optional<ItemPickup>      *kept = StealKept(slot);
    const std::optional<ItemPickup> at_hit = kept != nullptr ? std::exchange(*kept, std::nullopt) : std::nullopt;
    if (!g_item_pickup.Active()) {
        return;
    }
    // As the before handlers left it at the hit; rebuilt for a steal made while no handler ran.
    ItemPickup pickup = at_hit && at_hit->item == item ? *at_hit : InDungeon(PickupSource::Stolen, item);
    pickup.volume = volume > 0 ? volume : -1;
    g_item_pickup.RunAfter(pickup);
}

void ForgetSteals() {
    g_steals.fill(std::nullopt);
}

bool TownBoxGoesAhead(int &script_item, int count) {
    if (!g_item_pickup.Active()) {
        return true;
    }
    ItemPickup pickup = InTown(script_item, count);
    const int  game_item = pickup.item;
    // A box of no item, or of none of it, gives nothing (EdGetItem).
    if (game_item < 0 || pickup.count == 0) {
        return true;
    }
    if (!ItemPickupGoesAhead(pickup, PickupFits)) {
        return false;
    }
    // A real item number (81 or more) passes the scripts' numbering unchanged; the game's stays as the script gave it.
    if (pickup.item != game_item) {
        script_item = pickup.item;
    }
    return true;
}

void TownBoxPickedUp(int script_item, int count, int volume) {
    if (!g_item_pickup.Active()) {
        return;
    }
    ItemPickup pickup = InTown(script_item, count);
    if (pickup.item < 0 || pickup.count == 0) {
        return;
    }
    pickup.volume = volume > 0 ? volume : -1;
    g_item_pickup.RunAfter(pickup);
}

} // namespace dc::item
