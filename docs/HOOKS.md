# Hooks

Named places where the game makes a decision and lets mods take part (`port/src/hooks/`), after Jeffie's proposal 01. Each hook
declares what a handler sees and what it may change. The game computes its result as it always has, then the handlers adjust it,
and the game checks what they leave. With no handler a hook costs one check, so the game plays exactly as retail.

A hook is one of two kinds, after Jeffie's proposals 01 and 02:

- **A value hook** adjusts what the game decided (a hit's damage, what a death drops). Its handlers run in order, each seeing
  what the one before it left. Where the decision is a chance, the game rolls first, as it always has, and the hook comes after:
  handlers see each roll and the game's outcome and may change the outcome, never the rolls, so every roll after it stays
  the game's.
- **An event** is a happening (a monster killed). Its **before** handlers run first and may change what the event lets them
  or **cancel** it: one handler may undo an earlier one's cancel, and the last word wins. The game then checks what they
  left and either goes ahead, after which the **after** handlers hear what happened with the final values, or doesn't, and
  the **cancelled** handlers hear it. An event with nothing to change and no cancel is a **notice** (a floor built): only
  after handlers hear it.

Two things of proposal 02 aren't here yet: a reason given with a cancel, and the list of who changed an event that its after
handlers would see. A before handler changes only what its event lets it; the rest of what it sees stays the game's.

Handlers of value hooks come from a pack's `hook_rule` documents (a fixed adjustment, no script) and from scripts
(`game.hooks.add`, docs/SCRIPTING.md, "Hooks"), on every value hook (`shop.stock`'s goods as a list of tables). Events take
handlers from the game's own code (a quest's counters) and scripts' before handlers (every event but the notices); scripts hear
what happened as events. A rule naming an event is refused, and so is one naming a value hook whose value is neither a number nor
an ID (a shop's list of goods): packs change that with their documents.

## Rules

`gameplay/hooks/<namespace>.<name>.json`, kind `hook_rule`, one rule a file, named for its ID (`:` as `.`):

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:holy_vs_undead", "hook": "vanilla:combat.monster_damage",
  "if": { "element": "holy", "species": "#mypack:undead" },
  "condition": { "game_flag": 120 },
  "multiply": { "damage": 2 } }
```

- **`hook`**: which hook (below). A hook no build has refuses the rule.
- **`if`**: the hook's inputs a hit must have, each a value or a list of values; where the field's values are items or species, a
  tag (`#namespace:name`) stands for its members (docs/DOCUMENTS.md, "Tags"). Left out, it applies to every one. A value the field
  never holds (`"Toan"`, `"cold"`, an item that isn't a weapon, a `vanilla:` species the game lacks) refuses the rule; an
  item field that may hold no item takes `none`; an
  item ID or custom species ID nothing loaded has is said and left out, so a rule can name another pack's items and species, and one left with no value at all is
  refused. Numbers (a monster's `hp`, a roll) aren't matched on: they're for the game's own handlers and scripts.
  An ID-like number is the exception (a villager, a message): it's matched as a whole number, or a list of them, in its range,
  and a rule only sets it, to a whole number it may hold, never multiplying or adding to it.
- **`condition`**: a condition in the quests' vocabulary (docs/DOCUMENTS.md, "Conditions"), checked each time the hook runs. (A
  `when` beside `kind` is every document's own: packs loaded, checked at start-up.)
- **`set`, `multiply`, `add`**: the outputs it changes, applied in that order on what the rule before it left. An output that is
  an item is only set, to an item's ID or `none`; an ID nothing loaded has refuses the rule (it would have nothing to drop).
- **`priority`**: -1000 to 1000, 0 if left out. Rules run highest first, then in the packs' load order.
- **Checked by the game afterwards**: each hook says what it keeps in range (`monster_damage` never below 0; a number that isn't one
  leaves the game's; `player_damage` whole, 0 to 32,767; `enemy.drops` keeps the money to the wallet's 0 to 65,535; `enemy.spawn`
  keeps its species among the floor's loaded kinds and its stats in range).
- A rule that can't be used (no such hook, a field the hook can't match on or let change, a tag where the field takes none, a rule
  changing nothing, a `vanilla:` ID, a file not named for its ID) is reported and left out. A later pack's file of the same rule
  replaces an earlier pack's.
- A handler that fails while the game runs is switched off for the session and reported, never stopping the game. One added while
  the hook runs waits for its next run, and a handler running the same hook (the same half of an event) again reaches no
  handler.

## The hooks

`darkcloud --dump-hooks FILE` writes every hook's declaration (kind `hook_points`): its ID, kind, inputs, outputs, whether rules take it and the version
it came in; docs/MODDING.md, "What the dumps hold", gives its fields. `tools/datapacks/hooks.json` is that file, kept in step by a test; the
validator's schema for hook rules is built from it.

| Hook | Kind | Where | Inputs | Outputs |
|---|---|---|---|---|
| `vanilla:combat.monster_damage` | value | every hit on a monster, after the game's formula (`CMonstorUnit::CheckDmg`), before it's rounded up and taken from its HP | `character` (`toan` to `osmond`, or `item` for a thrown item's hit), `weapon` (the character's weapon's ID, or a tag), `element` (`fire`, `ice`, `thunder`, `wind`, `holy`, `none`), `species` (the monster's ID, or a tag), `hp`, `max_hp`, `move` (what made the hit: `combo`, `finisher`, `charged`, `special`, `shot`, `thrown`, `blast`, `trap`, or `none`; docs/COMBAT_FRAMEWORK.md, "Hits"), `step` (its combo step or charge level, 0 none), `damage` | `damage`, never below 0 |
| `vanilla:combat.enemy_poise` | value | every hit that does damage to a monster whose species has poise and that it lives through, as the hit lands, before its poise damage comes off the meter (docs/COMBAT_FRAMEWORK.md, "Poise"); not one held (downed or staggered) | `character` (`toan` to `osmond`, or `item`), `weapon`, `species` (or a tag), `slot`, `move`, `step` (as `monster_damage`'s), `poise` (the meter before the hit), `max_poise`, `damage` (the hit's poise damage: its own, or the rules' for a thrown item, a blast or a trap) | `damage`, 0 to 1,000 |
| `vanilla:combat.monster_killed` | event, cancellable | a monster's HP has come to 0, by a hit (`CMonstorUnit::CheckDmg`), its poison or a script's damage (`combat.damage`), before the game counts the kill and runs its death program; after handlers hear it once counted | `slot` (0 to 15), `source` (`hit`, `poison` or `script`), `character` (`toan` to `osmond`, `item`, or `none` for poison and a script's damage), `weapon`, `element`, `species`, `max_hp`, `overkill` (how much more the blow did than the HP left), `hp`, `can_cancel` (whether a cancel stands, below) | before: `hp`, the HP a cancelled kill leaves (1 to `max_hp`; 1 if not given) |
| `vanilla:combat.player_damage` | value | every hit of kind 2, 3 or 4 that lands on the active character (`BtCheckDamageProc`), after the game's formula and the landing's roll and before the damage is taken from HP and the reaction chosen: a monster's blow or shot, a bomb, a box's trap | `character` (`toan` to `osmond`), `hp` (what the hit is taken from: where a moving gauge is headed), `max_hp`, `slot` (the monster's, 0 to 15; -1 none), `species` (the monster's ID, or a tag), `source` (`blow`, `shot`, `other`), `hit_kind` (`knockdown`, `flinch`, `brief`), `guard` (`open` or `guarded`), `formula` (`defense`, or `half` for a hit that takes half the max HP), `attack` (the record's), `defense` (the character's, doubled under Stamina), `incoming` (what an open hit takes), `roll` (the landing's, 0 to 99), `move` (`attack` a monster's blow, `shot`, `blast`, `trap`, or `none`), `action` (the monster's action its attack is live in, its key table's number; -1 none), `point` (the frame its attack rides on, `none`), `poise` (the hit's poise damage, its description's: docs/COMBAT_FRAMEWORK.md, "Hits"), `armor` (the armour the character's action gives now: docs/COMBAT_FRAMEWORK.md, "Armour"), `stance` (`armored` while an armour window is live, else `open`), `stamina` (the action gauge before the hit), `guard_ticks` (ticks since the guard began to rise, 0 with none up), `guard_timing` (`perfect` within the rules' `perfect_guard`, `held`, or `none` for an open hit: docs/COMBAT_FRAMEWORK.md, "Guard"), `damage` (`incoming`; 0 when guarded), `reaction`, `refill`, `immunity`, `stamina_cost`, `attacker_poise` (as they stand: `retail`, `full` (`keep` for a guarded hit with stamina damage), 20, a guarded hit's stamina damage else 0, 0) | `damage`, rounded, 0 to 32,767; `reaction` (`retail`, or `none`: an open hit that leaves the character standing is taken without a reaction, its action carrying on); `refill` (`full`, the gauge filled to 100 as retail's hit does, or `keep`); `immunity` (ticks no other hit lands after a hit taken without a reaction, 10 to 600); `stamina_cost` (taken from the gauge after the refill, 0 to 1,000: a guarded hit costing more than the gauge holds breaks the guard); `attacker_poise` (poise damage dealt back to the monster, through its meter, 0 to 1,000) |
| `vanilla:shop.price` | value | what an item costs (`buy`) or fetches (`sell`) in the shop being visited, as the shop shows and charges it (`GetItemMoney`) | `shop`, `shop_no`, `keeper`, `item` (its ID, or a tag), `side` (`buy` or `sell`), `price` (the game's: a stock entry's own for buying, else the item's) | `price`, rounded, 0 to 32,767 |
| `vanilla:shop.stock` | value, no rules | what a shop sells, each time its board is filled (`shop::BeginVisit`: as it opens, and after a deal settled on the board), after its documents and their conditions | `shop` (its ID), `shop_no` (0 to 17; -1 a pack's), `keeper`, `goods` | `goods` (items, each with its price in the shop or -1 for its own; an item's first price is every copy's): at most 60, items no pack has left out, prices 0 to 32,767 |
| `vanilla:dungeon.floor_generating` | value | a random floor about to be built (`CDungeonMap::buildRandomMap`), after the game has drawn its seed and before it seeds the random numbers with it | `dungeon` (its ID), `floor` (from 1), `seed` (the game's, 0 to 21,474, or one a script kept with `game.dungeons.set_seed`) | `seed`, rounded, 0 to 2,147,483,647 |
| `vanilla:dungeon.chest_fill` | value | each treasure box the game fills on a random floor (`CDungeonMap::buildEventData`), after all its draws and before it's set down | `dungeon`, `floor`, `side` (`front` or `back`), `index` (the box's place among the floor's, from 0), `size_roll` (0 to 100), `size` (`small` or `large`), `source` (`drawn`, or `given`: the Map and the Magical Crystal), `item` (an item's ID, or a tag), `trap` (0 none, 1 to 5) | `item` (any item; never none), `trap` (0 to 5) |
| `vanilla:dungeon.floor_limit` | value | a dungeon floor starting, once, before it's built (the floor's script, at `_SET_RES_LIMMIT_ZONE`), and the floor select's warning, asked once a floor each time it opens | `dungeon`, `floor` (from 1; a rule names floors as whole numbers), `source` (`fixed`: the script always limits this floor; `rolled`: the game's roll, `none` on most floors), `limit` (`none`, `toan` to `osmond`, `no_weapon_change`, `thirst`) | `limit` (`none`, `no_weapon_change`, `thirst`, or the game's own) |
| `vanilla:dungeon.floor_generated` | event, a notice | a random floor and its back floor built (`BtCleatRandomMap`), each told once, the floor first | `dungeon`, `floor`, `side` (`front` or `back`), `seed`, `rooms`, `boxes`, `atla`, `gate_key` (the item that opens its gate) | none |
| `vanilla:economy.gain` | value | money the game is about to give the party, worked out and not yet added (`economy::AskGain`): money picked up in a dungeon, an item sold from the bag, a deal on the shop's board that comes out ahead, the money circle, a quest's reward | `amount` (more than 0), `source` (`pickup`, `shop_sale`, `shop_deal`, `trap_circle`, `quest`) | `amount`, 0 to 65,535; the wallet still stops at its most. A script's own `game.economy.add` isn't asked, nor a deal that costs (`vanilla:economy.spend` is). A deal is asked for what it nets (its sales less its purchases); for sale prices, `vanilla:shop.price`. The game's own checks before (the shop's "too much money") and what it shows (the gold picked up, price tags, `game.shop.sold`'s prices) keep the game's amounts |
| `vanilla:economy.spend` | value | money the game is about to take from the party, worked out and not yet taken (`economy::AskSpend`): an item bought at the quick prompt, a deal on the shop's board that costs, the escape fee, a thief's hit (the monster holds what was taken), the money circle that takes, the half lost when the party is sent back, a quest's spend | `amount` (more than 0), `source` (`shop_buy`, `shop_deal`, `escape_fee`, `stolen`, `trap_circle`, `defeat`, `quest`), `held` | `amount`, 0 to the money held; never cancelled. A script's own `game.economy.spend` isn't asked. The game's own checks before (whether a purchase is affordable) and its messages keep the game's amounts; for prices, `vanilla:shop.price` |
| `vanilla:enemy.drops` | value | a death of a monster that can drop, after all the game's drop rolls and before anything is placed (`CMonstorUnit::Step`) | `slot`, `species`, `character` (who the game credits with the kill: `toan` to `osmond`, `item`, or `none` for a script's damage), `weapon`, `drop` (what the game dropped: `none`, `key`, `rare`, `attachment`, `money`), `rare_roll`, `attachment_roll`, `attachment_pick_roll`, `money_roll` (0 to 100; -1 for a roll the game didn't make), `item` (an item's ID, a tag, or `none`), `money` | `item` (any item, or `none`), `money` (rounded, 0 to 65,535) |
| `vanilla:enemy.spawn` | event, cancellable | a monster about to be placed on a dungeon floor: the floor's random monsters as it starts (`CMonstorUnit::ArrangementPos`), the back floor's and the new ones on coming back up, the debug menu's, and those a dungeon's program places (`_SET_MONSTOR_ID`); after the game has drawn its place and kind, before it takes its place; after handlers hear it once it stands on the floor | `dungeon`, `floor` (from 1), `side` (`front` or `back`), `source` (`floor`, `back_floor`, `floor_return`, `script`, `debug`), `slot` (the place it will take, 0 to 15), `species`, `drawn_species` (the game's), `event_flag` (the program its death runs; -1 none), `has_position` (whether the game gave one), `x`, `y`, `z`, `max_hp`, `defense`, `reward_exp`, `reward_money`, `can_cancel`, `can_change`, `can_move` (what the game allows, below), `remaining` (placements still to come in the same placing) | before: `species` (another of the floor's loaded kinds), `x`, `y`, `z` (where the game itself could place a monster), `max_hp` (1 to 1,000,000), `defense` and `reward_exp` (0 to 32,767), `reward_money` (0 to 65,535) |
| `vanilla:item.pickup` | event, cancellable | an item about to come into the bag from the world: one lying on a dungeon floor, one stolen from a monster, a dungeon's treasure box, a town's item box; after the game's room check; after handlers hear it once it's in the bag | `source` (`floor`, `stolen`, `chest`, `town_box`), `item`, `count` (1; a town box's own count), `dungeon` (`none` in a town), `floor` (from 1; 0 in a town), `side` (`front` or `back`), `size` (a box's, `small` or `large`; `small` for the rest), `character` (`toan` to `osmond`), `roll` (a steal's, 0 to 99; -1 for the rest), `volume` (the attachment value the game rolled, 1 to 3, as after handlers hear it; -1 before and for an item that rolls none) | before: `item`, an item that fits (below); never none |
| `vanilla:item.use` | event, cancellable | an item about to be used, once the game has found it would do something: on a character from the item menu (`ItemUseFunc`), Repair Powder or Powerup Powder on a weapon from the item menu, the weapon menu or a board, or eaten, drunk, thrown or a repair from a dungeon quick slot; after handlers hear it once its item is spent | `item`, `source` (`menu` or `quick_slot`), `action` (`use`, `eat`, `drink`, `repair`, `throw`, `level_up`), `character` (whom it's used on, a powder's weapon's owner, or who uses a quick slot: `toan` to `osmond`), `target` (`character` or `weapon`), `weapon` (the weapon, as it was before the use; `none` for the rest), `place` (`town` or `dungeon`), `stamina_cost` (what a quick slot's use takes from the action gauge as it goes ahead: the item's row's, docs/ITEM_FRAMEWORK.md "Using items"; 0 from a menu) | none: before handlers may only cancel |
| `vanilla:dialog.talk` | event, cancellable | a villager's talk about to start, as Cross is pressed at them or as they speak first (`EdTalkModeInit`), after the talk camera's draw and before the talk program runs; after handlers hear it once it's let through | `town` (`vanilla:norune` to `vanilla:yellow_drops`; inside a house, its town; none on another map with villagers), `interior` (inside a house), `villager` (0 to 15), `message_file` (the villagers' message file's key, as `gedit.e01.e01talk`), `reason` (`talk`, Cross at them; `auto_talk`, they speak first), `program` (256, or the villager's own for `auto_talk`) | before: none but the cancel (not for `auto_talk`) |
| `vanilla:dialog.talk_line` | value | each line a villager says, as the game's window makes it (`EdTalkMode`), after their talk program chose it: a plain line, or the answer to a row of a choice; never a choice prompt | `town`, `interior`, `villager` (a whole number, 0 to 15), `message_file`, `prompt` (the talk's choice prompt: `none`, `choice`, `shop`, `event` or `shops`), `row` (the row chosen whose answer it is; -1 for a plain line), `game_message` (the message the game would show, a whole number), `message` | `message`, a message of the conversation's message file (below) |
| `vanilla:item.use_amount` | value | each amount an item gives as it's used on a character from the item menu (`ItemUseFunc`) or eaten or drunk from a dungeon quick slot (`usedActiveItem`), after the game's amount and before it's applied | `item` (its ID, or a tag), `source` (`menu` or `quick_slot`), `effect` (`heal`, `water`, `max_hp`, `max_water`, `defense`, `bag`), `character` (`toan` to `osmond`), `now` (what it adds to, before), `most` (the game's cap on the result; -1 none), `roll` (the favourite food's draw; -1 for the rest), `amount` | `amount`, rounded, of the game's sign and range (below) |
| `vanilla:player.stamina_cost` | value | where the game checks what the active character's action needs of the action gauge to start or go on, and where it takes its cost, and, while a handler is active, at Toan's and Ungaga's first swing, which retail neither checks nor charges (0 each) (docs/COMBAT_FRAMEWORK.md, "Stamina") | `character`, `weapon`, `action` (the action it's for, by its key table's number), `move` and `step` (as its hits name it; Toan's charge `charged`, Xiao's and Osmond's shots `shot`), `gauge` (now, up to 100; below 0 after Goro's 15 or Osmond's drain), `kind` (`needs` or `cost`), `amount` (retail's) | `amount`, 0 to 100 |
| `vanilla:player.stamina_regen` | value | each tick the action gauge refills in a dungeon, while it's under 100 | `character`, `weapon`, `speed` (the weapon's Speed), `gauge`, `guard` (`guarded` holding the guard, else `open`), `gain` (retail's) | `gain`, 0 to 100 |
| `vanilla:player.thirst_drain` | value | the water the active character loses each tick in a dungeon while the gauge isn't empty, after the game's rule (`CUserStatus::Step`: 0.003 × (1 + 0.2 × the dungeon's number), five times on a thirst floor, × 0.8 with Quench, × 2 with Thirst). A per-tick rule kept as a value: asked only once one of its fields, the weapon's Quench or Thirst, or the handlers change, its answer used every tick until then, so a handler reading other state, or a rule's `condition`, sees it as it was then; with no handler the game pays one check a tick | `character` (`toan` to `osmond`), `dungeon` (its ID), `floor` (1 to 100: the Demon Shaft's), `limit` (the floor's: `none`, a character, `no_weapon_change`, `thirst`), `weapon` (its ID, or a tag), `drain` (the game's, water a tick) | `drain`, 0 to 100. A drain of 0 stops thirst; the damage of an empty gauge stays the game's |
| `vanilla:weapon.can_build_up` | value | each of a held weapon's build-ups (its weapons document's links), after the game's needs gave their answer, as the weapon menu shows them (`game::BuildUpChoices`); the answers are kept while the menu goes on showing the same weapon's build-ups, asked again once the weapon changes (an attachment fitted or taken off, a level, ABS), the Mardan count, the game's answers or the handlers change, or a tick passes without the menu asking, so a handler reading other state sees it as it was then | `weapon` (the held weapon's ID), `into` (the weapon it builds into), `character` (`toan` to `osmond`: its owner), `level` (the held weapon's), `allowed` (the game's answer: 1 or 0) | `allowed`: 1 lets the player build it up whatever the needs say, 0 refuses it. The menu's own rule (no attachments fitted) stays the game's |
| `vanilla:world.map_jump` | event, cancellable by reason | the game moving to another map, where it asks for it while the old area still runs: a town's Move menu, a town edge's world map, a script's transition, a dungeon gate, an event program's jump, an escape, a game over, the floor select's Leave, a load, the title's screens, a language change, the developer's jumps; after handlers hear it once it's taken (`GameFollowMapJump`), the old area gone and the new one not yet loaded | `from`, `to` (retail's map numbers, below), `event` (the program the arrival runs; -1 the map's own start), `reason` (`world_map`, `dungeon_gate`, `event`, `escape`, `leave_dungeon`, `game_over`, `load`, `title`, `reload`, `developer`, `script`, `other`), `can_cancel`, `can_change` | before: `to`, where the reason lets it (below) |
| `vanilla:town.event_start` | event, cancellable | a town's or an interior's event program about to start (`EdEventInit`, from the town's and the interior's take), after the script is loaded and before the program's first tick; after handlers hear it once that tick has run | `map` (the map's number), `town` (`vanilla:norune` to `vanilla:yellow_drops`, or none for another map), `interior` (its name, or none), `script` (`map` or `system`), `reason` (below), `program`, `villager` (the villager talked to, for the talks; -1 for the rest), `item` (the item shown, for `item_shown`; none for the rest), `can_cancel`, `can_change` (what the reason takes), `outcome` (after handlers: `running`, `ended`, `missing`) | before: `program`, for a door another door's program, for the debug paths any the map's script has (below) |
| `vanilla:georama.place` | event, cancellable | a part the player is about to set down in the Georama with the edit cursor (`CEditGround::SetMapParts`), once the game has found it fits, has a copy left and a place in the town's list; after: it's set down | `town`, `part` (0 to 23, docs/GEORAMA.md), `x`, `z` (where, in the town's units), `rotation` (-1 to 2 quarter turns; a bridge's the river's), `placed` (copies set down before it), `stock` (copies held; 0 for a part the game doesn't count), `moved` (a part picked up to move, set down again) | (cancel; not of a moved part) |
| `vanilla:georama.part_allowed` | value | whether a part may stand at a place in the Georama where the game's checks of the place found it may (`CEditArea::CheckParts`): the edit cursor's preview, once a frame, and as the player sets it down | `town`, `part` (0 to 23), `kind` (`building`, `road`, `river`, `lake`), `x`, `z` (where, in the town's units, as `georama.place` gives it), `rotation`, `allowed` (1) | `allowed` (0 refuses) |
| `vanilla:fishing.catch` | event, cancellable | a fish the fight has landed (`fishing::Session`, the fight's `Landed`), on that tick after its draws and before the bait is taken, the fish held up or anything given; after handlers hear the catch as given, beside `fishing::OnCatch` | `species` (the fish's ID), `size` (in tenths of a size unit, as the records keep it), `points`, `place` (the fishing place's ID), `bait` (its item ID, or `none` for a bare hook), `rod` (its item ID), `time` (`day`, `evening`, `night`, `morning`), `kept` (after handlers: the outcome gave it as an item) | before: `size` (1 to 999; 9,999 for a pack's species), `points` (0 to 9,999) |
| `vanilla:fishing.lost` | event, a notice | a fish that got away, as it's published (`fishing::Publish`, beside `fishing::OnLost`) | `species` (on Cross on a nibble, the fish eating the bait; `none` only where no fish is eating the bait), `place`, `bait`, `cause` (`pressed_early`, `let_go`, `snapped`, `refused`), `bait_lost` | none |

`monster_damage` notes: the rounding up and the Drain ability read the damage the rules leave; the Critical ability's one-in-a-hundred
blow still takes the monster's whole HP. A hit the rules bring to 0 shows the game's "no damage" mark, and one they lift from 0 loses
it.

`monster_killed` notes: a kill can't be cancelled where the story or the floor waits on it: a boss (a monster that can't be locked
on to), a monster whose death runs a program, and one carrying the floor's key (`can_cancel` false). Such a cancel is refused, said
once in the mod report, and the kill goes ahead. A cancelled kill leaves the monster alive with the HP given; a cancelled hit is a plain hit (its hit
program runs, not its death program), and nothing of the kill happens: no kill counted, no bestiary entry, no rewards. The game
counts a monster again when a blow lands in the frame its poison killed it; the hook hears only the first kill. A kill
that goes ahead is counted as the game counts it (the dungeon's kills, the bestiary), and its rewards (weapon experience,
drops, money) come later, as its death program ends. A quest counts kills with its `monsters_killed` counter (docs/QUEST_FRAMEWORK.md).

`player_damage` notes: the hook covers the hits on the player that take HP: every landing of kind 2, 3 or 4, guarded ones
included. That is each monster's blow and shot, every bomb on the player (its own included) and a treasure box's bomb and gas
traps. Poison's ticks, thirst and Divine Beast Cave's pit take HP elsewhere and don't reach it. The game rolls once as a hit
lands, before the hook: money drained (a roll under 20) and ailments with their amulets (under 65) are decided by then and stay
the game's, as does what a monster's program reads of the hit (`_STATUS_GET_HITDMG_VOL`: the damage after defense, before a
halving), so a rule changes no random number of the landing. `hit_kind` names the record's kind by what the game does with
it: `knockdown` (kind 2) knocks the character down unless they're running, `flinch` (kind 3) throws them back into a flinch,
or down when it's lethal, and `brief` (kind 4) does as kind 2 with a recoil a tenth as long. Jeffie's API's `combat.strike_player` calls kinds 2 and 3
`light` and `heavy`; the game's kind 2 knocks down where kind 3 flinches, so the names here say what each does. `guard` is
always the branch the game takes: a kind 2 or 4 hit is guarded in any phase of the guard (raising, held, lowering) as it lands;
a kind 3 hit while the character's action is still the held guard's, which it stays after the guard ends until another
action replaces it, so a kind 3 hit can count as guarded just after the guard is let go, as in the game. A guarded hit
reaches the hook with `damage` 0 and takes nothing unless a rule gives it some (chip damage): that is taken from HP and
shown as a hit's number, with the guard's sound, no hurt sound and no shaking of the gauges; a chip that empties the HP
knocks the character out without falling, as poison does. A guard sets no recoil, and a monster's blow is made afresh each
frame of its attack, so a blocked blow can land on several frames running and each landing asks the hook; chip is taken at
most once per 30 frames of blocking, as the game plays its blocked sound. So an `add` or `set` rule without
`guard: "open"` gives guarded hits damage too (chip, or a knock-out through the guard), where a `multiply` leaves a guarded
hit's 0 at 0. An open hit's damage the hook leaves is the one the game takes, shows and reacts to: a
flinching hit of at least the HP left knocks the character down, and one the hook lowers below it flinches instead; whatever
empties the HP knocks the character out as a lethal hit of the game's does. A monster's shot has no owner in its record, so
the game never drains money with one; `source` is `shot` and `slot` the shooter's. A bomb a monster's shot sets off, the
player's own bombs and the boxes' traps are `other`, with no monster: a rule on `species` misses them. A shot still in flight
after its shooter died, its slot filled again, reports the new monster's species, as the game's own data for the slot does. The debug menu's
invincibility keeps hits from reaching the hook, or fills the HP again after it.

`enemy.drops` notes: monsters that can't be locked on to, and those whose table entry drops nothing, drop nothing of their own
(only money they stole) and never reach the hook. The game drops one thing: a key the monster carries; else its rare item (a roll under 10); else, for a kill
by a thrown item only, an attachment (a roll over 70 gives none; then a roll under 30 picks the element it takes most damage
from, though never fire, where one outweighs fire; otherwise its family's slayer); and if no item dropped, money (a roll under the species' chance; Money Up
doubles it, Money Down halves it). A floor drops each key or rare item once: a second skeleton whose rare roll comes up drops
nothing, not even money (`drop` is `none`), and so does a carried key the floor has dropped already. Handlers may drop an item
and money both, the money beside the item. A key the monster drops stays whatever handlers give, though they may add money. A
rare item a handler swaps for another no longer counts as the floor's one. A money roll that came to 0 still leaves its empty
purse, which handlers can't take away; money they take from more than 0 to 0 leaves none. Money a monster stole from the player
drops before this, and isn't the hook's. `character` is the game's record of the last kill by a blow in that monster's place on
the floor (one of 16), which it never clears, across floors, dungeons and loads: a poison kill keeps an earlier kill's record
(Toan's where no blow has killed there yet), and an attachment drops only where that record is a thrown item's. `weapon` is that character's weapon as the death ends, not
necessarily the blow's.

`enemy.spawn` notes: the game draws first. A random monster's place takes three random numbers and its kind one, and the hook
comes once every draw for it is made; a handler draws nothing, and a cancel counts as placed, so nothing more is drawn for that
monster. Nothing of it is then placed (no place among the floor's monsters, no death program, no drops, no treasure box for a
mimic), and the next monster takes the place it would have had. Every later placement tests its distance from the monsters
already standing, so a cancel or a move changes how many numbers the monsters after it draw: the floor is then a modded one,
the same each time for the same handlers. So does a species change to or from Haley Holey, whose program 1 draws a number.
A species change could also change how many numbers the game draws giving out the floor's key, were the two kinds' drops
different; but every kind a species may change to or from drops, in the game's monster table. A species change is kept only
to another of the kinds the floor loaded (a pack adds a species to a floor through its list, docs/ENEMIES.md), never to or from
a monster that can't be locked on to (the bosses, their parts, the Wine Keg, Gacious), and never to a King Mimic, which a floor
places once. The new kind's stats come with it once every before handler has run, but for any of the four a handler changed:
the handlers after one that changes the species still see the drawn kind's stats, so a handler that changes the species
should set the stats it wants too. A move is kept only where the game itself could place a monster: in the floor's placement
boxes (the free areas of its parts that the game draws a monster's place from), with `y` within 1 of their ground, and clear
of treasure boxes, Atla, trap circles and the monsters already standing, as the game tests its own places; so a monster can't
be put in a wall or off the ground, where it could carry the floor's key out of reach. Stats are applied after the monster's
program 1 has run, and only those that differ from its kind's; no program 1 of the game's sets them, as far as checked (each
program 1's operations read, the dinosaurs' one call deep; not run). A cancel is refused, and the monster placed, where
`can_cancel` says so: a monster a dungeon's program places (a story or boss fight, whose story waits on it dying, and which may
place by slot), one whose death runs a program, one that can't be locked on to, and one that would leave a front floor too few
monsters for its key: 2, or 3 in the Wise Owl Forest, which gives three keys, counting the monsters placed so far and those
still to come (a back floor and the Shipwreck's 17th floor get no key, and need none). That count takes every placement still
to come as placed, which the game's own placing may still fail; should a floor be left fewer monsters than keys to give, the
game gives out as many as there are monsters, where the game would look for more for ever (its own floors never come to that).
A refused cancel is said once in the mod report for each reason. A program's spawn and a boss allow only their stats to
change: `can_change` and `can_move` are false. After handlers hear the spawn's own values: a program's spawn given no place
has `x`, `y` and `z` 0, though its program 1 has placed the monster by then, and the stats are the spawn's, not anything its
program 1 may have set since. The after half comes while the floor is still being placed, before the game gives one monster
the floor's key, so an after handler can't tell which carries it. Nothing a handler does is saved. A handler mustn't place,
damage or remove monsters from inside the hook.

`chest_fill` notes: the game draws each box's size (a roll of 88 or more, from the third box on, gives a large one), then its
item from the floor's list for that size (docs/DUNGEON.md, "Loot"), then a large box's trap; the floor's first two boxes are
then given the Map and the Magical Crystal (the back floor's aren't), which a rule leaves alone by matching `source` `drawn`. The hook comes after all of that, so every later draw
stays the game's. The box's size follows the item, as the lists have it: a weapon given to a small box makes it large, and any
other item makes a large box small, at once for the rules after it, which match the box it will be. Only a large box keeps a trap; a small box made large has none unless a handler gives one.
A box always holds an item, as the game builds a floor until its boxes are placed, so `none` is refused.

`georama.part_allowed` notes: only a refusal counts: where the handlers leave `allowed` at 0 (a later one may set it back to 1),
the cursor's preview shows the part can't stand there and the Cross doesn't set it down; nothing allows a place the game's checks
refuse (an overlap, a river's bank), as it's asked only where they passed (the stock and a free slot come after). Only the player's
cursor asks: never a town rebuilt from its save, nor a part picked up to move (which a refusal would take out of the town, as
`georama.place` keeps it from), so a refusal can't take away a part the town has. A bridge or a part standing on the river isn't
asked: the river piece under it decides, as the game does. The preview asks once a frame, and the Cross asks afresh, so a script
answering from its own state (a count of houses) or a rule's condition is seen at once.

`georama.place` notes: only the player's own placement asks: a town the game rebuilds from its save as it loads, or a part it
sets down itself, places without asking. A part the player picks up to move and sets down again asks too, with `moved`, but its
cancel is refused (said once in the mod report): its copy came back as it was picked up, and nothing would put it back, so a
cancel would take a part the town has out of it. A cancelled part isn't set down, plays no sound and keeps its copy (the game had
counted it); the cursor stays on it. A bridge or a crossing set on the river takes the river piece's place and turn, which
`rotation` gives, and the game counts it as the part it keeps for the river's bridge piece, whose copies `placed` and `stock` are.
Each placement asks once; a handler mustn't change the town from inside the hook.

`floor_limit` notes: a character's limit lets only that character fight and puts their door on the floor (Xiao's, as in the
game, puts Toan's); `no_weapon_change` keeps the weapon held, and `thirst` makes water run out five times as fast. Handlers may
lift a limit or give `no_weapon_change` or `thirst`, but give a character's limit only as the game gives it: on the floors the
script always limits it makes that character the one fighting before it sets the limit, which a handler's can't, so another
character's is refused (said once in the mod report) and the floor keeps the game's, whatever the handlers before it gave. Lifting a fixed character's limit leaves that
character the one fighting, free to change. The hook is asked as the floor's script sets the rolled limit, before the floor is
built, so the floor's door follows the limit handlers leave; on a floor the script always limits, the script's own limit, set
afterwards, gives way to theirs. The floors the game builds from a fixed map (a boss's) and the Demon Shaft's are never limited,
and never asked. Each time a floor's script starts it, it's asked again. The floor select asks each floor it shows once as it
opens (again where handlers are added or taken away, though not where a pack's attached scripts change), for its warning: a rule names floors by `floor`, since a condition there reads the
party's floor, not the row's, and a handler that answers differently later (a condition on a flag) shows one limit there and
plays another. Nothing a handler does is saved: a save keeps the game's rolled limits.

`floor_generating` notes: the game still draws its own seed first, so the random numbers after the floor are the given seed's,
as they are the game's. Only random floors reach it, once each: their back floor goes on from the same seed. A seed builds the
same floor only while the rest of what the build reads is the same (the party, the floor's limit, the packs and the conditions
on their box lists, the weapons held; for the Atla and the back floor, the Atla collected: docs/DUNGEON.md, "Random floors"). To pin one floor, match its
`dungeon` and give a `condition` of `floor_between`; one seed given to several floors builds the same rooms and stairs on
each. The seed isn't saved: resuming a floor builds it again from a new one unless a rule gives it. The floor's layout (how
many rooms) isn't the hook's.

`shop.stock` notes: the board is filled as the shop opens and again after a deal settled on it (a quick buy or sale, made
without the board, doesn't fill it), and a quest's shop of a `stock` fills it twice as it opens; so a handler gives the same
list each time within a visit, or the goods shift under the player. Each fill copies the goods with rolls of their own (a
weapon's, but for a character's first weapon; Dran's Feather's; an amulet's), so a handler adding, taking away or reordering
such goods changes how many random numbers a fill draws, or which good draws which: the shop is then a modded one. A quest's
shop of its own goods list (`open_shop` with `goods`) doesn't reach the hook; one of a `stock` does. Neither an item no pack has
nor a save's placeholder for one is sold (nor dropped or put in a box, by `enemy.drops` and `chest_fill`).

`shop.price` notes: the screens ask an item's price every frame they draw it, so the hook works each item and side out the
first time a visit asks for it (as the player looks at it, or a deal is reckoned) and keeps the answer; a visit starts again
after a deal settled on the board. So a `condition` is checked then, not each frame: a quick buy or sale, which doesn't start
the visit again, leaves the prices already worked out as they were. A copy with state of its own (a caught fish's size) is priced
as its item. A weapon's price is its own plus each attachment's, each asked of the hook as an item; a weapon's level doesn't
reach it. A price no handler changes stays the game's, a pack's below 0 included. Selling prices follow the hook, so a rule
raising them can make a sale pass the wallet's 65,535, which the shop refuses as it always has; one bringing a selling price
to 0 shows 1 on a quick sale and pays nothing, as the game does for an item worth nothing. A quest's shop of its own goods
list (`open_shop` with `goods`) begins no visit, so its prices don't reach the hook; one of a `stock` does.

`item.pickup` notes: four places reach it. An item on a dungeon floor (a monster's drop) is asked as the player walks onto it,
once the game has found room for it; a cancel leaves it lying there, with no message, until the player has walked away from
it and come back, so it's never asked every frame. A bag too full for it never reaches the hook: the game's own message says
so. An item stolen by a weapon with Steal is asked after the game's roll (under 10 of 100) and room check, on the hit; a cancel
leaves it on the monster, for a later stealing hit's roll. With no room the game steals nothing and says nothing, and the hook
isn't asked. A treasure box is asked as Cross opens it, after the game's room check (for a large box's weapon, room in its
owner's row; an owned unique weapon is already swapped for the one the game gives in its place); a bag too full shows the
game's message and doesn't reach the hook. A cancel keeps the box shut, with nothing shown, and the next Cross asks again. A
large box with a trap runs its trap's program instead: one of trap 5 sets the box aside, and its item never reaches the hook;
one of traps 1 to 4 reaches it only if the box is opened again once its program has taken the trap off (`_RESET_ITEM_TRAP`),
which isn't checked in play. A town's item box is asked as it's opened, after the game's room check (a bag too full shows the
game's message); a cancel leaves it shut, with nothing shown and no flag set. Gold on the floor, gifts from scripts and quests,
fishing, the fish exchange and the shops don't reach it. The floor's keys and story items (items with the `DungeonKey`,
`KeyItem` or `QuestItem` trait) are picked up whatever handlers say: they hear them, but can neither cancel nor change them;
nor can a handler change another item into one, as giving a floor's key or a story item early could break the floor or the
story. A changed item is kept only if a pack has it (not a save's placeholder for one), it isn't a key or a story item, a box's
is of the box's kind (a weapon in a large box, anything else in a small one: a box keeps its look), the Map or the Magical
Crystal comes from a small box (which sets them rather than bagging them), a town box of several gives no weapon (the room
check is for one, and copies past the owner's row would be lost), and the bag has room for it as the game checks (for a
weapon, a place in its owner's row of ten); otherwise the game's item is picked up. A large box swaps an owned unique weapon a
handler gives as the game swaps its own, and a small box gives a Peridot for an item with no model, as the game does, where
there's room for one (otherwise the game's item). The box's model, a large box's pose and the message follow the item the
handlers leave. The after half comes once the item is in the bag: a floor item's the next time the game takes one (never
while the player is down), a stolen one's once it has flown to the player, with the roll and the character of the hit, a
box's as Cross closes its message; a floor item still waiting to be taken when the floor is left is lost, as in the game,
and after handlers never hear it. Two items can each be found room for before either is bagged, as the game does, and the second then overflows the bag.
Once a handler cancels or changes a pickup, the random numbers drawn after it follow (an attachment's value, a weapon's or an
amulet's rolls), and a cancelled steal goes on rolling on later hits. A before handler shouldn't change the bag: the room it
leaves is checked again only for a changed item. An item picked up this way is a plain item, without state of its own. A
quest counts the items picked up with its `items_picked_up` counter (docs/QUEST_FRAMEWORK.md). Jeffie's API's
`game.item_picked_up` is the after half here, with the same `source` and `character`; proposal 02's `where` is our `source`
with `dungeon`, `floor` and `side`, and its `who` is `character`.

`item.use` notes: before handlers hear only a use the game would make. The item menu's use on a character is asked as the game
decides it (`ItemUseFunc` decides and applies in one pass, so `WouldUse` asks its conditions first; a test checks the two give
the same answer for every item, rows patched to run every branch, each character, both menus and a grid of HP, water, max HP,
ailments, bag and weapons, and that the grid reaches every branch of `WouldUse`). Repair Powder is asked on a worn weapon: the item menu's equipped weapon, the weapon menu's Repair,
and one dropped on a weapon on the item menu's or a shop's board. Powerup Powder is asked as Yes is chosen: the item menu spends
it whatever the level-up does, so each Yes is a use; the weapon menu's level-up spends it, and is a use, only while the weapon's
ABS isn't full, as with it full the level-up is free. A quick slot is asked on the press of Square, once the game's own check
(`checkItemUsed`) passes, for an item eaten, drunk, thrown or a repair, and the action gauge holds the item's `stamina_cost` (a use
it can't pay is refused as the game refuses one, unheard). A use the game refuses (HP full, no ailment to cure,
another's favourite food, a whole weapon) never reaches the hook, and the game refuses it as before. A cancel takes the game's
own refusal and spends nothing: in a menu the refuse sound with the item kept in hand (a Powerup Powder's Yes is answered as
No), at a quick slot nothing at all (no motion, no sound), and the next press asks again. A cancel skips what the use would have
drawn (a favourite food's roll, a level-up's rolls, a mended starting weapon's), so the random numbers after it are a modded
game's. The after half comes once the item is spent: from a menu, and for an item eaten or a repair from a quick slot, at once;
for a drink, at its motion's end, with the item the drink's effect used; for a throw, as it leaves the hand. A throw or a drink a
hit interrupts (a hit while aiming, or one that reaches the player mid-drink) is never spent, and nobody hears more of it: no
after half and no cancelled half. A repair from a quick slot names the weapon equipped, as it was before it was mended. Not in this hook: Dran's
Feather (spent each frame Square is held), Revival Powder in a quick slot reviving a character knocked out in a dungeon, the
Auto Repair Powder, the Escape and Stand-in Powders, an item handed to an event's program, fishing bait, and where a thrown item
lands. A custom item reaches a quick slot's use only as a throw: the game eats and drinks only its own items from a slot. A
quest counts uses with its `items_used` counter (docs/QUEST_FRAMEWORK.md). Jeffie's API's `game.item_used` is the after half
here, with the same `character` and `target`; its `healing` and `water_restored` are `vanilla:item.use_amount`'s `heal` and
`water` amounts, and its `consumed` and `remaining` aren't here.

`item.use_amount` notes: each effect a use gives is asked once, as the game applies it: Bread's heal; a water's drink; the
Mellow Banana's heal of 200 and its water cost of 20 (an amount below 0); a favourite food's defense (`defense`); Pocket's places
in the bag (`bag`); the Fruit of Eden's max HP (`max_hp`); the Gourd's max water (`max_water`); Revival Powder's HP, half max HP,
which it sets rather than adds (`heal`, with `now` 0). Revival Powder reaches it only when used from the item menu: the powder in
a quick slot that revives a character knocked out in a dungeon doesn't (a later hook's). Only an amount the game gives reaches
the hook: a use the game refuses (HP full, a favourite food not the character's own) asks nothing. The favourite food's draw
(`roll`, the item's least plus a roll under its range) and the Quality of Life pack's steady amount (docs/QOL.md) come first, so
the hook sees what the game would give and the random numbers after it stay the game's whatever a rule does. A quick slot's
`now` is where a moving gauge is headed, as the game adds to that. The menu's message for the favourite food follows the amount
the hook leaves; Pocket's shows the bag's places before the game's cap, as the game does. As the game does, an item that heals
and quenches, used from the menu with HP full or none, drinks its heal's amount, and otherwise (and always from a quick slot)
its second amount (none of the game's items is such an item, the Mellow Banana's amounts being its own; a pack's may be). An
amount no handler changes stays the game's. A changed gain is never below 0, so no heal does damage and no Pocket shrinks the
bag, and stays in range: heal and water up to 9,999 (the game keeps HP and water in 16-bit numbers), max HP up to 999, max
water up to what makes 120 in all (the game has no cap of its own, and the menus draw no more than 12 flasks; the game's Gourd
stops at 100), defense up to 99, and the bag up to the places left to 100 (its count would wrap past that), in whole rows of 5,
as the menus lay the bag out (a gain of 12 gives 10). Where an item patch's own amount passes one of these, the cap is that
amount. A rule can make a loss smaller, never larger, nor turn it into a gain: the Banana's water cost of 20 can come down to
none, and a patch's item that takes HP, water, max HP, max water, defense or places away takes no more than the patch says.
Revival Powder revives with 1 HP to max HP, as 0 would leave the character standing with none. The game's caps then apply as
before: HP to max HP, water to max water, max HP to the character's limit (Toan 170, Xiao 140, Goro 170, Ruby 140, Ungaga 180,
Osmond 160), defense to 99, the bag to 100. A Stamina Drink's time, the cures and a repair aren't amounts of this hook.
Jeffie's API's `game.item_used` reports a use's `healing` and `water_restored`; here they are `heal` and `water` amounts, and a
use by a script's `items.use` isn't in yet.

`world.map_jump` notes: maps are retail's numbers for now: 0 to 4 the towns (Norune, Matataki, Queens, Muska Lacka, Yellow
Drops), 11 to 98 the field maps s01 to s88 (14 is s04, 23 s13, 40 s30, 42 s32, 60 s50, the Demon Shaft's), 200 to 206 the
dungeons, 400 the opening, 800 the title, 801 the attract movie, 1000 the ending's save. Every reason's before handlers hear it,
but only some may cancel it or change its map, as `can_cancel` and `can_change` say; a cancel or change any other reason gets is
ignored and the log says so:

| Reason | Cancel | Change `to` | Where |
|---|---|---|---|
| `world_map` | yes | yes | a town's Move menu (the world map, or the dungeon question before the world map is held) and a town edge's world map |
| `script` | yes | yes | a pack's `game.world.transition`, made as the Move menu makes a jump (docs/SCRIPTING.md) |
| `dungeon_gate` | no | yes | a town's dungeon gate said yes to |
| `event` | no | no | an event program's jump, in a town, an interior or a dungeon (a story's, a field's exits, a floor's way back) |
| `escape` | no | no | Escape Powder or half the money, spent at the dungeon menu's confirm, once the fade has ended |
| `game_over` | no | no | the party knocked out or given up, the money already halved, once the fade has ended |
| `leave_dungeon` | no | no | the floor select's Leave |
| `load`, `title`, `reload`, `developer`, `other` | no | no | a save loaded; the title, attract movie, opening and new game, quitting to the title; the same map again for a language change; the developer menu, its chords, `--jump` and the dungeon loader |

A cancel from the Move menu leaves the player walking in the town before its fade starts, the menu freed as its own close frees
it; a script's transition cancelled leaves the player walking too. A town edge's world map can't be backed out of, and the edge's program has walked the player and faded out before opening
it, so a cancel there is the game's own stay: the town the player is in loads again, as it does when the player chooses that town
on the edge's map. Its cancelled handlers hear the cancel; the town loading again isn't told to the after handlers, nor asked of
the before handlers again. A changed map is kept only if it's one of the world map's sixteen places (towns, fields 14, 23, 40, 42
and 60, dungeons 200 to 205; never 206, which the Demon Shaft's field leads to) and the world map, opened from the town's Move menu
now, would offer it: once the world map is held (not while only the first dungeon's question is asked, nor in an interior), a
place reached (Matataki always, as the game marks it) or a dungeon entered, and not the place the player is in. The Demon Shaft,
which the world map opens on a cleared save as it's opened, isn't offered until the world map has been opened once. Otherwise the
game's map stays. The program the arrival runs is never changed. A changed map is a pair the world map itself makes: a town or
field arrived in places the player by the map left, counts the visit and writes the autosave, as a trip by the world map would. A
cancel from the Move menu writes nothing; a town edge's stay loads the town again, which counts the visit and writes the autosave
as the game's own stay does. The Move menu's world map is asked once though its system program asks for the jump again after
its fade (the second is the same jump, to the map the hook left); a town edge's is asked as the world map closes, and the edge
program's own jump is then the same jump. Before handlers run while a program waits or an extension function runs: they may
note, not start programs, move the player or ask for jumps. A jump asked for while the hook's handlers run doesn't reach them and
is reported. From a before handler, one that can be cancelled is refused, as a cancel, and any other made as the game asked,
since its caller ends its loop whatever the answer (the jump being asked about, made after it, has the last word). From an after
or a cancelled handler every jump is refused: it would undo the jump just taken, its arrival program with it, or set a jump
while the player stays. After handlers run with no area loaded, so they too only note. Three ways into a map move it without a
jump and are noted instead, their before handlers told only: a load from the pause menu or by `--jump load`, told as `load`, and
the developer's `--jump` into a town, told as `developer`. A language change loads the same map again, `from` and `to` the same.
Entering or leaving an interior, a floor change and a back floor aren't map jumps, nor are the start-up's screens moving to the
attract movie, the trial's end moving to the title, or leaving the developer menu back to the area it was opened from. Neither
is the dungeon gate's cancel here (its program may already have faded), nor the floor select's Leave's; an escape's cancel
belongs at the dungeon menu's confirm, where the powder or money is spent, a later hook's.

`town.event_start` notes: the game asks for a program for one of the reasons below, and the town's or the interior's loop
starts it later in the same frame; the hook comes as it starts. A cancel takes the game's own path for a program with
nothing to show (one that ends at once): no program runs, none of its flags is set, and the request is gone. The player
walks on, or, for a cancelled `georama_menu` program, stays in the Georama's editing. A handler adjusts which program starts,
and doesn't replace it with any: only a door and the debug paths take a change. A door takes only a program another door of
the map starts, one the town's step would find open now (enabled, its completion flag clear, its part drawn, at its hours),
so a handler may give one door's event in another's place, never a program no door starts (the gate's, a map jump's
arrival, a spot's, another reason's). The
debug paths take any program of the map's script, greater than 0, but those other reasons start that would break the game's
own state: 128 (arrival), 0x83 (town complete), 0xB (the Matataki request), 0x84 (the hour), 0x85 and 0x86 (the fishing
menus), 0x100 (a talk), 200 to 299 (the Georama's parts) and a villager's own talk program on the map. A program the script
doesn't have (0, less, or the port's item-get program included) is refused for every reason. Each refusal, of a cancel or of
a change of whatever kind, leaves the game's own and is said once a session for each reason and kind in the mod report
(handlers see `can_cancel` and `can_change` beforehand).

| `reason` | What asks for it | Cancel | Change |
|---|---|---|---|
| `arrival` | entering the town: its start program, else 128, which places the player and the camera by the map they came from | no | no |
| `interior_arrival` | entering an interior: its start program, else 128 | no | no |
| `leave_interior` | back in the town: the program the interior's own program named | no | no |
| `talk` | Cross by a villager: 0x100, which ends at once and opens the talk | yes | no |
| `auto_talk` | a villager speaking first: their own talk program, asked each frame the player is near (the map script's `TALK_EVENT`); mostly the story's, so, as `dialog.talk` refuses it, never cancelled | no | no |
| `talk_choice` | the program a talk's choice runs | yes | no |
| `item_shown` | a quest showing an item received as a talk ends (the port's item-get program) | yes | no |
| `hour` | the hour turning: 0x84, which draws the day's text and sets the villagers out again (a change would skip that as a cancel would) | no | no |
| `gate` | standing at the dungeon's gate: 130, asked each frame there; its program ends at once unless Cross is down | yes | no |
| `door` | Cross at a door with a program of its own | yes | another door's |
| `spot` | an event point in range, asked each frame until the point's completion flag is set | yes | no |
| `ladder` | Cross at a ladder: the system script's program 1 | no | no |
| `ground` | landing on ground with a program (an interior's is asked each frame the player stands on it) | yes | no |
| `poly` | Cross at a place with a program | yes | no |
| `part_completed` | a Georama part completed: 200 and its number, asked each frame until its program marks it | no | no |
| `georama_menu` | a part's event picked in the Georama menu: 200 and its number | yes | no |
| `town_complete` | every request of the town met: 0x83 | no | no |
| `story_request` | Matataki's story request: 0xB | no | no |
| `chain` | the program an event's end fades out to | no | no |
| `map_jump` | the town menu's jump on the world map, or a script's transition (`game.world.transition`): the system script's program 2, after the jump is asked | no | no |
| `fishing` | the fishing menus (Circle and Square while fishing: 0x85, 0x86) | no | no |
| `debug` | the debug menu, the second pad's Square, or `--town-event` | yes | any, but those above |

The gate, a spot and ground take no change: the player still stands there as a changed program ends, so it would be asked,
changed and started again on the next frame, with no frame to step away in. A place takes none as its programs lie on the
ground's polygons, of which the game gathers only those around the player, so there's no list of the others to offer.

Some programs are asked every frame (the gate, a spot, an auto talk, an interior's ground), and the game runs them each
frame until one waits. So the hook decides once for an asking: its handlers run on the first frame, and while the same
reason and program are asked from the same script on the same map (and, for a talk, of the same villager) on each following
frame, the decision holds without them. A frame without it ends it, as do a talk, an event or a menu in between. After
handlers hear an asking once, on its first frame, with what its program did then: the gate's program ends at once while
Cross isn't down (`ended`), and its later frames, the one Cross starts the event on included, aren't heard again. The
decision is the handlers' as they were on that first frame: while any handler remains, one added or taken away while an
asking holds changes nothing until the asking ends. With none left the hook isn't asked, and the game's own path runs from
the next frame, a held cancel with it.

A cancelled talk releases the Mayor's hold on his supplies, as the talk's first tick would have (docs/QUEST_FRAMEWORK.md,
section 7); a cancelled `item_shown` forgets its item. A program's own random draws (`_GET_RANDOM`)
come after the hook, so a cancel or a change changes the draws after it. Programs the dungeon runs (its system programs,
through the same start) don't reach it. While a spot (cancelled or not) or an auto talk is asked, Cross talks to no one and
starts no place's program, as while the game runs them. A handler shouldn't ask for another program, jump maps or run script
code itself: a program asked for while the hook runs is dropped as the take clears its requests. Jeffie's API's
`native.event.run` override runs before a scene's program with its number and may skip it (`handled`); here it's an event,
not an override, carrying the reason, script, interior, villager and item, refusing a cancel for the story's reasons, and
changing a program only for another of the same script, never script code in its place.

`dialog.talk` notes: a cancelled talk is as though the villager had nothing to say: the game stays in walk mode, the talk
program never runs, so no flag is set, no item given and no talk state of the save moved on, and the talk is put back as it was
before it was asked (the villager talked to, the choice prompt; a quest's hold on the Mayor's supplies ends) before the
cancelled handlers hear it. The talk camera's draw comes first, as the game makes it, and stays. A villager who speaks first
(`auto_talk`: the player walks near one whose talk a story program has set) mostly tells the story, so before handlers hear it
but can't cancel it; nor is it asked again each frame. A Cross talk cancelled waits for the next press. The debug pad's talks
aren't asked. After handlers hear a talk let through, which may still not open a window: the program asked may run an event
instead, and an event already asked for keeps the game from taking it, as it always has.

`dialog.talk_line` notes: asked once for each line the game's window makes, a plain line or the answer to a row of a choice, or,
where the framework took the talk, once "Talk" hands it back and the game shows its line from the start. A choice prompt isn't
asked, so its rows stay tied to their answers, and a row that opens a shop or runs an event shows no line and isn't asked
either. A quest's pages (`say_talk_line`, the framework's own window) aren't the villager's script and don't reach it. A message
is kept only where the window's message file has it: a message of the disc's file (any villager's line in that town, inside a
house too, as the house shows the town's file), or one a pack's lang files add to it (docs/LOCALIZATION.md, "Format": an id the
disc's file doesn't have is added), in every language the pack gives; otherwise the game's line stays, and the log says so. A
pack's own line is then a key such as `gedit.e01.e01talk.5000` in each of its `lang/<language>.json` files; a town's file is
read into room sized for the disc's, so a pack's lines must fit what's left of it, or the whole file stays the disc's and the
game's line is shown (docs/LOCALIZATION.md, "Limits"). The talk program has run before the line is shown: whatever it did (a
flag set, an item given, the villager's talk state moved on) happens whatever line a handler gives, so a hook changes the words,
not the story. The journal notes the line shown: a villager's request is heard once its line is shown, wherever a handler puts
it. Each line made draws random numbers for its bubble's wobble, 64 or 128 by the bubble's shape (none for some), which the
line's text sets; a line a handler gives in another shape draws a different number of them, and one the same as the message the
window last made isn't made again and draws none, so the random numbers after it follow the handlers. With no handler they're
the game's. A line can't be skipped: cancel the talk instead.

`fishing.catch` notes: the fight's draws for the landing tick come first and handlers draw none, so with handlers that change
nothing every draw after is the game's. The size and points come from the fish as fishing began (its size drawn as it was put
in the water, and grown by the rod's Heft where the fight reads rods; its points from the size); the hook only adjusts them.
A changed size is kept to 1 to 999 tenths for the game's species: they go on the save's leaderboard, whose row on the record
board (`game:fish_records`) is laid out for the three digits of the game's own sizes (up to 300, the Baron Garayan's 30.0;
360 with the best rod's Heft), the fish's name drawn to the left of them, so a fourth digit could run into a long name. A pack's
species, which the leaderboard doesn't take, may have up to 9,999: the evaluation window and the journal's fish page are as
wide as the number. A changed size is the fish's at once, so its model in the
angler's hands follows it, as a rod's Heft does. Points don't follow a changed size: a handler that wants them to sets both.
The evaluation window, the records (chronicle.dat's and, for the game's species, the save's leaderboard), the fishing points
(0 to 9,999 in all, as the game keeps them), a kept fish's size and the quests' counters all take the final size and points,
and keep them once the pack is gone. The species can't change (its model was loaded as the hook was set), nor whether the fish
is kept (the place's outcome stage's) or counts toward the Mardan Garayan (the species'). A cancelled catch gets away as a
snapped line lets it go: the snap sound, the fish swims free and the float sinks back, with no message of its own. Nothing is
given (no points, records, kept item, Mardan Garayan count or quest count), and the fish is published as lost with the cause
`refused`, so `fishing.lost` hears it too. The bait goes with it only where the place's fight leaves it on until the landing
(`tension`, Enhanced fishing's), without the snapped line's roll, and the game says so (a lure stays on); a `retail` fight
took it as the hook was set. The handlers run inside the fishing session's tick: they shouldn't open menus or move the angler.
`fishing::OnCatch`'s listeners (the quests' counters) stay beside the hook. Jeffie's proposal 02's `vanilla:fish.caught` is the after
half here.

`fishing.lost` notes: every fish published as lost reaches it once: Cross on a nibble (`pressed_early`, the species the fish eating the bait, `none`
only where no fish is eating the bait), a fish that let go of the hook before Cross (`let_go`), a line that snapped in the
fight (`snapped`) and a catch `fishing.catch` refused (`refused`, also heard by that hook's cancelled half). `bait_lost` is
whether the bait was taken off the hook for it: the bite or fight stage's roll, or for a refused catch whether the fight still
had it on; a lure stays on whatever it says. Jeffie's proposal 02's `vanilla:fish.lost` is this hook.
