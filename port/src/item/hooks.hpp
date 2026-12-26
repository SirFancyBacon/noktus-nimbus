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

/**
 * Where an item is used from.
 */
enum class UseSource {
    Menu,      /**< The item menu, on a character (ItemUseFunc). */
    QuickSlot, /**< A dungeon quick slot, eaten or drunk (usedActiveItem). */
};

/**
 * What an amount of a use gives.
 */
enum class UseEffect {
    Heal,     /**< HP healed; Revival Powder's, the HP it revives with. */
    Water,    /**< Water drunk; the Mellow Banana's is taken away (below 0). */
    MaxHp,    /**< Max HP raised (Fruit of Eden). */
    MaxWater, /**< Max water raised (Gourd). */
    Defense,  /**< Defense raised (a character's favourite food). */
    Bag,      /**< Places the bag gains (Pocket). */
};

/**
 * vanilla:item.use_amount: how much one of a use's effects gives, after the game's own amount (and the favourite food's draw)
 * and before it's applied. Handlers may change the amount; the game keeps its sign and a range, then applies its own caps.
 */
struct ItemUseAmount {
    /** The item (a copy's handle as its item). */
    int       item = -1;
    UseSource source = UseSource::Menu;
    UseEffect effect = UseEffect::Heal;
    /** Whom it's used on (the menu) or who uses it (a quick slot): 0 Toan to 5 Osmond. */
    int character = 0;
    /** What the amount adds to, before: HP, water (where a moving gauge is headed, for what's added to it), max HP, max water,
        defense or the bag's places; 0 for Revival Powder. */
    int now = 0;
    /** The game's cap on the result: max HP, max water, the Fruit's limit for the character, 99, 100; -1 for none (Gourd). */
    int most = 0;
    /** The favourite food's draw, 0 to its range less 1; -1 for the rest. */
    int roll = -1;
    /** The amount: what handlers change. */
    int amount = 0;
};

hooks::Point<ItemUseAmount> &ItemUseAmountHook();

/**
 * Runs the handlers on a use's amount and checks what they leave: only the amount comes back. An amount no handler changed stays
 * the game's. A changed gain is never below 0 and stays in range: heal and water 9,999 at most, max HP 999, max water up to 120 in
 * all, defense 99, the bag the places left to 100 in whole rows of 5 (a cap the game's own amount passes is that amount). A rule
 * can make a loss (the Mellow Banana's water, an item patch's) smaller, never larger. Revival Powder revives with 1 HP to max HP.
 * Returns the amount.
 */
int RunItemUseAmount(const ItemUseAmount &use);

/**
 * The game's side of the hook: with no handler, amount at once; otherwise RunItemUseAmount's answer.
 */
int UseAmount(int item, UseSource source, UseEffect effect, int character, int now, int most, int amount, int roll = -1);

} // namespace dc::item
