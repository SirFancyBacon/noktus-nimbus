# Datapacks

Packs the game ships. The build copies each into `assets/datapacks/` beside the executable, and every
package carries them there. Which are on is the player's `datapacks/datapacks.json`, beside the game's
data folder (docs/ITEM_FRAMEWORK.md, "Datapacks"); until a player writes one, the game's own list,
`datapacks.json` here, turns on Quality of Life, Improved Weapon UI and High Detail Meshes. A pack added to that list later is
turned on once for players who have a list of their own (its `defaults_seen_by_older_lists` names the defaults
lists saved before rc.6 have seen). Packs are read at start-up.

The build compresses each pack's model and texture pictures for the GPU as it copies it (`noktus-convert compress-pack`,
docs/MODEL_FRAMEWORK.md "Compressed pictures: the format"): a copy under the build folder, made again only when the pack's files change, its KTX2s beside its
PNGs. The packs here keep only their PNGs. `-DDC_COMPRESS_PACKS=OFF`, or cross-compiling, ships them as they are.

## Enhanced fishing

`enhanced_fishing/`: Dark Cloud 2's brisk bite and tension fight, and Ruty's three rods with her
quest (docs/FISHING_FRAMEWORK.md, "Enhanced fishing").

To turn it on with the Flatpak, whose data folder is
`~/.var/app/io.github.sirfancybacon.noktus-nimbus/data/chronicle/data`, write:

```sh
packs=~/.var/app/io.github.sirfancybacon.noktus-nimbus/data/chronicle/datapacks
mkdir -p "$packs"
echo '{ "schema_version": 1, "load_order": ["enhanced_fishing"] }' > "$packs/datapacks.json"
```

Elsewhere, `datapacks/` sits beside whichever data folder the game uses (`--data`, `DC_DATA`, or the
folder beside the executable). Taking `enhanced_fishing` out of `load_order` goes back to the base
game's fishing; a save holding Ruty's rods keeps them as unknown items until it is back.

A folder of the same name in `datapacks/` is used instead of the game's, for trying changes to it.

## High Detail Meshes

`high_detail_meshes/` (Generated Vegetation, `generated_vegetation`, until 2026-12-10; a list naming the old folder reads as naming this one): Norune's trees and shrubs, Matataki's bushes and hedges, and Queens' and Muska Lacka's palms and spiky plants,
generated in place of the game's flat cutout cards
(docs/VEGETATION.md). On by default, with Quality of Life; Options, Display, High Detail Meshes switches to the game's own cards without
turning it off.

Its models and pictures are made by `tools/vegetation/generate.py`; run it again after changing the generators.

## Improved Weapon UI

`improved_weapon_ui/`: the Customize screen's weapon board redrawn as one stone tablet, the weapon's slots, stats,
elements and strength against monsters on it together (docs/UI_FRAMEWORK.md, "Packs standing in for the game's screens").
The pack is on, its tablet off: Options, Mods, Improved Weapon UI, Weapon Tablet switches it during play. Its scenes are written by
`tools/datapacks/improved_weapon_ui_scenes.py`; run it again after changing the layout there.

## Quality of Life

`qol/`: healing water restores the whole party, an Auto Repair Powder in the bag saves a breaking
weapon, Repair Powder goes in a quick slot, a dungeon's item windows list only the items they take, and
locked doors open with their key (docs/QOL.md). It's on until a player's own list leaves it out; with
Enhanced fishing, name both:

```sh
echo '{ "schema_version": 1, "load_order": ["enhanced_fishing", "qol"] }' > "$packs/datapacks.json"
```

To turn one change off, copy the pack into `datapacks/qol/` and set its switch to `false` in
`gameplay/qol/features.json` or `gameplay/dungeon/rules.json`, or delete `gameplay/items/items.patch.json`
to keep Repair Powder out of the quick slots.
