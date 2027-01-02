# Scripting

A pack can run its own code: Luau scripts (Luau 0.740, `port/src/script/`), on the game's tick, sandboxed, each pack within a
budget of time and memory. Scripts subscribe to events, are attached to things (an item, a monster species, a dungeon, a town,
a villager, a fish) whose events they hear on the thing's own instance, wait some ticks, and read and change the save through calls
(`game.<domain>.<name>`), keep state in the save, and take part in the game's decisions through hooks, more events and calls
to come.

Every call and event is listed, with its arguments and result as Luau types, in `tools/datapacks/script_api.json`
(`darkcloud --dump-script-api`), and every hook with the fields a script's handler sees in `tools/datapacks/hooks.json`
(`darkcloud --dump-hooks`); tests keep both the build's, and every event's payload its declaration. docs/SCRIPT_API.md, the API's
index, and the declarations an editor checks scripts against (below, "Checking scripts in an editor") are written from them.

## A pack's scripts

`scripts/main.luau` in a pack is its main script. As the game starts, after every pack's documents are read, each loaded
pack's main script runs once, in the packs' load order (`datapacks.json`), in a thread of the pack's own. It sets up what
the pack does, mostly by subscribing functions to events:

```lua
game.events.subscribe("game.runtime.started", function(event)
    print("running on", event.game, "API", event.api_major)
end)
```

The game compiles each script from its source itself; it never loads compiled bytecode. A main script that doesn't compile,
or that stops with an error before it first waits, leaves its pack's scripts off for the session, and what it had subscribed is
dropped; once it has waited, an error stops it as it would a handler.

## Events

`game.events.subscribe(name, fn)` calls `fn(payload)` each time the event is sent, and returns a token;
`game.events.unsubscribe(token)` stops it, returning `true`. A name is 2 to 96 of `a-z`, `0-9`, `_`, `.` and `-`; a name the
game doesn't send can be subscribed to and never fires. A pack may subscribe to one event at most 128 times, and hold at most
1,024 subscriptions. The payload is a read-only table, the same one every handler of the event sees.

The game posts events as the tick runs and delivers them once a tick, at its end (`MGEndFrame`), never between ticks: each
pack in load order hears, in turn, every event posted since its last turn, in the order posted, each of its handlers in the
order subscribed. A handler subscribed after an event was posted doesn't hear that one; one unsubscribed before its turn
doesn't run.

| Event | Payload | When |
|---|---|---|
| `game.runtime.started` | `game` (`"noktus-nimbus"`), `api_major` (the mod API, as a pack's manifest states it) | once, on the first tick: every pack's main script has run |
| `game.runtime.stopping` | `game`, `frame` (the game's frame count) | once, as the game closes, at once rather than on a tick: the last thing scripts hear |
| `game.enemy_defeated` | `enemy` (its handle, which no later monster in its place answers to: docs/COMBAT_FRAMEWORK.md, "Enemy control"), `slot` (its place on the floor, 0 to 15), `species`, `character` (who killed it: `toan` to `osmond`, `item`, `none`), `weapon`, `element` (`fire` to `holy`, `none`), `cause` (`hit`, `poison`, or `script`: `combat.damage`'s, with `character` `none`), `max_hp`, `overkill` | a monster killed |
| `game.enemy_spawned` | `enemy`, `slot`, `species`, `source` (`floor`, `back_floor`, `floor_return`, `script`, `debug`), `dungeon`, `floor`, `side` (`front` or `back`), `x`, `y`, `z`, `max_hp`, `defense`, `reward_exp`, `reward_money`, `story` (its death runs a program) | a monster placed on a dungeon floor, its stats applied |
| `game.item_picked_up` | `item`, `count`, `source` (`floor`, `stolen`, `chest`, `town_box`), `dungeon` (`none` in a town), `floor`, `side`, `size` (a box's: `small` or `large`), `character` | an item come into the bag from the world |
| `game.chest.opened` | as `game.item_picked_up` | a dungeon's treasure box opened and its item taken (the Map and the Magical Crystal's boxes too) |
| `game.item_used` | `item`, `source` (`menu` or `quick_slot`), `action` (`use`, `eat`, `drink`, `repair`, `throw`, `level_up`), `character`, `target` (`character` or `weapon`), `weapon` (`none` but for a powder), `place` (`town` or `dungeon`), `stamina_cost` (what a quick slot's use took from the action gauge; 0 from a menu) | an item used, once spent (docs/HOOKS.md, `item.use`) |
| `game.npc.talk` | `town`, `villager` (the dialog framework's number), `interior`, `reason` (`talk`, or `auto_talk` where they speak first) | a villager's talk begun |
| `game.town.event_started` | `map`, `town` (`none` for another map), `interior` (its name, or `none`), `reason` (docs/HOOKS.md, `town.event_start`), `program`, `villager`, `item`, `outcome` (`running`, `ended`, `missing`) | a town's or an interior's event program started |
| `game.town.event_ended` | `map`, `town` (`none` for another map), `interior` (`none` in the town), `program` (in the map's script or the system's, as `game.town.event_started` named it), `result` (the code it ended with: `walk`, `talk`, `interior`, `outside`, `dungeon`, `map_jump`, `fishing`, `continue`, `exit`; the town and an interior each act on the ones that fit them, the rest back to walking) | a town's or an interior's event program ended, once; it follows a start whose `outcome` was `running` (not one that went straight to a talk) |
| `game.dungeon.generated` | `dungeon`, `floor`, `side`, `seed`, `rooms`, `boxes`, `atla`, `gate_key` (`none` on a floor without one) | a random floor built |
| `game.fishing.caught` | `species`, `size` (tenths), `points`, `place`, `bait` (`none` for a bare hook), `rod`, `time` (`day`, `evening`, `night`, `morning`), `kept` | a fish landed and given |
| `game.fishing.exchanged` | `item`, `points` (what the prize cost), `left` (the points left) | a prize taken at the fishing points exchange |
| `game.fishing.lost` | `species` (`none` where no fish was eating), `place`, `bait`, `cause` (`pressed_early`, `let_go`, `snapped`, `refused`), `bait_lost` | a fish got away |
| `game.scene.left` | `from`, `to` (the game's map numbers, docs/HOOKS.md, `world.map_jump`), `event`, `reason` | the game moving to another map: the old area gone, the new one not yet loaded |
| `game.scene.will_enter` | `map` (the game's map number; -1 for `loader`, `developer_menu`, `memory_check`, `language` and `trial_end`), `mode` (`town`, `dungeon`, `title`, `movie`, `opening`, `loader`, `save`, `language`, `memory_check`, `trial_end`, `developer_menu`, or `other`) | a mode starting: posted before it loads, but heard at the end of the new mode's first tick, when it has loaded, just before that mode's `game.scene.entered`. It cannot prepare the load |
| `game.scene.entered` | `map`, `context` (`town` or `dungeon`), `town` (`none` for another map), `dungeon` (`none` in a town) | a town or a dungeon loaded and handed to the player (from a save, the title, another map, a language change); not an interior, a floor or a back floor, which are inside their area |
| `game.dungeon.floor_entered` | `dungeon`, `floor` | a dungeon floor begun, once, as the game writes the floor's autosave |
| `game.time.day_passed` | `day` (the day it now is) | the clock passing the morning, in a town or on a dungeon floor (at the day count's most, the same day again) |
| `game.time.period_changed` | `map`, `town` (`none` in a sub-map: East Harbor, the Spirit Tree, Goro's house...), `previous`, `period` (`morning`, `day`, `evening`, `night`) | the clock turning to another time of day as the player walks a town or a sub-map whose clock runs (not one whose clock stands still, nor the clock set by an event, a sleep or the debug pad's Up; the debug pad's Right and Left do turn it) |
| `game.save.loaded` | `slot` (as the player numbers saves, 1 up; 0 the autosave), `autosave`, `character` (the character it's of, 1 up: its folder, `saves/characters/N`) | a save read |
| `game.save.written` | `slot` (1 up; 0 the autosave), `autosave`, `character` (1 up) | a save written: the save screen's, or the autosave a town or a dungeon floor writes |
| `game.party.joined` | `character` (`toan` … `osmond`), `party_size` (the party's size with them) | a character joining the party, as the story's program adds them (one event each, in order) |
| `game.georama.piece_removed` | `town`, `part` (0 to 23), `x`, `z` (where the cursor stood, as for `game.georama.piece_placed`; on a part wider than a cell, any of its cells), `rotation` (as the game gives it: 0 for a bridge or a part standing on a river), `moved` (true: picked up to move; false: put away) | the player taking a part off the Georama on the edit cursor. Parts the game clears itself (roads under a part set down, a bridge whose river changes) post nothing; `game.georama.piece_placed`'s `placed` counts afresh |
| `game.georama.element_changed` | `town`, `part` (0 to 23), `slot` (0 to 5 on its board), `element` (its number, counted from 0, as `game.georama.atla_collected` gives it; 40 and on are villagers), `enabled` (true: set on, or put back as the player cancels holding it; false: taken off) | the player setting an element on a part's Atla board, or taking it off |
| `game.georama.atla_collected` | `town`, `dungeon`, `floor` (from 1), `kind` (`part`, `element`), `part` (-1 for an element), `element` (counted from 0, 40 and on villagers; -1 for a part) | an Atla picked up in a dungeon, for its town's Georama (a part that gains copies also posts `game.georama.part_obtained`, first) |
| `game.georama.request_changed` | `town`, `part` (0 to 23: the part whose villager asked), `met` | a villager's request in a town met by what now stands in the Georama, or no longer met: told as it turns while the town is in play, not for what a load or the town's setting up brings. A part picked up to move counts as gone until it's set down, so a move can tell `false` then `true` |
| `game.georama.part_obtained` | `town` (any of the six, Dark Heaven Castle's too), `part` (0 to 23), `stock` (the copies now) | a Georama part's copies gained: from an Atla, or a town's program (not one already at its most) |
| `game.georama.part_completed` | `town`, `part` | an Atla part's board filled on the Atla menu, its last piece set: the part is complete (on Dark Heaven Castle's board, a memory follows) |
| `game.georama.piece_placed` | `town`, `part`, `x`, `z`, `rotation`, `placed` (copies set down before it), `stock`, `moved` | the player setting a part down in the Georama (`vanilla:georama.place`'s after half; not a town rebuilt from its save) |
| `game.dungeon.floor_reached` | `dungeon`, `floor` (counted from 1; the Gallery of Time's final battle is 26, one past its floors) | a dungeon floor deeper than any reached before: the first time a dungeon is entered, its floor 1 as it opens to the floor select |
| `game.player.hit` | `character`, `slot` (the monster's place on the floor, -1 none), `species` (`none` where unknown), `source` (`blow`, `shot`, `other`: a bomb or a box's trap), `hit_kind` (`knockdown`, `flinch`, `brief`), `guard` (`open`, `guarded`, or `broken`: guarded, but the guard broke and the hit was taken open: docs/COMBAT_FRAMEWORK.md, "Guard"), `guard_timing` (`none` open, `held`, `perfect`), `damage` (the hit's, as shown, which may be more than was left; a guarded hit's chip, 0 in the game's own rules), `hp` (what it leaves, where the gauge is headed), and the hit's description (docs/COMBAT_FRAMEWORK.md, "Hits"): `move` (`none` undescribed), `step`, `action` (-1 none), `point` (`none`), `poise`, `stamina` | a hit of kind 2, 3 or 4 landing on the active character in a dungeon, after its damage is taken (after `vanilla:combat.player_damage`). A guarded blow is told as seldom as its blocked sound plays |
| `game.player.knocked_out` | `character`, `dungeon`, `floor` | the character being played knocked out on a dungeon floor, as the game turns to the knock-out (before a Revival Powder) |
| `game.world.interior_entered` | `town`, `interior` (the building's name as the game's files have it), `entrance` (the town's map part its door belongs to; -1 where an event takes the player in) | the player going into a building in a town: through its door, or as an event takes them in |
| `game.world.interior_left` | `town`, `interior`, `reason` (`outside`: to the town, by its door, the menu's Move or an event; `map_jump`: on to another map) | the player leaving a building, whichever way |
| `game.world.location_changed` | `context` (`town`, `interior`, `dungeon`), `map`, `town`, `dungeon`, `interior`, `floor` (from 1; 0 outside a dungeon), `side` (`front`, `back`; `none` outside a dungeon), and each as it was before as `previous_*` (`previous_context` is `none` for the first place) | the party's place changing: a town begun, a building gone into or left for the town, a dungeon floor begun, a floor's back side gone into or left. A dungeon is a place once its first floor begins (not at its entrance menu). Going to the title or loading a save forgets the place, so the next town or floor after a load is posted even when it is the same. Maps past the five villager towns give `town` `none`, as in `game.scene.entered`. Posted only when something differs, no polling |
| `game.player.revived` | `character`, `item` (the Revival Powder used), `source` (`quick_slot`: as they fell; `menu`: on a party member down, from the item menu) | a knocked-out character brought back by a Revival Powder |
| `game.weapon.broken` | `weapon` (as it was before it was lost), `character`, `cause` (`wear`: its durability run out in a dungeon, worn by its attacks, shots and hits; `synthesis`: turned into a Synthesis Sphere) | a weapon lost |
| `game.weapon.upgraded` | `weapon`, `character`, `previous_level`, `level`, `how` (`menu`: its experience full, in the weapon menu; `powder`: Powerup Powder, from the weapon menu or the item menu) | a weapon levelled up |
| `game.weapon.synthesized` | `weapon`, `character`, `level` | a weapon turned into a Synthesis Sphere in the weapon menu (and `game.weapon.broken`, cause `synthesis`, beside it; not for a starting weapon, which the game gives back fresh at level 0) |
| `game.weapon.built_up` | `weapon` (its new form), `previous` (the form it was built from), `previous_level`, `character`, `slot` (0-9 in the character's row) | a weapon built up into its next form in the weapon menu, posted as the player closes the build-up's effect. Jeffie's API's event of this name means a synthesis, which is `game.weapon.synthesized` here |
| `game.weapon.abs_gained` | `weapon`, `character`, `previous_abs`, `abs`, `abs_max` (the most at its level), `added`, `source` (`kill`, `trap_circle`) | a weapon gaining ABS: a kill by its owner, until it holds its level's most, or a dungeon circle filling it. Where weapons can't be changed a kill takes ABS away instead: that isn't posted |
| `game.weapon.equipped` | `character`, `weapon`, `previous` (`none` for none), `slot` (0-9 in the character's row), `source` (`menu`: chosen on the weapon menu; `default`: the starting weapon put back by a script, for a joining member, or for a character the item menu finds without one; `broken`: the starting weapon taking a broken one's place, posted just before that break's `game.weapon.broken`; `lost`: the starting weapon taking the place of the equipped weapon synthesized or thrown away on the weapon menu; after a synthesis, posted after its `game.weapon.synthesized` and `game.weapon.broken`. A synthesized starting weapon comes back in its own slot: no change, nothing posted) | a character's equipped weapon changing. Moving the equipped weapon to another slot on a board isn't a change |
| `game.story_flag_changed` | `id` (the flag's number, as `world.story_flag_set` takes it), `previous`, `value` | a story flag of the save being played set or cleared, by the game's programs, a quest's steps or a script (not as a save loads or a new game begins, which `game.save.loaded` and `game.session.new_game` say: read again then) |
| `game.story_value_changed` | `slot` (0 to 31, as `world.number_set` takes it), `previous`, `value` | one of the save's 32 numbers changed |
| `game.map_flag_changed` | `map_id` (0 to 79), `flag_id`, `previous`, `value` (as `world.map_flag_get` gives them) | a map's flag of the save being played set or cleared; also as a town or an interior is first visited, setting up its chests' and event points' flags. The Treant's chests' flags are kept on two maps (13 and 33): one set while on either posts for both |
| `game.item_given` | `item`, `count`, `source` (`town_event`: a town's program; `quest`: a quest's step, the Mayor's supplies; `script`: `items.give`) | items given to the party, as many as found a place (not picked up from a box or the floor, which `game.item_picked_up` says, nor a fish kept or a bait given back) |
| `game.item_removed` | `item`, `count`, `source` (as `item_given`'s; `sold`: sold to a shop, alone or in a deal, beside `game.shop.sold`; `discarded`: thrown in the bin, the item menu's, the weapon menu's attachment board's or a shop's; a weapon's fitted attachments go with it, untold) | items leaving the player's hands: taken by a town's program, a quest's step or `items.remove`, sold or thrown away (not used: `game.item_used`) |
| `game.money.changed` | `previous`, `money`, `change` (`money - previous`), `source` (`shop_sale`, `shop_buy`, `shop_deal`: a deal's sales less its purchases; `pickup`, `stolen`: a monster's hit that takes money; `trap_circle`, `escape_fee`: half the money paid to leave a dungeon without Escape Powder (less any change by `vanilla:economy.spend`, as for `defeat`); `quest`, `script`: a script's `game.economy.add` or `spend`; `defeat`: half the money lost as the party is sent back from a dungeon, posted beside `game.dungeon.defeated`; `debug`) | the party's money changing, whatever changed it: every write of it goes through one wallet (port/src/economy/wallet.hpp), and one that leaves it as it was posts nothing |
| `game.shop.sold` | `shop`, `keeper` (`none` without one), `item`, `price`, `how` (`single`: one item sold from the bag; `deal`: each item put on the board as a deal is struck; `price` is the game's, before `vanilla:economy.gain`) | the player selling an item to an item shop: the game's, or a quest's with a stock (not a quest's shop of goods alone). A weapon's price includes its fitted attachments, which post nothing of their own |
| `game.shop.purchased` | `shop`, `keeper` (`none` without one), `item`, `price` (the game's, before `vanilla:economy.spend`), `how` (`single`: one item bought from the stock; `deal`: each item taken off the board as a deal is struck) | the player buying an item from an item shop: the game's, or a quest's with a stock (not a quest's shop of goods alone). Jeffie's API's event of this name means a mod changed a shop's goods |
| `game.shop.closed` | `shop` (its ID), `keeper` (`none` for none) | the player leaving an item shop: the game's, or a quest's with a stock (not between deals; not storage, nor a quest's shop of goods alone) |
| `game.player.thirst_changed` | `character`, `water`, `max_water`, `state` (`low`: about a tenth left; `empty`) | the game's own thirst warnings in a dungeon, as each first comes up for the character (not again as the window comes back after a menu or another message; none where another message covered the moment) |
| `game.dungeon.defeated` | `dungeon`, `floor`, `money` (before), `money_left` (the game halves it, less any change by `vanilla:economy.spend`) | every character down (or the player giving up when one falls, or a dungeon's program declaring it): the party goes back to town |
| `game.dungeon.event_ended` | `program` (its number in the dungeon's script: 100 a floor's start), `dungeon`, `floor` (as the program ends: a floor's exit names the floor it sends the party to) | a dungeon's program ended: a floor's start (or the floor select left), a clear, a boss's scene, any of the dungeon script's programs (one the script lacks too, as it ends at once) |
| `game.dungeon.back_floor` | `dungeon`, `floor`, `entered` (true going down to the back side, false back up) | the party swapping to a floor's back side or back, as its gate takes them. Only the gate's swaps are posted: leaving the back side any other way (the next floor, Escape Powder, back to town, defeat) has no `entered = false`; `game.dungeon.floor_entered`, `game.scene.left` and `game.dungeon.defeated` say those |
| `game.dungeon.door_opened` | `dungeon`, `floor`, `door` (the way the room's gate faces: `north`, `east`, `south`, `west`), `key` (the item that opened it) | a locked room door opened with one of the dungeon's door keys (the items' `DungeonKey` trait) its window takes: chosen in the door's item window, or used as Cross opens it with the auto-open switch (docs/DUNGEON.md) |
| `game.dungeon.door_locked` | `dungeon`, `floor`, `door`, `item` (the one chosen, `none` for none) | a locked room door tried and left shut: its item window (Square) closed without one of the dungeon's door keys it takes, or Cross pressed there without one, or with the auto-open switch off (`item` `none`), as retail's script answers with its message alone. A door's script that hands on to another before its window would be told shut as it hands on; retail's don't |
| `game.dungeon.floor_cleared` | `dungeon`, `floor`, `program` (the clear program's number) | the last monster gone from a floor that has a clear program (boss and story floors), as the program is about to start; once each time the floor's program arms it, normally once a floor. Other floors have none, so clearing them isn't posted |
| `game.session.new_game` | (the frame) | a new game begun |
| `game.quest.stage_changed` | `id` (the quest's), `stage`, `previous` | a quest document's stage set to another, by its steps or rules (docs/QUEST_FRAMEWORK.md) |
| `game.quest.started` | as `game.quest.stage_changed` | a quest leaving its first stage; Jeffie's `quests.started` subscribes to it too |
| `game.enemy_hit` | `enemy`, `slot`, `species`, `character`, `weapon`, `element`, `damage` (as taken), `hp` (left, 0 at a killing blow), `max_hp`, `critical` (the Critical ability's blow), and the hit's description (docs/COMBAT_FRAMEWORK.md, "Hits"): `move` (`none` undescribed), `step`, `action` (-1 none), `point` (`none`), `poise`, `stamina` | a monster hit for damage, before a kill is decided: a kill a hook's handler cancels leaves it the HP the handler gave (docs/HOOKS.md, `combat.monster_killed`); not its poison |
| `game.enemy_downed` | `enemy`, `slot`, `species`, `reaction` (`down`, or the name a pack's `enemies.play` gave) | a monster knocked down, taken from its script to lie on the ground, as its tick starts (docs/COMBAT_FRAMEWORK.md, "Enemy control") |
| `game.enemy_staggered` | as `game.enemy_downed` (`reaction` `stagger`, or a pack's) | a monster staggered, taken from its script |
| `game.enemy_recovered` | as `game.enemy_downed`, `state` (the one that ended: `downed` or `staggered`), and `how`: `finished` (played out: back to its script), `released` (`enemies.release`), `replaced` (another reaction took its place), `killed`, `removed` (its script took it off the floor) or `cleared` (its floor left) | a downed or staggered monster's state over |
| `game.ui.choice_made` | `id` (the question's), `choice` (the option picked, from 1; 0 backed out of), `cancelled`, `pack` (the pack that asked) | a pack's question (`ui.choice_open`) answered or backed out of; Jeffie's `ui.choice_made` subscribes to it too |
| `game.party.active_changed` | `previous`, `active` (`toan` to `osmond`), `source` (`player`: the party ring or the menu; `knocked_out`: the change a knock-out makes; `script`: `party.set_active`), `pack` (the pack whose call it was, else `none`) | the character being played changed, as the game shows it (the change's flash) |

Things are named by their IDs (`vanilla:bread`, `vanilla:norune`, a species' ID), as documents name them. Every event but the
runtime's two also carries `frame`. From `game.enemy_defeated` to `game.scene.left` they come from the game's hooks
(docs/HOOKS.md): while a script listens for one, the hook has a handler that posts it; with none listening it has none. The
rest the game posts where it does them, building the payload only when a script listens. Either way an event no script hears
costs the game one check.

Jeffie's API (its `tools/modapi`) names the runtime's two `runtime.started` and `runtime.stopping`, and the quest's start
`quests.started`; those names subscribe to them too.
As the game stops, handlers waiting don't resume, and events posted before aren't delivered.

### Packs written for MoonFactory

MoonFactory is the framework of Jeffie's MoonMod, whose API the paragraph above names. Most of its event names are this
game's, or subscribe to this game's events as aliases (above), for every pack. Three names are this game's too but mean
something else there, so a pack written for MoonFactory says so in its manifest (`"compat": "moonfactory"`,
docs/DOCUMENTS.md) and its `game.events.subscribe` takes them by MoonFactory's meaning:

| MoonFactory's name | Its meaning there | That pack subscribes to | This game's event of the name |
|---|---|---|---|
| `game.weapon.built_up` | a weapon turned into a Synthesis Sphere | `game.weapon.synthesized` | a weapon built up into its next form |
| `game.shop.purchased` | a mod changed a shop's goods or prices | `game.shop.stock_changed` (not sent yet) | the player buying an item |
| `game.floor.cleared` | a mod changed a floor's rules | `game.dungeon.floor_rules_changed` (not sent yet) | none (a cleared floor is `game.dungeon.floor_cleared`) |

Until the game sends the last two, such a pack hears nothing by those names, never this game's meaning. Every other pack, and
every other name, is read as this game's.

## Calls

Calls are made as `game.<domain>.<name>(...)`, most with one table of named fields. A field the call doesn't take is refused
(`invalid_argument`), so a misspelt one never passes unseen, and a call that takes nothing refuses anything given. Things are
named by their IDs, as documents name them: an item as `vanilla:bread` or a pack's own, a dungeon as
`vanilla:divine_beast_cave`, a character as `toan` to `osmond`.

Every call but `session.get`, the `api` calls, `ui.notify`, `ui.hud_set`, `ui.choice_open`, `ui.choice_close`, the `render` and `input` calls, `weapons.get`, `characters.get`, `dungeons.get`, the `enemies`, `entities`, `combat`, `physics` and `effects` calls, `player.stamina_get` and `stamina_set`, `save.slot_id`, `save.get`, `save.version`, `save.profile_get` and `save.profile_set` and the runtime's needs a save being played, in a town or a dungeon: as
the game starts (a main script's first run) and on the title it returns `nil, message, "phase_violation"` (the store calls count
a save from the moment it loads: "State in saves"). A call that changes the save needs more: the
player walking freely, with no menu, talk, event, fishing or game over in progress, as the game's own code partway through one
doesn't expect the bag or the money to change under it; otherwise `"phase_violation"` again, and a script may wait a tick and
try again. Calls change the save as a quest's steps do, through the same code (docs/QUEST_FRAMEWORK.md). Each call's
`permission` (in `game.api.list` and `tools/datapacks/script_api.json`) says which it is: `game.read` only reads, `game.write`
changes the game's state (the save, the screen, sounds, input, the world), and a hook's handler, which changes nothing, gets
`"phase_violation"` for one ("Hooks"): `ui.notify` among them. A pack declares no permissions of its own.

No call opens a pack's scene: a quest's `show_scene` step does (docs/UI_FRAMEWORK.md, "Scenes from packs").

| Call | Does |
|---|---|
| `session.get()` | `{kind}`: `"story"` while a save is being played, else `"title"` |
| `api.supports(path)` | whether this game offers a call (`"items.give"`, with or without `game.`), an event (`"game.runtime.started"`, or Jeffie's alias for it, `"runtime.started"`), a hook (`"vanilla:combat.monster_damage"`) or an attached script's handler or decision (`"on_used"`, `"decide_price"`), by name only (not the fields a call takes): `{path, supported, status = "supported" \| "unsupported", reason, kind = "call" \| "event" \| "hook" \| "handler" \| "decision"}`, `reason` empty for one offered and `kind` only for one offered; an event's name is answered as the calling pack's subscription takes it (a pack written for MoonFactory: "Packs written for MoonFactory", so its `game.shop.purchased` isn't offered); a name that isn't text is refused (`invalid_argument`). A pack made for a later version asks it before using what that version added |
| `api.list()` | every call, event, hook and attached script's handler and decision the game offers, in that order: `{{path, kind, summary, since, supported = true, status = "supported", reason = "", ...}, ...}`, `since` the game's version it came in (`"1.0.0"`), a call's with its `domain`, `operation`, `phase` and `permission`, an event's with its `alias` where Jeffie's name differs, a hook's with `scripts` (whether scripts' handlers take part), a handler's with its `of` and `event`, a decision's with its `of` and `hook` (a handler's or a decision's name may be listed for more than one kind of thing, its `of` telling them apart); its events as the calling pack takes their names (a pack written for MoonFactory: a name it hears nothing by left out, `game.weapon.built_up` with its meaning there). Made anew each call: a script that reads it often keeps it |
| `economy.get()` | `{currency = "gilda", amount, max_amount}` (65,535) |
| `economy.add({amount})` | gives 1 to 32,767 Gilda up to the wallet's most: `{currency, previous, amount, added}` |
| `economy.spend({amount})` | takes 1 to 32,767 Gilda, failing (`"failed"`) and taking nothing where the party has less: `{currency, previous, amount, spent}` |
| `items.count({id})` | how many of a bag item the player carries: `{id, count}` |
| `items.give({id, count})` | gives `count` (1 to 999, 1 if left out) of a bag item one at a time as a pickup does, while the bag has room: `{id, requested, added}` |
| `items.remove({id, count})` | takes up to `count` of a bag item the player carries: `{id, requested, removed, remaining}` |
| `party.list()` | who has joined, in the game's order: `{{id, character_id, active}, ...}` |
| `party.active()` | the character being played: `{id, character_id, active = true}` |
| `party.set_active({id})` | changes the character being played to `id`, in a dungeon, where the game's own change would let the player (below): `{previous, active, changed}`, `changed` false where `id` is being played |
| `characters.get({id})` | a playable character, `toan` to `osmond`: `{id, kind = "playable", character_id}`, and with a save being played `in_party`, `active`, `hp`, `max_hp`, `water`, `max_water` and `ailments` |
| `player.get({character})` | a character's `{character, character_id, hp, max_hp, water, max_water, ailments}`: the one being played, or `character` (one in the party, or `"active"`); `ailments` lists theirs by name |
| `player.heal({amount, character})` | heals 1 to 32,767 up to the most: the record above and `healed` |
| `player.set({hp or water, character})` | sets one of life (1 to the most) or water (0 to the most) at once: the record, `previous_hp`, `previous_water` and `changed` |
| `player.thirst_set({water or restore, character})` | sets water (`water`) or adds to it (`restore`, less with a negative amount), numbers from -32,767 to 32,767, fractions and all, the result held to 0 to the most: `{character, character_id, previous_water, water, max_water, drained_out, dried_out, changed}` (`drained_out` the gauge empty, `dried_out` this call emptied it) |
| `player.status_remove({status, character})` | cures one of a character's ailments, `freeze`, `stamina`, `poison`, `curse` or `goo`, as a cure item does: `{status, character, character_id, removed, active = false, ailments}`, `removed` false where they didn't have it, `ailments` those left |
| `player.stamina_get()` | the action gauge, the active character's stamina, in a dungeon: `{stamina, max_stamina = 100}`; `"failed"` elsewhere (docs/COMBAT_FRAMEWORK.md, "Stamina") |
| `player.stamina_set({stamina or add})` | sets the gauge (`stamina`, 0 to 100) or adds to it (`add`, less with a negative number), held to 0 to 100, in a dungeon: `{previous, stamina, max_stamina}` |
| `world.get()` | `{context = "town" or "dungeon", dungeon, floor}` (the last two in a dungeon) |
| `world.transition({id})` | goes to a town or a dungeon the world map offers now (its ID, as `"vanilla:matataki"`, or the bare name; the world map's fields have none, and Dark Heaven Castle, which isn't on it, is refused), asked from a town's ground as the player walks freely: made at the town's next frame, where the player still walks freely, as choosing it on the Move menu's world map makes it (the fade, `vanilla:world.map_jump` with `reason` `script`, whose before handlers may cancel it or change its map as the world map's; a dungeon's floor select). Asked again before then, the last ask goes, and one for where the player is calls off one before; a call that fails changes nothing. Where the player is asks nothing (`queued` and `changed` false); the Demon Shaft is offered once the world map opened would offer it. Fails (`"failed"`) from a dungeon or a building, and for a place the world map doesn't offer now (before it's held, one not visited): `{id, context = "town" \| "dungeon", queued, changed}`; `game.scene.left` says when it's made |
| `enemies.list()` | the floor's live monsters: `{{enemy, slot, species, state, reaction, poise, max_poise}, ...}`, `state` `standing`, `downed` or `staggered`, `reaction` the one holding it, `poise` and `max_poise` its meter where its species has poise (docs/COMBAT_FRAMEWORK.md, "Poise") |
| `enemies.get({enemy})` | a live monster by its handle: `{enemy, slot, species, state, reaction, poise, max_poise}`; `"not_found"` where its monster is gone |
| `enemies.down({enemy})` | knocks the monster down with its own fall and get-up (docs/COMBAT_FRAMEWORK.md, "Enemy control"; fitted to the rules' `down_seconds` by its species' down frames, where it has them), or staggers one that can't fall, as its next tick starts: `{enemy, state, reaction, queued = true}` (`downed`, or `staggered` for one that can't fall); `"failed"` for a model with neither |
| `enemies.stagger({enemy})` | staggers it with its own hit reaction and a moment standing: `{enemy, state = "staggered", reaction = "stagger", queued = true}` |
| `enemies.play({enemy, name, steps, state, lock_on})` | downs or staggers it (`state`, `downed` or `staggered`, the latter if left out; downed, it's hit where it lies) with its own motions by name, 1 to 16 `steps`, each `{motion, loop_ticks, speed, end_frame}` (looped for 1 to 3,600 ticks, or played once to its end or to the frame `end_frame`, from its first; `speed` above 0 and at most 100 frames a tick, its own if left out), then gives it back to its script (a held monster takes more damage, as the rules' `down_damage` and `stagger_damage` say: docs/COMBAT_FRAMEWORK.md); `name` (1 to 64 characters) is what its events call it, `lock_on` a frame the lock-on aims at meanwhile. A motion its model hasn't is refused: `{enemy, state, reaction, queued = true}` |
| `enemies.release({enemy})` | ends its reaction as its next tick starts, or calls off one asked for and not yet begun: `{enemy, queued}`, `queued` false where there's neither |
| `entities.query({type})` | the floor's live monsters by place, as `enemies.list` with more: `{type = "monster", count, entities = {{id, type, status = "alive", slot, species, state, reaction, poise, max_poise, health = {current, maximum}, combat = {defense, reward_exp, reward_money}, drop_item, revealed, in_play, position = {x, y, z}}, ...}}`, `id` the monster's handle (an enemy event's `enemy`), `revealed` false for a mimic still in its chest, `in_play` false for one the game holds out of play (beyond its clip distance, past the four nearest the player, a mimic in its chest), whose tick doesn't run meanwhile; `type` `"monster"`, the default and only kind; none out of a dungeon |
| `entities.get(entity)` | a monster by its handle (or `{id = handle}`): its record as `entities.query`'s, or `{id, type, status = "expired"}` where its monster is gone or its floor left, which is an answer, not a failure |
| `entities.set_stats({entity, hp, max_hp, defense, reward_exp, reward_money, drop_item})` | sets the stats given on a live monster, at least one: `hp` 1 to its most (the new one where both are given; a species document's may be 9,999,999), `max_hp` 1 to 1,000,000 (given alone, its life keeps its share, at least 1), `defense` and `reward_exp` 0 to 32,767, `reward_money` (the least it drops) 0 to 65,535, `drop_item` an item's ID or `"none"` (`"failed"` for a monster carrying the floor's exit key, which stays with it; it drops only for a monster that drops anything, an item once a floor, and a monster with an item drops no money): `{entity, changed, previous, stats}`, each `{hp, max_hp, defense, reward_exp, reward_money, drop_item}`. Kept while the monster lives, never saved |
| `entities.knockback({entity, direction, speed})` | shoves a live monster along the ground's `direction` `{x, z}` (not zero) at `speed` game units a tick, clamped to 0.5 to 40, slowing by a tenth of it each tick, both scaled by its species' knockback as a blow's are (`"failed"` for a species no blow moves), from its next tick in play, and once a stop has worn off; walls still stop it: `{entity, speed}`, the speed clamped. `"failed"` for a monster a reaction holds (`enemies.down` and the others, asked or begun), which keeps it still |
| `entities.tint({entity, color, frames})` | draws a live monster in a colour for `frames` of the ticks it's drawn (0 to 3,600; 0 ends it), through its death motion if it's killed meanwhile: `color` `{r, g, b}`, each 0 to 255, multiplies the game's light on it (its ambient and the scene's lights), so white leaves it as it is and black draws it unlit; its self-lit parts, its own lights and the modern point lights (fires, the Atlamillia) aren't tinted. A new tint replaces the last: `{entity, color, frames}` |
| `entities.scale_set({entity, scale})` | draws a live monster at `scale` (0.5 to 3) times its own size, model and shadow and its attachments, from its next tick in play; the spheres it hits and is hit with go where the larger or smaller model's frames are, at their own radius, while its script's distances and its body's radius (walls, pushing) stay its own. The scale is the calling pack's: another pack's script fails (`"failed"`), `scale` 1 gives it back, and it's given back as the monster is removed (after its death motion) or the pack's scripts are suspended: `{entity, changed, previous_factor, scale, owner}`, `owner` the calling pack, `""` once given back |
| `physics.query({shape, center, radius})` | the live monsters whose position lies within a sphere (`shape` `"sphere"`, the only one; `center` `{x, y, z}` within 1,000,000; `radius` 0 to 10,000), by place: `{shape, center, radius, count, matches = {{entity, type = "monster", slot, position, distance}, ...}}`. Positions only: not a monster's size, walls or what stands between |
| `combat.damage({entity, amount})` | takes `amount` (1 to 1,000,000) from a live monster's life as its next tick in play starts (several calls before it add up, to 1,000,000), a hit with no character: its number (drawn to 99,999), flash and sound, and its hit or death handlers as a blow's (a held monster keeps its reaction); a kill counted and asked of `vanilla:combat.monster_killed` as a blow's, `source` `script`, and `game.enemy_hit`, `game.enemy_defeated` and `vanilla:enemy.drops` with `character` `none`. Nobody's kill: no weapon's experience, no item kill's attachment roll, nothing of the last blow's abilities; no poise, knockback or status either. A monster whose own invincibility covers it as that tick starts (a blow's moment of immunity, a boss's) takes none, said with `DC_COMBAT_TRACE=1` (a reaction asked the same frame, `enemies.down`, doesn't cover it); a mimic still in its chest is refused (`"failed"`): `{entity, amount, waiting, hp, queued = true}`, `waiting` what its tick will take, `hp` its life now |
| `combat.status_add({entity, status, duration_frames})` | slows (`slow`) or stops (`stop`) a live monster for 1 to 32,767 of its ticks in play, its time lengthened, never shortened: a stop, as it begins, ends poison, slowing and anger and stands the monster still, as retail's stop does (a stop on a stopped monster lengthens it, where a stopping hit would end it); a slow is retail's (half speed, which its motions and moves take as its script sets them, so from its next one; its end too), counted down by the port in the monster's ticks in play (retail's own slow lasts until a stop, poison or anger ends it, which ends a script's too; a slowing hit landing during a script's slow ends with it). Refused (`"failed"`) for a species that takes no status (as retail's don't take on it), a slow under a stop, poison or anger (as a slowing hit isn't taken; on a back floor anger is always on, so there's no slow there), and a slow on a monster the game slowed already: `{entity, status, duration_frames, previous_frames, changed}`, the time now and before |
| `effects.burst({kind, position, scale})` | plays one of the game's own effects once at `position` (`{x, y, z}`, each within 1,000,000) on the dungeon floor, drawn only: it strikes nothing and makes no sound (`audio.se_play` plays one). `explosion` the bomb's blast, `scale` (0.1 to 4, 1 unless given) its size, with the bomb's shock wave past 1; `heal` the healing sparkles, which retail draws round the character being played wherever they start (one at a time: a heal playing, a healing pool's too, starts over, and while a script's plays a pool's own sparkles, sound and glow don't start); `sparks` and `guard` a blow's and a guarded blow's hit marks, `scale` their scatter, bouncing 10 below the point; `impact` Osmond's bullet's hit. `scale` changes nothing of `heal` and `impact`. The game has places for three blasts, sixteen sets of hit marks and sixteen impacts: a new blast or impact cuts short the oldest (a bomb's blast only as a picture: its strike is placed already), and a bomb finding all three taken takes back a script's, so scripts never stop one striking; hit marks take the next of the sixteen in turn, as blows' do. Bursts every tick keep those places full: blows' marks then last only a few ticks, and Osmond's own bullet hits, which never cut one short, don't show. A pack plays at most 4 a tick (`"failed"` past them). Fails (`"failed"`) unless a dungeon floor is under the player's control (not in a menu, a pause, first-person view, an event, a treasure box, a character change or as a floor is built), and for an `explosion` on a floor without the bomb's picture: `{kind}` |
| `dungeons.get({id})` | a dungeon by ID: `{id, native_id, floor_count}` (its number, 0 to 6, and its floors), and with a save being played `started` and `deepest_floor_reached` (counted from 1, as the floor select counts them; nil where never entered) |
| `dungeons.set_seed({seed})` | the next random floor built is built from `seed` (0 to 2,147,483,647), once, before `vanilla:dungeon.floor_generating` is asked (which is given it as its `seed`); `{}` drops a seed not yet used. Every visit to a floor builds it anew, a revisit and a resumed floor too; a story or boss floor isn't random, so the seed waits for the next random one. Returns `{seed, previous}`, each a number or `random` for none. Not saved, and forgotten at the title and as a save loads. The same seed builds the same floor (docs/HOOKS.md, `floor_generating`'s notes); a back floor follows its floor. A hook's handler can't make the call: it gives the floor being built its seed through the hook |
| `dungeons.set_modifiers({rooms, monsters, chests, chest_value})` | more rooms, monsters and treasure boxes, in percent, on the random floors built from now on (docs/DUNGEON.md, "Random floors"): `rooms` and `monsters` 0 to 300, `chests` -100 to 300, each left out 0, `chest_value` only 0 (the game's boxes hold items, never Gilda). The calling pack's replaces its last, `{}` takes it away; every pack's are added together and each total kept to its bounds. They last the session, through the title and saves loaded, until the pack's scripts are suspended; not saved. A floor already built keeps its rooms and boxes; its monsters follow the count as they're placed (entering or leaving the back floor too). Within the game's tables: at most 16 rooms (its square holds few more than its own six), 15 monsters (a floor places 15, its back floor 8, one of its 16 places left free as the game leaves it), each where one fits, and the boxes its 24 slots hold less its key's, the Map's and the Magical Crystal's two on a front floor always; a mimic takes a slot too, and where the boxes fill them no mimic is placed: `{rooms, monsters, chests, chest_value}`, the totals |
| `dungeons.set_layout({rooms, area, room_min, room_max})` | how the random floors built from now on lay out their rooms (docs/DUNGEON.md, "Random floors"): `rooms` 2 to 16, in the square of `area` squares (8 to 16, the game's 16) from the grid's corner, each room's sides `room_min` to `room_max` (3 to 6, the game's 3 and 4; a `room_max` below `room_min` is raised to it; `area` must hold two rooms of `room_min`, twice it and 2 more). `{}` takes the calling pack's away; the latest pack's layout wins; it lasts the session until the pack's scripts are suspended; not saved. The builder places as many rooms as fit: the game's square holds about six of the game's sizes on average, a few more at best. A floor it can't build whole in 8 tries (two rooms, its stairs and its back floor's entrance placed) is built to the game's shape instead, its draws going on, said in the log: `{rooms, area, room_min, room_max, grid, room_limit}`, `rooms` `"native"` for the game's own, `grid` 20 and `room_limit` 16 |
| `shops.get({id or shop_no})` | a shop by ID (`vanilla:gaffer`, or a pack's, whose `shop_no` is -1) or by the game's number (0 to 17): `{id, shop_no, keeper, currency = "gilda", item_count, items}`, `items` its goods as its documents and their conditions leave them now, `{slot, id, buy_price, sell_price}` (`slot` from 0), the price the first of its entries giving the item one gives (as the board prices every cell of that item), else the item's own; a handler of `vanilla:shop.stock` or `vanilla:shop.price` changes them as the shop opens, not here |
| `save.slot_id()` | `{slot_id, character}`: the numbered save being played, as the save screen numbers them (nil for a new game, on the title, and after loading the autosave until it's saved to a numbered save), and the character being played, 1 up (nil on the title and for a new game until its first save) |
| `quests.get({id})` | a quest's `{id, stage, stages, status, vars}`, any quest by ID; without `id`, `{quests = {...}}` this pack's own (below) |
| `quests.start({id, stage})` | moves this pack's quest on from its first stage, to its second or `stage`: `{id, stage, status, idempotent}`, `idempotent` true where it had already left its first stage; fails (`"failed"`) for one at its last |
| `quests.advance({id, objective, amount})` | adds `amount` (1 to 1,000,000,000, 1 if left out) to one of this pack's quest's numbers, `objective` (1 to 64 of `a-z`, `A-Z`, `0-9`, `_`, `.`, `-`; a number not yet set starts at 0, as the quest's own `add_var` does, and is saved with the quest), then every quest's rules apply: `{id, objective, progress, advanced, stage, status}`; fails for a quest at its last stage |
| `ui.notify({message, duration_frames})` | shows the player a notice in the game's own message window (below): `message` 1 to 200 bytes of UTF-8, without control characters or braces (or `{key, text, args}`: "Text the player reads"); shown for `duration_frames` (1 to 3,600, 240 if left out), at least 180: `{queued = true, duration_frames}`, the time it's shown for (the one showing, queued again, keeps its own); fails (`"failed"`) while four are held, the one showing among them |
| `ui.choice_open({id, title, subtitle, options, cancel, cursor})` | asks the player a question as the game asks its own (below): `id` 1 to 48 bytes, `title` 1 to 64, `subtitle` up to 96; `options` 1 to 6, each `{title, subtitle, lines}`: `title` 1 to 48 bytes, `subtitle` up to 64, up to 10 `lines` of up to 96, each a string or `{text, tone}` (`{key, text, args, tone}`), `tone` `"good"`, `"bad"`, `"dim"` or `"gold"`; text without control characters or braces, each a string or `{key, text, args}` ("Text the player reads"); `cancel` (false if left out) lets Circle back out; `cursor` the option the hand starts on, from 1; `town` is taken and changes nothing: `{id}`; the answer is `game.ui.choice_made`; fails (`"failed"`) while a question is waiting or open |
| `ui.choice_close()` | takes back this pack's question, waiting or open, with no `game.ui.choice_made`: `{closed = true}` |
| `ui.boss_card({name, kicker, epithet, frames})` | shows a boss's card in a dungeon, lettered as the game's boss captions are (`game:boss_caption`, the bosses' name font): `kicker` (up to 48 bytes) the smaller line above, `name` (1 to 40) the large one, `epithet` (up to 64) a smaller line under it, text without control characters or braces (or `{key, text, args}`: "Text the player reads"); it waits for the player to walk freely, then shows for `frames` ticks (30 to 600, 180 if left out), easing in and out, play held as a question holds it: `{frames}`. Fails (`"failed"`) outside a dungeon, while a card is waiting or showing, and where the bosses' name font can't be read; a card waiting is forgotten as the dungeon is left or a save loads, and a pack's scripts stopping take its card away |
| `input.bind({id, keys, context, label})` | binds one of this pack's actions (below): `id` 1 to 64 of letters, digits, `_`, `.` and `-` (or `<pack>:<name>`), `keys` a list of 1 to 8 keys (SDL's names, as config.json's `input.bindings` takes them: `F6`, `Left Shift`), mouse buttons (`Mouse1` to `Mouse5`) or gamepad buttons (`Gamepad:a`, `Gamepad:paddle3`, `Gamepad:lefttrigger`), not Escape; `context` one of the pack's names or `"default"`, the default; `label` 1 to 24 characters for the Mods page (or `{key, text, args}`: "Text the player reads") (its name, cut to 24, if left out). Binding the same `id` again replaces it: `{id, keys, context, player_chosen}`, `keys` those it's on now, the player's where they chose (`player_chosen`); fails (`"failed"`) for a key the game's own bindings use now, naming it, and past 32 actions a pack |
| `input.unbind({id})` | removes one of this pack's actions: `{id, removed = true}` |
| `input.state({id})` | `{id, context, active, down}`: whether its context is the active one, and one of its keys held while it is, in free play |
| `input.consume({id})` | takes one press: `{id, context, active, pressed}`, `pressed` true once a press, then false until the next |
| `input.axis({axis, pad})` | a stick or trigger of pad 0 (the default) or 1 as the game reads it: `axis` `left_x`, `left_y`, `right_x`, `right_y` (-1 to 1, x negative left, y negative up), `left_trigger`, `right_trigger` (0 or 1: the game reads L2 and R2 as buttons): `{axis, pad, connected, value}` |
| `input.context_push({id})`, `input.context_pop({token})`, `input.context_get()` | the stack of packs' input contexts: push one of this pack's (not `"default"`), making it the active one, `{id, token, active, depth}`; pop it by its token wherever it stands, `{id, active, depth}`; read it, `{active, depth, stack = {{id, token, owner}, ...}}` oldest first. 64 in all, 16 a pack (`"failed"`) |
| `render.bar_register({id, label, current, max, boss, color, where})` | shows one of this pack's bars on the HUD, or changes it where it's there already (below): `id` one of the pack's names (1 to 32 of `a-z`, `0-9` and `_`, or `<pack>:<name>`), `label` 1 to 24 characters (or `{key, text, args}`: "Text the player reads"), `max` above 0, `current` from 0 to `max`; `boss` (false if left out) draws it wide at the bottom; `color` `{r, g, b}`, 0 to 255, fills it (the weapon gauge's orange if left out); `where` `"town"`, `"dungeon"` or `"both"`, the default: `{id, label, current, max, percent, status = "registered"}`; fails (`"failed"`) with twelve bars and lines on the HUD, every pack's together, or another bar the boss bar |
| `render.bar_remove({id})`, `render.layer_remove({id})` | takes one of this pack's bars or lines off: `{id, removed = true}` |
| `render.layer_register({id, text, where})` | shows one of this pack's lines of text on the HUD, under its bars, or changes it: `text` 1 to 48 characters (or `{key, text, args}`: "Text the player reads"): `{id, text, status = "registered"}` |
| `ui.hud_set({values})` | sets this pack's named values, which its HUD scenes show (below): `values` a table of 1 to 32 of the pack's names, each once, each a finite number, true or false, or 1 to 48 characters of text (or `{key, text, args}`: "Text the player reads"): `{set}`, how many; all or none, and a pack holds 32 at most (`"failed"`) |
| `audio.se_play({se, volume})` | plays one of the game's sound effects by its table number, 0 to 2,799, at its own volume or `volume`, 0 to 127; in a menu too: `{se}`; fails (`"failed"`) for a number that names no sound here (below) |
| `world.story_flag_get({id})`, `world.story_flag_set({id, value})` | the save's story flags, 0 to 8,191, as the towns' scripts read and set them: `{id, value}`, `{id, previous, value, changed}`; set only one whose meaning is known |
| `world.map_flag_get({map_id, flag_id})`, `world.map_flag_set({map_id, flag_id, value})` | a map's flags, maps 0 to 79 and flags 1 to 511 |
| `world.number_get({slot})`, `world.number_set({slot, value})` | the save's 32 game numbers |
| `weapons.get({id})` | a weapon's starting `attack`, `endurance`, `speed`, `magic`, `durability`, its `attack_max` and `magic_max`, `sockets`, its scales in combat (`poise_scale`, `stamina_scale`, `guard_cost_scale`: docs/ITEM_FRAMEWORK.md, "Weapons in combat"), `elements` and `families` by name, its `owner`, whether it's a `broken` one, and `instances`, every copy the party holds (none on the title): `{character, slot, equipped, level, attack, endurance, speed, magic, durability, max_durability, abs, abs_max, synthesis, elements, families}`, with `owned_count` |
| `weapons.give({id, character})` | gives a weapon to its owner (`character`, if given, must be them) into their first empty slot, as a treasure box does, with retail's chance of a durable or fragile copy, and the tenth opens the menu, as a box's does; fails (`"failed"`) where the owner hasn't joined or holds ten: `{id, character, slot, added = true}` |
| `weapons.durability_set({id, durability, character, slot})` | sets a held copy's durability, 1 to its most, fractions and all: `{id, character, slot, previous, durability, max_durability}` |
| `weapons.abs_add({id, amount, character, slot})` | adds ABS (or takes it, with a negative amount; not 0), staying 0 to what the next level takes; the weapon doesn't level up by itself: `{id, character, slot, level, previous_abs, abs, abs_max, added, ready}` |
| `weapons.stats_set({id, character, slot, ...})` | sets any of a held copy's `attack` (1 to its `attack_max`), `endurance` and `speed` (0 to 99), `magic` (0 to its `magic_max`), `durability` (its most, 1 to 99: the durability left is kept, cut to a lower most), `elements` and `families` (by name, 0 to 99), retail's caps; what isn't given stays as it is: `{id, previous, weapon}`, the copy before and after |

A held copy is named by `character` and `slot` (0 to 9) together, or by `character` alone (their copy of the weapon, the one in
hand first), or by neither (the first character holding one). A broken weapon, which a break leaves in a character's hand and
Repair Powder mends, is the game's to give and change: the weapon calls refuse it; a starting weapon, which retail's trap gates
leave alone, may be changed. A call changes only what it names: a pack's weapon past a cap, or durability worn below 1, stays so
until a call sets that value. The element a weapon strikes with is the player's choice (the dungeon's ring, the weapon menu): it
stays while the weapon and its attachments still give it, else none, and a weapon that must have one (Ruby's, the guns) takes its
strongest, as the weapon menu does. In a dungeon the weapon in hand follows a change at once, its hits' element and values too; its
swing's colour and effect follow from the next time the character is loaded (a floor, a character change).

A character's life and water are read where their gauges are headed: damage drains a gauge over some frames, and a character
whose life is headed to 0 counts as knocked out. `heal`, `set`, `thirst_set` and `status_remove` refuse a character knocked out
(`"failed"`): reviving is the game's own. Ailments are the dungeon's: the game clears them as the party leaves one, and `stamina`
is the Stamina Drink's help. Freeze and stamina last a time, which stops once neither is left.

Quests are the quest documents' (docs/QUEST_FRAMEWORK.md): stages and numbers. A quest's `status` follows its stages:
`registered` at its first, `completed` at its last, `active` between (as `game.quest.started` is sent as a quest leaves its
first). A pack changes only its own quests, those whose ID is its own namespace (`<its ID>:...`), and reads any. A stage
changed sends `game.quest.stage_changed` as the quest's own steps do. After `start` and `advance` every quest's rules apply at once,
as after a quest's choice, so another quest whose rule now holds moves on too, as it would at the next talk. A pack's ID owns quests
only where it can be a quest's namespace (lower-case letters, digits and `_`).

A notice shows in the game's own windows, drawn by the game's window code: in a dungeon the message window at the bottom right, where
the floor's hints and warnings show, and in a town (an interior too) the system message window at the bottom, where "Got the Bread"
shows. It's wrapped to three rows (a word too long for a row broken), a longer one's last ending in "...", and a character the game's
font lacks shows as `?`. One
shows at a time, in the order queued, while the player walks freely and the game's own message isn't in that window (a menu, a talk,
an event or the game's message holds it back); its time counts down only while it shows. The same text queued again replaces the
one waiting, its time started again, and leaves the one showing as it is. A notice can be queued before play (a main script's first
run): it shows once a town or a dungeon is played. Notices are the game's, not a save's: one queued and not yet shown is still shown
after loading another save. Showing one leaves the game's random numbers as they are.

A pack's question is asked as the game asks its own, through the dialog framework (docs/DIALOG_FRAMEWORK.md, "A pack's script's
question") in a window set up as the game's: a town's or an interior's choice prompt, the paper window over the player, and in a
dungeon an event's window, in the middle of the screen. Its title (and subtitle) is the window's text, its options the rows under it,
the hand on one and the others dimmed; the option the hand is on shows its subtitle and lines in the help window at the bottom right,
the tones in the game's text colours (good green, bad yellow, dim grey, gold gold). Up and Down move, Cross takes; Circle backs out
where `cancel` lets it; the mouse works it as it works a villager's conversation. It waits until the player walks freely in a town, an interior or a dungeon (as a quest's steps run), and holds
play while it's up: a dungeon as the pause holds it (monsters, effects, wind and the play time), a town or an interior as its system
messages do (the player's controls), its clock and play time waiting too. One question at a time, every pack's together; one asked
after another was taken back follows it. Its title, subtitle and options take the window's ten rows at most (`"invalid_argument"`; asked as the game starts, before its
font is there, it's checked as it opens, and a subtitle that won't fit is left out).
Like notices, a question is the game's, not a save's: one waiting is still asked after loading another save. It goes with its pack's
scripts.

A pack's actions are its own keys for its own things (a map, a quick spell). Each is listed under the pack on the Options' Mods page,
where the player rebinds it as the Bindings page does (a key or mouse button replaces its keys and mouse buttons, a gamepad button its
gamepad buttons, so each kind stays); that choice is kept in config.json
(`input.pack_bindings`, docs/PC.md) and wins over the pack's keys, which are only its defaults. A pack's default can't be a key the
game's own bindings use as it binds (the player's keys as they've set them, and those that give the cursor back), so a pack never makes E both use an item and do its own
thing; the player may choose such a key on purpose, and the Mods page shows it "(shared)". The game still sees every key: an action
takes nothing from it. Presses count only while the player walks freely in a town or a dungeon, as a quest's steps run (no menu, talk,
event, name entry, fishing or game over); one made elsewhere is thrown away, and a key held as a menu closes is no press. They count
from the window's own key-downs, so a tap shorter than a tick isn't lost; binding an action again as it was keeps a press not yet
taken. The Mods page shows the actions bound as the Options screen opens. Only the actions of the active context count: the top of the
context stack, or `"default"` with it empty; while another is on top, `state` says `down = false` and `consume` throws presses away. A
pack's actions and contexts go with it if its scripts are suspended.

A pack's bars and lines show in a column at the top left: in a dungeon under the status block, moving with it as it slides in and
shakes, and in a town (an interior too) as high as that block's top, while the player walks. Bars come first, each its label in the
game's lettering, the HUD's own gauge (the frame HP's is drawn in) and how full it is in hundredths, the gauges lined up after the
widest label; then the lines. A boss bar is wide at the bottom middle, its label over it, filled in the lock-on gauge's red. They're
the game's scenes `game:script_hud` and `game:boss_bar` (docs/UI_FRAMEWORK.md), in the order they were registered, one changed in its
place; a character the game's font lacks shows as `?`. In a dungeon they're hidden with the status block, as the game hides it for a
floor's title and its menu, and fade in as it slides in. A pack's bars, lines and values go if its scripts are suspended. Like notices,
they're the game's, not a save's: they stay as they are when
another save is loaded, so a script sets them again on `game.save.loaded` and `game.session.new_game` where they depend on the save.

A pack's own HUD scene (a `ui_scene` with a `hud` field, docs/UI_FRAMEWORK.md) shows the values `ui.hud_set` sets by name,
`{"script_value": "<pack>:<name>"}`, in a text's `args` and as a progress bar's `value` or `max`, read again each tick; a value not
yet set is empty text, or 0. A scene may show any pack's values; a script sets only its own pack's.

Sound effects' numbers are the game's table's (`SndSePlay`); those from 100 to 499 are the area's, the chapter's and the
voices' own, so one number sounds different from place to place, and those tables are short: a number past the end of the one in
use, or an empty row of any, names no sound and isn't played.

`party.set_active` changes characters as the party ring does (Select). It fails (`"failed"`) where the ring would refuse:
- outside a dungeon;
- while the character being played is in the middle of an attack or other action;
- in a part of a floor that keeps the party as it is;
- with Osmond on ground he can't be changed on;
- where `id` hasn't joined, or is knocked out.

The game makes the change at the start of its next frame of play, before the player moves: the character is loaded as for the
ring, with the change's flash. Until then `party.active` and `player.get` answer the character before. `game.party.active_changed`
says when the change is made, and the player's own changes send it too; a dungeon event's own change of character
doesn't. A change asked and not yet made is called off by asking
for the character being played, and is dropped where the dungeon is left first or the game would refuse it by then.

The names and shapes are Jeffie's API's (its `tools/modapi`), with these differences (what stands for each of his operations this
game has no call of the name for, docs/MOONFACTORY.md):

- **Ours alone:** `items.count`, `world.number_get` and `world.number_set`; `player.get` taking a `character`, and its
  `ailments`.
- **Characters and the party:** `characters.get` takes `{id}` only (his also a bare string) and answers the six playable characters
  (his also enemy definitions and spawned monsters: not yet ours); `party.set_active`'s refusals are the party ring's, so a frozen
  character may be changed (his refuses one frozen in place), and its change is made at the start of the next frame;
  `game.party.active_changed` is sent for every change, the player's too (his only for a call's), with `source` and `pack` (his
  `source_mod`) and no `changed`.
- **Shops, dungeons, the save:** `shops.get` takes `{id}` or `{shop_no}` only (his also a bare number or string), shop IDs
  as documents name them (his `chronicle:shop:<n>`), items by ID (no `item_no`), adds `keeper`, and needs a save being played
  (the goods' conditions read it); `dungeons.get` takes `{id}` only and answers the game's seven, `native_id`, `floor_count`,
  `deepest_floor_reached` and `started` (no `name`, added floors or floor list); `dungeons.set_seed` as his (the same floor only as
  `floor_generating`'s notes say, and no floor rebuilt for being uncrossable), but for the next random floor built (his:
  built for the first time; here every visit builds a floor anew), forgotten at the title and as a save loads, and given
  before the hook (his `game.dungeon.generating` is `vanilla:dungeon.floor_generating` here, whose handlers set the seed of the
  floor being built themselves, as no call is made from a hook's handler); `dungeons.set_modifiers` and `set_layout` as his but
  within the game's own tables (16 rooms in its 20 by 20 grid, 15 monsters, 24 box slots; his grid widens to 96), `chest_value`
  only 0 (no Gilda in the game's boxes), a layout the grid can't hold building to the game's shape, a pack's taken away as its
  scripts are suspended (his as it unloads); `save.slot_id` has no `slot_generation` (a
  pack's `game.save` store goes with its save), and loading the autosave leaves the slot nil where his keeps the last.
- **Quests:** on quest documents' stages and numbers, not registered objectives: `quests.get` reads any quest (his only the
  pack's own) and returns `stage`, `stages` and `vars` (no `title`, `description`, `objectives` or `rewards`) and needs a save
  being played; `start` takes a `stage`, and `advance` names one of the quest's numbers, with no target (the quest's rules decide
  what follows), and works at any stage but the last (his only while active); no `quests.register` (quest documents) and no
  `objective_advanced` or `completed` events (`game.quest.stage_changed`).
- **Notices:** `ui.notify` shows in a town's system message window too (his an overlay line outside a dungeon); no `icon` (the
  status badges, a pack's picture) and no `manager_open` (there's no mod manager in the game); at most four held, the one showing
  among them, a fifth refused (`"failed"`); braces refused (the game's text reads them as codes).
- **Questions:** `ui.choice_open` is asked in the game's own question window, the options as its rows and an option's subtitle and
  lines in the help window (his cards side by side); it opens in towns and interiors as in dungeons whatever `town` says (his only with
  `town = true`), and holds the town as its system messages do (his lets the town go on); every pack's scripts hear
  `game.ui.choice_made`, with `pack` and `cancelled` (his only the asker's, `cancelled` alone). The mouse works it as it works a
  villager's conversation.
- **Boss cards:** `ui.boss_card` is lettered as the game's own boss captions (white, the bosses' name font, the kicker above the name and
  the epithet under it, at the captions' place at the bottom of the screen) where his has letterbox bars, a red kicker and a gold name;
  as his, in a dungeon only and one at a time; it waits for free play, as a question does, and holds play while it shows.
- **Input:** `input.bind` takes a `label`, its keys are only defaults (the player rebinds them on the Mods page, and `player_chosen`
  says so), and it refuses a key the game's bindings use (his binds any key but Escape); actions count only in free play (his in any
  phase); `axis` reads the triggers as the buttons the game takes them as, 0 or 1 (his 0 to 1); `consume` can be made in any phase (his
  the input phase). No `block_native` or `wheel_mode_set` yet: they'd change the game's own pad read and camera.
- **The HUD:** `render.bar_register` and `layer_register` draw a bar as the HUD's own gauge and a line in the game's lettering, in a
  town too (his overlay lines outside a dungeon); a bar takes `color` and `where`, and its result no `text`; labels and lines are any
  UTF-8 without control characters or braces, counted in characters (his ASCII letters, digits and a few signs); ids 1 to 32 of
  `a-z`, `0-9` and `_`; one boss bar at a time, another refused (`"failed"`); twelve in all, as his code allows, ids not shared with
  his `debug.overlay_register` (not ours). `ui.hud_set` and a scene's `script_value` are ours alone.
- **Sound:** `audio.se_play`'s numbers stop at 2,799, the table's size (his 4,095), and it can be made in a menu.
- **Ailments and water:** `status_remove` takes Dark Cloud's five and any character in the party (his the one being played) and
  refuses one knocked out; it returns the `ailments` left and no `duration_frames`. `thirst_set` sends no `game.player.thirst_changed`
  and returns no `drain_per_frame`, `source`, `reason` or `frame`; there's no `thirst_get` (`player.get` has the water).
- **Entities:** a monster's handle is the number every enemy event's `enemy` and `enemies.*` give (his a string, `chronicle:monster:<slot>:<generation>`;
  `{id = handle}` is taken as his is), and `entities.query`'s `id` is that handle (his a slot label beside an `entity_id`); a record
  adds `species`, `state`, poise and `in_play`, and lists monsters held out of play too (his the awake ones), and no `definition`,
  timers or `mod_owned`; `get`'s status is `alive` or `expired` (no `dead`: a defeated monster's handle answers no more at once).
  `set_stats` takes `reward_money` to the wallet's 65,535 and `drop_item` by ID, refused for the floor's exit key's carrier, without
  `damage_scale`, `hit_reach`, `hit_share` or `vulnerable` (rules and scripts on the combat hooks do these); `knockback` is scaled by
  the species' knockback and refused for a held monster; both can be made in any phase as the `enemies.*` calls can (his in the
  simulation). `physics.query` as his. No `entities.spawn`, `despawn`, `script_int_set` or `set_active_limit` (a pack adds
  species and floors: docs/ENEMIES.md). `tint` and `scale_set` as his, but for the handle, a tint's `{entity, color, frames}` and a scale
  owned by the calling pack (his by the calling mod). `combat.damage` waits for the
  monster's next tick (his answers at once with `hp_before`, `hp_after`, `blocked` and `death_queued`): it answers what waits and the
  monster's life now, and the hit's events tell what it did; no formula runs on it (rules and scripts on `vanilla:combat.monster_damage`
  see blows only). `combat.status_add` takes `slow` and `stop`, retail's own, as retail's take them (a slow refused under another
  status); no `haste`. `effects.burst` has no `smoke` (MoonMod's is a smoke its bomb effect gained; the game's bomb has none of its
  own), a `heal` plays round the character being played as retail's does, it plays only under the player's control, and a pack plays
  at most 4 a tick.
- **`api.supports`** answers any name, `supported` false for one it doesn't offer (Jeffie's fails a name outside his catalogue),
  names events, hooks and attached scripts' handlers too, and adds `kind`; `api.list` lists this game's calls, events, hooks and
  handlers, not a catalogue of both games', its call records without Jeffie's `framework_api_major` and `domain_api_major`, the
  others without `domain`, `operation`, `phase` and `permission` (his list holds only operations), and a runtime call's
  `permission` is `game.read` (his empty); no `api.call` (every call is made by its own name).
- **`world.transition`** goes only where the world map offers, from a town's ground, as its Move menu does: not from a dungeon
  (retail leaves one by its escape, its floor select or its way back), to a field, or to a floor a pack registered; its answer has
  no map numbers.
- **One ID scheme:** items only by ID, never by number (`item_no`); `world.get`'s `dungeon` as its ID, its `context` `"town"`
  (Jeffie's `"georama"`), and no area or map numbers yet.
- **The bag's items only** in `items.*` for now: weapons and attachments are refused (`invalid_argument`), where Jeffie's take
  attachments; no `remaining_capacity`.
- **Weapons:** by ID only (no `item_no`), elements and families by name (Jeffie's `elem` and `vs_monster` lists); a copy named
  by `character` and `slot` as his, or by neither; a weapon given isn't equipped (the hand always holds one), and no `requested`
  or `equipped` in what `give` returns; `durability_set` from 1 (his from 0: 0 doesn't break a weapon, which only wear does);
  `abs_add` stays within what the next level takes (his up to 32,767); `stats_set` within retail's caps (his 0 to 32,767), keeping
  the durability left as a new most is set, as retail's trap gates do (his keeps its share), keeping the element chosen where his
  works out the strongest, and no `flags`; `give` names a character as his but refuses one who isn't the owner; `get` returns the
  definition flat (his nests `stats` and `stat_caps`); no `weapons.list`, `upgrade` or `definition_set` (weapons documents).
- **Stricter, for the save's sake:** `player.set` and `heal` refuse a character knocked out and `set` takes life from 1 (Jeffie's
  from 0); map flags start at 1 (0 isn't one); a call without a save fails as `phase_violation` (Jeffie's `failed`), and one
  that changes the save needs the player walking freely.

### Text the player reads

Every text a call shows the player (a notice, a question and its options and lines, a boss's card, a bar's label, a HUD line or
value, an action's label on the Mods page) is a string, shown as it is, or a table naming one of the packs' strings, shown in the
player's language:

```lua
game.ui.notify({ message = { key = "bakery.fresh_bread", text = "Fresh bread: %1 loaves", args = { 3 } } })
```

- **`key`**: 1 to 128 of ASCII letters, digits, `.`, `_` and `-`: a string of the packs' `lang/<language>.json` files
  (`en_gb`, `fr_fr`, `de_de`, `it_it`, `es_es`; docs/LOCALIZATION.md) or the game's, best under the pack's ID
  (`bakery.fresh_bread`). The player's language's string is shown.
- **`text`**: shown where the player's language has no string for the key, an empty one, or one that isn't plain text (control
  characters or braces); without it, the key itself. One of `key` and `text` at least.
- **`args`**: up to 9, each a string (plain text, up to 4,096 bytes) or a finite number (a whole one below 10^15 without a point: `3`, `2.5`;
  larger ones as `1e+15`).
  Each `%1` to `%9` in the text is the argument of that place; a `%` before anything else, or before a number past the arguments
  given, stays as it is (there's no escape for it).
- **Limits** are the field's, in bytes or characters as its row says: a string, or `text`, past them is refused as before; a
  translation or arguments that make the text longer cut it at the last whole character within them.
- **Found once,** as the call is made: a bar's label, a HUD line or value, an action's label keeps the language it was set in until
  it's set again.
- Nothing else goes in the table, but a question's line's `tone`.

## State in saves

Each pack has a store of its own, kept in the save (`chronicle.dat` beside its `save.dat`): written as the game saves, read back
as a save loads; a new game, or a save made without it, starts every store empty. A pack switched off keeps its store in the
save, to find again when it's switched on.

A save being played is one loaded, or a new game, from then until the title: its stores are there from the moment it loads, while the
title is still on the screen, so a `game.save.loaded` handler can read and move them. (A developer's `--jump` into a town or a
dungeon without `load` plays a save whose stores start empty.)

| Call | Does |
|---|---|
| `save.get(key)` | a copy of the value kept under `key` (1 to 128 bytes of UTF-8 text), or `nil`; with no save being played, `nil` |
| `save.set(key, value)` | keeps a copy of `value`: true or false, a finite number, a UTF-8 string, or a table that is a list (keys 1 to n, nothing else, no hole) or has string keys only, at most 32 tables deep; anything else raises an error. `nil` takes the key away. A store holds about 128 KiB as JSON (`"failed"` past it). Needs a save being played |
| `save.version()` | the store's version, 0 at first (and with no save being played) |
| `save.migrate({from_version, to_version, set, delete})` | moves the store from its version to the next (`to_version` must be one more): `delete`'s keys (a list) taken away, then `set`'s (a table) set, all or none; a key in both is refused. `{migrated, version}`, `migrated` false where the store is there already, and `"failed"` where it's at another version. Needs a save being played |

A store arrives with its save, so a script moves it up as the save loads: in its `game.save.loaded` handler, one `save.migrate` a
version until `save.version()` is the script's own.

Each pack also has a store for the player, across every save (what a player has seen, a choice they made once): `save.profile_get(key)`
and `save.profile_set(key, value)`, keys and values as `save.get` and `save.set` take them, about 32 KiB a pack, there from the
start of the game, on the title too. It's kept in the save folder's `script_profile.json`, read as the game starts and written as
the game builds a save (the save screen opening, a town's autosave) and as it closes, where a call changed it since; never by
the call itself, so a crash loses what changed since. A file that can't be read is set aside (`script_profile.json.unreadable`,
said in the mod report) and the stores start empty; a pack's store in it that can't be read is kept as it is, and the pack can't
change it. A hook's handler keeps nothing in it, as it changes nothing in the save. A pack switched off keeps its store in the file; a pack
whose store there can't be read gets `nil` for every key. It has no version of its own: a key of the pack's says what it holds.

These are Jeffie's API's, with these differences:

- His store is a file of the mod's own, written at each `save.set` and shared by every save; ours goes in the save, so a store
  follows its save as the player saves and loads, and a new game starts it empty.
- His store's version is read at the reserved key `__moonmod_schema_version`; ours with `save.version()`.
- His `save.migrate` runs only as the mod loads, and answers `{migrated = true, from_version, to_version}`; ours runs while a save
  is played (a store comes with its save) and answers `{migrated, version}`.
- A value that can't be kept is an `"invalid_argument"` in his; ours raises the error, saying why. A store past its size is his
  `"invalid_argument"`, ours `"failed"`.
- A table must come back as it went in, so a list with a hole, or with names too, is refused, as is a key or a string that isn't
  UTF-8 text.
- `save.set(key, nil)` takes the key away (a store loaded past its size only shrinks); `save.get` gives `nil` with no save being
  played.

## Scripts attached to things

As Papyrus attaches a script to a form, or Godot one to a node, a pack attaches a script to things: items, monster species,
dungeons, towns, villagers or fish. The script is a type; each thing it's attached to gets its own instance, `self`, and the game
calls the script's handlers for that thing's events, and its `decide_` handlers as it makes a decision about that thing. A script
names no IDs itself, and nothing runs for a thing no script is attached to.

```lua
-- scripts/bread.luau, in a pack
local Bread = {}

-- The properties the script declares, with their defaults, whose types they fix: number, string or true/false.
Bread.properties = { heal = 20 }

-- A handler: the thing's event, called on its self with the event's payload.
function Bread:on_used(event)
    game.player.heal({ amount = self.heal, character = event.character })
end

-- A decide_ handler: a decision about the thing, called on its self with the hook's fields as the game decides.
function Bread:decide_price(fields: ShopPriceFields)
    if fields.side == "sell" then
        fields.price = fields.price * 2
    end
end

return Bread
```

`gameplay/scripts/<namespace>.<name>.json`, kind `script_attach`, named for its ID as hook rules are (schema
`tools/datapacks/schema/script_attach.schema.json`):

```json
{
  "schema_version": 2, "kind": "script_attach", "id": "mypack:bread_heals",
  "of": "item", "things": ["vanilla:bread", "#mypack:breads"],
  "script": "scripts/bread.luau", "properties": { "heal": 40 }
}
```

- `of`: `item`, `species` (or `monster`, the same), `dungeon`, `town` (the five with villagers, whose events name them), `villager` or `fish`; `things`:
  their IDs, or tags of items, species and fish. A villager has no ID yet: they're their town's ID, `/` and the dialog framework's
  number for them in that town, from 0 to 15 (`vanilla:norune/3`; docs/DIALOG_FRAMEWORK.md). A thing nothing loaded has, or tags
  that name nothing, refuse the document.
- `script`: one of the attaching pack's own, under its `scripts/`, not its main script. As the game starts, after every pack's
  main script, it runs once for the pack, however many documents attach it (again only after an attach of it failed), within a
  main script's time and as any script is (an error, or running past its time, attaches nothing), and returns its table (as
  above). Its top level can't subscribe to
  events: its handlers hear its things'.
- `properties`: values for properties the script declares, each of the type of its default; one it doesn't declare, or of
  another type, refuses the document.
- `self` is a table made per thing: `self.id` (the thing's ID, which no property hides), the properties (the document's over the
  script's defaults), and
  anything the script keeps on it, for the session; the script's table is behind it, so `self:helper()` calls the script's
  own functions.
- A document that can't be used, or a script that doesn't compile, stops with an error, returns no table or has none of its
  kind's handlers, is reported (the mod report) and attaches nothing. A pack whose main script failed attaches nothing.

| `of` | Handlers, and the event each hears for its thing |
|---|---|
| `item` | `on_picked_up` (`game.item_picked_up`), `on_used` (`game.item_used`) |
| `species` | `on_spawned` (`game.enemy_spawned`), `on_hit` (`game.enemy_hit`), `on_defeated` (`game.enemy_defeated`) |
| `dungeon` | `on_entered` (`game.scene.entered`), `on_generated` (`game.dungeon.generated`), `on_floor_entered` (`game.dungeon.floor_entered`) |
| `town` | `on_entered` (`game.scene.entered`), `on_talk` (`game.npc.talk`), `on_event_started` (`game.town.event_started`) |
| `villager` | `on_talk` (`game.npc.talk`), `on_event_started` (`game.town.event_started`, an event about them) |
| `fish` | `on_caught` (`game.fishing.caught`), `on_lost` (`game.fishing.lost`) |

A handler gets the event's payload, as a subscription does, in the attaching pack's turn and time; several scripts attached to
one thing all hear it, in the packs' load order. An attached handler counts as a listener: the event's hook has its handler only
while one is attached or subscribed. `tools/datapacks/script_api.json` lists the handlers with the calls and events.

A `decide_` handler is `decide_` and a hook's name (below, "Hooks"): it takes part in the hook's decisions about its thing as a
`game.hooks.add` handler does, at once as the game decides, with the thing's `self` and the hook's fields, held to the same rules
(2 ms a call within the pack's hook time, no waiting or changing the save, its outputs checked by the hook). One that fails, or
leaves what the hook refuses, is switched off for that thing for the session, said in the mod report; the script's other things
go on (where several decisions ran on one decision of the game's and the hook refused what they left, only the last to change the
field it refused; nothing they left is kept that time, as for any handler). A pack's `decide_` handlers of one kind on one hook are one
handler the hook knows, at priority 0, which finds the thing's in one lookup: they run after the `game.hooks.add` handlers of
priority 0 and higher that packs' main scripts add, and before those added later at 0 or below it; attached to a thing, they cost
each of the hook's decisions that lookup.

| `of` | `decide_` handlers (the hook each takes part in: docs/HOOKS.md) |
|---|---|
| `item` | `decide_pickup` (`item.pickup`), `decide_use` (`item.use`), `decide_use_amount` (`item.use_amount`), `decide_price` (`shop.price`) |
| `species` | `decide_spawn` (`enemy.spawn`), `decide_monster_damage` (`combat.monster_damage`), `decide_player_damage` (`combat.player_damage`, a hit by one of the species), `decide_monster_killed` (`combat.monster_killed`), `decide_drops` (`enemy.drops`) |
| `dungeon` | `decide_floor_generating` (`dungeon.floor_generating`), `decide_chest_fill` (`dungeon.chest_fill`), `decide_floor_limit` (`dungeon.floor_limit`) |
| `town` | `decide_talk` (`dialog.talk`), `decide_talk_line` (`dialog.talk_line`), `decide_event_start` (`town.event_start`), `decide_place` (`georama.place`), `decide_part_allowed` (`georama.part_allowed`) |
| `villager` | `decide_talk`, `decide_talk_line`, `decide_event_start`, as a town's, for that villager |
| `fish` | `decide_catch` (`fishing.catch`) |

The thing is the one the hook's field names as the decision reaches the pack: where a handler before it changed that field (a
spawn's species), the new one's.

## Hooks

A hook is a place where the game makes a decision (docs/HOOKS.md): a hit's damage, what a death drops, a box's item, whether a
monster dies or a villager talks. A pack's `hook_rule` documents adjust a value hook by a fixed rule; a script's handler can
decide anything a rule can, with code, and take part in an event before it happens:

```lua
-- Toan's hits on Dran do double damage once story flag 120 is set.
game.hooks.add("vanilla:combat.monster_damage", function(hit: CombatMonsterDamageFields)
    local flag = game.world.story_flag_get({ id = 120 })
    if hit.species == "vanilla:dran" and hit.character == "toan" and flag and flag.value then
        hit.damage = hit.damage * 2
    end
end, { priority = 10 })

-- No one leaves Norune by the world map until story flag 300 is set.
game.hooks.add("vanilla:world.map_jump", function(jump: WorldMapJumpFields)
    local flag = game.world.story_flag_get({ id = 300 })
    if jump.reason == "world_map" and jump.can_cancel and not (flag and flag.value) then
        jump.cancelled = true
    end
end)
```

| Call | Does |
|---|---|
| `hooks.add(hook, handler, {priority}?)` | adds a handler on a hook, by its ID; returns a token. `priority`: -1000 to 1000, 0 if left out |
| `hooks.remove(token)` | takes the handler away |

- The handler is called at once, as the game decides, with a table of the hook's fields (docs/HOOKS.md lists each hook's): a
  number, or text for words and IDs. What it leaves in the outputs is kept, checked as a rule's changes are (an ID nothing
  loaded has, or a number that isn't one, switches the handler off); changing an input does nothing.
- Handlers, scripts' and rules' alike, run highest priority first, then in the order added; each sees what the one before it
  left. The game's own checks come after them all (each hook says what it keeps in range).
- Every value hook takes scripts' handlers. So does every event a before handler takes part in: `combat.monster_killed`,
  `enemy.spawn`, `item.pickup`, `item.use`, `dialog.talk`, `world.map_jump`, `town.event_start` and `fishing.catch`. On an event
  the handler is a before handler: it sees `cancelled` too (an event that can be cancelled), and may set it, or set it back where
  an earlier handler set it (the last word wins), and change what the event lets a before handler change. The event's own checks
  of what its before handlers left come after (docs/HOOKS.md: a cancel the event doesn't take, such as a boss's death or a story
  spawn's, a map the world map doesn't offer, an item that doesn't fit the box, are each refused there; the kill's, the spawn's
  and the event start's refusals are said in the mod report, the others in the log). An event's `can_cancel` and `can_change`,
  where it has them, say beforehand what it takes. What happened is heard after, as an event (`game.events.subscribe`); the
  notices (`dungeon.floor_generated`, `fishing.lost`) take no handler.
- Words and IDs are text, `none` where there's none; true-or-false fields (`interior`, `can_cancel`...) are booleans.
- A list is a list of tables: `vanilla:shop.stock`'s `goods`, each `{item = "vanilla:bread", price = 30}` (a price of -1 is the
  item's own). A handler may change a row, add or take away rows (`table.insert`, `table.remove`), or leave another list; what it
  leaves must be a list (keys 1 to n, no hole) of tables with those fields only, of their types, and then pass the hook's checks
  (`shop.stock`: at most 60 goods, items loaded, not a save's placeholder for a missing one, prices whole numbers from -1 to
  32,767), or none of it is kept and the handler is switched off, as for any output the hook refuses. It sees only goods the
  board would take, and an empty list empties the shop.
- The game waits on the handler, so it has 2 ms each call. It can't wait (`game.runtime.wait`) or change the save (calls that
  do return `"phase_violation"`); it may read anything.
- A pack's hook handlers have 8 ms together each tick, a backstop against a stall: once that's spent, the pack's handlers are
  skipped until the next tick, so the game decides without them, even partway through a run of decisions (a shop's board
  priced, a floor's boxes filled: some with the pack's say, the rest without). A handler cut short as it runs out changes
  nothing. That's reported, once a session, and counts no overrun.
- A handler stopped for its 2 ms changes nothing and counts as an overrun (3 within 600 ticks suspends the pack). One that
  raises an error, or leaves an output of the wrong type (text for a number) or one the hook refuses, changes nothing (none of
  its outputs is kept), is reported and is switched off for the session.
- A hook reached while a script runs (a call of a script's that leads the game to a decision) skips scripts' handlers: the VM
  runs one script at a time. Rules and the game's own handlers still run, unless it's the hook already running (a handler
  running its own hook again reaches no handler, as docs/HOOKS.md says).

Jeffie's API has no handler of this kind: its `combat.register_formula` and `combat.register_player_formula` are declarative
modifiers, which `hook_rule` documents are here, and `scripts.override` replaces a few of the game's own programs.

## Waiting

`game.runtime.wait(ticks)` suspends the handler (or the main script) it's called in for a whole number of ticks, 1 to
5,184,000 (a day at 60 a second), and it goes on at that tick's delivery, before the events posted since. It waits only in the
thread the game started the handler or the main script in: called in a coroutine of the script's own, a metamethod or a
library's callback, it returns `nil, message, "phase_violation"` and doesn't wait. A handler that yields any other way
(`coroutine.yield`) is stopped, and that's reported.

## Failures

A call that fails returns `nil, message, code` and changes nothing, so `assert(game.items.give({id = "vanilla:bread"}))`
raises the message. The codes are Jeffie's: `invalid_argument` (a call given what it doesn't take), `phase_violation` (a call
where or when it can't be made) and `failed` (one the game can't do now: money the party doesn't have).

A script error never stops the game. It's written to the log as `luau: <pack>/scripts/main.luau:<line>: <message>` with a
traceback, and to the mod report as a problem of the pack's (docs/DOCUMENTS.md, "What is reported"), once for each place it
happens however often it does, from at most 32 places a pack (an error raised with no place, `error(text, 0)`, is a place for
each text). The handler stops; the pack's other handlers and every other pack's still run. `print` writes to the log as
`luau: <pack>: <text>`.

## Time and memory

Each pack's scripts may take 1 ms of a tick (a starting number, to be set again once packs show what they need). A pack's
turn ends when its time does: a script still running then is stopped, as an error naming its line ("ran past the pack's time
this tick"; a `pcall` doesn't keep it going), and the pack's handlers left wait for its next turn, a tick later. A pack whose
scripts are stopped for their time 3 times within 600 ticks is suspended for the session: its handlers, waits and queued
events dropped. A main script has 50 ms as the game starts. The stop comes within about a millisecond of the time running out, on
Windows too (a high-resolution timer; before Windows 10 1803, which has none, a step or two of the system's timer late, 16 ms each).

Every pack's scripts together take 4 ms of a tick before the rest wait: no pack's turn starts once that's spent, and the next
tick starts with the packs whose turn didn't come. A turn already started has its pack's own time, so a tick can go a pack's
time past the 4 ms; no pack's script is stopped for time another pack took.

A pack's scripts may hold 48 MB live, 64 MB counting garbage not yet collected: past 64 MB the garbage is collected, and the
script goes on if its pack is left at 48 MB or less (so its next collection comes only after it has allocated another 16);
otherwise it's stopped and its pack suspended. The VM as a whole (the game's libraries and the events' payloads too) may hold
256 MB: past seven eighths of it, the same collection comes first, and if what the packs' scripts hold together is still past
that, the pack holding the most is suspended (at once if it's the one running, else once the script running ends); the line
isn't checked again until the VM has grown by another sixteenth, or, that close to the whole, until it falls back under the line. One allocation that would take the VM past the whole is refused,
which the script sees as running out of memory, and unless it catches that, its pack is suspended. Past 4,096 handlers waiting for its turn, a pack's further events are dropped, and that's
reported.

Each pack's script time goes into the log's hitch lines, where a tick takes the game longer than a tick:
`hitch: frame 1545, a tick of 16.7 ms took the game 21.0 ms (...); of it scripts 3.2 (mypack 3.0, other 0.2)`. With
`DC_PERF_SCRIPTS=1` the log has, every 300 ticks, all packs' scripts' time a tick together, its mean and worst, and of it the packs' turns, the
hooks' handlers and the events' payloads made into tables:
`perf scripts: 300 ticks, mean 0.0203 ms, worst 0.3075 ms; turns 0.0194/0.0779, hooks 0.0007/0.1905, posts 0.0002/0.0392 (mean/worst ms)`.

The budget costs a script nothing while it lasts: a thread of the host's stops a script once its pack's time is up, so
scripts run at the VM's full speed until then. A pack's turn with something to deliver costs about 1 µs of the game's
time, and each handler about 0.3 µs more; a tick with packs' scripts but nothing to deliver, about 10 ns (a release build on
the desktop, 2026-12-26). The performance baseline's stress pack (`tools/harness/packs/script_stress`: every event heard twice, a handler
on every hook, scripts attached to things of every kind, and steady work each tick) takes about 0.016 ms a tick on average, 0.3 ms at worst, as
a scene begins (2026-12-27).

## Checking scripts in an editor

`tools/datapacks/noktus.d.luau` declares `game` and the types of every payload and hook's fields for
[luau-lsp](https://github.com/JohnnyMorganz/luau-lsp), the Luau language server (its VS Code extension, or any editor's
client), so a misspelt call, a field a call needs and isn't given, a value of the wrong type or a misspelt payload field is
underlined as it's written (a field a call doesn't take isn't: the game refuses it as the call is made, `invalid_argument`). Point
it at the file (VS Code: `"luau-lsp.types.definitionFiles": {"@noktus": "path/to/noktus.d.luau"}`) and start each script with
`--!strict`.

`game.events.subscribe` and `game.hooks.add` take any event's or hook's handler, so a handler names its payload's type itself,
each event's as its name in Pascal case with `Event` (`game.enemy_defeated`: `EnemyDefeatedEvent`), each hook's with `Fields`
(`vanilla:combat.monster_damage`: `CombatMonsterDamageFields`). The declarations don't know which fields the game takes back: a
payload is read-only (setting a field raises an error as the script runs), and of a hook's fields only its outputs (docs/SCRIPT_API.md)
are kept. An attached script's table is an `ItemScript`, `SpeciesScript`, `DungeonScript`, `TownScript`, `VillagerScript` or `FishScript`, its handlers
taking an `AttachedSelf` and the event's payload: `local Bread: ItemScript = {}` checks the handlers' names, and a script with
functions or fields of its own beside them says so as it returns instead, `return Bread :: ItemScript`:

```lua
--!strict
game.events.subscribe("game.enemy_defeated", function(e: EnemyDefeatedEvent)
    print(e.species, e.overkill)
end)
game.hooks.add("vanilla:combat.monster_damage", function(f: CombatMonsterDamageFields)
    f.damage *= 2
end)
```

A call's declared result is its failure's too, `(result?, string?, ErrorCode?)`, so a result is checked (`if flag and flag.value`)
or asserted before it's used. luau-lsp's default type solver takes `assert(game.items.give(...))` as it is; Luau's newer one
(`luau-lsp.fflags.enableNewSolver`) takes `assert` with two values only, so there `local given, why = game.items.give({id =
"vanilla:bread"})` then `assert(given, why)`.

## The sandbox

A pack's scripts share one VM with every other pack's, each pack in a thread whose globals are its own: a global a pack sets
is its own, and no pack sees another's. The libraries and `game` are read-only: `_G.x = 1`, `string.upper = nil` or
`game.events = nil` raise an error. There's no `load`, `loadstring`, `dofile`, `require`, `io` or other access to files, the
system or native code; `os` has only its time functions.
