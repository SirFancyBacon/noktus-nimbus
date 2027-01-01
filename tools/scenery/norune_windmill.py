"""Norune's small windmill (the wind pump the town has three of), at the game's three distance levels: a timber trestle of
three stages narrowing upwards on four stone feet, a railed deck round the third, a tank and a planked gear house on its top,
the fan of eighteen rusted blades the game turns, and the ladder the game adds.

    blender --background --factory-startup --python tools/scenery/norune_windmill.py -- --library DIR [--level 0|1|2] ...
"""
import math
import os
import sys

import numpy as np
from mathutils import Matrix

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit  # noqa: E402
from scenery.joinery import planks  # noqa: E402
from scenery.norune import make, take_library  # noqa: E402
from scenery.roundhouse import ladder  # noqa: E402

# The windmill's three distance levels, nearest first: the game's model of each, the triangles each may have, and the size its
# own pictures are baked at.
LEVELS = (('scene.scn.offset_1940432', (1000, 3000), 2048), ('scene.scn.offset_2000112', (0, 1800), 1024), ('scene.scn.offset_2052192', (0, 1250), 512))
FRAMES = ('sita', 'maka__n', 'ue__n', 'hashigo__n', 'hane__n')
# Further off the game has the trestle as one frame, and names the others its own way at each level.
FURTHER_NAMES = ({}, {'sita': 'obj1', 'maka__n': 'obj1', 'ue__n': 'obj1', 'hashigo__n': 'hashigo', 'hane__n': 'hane', 'hanenuki__a7fn': 'nuki__a7f'},
                 {'sita': 'obj1__n', 'maka__n': 'obj1__n', 'ue__n': 'obj1__n', 'hanenuki__a7fn': 'nuki__a7fn'})

# Each stage of the trestle: its frame, its foot and head, its legs' outer corner from the middle at each, the legs' size, and
# the girt round its foot (its middle's height, its outer face from the middle).
STAGES = (('sita', 10.0, 61.0, 20.96, 15.96, 4.2, (12.4, 21.6)),
          ('maka__n', 61.0, 105.0, 16.2, 12.73, 3.3, (58.7, 17.3)),
          ('ue__n', 105.0, 149.0, 12.58, 9.95, 2.5, (105.1, 13.4)))
TIES = ((39.3, 18.2, 2.4), (85.85, 14.4, 2.0), (130.8, 11.1, 1.6))       # the iron ties between the faces' middles: height, reach, depth
DECK, DECK_OUT, DECK_IN = 110.5, 24.8, 12.4                               # the deck's top, its edge and the hole the trestle stands in
HUB_Z = 175.0
HUB_Y = (-22.18, -21.3, -21.3)                                            # the fan's middle, where the game's frame stands at each level
LADDER = Matrix.LocRotScale((23.083, 0.0, 9.757), None, (0.035, 0.015, 0.85))      # the game's ladder frame: a unit ladder stretched


def stands(level):
    return {'hane__n': (0.0, HUB_Y[level], HUB_Z), 'hashigo__n': LADDER}


def box(a, low, high, surface, frame, **more):
    """A box between two corners, as a beam along its height."""
    (x0, y0, z0), (x1, y1, z1) = low, high
    a.beam(((x0 + x1) / 2, (y0 + y1) / 2, z0), ((x0 + x1) / 2, (y0 + y1) / 2, z1), x1 - x0, y1 - y0, surface, frame, side=(1, 0, 0), sway=0.0, **more)


def trestle(a, wood, iron):
    square = dict(side=(1, 0, 0), flat=True, corner_points=1, sway=0.004, relief=0.05)
    for number, (frame, foot, head, out0, out1, size, (girt_z, girt_out)) in enumerate(STAGES):
        for sx, sy in ((1, 1), (-1, 1), (-1, -1), (1, -1)):
            c0, c1 = out0 - size / 2, out1 - size / 2
            a.beam((sx * c0, sy * c0, foot), (sx * c1, sy * c1, head), size, size, wood, frame, corner=0.3, caps=(False, False), grime=18.0, **square)
        # The girt round the stage's foot: two lengths the tower's whole breadth, two between them.
        thick = 3.4
        girt_frame = 'sita' if number < 2 else 'maka__n'               # the game has each joint's girt with the stage below it
        middle = girt_out - thick / 2
        for sign in (-1, 1):
            a.beam((-girt_out, sign * middle, girt_z), (girt_out, sign * middle, girt_z), thick, 5.0, wood, girt_frame, side=(0, 1, 0), flat=True, corner_points=1,
                   sway=0.004, relief=0.05, corner=0.3, dark=0.95)
            a.beam((sign * middle, -(girt_out - thick), girt_z), (sign * middle, girt_out - thick, girt_z), thick, 5.0, wood, girt_frame, side=(1, 0, 0), flat=True,
                   corner_points=1, sway=0.004, relief=0.05, corner=0.3, caps=(False, False), dark=0.95)
        # The crossed braces on each face, one a board's thickness behind the other.
        low, high = foot + 4.5, head - 3.5
        reach = lambda z: out0 + (out1 - out0) * (z - foot) / (head - foot)
        with a.near(2):                 # at every level: without them the trestle is another shape against the sky
            for k in range(4):
                normal = np.array([math.cos(math.radians(90 * k)), math.sin(math.radians(90 * k)), 0.0])
                along = np.array([-normal[1], normal[0], 0.0])
                for sign, back in ((1, 0.6), (-1, 1.7)):
                    ends = [normal * (reach(z) - back) + along * side * (reach(z) - size * 0.6) + (0, 0, z) for z, side in ((low, sign), (high, -sign))]
                    a.beam(ends[0], ends[1], 1.0, 1.7, wood, frame, side=tuple(normal), flat=True, corner_points=1, sway=0.004, relief=0.04, corner=0.12,
                           caps=(False, False), dark=0.9)
        # The iron ties from each face's middle to the next's.
        tie_z, tie_reach, tie_deep = TIES[number]
        with a.near(1):
            for k in range(4):
                ends = [np.array([tie_reach * math.cos(math.radians(90 * j)), tie_reach * math.sin(math.radians(90 * j)), tie_z]) for j in (k, k + 1)]
                a.beam(ends[0], ends[1], tie_deep, 0.8, iron, frame, side=(0, 0, 1), flat=True, corner_points=1, sway=0.0, relief=0.02, corner=0.1, dark=0.75)
    # The plate the head stands on.
    box(a, (-10.5, -10.5, 148.1), (10.5, 10.5, 151.1), wood, 'ue__n', flat=True, corner_points=1, relief=0.05, corner=0.3, dark=0.95)


def feet(a, stone):
    """The four stone feet, each a block narrowing to the leg it carries."""
    for sx, sy in ((1, 1), (-1, 1), (-1, -1), (1, -1)):
        ring = lambda half, z: [np.array([sx * 18.35 + dx * half, sy * 18.5 + dy * half, z]) for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        tip = [np.array([sx * 18.35, sy * 18.5, 10.1])] * 4
        with a.unique():
            a.loft([ring(6.0, -0.5), ring(4.85, 7.3), ring(3.2, 10.1), tip], stone, 'sita', relief=0.12, grime=6.0)


def deck(a, wood, dark_wood, iron):
    """The deck round the third stage: boards on a frame, a hatch left in them where the ladder comes up, and an iron rail."""
    z, board = DECK - 0.7, DECK_OUT / 6
    rows = (((-DECK_OUT, -DECK_OUT), 2 * DECK_OUT, 3), ((-DECK_OUT, DECK_IN), 2 * DECK_OUT, 3), ((-DECK_OUT + 0.06, -DECK_IN), DECK_OUT - DECK_IN - 0.06, 6),
            ((DECK_IN, -DECK_IN), DECK_OUT - DECK_IN - 0.06, 2), ((DECK_IN, DECK_IN - 2 * board), DECK_OUT - DECK_IN - 0.06, 2))
    # (the hatch lies between the last two; the short rows end a hair inside the long ones, so no two boards share a corner's edge)
    for (x, y), length, count in rows:
        planks(a, (x, y, z), (0, 1, 0), (1, 0, 0), length, count, board, 1.4, dark_wood, 'ue__n', caps=(True, True))
    for reach, deep in ((DECK_OUT - 1.0, 2.0), (DECK_IN + 1.0, 1.6)):         # the frame under the boards: round the edge and round the hole
        for sign in (-1, 1):
            a.beam((-reach - 1.0, sign * reach, z - 1.5), (reach + 1.0, sign * reach, z - 1.5), 2.0, deep, wood, 'ue__n', side=(0, 1, 0), flat=True, corner_points=1,
                   sway=0.0, relief=0.05, corner=0.2, dark=0.85)
            # The cross lengths end inside the long ones, a hair narrower so no two faces lie in one plane; the one at the
            # hatch stops either side of it, where the ladder comes up.
            hatch = sign > 0 and reach < DECK_OUT - 2.0
            for low, high in (((-reach + 0.5, -4.4), (4.4, reach - 0.5)) if hatch else ((-reach + 0.5, reach - 0.5),)):
                a.beam((sign * reach, low, z - 1.5), (sign * reach, high, z - 1.5), 1.94, deep - 0.06, wood, 'ue__n', side=(1, 0, 0), flat=True, corner_points=1,
                       sway=0.0, relief=0.05, corner=0.2, caps=(False, hatch), dark=0.85)
    # The rail: a bar round the edge, open at the ladder's side, on posts.
    rail, top = 23.9, 116.15
    bar = dict(surface=iron, frame='ue__n', flat=True, corner_points=1, sway=0.0, relief=0.02, corner=0.12)
    for sign in (-1, 1):                                             # the two long bars run past the corners, the others end in them
        a.beam((-rail - 0.4, sign * rail, top), (rail + 0.4, sign * rail, top), 0.8, 0.8, side=(0, 0, 1), **bar)
    for p, q in (((-rail, -rail + 0.2), (-rail, rail - 0.2)), ((rail, -rail + 0.2), (rail, -12.5)), ((rail, 12.6), (rail, rail - 0.2))):
        a.beam((*p, top), (*q, top), 0.76, 0.76, side=(0, 0, 1), **bar)
    posts = (((-rail, -rail), (rail, -rail), (rail, rail), (-rail, rail), (rail, -12.5), (rail, 12.6)),        # the corners' and the opening's, at every level
             ((-9.4, -rail), (9.4, -rail), (-9.1, rail), (9.7, rail), (-rail, 8.5), (-rail, -9.7)))
    for last, places in zip((2, 1), posts):
        with a.near(last):
            for x, y in places:
                a.beam((x, y, DECK - 0.2), (x, y, top), 0.7, 0.7, side=(1, 0, 0), caps=(False, False), **bar)


def head(a, tank_wood, iron):
    """The tank and the planked gear house over it, with the fan's shaft out of its front and the lug at its back."""
    with a.unique():
        ring = lambda half, z: [np.array([dx * half, dy * half, z]) for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        a.loft([[np.array([0.0, 0.0, 150.3])] * 4, ring(8.2, 150.3), ring(9.2, 163.8), [np.array([0.0, 0.0, 163.8])] * 4], tank_wood, 'ue__n', relief=0.1, dark=0.92)
        section = ((-9.8, 163.7), (9.8, 163.7), (8.2, 173.6), (3.7, 179.6), (-3.7, 179.6), (-8.2, 173.6))
        house = lambda y: [np.array([x, y, z]) for x, z in section]
        end = lambda y: [np.array([0.0, y, 171.0])] * 6
        a.loft([end(-11.2), house(-11.2), house(11.2), end(11.2)], tank_wood, 'ue__n', relief=0.1)
        a.beam((0, 10.2, HUB_Z), (0, 16.6, HUB_Z), 5.0, 5.0, tank_wood, 'ue__n', side=(1, 0, 0), flat=True, corner_points=1, sway=0.0, relief=0.05, corner=0.5,
               dark=0.85)
    a.beam((0, -10.4, HUB_Z), (0, HUB_Y[a.level] + 0.4, HUB_Z), 2.0, 2.0, iron, 'ue__n', side=(1, 0, 0), flat=True, corner_points=1, sway=0.0, relief=0.02,
           corner=0.3, caps=(False, False), dark=0.8)


def fan(a, sheet, iron, paint):
    """The fan the game turns, about its hub: eighteen pitched blades of rusted sheet from an inner rim out, a hoop behind
    them, and the four painted spokes and the hub the game drew on a card."""
    y, frame = HUB_Y[a.level], 'hane__n'
    centre = np.array([0.0, y, HUB_Z])
    axis = np.array([0.0, 1.0, 0.0])
    radial = lambda degrees: np.array([math.cos(math.radians(degrees)), 0.0, math.sin(math.radians(degrees))])
    with a.unique():
        for k in range(18):
            out, across = radial(20 * k), radial(20 * k + 90)

            def ring(reach, half, pitch, thick=0.14):
                middle = centre + out * reach
                return [middle - across * half + axis * (-pitch - thick), middle + across * half + axis * (pitch - thick),
                        middle + across * half + axis * (pitch + thick), middle - across * half + axis * (-pitch + thick)]

            tip = lambda reach: [centre + out * reach] * 4
            a.loft([tip(8.7), ring(8.7, 1.55, 0.65), ring(33.0, 3.9, 1.45), tip(33.0)], sheet, frame, relief=0.03, dark=0.9 + 0.1 * ((k * 7) % 5) / 4)
    for reach, deep, sides in ((9.0, 1.3, 16), (22.0, 0.9, 16)):                 # the inner rim, and the hoop on the blades' backs
        path = [centre + radial(360 * j / sides) * reach + axis * (0.0 if reach < 10 else 1.5) for j in range(sides)]
        with a.near(2 if reach < 10 else 1):
            a.band(path, 0.45, deep, (0, 1, 0), iron, frame, dark=0.8)
    with a.unique():                    # the red paint is the fan's own: far lighter than the town's iron
        for k in range(4):
            a.beam(centre + radial(90 * k) * 1.0, centre + radial(90 * k) * 9.0, 0.8, 0.8, paint, frame, side=(0, 1, 0), flat=True, corner_points=1, sway=0.0,
                   relief=0.02, corner=0.12, caps=(False, False))
    a.beam(centre - axis * 1.7, centre + axis * 1.4, 2.6, 2.6, iron, frame, side=(1, 0, 0), flat=True, corner_points=1, sway=0.0, relief=0.02, corner=0.3,
           dark=0.8)
    a.hide('hanenuki__a7fn', frame)


def windmill(level, s, window_lit, lamp_lit, library):
    a = kit.Asset('norune_windmill', seed=211, level=level, names=FURTHER_NAMES[level] or None)
    a.ground = 0.0
    s['mill_wood'] = kit.wood('mill_wood', mean_srgb=(98, 86, 66))       # the game's picture is greyer and darker, but it draws it lighter: matched in game
    s['deck_wood'] = kit.wood('deck_wood', mean_srgb=(83, 68, 55))
    s['tank_wood'] = kit.wood('tank_wood', mean_srgb=(80, 82, 70), contrast=1.5)
    s['sheet'] = kit.iron('sheet', paint_srgb=(74, 54, 50), rust_srgb=(66, 40, 34))
    s['spoke'] = kit.iron('spoke', paint_srgb=(120, 38, 16), rust_srgb=(70, 32, 18))
    sheet = take_library(a, s, library)
    for kind in ('mill_wood', 'deck_wood'):
        a.share(s[kind], 'norune_timber', sheet('norune_timber'), kit.mean_colour(s[kind]) / kit.picture_mean(sheet('norune_timber')['color']))
    feet(a, s['step_stone'])
    trestle(a, s['mill_wood'], s['forged'])
    deck(a, s['mill_wood'], s['deck_wood'], s['forged'])
    head(a, s['tank_wood'], s['forged'])
    fan(a, s['sheet'], s['forged'], s['spoke'])
    # The ladder the game adds, up the trestle's side through the deck's hatch.
    ladder(a, ((24.1, -2.4, 9.7), (24.1, 2.4, 9.7)), ((11.8, -2.4, 128.4), (11.8, 2.4, 128.4)), (27, 0.035, 0.965), s['mill_wood'], 'hashigo__n',
           rail=(0.9, 0.7), rung=(0.6, 0.6))
    return a


if __name__ == '__main__':
    make(windmill, LEVELS, FRAMES + ('hanenuki__a7fn',), stands=stands)
