#pragma once

namespace dc::game {
class CDungeonEventData;
} // namespace dc::game

namespace dc::dungeon {

/**
 * Cross at an event: whether its script should run as Square starts it, asking for an item. True with
 * auto_open_locked_doors (rules.hpp) at a locked room door while the bag holds a key that opens the
 * dungeon's locked doors (item::DungeonKey), which the door's item window is then given without asking
 * (TakeAutoKey).
 */
bool AutoOpenLockedDoor(const game::CDungeonEventData &slot);

/**
 * The key an AutoOpenLockedDoor press set aside, for the item window a script opens: given when the
 * window takes that key and the bag still holds it, and taken out of the bag when the window uses up
 * what it takes (vanish), as choosing it would. Forgets the key either way.
 */
bool TakeAutoKey(const int *usable, bool vanish, int &item);

/**
 * Notes the event a press starts (Square, or Cross with auto_open_locked_doors), for the door events: a locked room door's
 * (its map part one of MAP_PARTS_ROOM_GATE_*), else none.
 */
void NoteEventStarted(const game::CDungeonEventData &slot);

/**
 * The event item window answered with item (-1 for none), as BtMiniItemSelect_Loop gives it, the items it took (usable, ended by -1,
 * where filtered): after a locked room door's press, game.dungeon.door_opened where the item is one of the dungeon's door keys (the
 * DungeonKey trait) and the window took it, else game.dungeon.door_locked. Nothing where no door's press asked. Either way the note
 * goes. Returns which it was.
 */
enum class DoorAnswer { None, Opened, Locked };
DoorAnswer DoorAnswered(int item, const int *usable = nullptr, bool filtered = false);

/**
 * The event's script ended (BtSystemScriptAfter): a door's press that no window answered (Cross without the key, which retail's script
 * answers with its message alone) was tried and left shut, game.dungeon.door_locked with no item. The note goes either way, so a later
 * window another event opens isn't taken for the door's. Returns which it was.
 */
DoorAnswer DoorScriptEnded();

/**
 * Forgets a door's press without telling anything: the floor left from the floor select, the script left waiting.
 */
void ForgetDoor();

} // namespace dc::dungeon
