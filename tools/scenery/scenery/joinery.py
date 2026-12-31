"""Joinery shared between buildings: a row of boards, and Norune's doors, which the game builds to one measure on every house
that has them (the house door: a leaf 10 across and 22 up, its latch at the same place on all but Toan's, where it is 0.4 higher; the double door: two leaves 14.3 across,
their pulls beside the meeting edge), so that whoever opens one reaches for the handle where it is."""
import math

import numpy as np


def planks(a, start, across, along, length, count, width, thick, surface, frame, lengths=None, **more):
    """A row of boards side by side: the first one's foot at `start`, the next `width` further `across`, each running `length`
    (or its own of `lengths`) `along`, `thick` through. A hair's gap between them, and none quite like its neighbour.
    Past the nearest level a row is one slab `length` long in the lean model, the boards baked onto it, if `length` is given."""
    rng = np.random.default_rng(a.seed * 77 + a.count)
    start, across, along = np.asarray(start, dtype=float), np.asarray(across, dtype=float), np.asarray(along, dtype=float)
    slab = a.level > 0 and length > 0
    for k in range(count):
        foot = start + across * (width * (k + 0.5))
        run = lengths[k] if lengths is not None else length
        a.beam(foot - along * rng.uniform(0.0, 0.25), foot + along * (run + rng.uniform(0.0, 0.3)), width - 0.22, thick, surface, frame, side=tuple(across),
               corner=0.1, corner_points=1, sway=0.006, relief=0.05, flat=True, dark=float(rng.uniform(0.86, 1.06)), low=not slab, **more)
    if slab:
        foot = start + across * (width * count / 2)
        a.beam(foot - along * 0.1, foot + along * (length + 0.15), width * count - 0.22, thick, surface, frame, side=tuple(across), corner=0.0,
               corner_points=1, sway=0.0, relief=0.0, flat=True, high=False, **more)


def inset(points, distance):
    """A line of (across, up) points moved `distance` to its inner side (the right of its direction), corners kept sharp."""
    points = [np.asarray(p, dtype=float) for p in points]
    ways = [(q - p) / np.linalg.norm(q - p) for p, q in zip(points, points[1:])]
    sides = [np.array([w[1], -w[0]]) for w in ways]
    moved = [points[0] + sides[0] * distance]
    for k in range(1, len(points) - 1):
        # Where the two moved lengths cross.
        a0, b0 = points[k] + sides[k - 1] * distance, points[k] + sides[k] * distance
        t = np.linalg.solve(np.array([ways[k - 1], -ways[k]]).T, b0 - a0)[0]
        moved.append(a0 + ways[k - 1] * t)
    moved.append(points[-1] + sides[-1] * distance)
    return [tuple(p) for p in moved]


def framing(a, spot, points, before, w, d, **more):
    """Timbers end to end along a line of (across, up) points, `spot` placing a point `before` the door's face: each length runs
    on past its corner far enough to close the corner's outer side."""
    ways = [np.subtract(q, p) / np.linalg.norm(np.subtract(q, p)) for p, q in zip(points, points[1:])]
    for k, (p, q) in enumerate(zip(points, points[1:])):
        fill = [0.0 if j in (0, len(points) - 1) else d * 0.5 * math.tan(math.acos(np.clip(ways[j - 1] @ ways[j], -1, 1)) / 2) for j in (k, k + 1)]
        p, q = np.asarray(p) - ways[k] * fill[0], np.asarray(q) + ways[k] * fill[1]
        a.beam(spot(p[0], p[1], before), spot(q[0], q[1], before), w, d, **more)


# The house door's measure, the game's: its leaf's half width and height, the trim's width and how far it stands before the leaf, the
# latch plate's middle from the leaf's middle, the lever's shaft and where its arm ends, and how far before the leaf the arm lies.
LEAF_HALF, LEAF_TALL = 5.0, 22.0
TRIM_WIDE, TRIM_DEEP = 1.0, 1.6
PLATE_AT, PLATE_WIDE, PLATE_TALL = -2.72, 1.5, 3.5
SHAFT_AT, ARM_END = -2.735, -0.17
ARM_FROM, ARM_TO = 0.88, 1.4
LATCH_HEIGHT = 9.08                 # the lever's middle above the sill on most houses (Toan's upper door: 9.5)


def house_door(a, sill, out, along, wood, trim, forged, mount, frame, cut=None, latch=LATCH_HEIGHT):
    """Norune's house door. `sill` is the middle of the leaf's foot on the leaf's own face, `out` the way it faces and `along` to
    the right of someone facing it. A trim round it (in `trim`, a greyer, more weathered timber than the leaf's `wood`) standing before the leaf, a stop inside the trim, a threshold, a leaf of seven
    boards on a dark back with three straps, and the latch: a pale upright plate with a bolt at each end, a shaft out of it and
    a lever arm across. `cut` (the height its corners start, how far from the middle the head's flat begins) gives the head cut
    corners, as on Toan's house; without it the head is square. The wall is to be open behind the trim."""
    sill, out, along = np.asarray(sill, dtype=float), np.asarray(out, dtype=float), np.asarray(along, dtype=float)
    up = np.array([0.0, 0.0, 1.0])
    reach, top = LEAF_HALF + TRIM_WIDE / 2, LEAF_TALL + TRIM_WIDE / 2          # the trim's middle line

    def spot(x, z, before=0.0):
        return sill + along * x + out * before + up * z

    if cut:
        side_top, flat = cut
        line = [(-reach, 0.0), (-reach, side_top), (-flat, top), (flat, top), (reach, side_top), (reach, 0.0)]
    else:
        side_top, flat = top, reach
        line = [(-reach, 0.0), (-reach, top), (reach, top), (reach, 0.0)]

    timber = dict(surface=trim, frame=frame, side=tuple(out), sway=0.006, relief=0.05, flat=True, corner_points=1, corner=0.16)
    framing(a, spot, line, TRIM_DEEP / 2, TRIM_DEEP, TRIM_WIDE, **timber)
    with a.near(0):
        framing(a, spot, inset(line, TRIM_WIDE / 2 + 0.17), 0.35, 0.7, 0.35, **dict(timber, corner=0.06, dark=0.8))
    with a.near(1):
        a.beam(spot(-reach - 0.5, -0.2, 0.9), spot(reach + 0.5, -0.2, 0.9), 1.8, 0.4, **timber)

    # The leaf: a dark back so nothing shows between the boards, the boards up behind the head, their faces on the leaf's own.
    a.patch([(spot(-reach, 0.0, -0.45), spot(reach, 0.0, -0.45), spot(reach, top, -0.45), spot(-reach, top, -0.45))], wood, frame, dark=0.3)
    with a.near(0):                 # further off the boards, straps and latch are the bake's, on the leaf's back
        width = LEAF_HALF * 2 / 7
        lengths = [min(top, side_top + (reach - abs(k - 3) * width) * (top - side_top) / max(reach - flat, 1e-6)) - 0.2 if cut else top - 0.2 for k in range(7)]
        planks(a, spot(-LEAF_HALF, 0.05, -0.2), along, up, 0.0, 7, width, 0.4, wood, frame, lengths=lengths, caps=(False, True))
        iron = dict(frame=frame, corner_points=1, sway=0.0, relief=0.0, flat=True)
        for z in (4.0, latch, 17.0):
            a.beam(spot(-LEAF_HALF + 0.3, z, 0.1), spot(LEAF_HALF - 0.3, z, 0.1), 1.0, 0.2, forged, side=(0, 0, 1), corner=0.06, **iron)
            for x in (-4.3, 1.2, 3.8):
                a.rivet(spot(x, z, 0.2), tuple(out), 0.2, forged)
        # The latch, where the game has it.
        a.beam(spot(PLATE_AT, latch - PLATE_TALL / 2, 0.27), spot(PLATE_AT, latch + PLATE_TALL / 2, 0.27), 0.14, PLATE_WIDE, mount, side=tuple(out), corner=0.05, **iron)
        for dz in (-1.15, 1.15):
            a.rivet(spot(PLATE_AT, latch + dz, 0.34), tuple(out), 0.3, mount, dark=0.75)
        a.beam(spot(SHAFT_AT, latch, 0.3), spot(SHAFT_AT, latch, ARM_FROM + 0.15), 0.56, 0.56, mount, side=(0, 0, 1), corner=0.1, **iron)
        a.beam(spot(SHAFT_AT - 0.3, latch, (ARM_FROM + ARM_TO) / 2), spot(ARM_END, latch, (ARM_FROM + ARM_TO) / 2), 0.6, ARM_TO - ARM_FROM, mount,
               side=(0, 0, 1), corner=0.1, **iron)
    a.marker('door_handle', spot((SHAFT_AT - 0.3 + ARM_END) / 2, latch, (ARM_FROM + ARM_TO) / 2), frame)      # the lever arm's middle, for the hand


# The double door's measure, the game's: from the meeting edge to the frame's middle line (the game's leaf is 14.3 across; the
# frame covers its outer edge, the boards showing to 13.4), and the pulls' middle from the meeting edge, where the game paints them on the leaves.
DOUBLE_HALF = 14.6
PULL_AT = 1.4
PULL_HEIGHT = 9.1                   # the pulls' middle above the sill on Toan's house (the other house's: 8.05)
STRAPS = (6.2, 20.85)               # the two straps' middles above the sill, and how broad a strap is: the game's picture of a leaf
STRAP_WIDE = 2.2


def double_door(a, sill, out, along, wood, trim, forged, frame, head, cut=None, pull=PULL_HEIGHT, straps=STRAPS):
    """Norune's double door. `sill` is the middle of the leaves' foot on their own face, `out` the way they face and `along` to
    the right of someone facing them. A heavy frame (in `trim`) lining the recess, its middle line's head at `head`; two leaves
    of six upright boards on a dark back, a strap at each of `straps` on each leaf, and a pull on each beside the meeting edge,
    its middle `pull` above the sill: a grip on two stand-offs. `cut` (the height the corners start, how far from the middle
    the head's flat begins) gives the head cut corners; without it the head is square. The wall is to be open behind the frame."""
    sill, out, along = np.asarray(sill, dtype=float), np.asarray(out, dtype=float), np.asarray(along, dtype=float)
    up = np.array([0.0, 0.0, 1.0])
    half = DOUBLE_HALF
    side_top, inner = cut if cut else (head, half)

    def spot(x, z, before=0.0):
        return sill + along * x + out * before + up * z
    post = dict(surface=trim, frame=frame, side=tuple(out), sway=0.008, relief=0.05, flat=True, corner_points=1, corner=0.25)
    line = [(-half, -0.3), (-half, side_top), (-inner, head), (inner, head), (half, side_top), (half, -0.3)] if cut else \
        [(-half, -0.3), (-half, head), (half, head), (half, -0.3)]
    framing(a, spot, line, 1.9, 4.2, 2.4, grime=6.0, **post)
    # Behind the boards a dark back the recess's whole width, so nothing shows between or beside them.
    a.patch([(spot(-half, 0.0, -0.5), spot(half, 0.0, -0.5), spot(half, head + 1.3, -0.5), spot(-half, head + 1.3, -0.5))], wood, frame, dark=0.3)
    with a.near(0):                 # further off the boards, straps and pulls are the bake's, on the dark back
        reach = half - 1.2
        for sign in (-1, 1):
            # Each leaf: six boards from the sill up into the frame, their heads hidden behind it.
            width = (reach - 0.1) / 6
            places = [(-reach if sign < 0 else 0.1) + width * (k + 0.5) for k in range(6)]
            lengths = [(min(head, side_top + (half - abs(x)) * (head - side_top) / (half - inner)) if cut else head) - 0.4 for x in places]
            planks(a, spot(places[0] - width * 0.5, 0.2, -0.25), along, up, 0.0, 6, width, 0.5, wood, frame, lengths=lengths, caps=(False, True), grime=5.0)
            for z in straps:
                a.beam(spot(sign * (reach - 0.2), z, 0.15), spot(sign * 0.3, z, 0.15), STRAP_WIDE, 0.3, forged, frame,
                       side=(0, 0, 1), corner=0.08, corner_points=1, sway=0.0, relief=0.0, flat=True)
                for k in range(3):
                    a.rivet(spot(sign * (reach - 2.4 - 3.5 * k), z, 0.32), tuple(out), 0.3, forged)
        bar = dict(surface=forged, frame=frame, corner=0.06, corner_points=1, sway=0.0, relief=0.0, flat=True)
        for sign in (-1, 1):
            for z in (pull - 1.0, pull + 1.0):
                a.beam(spot(sign * PULL_AT, z, 0.0), spot(sign * PULL_AT, z, 0.9), 0.5, 0.5, side=(0, 0, 1), **bar)
            a.beam(spot(sign * PULL_AT, pull - 1.5, 0.9), spot(sign * PULL_AT, pull + 1.5, 0.9), 0.6, 0.7, side=tuple(out), **bar)
    for sign in (-1, 1):
        a.marker('door_handle', spot(sign * PULL_AT, pull, 0.9), frame)             # each pull's grip's middle, for the hand


def recessed_window(a, opening, out, along, wood, stone, glass, lit, frame, day='win1__N', night='win2__CFN', width=5.9, height=8.2, recess=2.8):
    """A window set back in a wall, as Norune's are: the opening's four sides of stone running in, narrowing a little, to a
    frame of four timbers with glazing bars (one upright, three across) and dark glass `recess` in from the wall's face.
    `opening` is the wall's opening for it (its corners on the wall's face, from the lower left as seen from outside,
    anticlockwise), `out` the way the wall faces there and `along` to the right of someone facing it. The timbers and reveal
    are of `frame`; the glass is the frame `day`'s, and by night the same pane lit, on `night`."""
    out, along = np.asarray(out, dtype=float), np.asarray(along, dtype=float)

    up = np.array([0.0, 0.0, 1.0])
    face = sum(opening) / 4.0
    flat_on_wall = a.level >= 2                   # the furthest level: no recess, the frame and bars baked onto a pane on the wall
    middle = face + out * 0.75 if flat_on_wall else face - out * (recess - 0.5)
    half, tall = width / 2 + 0.4, height / 2 + 0.4                # just inside the frame's outer edge, and just short of its back,
    back = face - out * (recess - 0.15)                           # so the stone ends in the timber and shares no edge with it
    inner = [back - along * half - up * tall, back + along * half - up * tall, back + along * half + up * tall, back - along * half + up * tall]
    (h0, h1, h2, h3), (i0, i1, i2, i3) = opening, inner
    if not flat_on_wall:
        a.patch([(h0, h1, i1, i0), (i1, h1, h2, i2), (h2, h3, i3, i2), (h0, i0, i3, h3)], stone, frame, dark=0.8)   # sill, right, head, left
    else:
        a._seed()                                 # the reveal's number, so that every later part is the same at each level
    # Past the nearest level the frame and bars are the bake's, on the pane, which reaches under the frame to carry them.
    wide, high_ = (width + 1.0, height + 1.0) if a.level else (width, height)
    bar = dict(low=a.level == 0, surface=wood, frame=frame, side=tuple(out), sway=0.0, relief=0.03, flat=True, corner_points=1, corner=0.1, dark=0.72)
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
    a.patch([tuple(pane(0.3, wide, high_))], glass, day)
    # By night the glass alone, lit from inside: in front of the day's, on the frame the game shows then. At the nearest level
    # the frame stands before its outer half unit; past it the frame is the day pane's picture, so the lit glass is only what
    # shows within it, it stands well clear of the day's pane (which at a distance it would flicker against), and its picture
    # has the bars painted on it, as broad as the modelled ones.
    corners = pane(0.25, width, height) if a.level == 0 else pane(0.05, width - 1.0, height - 1.0)
    a.painted_face(night, corners, [(0, 1), (1, 1), (1, 0), (0, 0)], 'window_lit', lit, lit=True)
