#pragma once

/**
 * @file
 * The script events the hooks give (docs/SCRIPTING.md, "Events"; roadmap/MOD_API_LUAU.md, slice L4): while a script listens for one, an
 * after handler of its hook posts it to the host, its payload built then. With none listening the handler isn't there at all, so the
 * hook costs the game its one check as before, and the paths that branch on a hook having handlers stay as they were.
 */

#include <string_view>

#include "script/host.hpp"

namespace dc::combat::hits {
struct Hit;
} // namespace dc::combat::hits

namespace dc::script {

/** Adds (listened) or takes away the after handler that posts event to host: the host's ListenSink, for the game's host. */
void Bridge(Host &host, Event event, bool listened);

// The events the game posts where it does them, to the game's host (script::Post, with the frame). Each site calls one only when
// script::Listens says a script hears it, so a payload is built only then.

/** game.scene.entered: map (MapNo), and a dungeon by number (-1 none: a town or another map). */
void PostSceneEntered(int map, int dungeon);
/** game.dungeon.floor_entered. */
void PostFloorEntered(int dungeon, int floor);
/** game.time.day_passed: the day it now is. */
void PostDayPassed(int day);
/** game.save.written: the save as the player numbers it (1 up; 0 the autosave), and its character's number. */
void PostSaveWritten(int slot, bool autosave, int character);
/** game.party.joined: the character who joined (0 Toan to 5 Osmond) and the party's size with them. */
void PostPartyJoined(int character, int party_size);
/** game.georama.part_obtained: the town (its Georama's number, 0 Norune to 5 Dark Heaven Castle), the part (0 to 23) and its copies now. */
void PostPartObtained(int town, int part, int stock);
/** game.dungeon.floor_reached: the dungeon (as selectMapNo numbers them) and the deepest floor now, counted from 1. */
void PostFloorReached(int dungeon, int floor);
/** game.player.knocked_out: the character (0 Toan to 5 Osmond), the dungeon and the floor, counted from 1. */
void PostKnockedOut(int character, int dungeon, int floor);
/** game.world.interior_entered: the town (MapNo), the building's name as the game's files have it, and the town's map part its door
    belongs to (-1 where an event takes the player in). */
void PostInteriorEntered(int town, std::string_view interior, int entrance);
/** game.world.interior_left: the town and the building left: outside to the town (its door, the menu's Move, an event), or on to another
    map (map_jump). */
void PostInteriorLeft(int town, std::string_view interior, bool map_jump);
/** game.player.revived: the character brought back (0 Toan to 5 Osmond), the item that did it, and where from: the quick slot as they
    fell, or the item menu on a party member down. */
void PostPlayerRevived(int character, int item, bool quick_slot);
/** game.weapon.broken: the weapon (its item number before it was lost), its owner and the cause: wear (its attacks and hits in a
    dungeon) or synthesis. */
void PostWeaponBroken(int weapon, int character, std::string_view cause);
/** game.weapon.upgraded: the weapon, its owner, its level before and now, and whether Powerup Powder did it (else its experience). */
void PostWeaponUpgraded(int weapon, int character, int previous_level, int level, bool powder);
/** game.weapon.synthesized: the weapon turned into a Synthesis Sphere, its owner and its level. */
void PostWeaponSynthesized(int weapon, int character, int level);
/** game.town.event_ended: the map (MapNo), the interior's name (empty in the town), the program's number and what it led to
    (EdEventMode's ED_EVENT_RETURN_*). */
void PostTownEventEnded(int map, std::string_view interior, int program, int result);
/** game.dungeon.back_floor: the dungeon, the floor (from 1), and whether the party went down to its back side (else back up). */
void PostBackFloor(int dungeon, int floor, bool entered);
void PostDoorOpened(int dungeon, int floor, std::string_view door, int key);
void PostDoorLocked(int dungeon, int floor, std::string_view door, int item);
/** game.enemy_downed or game.enemy_staggered, by state ("downed", "staggered"): the monster's handle and place, its species, and its
    reaction's name (combat/control.hpp). */
void PostEnemyState(int handle, int slot, int species, std::string_view state, std::string_view reaction);
/** game.enemy_recovered: as those, the state that ended, and how ("finished", "released", "replaced", "killed", "removed", "cleared"). */
void PostEnemyRecovered(int handle, int slot, int species, std::string_view state, std::string_view reaction, std::string_view how);
/** game.scene.will_enter: the map (MapNo) and the mode (GameMode) the game is about to start. */
void PostSceneWillEnter(int map, int mode);
/** game.dungeon.floor_cleared: the dungeon, the floor (from 1) and the clear program about to start. */
void PostFloorCleared(int dungeon, int floor, int program);
/** game.georama.part_completed: the Georama (as AtraPartsGet numbers it) and the part whose board is now full. */
void PostPartCompleted(int town, int part);
/** game.fishing.exchanged: the prize's item number, the points it cost and the points left. */
void PostFishExchanged(int item, int points, int left);
/** game.weapon.abs_gained: the weapon's item number, its owner, its ABS before and now, the most it holds at its level, and whether a
    dungeon circle filled it (else a kill). */
void PostAbsGained(int weapon, int character, int previous_abs, int abs, int abs_max, bool trap_circle);
/** game.story_flag_changed: a story flag's number, and whether it was set before and is now. */
void PostStoryFlagChanged(int id, bool previous, bool value);
/** game.story_value_changed: one of the game's numbers (0 to 31), before and now. */
void PostStoryValueChanged(int id, int previous, int value);
/** game.map_flag_changed: the map (0 to 79), the flag's number, before and now, as world.map_flag_get sees them. */
void PostMapFlagChanged(int map, int id, bool previous, bool value);
/** game.item_given / game.item_removed: the item (its number), how many, and who: town_event, quest or script. */
void PostItemGiven(int item, int count, std::string_view source);
void PostItemRemoved(int item, int count, std::string_view source);
/** While one is alive, a script's items.give or items.remove runs: the game's own give and take post nothing, the call posts once. */
class ItemCallScope {
public:
    ItemCallScope();
    ~ItemCallScope();
    ItemCallScope(const ItemCallScope &) = delete;
    ItemCallScope &operator=(const ItemCallScope &) = delete;
};
bool InItemCall();
/** game.shop.closed: the shop left (its ID) and its keeper's ID (empty for none). */
void PostShopClosed(std::string_view shop, std::string_view keeper);
/** game.shop.sold: the shop's ID, its keeper's (empty for none), the item's number, its price, and whether a deal sold it (else alone). */
void PostShopSold(std::string_view shop, std::string_view keeper, int item, int price, bool deal);
/** What equipped a weapon: the weapon menu; the starting weapon put back (scripts, a joining member, a character left without one);
    a broken weapon replaced; or the equipped weapon synthesized or thrown away on the weapon menu. */
enum class EquipSource { Menu, Default, Broken, Lost };
/** game.weapon.equipped: the character, the weapon's item number, the one it replaced (-1 for none), its slot and what did it. */
void PostWeaponEquipped(int character, int weapon, int previous, int slot, EquipSource source);
/** game.world.location_changed: where the party is now; each posts when the place differs from the last (towns by MapNo, dungeons
    by their number, floors from 1). A town's own place clears the interior; ForgetLocation (the title) makes the next place new. */
void LocationTown(int map);
/** The building the party is in (empty: back out in the town). */
void LocationInterior(int map, std::string_view interior);
/** A dungeon floor begun, on its front side. */
void LocationFloor(int map, int dungeon, int floor);
/** The party on the floor's back side, or its front (only in a dungeon). */
void LocationSide(bool back);
void ForgetLocation();
/** game.money.changed: the money before and now, and what changed it (economy::MoneySourceWord). */
void PostMoneyChanged(int previous, int money, std::string_view source);
/** game.georama.piece_removed: the town (MapNo), the part (0 to 23), where (x, z), its turn as the game gives it, and whether it was
    picked up to move (else put away). */
void PostPieceRemoved(int town, int part, double x, double z, int rotation, bool moved);
/** game.georama.element_changed: the town (the Atla menu's map), the part, the element's slot on its board, its Atla number, and
    whether it's set on now (else taken off). */
void PostElementChanged(int town, int part, int slot, int element, bool enabled);
/** game.georama.atla_collected: the Georama (as the dungeon numbers it), the floor from 1, and the Atla's number (below 0x28 a part,
    else an element 0x28 on). */
void PostAtlaCollected(int georama, int floor, int atla);
/** game.player.hit: the character, the monster's slot (-1 none) and species entry (-1 none), the source (combat::PlayerHitSource), the hit
    record's kind (2 to 4), the guard (0 open, 1 guarded, 2 broken by the hit), the guard's timing (combat::GuardTiming: 0 none, 1 held,
    2 perfect), the damage taken and the HP it leaves. */
void PostPlayerHit(int character, int slot, int species, int source, int kind, int guard, int timing, int damage, int hp, const combat::hits::Hit *hit);
/** game.georama.request_changed: the town (map_no), the part (0 to 23) whose villager's request it is, and whether it's met now. */
void PostRequestChanged(int town, int part, bool met);
/** game.shop.purchased: the shop's ID, its keeper's (empty for none), the item's number, the game's price for it, and whether a deal
    bought it (else alone). */
void PostShopPurchased(std::string_view shop, std::string_view keeper, int item, int price, bool deal);
/** game.weapon.built_up: the weapon's new number, the one it was built from and its level then, the character and the slot (0 to 9). */
void PostWeaponBuiltUp(int weapon, int previous, int previous_level, int character, int slot);
/** game.player.thirst_changed: the character, their water now and most, and whether it ran out (else low, a tenth left). */
void PostThirstChanged(int character, double water, double max_water, bool empty);
/** game.dungeon.defeated: the dungeon and floor (from 1) the party fell on, its money before and after the game halved it. */
void PostDungeonDefeated(int dungeon, int floor, int money, int money_left);
/** game.dungeon.event_ended: the program's number in the dungeon's script, the dungeon and the floor (from 1). */
void PostDungeonEventEnded(int program, int dungeon, int floor);
/** game.time.period_changed: the map (MapNo: a town, or a sub-map whose clock runs) and its time of day before and now, as EdGetTime
    gives it. */
void PostPeriodChanged(int map, int previous, int period);
/** game.save.loaded: the save read as the player numbers it, 1 up; 0 for the autosave; and the character it's of, 1 up. */
void PostSaveLoaded(int slot, bool autosave, int character);
/** game.session.new_game. */
void PostNewGame();
/** game.quest.stage_changed, and game.quest.started where the quest leaves its first stage. */
void PostQuestStage(std::string_view quest, std::string_view stage, std::string_view previous, std::string_view first);
/** game.enemy_hit: who hit as the kill hook gives them (character 0 to 5, -1 an item), the damage taken and the HP left. */
void PostEnemyHit(int slot, int species, int character, int weapon, int element, int damage, int hp, int max_hp, bool critical,
                  const combat::hits::Hit *hit);
/** game.party.active_changed: characters 0 to 5; source player, knocked_out or script; pack whose call made a script's (empty: none). */
void PostActiveChanged(int previous, int active, std::string_view source, std::string_view pack);
/** game.ui.choice_made: the question's id, the option picked from 1 (0 backed out of, cancelled), the pack that asked. */
void PostChoiceMade(std::string_view id, int choice, bool cancelled, std::string_view pack);

} // namespace dc::script
