# The mod API's version 1 packs

Packs as packs made for Noktus Nimbus 1.0 hold them: every kind of gameplay document, in the forms the mod API's
version 1 promises (docs/DOCUMENTS.md), with their manifests, loaded in this order:

- `full`: every full document, as the game's own (`port/gameplay`, 1.0): items, fishing, dungeons, enemies, combat, quests,
  the shops' stock and the visuals (grass, wind, legs). Not the game's own screens (`gameplay/ui/scenes/game.*`), which packs
  can't change.
- `qol`, `enhanced_fishing`, `improved_weapon_ui`: packs the game shipped at 1.0, with their settings and `lang/`.
- `legacy`: the forms documents had before the IDs, which still read: dungeons and towns by number and bare name, an
  item table's rows by `item_no` alone and by `id` alone, a version 1 manifest.
- `forms`: a custom item's, weapon's and attachment's own pictures and models, edits that only take away, a list by its
  half, both clown halves, quest conditions on dungeons and requests, a manifest's incompatible pack, music in place of a
  sequence, a tag of `monster` species (the word tags took first; `examples` says `species`), a vegetation rule with a model of
  its own; files at the game's paths (a texture's picture and its normal map at its size, each with its KTX2 compressed for the
  GPU, a `copies.json` standing them at another texture's path, and sound's effect and sequence volume tables, the examples');
  a manifest with a number setting (with its `lang/` text), a setting it holds off over its pack's default, and `compat`.
- `bare`: a pack with no manifest.
- `examples`: patches in each form, custom items, weapons, attachments, a species, quests, tags, hook rules, a custom monster
  species, the combat documents, a shop patch making a pack's own shop, a UI scene in its theme and a script attachment with its
  script (`tools/datapacks/tests/examples`, 1.0; the attachment is read with the packs' scripts, which `PacksV1` doesn't run: the
  schemas and the scripts' type check take it).
- `scripted`: Luau scripts using every call, event (and alias), hook a script takes part in and attached script's
  handler 1.0 gives (docs/SCRIPT_API.md), each kind of thing with an attached script. It's run on its own, not in the order
  above.

Not in packs, so not here: language patches, a custom soundtrack and the controller pictures (beside the game or in the save
folder), and the player's `config.json` and `datapacks.json`. Nor, as files: a published sound pack a pack replaces, which names the
disc's own banks (each bank's path carries a hash of its bytes, docs/AUDIO_FRAMEWORK.md), nor the banks, sequences and samples
reached only through one; their forms are checked in place (`tools/datapacks/tests/examples/sound`); a model replacing one of the game's, read against the game's frames from the data, which
`pack_models_test.cpp` checks; and the High Detail Meshes pack, 132 MB of pictures and models, whose forms (a vegetation rule and
its model, textures at the game's paths, `copies.json`) `forms` holds small.

Every later build must load them with nothing refused or reported but the conflicts they make by design, and with what
they say in the game (`PacksV1` in `port/src/tests/pack_fixtures_test.cpp`); and the schemas must take them
(`tools/datapacks/validate.py --self-test`). A change that breaks one breaks packs players have.

`scripted` runs headless against a test's game (`ScriptFixtures` in `port/src/tests/script_fixtures_test.cpp`): every name it
uses must still be there and do its part with nothing reported, and every name the game declares must be one a fixture pack
uses, and every name `scripted.names` lists (the 1.0 names, frozen with the pack) must still be there and reached. A call, event or
hook added after 1.0 comes with a pack of its own that uses it (`packs_v2/`), which the test will then run beside this one. Its scripts are strict-clean against
the declarations (`tools/datapacks/noktus.d.luau`) with both of Luau's type solvers (`ScriptTypes.old` and `ScriptTypes.new`,
built with `-DDC_SCRIPT_TYPES_CHECK=ON`, as CI builds them).

**Frozen at 1.0.** From 1.0 on they are never edited: a form added later gets packs of its own (`packs_v2`, ...), beside
these. So a kind can't gain a required field, or change what one means, without its `schema_version` rising and an
upgrade bringing these documents up to it (docs/DOCUMENTS.md, "Versions"). Until 1.0, `full`, `qol`, `enhanced_fishing`,
`improved_weapon_ui` and `examples` are copied again from their sources when those change (`full` without the game's own
screens, `examples` its `gameplay/` and the script its attachment names, the docs' `scripts/bread.luau`); `legacy`, `forms` and
`bare` are these packs' own (`forms`' sound tables copied from the examples').
