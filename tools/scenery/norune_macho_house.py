"""Macho's house in Norune (the town's `gedit/e01/scene.scn.offset_275136`, its nearest level): two round huts of rubble stone
under thatch, the larger with a brick chimney, the house door and a ladder leant on its eave, the smaller joined to its side;
windows, the wall lantern, a barbell behind; and its plot, the one every Norune house stands on.

    blender --background --factory-startup --python tools/scenery/norune_macho_house.py -- --library DIR [--level 0|1|2] [--size N]
        [--out DIR] [--masters DIR] [--shape FILE]

Role: a hero asset, 3,000 to 10,000 triangles. Its walls, timber and thatch are the town's shared materials (`--library`, made
by `norune_library.py`); its own bake holds what is its alone. Its measurements are typed here from the game's house looked at
beside it. It names the frames it remakes; the shrubs' cards (`kusa`, `Kkusa`) and the lantern's glow stay the game's own.
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit  # noqa: E402
from scenery.fittings import wall_lamp  # noqa: E402
from scenery.groundworks import norune_plot  # noqa: E402
from scenery.joinery import house_door  # noqa: E402
from scenery.norune import make, take_library  # noqa: E402
from scenery.roundhouse import Hut, chimney, hut_windows, ladder, thatch, wall  # noqa: E402

# The house's three distance levels, nearest first: the game's model of each, the triangles each may have, and the size its own
# pictures are baked at.
LEVELS = (('scene.scn.offset_275136', (3000, 10000), 2048), ('scene.scn.offset_368960', (0, 2500), 1024), ('scene.scn.offset_437680', (0, 1580), 1024))
FURTHER_NAMES = {'vabel__N': 'vabel', 'win1__N': 'win1', 'win2__CFN': 'win2__CF', 'Kwin1__N': 'Kwin1', 'Kwin2__CFN': 'Kwin2__CF', 'light1__N': 'light1',
                 'light2__CFN': 'light2__CF'}
FRAMES = ('h02', 'bessitu', 'saku', 'vabel__N', 'win1__N', 'win2__CFN', 'Kwin1__N', 'Kwin2__CFN', 'light1__N', 'light2__CFN', 'dodai')

GROUND = 10.0
MAIN = Hut((25.5, 10.1), 34.0, -7.8, GROUND, 51.5)          # the larger hut: its middle, corners' radius, first corner's angle, foot, wall's top
SIDE = Hut((-27.6, -6.4), 23.85, 19.3, GROUND, 41.1)        # the smaller, at its side (the game's `bessitu`)
# The windows' openings: where each is on the plan, its middle's height, its width and height (the game's); then each frame's size.
MAIN_WINDOWS = ((55.8, -2.5, 25.25, 7.6, 9.9), (21.2, 42.7, 25.25, 7.6, 9.9), (45.5, -15.9, 42.35, 7.6, 9.9), (51.6, 30.15, 42.35, 7.6, 9.9),
                (5.55, 36.2, 42.35, 7.6, 9.9))
SIDE_WINDOWS = ((-14.55, -25.3, 22.75, 6.1, 8.9), (-48.4, 3.45, 22.75, 6.1, 8.9), (-50.55, -8.1, 35.1, 4.4, 6.2), (-25.85, -29.3, 35.1, 4.4, 6.2),
                (-29.3, 16.55, 35.1, 4.4, 6.2))
DOOR = (12.75, -19.05)              # the house door's middle on the plan; its leaf stands 1.04 inside the wall's face
DOOR_CUT, DOOR_LATCH = (17.2, 3.3), 9.45


def barbell(a, iron):
    """Macho's barbell on the ground behind the house: two round weights on a bar (the game's are six-sided)."""
    ends, z = (np.array([-14.25, 30.2]), np.array([0.1, 42.95])), GROUND + 4.6          # round, they stand on the ground at their own radius
    along = (ends[1] - ends[0]) / np.linalg.norm(ends[1] - ends[0])
    across = np.array([along[1], -along[0]])

    def round_(middle, radius, sides=16):
        return [np.array([*(middle + across * radius * math.cos(2 * math.pi * k / sides)), z + radius * math.sin(2 * math.pi * k / sides)]) for k in range(sides)]

    for end in ends:
        faces = (end - along * 1.5, end + along * 1.5)
        tip = lambda middle: [np.array([*middle, z])] * 16
        a.loft([tip(faces[0]), round_(faces[0], 4.25), round_(faces[0] + along * 0.3, 4.6), round_(faces[1] - along * 0.3, 4.6), round_(faces[1], 4.25), tip(faces[1])], iron,
               'vabel__N', relief=0.04, dark=0.8)
    a.beam((*(ends[0] - along * 2.2), z), (*(ends[1] + along * 2.2), z), 1.0, 1.0, iron, 'vabel__N', side=(0, 0, 1), corner=0.42, corner_points=3, sway=0.0,
           relief=0.02)


def house(level, s, window_lit, lamp_lit, library):
    a = kit.Asset('norune_macho_house', seed=83, level=level, names=FURTHER_NAMES if level else None)
    take_library(a, s, library)
    # The larger hut.
    openings = wall(a, MAIN, s['stone'], 'h02', library, 'norune_rubble_a', MAIN_WINDOWS, door=(*DOOR, GROUND, DOOR_CUT))
    hut_windows(a, openings, [(6.0, 7.7)] * 5, s['wood'], s['stone'], s['glass'], window_lit, 'h02', 'win1__N', 'win2__CFN')
    thatch(a, MAIN, s['thatch'], s['dark_thatch'], 'h02', eave=(42.0, 39.2), corner=14.7, gables=(37.2, 127.2, 307.2), shoulder=(14.0, 40.85, 3.3),
           flat=(5.6, 42.9, 13.7), cone=((26.2, 65.3), (18.0, 76.5), (10.6, 86.6)), cap=((11.3, 86.0), (10.4, 88.4), (6.2, 90.7), (0.0, 91.7)), thick=5.5, lift=3.3)
    chimney(a, 46.8, 8.55, 62.0, 85.1, 91.0, 8.7, 10.4, s['brick'], s['joint'], s['soot'], 'h02')
    k, out, along, along_s = MAIN.side(*DOOR)
    with a.unique():
        sill = np.array([*MAIN.centre, GROUND]) + out * (MAIN.face - 1.04) + along * along_s
        house_door(a, sill, out, along, s['door_wood'], s['trim'], s['forged'], s['mount'], 'h02', cut=DOOR_CUT, latch=DOOR_LATCH)
    ladder(a, ((70.4, 2.4, GROUND - 1.0), (68.9, -7.5, GROUND - 1.0)), ((62.6, 6.1, 58.0), (61.1, -3.7, 58.3)), (7, 0.149, 0.871), s['wood'], 'h02')
    # The lantern, on the door's face at its left corner.
    _, out, along, along_s = MAIN.side(5.75, -17.3)
    wall_lamp(a, np.array([*MAIN.centre, 23.8]) + out * (MAIN.face + 0.5) + along * along_s, out, along, s['mount'], s['patina'], s['lamp_glass'], lamp_lit)
    # The smaller hut.
    openings = wall(a, SIDE, s['stone'], 'bessitu', library, 'norune_rubble_b', SIDE_WINDOWS, grid=2, slide=0.37)
    hut_windows(a, openings, [(4.5, 6.7)] * 2 + [(3.4, 5.0)] * 3, s['wood'], s['stone'], s['glass'], window_lit, 'bessitu', 'Kwin1__N', 'Kwin2__CFN')
    thatch(a, SIDE, s['thatch'], s['dark_thatch'], 'bessitu', eave=(29.45, 31.9), corner=342.0, gables=(94.5, 184.5, 274.5), shoulder=(13.8, 28.6, 2.4),
           flat=(5.8, 30.35, 10.3), cone=((18.4, 51.5), (12.6, 58.9), (7.5, 65.4)), cap=((8.1, 64.9), (7.3, 66.6), (4.3, 68.3), (0.0, 69.0)), thick=4.1, lift=2.4,
           fine=64)
    with a.near(1):
        barbell(a, s['forged'])
    norune_plot(a, s['step_stone'], s['tread_stone'], s['pole_wood'], s['panel_wood'], fence='saku')
    return a


if __name__ == '__main__':
    make(house, LEVELS, FRAMES)
