# The mod API's version 1 packs

Packs as packs made for Noktus Nimbus 1.0 hold them: every kind of gameplay document, in the forms the mod API's
version 1 promises (docs/DOCUMENTS.md), with their manifests, loaded in this order:

- `full`: every full document, as the game's own (`port/gameplay`, 1.0).
- `qol`, `enhanced_fishing`: the packs the game shipped at 1.0.
- `legacy`: the forms documents had before the IDs, which still read: dungeons and towns by number and bare name, an
  item table's rows by `item_no` alone and by `id` alone, a version 1 manifest.
- `forms`: a custom item's, weapon's and attachment's own pictures and models, edits that only take away, a list by its
  half, both clown halves, quest conditions on dungeons and requests, a manifest's incompatible pack, music in place of a
  sequence.
- `bare`: a pack with no manifest.
- `examples`: patches in each form, custom items, weapons, attachments, a species, quests, tags and hook rules
  (`tools/datapacks/tests/examples`, 1.0).

Every later build must load them with nothing refused or reported but the conflicts they make by design, and with what
they say in the game (`PacksV1` in `port/src/tests/pack_fixtures_test.cpp`); and the schemas must take them
(`tools/datapacks/validate.py --self-test`). A change that breaks one breaks packs players have.

**Frozen at 1.0.** From 1.0 on they are never edited: a form added later gets packs of its own (`packs_v2`, ...), beside
these. So a kind can't gain a required field, or change what one means, without its `schema_version` rising and an
upgrade bringing these documents up to it (docs/DOCUMENTS.md, "Versions"). Until 1.0, `full`, `qol`, `enhanced_fishing`
and `examples` are copied again from their sources when those change; `legacy`, `forms` and `bare` are these packs' own.
