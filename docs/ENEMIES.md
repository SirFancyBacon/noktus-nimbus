# Enemies

What the port knows of the enemies as data: an ID for each species, each dungeon's floor lists, and each species'
stats, read from documents packs can change (`port/src/enemies/`). The species themselves are retail's compiled
monster table (`MonstorTable`, `port/src/game/monstorunit.cpp`): its model, script and kind stay as compiled.

## Species IDs

Each of the monster table's 167 entries has an ID, `vanilla:` and its name (`port/src/enemies/species.cpp`):
`vanilla:cave_bat`, and its Demon Shaft copy `vanilla:cave_bat_enhanced`. Where one name has more entries, the
ID says which: each dungeon's mimics (`vanilla:mimic_divine_beast_cave`), the Demon Shaft's stronger ones
(`vanilla:mimic_demon_shaft_enhanced_2`), a boss's parts and effects (`vanilla:dark_genie_right_hand`).

## Floors

`gameplay/enemies/floors.json` (kind `enemy_floors`) holds what retail compiled into
`monstorunit_floor_data.inc` (`BtEnemyLayoutList`): for each dungeon, `floors` and `back_floors`, a list for each
floor of the species it lays out, by ID (or a tag of monsters, its members in its order: docs/DOCUMENTS.md, "Tags"), at most nine (the
kinds a floor loads). The boss floors list their bosses.
Three story floors lay out none and have empty lists, and so does the back side of every floor that hasn't one.
Every floor of the dungeon is listed, the Gallery of Time with one more than its floor select shows. A monster's
place on a floor is still chosen by the dungeon's code; retail's per-floor numbers that nothing reads are left out.

What a pack can't do, or must take care with:

- **A story floor's script places monsters by their place in the list** (`_SET_MONSTOR_ID`): such a floor keeps
  its list's length and order. A shorter list leaves the monsters it asks for past the end out (the log says so),
  and another order places other monsters than its story's.
- **A built floor with an empty list** has no monsters.
- **The models share one arena:** nine large species can overrun it, which stops the game with the arena's message.
- **Bosses and their parts** load as any species, but they need their own floor's script and map to work.
- **A monster at a time** isn't a list's: a handler of `vanilla:enemy.spawn` (docs/HOOKS.md) may change a spawn's
  species to another of the floor's loaded kinds, its place and its stats, or cancel it, but adds no species to a floor.

It is read as the item documents are (docs/ITEM_FRAMEWORK.md, "Datapacks"), with a copy as compiled tracked in
`port/gameplay/enemies/floors.json`. Each pack's `floors.patch.json` (kind `enemy_floors_patch`) then applies over
it, the lowest priority's first: a row names a dungeon, and its `floors` and `back_floors` map floor numbers
(from one) to the lists that replace theirs, or to what to add to them and take from them, so packs that add to the
same floor all keep theirs (docs/DOCUMENTS.md, "Patches"):

```json
{ "dungeon": "vanilla:divine_beast_cave", "floors": { "1": { "remove": ["vanilla:dasher"], "add": ["vanilla:statue"] }, "2": ["vanilla:cave_bat"] } }
```

A species already on a floor isn't added again. A patch that cannot be used (a list of more than nine, a floor the
dungeon hasn't) is reported and left out whole; an ID no species has is reported and left out of its list.

The dungeon loads a floor's species from these lists as the floor starts (`enemies::FloorSpecies`), and the
journal's bestiary shows each monster's floors from them, so a pack's floors are the bestiary's too.

## Stats

`gameplay/enemies/species.json` (kind `enemy_species`) holds each species' stats from the monster table, by ID,
every field of every species (`enemies::LoadSpeciesStats`, `port/src/enemies/stats.cpp`):

| Field | What it is | Range |
|---|---|---|
| `max_hp` | life at full health | 1 to 9999999 |
| `defense` | taken off each hit's damage | 0 to 32767 |
| `hardness` | wear it puts on the weapon that hits it | 0 to 32767 |
| `exp` | experience the weapon that defeats it gains | 0 to 32767 |
| `money`, `money_chance` | the least money it drops, and the percentage chance it drops money | 0 to 65535, 0 to 100 |
| `steal_item` | what a stealing hit takes from it | an item's ID, or `null` |
| `rare_item` | what it sometimes drops in place of a key | an item's ID, or `null` |
| `drops` | whether it can drop a key, an attachment or money | `true` or `false` |
| `status_chance` | percentage chance a status hit on it takes hold | 0 to 100 |
| `item_damage_rate` | percentage of the damage it takes from hits no character owns (bombs, thrown items) | 0 to 1000 |
| `family` | its family: `dino`, `undead`, `sea`, `stone`, `plant`, `beast`, `sky`, `metal`, `mimic` or `mage`. A weapon's buster hits its family harder, it drops its family's slayer attachment, and a shot aimed at one family hurts only that family's monsters. Only the mimics are `mimic`, which hides them in chests, and they keep it | |
| `element_damage` | percentage of each element's damage it takes, `fire`, `ice`, `thunder`, `wind` and `holy`; at 0 or below it takes none (the Ice Queen's ice, Vulcan's fire, -50) | -1000 to 1000 |
| `damage_taken` | percentage of each character's damage it takes, `toan`, `xiao`, `goro`, `ruby`, `ungaga` and `osmond` (a body sphere of `combat/monsters.json` may say otherwise) | 0 to 1000 |
| `knockback` | scale of each hit's knockback on it | 0 to 100 |
| `poise` | its poise, which no species has as compiled and a full document may leave out: its meter, what a hit and a break make it do (docs/COMBAT_FRAMEWORK.md, "Poise") | an object, or `null` in a patch for none |

A `rare_item` may also be `0`, the game's empty item: retail gives it to the Demon Shaft's cave bat, and it takes
the drop's place and drops nothing.

An attachment it drops is, three times in ten, the elemental one of the element it takes most of, if that is more
than it takes of fire; otherwise its family's slayer.

It is read as the floors are, with a copy as compiled tracked in `port/gameplay/enemies/species.json`; a full
document that leaves a species or a field out is refused. Each pack's `species.patch.json` (kind
`enemy_species_patch`) then applies over it, the lowest priority's first, naming the species and the fields it
changes; `element_damage` and `damage_taken` may name some of their keys:

```json
{ "species": { "vanilla:dasher": { "max_hp": 120, "exp": 8 }, "vanilla:cave_bat": { "steal_item": "vanilla:bread", "element_damage": { "wind": 40 } } } }
```

A patch with a value out of range, an empty object, a family the rule above forbids, or an item or species there
isn't, is reported and left out whole. Two packs setting the same field of a species (or the same element or
character of its tables) to different values is a conflict in the mod report, the later pack's value kept.

The game reads them as it starts, and a floor copies its species' stats from them as it loads, as it did from the
compiled table; a handler of `vanilla:enemy.spawn` (docs/HOOKS.md) may still change one spawn's. The journal's bestiary
shows the same stats.
