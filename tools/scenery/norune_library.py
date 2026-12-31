"""Norune's shared materials: pictures that repeat, which the town's buildings lay over their walls in place of a bake of their own.

    blender --background --factory-startup --python tools/scenery/norune_library.py -- [--size N] [--out DIR] [--only NAME]

Each is modelled as the buildings' own detail is (the wall stone by stone) on a flat sheet that joins itself at every edge, and
baked onto one square: <name>_color.png, _normal.png and _orm.png in DIR.
"""
import os
import sys
import tempfile
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit                                                       # noqa: E402
from scenery.stonework import WORN_RINGS, brick_cells, rubble_cells, stones   # noqa: E402

SIDE = 64.0     # a sheet's side in the game's units: 32 texels a unit at 2048


def repeating(a, described, side):
    """What `described()` adds to the detailed source, stood again on every side of the sheet: what reaches over an edge comes in
    at the edge across from it, and the sheet's rim is shaded by its neighbours as its middle is."""
    start = len(a.high)
    described()
    for number, (shape, surface, tone) in enumerate(a.high[start:], start):
        shape.lay = kit.lay_of(shape, number)           # each copy lays its surface as the one it copies does
        for i, j in ((i, j) for i in (-1, 0, 1) for j in (-1, 0, 1) if (i, j) != (0, 0)):
            beside = kit.Shape()
            beside.add([(x + i * side, y, z + j * side) for x, y, z in shape.vertices], shape.faces, shape.uvs)
            beside.lay = shape.lay
            a.high.append((beside, surface, tone))


def sheet(a, mortar, side):
    """The sheet itself: the mortar behind everything, reaching a sheet's width past every edge, and the one square the bake fills."""
    behind, square = kit.Shape(), kit.Shape()
    reach = side / mortar.tile          # a whole number of the mortar's own repeats, so it joins itself too
    behind.add([(-side, 0.0, -side), (2 * side, 0.0, -side), (2 * side, 0.0, 2 * side), (-side, 0.0, 2 * side)], [(0, 1, 2, 3)],
               [(-reach, -reach), (2 * reach, -reach), (2 * reach, 2 * reach), (-reach, 2 * reach)])
    square.add([(0.0, 0.0, 0.0), (side, 0.0, 0.0), (side, 0.0, side), (0.0, 0.0, side)], [(0, 1, 2, 3)], [(0, 0), (1, 0), (1, 1), (0, 1)])
    behind.lay = np.zeros(4)            # the one lay throughout: the other is of another size, and wouldn't come round
    a.as_given.update((id(behind), id(square)))
    a.high.append((behind, mortar, np.ones((4, 3))))
    a.low.append((square, 'sheet', 0, True))


def wall(name, seed, lay):
    """A wall of Norune's stone: its mortar, and the stones `lay(a, place, rocks)` models on it."""
    mortar = kit.photo('mortar', 'rock_face_03', (158, 134, 102), tile=SIDE / 7, contrast=0.5, roughness=(0.9, 1.0))
    rocks = [kit.photo('rock', 'rock_face_03', (224, 198, 159), tile=14.0, contrast=0.7, roughness=(0.85, 1.0)),
             kit.photo('rock_dry', 'rock_boulder_dry', (224, 198, 159), tile=11.0, contrast=0.7, roughness=(0.85, 1.0))]
    a = kit.Asset(name, seed=seed)
    sheet(a, mortar, SIDE)
    place = lambda x, y: (np.array([x, 0.0, y]), np.array([0.0, -1.0, 0.0]))
    repeating(a, lambda: lay(a, place, rocks), SIDE)
    return a, [mortar, *rocks]


# An old wall's stones, by colour: a few gone dark and grey with damp and soot, a few bleached, the rest the stone's own.
OLD_TONES = ((0.13, (0.72, 0.74, 0.78)), (0.09, (1.12, 1.1, 1.05)), (0.78, (1.0, 1.0, 1.0)))


def rubble(seed):
    """The house walls: flat rubble in rough courses, weathered, as Toan's tower's. Each stone's own dirt is the sheet's; of the
    broad stains only a little, for one that came round with every repeat would show the repeat: a building lays its own over
    the sheet (its vertices' colour)."""
    cells = rubble_cells(SIDE, SIDE, 4.6, 1.8, 0.1, seed * 7 + 4, large=0.12, wrap_up=True)
    return lambda a, place, rocks: stones(a, cells, place, rocks, proud=(0.5, 1.15), seed=1, light=0.2, rings=WORN_RINGS, rough=2.3, weather=0.7, stains=0.3,
                                          chips=(3, 8), uneven=1.0, tones=OLD_TONES)


def blocks(seed):
    """Courses of larger dressed blocks, four units high: a wall's plinth is one course of it."""
    cells = brick_cells(SIDE, SIDE, 6.5, 4.0, 0.25, seed * 7 + 5)
    return lambda a, place, rocks: stones(a, cells, place, rocks, proud=(0.25, 0.55), seed=2, cuts=(0.05, 0.12), weather=0.55, stains=0.3, uneven=0.6, tones=OLD_TONES)


# The materials that are a surface as it repeats: the town's timber, thatch and forged iron. A building's darker or greyer kind of
# one is the same sheet, toned in its vertices' colour.
SURFACES = {'norune_timber': lambda: kit.wood(mean_srgb=(92, 80, 62)),
            'norune_thatch': lambda: kit.photo('thatch', 'reed_roof_04', (175, 147, 92), tile=18.0, contrast=1.2, roughness=(0.85, 1.0)),
            'norune_iron': lambda: kit.iron('forged', paint_srgb=(60, 58, 56), rust_srgb=(78, 46, 28), bare=True)}

MATERIALS = {'norune_rubble_a': lambda: wall('norune_rubble_a', 1, rubble(1)), 'norune_rubble_b': lambda: wall('norune_rubble_b', 2, rubble(2)),
             'norune_blocks_a': lambda: wall('norune_blocks_a', 3, blocks(3))}


def main():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    option = lambda name, default: args[args.index(name) + 1] if name in args else default
    size, out = int(option('--size', '2048')), option('--out', None) or tempfile.mkdtemp(prefix='norune_library_')
    for name, surface in SURFACES.items():
        if option('--only', name) == name:
            kit.reset()
            kit.shared_pictures(surface(), out, name)
            print(f'{name}: written to {out}', flush=True)
    for name, describe in MATERIALS.items():
        if option('--only', name) != name:
            continue
        kit.reset()
        started = time.time()
        asset, surfaces = describe()
        high, low, _ = kit.build(asset)
        print(f'{name}: built by {time.time() - started:.0f} s', flush=True)
        kit.bake(asset, high, low, surfaces, size, out, samples=6, occlusion_samples=64, cage=2.8, reach=5.6)       # past the proudest stone: a face the rays start under bakes black
        print(f'{name}: written to {out} by {time.time() - started:.0f} s', flush=True)


main()
