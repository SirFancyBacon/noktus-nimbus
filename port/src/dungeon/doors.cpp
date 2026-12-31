#include "dungeon/doors.hpp"

#include <utility>

#include "dun/gameloop.hpp"
#include "dungeon/rules.hpp"
#include "dungeoneventdata.hpp"
#include "dungeonparts.hpp"
#include "item/framework.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "userstatus.hpp"

namespace dc::dungeon {

using namespace dc::game;

namespace {

// The most items the event item window takes, as _ITEM_USE_WINDOW gives them.
constexpr int kUsableMost = 13;

int g_pending_key = -1;
int g_door = -1; // the locked room door whose script a press started: its map part, or -1

int BagSlot(int item) {
    const ITEM_PACK &pack = UserStatus->item_pack;
    for (int slot = 0; slot < pack.num; slot++) {
        if (pack.item[slot] == item) {
            return slot;
        }
    }
    return -1;
}

// A key the bag holds that opens the dungeon's locked doors, or -1.
int CarriedDoorKey() {
    for (const item::Def *def : item::With<item::DungeonKey>()) {
        const item::DungeonKey *key = def->Get<item::DungeonKey>();
        if (key->opens == item::DungeonKey::Opens::LockedDoor && key->dungeon == selectMapNo && BagSlot(def->number) >= 0) {
            return def->number;
        }
    }
    return -1;
}

// Whether slot is a locked room door's event: the map part that placed it is the door.
bool LockedDoorEvent(const CDungeonEventData &slot) {
    return slot.event != nullptr && slot.event->parts_id >= MAP_PARTS_ROOM_GATE_NORTH && slot.event->parts_id <= MAP_PARTS_ROOM_GATE_WEST;
}

// Whether item opens the dungeon's locked doors, as CarriedDoorKey asks.
bool DoorKey(int item) {
    const item::Def *def = item >= 0 ? item::Find(item) : nullptr;
    const item::DungeonKey *key = def != nullptr ? def->Get<item::DungeonKey>() : nullptr;
    return key != nullptr && key->opens == item::DungeonKey::Opens::LockedDoor && key->dungeon == selectMapNo;
}

} // namespace

void NoteEventStarted(const CDungeonEventData &slot) {
    // Only a door still taking its key (its event held, as Square and AutoOpenLockedDoor ask): an opened door's event, its hold let
    // go, isn't tried again.
    g_door = LockedDoorEvent(slot) && slot.hold != 0 ? slot.event->parts_id : -1;
}

namespace {

// Tells a door's press answered: opened with item, or (where it isn't a key the window took) left shut.
DoorAnswer TellDoor(int door, int item, bool opened) {
    if (UserStatus == nullptr) {
        return DoorAnswer::None;
    }
    constexpr const char *kWays[] = {"north", "east", "south", "west"};
    const char           *way = kWays[door - MAP_PARTS_ROOM_GATE_NORTH];
    const int             floor = UserStatus->cur_floor + 1;
    if (opened) {
        if (script::Listens(script::Event::DoorOpened)) {
            script::PostDoorOpened(UserStatus->cur_georama, floor, way, item);
        }
        return DoorAnswer::Opened;
    }
    if (script::Listens(script::Event::DoorLocked)) {
        script::PostDoorLocked(UserStatus->cur_georama, floor, way, item);
    }
    return DoorAnswer::Locked;
}

} // namespace

DoorAnswer DoorAnswered(int item, const int *usable, bool filtered) {
    const int door = std::exchange(g_door, -1);
    if (door < 0) {
        return DoorAnswer::None;
    }
    // The script decides with what was chosen; a window naming its items took only those.
    bool taken = !filtered || usable == nullptr;
    for (int i = 0; !taken && i < kUsableMost && usable[i] >= 0; i++) {
        taken = usable[i] == item;
    }
    return TellDoor(door, item, taken && DoorKey(item));
}

DoorAnswer DoorScriptEnded() {
    const int door = std::exchange(g_door, -1);
    return door < 0 ? DoorAnswer::None : TellDoor(door, -1, false);
}

void ForgetDoor() {
    g_door = -1;
}

bool AutoOpenLockedDoor(const CDungeonEventData &slot) {
    g_pending_key = -1;
    if (!GetRules().auto_open_locked_doors || slot.hold == 0 || UserStatus == nullptr || !LockedDoorEvent(slot)) {
        return false;
    }
    g_pending_key = CarriedDoorKey();
    return g_pending_key >= 0;
}

bool TakeAutoKey(const int *usable, bool vanish, int &item) {
    const int key = std::exchange(g_pending_key, -1);
    if (key < 0 || usable == nullptr || UserStatus == nullptr) {
        return false;
    }
    bool taken = false;
    for (int i = 0; i < kUsableMost && usable[i] >= 0; i++) {
        taken = taken || usable[i] == key;
    }
    const int slot = taken ? BagSlot(key) : -1;
    if (slot < 0) {
        return false;
    }
    if (vanish) {
        UserStatus->item_pack.item[slot] = 0;
    }
    item = key;
    return true;
}

} // namespace dc::dungeon
