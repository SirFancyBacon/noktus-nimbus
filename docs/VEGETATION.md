# Generated vegetation

Plants made by the game's own generators (`tools/vegetation`), drawn in place of the game's flat cutout cards. The generators paint every
leaf and piece of bark and build every model from parameters and seeds, so the results are this project's art; only where they stand is the
game's, worked out from its maps as they load. They come in the **Generated Vegetation** pack (`port/datapacks/generated_vegetation`, off
until a player turns it on), whose `gameplay/visuals/vegetation.json` says which of the game's pictures are what plants.

## Tree crowns

Norune's trees are a trunk with a crown of flat cards showing one picture (an atlas region). With the pack on, each is drawn with a
generated crown instead:

- **Found as a piece of the map is built** (`game::crowns::Find`, from `CVisualVu1`'s build): its triangles on a rule's picture whose every
  corner lies within the rule's region are the crown's cards. They're moved into strips of their own, marked as stood in, and grouped into
  trees (cards whose boxes overlap: two trees whose crowns touch are fitted as one). A model is read when the first piece showing its
  picture is built.
- **Fitted to each tree:** the crown model's box (its level `lod0`, where its meshes stand) onto the tree's cards' box, so it stands where
  the game's crown stood, on the game's trunk, as wide and tall; a crown is at least half as deep as it is wide (cards all in one upright plane say nothing of its depth).
- **Drawn with the piece** (`render::Draw3DStandIn`): while it draws, the piece's stood-in strips are left out and the crowns drawn at the
  piece's matrix, in its shadows too. A crown narrower than an eighth of its distance from the eye is drawn at its next level (`lod1`).
- **Lit as leaves:** the leaves' material is foliage (`extras.foliage`), its normal and occlusion maps read as the picture's surface
  detail (with the Surface Detail option on), the leaves' place in the crown darkening the sky's light on them (`_OCCLUSION`).

`DC_CROWNS=0` draws the game's crowns with the pack on, for comparing; `DC_CROWNS_TRACE=1` logs each tree found.

## The broad-leaved crown

`vegetation/broadleaf/crown.gltf`, made by `tools/vegetation/generate.py`:

- **Leaves:** four painted twigs (`paint.leaf_clusters`), each with a dozen or so ovate leaves on forking shoots, veined, folded along the
  midrib (the normal map), shading the leaves they cover (the occlusion map); colour bled under the clear texels so mipmaps keep the leaves'
  colour. 1024 a side.
- **Crown:** a cloud of rounded lobes, leaf cards over their surfaces with the twig rooted inwards, normals the lobes' rounded shape so light
  falls across the crown as over a cloud; occlusion deeper in, lower down and in the creases between lobes. 1,000 cards (2,000 triangles) at
  `lod0`, 400 at `lod1`.
- **Limbs:** tapered from the trunk's top up to each lobe, a twig on into it, ending inside the crown; bark painted ridged and mossy.
- 2,880 triangles at `lod0` (a tree may take up to 3,000), 1,040 at `lod1`.

The second uv set holds each vertex's wind weights (how far it sways with its branch, how much it flutters), for swaying crowns later; the
game doesn't move them yet.

## The document

`gameplay/visuals/vegetation.json`, kind `vegetation` (schema `tools/datapacks/schema/vegetation.schema.json`):

```json
{
  "schema_version": 2,
  "kind": "vegetation",
  "crowns": [
    {"picture": "textures/gedit/e01/e01t01_img-441f9a83d7f9042a_16", "region": [0.5, 0.0, 1.0, 0.5], "model": "vegetation/broadleaf/crown.gltf"}
  ]
}
```

- `picture`: as packs name pictures (its first level's path without its extension, as `export-png` writes it).
- `region`: u0, v0, u1, v1 of the picture, v down it; two crowns' regions of one picture don't overlap.
- `model`: a glTF from the data's root, a pack's own: the node `lod0` at least, `lod1` if it has one, +y up.

Read at start-up from the highest-priority pack holding one; the game ships none, so without the pack its crowns are the game's. A pack may
make its own crowns, or other trees' rules, as one document replacing the pack's.

## Turning it on

In the launcher's Mods page, or by naming it in `datapacks/datapacks.json` beside the data (port/datapacks/README.md).
