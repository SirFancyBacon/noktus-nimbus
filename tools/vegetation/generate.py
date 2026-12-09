#!/usr/bin/env python3
"""Generates the Generated Vegetation pack's plants (docs/VEGETATION.md): every picture and model from the parameters and seeds here, so the
same run makes the same files. Writes into the pack's folder (port/datapacks/generated_vegetation by default) and, with --gallery, a
preview of each plant beside the given folder."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

from vegetation import gltf  # noqa: E402
from vegetation.occlusion import bake  # noqa: E402
from vegetation.paint import Bark, Leaves, bark, leaf_clusters  # noqa: E402
from vegetation.palm import Blade, BroadLeaf, Frond, PalmCrown, Rosette, paint_blade, paint_broad_leaf, paint_frond, palm_crown, rosette  # noqa: E402
from vegetation.strand import IvyLeaf, IvyPatch, MossTuft, MossyVine, Strand, ivy_patch, mossy_vine, paint_ivy_leaf, paint_moss_tuft, strand  # noqa: E402
from vegetation.tree import Crown, crown  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
PACK = ROOT / 'port' / 'datapacks' / 'generated_vegetation'

# Each kind: its leaves, bark, crown and seeds. Norune's broad-leaved trees, and its shrubs: a cone of smaller, darker leaves narrowing to a
# point on thin stems from the ground, as the game's own are, under the smaller plants' 1,000 triangles (trees may take 3,000).
KINDS = {
    'broadleaf': {'leaves': Leaves(), 'bark': Bark(), 'crown': Crown(), 'seeds': {'leaves': 7, 'bark': 3, 'crown': 11}},
    'shrub': {
        'leaves': Leaves(light=(62, 80, 40), dark=(18, 28, 12), vein=(76, 92, 50), length=(0.15, 0.21), width=0.48, per_twig=(13, 17),
                     forks=(3, 4), hue_spread=0.06, micro_shadow=0.5),
        'bark': Bark(light=(84, 72, 54), dark=(40, 33, 26), moss=(64, 76, 40), ridges=6),
        'crown': Crown(lobes=(7, 8), lobe_size=(0.4, 0.55), height=1.6, base=0.0, cards=280, card_size=(0.3, 0.42), limb_radius=0.02,
                       sides=4, steps=4, twig_sides=3, root=0.0, lobe_tone=(0.75, 1.0), cone=0.85),
        'seeds': {'leaves': 21, 'bark': 5, 'crown': 33},
        'leaf_size': 512,
    },
}

# Matataki's bushes: rounded domes of the game's own colours (its yellow-olive bushes, its olive hedges, its few dark ones), on stems from
# the ground.
_DOME = dict(lobes=(7, 9), lobe_size=(0.42, 0.6), height=0.85, base=0.0, cards=300, card_size=(0.32, 0.44), limb_radius=0.02, sides=4,
             steps=4, twig_sides=3, root=0.0, lobe_tone=(0.75, 1.0))
_SMALL_LEAVES = dict(length=(0.15, 0.21), width=0.48, per_twig=(13, 17), forks=(3, 4), hue_spread=0.06, micro_shadow=0.5)
KINDS['jungle_shrub'] = {'leaves': Leaves(light=(122, 122, 52), dark=(38, 36, 12), vein=(146, 140, 72), **_SMALL_LEAVES),
                         'bark': Bark(light=(84, 72, 54), dark=(40, 33, 26), moss=(64, 76, 40), ridges=6), 'crown': Crown(**_DOME),
                         'seeds': {'leaves': 41, 'bark': 5, 'crown': 43}, 'leaf_size': 512}
KINDS['hedge'] = {'leaves': Leaves(light=(104, 116, 58), dark=(36, 46, 22), vein=(128, 136, 80), **_SMALL_LEAVES),
                  'bark': Bark(light=(84, 72, 54), dark=(40, 33, 26), moss=(64, 76, 40), ridges=6), 'crown': Crown(**_DOME),
                  'seeds': {'leaves': 51, 'bark': 5, 'crown': 53}, 'leaf_size': 512}
KINDS['dark_bush'] = {'leaves': Leaves(light=(54, 70, 38), dark=(14, 22, 12), vein=(66, 80, 46), **_SMALL_LEAVES),
                      'bark': Bark(light=(84, 72, 54), dark=(40, 33, 26), moss=(64, 76, 40), ridges=6), 'crown': Crown(**_DOME),
                      'seeds': {'leaves': 61, 'bark': 5, 'crown': 63}, 'leaf_size': 512}
# Wise Owl Forest's bushes along its ledges: the same domes, of broader leaves, in the game's own dark blue-green (darker lobes, as the
# forest's light is bright on them).
KINDS['forest_bush'] = {'leaves': Leaves(light=(44, 78, 72), dark=(6, 16, 18), vein=(60, 90, 80), length=(0.22, 0.3), width=0.5,
                                         per_twig=(9, 12), forks=(3, 4), hue_spread=0.05, micro_shadow=0.5),
                        'bark': Bark(light=(84, 72, 54), dark=(40, 33, 26), moss=(64, 76, 40), ridges=6),
                        'crown': Crown(**{**_DOME, 'lobe_tone': (0.55, 0.85)}),
                        'seeds': {'leaves': 71, 'bark': 5, 'crown': 73}, 'leaf_size': 512}


# The desert towns' plants: a palm's crown of feathered fronds from a hub set on its trunk's top, and a rosette of stiff blades on the ground.
# Each frond or blade a shade of its own, which also tells it apart as it sways (sway.glsl's LeafMoved).
# Wise Owl Forest's floor: a fern's clump of the same fronds arching from the ground (no hub: no trunk under it), and a rosette of broad
# leaves; in the colours of the game's own pictures of them.
PALMS = {
    'palm': {'frond': Frond(), 'crown': PalmCrown(shade=(0.75, 1.0)), 'seeds': {'frond': 5, 'crown': 9}, 'hub': True},
    'fern': {'frond': Frond(light=(66, 88, 48), dark=(12, 26, 10), rib=(84, 100, 54), leaflets=20, leaflet_width=0.045, angle=0.65, droop=0.06,
                            pinnules=14, triangular=True, leaflet_jitter=0.12, roughness=0.8),
             'crown': PalmCrown(fronds=(7, 9), length=(0.9, 1.15), width=0.5, rise=(0.45, 0.95), droop=0.3, fold=0.15, segments=8, triangular=True,
                                shade=(0.6, 0.85)),
             'seeds': {'frond': 21, 'crown': 22}, 'hub': False},
}
ROSETTES = {
    'agave': {'blade': Blade(), 'rosette': Rosette(shade=(0.75, 1.0)), 'seeds': {'blade': 6, 'rosette': 4}},
    'broad_leaf': {'leaf': BroadLeaf(light=(52, 88, 58), dark=(9, 22, 13), rib=(86, 116, 76)),
                   'rosette': Rosette(blades=(11, 14), length=(0.8, 1.0), width=0.26, rise=(1.0, 1.45), curl=0.1, fold=0.3, segments=6,
                                      shade=(0.7, 1.0)),
                   'seeds': {'blade': 31, 'rosette': 32}},
}


# Wise Owl Forest's strands, each a length laid along one of the game's strand cards (a rule's `each_card`), chains of them reading as one:
# its moss garlands strung across its rooms, the leafy vines and the twisted vines climbing its trunks; and the ivy on its trunks, a patch a
# card. In the colours of the game's own pictures of them.
STRANDS = {
    'leafy_vine': {'strand': Strand(leaves=26, leaf_length=(0.3, 0.44), leaf_width=0.58, spread=1.35, stem_radius=0.02, shade=(0.6, 0.95)),
                   'leaf': BroadLeaf(light=(80, 132, 90), dark=(30, 44, 30), rib=(104, 150, 110)), 'seeds': {'leaf': 83, 'strand': 84}},
    'twisted_vine': {'strand': Strand(stems=2, twist=1.0, stem_radius=0.035, leaves=3, leaf_length=(0.14, 0.2), spread=1.0),
                     'leaf': BroadLeaf(light=(104, 124, 68), dark=(14, 20, 8), rib=(120, 136, 80)), 'seeds': {'leaf': 85, 'strand': 86}},
}
# The garlands: mossy vines (the owner, 2026-12-08: "mossy over just leafy"), furred all round with moss, a few fern sprigs and tendrils.
MOSSY = {
    'moss_strand': {'vine': MossyVine(tufts=60, tuft_size=(0.045, 0.075), radius=0.018, sprig_length=(0.12, 0.18)),
                    'tuft': MossTuft(light=(72, 88, 30), dark=(14, 22, 5)),
                    'sprig': Frond(light=(100, 124, 52), dark=(30, 46, 14), rib=(110, 130, 60), leaflets=18, leaflet_width=0.03),
                    'bark': Bark(light=(56, 70, 26), dark=(18, 26, 8), moss=(50, 72, 22), ridges=3), 'seeds': {'tuft': 91, 'sprig': 92, 'vine': 93}},
}
IVY = {
    'ivy': {'patch': IvyPatch(), 'leaf': IvyLeaf(light=(80, 102, 42), dark=(10, 24, 7)), 'seeds': {'leaf': 87, 'patch': 88}},
}
STEM_BARK = Bark(light=(70, 62, 40), dark=(28, 24, 16), moss=(56, 70, 34), ridges=4)


def make_strand(name: str, kind: dict, out: Path, ivy: bool = False) -> dict:
    folder = out / 'vegetation' / name
    folder.mkdir(parents=True, exist_ok=True)
    if ivy:
        leaf = paint_ivy_leaf(kind['seeds']['leaf'], kind['leaf'], size=256)
        leaves, stems, note = ivy_patch(kind['seeds']['patch'], kind['patch'])
    else:
        leaf = paint_broad_leaf(kind['seeds']['leaf'], kind['leaf'], size=256)
        leaves, stems, note = strand(kind['seeds']['strand'], kind['strand'])
    wood = bark(5, STEM_BARK, size=256)
    baked_occlusion(leaves, leaf)
    materials = [gltf.Material('leaves', leaf, cutout=True, double_sided=True, foliage=True, transmission=0.3),
                 gltf.Material('stem', wood, cutout=False, double_sided=False)]
    gltf.write(folder / 'crown.gltf', materials, [gltf.Level('lod0', [(leaves.arrays(), 0), (stems.arrays(), 1)])])
    return {'lod0': {'triangles': note['triangles']}}


def make_mossy(name: str, kind: dict, out: Path) -> dict:
    folder = out / 'vegetation' / name
    folder.mkdir(parents=True, exist_ok=True)
    tuft = paint_moss_tuft(kind['seeds']['tuft'], kind['tuft'], size=256)
    sprig = paint_frond(kind['seeds']['sprig'], kind['sprig'], size=256)
    wood = bark(kind['seeds']['vine'], kind['bark'], size=256)
    stems, tufts, sprigs, note = mossy_vine(kind['seeds']['vine'], kind['vine'])
    baked_occlusion(tufts, tuft)
    materials = [gltf.Material('moss', tuft, cutout=True, double_sided=True, foliage=True, transmission=0.2),
                 gltf.Material('sprigs', sprig, cutout=True, double_sided=True, foliage=True, transmission=0.3),
                 gltf.Material('vine', wood, cutout=False, double_sided=False)]
    gltf.write(folder / 'crown.gltf', materials, [gltf.Level('lod0', [(tufts.arrays(), 0), (sprigs.arrays(), 1), (stems.arrays(), 2)])])
    return {'lod0': {'triangles': note['triangles']}}


def baked_occlusion(mesh, picture) -> None:
    """Its vertices' occlusion baked from its own leaves (vegetation/occlusion.py), in place of the generator's estimate."""
    arrays = mesh.arrays()
    alpha = np.asarray(picture.color)[..., 3]
    mesh.occlusion = [float(o) for o in bake(arrays['POSITION'], arrays['indices'], arrays['TEXCOORD_0'], alpha)]


def make_palm(name: str, kind: dict, out: Path) -> dict:
    folder = out / 'vegetation' / name
    folder.mkdir(parents=True, exist_ok=True)
    frond = paint_frond(kind['seeds']['frond'], kind['frond'], size=512)
    materials = [gltf.Material('fronds', frond, cutout=True, double_sided=True, foliage=True, transmission=0.35)]
    levels, notes = [], {}
    for level in (0, 1):
        mesh, note = palm_crown(kind['seeds']['crown'], kind['crown'], level)
        baked_occlusion(mesh, frond)
        levels.append(gltf.Level(f'lod{level}', [(mesh.arrays(), 0)]))
        notes[f'lod{level}'] = {'leaf_triangles': note['triangles']}
    # Its fronds are strips from its origin, each swaying of itself ("leaves").
    gltf.write(folder / 'crown.gltf', materials, levels,
               markers=([('hub', [0.0, 0.0, 0.0], 1.0)] if kind['hub'] else []) + [('leaves', [0.0, 0.0, 0.0], 1.0)])
    return notes


def make_rosette(name: str, kind: dict, out: Path) -> dict:
    folder = out / 'vegetation' / name
    folder.mkdir(parents=True, exist_ok=True)
    blade = paint_broad_leaf(kind['seeds']['blade'], kind['leaf'], size=512) if 'leaf' in kind else paint_blade(kind['seeds']['blade'], kind['blade'], size=256)
    materials = [gltf.Material('blades', blade, cutout=True, double_sided=True, foliage=True, transmission=0.25)]
    levels, notes = [], {}
    for level in (0, 1):
        mesh, note = rosette(kind['seeds']['rosette'], kind['rosette'], level)
        baked_occlusion(mesh, blade)
        levels.append(gltf.Level(f'lod{level}', [(mesh.arrays(), 0)]))
        notes[f'lod{level}'] = {'leaf_triangles': note['triangles']}
    gltf.write(folder / 'crown.gltf', materials, levels, markers=[('leaves', [0.0, 0.0, 0.0], 1.0)])
    return notes


def make(name: str, kind: dict, out: Path) -> dict:
    folder = out / 'vegetation' / name
    folder.mkdir(parents=True, exist_ok=True)
    leaves = leaf_clusters(kind['seeds']['leaves'], kind['leaves'], size=kind.get('leaf_size', 1024))
    wood = bark(kind['seeds']['bark'], kind['bark'], size=512)
    materials = [
        gltf.Material('leaves', leaves, cutout=True, double_sided=True, foliage=True, transmission=0.35),
        gltf.Material('bark', wood, cutout=False, double_sided=False),
    ]
    # Each level's leaves (lodN) and limbs (lodN_limbs) apart: where the game's own tree has a trunk, its limbs are grown from the trunk's
    # tips to the lobes (the "lobe" markers) in their place.
    levels = []
    notes = {}
    for level in (0, 1):
        leaf_mesh, limb_mesh, note = crown(kind['seeds']['crown'], kind['crown'], leaves.notes['rects'], level)
        levels.append(gltf.Level(f'lod{level}', [(leaf_mesh.arrays(), 0)]))
        levels.append(gltf.Level(f'lod{level}_limbs', [(limb_mesh.arrays(), 1)]))
        notes[f'lod{level}'] = note
    markers = [('lobe', at, size) for at, size in notes['lod0']['lobes']]
    gltf.write(folder / 'crown.gltf', materials, levels, markers=markers)
    return notes


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=PACK, help='the pack folder to write into')
    parser.add_argument('--gallery', type=Path, help='a folder for preview pictures of each plant')
    parser.add_argument('--only', help='only these kinds, by name, comma between (to remake a few without the rest)')
    args = parser.parse_args()
    wanted = set(args.only.split(',')) if args.only else None
    chosen = lambda name: wanted is None or name in wanted  # noqa: E731
    for name, kind in PALMS.items():
        if chosen(name):
            print(name, make_palm(name, kind, args.out))
    for name, kind in ROSETTES.items():
        if chosen(name):
            print(name, make_rosette(name, kind, args.out))
    for name, kind in STRANDS.items():
        if chosen(name):
            print(name, make_strand(name, kind, args.out))
    for name, kind in MOSSY.items():
        if chosen(name):
            print(name, make_mossy(name, kind, args.out))
    for name, kind in IVY.items():
        if chosen(name):
            print(name, make_strand(name, kind, args.out, ivy=True))
    for name, kind in KINDS.items():
        if not chosen(name):
            continue
        notes = make(name, kind, args.out)
        print(name, json.dumps({level: {k: v for k, v in note.items() if 'triangles' in k} for level, note in notes.items()}), len(notes['lod0']['lobes']), 'lobes')
        if args.gallery:
            from vegetation.preview import render
            from PIL import Image
            args.gallery.mkdir(parents=True, exist_ok=True)
            leaves = leaf_clusters(kind['seeds']['leaves'], kind['leaves'], size=512)
            wood = bark(kind['seeds']['bark'], kind['bark'], size=256)
            leaf_mesh, limb_mesh, _ = crown(kind['seeds']['crown'], kind['crown'], leaves.notes['rects'], 0)
            parts = [(leaf_mesh.arrays(), leaves.color, leaves.normal, True), (limb_mesh.arrays(), wood.color, None, False)]
            Image.fromarray(render(parts, [0, 1.2, 4.6], [0, 1.0, 0])).save(args.gallery / f'{name}.png')
    return 0


if __name__ == '__main__':
    sys.exit(main())
