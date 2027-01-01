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

## What a pack can change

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
| The monsters on each floor | docs/ENEMIES.md |
| The Georama: towns' parts, Atla | docs/GEORAMA.md |
| Quality of Life switches | docs/QOL.md |
| Textures (any size, up to eight times the detail) | docs/PC.md, "Game data" (a datapack replaces a texture's picture) |
| Models (standard glTF) | docs/MODEL_FRAMEWORK.md, section 6 |
| Models drawn in place of the game's flat cut-out cards (trees, vines, fences) | docs/MODEL_FRAMEWORK.md, "Stand-ins"; docs/VEGETATION.md |
| Animations: a model's actions edited in its export | docs/STANDARD_MOTIONS.md, section 6 |
| Characters' attacks: the frames their hits are live, the spheres' size, their shots, sounds, trails, lunges, shakes and wear | docs/COMBAT_ACTIONS.md |
| Monsters' spheres: what they hit with, are hit on, block with (an export of the game's own to start from) | docs/COMBAT_ACTIONS.md, "Monsters" |
| What made each hit (its move and step, a monster's attack by its action and point), the poise and stamina damage attacks deal | docs/COMBAT_FRAMEWORK.md, "Hits" |
| Holding a monster from its script: a down, a stagger, its own motions by name, from scripts | docs/COMBAT_FRAMEWORK.md, "Enemy control" |
| Sound and music: the game's sounds by path, recordings in place of its music | docs/AUDIO_FRAMEWORK.md; docs/SOUNDTRACK.md, "From packs" |
| Text in every language, the game's messages | docs/LOCALIZATION.md |

## Tools

- **The game's art to start from:** the launcher's Mods page, **For mod makers**: Export textures (PNG) and Export
  models (one `.glb` each, for Blender, its textures in it).
- **Checking a pack:** `tools/datapacks` holds a JSON Schema for every document and a validator:
  `python tools/datapacks/validate.py --check-ids <pack>`. Pointed at the schemas (its README), an editor completes and
  checks a pack's files as they're typed.
- **What the game found:** `mod_report.json` in the save folder, written as the game starts and again as it closes:
  problems (a script's errors among them), packs not loaded, and conflicts with each pack's value (docs/DOCUMENTS.md, "What
  is reported").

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
  not the fields a call takes), and `game.api.list()` lists them all.
- **The packs of the mod API's version 1** (`port/src/tests/packs_v1`) are frozen at 1.0: every later build must load
  them with nothing refused, and the schemas must take them.
- A pack says the mod API it was made for (`api`); one made for a later version than the game's is said to be, and
  loads all the same.

Not covered, and expected to break from version to version: changes to the game's executable, patches to its code, and
builds of the source of one's own.
