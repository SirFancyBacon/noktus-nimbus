# Scenery

Makes the High Detail Meshes pack's remade scenery (docs/HIGH_DETAIL_MESHES.md): each asset a script of its own measurements and parts,
run in Blender with no window. The plants and the props laid along the game's cards are `tools/vegetation`'s; this is for a model that
stands in the place of one of the game's own (docs/MODEL_FRAMEWORK.md, section 6), such as a town's part.

```sh
blender --background --factory-startup --python tools/scenery/norune_gate.py -- --size 2048
```

writes the asset's `.gltf`, its buffer, its baked pictures, its sign's painting and a blank standing for the game's own pictures into `port/datapacks/high_detail_meshes`, at the path the game knows the
model by. `--out DIR` writes the pack's files elsewhere; `--masters DIR` keeps the baked masters (a temporary folder otherwise).

Needs Blender 4.2 or later (made with 5.3.1). Nothing here reads the game's data.

## How an asset is made

The standard's five stages, from one description of each part (`scenery/kit.py`'s `Asset`: `beam`, `band`, `cup`, `rivet`):

1. **A detailed source.** Each part finely divided: its corners rounded, its surface raised and sunk by its material's height, bowed and
   swollen a little along its length, rivets' heads modelled. Its material is a photographed surface under CC0 from `sources/` (each
   folder's `SOURCE.md` says where from), recoloured to the game's colours and laid at a size chosen by eye (not the source's real one), under a painted variation laid in space (broad lighter,
   warmer and darker, cooler patches, a middle mottling, the damp dark at a post's foot, rust along a plate's edges).
2. **A lean model.** The same part with few rings and cut corners, bowed as the source is so its outline is the source's; hard-surface
   parts, so made at their budget rather than decimated. Doubles welded, normals outwards, smooth with its hard edges split.
3. **Its own uvs.** Cut where its faces turn more than 50 degrees, every island at one texel density, packed.
4. **Baked.** Colour, normal, roughness, occlusion (the shape's, times the source material's own) and metal from the source onto the
   lean model: `<name>_color.png`, `<name>_normal.png`, and occlusion, roughness and metal in `<name>_orm.png`.
5. **Checked and written.** No loose vertices, faces of no area or faces twice, no edge of more than two faces, the triangles against
   the role's budget; then, if it passes, the glTF, its frames named as the game's. Not yet: the vertex cache order, and the
   colour's mean against the original's (measured by hand from captures); `tools/vegetation`'s `qa.py` doesn't read these files.

A sign is repainted whole as a painting of our own (`painted_face`: Norune's entrance sign, `scenery/signboard.py`), at its own size
beside the baked maps. A face that must keep one of the game's own pictures (the card of light the game lays under a fire) is a
`game_face`: the file names the game's texture for it (`extras.game_texture`) and holds no pixel of it.

| File | What |
|---|---|
| `scenery/kit.py` | The surfaces (`wood`, `iron`), the parts' shapes, and the stages in Blender: `build`, `tidy`, `unwrap`, `bake`, `split_frames`, `check`, `write`. |
| `scenery/heal.py` | Marks taken out of a photographed grain (a nick, a scar, a knot), so a tile doesn't show by them. |
| `scenery/lettering.py` | The painted signs' symbols (decoration, not an alphabet): Norune's entrance sign's twelve, each as hand-typed strokes drawn as with a flat brush and rasterised to fill, outline and worn-paint masks at any size. |
| `scenery/signboard.py` | Norune's entrance sign painted whole: five boards, the paint a film over them (brush streaks, fine cracks, flakes), the yellow field and its toothed green border, the symbols, stains and wear. |
| `norune_gate.py` | Norune's entrance gate. |
| `sources/` | The photographed surfaces, CC0. |
