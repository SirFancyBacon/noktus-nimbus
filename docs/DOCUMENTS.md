# Gameplay documents

The rules every gameplay document follows, whichever framework reads it: how a document is found, its kind and
version, what is reported, and how a pack's patch changes another's. Each framework's doc says what its documents
hold. How packs are turned on and ordered is docs/ITEM_FRAMEWORK.md, "Datapacks".

## Finding a document

A gameplay document is a JSON object under `gameplay/` in a datapack or in the data, with a `kind` and a
`schema_version`. A **full document** (`gameplay/items/prices.json`, say) is taken from the highest-priority pack
that has a usable one, else the data's own, else the table as compiled. A **patch** (`prices.patch.json`, kind
`prices_patch`) is taken from every pack that has one, the lowest priority's first, and applied over the full
document, so a later pack's change wins where two change the same thing.

## Versions

Every kind has a schema version of its own, 2 for each today (`platform/native_config.hpp`, `native_config::Kind`).
When a kind's version is raised, its reader gains an upgrade from the version before, and a document of an older
version is brought up to the current one as it is read, so a pack made for an earlier version keeps working. One
made for a later version of the game is refused, saying so.

## What is reported

Each line starts `config: <file>:`, naming the file the document came from (a pack's file as the log shows it, or
the data's path).

- **A document that can't be used** says why, and the next one is tried (for a patch, the pack's patch is left out
  whole and the others still apply).
- **Fields the game does not read** are named together in one line, and the rest of the document is used: a
  misspelt or renamed field is said rather than ignored without a word.
- **An ID no loaded pack defines** is said and left out of its list, the rest kept.

## Patches

A patch names only what it changes; everything it doesn't name stays as the documents before it left it.

- **Rows** are known by their key (an item's `item_no`, a dungeon's `dungeon`, a build-up link's two weapons). A row
  changes only the fields it names.
- **A list** given as a list replaces the one before. Given as an object instead, it changes it:

  ```json
  { "remove": ["vanilla:dasher"], "add": ["vanilla:statue"] }
  ```

  `remove` takes away every copy of each entry it names, then `add` puts its entries at the end, so packs that add to
  the same list all keep theirs. On a floor's species, an entry already there isn't added again; where copies count
  (a box list, in which an item listed twice is drawn twice as often), each add is one more. A patch that leaves a
  list too long, or too short where one must hold something, is refused whole.
- **Lists by key** (a dungeon's floors, its box lists by floor) change only the keys the patch names.

| Patch kind | Of | Rows by | What a row may change |
|---|---|---|---|
| `items_patch`, `item_common_patch`, `attachments_patch`, `weapons_patch`, `bait_patch`, `prices_patch` | the item tables (docs/ITEM_FRAMEWORK.md) | `item_no` | any field; a field of several values is replaced whole |
| `weapon_buildup_patch` | the build-up chart (docs/ITEM_FRAMEWORK.md, "Build-up") | a link's `from` and `into` | its needs, or `remove` |
| `dungeon_loot_patch` | the dungeons' loot (docs/DUNGEON.md, "Loot") | `dungeon` | `chests` and `back_floor_chests` (all lists, or by floor), `clown` and `back_floor_clown` (the halves named, each offer a list), `turned_down` (the items named) |
| `enemy_floors_patch` | the floor lists (docs/ENEMIES.md) | `dungeon` | `floors` and `back_floors`, by floor number |

The other kinds have no patch: a pack replaces their document whole (fishing's tables, Georama's, the dungeon rules
and keys, QoL), or adds documents of its own, one a file (custom items, weapons and attachments, fish species,
quests).
