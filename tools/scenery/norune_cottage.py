"""Norune's cottages, two designs the game builds twice each: the plain one (Laura's house, `h03`, the town's
`gedit/e01/scene.scn.offset_529856`; Paige's, `h10`, `offset_2465280`) and the one with a porch (Claude's, `h04`, `offset_747008`;
the Hag's, `h11`, `offset_2695296`), its wall narrower under the same roof, whose front eave four posts carry. A rectangle of rubble
stone under a hipped thatch roof with a gable over each of its three upper windows; a brick chimney on the ridge, the house door
and the wall lantern at the front, a lean-to shed of planks at its end; and its plot, the one every Norune house stands on.

    blender --background --factory-startup --python tools/scenery/norune_cottage.py -- --house h03|h10|h04|h11 --library DIR [--level 0|1|2]
        [--size N] [--out DIR] [--masters DIR] [--shape FILE]

Role: a hero asset, 3,000 to 10,000 triangles. Its walls, timber and thatch are the town's shared materials; its own bake holds
what is its alone. It names the frames it remakes: the shrubs' cards and what stands in each one's yard (Laura's cart, Paige's
wheel, the crates, bench and pots) stay the game's own.
"""
import os
import sys
import tempfile

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit, yard  # noqa: E402
from scenery.cottage import hipped_thatch, shed  # noqa: E402
from scenery.fittings import wall_lamp  # noqa: E402
from scenery.groundworks import norune_plot  # noqa: E402
from scenery.joinery import house_door  # noqa: E402
from scenery.norune import make, take_library  # noqa: E402
from scenery.roundhouse import Box, chimney, hut_windows, wall  # noqa: E402

# Each house: its design, and its three distance levels, nearest first: the game's model of each, the triangles each may have,
# and the size its own pictures are baked at.
SIZES = ((3000, 10000), 2048), ((0, 2500), 1024), ((0, 1580), 1024)
HOUSES = {
    'h03': ('plain', (529856, 610016, 671488)),
    'h10': ('plain', (2465280, 2552752, 2618432)),
    'h04': ('porch', (747008, 827536, 888672)),
    'h11': ('porch', (2695296, 2785440, 2856320)),
}
FURTHER_NAMES = {'win1__N': 'win1', 'win2__CFN': 'win2__CF', 'light1__N': 'light1', 'light2__CFN': 'light2__CF', 'chari__N': 'chari', 'syarin__N': 'syarin',
                 'hako__N': 'hako', 'benchi__N': 'benchi', 'tubo__N': 'tubo'}
# What stands in each house's yard, each a frame of its own the game shows or hides.
YARD = {'h03': ('chari__N',), 'h10': ('syarin__N',), 'h04': ('hako__N', 'benchi__N'), 'h11': ('tubo__N', 'benchi__N')}
GROUND = 10.0
# The two designs' measures, the game's. Windows: where each opening is on the plan, its middle's height, its width and height.
# The door: its middle on the plan and how far inside the wall's face its leaf stands. Gables: the way each one's side faces and
# where its middle lies along that side.
DESIGNS = {
    'plain': dict(
        box=((-45.4, -22.8), (54.6, 37.2), 42.8),
        windows=((8.0, -22.8, 24.7, 7.6, 9.8), (54.6, -8.4, 24.7, 7.6, 9.8), (40.6, 37.2, 24.7, 7.6, 9.8), (9.6, 37.2, 24.7, 7.6, 9.8),
                 (28.35, -22.8, 36.25, 7.7, 9.9), (-19.25, 37.2, 36.25, 7.7, 9.9), (54.6, 12.95, 36.25, 7.7, 9.9)),
        door=(-18.7, 1.3), lamp=-27.3, slide=0.21,
        eave=((-53.2, -28.2), (61.8, 43.4), 8.0, 33.6), slope=((-40.1, -12.9), (48.9, 27.4), 3.5, 59.0), ridge=((-32.6, 2.0), (41.8, 12.5), 0.0, 76.0),
        gables=(((0, -1), 28.4), ((0, 1), 19.5), ((1, 0), 13.5)), chimney=(24.2, 7.3), shed=((-67.6, -2.2), (-39.6, 25.8), 28.7, 37.5), posts=()),
    'porch': dict(
        box=((-50.0, -21.1), (50.0, 29.9), 42.8),
        windows=((3.45, -21.1, 24.7, 7.6, 9.8), (50.0, -9.5, 24.7, 7.6, 9.8), (36.0, 29.9, 24.7, 7.6, 9.8), (5.0, 29.9, 24.7, 7.6, 9.8),
                 (23.75, -21.1, 36.25, 7.7, 9.9), (-23.9, 29.9, 36.25, 7.7, 9.9), (50.0, 5.65, 36.25, 7.7, 9.9)),
        door=(-23.3, 1.2), lamp=-32.5, slide=0.63,
        eave=((-57.9, -35.4), (57.2, 35.4), 8.0, 33.7), slope=((-44.7, -20.2), (44.3, 20.2), 3.5, 57.9), ridge=((-37.2, -4.1), (37.2, 4.1), 0.0, 74.8),
        gables=(((0, -1), 24.1), ((0, 1), 24.1), ((1, 0), 6.3)), chimney=(19.6, 0.0), shed=((-72.6, -6.5), (-44.6, 21.5), 29.1, 37.1),
        posts=((-43.65, -32.85), (-19.55, -32.85), (4.55, -32.85), (43.65, -32.85))),      # the porch's, under the front eave
}


def house(name, level, s, window_lit, lamp_lit, library):
    d = DESIGNS[HOUSES[name][0]]
    a = kit.Asset(f'norune_{name}', seed=131 + sorted(HOUSES).index(name), level=level, names=FURTHER_NAMES if level else None, sheets_to=0)
    take_library(a, s, library)
    s.update(yard.surfaces())
    box = Box(d['box'][0], d['box'][1], GROUND, d['box'][2])
    front = box.low[1]
    openings = wall(a, box, s['stone'], name, library, 'norune_rubble_b', d['windows'], door=(d['door'][0], front, GROUND, None), grid=3, slide=d['slide'])
    hut_windows(a, openings, [(6.0, 7.7)] * len(d['windows']), s['wood'], s['stone'], s['glass'], window_lit, name, 'win1__N', 'win2__CFN')
    hipped_thatch(a, box, s['thatch'], s['dark_thatch'], name, eave=d['eave'], slope=d['slope'], ridge=d['ridge'], gables=d['gables'])
    chimney(a, *d['chimney'], 60.0, 86.6, 93.3, 12.0, 14.4, s['brick'], s['joint'], s['soot'], name)
    out, along = np.array([0.0, -1.0, 0.0]), np.array([1.0, 0.0, 0.0])
    with a.unique():
        house_door(a, (d['door'][0], front + d['door'][1], GROUND), out, along, s['door_wood'], s['trim'], s['forged'], s['mount'], name)
    wall_lamp(a, (d['lamp'], front - 0.5, 23.8), out, along, s['mount'], s['patina'], s['lamp_glass'], lamp_lit)
    for x, y in d['posts']:
        a.beam((x, y, GROUND - 0.5), (x, y, d['eave'][3] + 2.6), 2.5, 2.5, s['wood'], name, side=(1, 0, 0), corner=0.25, corner_points=1, sway=0.008,
               relief=0.05, flat=True, caps=(False, False), grime=GROUND + 5.0)
    low, high, back, top = d['shed']
    shed(a, low, high, GROUND - 0.5, back, top, s['panel_wood'], 'koya')
    norune_plot(a, s['step_stone'], s['tread_stone'], s['pole_wood'], s['panel_wood'], fence='saku')
    props(a, name, s)
    return a


def props(a, name, s):
    """The yard's own things, where the game has them: Laura's child's cart, the wagon wheel leant on Paige's wall, Claude's
    crates and bench, the Hag's pots and bench."""
    with a.unique():
        if name == 'h03':
            yard.toy_cart(a, (26.2, -31.5), (35.7, -28.9), GROUND, s['cart_paint'], s['wheel_wood'], 'chari__N')
        if name == 'h10':
            yard.wagon_wheel(a, (59.1, 14.05, 22.3), (0.977, 0.0, 0.215), 12.5, s['wheel_wood'], s['forged'], 'syarin__N')
        if name == 'h04':
            label = yard.prawn_label(tempfile.mkdtemp(prefix='norune_label_'))
            for corners, low in ((((59.3, -16.6), (66.4, -9.6), (59.4, -2.4), (52.3, -9.5)), 0.0), (((55.5, -2.9), (65.3, -0.7), (63.0, 9.1), (53.2, 6.8)), 0.0),
                                 (((54.1, -7.0), (64.0, -8.9), (65.8, 0.9), (56.0, 2.8)), 10.0)):
                yard.crate(a, corners, GROUND + low, GROUND + low + 10.0, s['crate_wood'], 'hako__N', label, stacked=low > 0)
        if name in ('h04', 'h11'):
            yard.bench(a, (21.2, -30.2), (42.2, -22.2), GROUND - 0.2, s['bench_wood'], 'benchi__N')
    if name == 'h11':
        with a.unique(), a.sheet('pots', 1024):         # their painted bands want more room than the house's sheet has for them
            for (x, y), tall, belly, repeats in (((56.8, -3.1), 12.7, 5.05, 4), ((54.75, -12.1), 8.8, 4.05, 4), ((40.7, 34.3), 5.3, 3.35, 3)):
                yard.pot(a, (x, y, GROUND - 0.2), tall, belly, s['clay'], 'tubo__N', repeats=repeats)


if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    which = args[args.index('--house') + 1] if '--house' in args else None
    if which not in HOUSES:
        sys.exit('--house ' + ', '.join(sorted(HOUSES)))
    levels = [(f'scene.scn.offset_{offset}', budget, size) for offset, (budget, size) in zip(HOUSES[which][1], SIZES)]
    make(lambda *more: house(which, *more), levels, (which, 'koya', 'saku', 'win1__N', 'win2__CFN', 'light1__N', 'light2__CFN', 'dodai') + YARD[which])
