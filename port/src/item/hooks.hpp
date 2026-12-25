#pragma once

#include <functional>

#include "hooks/hooks.hpp"

/**
 * The item framework's hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::item {

/**
 * Where an item picked up comes from.
 */
enum class PickupSource {
    Floor,   /**< Lying on a dungeon floor (a monster's drop). */
    Stolen,  /**< Stolen from a monster by a weapon with Steal. */
    Chest,   /**< A dungeon's treasure box. */
    TownBox, /**< A town's item box. */
};

/**
 * vanilla:item.pickup: an item about to come into the bag from the world (an item on a dungeon floor, an item stolen from a monster,
 * a dungeon's treasure box, a town's item box), after the game's room check. Before handlers may cancel it (the item stays where it
 * is) or change the item; after handlers hear it once it's in the bag.
 */
struct ItemPickup {
    PickupSource source = PickupSource::Floor;
    /** The item: what before handlers change (an item that fits; see ItemPickupGoesAhead). */
    int item = -1;
    /** How many: 1, but a town box's own count. */
    int count = 1;
    /** The dungeon, numbered as selectMapNo numbers them; -1 in a town. */
    int dungeon = -1;
    /** The floor, counted from 1; 0 in a town. */
    int floor = 0;
    /** On the back floor; otherwise the floor itself. The declaration's side: front or back. */
    bool back = false;
    /** A large box (a weapon's); otherwise small, and small for what isn't a box. The declaration's size: small or large. */
    bool large = false;
    /** Who picks it up: 0 Toan to 5 Osmond. */
    int character = 0;
    /** The steal's roll, 0 to 99 (under 10 steals); -1 for the rest. */
    int roll = -1;
    /** The attachment value the game rolled, 1 to 3, as after handlers hear it; -1 before, and for an item that rolls none. */
    int  volume = -1;
    bool cancelled = false;
};

hooks::Event<ItemPickup> &ItemPickupHook();

/**
 * Whether an item can be neither cancelled nor changed when it's picked up: a key or a story item (DungeonKey, KeyItem, QuestItem;
 * a copy's handle as its item).
 */
bool IsProtectedPickup(int item);

/**
 * Runs the before handlers on a pickup and checks what they leave: only the item and the cancel come back. A protected item
 * (IsProtectedPickup) goes ahead as the game's. A changed item is kept only if a pack has it (not a save's placeholder), it isn't
 * itself a key or a story item, a box's is of the box's kind (a weapon in a large box, anything else in a small one), the Map or the
 * Magical Crystal only comes from a small box, a town box of several gives no weapon, and fits says there's room for it; otherwise
 * the game's item stays. True when the pickup goes ahead, with pickup.item
 * the item; otherwise the cancelled handlers have heard it.
 */
bool ItemPickupGoesAhead(ItemPickup &pickup, const std::function<bool(int item)> &fits);

/**
 * Tells the after handlers of an item that has come into the bag.
 */
void ItemWasPickedUp(const ItemPickup &pickup);

/**
 * Whether the bag has room for an item as the game checks it: CheckItemGet for an item or an attachment, CheckWeaponRot (fewer than
 * 10 in its owner's row) for a weapon.
 */
bool PickupFits(int item);

/**
 * The game's side of the hook for an item lying on a dungeon floor or in a box: with no handler, true at once. Otherwise runs the
 * before handlers on it (on the dungeon, floor and character in play) and leaves item as they leave it; false when they cancel it.
 * large: a large box.
 */
bool DungeonPickupGoesAhead(PickupSource source, int &item, bool large = false);

/**
 * Tells the after handlers of an item from a dungeon floor or a box that has come into the bag, with the attachment value the game rolled (0 or less
 * for none).
 */
void DungeonItemPickedUp(PickupSource source, int item, int volume, bool large = false);

/**
 * The game's side of the hook for a steal (CMonstorUnit::CheckDmg), after its roll: stolen only with a roll under 10 and room for
 * the item (CheckItemGet), as the game checks, and then as handlers leave it (no handler: at once). True when it's stolen, with item
 * as they leave it. slot: the CStealItem slot it will fly home in (-1 none), where the pickup is kept for its after half.
 */
bool StealGoesAhead(int &item, int roll, int slot);

/**
 * Tells the after handlers of a stolen item that has flown home in slot, with the attachment value the game rolled (0 or less for
 * none): the pickup as its before handlers left it at the hit (its roll, the character then), rebuilt where none was kept.
 */
void StolenItemPickedUp(int slot, int item, int volume);

/**
 * Forgets the steals in flight, as the dungeon frees its stolen items (CStealItem::Initialize).
 */
void ForgetSteals();

/**
 * The game's side of the hook for a town's item box: script_item in the scripts' numbering (the old weapon numbers, 1 to 80), count
 * the box's. With no handler, true at once. Otherwise script_item is left as the handlers leave it, a real item number where they
 * changed it; false when they cancel it.
 */
bool TownBoxGoesAhead(int &script_item, int count);

/**
 * Tells the after handlers of a town box's item that has come into the bag, with the attachment value the game rolled (0 or less for
 * none).
 */
void TownBoxPickedUp(int script_item, int count, int volume);

} // namespace dc::item
