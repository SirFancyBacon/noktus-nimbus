"""Norune's round huts, which most of its houses are made of: a twelve-sided wall of the town's shared rubble on a course of its
blocks, with openings left for windows and a door, under a thatched cone on an eight-sided eave that rises to a flat-topped gable
over each upper window, closed by a dark cap of bound straw. A house's script gives each hut's measures, the game's."""
import math
import os

import numpy as np

from . import kit
from .joinery import recessed_window
from .stonework import brick_cells, stones, wall_place

UP = np.array([0.0, 0.0, 1.0])
DOOR_GAP, DOOR_TALL = 5.6, 22.5           # half the wall's opening for a house door under its trim, and the opening's height


class Hut:
    """A hut's plan: its middle, the radius to its wall's twelve corners, the angle of the first of them (degrees, 0 along +x,
    anticlockwise from above), the height it stands at and its wall's top."""

    def __init__(self, centre, radius, turn, foot, top):
        self.centre, self.radius, self.turn, self.foot, self.top = np.asarray(centre, dtype=float), radius, turn, foot, top
        self.face = radius * math.cos(math.radians(15))          # from the middle to a wall face
        self.chord = 2 * radius * math.sin(math.radians(15))

    def at(self, angle, radius, z):
        a = math.radians(angle)
        return np.array([self.centre[0] + radius * math.cos(a), self.centre[1] + radius * math.sin(a), z])

    sides = 12

    def corner(self, k, proud, z):
        """The wall's corner `k` at height z, the wall standing `proud` of its own line."""
        return self.at(self.turn + 30 * k, self.radius + proud, z)

    def length(self, k):
        return self.chord

    @property
    def around(self):
        return 2 * math.pi * self.face

    def round(self, point):
        """How far round the wall a point lies, from 0 at the first corner to 1."""
        return ((math.atan2(point[1] - self.centre[1], point[0] - self.centre[0]) - math.radians(self.turn)) % (2 * math.pi)) / (2 * math.pi)

    def side(self, x, y):
        """The wall face nearest a point of the plan: which face, the way it faces, the direction along it (to the right of
        someone facing it) and how far along it from its middle the point lies."""
        angle = math.degrees(math.atan2(y - self.centre[1], x - self.centre[0]))
        k = int(round((angle - self.turn - 15) / 30)) % 12
        face = math.radians(self.turn + 15 + 30 * k)
        out, along = np.array([math.cos(face), math.sin(face), 0.0]), np.array([-math.sin(face), math.cos(face), 0.0])
        return k, out, along, float((np.array([x, y]) - self.centre) @ along[:2])


class Box:
    """A cottage's plan: a rectangle from (x0, y0) to (x1, y1), the height it stands at and its wall's top. Its corners go
    anticlockwise from (x1, y0): its sides face +x, +y, -x, -y in turn."""
    sides = 4

    def __init__(self, low, high, foot, top):
        self.low, self.high, self.foot, self.top = np.asarray(low, dtype=float), np.asarray(high, dtype=float), foot, top
        self.centre = (self.low + self.high) / 2
        self.radius = float(np.linalg.norm(self.high - self.low))

    def corner(self, k, proud, z):
        (x0, y0), (x1, y1) = self.low - proud, self.high + proud
        return np.array([*((x1, y0), (x1, y1), (x0, y1), (x0, y0))[k % 4], z])

    def length(self, k):
        return float((self.high - self.low)[(k + 1) % 2])

    @property
    def around(self):
        return 2 * float(sum(self.high - self.low))

    def face_of(self, k):
        out = np.array(((1, 0, 0), (0, 1, 0), (-1, 0, 0), (0, -1, 0))[k % 4], dtype=float)
        return out, np.array([-out[1], out[0], 0.0])

    def side(self, x, y):
        reach = (self.high[0] - x, self.high[1] - y, x - self.low[0], y - self.low[1])
        k = int(np.argmin(np.abs(reach)))
        out, along = self.face_of(k)
        return k, out, along, float((np.array([x, y]) - self.centre) @ along[:2])

    def round(self, point):
        k, _, along, s = self.side(point[0], point[1])
        before = sum(self.length(j) for j in range(k))
        return (before + min(max(s + self.length(k) / 2, 0.0), self.length(k))) / self.around


def wall(a, hut, stone, frame, library, rubble='norune_rubble_a', windows=(), door=None, grid=3, slide=0.0, gaps=()):
    """A hut's wall on the town's shared stone (`library`, the folder of its pictures): a course of the blocks round its foot, the
    rest `rubble`, as many whole repeats round as come nearest the sheet's own size, `slide` of a repeat round from the first
    corner. Its own weather lies in its vertices' colour: the damp risen from the ground and, at the nearest level, broad
    stains (`grid` vertices more along each face to carry them). `windows` are each (x, y, middle height, width, height) of an
    opening; `door` is (x, y, sill, cut) of a house door's, `cut` its head's cut corners as `joinery.house_door` takes them;
    `gaps` are other plain openings, each (x, y, its foot, its head, its width): a second door's, a double door's.
    Returns each window's opening (its corners on the wall's face from the lower left as seen from outside, anticlockwise) with
    the way its face looks and the direction along it."""
    shares = {k: [] for k in range(hut.sides)}
    placed = []
    for x, y, z, width, height in windows:
        k, _, _, s = hut.side(x, y)
        lo, hi = 0.5 + (s - width / 2) / hut.length(k), 0.5 + (s + width / 2) / hut.length(k)
        placed.append((k, lo, hi, z - height / 2, z + height / 2))
        shares[k].extend([lo, hi])
    holes = []
    for x, y, low, high, width in gaps:
        k, _, _, s = hut.side(x, y)
        lo, hi = 0.5 + (s - width / 2) / hut.length(k), 0.5 + (s + width / 2) / hut.length(k)
        holes.append((k, lo, hi, max(low, hut.foot - 0.4), high))
        shares[k].extend([lo, hi])
    levels = {z for *_, low, high in placed + holes for z in (low, high)}
    if door:
        x, y, sill, cut = door
        door_k, door_out, _, door_s = hut.side(x, y)
        gap = (0.5 + (door_s - DOOR_GAP) / hut.length(door_k), 0.5 + (door_s + DOOR_GAP) / hut.length(door_k))
        shares[door_k].extend(gap)
        levels |= {sill + DOOR_TALL} | ({sill} if sill > hut.foot + 0.5 else set())     # a door at the ground opens the wall from its foot
    if a.level == 0:
        for k in range(hut.sides):
            more = max(1, round(grid * hut.length(k) / 18.0)) if hut.sides == 4 else grid       # a long straight side takes its share
            # None beside an opening's edge: a sliver of a panel would be left between the two.
            shares[k].extend(share for share in ((i + 1) / (more + 1) for i in range(more)) if all(abs(share - other) * hut.length(k) > 0.8 for other in shares[k]))
    shares = {k: sorted(set(round(v, 6) for v in values)) for k, values in shares.items()}
    index = lambda k, share: 1 + shares[k].index(round(share, 6))
    first = {k: sum(1 + len(shares[j]) for j in range(k)) for k in range(hut.sides)}
    # The wall's outline: a plinth a little proud, then the faces leaning in a hair as they rise.
    lean_in = 0.9 * (hut.top - hut.foot) / 72.0
    profile = ((hut.foot - 0.4, 1.4), (hut.foot + 3.6, 1.4), (hut.foot + 4.4, 0.5), (hut.top, 0.5 - lean_in))      # how proud of its own line, by height
    levels |= {z for z, _ in profile}
    if a.level == 0:                    # rings for the damp's fall and the stains to lie on, seen close
        more = [hut.foot + 8.0, hut.foot + 12.0, hut.foot + 16.0, hut.foot + 21.0] + list(np.arange(hut.foot + 26.5, hut.top - 3.0, 5.5))
        levels |= {z for z in more if all(abs(z - other) > 0.8 for other in levels)}      # none beside an opening's sill or head
    levels = sorted({round(float(z), 3) for z in levels if hut.foot - 0.4 <= z <= hut.top})
    rank = lambda z: min(range(len(levels)), key=lambda j: abs(levels[j] - z))

    def on_face(k, share, z):
        proud = float(np.interp(z, [p[0] for p in profile], [p[1] for p in profile]))
        start, end = hut.corner(k, proud, z), hut.corner(k + 1, proud, z)
        if share == 0.0:
            return start
        # A share is of the wall's own line, so an opening stands where it was asked however proud the wall is there.
        point = hut.corner(k, 0.0, z) + (hut.corner(k + 1, 0.0, z) - hut.corner(k, 0.0, z)) * share
        return start + (end - start) * float((point - start) @ (end - start) / ((end - start) @ (end - start)))

    rings = [[on_face(k, share, z) for k in range(hut.sides) for share in [0.0] + shares[k]] for z in levels]
    openings, panels = [], []
    for (x, y, *_), (k, lo, hi, low, high) in zip(windows, placed):
        i0, i1, j0, j1 = first[k] + index(k, lo), first[k] + index(k, hi), rank(low), rank(high)
        if a.level < 2:                 # at the furthest level a window lies on the wall, which is whole behind it
            panels.extend((j, i) for j in range(j0, j1) for i in range(i0, i1))
        _, out, along, _ = hut.side(x, y)
        openings.append(([rings[j0][i0], rings[j0][i1], rings[j1][i1], rings[j1][i0]], out, along))
    jambs = []                          # the edges of openings that reach the ground, where the plinth is cut through
    for k, lo, hi, low, high in holes:
        if low <= hut.foot + 0.5:
            jambs.extend(((k, lo, 1), (k, hi, -1)))
        panels.extend((j, i) for j in range(rank(low), rank(high)) for i in range(first[k] + index(k, lo), first[k] + index(k, hi)))
    if door:
        i0, i1 = first[door_k] + index(door_k, gap[0]), first[door_k] + index(door_k, gap[1])
        panels.extend((j, i) for j in range(rank(sill) if sill > hut.foot + 0.5 else 0, rank(sill + DOOR_TALL)) for i in range(i0, i1))
        if sill <= hut.foot + 0.5:
            jambs.extend(((door_k, gap[0], 1), (door_k, gap[1], -1)))
    plinth = rank(hut.foot + 3.6)       # the blocks' course ends there
    repeats = max(1, round(hut.around / 64.0))
    repeat = hut.around / repeats
    turn_at = lambda point: repeats * hut.round(point) + slide
    stain = kit.waves(a.seed * 31 + 3 + int(hut.radius * 10))
    stained = lambda points: 0.33 * kit.smoothstep(0.35, 1.1, stain(points, 16.0))
    even = 1 / (1 - stained(np.random.default_rng(5).uniform(-200, 200, (4000, 3))).mean())

    def weather(point):
        wet = float(kit.smoothstep(20.0, 0.0, point[2] - a.ground))
        worn = even * (1 - float(stained(np.asarray(point)[None, :])[0])) if a.level == 0 else 1.0     # further off the stains are not seen
        return worn * (1 - wet * 0.42), worn * (1 - wet * 0.34), worn * (1 - wet * 0.40)

    pictures = lambda name: {kind: os.path.join(library, f'{name}_{kind}.png') for kind in ('color', 'normal', 'orm')}
    walling = lambda: a.shared(rubble, pictures(rubble), lambda point: (turn_at(point), (point[2] - hut.foot) / repeat), around=repeats, tint=weather)
    with a.shared('norune_blocks_a', pictures('norune_blocks_a'), lambda point: (turn_at(point), (point[2] - hut.foot + 0.4) / 64.0), around=repeats, tint=weather):
        a.loft(rings[:plinth + 1], stone, frame, relief=0.05, grime=20.0, open=[(j, i) for j, i in panels if j < plinth])
        if jambs:
            # The plinth stands out past a door's frame: its cut end at each such opening, back to the wall's own line.
            cheeks = []
            for k, share, sign in jambs:
                along = hut.corner(k + 1, 0.0, hut.foot) - hut.corner(k, 0.0, hut.foot)     # the way the shares run
                for low, high in ((hut.foot - 0.4, hut.foot + 3.6), (hut.foot + 3.6, hut.foot + 4.4)):
                    inner = lambda z: hut.corner(k, 0.0, z) + (hut.corner(k + 1, 0.0, z) - hut.corner(k, 0.0, z)) * share
                    corners = [on_face(k, share, low), inner(low), inner(high), on_face(k, share, high)]
                    normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
                    cheeks.append(corners if normal @ along * sign > 0 else corners[::-1])
            a.patch(cheeks, stone, frame)
    with walling():
        a.loft(rings[plinth:], stone, frame, relief=0.05, grime=20.0, open=[(j - plinth, i) for j, i in panels if j >= plinth])
        if door and cut:
            # The wall left above each of the door's cut corners: from the opening's edge up to its head and across to the head's flat.
            pieces = []
            for edge, sign in ((gap[0], -1), (gap[1], 1)):
                flat, low, high = 0.5 + (door_s + sign * cut[1]) / hut.length(door_k), sill + cut[0] - 0.25, sill + DOOR_TALL
                a_, b_, c_ = on_face(door_k, edge, low), on_face(door_k, edge, high), on_face(door_k, flat, high)
                middle = (a_ + c_) / 2
                middle = middle + (middle - b_) / np.linalg.norm(middle - b_) * 0.25        # a hair under the frame, so the piece has four corners
                corners = [a_, middle, c_, b_]
                normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
                pieces.append(corners if normal @ door_out > 0 else corners[::-1])
            a.patch(pieces, stone, frame)
    return openings


def hut_windows(a, openings, sizes, wood, stone, glass, lit, frame, day, night):
    """A window in each of a wall's openings (`joinery.recessed_window`), each of `sizes`' (width, height) for its frame."""
    for (opening, out, along), (width, height) in zip(openings, sizes):
        recessed_window(a, opening, out, along, wood, stone, glass, lit, frame, day=day, night=night, width=width, height=height, recess=min(2.8, 0.45 * width))


def thatch(a, hut, thatch, dark_thatch, frame, eave, corner, gables, shoulder, flat, cone, cap, thick, lift, fine=96):
    """A hut's roof. Its eave is eight-sided, `eave` = (the radius to its corners, the height of its lower edge), a corner at
    `corner` degrees; over each of `gables` (the angle of a side's middle) the edge climbs to a flat-topped gable standing out
    past the side: `shoulder` and `flat` each (degrees from the gable's middle, radius, rise above the eave), the game's. The
    thatch is `thick` at its edge; above it the roof draws in to a round cone through `cone`'s (radius, height) rings, a gable's
    ridge running back nearly level to the first of them, `lift` above it; `cap` (radius, height) rings of dark bound straw
    close the top. Its underside runs in to the wall."""
    eave_r, eave_z = eave
    flat_side = eave_r * math.cos(math.radians(22.5))            # from the middle to an eave side
    angles = [360.0 * k / fine for k in range(fine)]
    steps = ((0.0, flat[1], flat[2]), flat, shoulder, (22.5, eave_r, 0.0))
    top_rise = flat[2]

    def edge(angle):
        """The eave's edge at an angle: (radius, rise above the plain eave, how far into a gable from 0 to 1, how far onto its ridge)."""
        nearest = min(gables, key=lambda g: abs((angle - g + 180) % 360 - 180)) if gables else None
        off = abs((angle - nearest + 180) % 360 - 180) if gables else 99.0
        if off >= 22.5:
            return flat_side / math.cos(math.radians(abs((angle - corner) % 45 - 22.5))), 0.0, 0.0, 0.0      # by the angle from the side's middle
        for (d0, r0, z0), (d1, r1, z1) in zip(steps, steps[1:]):
            if off <= d1:
                share = (off - d0) / (d1 - d0) if d1 > d0 else 0.0
                radius, rise = r0 + (r1 - r0) * share, z0 + (z1 - z0) * share
                break
        return radius, rise, rise / top_rise, min(1.0, max(0.0, (22.5 - off) / 11.5))

    (first_r, first_z), slope_r = cone[0], (eave_r + cone[0][0]) / 2
    slope_z = eave_z + thick + (first_z - eave_z - thick) * (eave_r - slope_r) / (eave_r - first_r)       # the plain roof's height halfway in
    ridge_z = eave_z + thick + top_rise + (first_z + lift - eave_z - thick - top_rise) * 0.5              # a gable's ridge there

    def skirt(level, at_=angles):
        points = []
        for angle in at_:
            radius, rise, g, ridge = edge(angle)
            # The eight sides round off as the roof draws in: at the first of the cone's rings it is nearly a circle.
            eight = radius / eave_r
            r, z = {
                'under': (hut.face + 0.8, min(eave_z + rise + thick - 0.6 + 2.0 * g, hut.top - 0.5)),   # the underside, running in to the wall below its top
                'edge': (radius, eave_z + rise),
                'brow': (radius - 0.6, eave_z + rise + thick),
                'slope': (slope_r * (0.5 + 0.5 * eight), slope_z + (ridge_z - slope_z) * g),
                'top': (first_r * (0.85 + 0.15 * eight), first_z + lift * ridge),
                'tuck': (first_r * 0.85, first_z + 3.0 + lift * 0.9 * ridge),      # on up under the cone, so no sky shows between the two
            }[level]
            points.append(hut.at(angle, r, z))
        return points

    # Further off the lean roof has only the angles its outline turns at: the eave's corners, each side's middle, and each gable's
    # foot, shoulder and flat top either side of its own.
    turns = sorted({round((corner + 45 * k) % 360, 3) for k in range(8)} | {round((corner + 22.5 + 45 * k) % 360, 3) for k in range(8)}
                   | {round((g + sign * off) % 360, 3) for g in gables for off in (flat[0], shoulder[0]) for sign in (-1, 1)})
    further = a.level > 0
    lean = lambda names: [skirt(name, turns) for name in names] if further else None
    a.loft([skirt('under'), skirt('edge')], dark_thatch, frame, relief=0.25, lean=lean(('under', 'edge')))
    round_ = lambda radius, z, n=fine: [hut.at(360.0 * k / n, radius, z) for k in range(n)]
    wide = lambda radius, z, n: round_(radius / math.cos(math.pi / n), z, n)       # a ring of few sides drawn round its circle, not inside it
    a.loft([skirt(name) for name in ('edge', 'brow', 'slope', 'top', 'tuck')], thatch, frame, relief=0.3, lean=lean(('edge', 'brow', 'slope', 'top')))
    # The cone starts under the skirt's top, with no lip.
    tier = [(first_r + 1.4, first_z - 3.2), (first_r, first_z + 0.8)] + list(cone[1:])     # its foot inside the skirt all the way round
    sides, cap_sides = (None, 16, 11)[a.level], (None, 8, 6)[a.level]
    a.loft([round_(r, z) for r, z in tier], thatch, frame, relief=0.3, lean=[wide(r, z, sides) for r, z in tier] if further else None)
    a.loft([round_(r, z, 16) for r, z in cap], dark_thatch, frame, relief=0.3, lean=[wide(r, z, cap_sides) for r, z in cap] if further else None)


# A chimney's bricks, as the game paints them: old, a worn mix. Each a share of the bricks and what it does to the brick's colour.
BRICK_TONES = ((0.30, (1.18, 0.86, 0.78)), (0.22, (1.45, 1.40, 1.38)), (0.20, (0.42, 0.42, 0.44)), (0.28, (1.0, 1.0, 1.0)))


def chimney(a, x, y, low, neck, high, wide, top_wide, brick, joint, soot, frame, side=(1, 0, 0), seed=3):
    """A square brick stack from `low` to `high`, `wide` across, with a wider course (`top_wide`) from `neck` up and a sooty
    mouth. The lean model is two plain blocks; the source is the mortar with every brick modelled on it, in running bond."""
    side = np.asarray(side, dtype=float) / np.linalg.norm(side)
    other = np.array([-side[1], side[0], 0.0])
    block = dict(surface=joint, frame=frame, side=tuple(side), corner_points=1, sway=0.0, relief=0.0, flat=True)
    for number, (z0, z1, across, caps, corner) in enumerate(((low, neck + 0.2, wide, (False, False), 0.25), (neck, high, top_wide, (True, True), 0.3))):
        a.beam((x, y, z0), (x, y, z1), across, across, caps=caps, corner=corner, high=False, **block)
        a.beam((x, y, z0), (x, y, z1), across - 0.4, across - 0.4, caps=caps, corner=0.0, low=False, **block)   # the mortar, a little inside the bricks' faces
        half = (across - 0.4) / 2
        corners = [np.array([x, y, 0.0]) + side * i * half + other * j * half for i, j in ((1, -1), (1, 1), (-1, 1), (-1, -1))]
        place, around = wall_place(lambda z: [tuple(c[:2]) for c in corners], z0, blend=0.5)
        bricks = brick_cells(around, z1 - z0, around / 12, 1.2, 0.16, 20 + number + seed)
        stones(a, bricks, place, brick, proud=(0.14, 0.34), seed=seed + number, cuts=(0.05, 0.12), chips=(1, 4), tones=BRICK_TONES, light=0.09, warm=0.03)
    a.beam((x, y, high - 0.3), (x, y, high + 0.1), top_wide - 3.4, top_wide - 3.4, soot, frame, side=tuple(side), caps=(False, True), corner=0.0, corner_points=1,
           sway=0.0, relief=0.0, flat=True)


def ladder(a, feet, heads, rungs, wood, frame, rail=(1.5, 1.0), rung=(1.0, 0.8)):
    """A ladder leant on a wall: two rails (`feet` to `heads`) and `rungs` between them at even steps, each its (first, last)
    share of the way up given by the first and last rung's."""
    feet, heads = [np.asarray(p, dtype=float) for p in feet], [np.asarray(p, dtype=float) for p in heads]
    across = feet[1] - feet[0]
    across = across / np.linalg.norm(across)
    for foot, head in zip(feet, heads):
        a.beam(foot, head, rail[0], rail[1], wood, frame, side=tuple(across), corner=0.18, corner_points=1, sway=0.01, relief=0.05, flat=True, grime=15.0)
    count, first, last = rungs
    for k in range(count):
        share = first + (last - first) * k / (count - 1)
        ends = [foot + (head - foot) * share for foot, head in zip(feet, heads)]
        with a.near(1):
            a.beam(ends[0], ends[1], rung[0], rung[1], wood, frame, side=(0, 0, 1), corner=0.15, corner_points=1, sway=0.0, relief=0.04, flat=True,
                   caps=(False, False), dark=0.9)
