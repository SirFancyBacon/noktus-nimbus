"""Alnet's house in Norune (the town's `gedit/e01/scene.scn.offset_970400`, its nearest level): a cottage of two storeys, rubble
stone under a hipped thatch roof with three gables, whose front eave four tall posts carry; a double door at the ground, and an
outside stair along the front up to a balcony and the upper door; a brick chimney on the ridge, the wall lantern by the upper
door, a lean-to shed of planks at its end; and its plot, the one every Norune house stands on.

    blender --background --factory-startup --python tools/scenery/norune_alnet_house.py -- --library DIR [--level 0|1|2] [--size N]
        [--out DIR] [--masters DIR] [--shape FILE]

Role: a hero asset, 3,000 to 10,000 triangles. Its walls, timber and thatch are the town's shared materials; its own bake holds
what is its alone. It names the frames it remakes: the shrubs' cards and the barrels in its yard stay the game's own.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit  # noqa: E402
from scenery.cottage import hipped_thatch, shed  # noqa: E402
from scenery.fittings import wall_lamp  # noqa: E402
from scenery.groundworks import norune_plot  # noqa: E402
from scenery.joinery import double_door, house_door, planks  # noqa: E402
from scenery.norune import make, take_library  # noqa: E402
from scenery.roundhouse import Box, chimney, hut_windows, wall  # noqa: E402

LEVELS = (('scene.scn.offset_970400', (3000, 10000), 2048), ('scene.scn.offset_1073392', (0, 2500), 1024), ('scene.scn.offset_1152672', (0, 1580), 1024))
FURTHER_NAMES = {'win1__N': 'win1', 'win2__CFN': 'win2__CF', 'light1__N': 'light1', 'light2__CFN': 'light2__CF'}
FRAMES = ('h05', 'step', 'koya', 'saku', 'win1__N', 'win2__CFN', 'light1__N', 'light2__CFN', 'dodai')
GROUND = 10.0
BOX = Box((-50.0, -21.2), (50.0, 43.8), GROUND, 82.0)
FRONT = -21.2
# The windows' openings: where each is on the plan, its middle's height, its width and height (the game's): the ground floor's,
# the upper floor's, and the three under the gables.
WINDOWS = ((35.75, 43.8, 24.75, 7.6, 9.8), (0.05, 43.8, 24.75, 7.6, 9.8), (-4.15, FRONT, 24.75, 7.6, 9.8), (-50.0, -6.55, 24.75, 7.6, 9.8),
           (-24.15, 43.8, 57.75, 7.6, 9.8), (4.2, FRONT, 57.75, 7.6, 9.8), (50.0, 15.35, 57.75, 7.6, 9.8),
           (-50.0, 12.95, 69.7, 7.6, 9.8), (23.9, 43.8, 70.0, 7.6, 9.8), (-23.75, FRONT, 70.0, 7.6, 9.8))
DECK = 43.0                         # the balcony's floor, the upper door's sill
OUT, ALONG, UP = np.array([0.0, -1.0, 0.0]), np.array([1.0, 0.0, 0.0]), np.array([0.0, 0.0, 1.0])


def stair(a, wood):
    """The outside stair and the balcony, the game's: a flight of thirteen rises along the front wall from the ground at the
    house's left up to a deck of boards before the upper door, which runs on to the house's right corner; a string each side of
    the flight, a deep board round the deck's edge, and a handrail on slender posts down the flight and round the deck."""
    near, far = FRONT - 15.5, FRONT + 0.5                           # the stair's outer side and its side at the wall
    count, going = 13, 3.07                                        # thirteen rises: twelve treads, then the deck
    end = -13.1                                                    # the deck's edge, where the top tread ends
    start = end - going * (count - 1)                              # where the flight leaves the ground
    rise = (DECK - GROUND) / count
    timber = dict(surface=wood, frame='step', sway=0.008, relief=0.05, flat=True, corner_points=1, dark=0.92)
    planks(a, (end - 0.1, near, DECK - 0.5), -OUT, ALONG, 49.4 - end + 0.1, 5, (far - near) / 5, 1.0, wood, 'step', caps=(True, True))
    a.beam((end - 0.3, near - 0.5, DECK - 2.4), (49.9, near - 0.5, DECK - 2.4), 1.1, 4.4, side=(0, 1, 0), corner=0.15, **timber)          # the deck's front board
    a.beam((49.4, near - 1.0, DECK - 2.4), (49.4, far, DECK - 2.4), 1.1, 4.4, side=(1, 0, 0), corner=0.15, **timber)                  # and its end's
    fall = (DECK - GROUND - rise) / (end - start)                    # the flight's slope, tread to tread
    foot = np.array([start - 0.3, 0.0, GROUND - 0.9])
    head = np.array([end - 0.2, 0.0, foot[2] + fall * (end - 0.2 - foot[0])])       # its cut end under the deck's edge
    for y in (near - 0.5, far):
        a.beam(foot + (0, y, 0), head + (0, y, 0), 1.1, 3.7, side=(0, 1, 0), corner=0.15, grime=GROUND + 5.0, **timber)
    with a.near(1):
        for k in range(count - 1):
            x, z = start + going * (k + 0.5), GROUND + rise * (k + 1)
            a.beam((x, near, z - 0.3), (x, far, z - 0.3), going + 0.15, 0.6, wood, 'step', side=(1, 0, 0), corner=0.1, corner_points=1, sway=0.006,
                   relief=0.05, flat=True, dark=0.88 + 0.03 * (k % 3))
            a.beam((x - going / 2 + 0.2, near, z - rise / 2 - 0.3), (x - going / 2 + 0.2, far, z - rise / 2 - 0.3), 0.4, rise - 0.6, wood, 'step',
                   side=(1, 0, 0), corner=0.05, corner_points=1, sway=0.004, relief=0.04, flat=True, dark=0.8)
        x, z = end, DECK                # the last riser, from the top tread to the deck
        a.beam((x + 0.2, near, z - rise / 2 - 0.3), (x + 0.2, far, z - rise / 2 - 0.3), 0.4, rise - 0.6, wood, 'step', side=(1, 0, 0), corner=0.05,
               corner_points=1, sway=0.004, relief=0.04, flat=True, dark=0.8)
    if a.level >= 2:                    # the furthest level: one sloping board between the strings, the treads baked onto it
        a.beam((start, (near + far) / 2, GROUND + 0.4), (end, (near + far) / 2, DECK - 0.6), far - near - 0.6, 0.6, wood, 'step', side=(0, 1, 0), corner=0.0,
               corner_points=1, sway=0.0, relief=0.0, flat=True, high=False)
    # The handrail: up the flight on the outer string, level along the deck's front, and back along its end to the wall.
    slope = lambda x: GROUND + (DECK - GROUND - rise) * (x - start) / (end - start) + rise * 0.5
    meet = end + (DECK + 8.5 - slope(end) - 8.6) / fall                # where the flight's rail comes up to the deck's
    line = [np.array([start - 1.5, near - 0.5, slope(start - 1.5) + 8.6]), np.array([meet, near - 0.5, DECK + 8.5]), np.array([49.4, near - 0.5, DECK + 8.5]),
            np.array([49.4, far - 0.4, DECK + 8.5])]         # its end a hair in the wall, which has leaned in there
    for n, (p, q) in enumerate(zip(line, line[1:])):
        if n == 1:                      # the front's length starts in the flight's rail, closing the notch at its top, and runs on to fill the corner
            p, q = p - (0.29, 0, 0), q + (0.45, 0, 0)
        elif n == 2:                    # and the end's starts at the front's inner side, so no two faces lie in one plane
            p = p + (0, 0.45, 0)
        a.beam(p, q, 0.9, 0.9, side=(0, 0, 1), corner=0.1, **timber)
    for x, y, last in ((-39.6, near - 0.5, 1), (-30.6, near - 0.5, 2), (-21.7, near - 0.5, 1), (end, near - 0.5, 2), (10.0, near - 0.5, 1), (36.1, near - 0.5, 2),
                       (49.4, near - 0.5, 2), (49.4, FRONT - 5.4, 1)):
        base, top = (slope(x) + 0.1, slope(x) + 8.4) if x < end else (DECK - 0.3, min(slope(x) + 8.4, DECK + 8.2))      # from in the string or the deck's board up into the rail
        with a.near(last):
            a.beam((x, y, base), (x, y, top), 0.7, 0.7, side=(1, 0, 0), corner=0.08, caps=(False, False), **timber)


def house(level, s, window_lit, lamp_lit, library):
    a = kit.Asset('norune_alnet_house', seed=167, level=level, names=FURTHER_NAMES if level else None)
    take_library(a, s, library)
    # The wall, open for the windows, the upper door (a house door) and the double door at the ground.
    openings = wall(a, BOX, s['stone'], 'h05', library, 'norune_rubble_a', WINDOWS, door=(37.5, FRONT, DECK, None), grid=3, slide=0.47,
                    gaps=((30.0, FRONT, GROUND - 1.0, 35.9, 31.2),))        # under the double door's frame on every side
    hut_windows(a, openings, [(6.0, 7.7)] * len(WINDOWS), s['wood'], s['stone'], s['glass'], window_lit, 'h05', 'win1__N', 'win2__CFN')
    hipped_thatch(a, BOX, s['thatch'], s['dark_thatch'], 'h05', eave=((-58.9, -43.3), (59.6, 49.9), 7.0, 68.8), slope=((-44.5, -20.5), (46.5, 31.2), 3.5, 98.1),
                  ridge=((-38.2, 0.2), (38.3, 12.7), 0.0, 120.1), gables=(((0, -1), -24.85), ((0, 1), -24.85), ((-1, 0), -13.9)), thick=7.7, feet=19.35,
                  shoulder=(11.85, 2.1, 4.6), flat=(5.55, 4.6, 13.1), lift=2.6)
    chimney(a, 21.7, -0.5, 103.0, 130.0, 136.6, 14.4, 17.1, s['brick'], s['joint'], s['soot'], 'h05')
    with a.unique():
        house_door(a, (37.5, FRONT + 1.0, DECK), OUT, ALONG, s['door_wood'], s['trim'], s['forged'], s['mount'], 'h05')
        double_door(a, (30.0, FRONT + 3.3, GROUND), OUT, ALONG, s['door_wood'], s['trim'], s['forged'], 'h05', head=24.84, pull=8.05)
    wall_lamp(a, (29.1, FRONT + 0.11, 56.9), OUT, ALONG, s['mount'], s['patina'], s['lamp_glass'], lamp_lit)
    for x in (-48.95, -2.85, 23.05, 48.75):             # the posts that carry the front eave
        a.beam((x, -36.65, GROUND - 0.5), (x, -36.65, 72.0), 2.5, 2.5, s['wood'], 'h05', side=(1, 0, 0), corner=0.25, corner_points=1, sway=0.006, relief=0.05,
               flat=True, caps=(False, False), grime=GROUND + 5.0)
    stair(a, s['wood'])
    shed(a, (45.5, -1.6), (73.5, 26.4), GROUND - 0.5, 30.5, 38.5, s['panel_wood'], 'koya', turned=True)
    norune_plot(a, s['step_stone'], s['tread_stone'], s['pole_wood'], s['panel_wood'], fence='saku')
    return a


if __name__ == '__main__':
    make(house, LEVELS, FRAMES)
