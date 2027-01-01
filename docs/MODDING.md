# Making mods

Where to start when making a mod for Noktus Nimbus: what a pack is, what one can change and where each is described,
the tools, and what stays working from version to version.

## A pack

A mod is a **pack**: a folder in `datapacks/` beside the game's data, or the same folder kept as a `.zip` (the launcher's Mods
page, **Mods folder**, opens it, and **Add a pack (ZIP)** copies one in; README.md, "Where things are", has the download's
layout). It holds files at the paths the game reads
them from, and a `modpack.json` saying who it is and what it needs (docs/DOCUMENTS.md, "Packs"). Its `id` is the
namespace its own items, weapons and quests are best named in (`bakery:rye_loaf`); left out, it is the folder's name.
The player turns packs on and orders them on the launcher's Mods page; where two change the same thing, the later one
wins, and the game says so.

The smallest pack that does something, a folder `cheap_bread`:

`cheap_bread/modpack.json`

```json
{ "schema_version": 2, "kind": "datapack", "id": "cheap_bread", "name": "Cheap Bread", "version": "1.0.0", "api": 1 }
```

`cheap_bread/gameplay/items/prices.patch.json`: Bread costs 1 in the shops, and sells for nothing (or buying it cheap
and selling it would make money without end)

```json
{ "schema_version": 2, "kind": "prices_patch", "prices": [ { "id": "vanilla:bread", "buy_price": 1, "sell_price": 0 } ] }
```

A pack you add starts off: switch it on on the launcher's Mods page, save, and start the game. If anything in it can't
be used, the game says so as it starts, in `mod_report.json` in the save folder, and the launcher's Mods page shows it
from then on: it shows the last run's, so start the game again after changing a pack.

## A pack's folders

A pack holds its files at the paths the game reads them from; a file the game doesn't ask for is never read. Paths use `/`
between folders and match with letter case aside (A to Z only). A pack kept as a ZIP holds the same, at the archive's root or
under one folder (docs/DOCUMENTS.md, "Packs").

```
mypack/                     the folder's name is the pack's ID where modpack.json gives none
  modpack.json              who the pack is, what it needs, its settings (docs/DOCUMENTS.md, "Packs")
  copies.json               files of the pack that also stand at other paths (docs/PC.md, "Game data")
  README.md, LICENSE, ...   not read, unless a document names it: any other file at the root, and any .md or .txt note
  gameplay/                 the documents: the game's tables and changes to them, the pack's own things (below)
  lang/<language>.json      the pack's strings and changed messages, a file a language (en_gb.json, fr_fr.json...)
  scripts/main.luau         the main script, run as the game starts; the pack's other scripts, attached to things, in scripts/ too
  textures/...              pictures in place of the game's, at its texture paths (export-png writes them there)
  chara/, dun/, gedit/...   models, and their actions, in place of the game's, at the paths export-model writes them to
  sound/..., *.sound.json   the game's sound as published: each archive's beside it (sound/set/snd0.sound.json, its sequences
                            in sound/set/snd0.sound/), sound/banks/, sound/tbl/ (docs/AUDIO_FRAMEWORK.md, "What is published")
  any other folder          the pack's own files its documents name: icons, models, pictures, recordings
```

`gameplay/` holds these, each in the folder shown; a `*` file holds one thing and is named for its ID, `mypack:frost_blade` as
`mypack.frost_blade.json`, and a tag's file adds to that tag, the game's or another pack's included. docs/DOCUMENT_KINDS.md says
what each is, how packs' copies of it combine and which doc describes it.

<!-- gameplay folders: written by tools/datapacks/build_schemas.py from its FILE_MATCH -->
```
gameplay/
  audio/             music.json
  combat/            actions.json, monsters.json, rules.json
  dungeon/           loot.json, loot.patch.json, rules.json
  enemies/           floors.json, floors.patch.json, species.json, species.patch.json
  enemies/custom/    *.json
  fishing/           fish.json, places.json, prizes.json
  fishing/species/   *.json
  georama/           atla.json, parts.json
  hooks/             *.json
  items/             attachments.json, attachments.patch.json, bait.json, bait.patch.json, buildup.patch.json,
                     dungeon_keys.json, item_common.json, item_common.patch.json, items.json, items.patch.json,
                     prices.json, prices.patch.json, weapons.json, weapons.patch.json
  items/attachments/ *.json
  items/custom/      *.json
  items/weapons/     *.json
  qol/               features.json
  quests/            *.json
  scripts/           *.json
  shops/             shops.patch.json, stock.json
  tags/              *.json
  ui/scenes/         *.json
  ui/themes/         *.json
  visuals/           grass.json, legs.json, vegetation.json, wind.json
```
<!-- end of gameplay folders -->

- **The pack's own files** go at any path its documents name, as long as the game has no file of its own there, which the pack's
  would replace: the docs' examples use `icons/frost_dagger.png` (an item's icon), `models/frost_dagger.glb` (a weapon's or a
  species' model), `music/norune.ogg` (a recording `music.json` plays) and `ui/board.png` (a scene's picture). The High Detail
  Meshes pack keeps its stand-in models under `props/` and `vegetation/`.
- **Files at the game's paths** (the documents, textures, models and sound above) replace the game's own, or add to it where
  docs/DOCUMENT_KINDS.md says they combine by entry: start from the game's exports (Tools, below), whose textures, models and
  tables come out at the paths a pack holds them, and keep the path. The disc's own files (a `.pak`, a `.chr`) are never read
  from a pack.
- **Not in a pack:** the player's files, `datapacks/datapacks.json` (the packs switched on), `config.json`, `soundtrack.json`,
  `lang/patches/` and the Controller Layout pictures, are read outside the packs, where docs/DOCUMENT_KINDS.md, "Outside
  packs", says. Nor are the game's own screens, `gameplay/ui/scenes/game.*.json`: a pack's scene stands in for one
  instead (docs/UI_FRAMEWORK.md, "Scenes from packs").

## What a pack can change

docs/DOCUMENT_KINDS.md lists every kind of JSON document the game reads, those a pack holds and those it reads outside the packs,
one row each: where its files go, its `kind`, how packs' copies of it combine and the doc that describes it.

| To change | Read |
|---|---|
| How every document is found, versioned, patched and reported; IDs; tags (groups any pack adds to); conditions; settings the player chooses in Options, Mods | docs/DOCUMENTS.md |
| Items: the tables, prices, custom items, bait, keys | docs/ITEM_FRAMEWORK.md |
| Weapons and attachments: custom ones, abilities and traits, the build-up chart, icons and models | docs/ITEM_FRAMEWORK.md ("Build-up", "Custom weapons", "Custom attachments", "Icon pictures", "Custom models") |
| Quests: stages, NPC dialog choices, conditions, steps, shops | docs/QUEST_FRAMEWORK.md, docs/DIALOG_FRAMEWORK.md |
| UI scenes (a board or a menu a quest shows, HUD elements, journal pages; the game's pictures or the pack's own) and themes (looks over the game's) | docs/UI_FRAMEWORK.md, "Scenes from packs" |
| Fishing: fish, species, places, prizes, the bite and fight | docs/FISHING_FRAMEWORK.md |
| Shops: what each sells, from when, at what price; a pack's own shop | docs/SHOPS.md |
| The game's decisions (a hit's damage...): rules that adjust them | docs/HOOKS.md |
| Code of the pack's own: Luau scripts on the game's events | docs/SCRIPTING.md; every call, event and hook in docs/SCRIPT_API.md; what stands for each of Jeffie's (MoonFactory's) operations in docs/MOONFACTORY.md |
| Dungeons: loot, the clown, rules | docs/DUNGEON.md |
| The monsters on each floor, each species' stats, new species and elites | docs/ENEMIES.md |
| The Georama: towns' parts, Atla | docs/GEORAMA.md |
| Quality of Life switches | docs/QOL.md |
| Textures (the game's size, or 2, 4 or 8 times its detail); one picture standing at several paths (`copies.json`) | docs/PC.md, "Game data" (a datapack replaces a texture's picture) |
| Models (standard glTF) | docs/MODEL_FRAMEWORK.md, section 6 |
| Models drawn in place of the game's flat cut-out cards (trees, vines, fences) | docs/MODEL_FRAMEWORK.md, "Stand-ins"; docs/VEGETATION.md |
| Animations: a model's actions edited in its export | docs/STANDARD_MOTIONS.md, section 6 |
| Where monsters' feet are, for feet on the ground (`legs`) | docs/MODEL_FRAMEWORK.md, "Feet on the ground" |
| Grass and the wind | docs/GRASS.md, "The document"; docs/WIND.md, "The document" |
| Characters' attacks: the frames their hits are live, the spheres' size, their shots, sounds, trails, lunges, shakes and wear | docs/COMBAT_ACTIONS.md |
| Monsters' spheres: what they hit with, are hit on, block with (an export of the game's own to start from) | docs/COMBAT_ACTIONS.md, "Monsters" |
| What made each hit (its move and step, a monster's attack by its action and point), the poise and stamina damage attacks deal | docs/COMBAT_FRAMEWORK.md, "Hits" |
| Holding a monster from its script: a down, a stagger, its own motions by name, from scripts | docs/COMBAT_FRAMEWORK.md, "Enemy control" |
| Sound and music: the game's sounds by path, recordings in place of its music | docs/AUDIO_FRAMEWORK.md; docs/SOUNDTRACK.md, "From packs" |
| Text in every language, the game's messages | docs/LOCALIZATION.md |

## Tools

- **The game's art to start from:** the launcher's Mods page, **For mod makers**: Export textures (PNG) and Export
  models (one `.glb` each, for Blender, its textures in it).
- **The game's tables, monsters, text and API as files:** the commands below.
- **Checking a pack:** `tools/datapacks` holds a JSON Schema for every document and a validator:
  `python tools/datapacks/validate.py --check-ids <pack>`. Pointed at the schemas (its README), an editor completes and
  checks a pack's files as they're typed.
- **What the game found:** `mod_report.json` in the save folder, written as the game starts and again as it closes:
  problems (a script's errors among them), packs not loaded, and conflicts with each pack's value (docs/DOCUMENTS.md, "What
  is reported").

### Commands

The game writes out what a pack starts from, and what a tool checks a pack against. Each command writes its files and
exits, with no window; the two that need the game's data open the launcher instead if the game isn't set up, or was set
up by an older version. The game finds its data as it does when it plays (`--data DIR` names other data), and a folder
or file named without a path goes where the command runs:

- **Windows:** in a Command Prompt or PowerShell in the game's folder, `.\darkcloud.exe --export-gameplay export`.
- **Linux, the download:** in a terminal in the game's folder, `./darkcloud --export-gameplay export`.
- **Flatpak:** the game writes only where it's allowed, so allow a folder: `mkdir -p ~/noktus-export`, then
  `flatpak run --filesystem=~/noktus-export io.github.sirfancybacon.noktus-nimbus --export-gameplay ~/noktus-export`.
  Written outside that folder and the game's own (`~/.var/app/io.github.sirfancybacon.noktus-nimbus/`), the files stay
  in the sandbox and are lost, though the command doesn't fail.

| Command | Writes | Needs the game's data | Read |
|---|---|---|---|
| `--export-gameplay DIR` | The game's tables as a pack holds them, under `DIR/gameplay/`: items, weapons, attachments, prices, bait, dungeon keys, fishing, dungeon rules and loot, shop stock, each floor's monsters and the species' numbers, the Quality of Life switches (all off), the Georama's parts and Atla | No, they're in the game | docs/ITEM_FRAMEWORK.md, docs/FISHING_FRAMEWORK.md, docs/DUNGEON.md, docs/SHOPS.md, docs/ENEMIES.md, docs/QOL.md, docs/GEORAMA.md |
| `--export-monster-combat FILE` | Every monster's combat spheres as the disc's scripts set them, as a monsters' document (a pack holds it as `gameplay/combat/monsters.json`); FILE's folder must exist | Yes | docs/COMBAT_ACTIONS.md, "Monsters" |
| `--export-text DIR` | The game's messages, one JSON file per language | Yes | docs/LOCALIZATION.md |
| `--dump-script-api FILE` | Every call scripts make, every event they hear and every attached script's handler, with their Luau types (the source's `tools/datapacks/script_api.json`, which tests keep the same as the dump) | No | docs/SCRIPTING.md; its fields: "What the dumps hold", below |
| `--dump-hooks FILE` | Every hook: its inputs and outputs, and the fields a script's handler sees (the source's `tools/datapacks/hooks.json`, likewise) | No | docs/HOOKS.md; its fields: "What the dumps hold", below |

The game's own documents also ship as files, in `assets/gameplay/` in the game's folder (the Flatpak's under the folder
`flatpak info --show-location io.github.sirfancybacon.noktus-nimbus` names, in `files/bin/assets/gameplay/`). Some are found
only there, as `--export-gameplay` doesn't write them: the characters' combat actions (`combat/`), the game's UI scenes
(`ui/scenes/`, docs/UI_FRAMEWORK.md), and the monsters' legs, the grass and the wind (`visuals/`). Copy one to start from.

The launcher's two exports are also the converter's commands, `noktus-convert export-png <data folder or data.zip> <new
folder>` and `noktus-convert export-model` with the same two folders. The converter isn't in the downloads (2027-01-01): it's
built with the game from the source (docs/BUILDING.md).

**A pack with models or textures of its own should compress their pictures for the GPU:** a quarter of the memory, drawn near enough the
same. The packs the game ships come compressed, done as the game is built; a mod's own are its tool's to do: a tool (such as
MoonMod) writes them to the format in docs/MODEL_FRAMEWORK.md, "Compressed pictures: the format"; from the
source, `noktus-convert compress-pack <pack folder>` does.

### What the dumps hold

`--dump-script-api` and `--dump-hooks` write one JSON document each, for tools that complete, check or generate scripts and
hook rules. Each has a `kind` and a `schema_version`, and a schema in `tools/datapacks/schema/` (`script_api.schema.json`,
`hook_points.schema.json`) that the source's copies (`tools/datapacks/script_api.json`, `hooks.json`) are checked against. Every
entry holds every field, among them `since`, the game's version it came in (`1.0.0`). A call's `takes` and `returns`, an
event's `payload` and a hook's `script` types are written in Luau, as `tools/datapacks/noktus.d.luau` declares them.

**`--dump-script-api`**, kind `script_api`, version 1, holds four lists:

| List | Each entry's fields |
|---|---|
| `calls`: every call, the runtime's (events, hooks, waiting, session, api) first | `name` (`items.give`, made as `game.items.give`), `summary`, `takes` (its parameters as a Luau list, most one table of named fields: `(request: {id: string, count: number?})`), `returns` (its Luau type when it succeeds; a failure returns nil, a message and a code: docs/SCRIPTING.md, "Failures"), `phase` (when it may be made: `any`; `play`, while a save is played; `save`, a save's store calls, from the moment it loads; `free`, while the player walks freely, as the calls that change the save need; at another time it fails as `phase_violation`), `permission` (`game.read` leaves the game as it is, though it may subscribe, add a handler or wait; `game.write` changes the game or what it shows, and a hook's handler can't make it), `since` |
| `events`: every event | `name` (what scripts subscribe to: `game.enemy_spawned`), `alias` (MoonFactory's name for it where that differs, which subscribes to it too, else `""`), `summary`, `payload` (its fields as a Luau table type, every field always there), `since` |
| `handlers`: every `on_` handler an attached script may have | `of` (the kind of thing: `item`, `species`, `dungeon`, `town`, `fish`, `villager`), `name` (`on_picked_up`), `event` (the event it hears), `routed_by` (the event's field naming the thing), `also_by` (a second, number field for a thing named by two, a villager's number after their town, else `""`), `since` |
| `decisions`: every `decide_` handler | `of`, `name` (`decide_pickup`), `hook` (the hook it takes part in), `routed_by` and `also_by` (the hook's fields, as a handler's), `since` |

docs/SCRIPTING.md describes each call, event and handler; docs/SCRIPT_API.md is the index made from this file.

**`--dump-hooks`**, kind `hook_points`, version 2, holds `hooks`, one entry a hook, by ID:

| Field | Holds |
|---|---|
| `id` | `vanilla:combat.monster_damage` |
| `kind` | `value` (a value the game is about to use, which handlers change) or `event` (a happening: before handlers may change its outputs and, where it's cancellable, cancel it; then after handlers hear what happened, or cancelled handlers what didn't; an event with no outputs and no cancel is a notice, of something that has happened, which only after handlers hear) |
| `phase` | the phase it's declared in, as MoonFactory's API names them: `simulation` for every hook now |
| `input` | what a handler sees: each field's name, and the kind of value it holds, `number` or a word (`item`, `item_or_none`, `species`, `character`, `flag`...); docs/HOOKS.md's row for the hook says what each holds |
| `output` | what a handler may change, the same way |
| `cancellable` | whether a before handler may stop it |
| `rules` | whether `hook_rule` documents may change it |
| `script` | what a script's handler sees, in order: each field's `name` and Luau `type`, `cancelled` last where it may cancel; `null` for a hook scripts don't take (a notice, or a value hook a script can't see whole) |
| `since` | the game's version it came in, as every entry's |
| `summary` | one line: what it decides |

## What stays working

From 1.0, a pack made for one version keeps working on the next:

- **Documents** keep their kinds and fields. When a kind's form changes, its `schema_version` rises and the game brings
  an older document up to it as it reads it (docs/DOCUMENTS.md, "Versions").
- **IDs** stay: the game's are `vanilla:` and a name, and a pack's are its own.
- **Pack files** at the game's paths (textures, models, sound, text) keep their paths and formats.
- **Scripts and hooks:** a call, an event, a hook and an attached script's handler keep their names, the fields they take and
  the fields they give; a later version may add them and fields, never take one away, and an event given a new name keeps
  answering to its old one, as Jeffie's names for events do (docs/SCRIPTING.md, "Events"). A script asks
  `game.api.supports(path)` before using a call, an event, a hook or a handler a later version added (it answers for names,
  not the fields a call takes), and `game.api.list()` lists them all, each with `since`, the version it came in.
- **The packs of the mod API's version 1** (`port/src/tests/packs_v1`) are frozen at 1.0: every later build must load
  them with nothing refused, and the schemas must take them.
- A pack says the mod API it was made for (`api`); one made for a later version than the game's is said to be, and
  loads all the same.

Not covered, and expected to break from version to version: changes to the game's executable, patches to its code, and
builds of the source of one's own.
