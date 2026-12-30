"""Toan's house in Norune (the town's `gedit/e01/scene.scn.offset_5776`, its nearest level): a twelve-sided tower of rubble stone in
plaster under a thatched roof of two tiers, the lower flaring out into four lobes and rising to a gable over each upper window; a
brick chimney; a plank shed on brackets; an outside stair to the upper door; a double door at the ground; barrels, windows, a lamp;
and its plot: the grass mound it stands on, the stone steps up it, the pole fence round it and the open gate at the steps' head.

    blender --background --factory-startup --python tools/scenery/norune_toan_house.py -- [--level 0|1|2] [--size N] [--out DIR] [--masters DIR]
        [--blend FILE] [--shape FILE]

Role: a hero asset, 3,000 to 10,000 triangles. Its measurements are typed here from the game's house looked at beside it (the tower's
middle, its radius 40, the wall 10 to 82.5 up, the roof's top at 123, where each door, window and the stair stand). It names the
frames it remakes; the shrubs' cards (`kusa`) stay the game's own, and the mound's grass is the game's own picture on a new shape. Each window and the lamp
is one model for day and night: by night the game shows the frames `win2` and `light2`, which here are the same panes, lit.
"""
import contextlib
import json
import math
import os
import sys
import tempfile
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit  # noqa: E402
from scenery.fittings import wall_lamp  # noqa: E402
from scenery.groundworks import board_leaf, pole_fence, stone_steps  # noqa: E402
from scenery.joinery import double_door, house_door, planks  # noqa: E402
from scenery.stonework import WORN_RINGS, brick_cells, rubble_cells, stones, stop_at, wall_place  # noqa: E402

# The house's three distance levels, nearest first: the game's model of each, the triangles each may have (the nearest the hero
# role's; the next up to 40% of what the nearest has; the furthest up to a quarter of it), and the size its pictures are baked at.
LEVELS = (('scene.scn.offset_5776', (3000, 10000), 4096), ('scene.scn.offset_105488', (0, 2500), 2048), ('scene.scn.offset_180688', (0, 1580), 1024))
PLACE = 'gedit/e01'
# The game names some frames otherwise at its further levels (no codes for clipping or sides there), and has the stair in `step`.
FURTHER_NAMES = {'koya__NS': 'koya', 'taru__N': 'taru', 'step__S': 'step', 'kaidan': 'step', 'win1__N': 'win1', 'win2__CFN': 'win2__CF',
                 'light1__N': 'light1', 'light2__CFN': 'light2__CF'}
FRAMES = {'h01': (0, 0, 0), 'dodai': (0, 0, 0), 'entotu': (0, 0, 0), 'koya__NS': (0, 0, 0), 'taru__N': (0, 0, 0), 'step__S': (0, 0, 0), 'kaidan': (0, 0, 0),
          'win1__N': (0, 0, 0), 'win2__CFN': (0, 0, 0), 'light1__N': (0, 0, 0), 'light2__CFN': (0, 0, 0)}

CENTRE = np.array([-5.7, 12.0])     # the tower's middle on the ground, in Blender's axes (the game's z is -y here)
RADIUS = 40.0                       # to the wall's twelve corners
GROUND = 10.0                       # the mound's top, where the wall stands
FACE = RADIUS * math.cos(math.radians(15))   # from the middle to a wall face
# The doors, the game's: each leaf's face from the tower's middle, set back into the wall, and its outline.
UPPER_LEAF, UPPER_SILL, UPPER_CUT = 37.61, 43.0, (17.2, 3.3)      # the corners' start and the head's flat, on the trim's middle line
UPPER_GAP = 5.6                     # half the wall's opening for it, under the trim
GROUND_LEAF, GROUND_GAP = 33.91, 0.72   # the double door's leaves, and the opening's edge as a share of the faces beside its corner
GROUND_FLAT = 7.3                   # where its frame's cut corners reach the head


def at(angle, radius, z):
    """A point `radius` from the tower's middle at `angle` degrees (0 along +x, anticlockwise from above), `z` up."""
    a = math.radians(angle)
    return np.array([CENTRE[0] + radius * math.cos(a), CENTRE[1] + radius * math.sin(a), z])


def on_wall(x, y):
    """The wall face nearest a point of the plan: the face's outward direction, the direction along it, and how far along it from
    the face's middle the point lies."""
    angle = math.degrees(math.atan2(y - CENTRE[1], x - CENTRE[0]))
    face = math.radians(15 + 30 * round((angle - 15) / 30))
    out, along = np.array([math.cos(face), math.sin(face), 0.0]), np.array([-math.sin(face), math.cos(face), 0.0])
    return out, along, float((np.array([x, y]) - CENTRE) @ along[:2])


# The windows: where each is on the plan and how high its middle (the game's).
WINDOWS = ((19.7, 37.7, 72.4), (-31.35, 37.4, 72.4), (20.0, -13.4, 72.4), (-31.05, -13.7, 72.4), (3.9, -22.85, 55.25), (3.45, 46.95, 55.25),
           (-15.2, 46.85, 24.4), (29.15, 21.6, 24.4))
OPENING = (7.5, 10.4)               # a window's opening in the wall's face, across and up: the game's
RECESS = 2.8                        # how far in from the wall's face its glass stands


def tower(a, stone, rocks, library=None):
    """The wall: a low plinth, then twelve faces leaning in a little as they rise, with an opening left for each window and each
    door. The lean model is its plain faces; the source is its mortar (`stone`) with every stone modelled on it, of `rocks`. The ground door stands in a recess across the corner at 240 degrees, under the corner's own soffit; the upper door a
    little way into the face at 345. Returns each window's opening: its corners on the wall's face, from the lower left as seen
    from outside, anticlockwise."""
    chord = 2 * RADIUS * math.sin(math.radians(15))
    shares = {k: [] for k in range(12)}             # the points between a face's two corners, as shares of the way along it
    shares[7].append(1 - GROUND_GAP), shares[8].append(GROUND_GAP)
    _, _, door_s = on_wall(30.5, 1.8)
    upper = (0.5 + (door_s - UPPER_GAP) / chord, 0.5 + (door_s + UPPER_GAP) / chord)
    shares[11].extend(upper)
    placed = []
    for x, y, z in WINDOWS:
        out, _, s = on_wall(x, y)
        k = int(round((math.degrees(math.atan2(out[1], out[0])) - 15) / 30)) % 12
        lo, hi = 0.5 + (s - OPENING[0] / 2) / chord, 0.5 + (s + OPENING[0] / 2) / chord
        placed.append((k, lo, hi, z - OPENING[1] / 2, z + OPENING[1] / 2))
    recessed = a.level < 2                          # at the furthest level the windows lie on the wall, which is whole behind them
    if recessed:
        for k, lo, hi, *_ in placed:
            shares[k].extend([lo, hi])
    if library and a.level == 0:        # the wall's own stains lie in its vertices' colour: enough of them to carry it, seen close
        for k in range(12):
            shares[k].extend([0.25, 0.5, 0.75])
    shares = {k: sorted(set(v)) for k, v in shares.items()}
    first = {k: sum(1 + len(shares[j]) for j in range(k)) for k in range(12)}
    profile = ((GROUND - 0.4, 41.4), (13.6, 41.4), (14.4, 40.5), (38.0, 40.3), (41.5, 40.2), (82.5, 39.6))
    upper_top = UPPER_SILL + 22.5
    levels = sorted({z for z, _ in profile} | {z for *_, low, high in placed for z in (low, high) if recessed} | {UPPER_SILL, upper_top}
                    | ({18.0, 22.0, 26.0, 31.0} if library and a.level == 0 else set())   # rings for the damp's fall to lie on, seen close: its vertices carry it
                    | ({47.0, 52.5, 58.0, 63.5, 69.0, 74.5} if library and a.level == 0 else set()))

    def on_face(k, share, z):
        radius = float(np.interp(z, [p[0] for p in profile], [p[1] for p in profile]))
        start, end = at(30 * k, radius, z), at(30 * (k + 1), radius, z)
        return start + (end - start) * share

    def ring(z):
        return [on_face(k, share, z) for k in range(12) for share in [0.0] + shares[k]]

    rings = [ring(z) for z in levels]
    openings, panels = [], []
    for k, lo, hi, low, high in placed:
        if not recessed:
            openings.append([on_face(k, lo, low), on_face(k, hi, low), on_face(k, hi, high), on_face(k, lo, high)])
            continue
        i0, i1 = first[k] + 1 + shares[k].index(lo), first[k] + 1 + shares[k].index(hi)
        j0, j1 = levels.index(low), levels.index(high)
        panels.extend((j, i) for j in range(j0, j1) for i in range(i0, i1))
        openings.append([rings[j0][i0], rings[j0][i1], rings[j1][i1], rings[j1][i0]])
    # The doors' openings: the upper one's on its face, the ground one's either side of the corner from the ground to its soffit.
    i0, i1 = first[11] + 1 + shares[11].index(upper[0]), first[11] + 1 + shares[11].index(upper[1])
    panels.extend((j, i) for j in range(levels.index(UPPER_SILL), levels.index(upper_top)) for i in range(i0, i1))
    i0, i1 = first[7] + 1 + shares[7].index(1 - GROUND_GAP), first[8] + 1 + shares[8].index(GROUND_GAP)
    panels.extend((j, i) for j in range(0, levels.index(38.0)) for i in range(i0, i1))
    if library:
        # The wall's faces take the town's shared stone, four repeats round the tower: its plinth one course of the blocks, the
        # rest the rubble. The wall's own weather lies over them in its vertices' colour: the damp risen from the ground and
        # broad stains, as its own stones had, evened so that the wall keeps the stone's mean.
        turn_at = lambda point: 4 * (math.atan2(point[1] - CENTRE[1], point[0] - CENTRE[0]) % (2 * math.pi)) / (2 * math.pi)
        repeat = 2 * math.pi * FACE / 4
        stain = kit.waves(a.seed * 31 + 3)
        stained = lambda points: 0.33 * kit.smoothstep(0.35, 1.1, stain(points, 16.0))
        even = 1 / (1 - stained(np.random.default_rng(5).uniform(-200, 200, (4000, 3))).mean())

        def weather(point):
            wet = float(kit.smoothstep(20.0, 0.0, point[2] - a.ground))
            worn = even * (1 - float(stained(np.asarray(point)[None, :])[0])) if a.level == 0 else 1.0     # further off the stains are not seen: the plain wall's faces join
            return worn * (1 - wet * 0.42), worn * (1 - wet * 0.34), worn * (1 - wet * 0.40)
        pictures = lambda name: {kind: os.path.join(library, f'{name}_{kind}.png') for kind in ('color', 'normal', 'orm')}
        walling = lambda: a.shared('norune_rubble_a', pictures('norune_rubble_a'), lambda point: (turn_at(point), (point[2] - GROUND) / repeat), around=4, tint=weather)
        with a.shared('norune_blocks_a', pictures('norune_blocks_a'), lambda point: (turn_at(point), (point[2] - GROUND + 0.4) / 64.0), around=4, tint=weather):     # a course its own four units high
            a.loft(rings[:2], stone, 'h01', relief=0.05, grime=20.0, open=[(j, i) for j, i in panels if j == 0])
        with walling():
            a.loft(rings[1:], stone, 'h01', relief=0.05, grime=20.0, open=[(j - 1, i) for j, i in panels if j > 0])
    else:
        walling = contextlib.nullcontext
        a.loft(rings, stone, 'h01', relief=0.05, grime=20.0, open=panels)
    # The stones, each by itself: flat rubble in rough courses over the faces, stopping at every opening and at the lantern's plate,
    # and a course of larger blocks round the plinth.
    radius_at = lambda z: float(np.interp(z, [p[0] for p in profile], [p[1] for p in profile]))
    plan = lambda z: [at(30 * k, radius_at(z), z)[:2] for k in range(12)]
    foot = 14.4
    place, around = wall_place(plan, foot)
    side = around / 12
    holes = [((k + lo) * side - 0.15, (k + hi) * side + 0.15, low - foot - 0.15, high - foot + 0.15) for k, lo, hi, low, high in placed]
    # The doors' openings, each with its head's corners cut as its frame's are: the stones come down to the frame over them.
    flats = [11.5 + (door_s + sign * UPPER_CUT[1]) / chord for sign in (-1, 1)]
    low, cut, top = UPPER_SILL - foot - 0.6, UPPER_SILL + UPPER_CUT[0] - 0.25 - foot, upper_top - foot + 0.15
    holes.append([((11 + upper[0]) * side - 0.15, low), ((11 + upper[1]) * side + 0.15, low), ((11 + upper[1]) * side + 0.15, cut),
                  (flats[1] * side + 0.1, top), (flats[0] * side - 0.1, top), ((11 + upper[0]) * side - 0.15, cut)])
    edges, flats = ((8 - GROUND_GAP) * side - 0.15, (8 + GROUND_GAP) * side + 0.15), ((8 - GROUND_FLAT / 20.15) * side - 0.1, (8 + GROUND_FLAT / 20.15) * side + 0.1)
    cut, top = GROUND + 20.0 - foot, 38.0 - foot + 0.15
    holes.append([(edges[0], -1.0), (edges[1], -1.0), (edges[1], cut), (flats[1], top), (flats[0], top), (edges[0], cut)])
    _, _, lamp_s = on_wall(32.4, -6.6)
    holes.append(((11.5 + lamp_s / chord) * side - 1.25, (11.5 + lamp_s / chord) * side + 1.25, 53.8 - foot, 58.3 - foot))
    with a.own_source() if not library else contextlib.nullcontext():                # the stones are the wall's faces' alone: a frame's side beside them takes its own timber, not their ends
        if not library:
            stones(a, rubble_cells(around, 82.5 - foot, 4.6, 1.8, 0.1, 11, holes=holes, large=0.12), place, rocks, proud=(0.5, 1.05), seed=1, grime=20.0, light=0.15,
                   rings=WORN_RINGS, rough=2.0, weather=0.55, chips=(3, 7))
        place, around = wall_place(plan, GROUND - 0.4)
        blocks = brick_cells(around, 4.0, 6.5, 4.0, 0.25, 12)
        blocks = stop_at(blocks, [((8 - GROUND_GAP) * around / 12 - 0.3, (8 + GROUND_GAP) * around / 12 + 0.3, -1.0, 5.0)], 0.25, 2.0, around)
        if not library:
            stones(a, blocks, place, rocks, proud=(0.25, 0.5), seed=2, grime=20.0, cuts=(0.05, 0.12))

    def facing(corners, toward):
        normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
        return corners if normal @ np.asarray(toward, dtype=float) > 0 else corners[::-1]

    def corner_piece(k, edge, flat, low, high, toward, slack):
        """The wall left above a door's cut corner: from the opening's edge at `low` up to `high` and across to the head's flat."""
        a_, b_, c_ = on_face(k, edge, low), on_face(k, edge, high), on_face(k, flat, high)
        middle = (a_ + c_) / 2
        middle = middle + (middle - b_) / np.linalg.norm(middle - b_) * slack        # a hair under the frame, so the piece has four corners
        return facing([a_, middle, c_, b_], toward)

    pieces = []
    out11 = np.array([math.cos(math.radians(345)), math.sin(math.radians(345)), 0.0])
    for edge, sign in ((upper[0], -1), (upper[1], 1)):
        flat = 0.5 + (door_s + sign * UPPER_CUT[1]) / chord
        pieces.append(corner_piece(11, edge, flat, UPPER_SILL + UPPER_CUT[0] - 0.25, upper_top, out11, 0.25))
    for k, edge, flat in ((7, 1 - GROUND_GAP, 1 - GROUND_FLAT / 20.15), (8, GROUND_GAP, GROUND_FLAT / 20.15)):
        toward = np.array([math.cos(math.radians(30 * k + 15)), math.sin(math.radians(30 * k + 15)), 0.0])
        pieces.append(corner_piece(k, edge, flat, GROUND + 20.0, 38.0, toward, 0.5))
    with walling():
        a.patch(pieces, stone, 'h01')
    # The corner's soffit over the ground door, from the wall's faces back to the leaves.
    door_out = np.array([math.cos(math.radians(240)), math.sin(math.radians(240)), 0.0])
    door_along = np.array([-door_out[1], door_out[0], 0.0])

    def back(s):
        return np.array([CENTRE[0], CENTRE[1], 38.0]) + door_out * (GROUND_LEAF - 0.2) + door_along * s
    a.patch([facing([on_face(8, 0.0, 38.0), on_face(8, 0.4, 38.0), back(8.06), back(0.0)], (0, 0, -1)),
             facing([on_face(8, 0.0, 38.0), back(0.0), back(-8.06), on_face(7, 0.6, 38.0)], (0, 0, -1))], stone, 'h01', dark=0.6)
    return openings


def roof(a, thatch, dark_thatch):
    """The thatch. The lower tier's eave hangs low in four lobes and rises to a broad, flat-topped gable over each upper window,
    at the diagonals; the upper tier is a plain cone laid over it; a dark cap of bound straw closes the top."""
    fine = [360.0 * k / 96 for k in range(96)]
    # Further off the lean roof has only the angles its outline turns at: each gable's foot, shoulder and flat top either side of
    # its diagonal, and the middle of each straight run between two gables (without it the run would cut inside the wall's top).
    turns = sorted([d + off for d in (45, 135, 225, 315) for off in (-22.5, -14, -5, 5, 14, 22.5)] + [0.0, 90.0, 180.0, 270.0])

    def eave(angle):
        """The eave's edge at an angle, as the game's runs: (radius, height, how far into a gable from 0 to 1, how far onto the
        gable's ridge). Between the gables the edge is a straight run, low; over each upper window, at the diagonals, it climbs
        from 22.5 degrees out to a flat top 5 degrees either side, and stands out past the lobes there, not back from them."""
        off = 45 - abs((angle - 45) % 90 - 45)        # degrees from the nearest diagonal
        steps = ((0.0, 50.5, 82.9), (5.0, 50.5, 82.9), (14.0, 48.1, 72.5), (22.5, 49.5, 69.2))
        if off >= 22.5:
            radius, z = 49.5 * math.cos(math.radians(22.5)) / math.cos(math.radians(45 - off)), 69.2
        else:
            for (d0, r0, z0), (d1, r1, z1) in zip(steps, steps[1:]):
                if off <= d1:
                    share = (off - d0) / (d1 - d0)
                    radius, z = r0 + (r1 - r0) * share, z0 + (z1 - z0) * share
                    break
        return radius, z, (z - 69.2) / 13.7, min(1.0, max(0.0, (22.5 - off) / 11.5))

    def skirt(level, angles=fine):
        points = []
        for angle in angles:
            eave_r, eave_z, g, ridge = eave(angle)
            radius, z = {
                'under': (FACE + 0.8, min(eave_z + 4.6 + 2.0 * g, 82.0)),   # the underside, running in to the wall below its top
                'edge': (eave_r, eave_z),
                'brow': (eave_r - 0.6, eave_z + 4.6),
                'slope': (40.2, 85.4 + 8.2 * g),                       # a gable's ridge runs back nearly level into the cone
                'top': (31.0, 95.6 + 2.4 * ridge),
                'tuck': (26.5, 99.6 + 2.0 * ridge),                    # on up under the upper tier, so no sky shows between the two
            }[level]
            points.append(at(angle, radius, z))
        return points

    further = a.level > 0
    lean = lambda names: [skirt(name, turns) for name in names] if further else None
    a.loft([skirt('under'), skirt('edge')], dark_thatch, 'h01', relief=0.25, lean=lean(('under', 'edge')))
    a.loft([skirt(name) for name in ('edge', 'brow', 'slope', 'top', 'tuck')], thatch, 'h01', relief=0.3, lean=lean(('edge', 'brow', 'slope', 'top')))      # its tuck under the upper tier is the nearest level's alone
    round_ = lambda radius, z, n=32: [at(360.0 * k / n, radius, z) for k in range(n)]
    tier, cap = ((32.4, 93.6), (31.0, 96.4), (22.0, 107.6), (12.6, 116.8)), ((13.4, 116.2), (12.4, 119.2), (7.6, 121.9), (0.0, 123.0))
    sides, cap_sides = (None, 16, 11)[a.level], (None, 8, 6)[a.level]
    # A ring of few sides is drawn round its circle, not inside it, so its flats don't sink under what it sits on.
    wide = lambda r, z, n: round_(r / math.cos(math.pi / n), z, n)
    # The upper tier starts under the lower's top, with no lip: the game's roof has no step there.
    a.loft([round_(r, z) for r, z in tier], thatch, 'h01', relief=0.3, lean=[wide(r, z, sides) for r, z in tier] if further else None)
    a.loft([round_(r, z, 16) for r, z in cap], dark_thatch, 'h01', relief=0.3, lean=[wide(r, z, cap_sides) for r, z in cap] if further else None)


# The chimney's bricks, as the game paints them: old, a worn mix. Each a share of the bricks and what it does to the brick's colour.
BRICK_TONES = ((0.30, (1.18, 0.86, 0.78)), (0.22, (1.45, 1.40, 1.38)), (0.20, (0.42, 0.42, 0.44)), (0.28, (1.0, 1.0, 1.0)))


def chimney(a, brick, joint, soot):
    """A square brick stack set cornerwise, with a wider course round its top and a sooty mouth. The lean model is two plain
    blocks; the source is the mortar with every brick modelled on it, in running bond, about 1.2 to a course and 4 long."""
    x, y = 16.0, 7.4
    block = dict(surface=joint, frame='entotu', side=(1, 1, 0), corner_points=1, sway=0.0, relief=0.0, flat=True)
    for number, (low, high, wide, caps, corner) in enumerate(((90.0, 119.4, 12.4, (False, False), 0.25), (119.2, 125.9, 14.6, (True, True), 0.3))):
        a.beam((x, y, low), (x, y, high), wide, wide, caps=caps, corner=corner, high=False, **block)
        a.beam((x, y, low), (x, y, high), wide - 0.4, wide - 0.4, caps=caps, corner=0.0, low=False, **block)   # the mortar, a little inside the bricks' faces
        half = (wide - 0.4) / 2 * math.sqrt(2)
        place, around = wall_place(lambda z: [(x + half, y), (x, y + half), (x - half, y), (x, y - half)], low, blend=0.5)
        bricks = brick_cells(around, high - low, around / 12, 1.2, 0.16, 20 + number)
        stones(a, bricks, place, brick, proud=(0.14, 0.34), seed=3 + number, cuts=(0.05, 0.12), chips=(1, 4), tones=BRICK_TONES, light=0.09, warm=0.03)
    a.beam((x, y, 125.6), (x, y, 126.0), 9.6, 9.6, soot, 'entotu', side=(1, 1, 0), caps=(False, True), corner=0.0, corner_points=1, sway=0.0, relief=0.0, flat=True)


def window(a, opening, x, y, wood, stone, glass, lit, width=5.9, height=8.2):
    """A window set back in the wall, as the game's are: the opening's four sides of stone running in, narrowing a little, to a
    frame of four timbers with glazing bars (one upright, three across) and dark glass. `opening` is the tower's for it."""
    out, along, _ = on_wall(x, y)
    up = np.array([0.0, 0.0, 1.0])
    face = sum(opening) / 4.0
    flat_on_wall = a.level >= 2                   # the furthest level: no recess, the frame and bars baked onto a pane on the wall
    middle = face + out * 0.75 if flat_on_wall else face - out * (RECESS - 0.5)
    half, tall = width / 2 + 0.4, height / 2 + 0.4                # just inside the frame's outer edge, and just short of its back,
    back = face - out * (RECESS - 0.15)                           # so the stone ends in the timber and shares no edge with it
    inner = [back - along * half - up * tall, back + along * half - up * tall, back + along * half + up * tall, back - along * half + up * tall]
    (h0, h1, h2, h3), (i0, i1, i2, i3) = opening, inner
    if not flat_on_wall:
        a.patch([(h0, h1, i1, i0), (i1, h1, h2, i2), (h2, h3, i3, i2), (h0, i0, i3, h3)], stone, 'h01', dark=0.8)   # sill, right, head, left
    else:
        a._seed()                                 # the reveal's number, so that every later part is the same at each level
    # Past the nearest level the frame and bars are the bake's, on the pane, which reaches under the frame to carry them.
    wide, high_ = (width + 1.0, height + 1.0) if a.level else (width, height)
    bar = dict(low=a.level == 0, surface=wood, frame='h01', side=tuple(out), sway=0.0, relief=0.03, flat=True, corner_points=1, corner=0.1, dark=0.72)
    for sign in (-1, 1):
        a.beam(middle + along * sign * width / 2 - up * tall, middle + along * sign * width / 2 + up * tall, 1.0, 1.0, **bar)
        a.beam(middle + up * sign * height / 2 - along * (width / 2 - 0.4), middle + up * sign * height / 2 + along * (width / 2 - 0.4), 1.0, 1.0,
               caps=(False, False), **bar)
    thin = dict(bar, corner=0.05)
    a.beam(middle - up * (height / 2 - 0.4) + out * 0.1, middle + up * (height / 2 - 0.4) + out * 0.1, 0.7, 0.5, caps=(False, False), **thin)
    for share in (-0.25, 0.0, 0.25):                     # three bars across, as the game's windows have: eight panes
        level = middle + up * height * share + out * 0.1
        a.beam(level - along * (width / 2 - 0.4), level + along * (width / 2 - 0.4), 0.55, 0.5, caps=(False, False), **thin)
    # The pane, a little behind the bars: one flat face of glass, facing out.
    def pane(depth, wide, high_):
        at_ = middle - out * depth
        return [at_ - along * wide / 2 - up * high_ / 2, at_ + along * wide / 2 - up * high_ / 2, at_ + along * wide / 2 + up * high_ / 2,
                at_ - along * wide / 2 + up * high_ / 2]
    a.patch([tuple(pane(0.3, wide, high_))], glass, 'win1__N')
    # By night the glass alone, lit from inside: in front of the day's, on the frame the game shows then. At the nearest level
    # the frame stands before its outer half unit; past it the frame is the day pane's picture, so the lit glass is only what
    # shows within it, it stands well clear of the day's pane (which at a distance it would flicker against), and its picture
    # has the bars painted on it, as broad as the modelled ones.
    corners = pane(0.25, width, height) if a.level == 0 else pane(0.05, width - 1.0, height - 1.0)
    a.painted_face('win2__CFN', corners, [(0, 1), (1, 1), (1, 0), (0, 0)], 'window_lit', lit, lit=True)


def ground_door(a, wood, trim, forged):
    """Norune's double door in its recess across the tower's corner at 240 degrees, the leaves where the game has them, its
    head's corners cut under the corner's soffit."""
    out = np.array([math.cos(math.radians(240)), math.sin(math.radians(240)), 0.0])
    along = np.array([-out[1], out[0], 0.0])
    sill = np.array([CENTRE[0], CENTRE[1], GROUND]) + out * GROUND_LEAF          # the leaves' face at the ground
    double_door(a, sill, out, along, wood, trim, forged, 'h01', head=26.7, cut=(19.6, GROUND_FLAT))


def upper_door(a, wood, trim, forged, mount):
    """The door at the stair's head, on the face at 345 degrees: Norune's house door with its head's corners cut, set into the
    wall where the game has it. Returns where the stair's landing meets it."""
    out, along, s = on_wall(30.5, 1.8)
    sill = np.array([CENTRE[0], CENTRE[1], UPPER_SILL]) + out * UPPER_LEAF + along * s
    house_door(a, sill, out, along, wood, trim, forged, mount, 'h01', cut=UPPER_CUT, latch=9.5)
    return np.array([CENTRE[0], CENTRE[1], UPPER_SILL]) + out * (FACE + 0.5) + along * s, out, along


def stair(a, wood, door):
    """The outside stair, by the game's measures: a landing at the upper door, a deep board along each of its sides, two strings
    from those down to the ground with a closed flight of treads and risers between, two posts under the landing's head and two
    half way down, set in from the strings, and a handrail on slender posts each side."""
    middle, out, along = door
    up = np.array([0.0, 0.0, 1.0])
    reach, wide = (9.3, 46.9), 7.8                                # where a string starts and ends out from the wall, and how far to the side
    head, foot = middle + out * reach[0] - up * 1.4, middle + out * reach[1] - up * 32.4      # a string's middle line: its top a unit over the landing
    slope = (foot - head) / np.linalg.norm(foot - head)
    timber = dict(surface=wood, sway=0.008, relief=0.05, flat=True, corner_points=1, dark=0.92)
    planks(a, middle - along * 7.25 + out * 0.2 - up * 0.45, along, out, reach[0] + 0.4, 5, 2.9, 0.8, wood, 'kaidan', caps=(True, True))
    for sign in (-1, 1):
        edge = along * sign * wide
        a.beam(head + edge, foot + edge, 1.1, 3.7, frame='step__S', side=tuple(along), corner=0.15, grime=None, **timber)
        # The landing's side board, from the wall to the string's head, as deep as the string.
        a.beam(middle + edge - out * 0.4 - up * 1.25, middle + edge + out * (reach[0] + 0.05) - up * 1.25, 1.1, 4.5, frame='step__S', side=tuple(along),
               corner=0.15, grime=None, **timber)
        for far, top in ((7.05, -0.9), (26.6, -15.6)):            # the posts, under the landing's head and half way down
            post = middle + along * sign * 5.0 + out * far
            a.beam(post + up * top, np.array([post[0], post[1], GROUND - 2.6]), 2.1, 2.1, frame='step__S', side=tuple(out), corner=0.2,
                   caps=(False, False), grime=8.0 + GROUND, **timber)
        # The handrail, over the landing and down the flight, on its posts: each post with the last level that has it.
        rail = up * 9.2
        a.beam(middle + edge - out * 0.4 - up * 0.2 + rail, head + edge + rail + up * 0.6, 0.9, 0.9, frame='step__S', side=tuple(along), corner=0.1, **timber)
        a.beam(head + edge + rail + up * 0.6, foot + edge + rail - up * 0.2, 0.9, 0.9, frame='step__S', side=tuple(along), corner=0.1, **timber)
        for far, last in ((8.4, 2), (18.3, 1), (27.2, 2), (36.3, 1), (45.3, 2)):
            base = head + slope * ((far - reach[0]) / float(slope @ out)) + edge if far > reach[0] else middle + edge + out * far - up * 1.4
            with a.near(last):
                lift = 0.6 - 0.8 * (far - reach[0]) / (reach[1] - reach[0]) if far > reach[0] else 0.6      # the rail's middle over the string's line there
                a.beam(base + up * 1.6, base + rail + up * (lift - 0.3), 0.7, 0.7, frame='step__S', side=tuple(out), corner=0.08, caps=(False, False), **timber)
    # The flight, the game's: a first riser of 3 down from the landing, then twelve treads 2.5 apart and 3 deep, a riser at the back
    # of each under the edge of the one above, and a last riser from the lowest tread to the ground.
    going, rise = 3.0, 2.5
    with a.near(1):
        for k in range(13):
            nose = middle + out * (10.0 + going * k) + up * (-3.0 - rise * k)
            if k < 12:
                a.beam(nose + out * (going / 2) - up * 0.3 - along * 7.25, nose + out * (going / 2) - up * 0.3 + along * 7.25, going + 0.15, 0.6, wood, 'kaidan',
                       side=tuple(out), corner=0.1, corner_points=1, sway=0.006, relief=0.05, flat=True, dark=0.88 + 0.03 * (k % 3))
            tall = 3.0 if k == 0 else rise
            a.beam(nose - out * 0.2 + up * (tall / 2 - 0.3) - along * 7.25, nose - out * 0.2 + up * (tall / 2 - 0.3) + along * 7.25, 0.4, tall - 0.6, wood, 'kaidan',
                   side=tuple(out), corner=0.05, corner_points=1, sway=0.004, relief=0.04, flat=True, dark=0.8)
    if a.level >= 2:                    # the furthest level: one sloping board between the strings, the treads baked onto it
        a.beam(middle + out * 10.0 - up * 1.8, middle + out * 46.0 - up * 31.8, 14.4, 0.6, wood, 'kaidan', side=tuple(along), corner=0.0, corner_points=1,
               sway=0.0, relief=0.0, flat=True, high=False)


def shed(a, wood):
    """The plank shed hung on the tower's west side: a floor on two beams, each propped by a brace from the wall below; walls of
    upright boards; a roof of boards sloping away from the wall."""
    up = np.array([0.0, 0.0, 1.0])
    x_wall, x_out, y0, y1, floor = -44.6, -67.0, 0.2, 30.2, 43.0
    roof_at = lambda x: 71.6 + (x - (-37.0)) * (62.4 - 71.6) / (-71.3 - (-37.0))      # the roof boards' underside at an x
    frame = dict(surface=wood, frame='koya__NS', sway=0.006, relief=0.05, flat=True, corner_points=1, corner=0.2, dark=0.85)
    for y in (4.3, 26.1):
        a.beam((x_wall + 1.0, y, floor - 1.1), (x_out - 0.6, y, floor - 1.1), 2.0, 2.2, side=(0, 1, 0), caps=(False, True), **frame)
        a.beam((x_wall + 3.2, y, 24.4), (x_out + 3.6, y, floor - 1.6), 2.0, 2.0, side=(0, 1, 0), caps=(False, False), **frame)
    for x, y in ((x_out + 0.8, y0 + 0.8), (x_out + 0.8, y1 - 0.8)):
        a.beam((x, y, floor), (x, y, roof_at(x) - 0.2), 1.7, 1.7, side=(1, 0, 0), caps=(False, False), **frame)
    planks(a, (x_out, y0, floor - 0.3), (0, 1, 0), up, roof_at(x_out) - floor + 0.3, 10, 3.0, 0.8, wood, 'koya__NS', caps=(True, False))
    for y in (y0, y1):
        lengths = [roof_at(x_out + 3.2 * (k + 0.5)) - floor + 0.3 for k in range(7)]
        planks(a, (x_out, y, floor - 0.3), (1, 0, 0), up, 0.0, 7, 3.2, 0.8, wood, 'koya__NS', lengths=lengths, caps=(True, False))
    planks(a, (x_out - 0.4, y0, floor - 0.2), (0, 1, 0), (1, 0, 0), 23.0, 10, 3.0, 0.7, wood, 'koya__NS', caps=(True, False))
    run = np.array([-71.3 - (-37.0), 0.0, 62.4 - 71.6])
    planks(a, (-37.0, -2.3, 71.9), (0, 1, 0), run / np.linalg.norm(run), float(np.linalg.norm(run)), 11, 3.21, 0.8, wood, 'koya__NS',
           caps=(False, True))


def barrel(a, middle, radius, length, axis, wood, forged):
    """A barrel of staves, bulging at its middle, four iron hoops round it; `axis` the way it stands or lies."""
    axis = np.asarray(axis, dtype=float)
    side = np.array([1.0, 0.0, 0.0]) if abs(axis[0]) < 0.9 else np.array([0.0, 1.0, 0.0])
    b = np.cross(axis, side)
    b /= np.linalg.norm(b)
    c = np.cross(axis, b)
    middle = np.asarray(middle, dtype=float)

    def ring(share, scale, n=14):
        r = radius * scale
        return [middle + axis * (share - 0.5) * length + b * r * math.cos(2 * math.pi * k / n) + c * r * math.sin(2 * math.pi * k / n) for k in range(n)]

    bulge = lambda share: 0.82 + 0.18 * math.sin(math.pi * share) ** 0.8
    shares = (0.0, 0.14, 0.32, 0.5, 0.68, 0.86, 1.0)
    staves = lambda shares, n=14: ([ring(0.03, 0.0, n)] + [ring(0.03, bulge(0.0) * 0.9, n)] + [ring(s, bulge(s), n) for s in shares]
                                  + [ring(0.97, bulge(1.0) * 0.9, n), ring(0.97, 0.0, n)])
    a.loft(staves(shares), wood, 'taru__N', relief=0.06, dark=0.8, lean=staves((0.0, 0.5, 1.0), (None, 8, 5)[a.level]) if a.level else None)
    for share in (0.07, 0.3, 0.7, 0.93):
        hoop = [ring(share - 0.035, bulge(share - 0.035) + 0.035), ring(share + 0.035, bulge(share + 0.035) + 0.035)]
        seed = a._seed()
        detailed = kit.lofted(hoop, forged, seed, True, 0.0)
        a.high.append((detailed, forged, a._tone(detailed, seed, None, 0.9)))      # the hoops are the lean model's staves' normal map


def lamp(a, mount, patina, glass, lit):
    """Norune's wall lantern by the upper door, where the game has it."""
    out, along, s = on_wall(32.4, -6.6)
    wall = np.array([CENTRE[0], CENTRE[1], 55.0]) + out * (FACE + 0.15) + along * s     # on the wall's face, at the rod's height
    wall_lamp(a, wall, out, along, mount, patina, glass, lit)


def house(level, wood, door_wood, trim, stone, rocks, thatch, dark_thatch, brick, joint, soot, glass, forged, patina, lamp_glass, mount, step_stone, tread_stone, pole_wood,
          panel_wood, window_lit, lamp_lit, library=None):
    a = kit.Asset('norune_toan_house', seed=57, level=level, names=FURTHER_NAMES if level else None)
    if library:
        # The town's shared materials (--library): the wall's stone, and the timber, thatch and iron as their surfaces repeat.
        # One sheet of timber and one of thatch, the darker kinds toned from them; the doors keep to the house's own bake.
        a.shared_at = '../../shared/norune/'
        sheet = lambda name: {kind: os.path.join(library, f'{name}_{kind}.png') for kind in ('color', 'normal', 'orm')}
        for name, surfaces in (('norune_timber', (wood, pole_wood, panel_wood)), ('norune_thatch', (thatch, dark_thatch)), ('norune_iron', (forged,))):
            for surface in surfaces:
                a.share(surface, name, sheet(name), kit.mean_colour(surface) / kit.picture_mean(sheet(name)['color']))
        openings = tower(a, stone, rocks, library)
    else:
        with a.sheet('wall'):           # the tower's wall on a sheet of its own: seen close, it is the house's broadest surface
            openings = tower(a, stone, rocks)
    roof(a, thatch, dark_thatch)
    chimney(a, brick, joint, soot)
    for (x, y, _), opening in zip(WINDOWS, openings):
        window(a, opening, x, y, wood, stone, glass, window_lit)
    with a.unique():
        ground_door(a, door_wood, trim, forged)
        door = upper_door(a, door_wood, trim, forged, mount)
    stair(a, wood, door)
    shed(a, wood)
    with a.unique():                    # the barrels' hoops are in their own bake's normals
        barrel(a, (-69.0, 21.2, GROUND + 6.3), 6.5, 17.8, (0, 1, 0), wood, forged)
        barrel(a, (-55.7, 15.1, GROUND + 7.9), 6.6, 15.9, (0, 0, 1), wood, forged)
        barrel(a, (-54.9, 30.1, GROUND + 7.9), 6.6, 15.9, (0, 0, 1), wood, forged)
    lamp(a, mount, patina, lamp_glass, lamp_lit)
    plot(a, step_stone, tread_stone, pole_wood, panel_wood)
    return a


# The plot, as the game's stands. The mound's rim at the ground and at its top (10 up), anticlockwise from the steps' right.
MOUND_FOOT = ((50, -93), (96, -80), (123.5, -50), (133.3, 0), (127, 47), (98, 80), (50, 92), (0, 92), (-50, 92), (-101, 80), (-127, 46), (-133.3, 0),
              (-123.5, -46), (-99, -79), (-50, -93), (0, -93))
MOUND_TOP = ((43.7, -76), (84, -66.4), (110, -39), (118.6, 0), (113, 36.5), (85.3, 66.3), (43.7, 76), (0, 76), (-43.7, 76), (-88.6, 66.3), (-113, 35.2),
             (-118.6, 0), (-110, -35.6), (-86.7, -65), (-50, -76), (0, -76))
# The fence's posts (foot, head) and rails (end, end), a run each side of the gate and two behind the house.
FENCE_POSTS = (((-31.3, -60.0, 10), (-31.8, -59.8, 20)), ((-60.2, -55.1, 10), (-60.2, -55.1, 20)), ((-90.3, -45.9, 10), (-90.3, -45.9, 20)),
               ((-103.6, -24.4, 10), (-102.9, -24.4, 20)), ((31.4, -60.1, 10), (31.4, -60.1, 20)), ((58.1, -51.0, 10), (57.2, -50.5, 20)),
               ((86.8, -37.2, 10), (86.8, -37.2, 20)), ((31.3, 67.7, 10), (30.5, 67.6, 20)), ((-100.7, 32.2, 10), (-100.7, 30.2, 19.8)),
               ((-74.9, 54.3, 10), (-74.9, 54.3, 20)), ((-38.7, 68.9, 10), (-38.7, 67.0, 19.8)), ((-6.6, 69.6, 10), (-6.6, 69.6, 20)))
FENCE_RAILS = (((-62.9, -53.6, 13.0), (-28.6, -59.3, 12.0)), ((-61.9, -53.7, 18.2), (-30.4, -58.9, 18.0)), ((-93.2, -44.0, 14.5), (-58.3, -54.4, 16.1)),
               ((-90.1, -48.5, 12.4), (-105.6, -22.6, 12.4)), ((-90.3, -48.0, 16.3), (-105.9, -21.5, 19.1)), ((30.5, -61.5, 15.3), (63.5, -49.4, 15.2)),
               ((56.1, -52.8, 11.4), (91.4, -36.1, 15.3)), ((42.4, 68.2, 13.3), (-13.6, 71.1, 14.8)), ((38.4, 68.3, 18.3), (-11.8, 70.9, 17.7)),
               ((-3.6, 70.9, 11.4), (-44.2, 69.0, 16.4)), ((-35.7, 67.4, 17.9), (-76.5, 52.5, 14.7)), ((-72.3, 55.0, 17.7), (-102.4, 27.6, 17.2)),
               ((-71.4, 55.7, 11.8), (-103.7, 27.8, 13.1)))


def plot(a, step_stone, tread_stone, pole_wood, panel_wood):
    """The mound with the game's grass on it, the stone steps up its front, the pole fence, and the gate: a post each side of
    the steps' head, a short panel from it to the fence, its leaf swung open inwards."""
    # The mound: a flat top and a sloping rim, the game's grass picture laid over it from above, mirrored about the middle as the game lays it.
    lay = lambda x, y: (1.0 - abs(x) / 133.3, (y + 93.0) / 185.0)
    count = len(MOUND_TOP)
    for k in range(count):
        t0, t1, f0, f1 = MOUND_TOP[k], MOUND_TOP[(k + 1) % count], MOUND_FOOT[k], MOUND_FOOT[(k + 1) % count]
        a.game_face('dodai', [(0.0, 0.0, GROUND), (*t0, GROUND), (*t1, GROUND)], [lay(0, 0), lay(*t0), lay(*t1)], 'e01t03')        # the top flat, the rim rounded
        a.game_face('dodai', [(*f0, 0.0), (*f1, 0.0), (*t1, GROUND), (*t0, GROUND)], [lay(*f0), lay(*f1), lay(*t1), lay(*t0)], 'e01t03', smooth=True)
    # The steps: four treads 50 across to 10.5 up, the first riser 95.5 before the middle.
    stone_steps(a, (0.0, -95.5, 0.0), (0.0, 1.0, 0.0), 50.0, 4, 10.5 / 4, 4.5, tread_stone, 'dodai', landing=6.4, cheek_stone=step_stone)
    with a.near(1):                  # the furthest level keeps the mound, the steps and the gate's boards
        pole_fence(a, [((x0, y0, GROUND), head) for (x0, y0, _), head in FENCE_POSTS], FENCE_RAILS, 1.8, pole_wood, 'dodai', grime=GROUND + 5.0)
    for sign, post, fence_post, leaf_end in ((-1, (-21.1, -61.4), (-31.4, -60.0), (-34.7, -47.3)), (1, (21.2, -61.2), (31.4, -60.1), (38.7, -52.5))):
        foot = np.array([post[0], post[1], GROUND])
        a.beam(foot - (0, 0, 0.5), foot + (0, 0, 12.0), 2.2, 2.2, panel_wood, 'dodai', side=(1, 0, 0), corner=0.2, corner_points=1, sway=0.006, relief=0.05,
               flat=True, caps=(False, True), grime=GROUND + 5.0)
        outwards = (0.0, -1.0, 0.0)
        board_leaf(a, foot + (sign * 1.2, 0.2, 0), (fence_post[0] - sign * 1.0, fence_post[1], GROUND), 8.0, panel_wood, 'dodai', outwards, boards=4,
                   tops=(8.0, 5.0), grime=GROUND + 5.0)
        board_leaf(a, foot + (sign * 0.3, 1.3, 0), (leaf_end[0], leaf_end[1], GROUND), 10.0, panel_wood, 'dodai', outwards, boards=8, stile=1.0,
                   grime=GROUND + 5.0)


def lit_picture(folder, name, middle_srgb, rim_srgb, size=128, bars=None):
    """A lit pane's glow: warm and brightest at its middle, deeper towards its edges, uneven as lamplight through old glass is.
    `bars` (the upright's and the cross bars' widths as shares of the pane) paints the window's glazing bars dark against it:
    one upright and three across, where the modelled ones stand."""
    os.makedirs(folder, exist_ok=True)
    ys, xs = np.mgrid[0:size, 0:size] / (size - 1.0)
    away = np.clip(np.hypot(xs - 0.5, (ys - 0.55) * 0.9) / 0.6, 0.0, 1.0) ** 1.5
    uneven = 0.94 + 0.06 * np.sin(xs * 23.0 + np.sin(ys * 17.0) * 2.0)
    glow = (np.array(middle_srgb) * (1 - away[..., None]) + np.array(rim_srgb) * away[..., None]) / 255.0 * uneven[..., None]
    if bars:
        upright, across = bars
        barred = (np.abs(xs - 0.5) < upright / 2) | np.any([np.abs(ys - share) < across / 2 for share in (0.25, 0.5, 0.75)], axis=0)
        glow = np.where(barred[..., None], np.array([44, 30, 18]) / 255.0, glow)
    return {'color': kit.save_picture(glow, os.path.join(folder, f'norune_toan_house_{name}.png'), True)}


def main():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    option = lambda name, default: args[args.index(name) + 1] if name in args else default
    level = int(option('--level', '0'))
    name, budget, size = LEVELS[level]
    size = int(option('--size', str(size)))
    repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    out = option('--out', os.path.join(repo, 'port', 'datapacks', 'high_detail_meshes'))
    masters = option('--masters', None) or tempfile.mkdtemp(prefix='norune_toan_house_')
    kit.reset()
    # Each material's mean colour is the game's of that material on this house, by eye from it lit flat.
    wood = kit.wood(mean_srgb=(92, 80, 62))
    door_wood = kit.wood('door_wood', mean_srgb=(88, 70, 52))            # the doors' boards: darker and browner, the game's
    trim = kit.wood('trim', mean_srgb=(99, 92, 82), contrast=1.4)         # the doors' trim: greyer, weathered, the game's
    # The wall: its mortar, and two rocks for its stones' faces so that neighbours are not all of one rock. With the joints'
    # dark between them the wall's mean comes to the game's, (188, 164, 130).
    stone = kit.photo('mortar', 'rock_face_03', (158, 134, 102), tile=9.0, contrast=0.5, roughness=(0.9, 1.0))
    rocks = [kit.photo('rock', 'rock_face_03', (224, 198, 159), tile=14.0, contrast=0.7, roughness=(0.85, 1.0)),
             kit.photo('rock_dry', 'rock_boulder_dry', (224, 198, 159), tile=11.0, contrast=0.7, roughness=(0.85, 1.0))]
    thatch = kit.photo('thatch', 'reed_roof_04', (175, 147, 92), tile=18.0, contrast=1.2, roughness=(0.85, 1.0))
    dark_thatch = kit.photo('dark_thatch', 'reed_roof_04', (66, 46, 32), tile=12.0, contrast=1.1, roughness=(0.85, 1.0))
    # The chimney: its bricks' fired clay (each brick toned by itself, BRICK_TONES) and their dark joints.
    brick = kit.photo('brick', 'rock_face_03', (98, 80, 75), tile=10.0, contrast=0.8, roughness=(0.8, 1.0))
    joint = kit.photo('joint', 'rock_face_03', (58, 51, 47), tile=7.0, contrast=0.5, roughness=(0.9, 1.0))
    soot = kit.plain('soot', (12, 11, 10), 0.95)
    glass = kit.plain('glass', (30, 36, 40), 0.18)
    forged = kit.iron('forged', paint_srgb=(60, 58, 56), rust_srgb=(78, 46, 28), bare=True)
    patina = kit.iron('patina', paint_srgb=(60, 76, 68), rust_srgb=(34, 42, 36))      # the lantern's green-grey metal
    lamp_glass = kit.plain('lamp_glass', (140, 165, 205), 0.15)                       # its pale glass, by day
    mount = kit.iron('mount', paint_srgb=(128, 118, 112), rust_srgb=(112, 84, 68))    # its plate and rod: pale weathered iron, the game's
    # The plot's: the steps' mossy stone, the fence's brown poles and the gate's grey boards, each the game's mean.
    step_stone = kit.photo('step_stone', 'mossy_rock', (101, 94, 72), tile=33.0, contrast=0.8, roughness=(0.8, 1.0))
    # The treads' stone is paler and evener than the cheeks': each tread lies in the next one's shade, and in game comes out as the cheeks do.
    tread_stone = kit.photo('tread_stone', 'mossy_rock', (138, 129, 100), tile=33.0, contrast=0.3, roughness=(0.8, 1.0))
    pole_wood = kit.wood('pole_wood', mean_srgb=(93, 71, 50))
    panel_wood = kit.wood('panel_wood', mean_srgb=(80, 70, 59))
    surfaces = [wood, door_wood, trim, stone, *rocks, thatch, dark_thatch, brick, joint, soot, glass, forged, patina, lamp_glass, mount, step_stone, tread_stone, pole_wood, panel_wood]
    started = time.time()
    asset = house(level, wood, door_wood, trim, stone, rocks, thatch, dark_thatch, brick, joint, soot, glass, forged, patina, lamp_glass, mount, step_stone, tread_stone, pole_wood,
                  panel_wood, lit_picture(masters, 'window_lit', (255, 206, 112), (214, 132, 48), bars=(0.5 / 4.9, 0.5 / 7.2) if level else None), lit_picture(masters, 'lamp_lit', (255, 236, 176), (240, 176, 84)),
                  library=option('--library', None))
    print(f'described in {time.time() - started:.0f} s', flush=True)
    if option('--markers', None):       # a file baked before its markers were described is given them, with no bake
        with open(option('--markers', None)) as file:
            gltf = json.load(file)
        if any(node.get('name', '').split('.')[0] in {name.split('.')[0] for name, _, _ in asset.markers} for node in gltf['nodes']):
            sys.exit('the file has its markers already')
        kit.add_markers(gltf, asset.markers)
        with open(option('--markers', None), 'w') as file:
            json.dump(gltf, file, indent=1)
        print('\n'.join(f'marker {name} under {frame} at {place}' for name, place, frame in asset.markers))
        return
    high, low, frames = kit.build(asset)
    print(f'built by {time.time() - started:.0f} s', flush=True)
    kit.tidy(low, merge_flat=level > 0)
    print('lean model:', sum(len(p.vertices) - 2 for p in low.data.polygons), 'triangles', flush=True)
    if option('--shape', None):         # the shape alone, to look at before an hour's bake
        for image in kit.bpy.data.images:           # the surfaces' pictures go with the file, so the source can be looked at in colour
            if image.has_data and not image.packed_file:
                image.pack()
        kit.bpy.ops.wm.save_as_mainfile(filepath=option('--shape', None))
        return
    print('\n'.join(kit.unwrap(low, margin=0.002)), flush=True)
    print(f'unwrapped by {time.time() - started:.0f} s', flush=True)
    # A further level's coarse roof lies up to a couple of units inside the source's, so its rays start further off: one that
    # started under the thatch would bring back the dark beneath it.
    cage, reach = ((1.6, 3.2), (2.0, 4.0), (2.8, 5.6))[level]
    material, paths = kit.bake(asset, high, low, surfaces, size, masters, samples=6, occlusion_samples=64, cage=cage, reach=reach)
    for _, its_material, its_paths in asset.baked:
        kit.finish_material(its_material, its_paths)
    if option('--blend', None):
        kit.bpy.ops.wm.save_as_mainfile(filepath=option('--blend', None))
    for obj in high:
        kit.bpy.data.objects.remove(obj)
    places = {asset.names.get(frame, frame): place for frame, place in FRAMES.items()}
    objects = kit.split_frames(low, frames, places)
    report, failures = kit.check(objects, budget)
    print('\n'.join('QA ' + line for line in report))
    if failures:
        print('QA FAILED, nothing written:', ', '.join(failures))
        sys.exit(1)
    kit.write(objects, os.path.join(out, PLACE, name + '.gltf'), asset, paths)


main()
