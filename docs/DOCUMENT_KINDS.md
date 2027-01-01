# Document kinds

<!-- Written by tools/datapacks/build_schemas.py from its KIND_INDEX, FILE_MATCH and the schemas: change that, not this. -->

Every kind of JSON document with a schema in `tools/datapacks/schema/`: those a pack holds, those the game reads outside
the packs, and those it writes for the launcher and tools. Each row says where its files go, its `kind` and
`schema_version` (`soundtrack.json`'s `version`), how packs' copies of it combine and the doc that describes it; the kind
links to its schema. The rules every gameplay document
follows (finding, versions, conditions, what is reported, patches) are docs/DOCUMENTS.md's. The converter's own documents
(models, motions, pictures) are docs/ARCHITECTURE.md's, "Asset formats".

A path in the pack sections is inside the pack (or the data), `*` any name; a `*.sound` path may stand at any depth
(`sound/set/snd0.sound.json`). A kind whose files each hold one thing of the pack's own is named for its ID,
`mypack:frost_blade` as `mypack.frost_blade.json`. An "Outside packs" or "Written by the game" row says where its file is.

How packs' copies combine:

- **whole**: The highest-priority pack's usable document, else the game's own; it replaces the one below it whole.
- **patch**: The data's, then every pack's, the lowest priority's first, each applied over what the documents before it left (docs/DOCUMENTS.md, "Patches").
- **by entry**: The game's own, then every pack's, the lowest priority's first; an entry (a species, a sequence, a key, a field) a later one names again replaces the earlier one's.
- **merged**: Every pack's file of one tag, the lowest priority's first, added together; `"replace": true` drops what came before (never on the game's `vanilla:` tags).
- **one a file**: Each file is a thing of its own, named for its ID; a later pack's file of the same name replaces an earlier's.
- **file**: Found as a file is: the highest-priority pack's, else the data's.
- **pack**: Each pack's own, about that pack.
- **outside**: Not read from packs.
- **written**: Written by the game, for the launcher and tools; never read from a pack.

## A pack's own files

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`datapack`](../tools/datapacks/schema/modpack.schema.json) | `modpack.json` | 1 or 2 | pack | Who the pack is, what it needs, its settings. | docs/DOCUMENTS.md, "Packs" |
| [`copies`](../tools/datapacks/schema/copies.schema.json) | `copies.json` | 1 | pack | Files of the pack that also stand at other paths. | docs/PC.md, "Game data" |

## Items and weapons

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`item_common`](../tools/datapacks/schema/item_common.schema.json) | `gameplay/items/item_common.json` | 2 | whole | Every item's kind, icon, name and model. | docs/ITEM_FRAMEWORK.md, "Documents" |
| [`items`](../tools/datapacks/schema/items.schema.json) | `gameplay/items/items.json` | 2 | whole | Bag items' properties. | docs/ITEM_FRAMEWORK.md, "Documents" |
| [`attachments`](../tools/datapacks/schema/attachments.schema.json) | `gameplay/items/attachments.json` | 2 | whole | Attachments' stats. | docs/ITEM_FRAMEWORK.md, "Documents" |
| [`weapons`](../tools/datapacks/schema/weapons.schema.json) | `gameplay/items/weapons.json` | 2 | whole | Weapons' base stats. | docs/ITEM_FRAMEWORK.md, "Documents" |
| [`bait`](../tools/datapacks/schema/bait.schema.json) | `gameplay/items/bait.json` | 2 | whole | Each bait's radius. | docs/ITEM_FRAMEWORK.md, "Documents" |
| [`prices`](../tools/datapacks/schema/prices.schema.json) | `gameplay/items/prices.json` | 2 | whole | Buy and sell prices. | docs/ITEM_FRAMEWORK.md, "Documents" |
| [`item_common_patch`](../tools/datapacks/schema/item_common_patch.schema.json) | `gameplay/items/item_common.patch.json` | 2 | patch | Changes some rows of item_common. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [`items_patch`](../tools/datapacks/schema/items_patch.schema.json) | `gameplay/items/items.patch.json` | 2 | patch | Changes some rows of items. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [`attachments_patch`](../tools/datapacks/schema/attachments_patch.schema.json) | `gameplay/items/attachments.patch.json` | 2 | patch | Changes some rows of attachments. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [`weapons_patch`](../tools/datapacks/schema/weapons_patch.schema.json) | `gameplay/items/weapons.patch.json` | 2 | patch | Changes some rows of weapons. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [`bait_patch`](../tools/datapacks/schema/bait_patch.schema.json) | `gameplay/items/bait.patch.json` | 2 | patch | Changes some rows of bait. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [`prices_patch`](../tools/datapacks/schema/prices_patch.schema.json) | `gameplay/items/prices.patch.json` | 2 | patch | Changes some rows of prices. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [`item`](../tools/datapacks/schema/item.schema.json) | `gameplay/items/custom/*.json` | 2 | one a file | A bag item of the pack's own. | docs/ITEM_FRAMEWORK.md, "Custom items" |
| [`weapon`](../tools/datapacks/schema/weapon.schema.json) | `gameplay/items/weapons/*.json` | 2 | one a file | A weapon of the pack's own. | docs/ITEM_FRAMEWORK.md, "Custom weapons" |
| [`attachment`](../tools/datapacks/schema/attachment.schema.json) | `gameplay/items/attachments/*.json` | 2 | one a file | An attachment of the pack's own. | docs/ITEM_FRAMEWORK.md, "Custom attachments" |
| [`weapon_buildup_patch`](../tools/datapacks/schema/weapon_buildup_patch.schema.json) | `gameplay/items/buildup.patch.json` | 2 | patch | Adds, changes and removes build-up links. | docs/ITEM_FRAMEWORK.md, "Build-up" |
| [`dungeon_keys`](../tools/datapacks/schema/dungeon_keys.schema.json) | `gameplay/items/dungeon_keys.json` | 2 | whole | The items each dungeon's doors and floors take. | docs/ITEM_FRAMEWORK.md, "Documents" |

## Shops

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`shop_stock`](../tools/datapacks/schema/shop_stock.schema.json) | `gameplay/shops/stock.json` | 2 | whole | What each of the game's shops sells. | docs/SHOPS.md, "The game's shops" |
| [`shop_patch`](../tools/datapacks/schema/shop_patch.schema.json) | `gameplay/shops/shops.patch.json` | 2 | patch | Changes what shops sell; adds a shop of the pack's own. | docs/SHOPS.md, "Changing them" |

## Dungeons

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`dungeon_loot`](../tools/datapacks/schema/dungeon_loot.schema.json) | `gameplay/dungeon/loot.json` | 2 | whole | What treasure boxes and the clown give in each dungeon. | docs/DUNGEON.md, "Loot" |
| [`dungeon_loot_patch`](../tools/datapacks/schema/dungeon_loot_patch.schema.json) | `gameplay/dungeon/loot.patch.json` | 2 | patch | Changes some dungeons' loot. | docs/DUNGEON.md, "Loot" |
| [`dungeon_rules`](../tools/datapacks/schema/dungeon_rules.schema.json) | `gameplay/dungeon/rules.json` | 2 | whole | Switches for the dungeon's own changes. | docs/DUNGEON.md, "Rules document" |

## Enemies

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`enemy_floors`](../tools/datapacks/schema/enemy_floors.schema.json) | `gameplay/enemies/floors.json` | 2 | whole | Each dungeon's floor lists of monsters. | docs/ENEMIES.md, "Floors" |
| [`enemy_floors_patch`](../tools/datapacks/schema/enemy_floors_patch.schema.json) | `gameplay/enemies/floors.patch.json` | 2 | patch | Changes some floors' monsters. | docs/ENEMIES.md, "Floors" |
| [`enemy_species`](../tools/datapacks/schema/enemy_species.schema.json) | `gameplay/enemies/species.json` | 2 | whole | Every monster species' stats. | docs/ENEMIES.md, "Stats" |
| [`enemy_species_patch`](../tools/datapacks/schema/enemy_species_patch.schema.json) | `gameplay/enemies/species.patch.json` | 2 | patch | Changes some species' stats. | docs/ENEMIES.md, "Stats" |
| [`enemy`](../tools/datapacks/schema/enemy.schema.json) | `gameplay/enemies/custom/*.json` | 2 | one a file | A monster species of the pack's own. | docs/ENEMIES.md, "Custom species" |

## Combat

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`combat_actions`](../tools/datapacks/schema/combat_actions.schema.json) | `gameplay/combat/actions.json` | 2 | whole | Each character's actions: attacks, shots, sounds, trails, moves. | docs/COMBAT_ACTIONS.md, "The document" |
| [`combat_monsters`](../tools/datapacks/schema/combat_monsters.schema.json) | `gameplay/combat/monsters.json` | 2 | by entry | The spheres monsters hit with, are hit on and block with. | docs/COMBAT_ACTIONS.md, "Monsters" |
| [`combat_rules`](../tools/datapacks/schema/combat_rules.schema.json) | `gameplay/combat/rules.json` | 2 | by entry | What every enemy with poise shares, and the perfect guard. | docs/COMBAT_FRAMEWORK.md, "Poise" |

## Fishing

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`fish`](../tools/datapacks/schema/fish.schema.json) | `gameplay/fishing/fish.json` | 2 | whole | The game's fish kinds. | docs/FISHING_FRAMEWORK.md, "Documents" |
| [`fish_species`](../tools/datapacks/schema/fish_species.schema.json) | `gameplay/fishing/species/*.json` | 2 | one a file | A fish species of the pack's own. | docs/FISHING_FRAMEWORK.md, "Custom species" |
| [`fishing_places`](../tools/datapacks/schema/fishing_places.schema.json) | `gameplay/fishing/places.json` | 2 | whole | The five fishing spots and their stages. | docs/FISHING_FRAMEWORK.md, "Documents" |
| [`fish_prizes`](../tools/datapacks/schema/fish_prizes.schema.json) | `gameplay/fishing/prizes.json` | 2 | whole | The fish exchange's 35 prizes. | docs/FISHING_FRAMEWORK.md, "Documents" |

## Georama

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`georama_parts`](../tools/datapacks/schema/georama_parts.schema.json) | `gameplay/georama/parts.json` | 2 | whole | Each town's parts and elements. | docs/GEORAMA.md, "Parts" |
| [`georama_atla`](../tools/datapacks/schema/georama_atla.schema.json) | `gameplay/georama/atla.json` | 2 | whole | Which Atla each dungeon hands out. | docs/GEORAMA.md, "Atla" |

## Quests

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`quest`](../tools/datapacks/schema/quest.schema.json) | `gameplay/quests/*.json` | 2 | one a file | One quest. | docs/QUEST_FRAMEWORK.md, "Quest documents" |

## Quality of life

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`qol_features`](../tools/datapacks/schema/qol_features.schema.json) | `gameplay/qol/features.json` | 2 | whole | The Quality of Life pack's switches. | docs/QOL.md, "Documents" |

## Tags, hooks and scripts

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`tag`](../tools/datapacks/schema/tag.schema.json) | `gameplay/tags/*.json` | 2 | merged | A group of items, monster species or fish that lists can name. | docs/DOCUMENTS.md, "Tags" |
| [`hook_rule`](../tools/datapacks/schema/hook_rule.schema.json) | `gameplay/hooks/*.json` | 2 | one a file | A fixed change to one of the game's decisions. | docs/HOOKS.md, "Rules" |
| [`script_attach`](../tools/datapacks/schema/script_attach.schema.json) | `gameplay/scripts/*.json` | 2 | one a file | Attaches one of the pack's scripts to things of one kind. | docs/SCRIPTING.md, "Scripts attached to things" |

## UI

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`ui_scene`](../tools/datapacks/schema/ui_scene.schema.json) | `gameplay/ui/scenes/*.json` | 2 | one a file | A screen of the pack's own: its controls, texts and actions. The game's own screens (`game:` IDs, files `game.*.json`) are read from the game alone; a pack's scene may stand in for one (`replaces`). | docs/UI_FRAMEWORK.md, "Scenes from packs" |
| [`ui_theme`](../tools/datapacks/schema/ui_theme.schema.json) | `gameplay/ui/themes/*.json` | 2 | one a file | Looks over the game's own, for scenes to name. | docs/UI_FRAMEWORK.md, "Scenes from packs" |

## Visuals

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`wind`](../tools/datapacks/schema/wind.schema.json) | `gameplay/visuals/wind.json` | 2 | whole | Each place's wind, for what moves only for show. | docs/WIND.md, "The document" |
| [`grass`](../tools/datapacks/schema/grass.schema.json) | `gameplay/visuals/grass.json` | 2 | whole | How tall ground grass grows in each place, and the paths over it. | docs/GRASS.md, "The document" |
| [`legs`](../tools/datapacks/schema/legs.schema.json) | `gameplay/visuals/legs.json` | 2 | by entry | The legs a monster stands on, for feet on the ground. | docs/MODEL_FRAMEWORK.md, "Feet on the ground" |
| [`vegetation`](../tools/datapacks/schema/vegetation.schema.json) | `gameplay/visuals/vegetation.json` | 2 | whole | Which cutout pictures are plants, and the models drawn in their place. | docs/VEGETATION.md, "The document" |

## Sound and music

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`music`](../tools/datapacks/schema/music.schema.json) | `gameplay/audio/music.json` | 2 | by entry | Recordings the pack plays in place of the game's music. | docs/SOUNDTRACK.md, "From packs" |
| [`sound_pack`](../tools/datapacks/schema/sound_pack.schema.json) | `*.sound.json` | 1 | file | A disc sound archive's (`.snd`, `.pak`) load lists. | docs/AUDIO_FRAMEWORK.md, "What is published" |
| [`bank`](../tools/datapacks/schema/bank.schema.json) | `*.sound/bank.json` | 1 | file | One sound bank: its programs and samples. | docs/AUDIO_FRAMEWORK.md, "What is published" |
| [`sequence`](../tools/datapacks/schema/sequence.schema.json) | `*.sound/sequences/*.json` | 1 | file | One sequence's songs. | docs/AUDIO_FRAMEWORK.md, "What is published" |
| [`sequence_volumes`](../tools/datapacks/schema/sequence_volumes.schema.json) | `sound/tbl/sqtbl.json` | 1 | file | Each sequence's default volume. | docs/AUDIO_FRAMEWORK.md, "What is published" |
| [`effect_volumes`](../tools/datapacks/schema/effect_volumes.schema.json) | `sound/tbl/setbl.json` | 1 | file | Each sound effect's bank, program and volume. | docs/AUDIO_FRAMEWORK.md, "What is published" |

## Text

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [lang](../tools/datapacks/schema/lang.schema.json), no `kind` | `lang/*.json` | none | by entry | Text by key in one language: the game's messages and the port's and packs' own strings. Read from `lang/` beside the game, then the packs, then the save folder's `lang/`, which wins; never from the data. | docs/LOCALIZATION.md, "Where the files go" |

## Outside packs

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [datapacks](../tools/datapacks/schema/datapacks.schema.json), no `kind` | `datapacks/datapacks.json` beside the data folder | 1 | outside | The packs switched on, in order; until the player writes one, the game's own in `assets/datapacks/`. | docs/ITEM_FRAMEWORK.md, "Datapacks" |
| [config](../tools/datapacks/schema/config.schema.json), no `kind` | `config.json` in the save folder | none | outside | The game's settings. | docs/PC.md, "Building and running" |
| [soundtrack](../tools/datapacks/schema/soundtrack.schema.json), no `kind` | `soundtrack/soundtrack.json` beside the save folder | 1 | outside | The player's own soundtrack. | docs/SOUNDTRACK.md |
| [`controllers`](../tools/datapacks/schema/controllers.schema.json) | `lang/textures/controllers/controllers.json` beside the game or in the save folder | 1 | outside | The Controller Layout screen's pads and where each button is. | docs/GLYPHS.md, "Where they are drawn" |
| [lang_patches](../tools/datapacks/schema/lang_patches.schema.json), no `kind` | `lang/patches/*.json` beside the game or in the save folder | none | outside | Changes to the disc's messages. | docs/LOCALIZATION.md, "Patches" |

## Written by the game

| Kind | Files | Version | Combines | What it is | Described in |
|---|---|---|---|---|---|
| [`mod_report`](../tools/datapacks/schema/mod_report.schema.json) | `mod_report.json` in the save folder | 1 | written | What the game found in the packs, as it starts and closes; the launcher shows it. | docs/DOCUMENTS.md, "What is reported" |
| [`script_api`](../tools/datapacks/schema/script_api.schema.json) | the file `--dump-script-api` names; `tools/datapacks/script_api.json` in the source | 1 | written | Every call, event and attached script's handler and decision (`--dump-script-api`). | docs/MODDING.md, "What the dumps hold" |
| [`hook_points`](../tools/datapacks/schema/hook_points.schema.json) | the file `--dump-hooks` names; `tools/datapacks/hooks.json` in the source | 2 | written | Every hook: its inputs, outputs and what scripts see (`--dump-hooks`). | docs/MODDING.md, "What the dumps hold" |
