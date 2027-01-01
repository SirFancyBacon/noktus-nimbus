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

The standard's five stages, from one description of each part (`scenery/kit.py`'s `Asset`: `beam`, `band`, `cup`, `rivet`, `loft` for a skin over rings, `patch` for flat faces kept facing as given):

1. **A detailed source.** It has no triangle budget (the standard's stage 1): it is baked from and never shipped. Each part finely divided: its corners rounded, its surface raised and sunk by its material's height, bowed and
   swollen a little along its length, rivets' heads modelled. Its material is a photographed surface under CC0 from `sources/` (each
   folder's `SOURCE.md` says where from), recoloured to the game's colours and laid at a size chosen by eye (not the source's real one), under a painted variation laid in space (broad lighter,
   warmer and darker, cooler patches, a middle mottling, the damp dark at a post's foot, rust along a plate's edges).
2. **A lean model.** The same part with few rings and cut corners, bowed as the source is so its outline is the source's; hard-surface
   parts, so made at their budget rather than decimated. Doubles welded, normals outwards, smooth with its hard edges split.
3. **Its own uvs.** Cut where its faces turn more than 50 degrees, every island at one texel density, packed. Parts described inside `with a.sheet(name):` go on a sheet of pictures of their own (`<file>_<name>_color.png` and so on, a material of its own in the file), up to the asset's `sheets_to` level: a broad surface seen close keeps its sharpness so (Toan's house's tower wall: 28.6 texels a unit on its own 4096 sheet, against 9 on the house's one). Each sheet costs its pictures' memory again. `unwrap` says how much of each sheet is covered and at what density. Source described inside `with a.own_source():` is taken from, and shaded by, only on the sheet it is described on: the tower's stones stand proud beside the door's frame, whose faces (on the house's sheet) would otherwise take the stones' ends and their dark.
4. **Baked.** Colour, normal, roughness, occlusion (the shape's, times the source material's own) and metal from the source onto the
   lean model: `<name>_color.png`, `<name>_normal.png`, and occlusion, roughness and metal in `<name>_orm.png`.
5. **Checked and written.** No loose vertices, faces of no area or faces twice, no edge of more than two faces, the triangles against
   the role's budget; then, if it passes, the glTF, its frames named as the game's. Not yet: the vertex cache order, and the
   colour's mean against the original's (measured by hand from captures); `tools/vegetation`'s `qa.py` doesn't read these files.

A model the game has at several distance levels is built once for each (`Asset(level=...)`, the house's `--level`): each part
keeps its own random number at every level, so the source's boards and stains are the same, and the lean model sheds parts with
distance (the house's furthest level alone changes the source: its windows lie on the wall, which is whole behind them). Parts described inside `with a.near(N):` are in the lean model
only up to level N and are the bake's further off, laid on what stands behind them; past the nearest level a beam's lean section is
the plain rectangle, flat faces in one plane are merged (`tidy(merge_flat=True)`), and a `loft` may be given its own coarser rings.
The game's frames' names at a further level are given as `names`.

A place the game finds by name is a marker (`a.marker(name, place, frame)`): an empty node under its frame, in the nearest level's
file only. The doors give one named `door_handle` at the middle of each handle's grip (`house_door` its lever, `double_door` a pull on
each leaf).

A frame the game moves or stretches itself (a windmill's fan, the ladder the game stretches from a unit one) is given where it
stands, or its whole matrix (`split_frames`, `norune.make(stands=...)`): its mesh lies in the frame's own space, and for a
stretched frame keeps the normals it has as it stands. `a.hide(name, under)` writes an empty node that stops the game drawing one
of its own frames (a card the game cut a hub from, where the hub is now modelled).

A sign is repainted whole as a painting of our own (`painted_face`: Norune's entrance sign, `scenery/signboard.py`), at its own size
beside the baked maps. A window or a lamp's pane lit by night is a `painted_face` with `lit`: a small picture of its own, glowing, on the frame the game shows by night. A face that must keep one of the game's own pictures (the card of light the game lays under a fire) is a
`game_face`: the file names the game's texture for it (`extras.game_texture`) and holds no pixel of it. With `smooth` such faces shade as one
rounded surface: a house's mound, which keeps the game's grass on a new shape and so meets the town's ground without a seam.

Masonry is modelled stone by stone in the detailed source (`scenery/stonework.py`): a wall's sheet is parted into stones or bricks,
each given a shape, a height and a tone of its own and one of several rock faces laid its own way round, on a plain mortar surface.
Nothing in it repeats, a wrapped sheet (a tower, a chimney) has no seam, and its joints are geometry, so they stay sharp at any bake
size. The lean model is the plain wall behind them.

## Shared materials

A town's buildings take their repeating surfaces from one set of pictures, the town's library, and keep a bake of their own only
for what is theirs alone (doors, a lantern, barrels, a chimney's bricks). A wall can then be sharp close to at any size, and a
second building adds only its own small sheet to memory.

```sh
blender --background --factory-startup --python tools/scenery/norune_library.py -- --out DIR
blender --background --factory-startup --python tools/scenery/norune_toan_house.py -- --library DIR
```

`norune_library.py` writes Norune's sheets, each `<name>_color.png`, `_normal.png`, `_orm.png` at 2048 (`--size`; `--only NAME`
makes one). Stone is modelled stone by stone as a building's own wall is, on a square of 64 units copied to its eight neighbours
so that stones crossing an edge are whole on both sides, and baked onto one flat face (`norune_rubble_a`, `norune_rubble_b`,
`norune_blocks_a`). Timber, thatch and iron are their surfaces' own repeating pictures (`norune_timber`, `norune_thatch`,
`norune_iron`).

With `--library` a building's lean faces lie on those pictures with uvs counted in repeats, and its file names them by a path
within the pack (`Asset.shared_at`, the house's `../../shared/norune/`); the house copies the sheets it uses there.

- `with a.shared(name, pictures, uv, around, tint):` lays the parts described inside on a sheet by a rule of your own (`uv` from a
  point to its place in repeats; `around` the repeats in one turn of a round wall, so the face across the join is not stretched
  back). The source has nothing for them: the tower's stones are not modelled.
- `a.share(surface, name, pictures, factor)` lays every part of that surface on a sheet by the part's own repeating uvs, its
  colour times `factor` (the surface's mean over the sheet's, so a building's browner wood comes from the town's one timber).
- `with a.unique():` keeps the parts inside on the building's own bake whatever their surface (barrels, whose hoops are only in
  their baked normals). A plain slab standing in for boards (`beam(high=False)`) keeps to the own bake too.

What is a building's alone on a shared surface lies in its vertices' colour (`tint`, written as `COLOR_0`, which the game
multiplies the colour by): the damp risen from the ground, broad stains, a part's own tone. The near level is given vertices
enough to carry it; at a further level the stains are left out, and faces on a shared sheet in one plane are merged where the
sheet runs unbroken over their edge and their colour is even.

| File | What |
|---|---|
| `scenery/kit.py` | The surfaces (`wood`, `iron`, `photo` for any photographed surface, `plain` for a flat colour), the parts' shapes, and the stages in Blender: `build`, `tidy`, `unwrap`, `bake`, `split_frames`, `check`, `write`. |
| `scenery/groundworks.py` | What stands on the ground round a building: `norune_plot` (the plot every Norune house stands on: mound, steps, fence, gate), `stone_steps` (treads between two cheek blocks, a ramp at the furthest level), `pole_fence`, `board_leaf` (a gate's leaf, a fence's panel). |
| `scenery/stonework.py` | Masonry modelled stone by stone for the detailed source: a sheet parted into rubble stones (`rubble_cells`) or bricks in running bond (`brick_cells`), cut round openings (`stop_at`), laid round a wall and its corners (`wall_place`), each stone or brick a shape and a tone of its own on one of several rock faces (`stones`). |
| `scenery/heal.py` | Marks taken out of a photographed grain (a nick, a scar, a knot), so a tile doesn't show by them. |
| `scenery/lettering.py` | The painted signs' symbols (decoration, not an alphabet): Norune's entrance sign's twelve, each as hand-typed strokes drawn as with a flat brush and rasterised to fill, outline and worn-paint masks at any size. |
| `scenery/signboard.py` | Norune's entrance sign painted whole: five boards, the paint a film over them (brush streaks, fine cracks, flakes), the yellow field and its toothed green border, the symbols, stains and wear. |
| `scenery/joinery.py` | Joinery shared between buildings: a row of boards (`planks`), timbers round an opening (`framing`), and Norune's doors with their handles where the game has them (`house_door`, `double_door`), and its windows set back in the wall (`recessed_window`). |
| `scenery/roundhouse.py` | Norune's round huts on the shared materials: a plan (`Hut`, twelve-sided; `Box`, a rectangle), `wall` (shared rubble on a course of blocks, openings for windows and a door, its weather in its vertices' colour), `thatch` (a cone on an eight-sided eave with gables), `chimney`, `ladder`. |
| `scenery/cottage.py` | Norune's cottages: `hipped_thatch` (a hipped roof with gables and a ridge roll, over a `Box`), `shed` (a lean-to of planks). |
| `scenery/norune.py` | What Norune's houses share when made: their materials (`surfaces`), the shared sheets they take (`take_library`) and the stages from a described house to its file (`make`). |
| `scenery/yard.py` | What stands in Norune's yards, each a frame the game shows or hides: `bench`, `barrel`, `wagon_wheel`, `crate`, `pot`, `toy_cart`, and their materials. What is round is modelled round. |
| `scenery/labels.py` | Paintings of our own drawn after the game's: the prawn label on the crates, the bands round the pots. |
| `scenery/fittings.py` | Fittings shared between buildings: Norune's wall lantern (`wall_lamp`), one model on each of its houses. |
| `norune_gate.py` | Norune's entrance gate. |
| `norune_library.py` | Norune's shared materials: its walls' rubble and plinth blocks, its timber, thatch and iron. |
| `norune_macho_house.py` | Macho's house in Norune: two round huts, at the game's three levels. Needs `--library`. |
| `norune_cottage.py` | Norune's cottages, two designs the game builds twice each: the plain one (`--house h03`, Laura's; `h10`, Paige's) and the one with a porch (`h04`, Claude's; `h11`, the Hag's). Each with what stands in its yard (a child's cart, a wagon wheel, crates and a bench, pots and a bench). Needs `--library`. |
| `norune_windmill.py` | Norune's small windmill (the game places three): a timber trestle, a railed deck, a tank and gear house, the fan the game turns and the ladder it adds, on the frames the game moves. Needs `--library`. |
| `norune_alnet_house.py` | Alnet's house in Norune: two storeys, an outside stair and balcony. Needs `--library`. |
| `norune_toan_house.py` | Toan's house in Norune, at the game's three distance levels (`--level 0`, `1`, `2`; `--shape FILE` saves the models before the bake, to look at; `--markers FILE` gives a level 0 file baked earlier its markers, with no bake). |
| `sources/` | The photographed surfaces, CC0. |
