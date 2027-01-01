# Gameplay documents

The rules every gameplay document follows, whichever framework reads it: how a document is found, its kind and
version, what is reported, and how a pack's patch changes another's. Each framework's doc says what its documents
hold. How packs are turned on and ordered is docs/ITEM_FRAMEWORK.md, "Datapacks".

## Packs

A pack is a folder in `datapacks/` (docs/ITEM_FRAMEWORK.md, "Datapacks"), or the same kept as a ZIP, `<name>.zip`, read in
place (2026-12-22, `platform/pack_zip.hpp`): its files at the archive's root, or, where everything lies under one folder
and `modpack.json` isn't at the root, under that folder (macOS's `__MACOSX/` left out). The game reads entries stored or
deflated, named with `/` between folders and no `\`, `:` or empty parts; an archive with any other is refused whole, and
the launcher won't add it. `datapacks.json` names it by `<name>`; a folder of that name wins over the ZIP. Its files show in
the log as the archive's path, a slash and the file's. The launcher's Mods page lists ZIP packs, and **Add a pack (ZIP)**
copies one into the folder. Its `modpack.json` says who it is and what it needs:

```json
{
  "schema_version": 2,
  "kind": "datapack",
  "id": "bakery",
  "name": "Bakery",
  "version": "1.2.0",
  "author": "Someone",
  "description": "Bread in every dungeon.",
  "api": 1,
  "game": ">=1.0.0 <2.0.0",
  "dependencies": [
    { "id": "lures", "version": ">=0.2.0" },
    { "id": "enhanced_fishing", "optional": true },
    { "id": "no_bread", "incompatible": true }
  ],
  "load_after": ["qol"]
}
```

- **`id`**: lower-case letters, digits and underscores; the folder's name when left out. Its items' IDs are best in the
  same namespace (`bakery:rye_loaf`). Not `vanilla` or `game`, the namespaces of the game's own things: a pack of either ID isn't
  loaded, and the launcher and the log say so.
- **`api`**: the mod API the pack was made for. This version serves 1 (`noktus::packs::kModApi`,
  `include/noktus/pack_manifest.hpp`); a pack made for a later one is said to be, and loads all the same.
- **`compat`**: `"moonfactory"` for a pack whose scripts were written for MoonFactory, whose events of three names mean
  something else (docs/SCRIPTING.md, "Packs written for MoonFactory"); left out for this game's own names.
- **`game`**: the game versions it was made for, shown to the player and said when the game is outside them; it
  loads all the same, as `api` is what decides what a pack can rely on.
- **`dependencies`**: packs it needs, each with a version range (`version`, left out for any). `optional` marks one it
  uses when it's on and is fine without; `incompatible` one it can't run with. **`load_after`**: packs it goes after
  when they're on, without needing them.
- **`settings`**: choices the player makes for the pack in Options, **Mods** (below, "Pack settings").

A range is comparisons separated by spaces (`>=`, `>`, `<=`, `<`, `=`, then a version), all of which must hold; a
version alone means that version or later. Versions compare as semantic versions: `0.10.0` is after `0.9.0`, and a
pre-release such as `1.2.0-rc.1` comes before `1.2.0`, so `"game": ">=1.0.0-0"` takes the release candidates of
1.0.0 too where `">=1.0.0"` doesn't. A required dependency whose ID or range can't be read can't be met, and the pack
isn't loaded; an optional or incompatible one that can't be read is left out, said.

**A pack whose dependencies fail isn't loaded**: one it needs isn't on (or isn't loaded itself), or is outside the
range it asks. A pack that needs it then isn't loaded either. Of two packs that can't run together, both otherwise
loading, the earlier in the load order isn't loaded: the later wins, as it does everywhere. **The rest is said**, and
the pack loads in the order the player chose: a pack it needs, uses or goes after that comes after it (with where to
move it), an optional one outside its range, a later mod API or game, two packs with one ID, and what in a manifest
can't be read. The launcher's Mods page shows all of it under each pack, as the player switches and orders them, and
the game says the same in its log (`datapacks: <pack>: ...`) as it starts. A manifest of version 1 (a name, version,
author and description) still reads; a folder without one is a pack named after its folder.

## Checking a pack

`tools/datapacks` holds a JSON Schema for every kind above and the packs' own files, and a validator for what a schema
can't check (IDs across files, build-up links, fixed fields): `python tools/datapacks/validate.py --check-ids <pack>`.
Pointed at the schemas (its README), an editor completes and checks a pack's files as they are typed. The schemas are
generated from the game's own documents and readers, and CI fails when they're stale or refuse a shipped document.
docs/DOCUMENT_KINDS.md, written with them, lists every kind: its files, how packs' copies of it combine and its doc.

## Finding a document

A gameplay document is a JSON object under `gameplay/` in a datapack or in the data, with a `kind` and a
`schema_version`. A **full document** (`gameplay/items/prices.json`, say) is taken from the highest-priority pack
that has a usable one, else the data's own, else the table as compiled. A **patch** (`prices.patch.json`, kind
`prices_patch`) is taken from every pack that has one, the lowest priority's first, and applied over the full
document, so a later pack's change wins where two change the same thing.

## Versions

Every kind has a schema version of its own, 2 for each today (`platform/native_config.hpp`, `native_config::Kind`).
For gameplay documents 1.0 starts at 2: one of version 1, from before the IDs (2026-12-06), is refused, saying so. (A pack's
`modpack.json` reads at 1 and 2; `datapacks.json` and `copies.json` are 1.) A document's `schema_version` is its form, and the
game refuses a later one it can't read; a pack's `api` (above) is the mod API it was made for, and one made for a later API
loads all the same, said: only what this version has works.
When a kind's version is raised, its reader gains an upgrade from the version before, and a document of an older
version is brought up to the current one as it is read, so a pack made for an earlier version keeps working. One
made for a later version of the game is refused, saying so. The packs of the mod API's version 1 (`port/src/tests/packs_v1`: every kind,
in every form version 1 promises) are frozen at 1.0, and every later build must load them with nothing refused, nothing
reported but the conflicts they make on purpose (a later pack's full document over an earlier one's), and the schemas take
them.

## IDs

Documents name things by ID, `vanilla:` and a name for the game's own, a pack's namespace and a name for a pack's
(`mypack:frost_blade`):

| Thing | IDs | Where documents name them |
|---|---|---|
| Items, weapons, attachments | `vanilla:repair_powder`, `vanilla:weapon_dagger`; a pack's from its documents | everywhere an item is named; an item table's row by `id` (or `item_no`, or both when they agree) |
| Monster species | `vanilla:cave_bat`; a pack's from its documents (docs/ENEMIES.md, "Custom species") | enemy floors, monster spheres, monsters' legs, tags, quests' kill counters, hook rules |
| Fish, fishing places | `vanilla:fish_5`, `vanilla:norune` (docs/FISHING_FRAMEWORK.md) | the fishing tables |
| Dungeons | `vanilla:divine_beast_cave`, `vanilla:wise_owl_forest`, `vanilla:shipwreck`, `vanilla:sun_and_moon_temple`, `vanilla:moon_sea`, `vanilla:gallery_of_time`, `vanilla:demon_shaft` | loot, enemy floors, dungeon keys, Georama's Atla (the first six), quests |
| Towns | `vanilla:norune`, `vanilla:matataki`, `vanilla:queens`, `vanilla:muska_lacka`, `vanilla:yellow_drops`, `vanilla:dark_heaven_castle` | Georama's parts, quests (the first five) |
| Shops and their keepers | `vanilla:gaffer_early`; a keeper `vanilla:keeper/gaffer` (docs/SHOPS.md) | shop stock and its patches, quests |
| Hooks | `vanilla:combat.monster_damage` (docs/HOOKS.md) | hook rules, scripts' hook handlers |
| UI scenes and themes | the game's screens `game:floor_select` and the like (docs/UI_FRAMEWORK.md); a pack's in its namespace | scenes that open others, stand in for the game's, quests' `show_scene` |
| A pack's tags, hook rules and script attachments | in the pack's namespace, `mypack:snacks` | each other, by ID |
| Quests | a pack's own (docs/QUEST_FRAMEWORK.md) | quests |

A dungeon or town may also be given by its bare name (`"norune"`) or the game's number (0 for the first), as
documents did before the IDs, so packs made then still read; the game's own documents write the IDs. Still by number:
a town's Georama parts and elements, villagers, the game's flags and numbers, and floors.

## Tags

A tag is a group of items, monster species or fish species that any pack can add to (2026-12-22), which a list can name
instead of listing IDs: `#namespace:name`. A tag is a document of its own, `gameplay/tags/<namespace>.<name>.json`
(`:` and `/` as `.`, the file named for its ID), kind `tag`:

```json
{ "schema_version": 2, "kind": "tag", "id": "mypack:snacks", "of": "item",
  "values": ["vanilla:bread", "vanilla:cheese", "#vanilla:trait/fish"], "optional": ["otherpack:honey_cake"] }
```

- **Every pack's file of a tag is merged**, the data's and then each pack's from the lowest priority up, its members in the
  order given, each once. `"replace": true` throws away what earlier packs gave it, said as a conflict. Every file of a tag
  must say the same `of`: `item`, `species` (or `monster`, the same, as packs made before 2027-01-01 say) or `fish`.
- **Members:** IDs, and other tags (`#...`), whose members take their place. An ID nothing loaded has is said and left out;
  one under `optional` is left out without a word, so a pack can name another pack's things without depending on it. A tag
  that includes itself, through others or not, is said and the include left out.
- **The game's own tags:** each of the items' traits (docs/ITEM_FRAMEWORK.md, "Traits") as `#vanilla:trait/<trait>`:
  `consumable`, `throwable`, `kept`, `quick_slot`, `attachment`, `weapon`, `bait`, `rod`, `fish`, `sellable`, `key_item`,
  `quest_item`, `dungeon_key`. `vanilla:` is the game's own namespace, as for items: a pack gives no other tag in it, and
  makes one of its own that includes it. A pack may **add** to a trait's tag, its own `vanilla.trait.<trait>.json` (never
  `replace`, never taking the game's members out), and the game's rules ask three of them (below).
- **Each tag is worked out on its own**, so one inside a loop gets the same members whichever tag the loop is met from.
- **Where a tag can be named** (as the documents are read at start-up, `tags::Expand`, its members in its order):
  the dungeons' box lists and the clown's offers (docs/DUNGEON.md), whole or edited, where every member counts towards the
  list's most (128 items a box list, 64 an offer) and a member listed twice is drawn twice as often; the floors' species lists
  (docs/ENEMIES.md), where a species already listed isn't put in again and the members count towards the nine; the
  shops' goods (docs/SHOPS.md), where every member counts towards the shop's 60; a hook rule's `if` (docs/HOOKS.md), on fields
  of items or species; a quest's `monsters_killed` counter, its species, and its `items_picked_up` and `items_used` counters,
  their items; and a quest's `has_item_with`, which counts the tag's items together (docs/QUEST_FRAMEWORK.md). Naming a tag
  nothing gives refuses the document, as a bad value does. The validator checks a tag is named rightly, but can't count its
  members against those limits.
- A tag's file lies directly in `gameplay/tags/`; one in a folder under it isn't read.
- Tags are read after the items and the fish species, before the documents that name them (`tags::Load`).
- **The game's rules ask three trait tags** where retail read the item's kind bit (`item::KindIs`), so a member, a pack's
  item, the game's or another pack's, behaves as one there (bag items):
  - `#vanilla:trait/kept`: the trash refuses it and shops won't buy it (retail's key items, story items, fishing rod and
    the allies' favourite foods);
  - `#vanilla:trait/throwable`: in a quick slot it's thrown, and used on a character in a dungeon it does its thrown effect
    (bombs, gems, fruit, stones, Holy Water);
  - `#vanilla:trait/consumable`: using it heals and quenches by its own values (the waters, bread, chicken, cheese, Mellow
    Banana).

  Without packs each holds exactly the items whose row has the bit. A tag says only that an item is one; what it does comes
  from its own data (`use_flags`, `vol`; a thrown item's effect from retail's code for that item), so a new item added to
  `throwable` is thrown but has no effect of its own.

## Pack settings

A pack can let the player choose (2026-12-22): switches, choices and numbers, declared in its `modpack.json` and shown in
Options, **Mods** (`noktus::packs::ReadSetting`, `options::Pages`):

```json
"settings": [
  { "id": "party_pool", "type": "switch", "default": true,
    "sets": [{ "document": "gameplay/qol/features.json", "field": "/party_pool_restoration" }] },
  { "id": "bite_speed", "type": "choice", "default": "normal",
    "choices": [{ "id": "slow", "value": 0.5 }, { "id": "normal", "value": 1.0 }],
    "sets": [{ "document": "gameplay/fishing/places.json", "field": "/places/0/bite/speed" }] },
  { "id": "floor_count", "type": "number", "default": 3, "least": 1, "most": 9, "step": 1,
    "sets": [{ "document": "gameplay/dungeon/rules.json", "field": "/some_number" }] }
]
```

- **`type`:** `switch` (true or false), `choice` (each choice's `value`, any JSON) or `number` (from `least` to `most`
  in `step`s, 1 if left out; a whole number written as one where they're all whole).
- **`sets`:** where the value goes: the pack's own documents, by their path from its folder, and a field in each as a JSON
  pointer. One setting may set several fields.
- **`character`:** `true` for a setting each character keeps of its own (2026-12-29): offered in the New Game window, kept in the
  character's `character.json`, laid over the player's choice while that character is played (docs/PC.md, "Character settings"), and
  changed in Options for the character in play, without the `*`. One that sets fields may set only documents the game reads again as a
  character loads: `gameplay/qol/features.json` and the item tables' patches (`gameplay/items/items.patch.json` and the like); one that
  sets another is said and stays the player's. The Quality of Life pack's water, Auto Repair and Repair Powder switches and the Improved
  Weapon UI's tablet are characters'.
- **Holding a setting** (2026-12-30): a manifest's `"holds"` names character settings the pack needs at a value while it's on, by
  config key: `{"holds": {"packs.improved_weapon_ui.enabled": true, "game.element_quick_select": true}}` (the game's own are
  `game.element_quick_select`, `input.controls` and `input.camera`; a pack's, `packs.<pack>.<setting>`). While a character is played the
  held value is in force, laid over the character's own (and the player's), never kept in its `character.json`: switched off, the pack
  gives the character its own choice back; at the title nothing is held. The New Game window and Options show the row greyed at the held
  value, its help naming the pack, and a change to it is undone. A key that isn't a character's setting, or a value it can't take, is
  said and left out; two packs holding one key at different values are a conflict, the later pack's used.
- **`live`:** `true` for a setting the game asks as it plays instead (2026-12-29), which then sets no documents: it counts the
  moment the player changes it, without the `*` (`datapacks::SettingNow`). A pack's scene standing in for one of the game's
  screens is switched by one (docs/UI_FRAMEWORK.md, "Packs standing in for the game's screens").
- **Its text** is the pack's strings in its `lang/` files: `pack.<pack id>.setting.<id>` its label,
  `.help` its help and `.choice.<choice id>` a choice's name, the English in `lang/en_gb.json`. A setting without them
  shows its ID, words apart; a switch shows On and Off as the game's own switches do.
- **The player's choices** are kept per player in `config.json` (`"packs": {"qol": {"party_pool": false}}`), and take
  effect at the next start, which the page's `*` says: as a pack's document is read, each setting's value is written at its
  fields before its reader sees it, so every kind's documents can be set without the frameworks knowing. A choice the
  setting can't take reads as its default.
- **What's said:** a setting that can't be read (an unknown type, a default it can't take, a document outside the pack's
  `gameplay/`, a field that isn't a JSON pointer, an ID given twice) is left out; a field its document lacks is left out of
  it; and a document whose reader refuses it with the settings' values is read as the pack wrote it. A setting of a document
  the pack doesn't hold, or one the game never reads from that pack (another pack's copy wins, or the game reads only its
  own), does nothing without a word in the game: `tools/datapacks/validate.py` says when the pack lacks the document or
  the field.
- Options' Mods page lists each loaded pack with settings by its name; with none, a row says so. Confirming a pack opens its
  own page: its name the heading where the tabs were, a row a setting. Reset Page there forgets that pack's choices only, and
  Circle goes back to the list (the owner's, 2026-12-23). The pack pages come after the tabs in `options::Pages()`
  (`Page::parent`, `Row::enters`). A pack's actions its scripts bind (docs/SCRIPTING.md, `input.bind`) follow its settings there,
  a row each the player rebinds as a Bindings row (`Row::pack_action`, saved as config.json's `input.pack_bindings`), and a pack
  with actions and no settings is listed by its ID; Reset Page puts them back on the pack's own keys. The pages are made again as
  the actions change (`input::pack_actions::Generation`).

## Conditions

Any gameplay document may say when it applies (2026-12-22), with `when` beside its `kind`:

```json
{ "schema_version": 2, "kind": "dungeon_loot_patch", "when": { "pack_loaded": "enhanced_fishing" }, "dungeons": [ ... ] }
```

- A document's `when` is checked as it's read at start-up, so it takes what can be known then: `pack_loaded` (a pack by
  its manifest's `id`, else its folder's name), and `all`, `any` and `not` of that. A document whose `when` isn't met is
  left out without a report (said in the log), and where one document wins (a full table, rules), the one below it (a lower
  pack's, or the data's) is used as if it weren't there; a `when`
  naming anything else refuses the document. A document every pack's copy of is read (a patch, a tag, `music.json`) is
  simply left out. A custom item or quest left out so is missing from saves made with it once the other pack is gone, as
  when its own pack is. The conflicts the report lists (two packs holding one file) are worked out from the files, before
  any `when` is checked, so a file whose `when` isn't met can still be listed as used.
- Where the game reads a document's data at use time, an entry may carry a `when` checked then, in the quests'
  vocabulary (docs/QUEST_FRAMEWORK.md, section 3) but for a quest's own `at_stage`, `at_stages` and `var_at_least`:
  today the dungeons' box lists (docs/DUNGEON.md, "Loot"), the shops' goods (docs/SHOPS.md) and a hook rule as a whole, its
  `condition` (docs/HOOKS.md). The quests' vocabulary has `pack_loaded`,
  `party_size_at_least`, `in_dungeon` and `floor_between` as well (`quest::ParseWorldCondition`).

## What is reported

Each line starts `config: <file>:`, naming the file the document came from (a pack's file as the log shows it, or
the data's path).

- **A document that can't be used** says why, and the next one is tried (for a patch, the pack's patch is left out
  whole and the others still apply).
- **Fields the game does not read** are named together in one line, and the rest of the document is used: a
  misspelt or renamed field is said rather than ignored without a word.
- **An ID no loaded pack defines** is said and left out of its list, the rest kept.
- **A conflict**, two packs setting one thing, is said; the later pack wins as always. That is a file two packs hold,
  which the game reads from the later alone (not a patch, a `lang/` file, a tag, `music.json`, the combat rules, the monsters'
  spheres or the legs document, read from every pack, nor a pack's scripts, read from that pack alone, nor a file the game never
  reads: one at a pack's root, as its manifest, README or licence, or a `.md` or `.txt` note); a field of an item table two
  packs' patches set otherwise; a combat rule two packs set otherwise (docs/COMBAT_FRAMEWORK.md, "Poise"); a list, or a dungeon's
  chance, one pack's patch replaces after another pack's changed it (adding to or taking from it builds on it instead); a build-up
  link another pack set; a sequence two packs' `music.json` give recordings for (docs/SOUNDTRACK.md, "From packs"); a species two
  packs' monsters' spheres or legs give otherwise (docs/COMBAT_ACTIONS.md, "Monsters"; docs/MODEL_FRAMEWORK.md, "Feet on the ground"); and a region of a
  picture two packs' documents stand models in for (docs/MODEL_FRAMEWORK.md, "Stand-ins"), where the later pack's keeps it. A
  pack changing the game's own data, or its own (one of its custom weapons' links, say), isn't a conflict.

As the game starts it writes all of it, with the packs that weren't loaded ("Packs" above), to `mod_report.json` in the save folder, and
again as it closes, with what it found during the run (a script's errors, docs/SCRIPTING.md; a hook's refusals, docs/HOOKS.md); the
launcher's Mods page shows it from the last run:

```json
{
  "schema_version": 1,
  "kind": "mod_report",
  "order": ["qol", "bakery"],
  "entries": [
    { "kind": "conflict", "source": ".../bakery/gameplay/items/items.patch.json",
      "message": "vanilla:repair_powder vol: replaces what .../qol/gameplay/items/items.patch.json set",
      "part": "vanilla:repair_powder vol",
      "values": [ { "source": ".../qol/gameplay/items/items.patch.json", "value": 0 },
                  { "source": ".../bakery/gameplay/items/items.patch.json", "value": 2 } ] }
  ]
}
```

`order` is the packs switched on and found, in their order; an entry's `kind` is `problem`, `refused` (a pack not
loaded) or `conflict`, whose `values` are each pack's, the winner's last (`null` for a file, or for an addition to a
list).

## Patches

A patch names only what it changes; everything it doesn't name stays as the documents before it left it.

- **Rows** are known by their key (an item's `id` or `item_no`, or both when they agree, a dungeon's `dungeon`, a build-up link's two weapons). A row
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
| `items_patch`, `item_common_patch`, `attachments_patch`, `weapons_patch`, `bait_patch`, `prices_patch` | the item tables (docs/ITEM_FRAMEWORK.md) | `id` or `item_no` (both when they agree) | any field; a field of several values is replaced whole |
| `weapon_buildup_patch` | the build-up chart (docs/ITEM_FRAMEWORK.md, "Build-up") | a link's `from` and `into` | its needs, or `remove` |
| `dungeon_loot_patch` | the dungeons' loot (docs/DUNGEON.md, "Loot") | `dungeon` | `chests` and `back_floor_chests` (all lists, or by floor), `clown` and `back_floor_clown` (the halves named, each offer a list), `turned_down` (the items named) |
| `enemy_floors_patch` | the floor lists (docs/ENEMIES.md) | `dungeon` | `floors` and `back_floors`, by floor number |
| `enemy_species_patch` | the species' stats (docs/ENEMIES.md, "Stats") | the species' ID | any field; `element_damage`, `damage_taken` and `poise` by key, `poise` null for none |
| `shop_patch` | the shops' stock (docs/SHOPS.md) | `shop` (an ID or number) or `keeper` (every list of theirs) | `items`: a list replaces the goods, keeping the packs' additions; `add` is never a conflict; a pack's own new shop |

The combat rules (`combat_rules`, docs/COMBAT_FRAMEWORK.md, "Poise") are each pack's fields over the defaults, as a patch's are. The
other kinds have no patch: a pack replaces their document whole (fishing's tables, Georama's, the dungeon rules
and keys, QoL, the characters' combat actions, the wind, the grass, the vegetation), or names what it changes by an ID the way
combat's monsters and the legs document do (each pack's species replacing an earlier's, a conflict where it differs), or adds
documents of its own, one a file (custom items, weapons and attachments, custom species, fish species, quests, hook rules, script
attachments, UI scenes and themes).
