# Dungeons

What a dungeon's floors give, as documents a datapack can change, what its floor select tells the
player, and changes to how its events play.

## Loot

`gameplay/dungeon/loot.json` (kind `dungeon_loot`) holds what retail compiled into `dungeonparts.cpp`, by
item ID so a pack can put its own items in:

- **`chests`** and **`back_floor_chests`**: the lists a treasure box draws from (an entry may be a tag of items,
  docs/DOCUMENTS.md "Tags", for each of its items), each for one floor
  (counted from one) or for either half of the dungeon (`"lower"`, before the floor retail's `floorNum`
  divides it at; `"upper"`, from it on). A floor's own list wins over its half's. A small box draws what
  is not a weapon, a large box a weapon.
- **`clown`** and **`back_floor_clown`**: the clown's two offers, each from its own list, for each half.
- **`turned_down`**: each item's chance out of a hundred of being drawn and put back, the dungeon's for
  its boxes and its clown alike; a weapon the party already holds is turned down less (10 for one copy,
  20 for more), as retail has it. An item left out is never turned down.

It is read as the item documents are (docs/ITEM_FRAMEWORK.md, "Datapacks"), every dungeon once, with a
copy as compiled tracked in `port/gameplay/dungeon/loot.json`. Each pack's `loot.patch.json` (kind
`dungeon_loot_patch`) then applies over it, the lowest priority's first: a row names a dungeon and the
fields it changes (docs/DOCUMENTS.md, "Patches"). Its `chests` (or `back_floor_chests`) given as a list replaces
every list; given by floor (`"lower"`, `"upper"` or a floor's number), it changes only those, each replaced, or added
to and taken from. A floor without a list of its own draws from its half's, so one added to or taken from starts as
a copy of its half's list (as the same patch leaves it), which stays as it was for the half's other floors. From then
on the floor's own list no longer follows its half: a later pack's change to the half doesn't reach it. Its `clown`
changes only the halves it names, each offer replaced or added to and taken from. Its `turned_down` adds to or changes
the dungeon's chances.

```json
{ "dungeon": "vanilla:sun_and_moon_temple", "chests": { "lower": { "add": ["mypack:frost_blade"] }, "5": ["vanilla:cheese"] } }
```

**An entry with a condition** (2026-12-22): a box list's entry may be `{"item": ..., "when": ...}`, its item (or a tag's
items) drawn only while the condition holds, checked each time a box draws (`dungeon::Holds`, in `PresetSmallItemNo_Get`),
in the quests' vocabulary but for a quest's own conditions (docs/DOCUMENTS.md, "Conditions"):

```json
{ "dungeon": "vanilla:wise_owl_forest", "chests": { "lower": { "add": [{ "item": "mypack:owl_charm", "when": { "game_flag": 120 } }] } } }
```

Such an entry is one more entry of the list, beside its items: while its condition holds a box may draw it, so an item
listed plainly and with a condition is drawn twice as often then, and the plain copy is never held back. A list given whole
replaces its conditioned entries with it; an edit's `add` puts its conditioned entries after the rest; `remove` names items
alone, and takes every entry of each, conditioned or not. They count towards the list's most as items do. The clown's offers
take no conditions.

A patch that cannot be used is reported and left out whole; an item ID no loaded item has is reported and left out of
its list. Where items may lie on each map part, and how many floors a dungeon has, stay compiled.

The draws are retail's, random number for random number (`DungeonLoot.WithoutPacksBoxesAndTheClownDrawAsRetailDid`),
except that a clown list a pack makes all but impossible stops after as many tries as a box gets.

A pack's hook rule can change what each box holds and its trap once the game has filled it (`vanilla:dungeon.chest_fill`,
docs/HOOKS.md).
Opening a box, picking up an item lying on the floor and stealing one from a monster reach `vanilla:item.pickup`
(docs/HOOKS.md), an event whose handlers may keep the item where it is or give another.

## Floor select

The floor select is drawn on the UI framework (docs/UI_FRAMEWORK.md) as retail drew it, and takes the
mouse: a hover puts the cursor on a floor, a click goes down to it, the wheel moves a floor. Circle,
which retail only refuses, asks "Leave dungeon?" (retail's own question, in every language), and Yes
takes the party back to the dungeon's town as leaving the dungeon does, to the same place and with the
party recovered. Nothing is paid: no floor has been entered. In English its
floor words (B, Territory, Layer...), the floors' numbers and the bosses' names are drawn in the captions' font,
each fitted to the box its painted letters fill (`DrawFloorLabels`, `port/src/game/menu_draw.cpp`); other
languages keep the painted pictures.

The dungeon's name plate is a blank plate with the name written on it, in every language: the plate
(`lang/textures/plates/dungeon_name.png`, CC0, the disc's size) is laid over the names painted in the select's
sheet as it loads, and the select writes the dungeon's name from the game's own system messages (the world
map's), in capitals, in the painted names' colours and height (`port/src/ui/dungeon_plates.cpp`). Without the
plate the painted names stay.

It also warns of the floors that limit the party, always, since the warning changes nothing in play.
A limited floor's row has a `!` after its kill count, and with the cursor on it the window below says
what the limit is in the words the dungeon says it with on arrival (`dunmsd00`, messages 11, 13 and
14), so every language has them. The limits (`port/src/dungeon/limits.cpp`) are of two kinds:

- **Fixed:** floors whose script always limits them, read out of retail's floor scripts
  (`dun/script/dNN/event.stb`, program 100): Divine Beast Cave B7 (weapons can't be changed) and B11
  (only Xiao), Wise Owl Forest 4 (only Xiao) and 12 (only Goro), Sun and Moon Temple 5 (only Goro)
  and 13 (only Ungaga).
- **Rolled:** three or four floors of each dungeon after the first, rolled when the game begins
  (weapons can't be changed, or the party gets thirsty five times as fast) and kept in the save. A
  roll that lands on a floor the script builds from a fixed map, or on the boss's floor, never
  applies there, and is not warned of. A fixed limit wins over a rolled one, as the script sets it
  last.

## Random floors

A random floor is built from a seed the game draws as the floor starts (0 to 21,474), from the random numbers running at that
moment: everything drawn since the last floor (the floor select, for one, draws a number each frame it's open). Its back floor
is built straight after, from the numbers that seed goes on to give.

A seed doesn't decide a floor alone. Its rooms and stairs are the seed's, but the characters' key parts set into them depend on
the party size and the floor limit, and the boxes on those, on the packs and the conditions on their box lists, and on the
weapons held (a held weapon is turned down less in boxes, and each box turned down draws again). The floor's Atla, and its
whole back floor, depend on the Atla collected as well.

A pack's hook rule can give another seed (`vanilla:dungeon.floor_generating`, docs/HOOKS.md). A seed given to several floors
builds the same rooms and stairs on each, as the layout doesn't read the floor's number. Handlers in the game's code hear the
finished floors through `vanilla:dungeon.floor_generated`. Story floors and boss floors are built from fixed maps and reach
neither.

Once a floor is built (`_SET_RANDOM_MAP`), the floor's program places its monsters (`_LOAD_MONSTOR`), and each monster it places
reaches `vanilla:enemy.spawn`.

Packs' scripts may ask for other floors from now on (docs/SCRIPTING.md): a layout (`game.dungeons.set_layout`: how many rooms, the
square they're placed in and their sizes) and modifiers (`game.dungeons.set_modifiers`: percentages more rooms, monsters and treasure
boxes), lasting the session until the pack's scripts are suspended. They keep to the game's tables: its 20 by 20 grid, whose 16-square
corner holds the rooms (about six of the game's sizes on average, a few more at best), 16 rooms, 15 monsters (one of the 16 places left
free, as the game leaves it) and 24 box slots less the key's, a mimic taking one too: where boxes fill them, no mimic is placed. Every
front floor keeps its Map and Magical Crystal. A layout the builder can't make a whole floor of in 8 tries (two rooms, the stairs and the
back floor's entrance placed) is built to the game's shape instead, its draws going on, said in the log. The game gathers the places it
puts boxes, Atla and monsters, and the stairs' and the entrance's candidates, from the grid's top rows down, to a number: on a floor of
many rooms they gather in the upper ones. With nothing asked, every
number is the game's, and the floors are retail's to the draw (`DungeonFloorBuild.BuildsTheSameFloorsAsBefore`).

## Events

Changes to how a dungeon's events play, each off unless `gameplay/dungeon/rules.json` turns it on, so
without one the game plays as retail. A datapack turns them on (the Quality of Life pack does).

### The changes

| Change | What it does | Where |
|---|---|---|
| Key item filter (`key_item_filter`) | An event's item window lists only the items the event takes: a floor's exit its item, a back floor's entrance its item, a locked door its key, a quest event its item. Retail listed the whole bag. A window that names no items still lists them all. | `BtMiniItemSelect_Loop` (`port/src/game/btitem.cpp`); the board's `EVENT_ITEM_MODE_USABLE` (`port/src/game/menu_save.cpp`) |
| Auto-open locked doors (`auto_open_locked_doors`) | Cross at a locked room door opens it when the bag holds a key for the dungeon's locked doors, using the key up as choosing it would. Without one, Cross does as in retail. | `AutoOpenLockedDoor`, `TakeAutoKey` (`port/src/dungeon/doors.cpp`), at the event press in `port/src/game/dun/movechara.cpp` |

The items an event takes are the ones its script names (`_ITEM_USE_WINDOW`). A door is told by the map
part that placed its event (`CDungeonEvent::parts_id`, one of the `MAP_PARTS_ROOM_GATE_*`): Cross there
runs the door's script as Square does, asking for an item, and its window is given the key without
opening. Which key that is comes from the items' `DungeonKey` trait (docs/ITEM_FRAMEWORK.md, "Traits"),
so a pack that gives the doors another key changes it here too.

### Rules document

`gameplay/dungeon/rules.json`, read as the item documents are (docs/ITEM_FRAMEWORK.md, "Datapacks"):
the highest-priority usable document, then the data's own, or every change off. A switch left out is
off. The document as compiled is tracked in `port/gameplay/dungeon/rules.json`, every switch off.

```json
{
  "schema_version": 2,
  "kind": "dungeon_rules",
  "key_item_filter": true,
  "auto_open_locked_doors": true
}
```

`darkcloud --export-gameplay <directory>` writes it with every switch off.
