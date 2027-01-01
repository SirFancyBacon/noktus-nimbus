"""What stands in Norune's yards: a bench, barrels, a wagon wheel, crates, clay pots, a child's cart. Each is a frame of its
house's model the game shows or hides itself, measured from the game's; what is round is modelled round, not with the few flat
sides the game could afford."""
import math
import os

import numpy as np

from . import kit, labels
from .joinery import planks


def surfaces():
    """The props' materials, each one's mean colour the game's of it."""
    return {
        'bench_wood': kit.wood('bench_wood', mean_srgb=(118, 96, 62)),
        'cask_wood': kit.wood('cask_wood', mean_srgb=(96, 78, 62)),
        'wheel_wood': kit.wood('wheel_wood', mean_srgb=(104, 98, 86)),
        'crate_wood': kit.wood('crate_wood', mean_srgb=(142, 112, 62)),
        'cart_paint': kit.wood('cart_paint', mean_srgb=(112, 30, 24), contrast=0.8),
        'clay': kit.photo('clay', 'rock_face_03', (126, 68, 56), tile=14.0, contrast=0.25, roughness=(0.75, 0.95), relief=0.3),      # fired clay: smoother than the rock it is photographed from
    }


def basis(axis):
    """Two directions square to `axis` and to each other."""
    axis = np.asarray(axis, dtype=float)
    axis = axis / np.linalg.norm(axis)
    first = np.cross(axis, (0.0, 0.0, 1.0) if abs(axis[2]) < 0.9 else (1.0, 0.0, 0.0))
    first = first / np.linalg.norm(first)
    return axis, first, np.cross(axis, first)


def bench(a, low, high, ground, wood, frame):
    """A plank bench: a seat of three boards on two slab legs, and a back board leant on two posts. `low` and `high` are the
    seat's corners on the plan, its back along its `high` side; `ground` is where it stands."""
    (x0, y0), (x1, y1) = low, high
    seat = ground + 5.2                                              # the seat's middle height
    planks(a, (x0, y0, seat), (0, 1, 0), (1, 0, 0), x1 - x0, 3, (y1 - y0) / 3, 1.6, wood, frame, caps=(True, True))
    for x in (x0 + 2.95, x1 - 2.95):
        a.beam((x, (y0 + y1) / 2, ground), (x, (y0 + y1) / 2, seat - 0.6), 1.5, y1 - y0 - 1.0, wood, frame, side=(1, 0, 0), flat=True, corner_points=1, sway=0.0,
               relief=0.05, corner=0.15, caps=(False, True), dark=0.9, grime=ground + 3.0)
        with a.near(1):
            a.beam((x, y1 - 0.5, seat + 0.6), (x, y1 + 0.55, seat + 6.6), 1.2, 1.1, wood, frame, side=(1, 0, 0), flat=True, corner_points=1, sway=0.0, relief=0.04,
                   corner=0.12, caps=(False, True), dark=0.9)
    a.beam((x0, y1 - 0.75, seat + 3.2), (x1, y1 - 0.75, seat + 3.2), 1.1, 5.9, wood, frame, side=(0, 1.0, -0.17), flat=True, corner_points=1, sway=0.004,
           relief=0.05, corner=0.15)


def barrel(a, foot, axis, wood, iron, frame, tall=16.0, end=5.1, belly=6.6, sides=16):
    """A barrel of staves with two iron hoops, its lower head's middle at `foot`, standing along `axis`."""
    axis, first, second = basis(axis)
    foot = np.asarray(foot, dtype=float)

    def ring(radius, height):
        return [foot + axis * height + (first * math.cos(2 * math.pi * k / sides) + second * math.sin(2 * math.pi * k / sides)) * radius for k in range(sides)]

    tip = lambda height: [foot + axis * height] * sides
    bulge = lambda share: end + (belly - end) * math.sin(math.pi * share) ** 0.8
    heights = [tall * share for share in (0.0, 0.14, 0.32, 0.5, 0.68, 0.86, 1.0)]
    # The heads sit a little inside the staves' ends.
    lower, upper = ring(end - 0.5, 0.9), ring(end - 0.5, tall - 0.9)
    a.loft([lower, ring(end - 0.45, 0.0)] + [ring(bulge(h / tall), h) for h in heights] + [ring(end - 0.45, tall), upper], wood, frame, relief=0.08)
    # Each head is boards across, not a fan from its middle: strips between the chords of its round.
    half = sides // 2
    boards = lambda rim: [[rim[j], rim[j + 1], rim[sides - 2 - j], rim[sides - 1 - j]] for j in range(half - 1)]
    a.patch(boards(upper) + [board[::-1] for board in boards(lower)], wood, frame, dark=0.9)
    for share in (0.24, 0.76):
        with a.near(1):
            a.band(ring(bulge(share) + 0.02, tall * share), 0.22, 1.5, tuple(axis), iron, frame, dark=0.62, rusty=0.35)


def disc(a, middle, axis, radius, thick, surface, frame, sides=16, edge=0.12, boards=False, **more):
    """A round slab about `axis`, its edges eased: a small wheel, a weight. With `boards` (and an even `sides`) its two faces
    are boards across, as a wheel sawn from planks has them, not a fan from its middle."""
    axis, first, second = basis(axis)
    middle = np.asarray(middle, dtype=float)
    ring = lambda reach, along: [middle + axis * along + (first * math.cos(2 * math.pi * k / sides) + second * math.sin(2 * math.pi * k / sides)) * reach
                                 for k in range(sides)]
    tip = lambda along: [middle + axis * along] * sides
    half = thick / 2
    rings = [ring(radius - edge, -half), ring(radius, -half + edge), ring(radius, half - edge), ring(radius - edge, half)]
    if not boards:
        a.loft([tip(-half)] + rings + [tip(half)], surface, frame, **more)
        return
    if sides % 2:
        raise ValueError('a disc of boards needs an even number of sides')
    a.loft(rings, surface, frame, **more)
    strips = lambda rim: [[rim[j], rim[j + 1], rim[sides - 2 - j], rim[sides - 1 - j]] for j in range(sides // 2 - 1)]
    a.patch(strips(rings[-1]) + [strip[::-1] for strip in strips(rings[0])], surface, frame)


def wagon_wheel(a, middle, axis, radius, wood, iron, frame, spokes=12, sides=24):
    """A wagon wheel: a round rim of felloes with an iron tyre on it, spokes to a round hub with a studded iron plate on each
    face. `axis` is the way its axle lies. Further off its round has fewer sides, and the tyre and plates are the bake's."""
    sides = (sides, 16, 12)[a.level]
    axis, first, second = basis(axis)
    middle = np.asarray(middle, dtype=float)
    out = lambda k, count: first * math.cos(2 * math.pi * k / count) + second * math.sin(2 * math.pi * k / count)
    ring = lambda reach, along, count=sides: [middle + axis * along + out(k, count) * reach for k in range(count)]
    tip = lambda along, count: [middle + axis * along] * count
    tube = lambda inner, outer, half: [ring(inner, -half), ring(outer, -half), ring(outer, half), ring(inner, half), ring(inner, -half)]
    a.loft(tube(radius - 2.2, radius - 0.2, 0.95), wood, frame, relief=0.05)
    with a.near(0):
        a.loft(tube(radius - 0.45, radius, 1.02), iron, frame, relief=0.02, dark=0.8)
    for k in range(spokes):
        a.beam(middle + out(k, spokes) * 2.4, middle + out(k, spokes) * (radius - 1.9), 1.0, 1.0, wood, frame, side=tuple(axis), corner=0.3, corner_points=2, sway=0.0,
               relief=0.04, caps=(False, False))
    a.loft([tip(-1.7, 12), ring(2.6, -1.7, 12), ring(3.0, -0.6, 12), ring(3.0, 0.6, 12), ring(2.6, 1.7, 12), tip(1.7, 12)], wood, frame, relief=0.05, dark=0.8)
    for side in (-1, 1):
        with a.near(0):
            plate = [tip(side * 1.6, 12), ring(2.2, side * 1.6, 12), ring(2.0, side * 2.0, 12), tip(side * 2.0, 12)]
            a.loft(plate if side > 0 else plate[::-1], iron, frame, relief=0.02, dark=0.85)
        for k in range(8):
            a.rivet(middle + axis * side * 2.0 + out(k, 8) * 1.45, tuple(axis * side), 0.22, iron)


def crate(a, corners, low, high, wood, frame, label=None, labelled=(0, 1), stacked=False):
    """A crate of slats in a frame of battens: `corners` its four on the plan, anticlockwise from above. The lean model is
    its box; the battens and slats are the source's, for the bake. `label` is a painting's pictures for its sides `labelled`.
    A `stacked` crate, standing on others, has its underside too: it shows where it overhangs them."""
    corners = [np.asarray(c, dtype=float) for c in corners]
    at = lambda k, z: np.array([*corners[k % 4], z])
    a.loft([[at(k, low) for k in range(4)], [at(k, high) for k in range(4)]], wood, frame, relief=0.05)
    a.patch([[at(0, high), at(1, high), at(2, high), at(3, high)]] + ([[at(3, low), at(2, low), at(1, low), at(0, low)]] if stacked else []), wood, frame)
    for k in range(4):
        p, q = corners[k], corners[(k + 1) % 4]
        along = (q - p) / np.linalg.norm(q - p)
        outward = np.array([along[1], -along[0]])
        source = dict(surface=wood, frame=frame, low=False, sway=0.0, relief=0.04, corner=0.08, flat=True, corner_points=1)
        for z in (low + 0.65, high - 0.65):                              # the battens along the side's foot and head
            a.beam((*(p + outward * 0.2), z), (*(q + outward * 0.2), z), 0.7, 1.3, side=(*outward, 0.0), dark=0.82, **source)
        a.beam((*(p + along * 0.65 + outward * 0.2), low), (*(p + along * 0.65 + outward * 0.2), high), 0.7, 1.3, side=(*outward, 0.0), dark=0.82, **source)
        a.beam((*(q - along * 0.65 + outward * 0.2), low), (*(q - along * 0.65 + outward * 0.2), high), 0.7, 1.3, side=(*outward, 0.0), dark=0.82, **source)
        for share in (0.27, 0.5, 0.73):                                  # the slats between
            z = low + (high - low) * share
            a.beam((*(p + along * 1.3 + outward * 0.04), z), (*(q - along * 1.3 + outward * 0.04), z), 0.34, (high - low) * 0.2, side=(*outward, 0.0),
                   dark=0.97 + 0.06 * (share - 0.5), **source)
        if label and k in labelled:
            wide = np.linalg.norm(q - p) * 0.58
            tall = wide / 1.78
            middle, z = (p + q) / 2 + outward * 0.26, (low + high) / 2
            left, right = middle - along * wide / 2, middle + along * wide / 2
            a.painted_face(frame, [(*left, z - tall / 2), (*right, z - tall / 2), (*right, z + tall / 2), (*left, z + tall / 2)], [(0, 1), (1, 1), (1, 0), (0, 0)],
                           'prawn_label', label)


def prawn_label(folder, size=512):
    """The crates' label written as pictures in `folder` (`labels.prawn_label`): their paths by kind."""
    os.makedirs(folder, exist_ok=True)
    colour, normal, material = labels.prawn_label(size)
    return {kind: kit.save_picture(values, os.path.join(folder, f'norune_prawn_label_{kind}.png'), kind == 'color')
            for kind, values in (('color', colour), ('normal', normal), ('orm', material))}


POT = ((0.0, 0.0), (2.65, 0.0), (3.6, 1.6), (4.3, 3.6), (4.85, 6.3), (5.05, 8.6), (4.6, 10.2), (3.2, 11.2), (1.8, 11.75), (1.85, 12.1), (2.4, 12.6), (1.75, 12.55),
       (1.5, 11.6), (0.0, 11.3))            # the largest pot's outline, (radius, height) from its foot's middle up, over its lip and down its mouth


def pot(a, foot, tall, belly, clay, frame, sides=16, repeats=4):
    """A clay pot, round-bellied with a narrow neck, the Hag's bands painted round it (`labels.pot_bands`): slate fans on
    its shoulder and foot, a maroon lattice round its belly. The painting lies in the source's own colour, fine enough for the bake."""
    seed = a._seed()
    foot = np.asarray(foot, dtype=float)
    outline = [(r * belly / 5.05, z * tall / 12.6) for r, z in POT]
    lean_outline, sides = (outline, sides) if a.level == 0 else ([outline[k] for k in (0, 1, 2, 4, 6, 8, 10, 12, 13)], (sides, 10, 8)[a.level])     # coarser further off
    fine = [outline[0]]
    for (r0, z0), (r1, z1) in zip(outline, outline[1:]):
        steps = max(1, int(math.hypot(r1 - r0, z1 - z0) / 0.12))
        fine.extend((r0 + (r1 - r0) * k / steps, z0 + (z1 - z0) * k / steps) for k in range(1, steps + 1))
    detailed = kit.turned(tuple(foot), fine, 192, clay, seed, True)
    points = np.array(detailed.vertices) - foot
    around = (np.arctan2(points[:, 1], points[:, 0]) / (2 * math.pi)) % 1.0
    slate, maroon = labels.pot_bands(around, np.clip(points[:, 2] / (tall * 11.75 / 12.6), 0.0, 1.5), repeats)
    inside = (np.hypot(points[:, 0], points[:, 1]) < 1.72 * belly / 5.05) & (points[:, 2] > tall * 0.85)
    outside = (~inside)[:, None]
    clay_mean = kit.mean_colour(clay)
    paint = lambda srgb, amount: 1 - amount[:, None] * outside * (1 - kit.srgb_to_linear(np.array(srgb) / 255.0) / clay_mean)
    tone = a._tone(detailed, seed, None, 1.0) * paint((44, 48, 76), slate) * paint((70, 24, 32), maroon)
    tone = tone * np.where(inside, 0.18, 1.0)[:, None]                        # its mouth is dark
    a.high.append((detailed, clay, tone))
    a._lean(kit.turned(tuple(foot), lean_outline, sides, clay, seed, False), frame, False, clay, lambda shape: a._tone(shape, seed, None, 1.0))


def toy_cart(a, nose, tail, ground, paint, wood, frame):
    """A child's cart: a painted plank on a wheel before and two behind, a post and a handle at its nose, a block to sit on.
    `nose` and `tail` are the plank's ends on the plan."""
    nose, tail = np.asarray(nose, dtype=float), np.asarray(tail, dtype=float)
    along = (tail - nose) / np.linalg.norm(tail - nose)
    across = np.array([-along[1], along[0]])
    at = lambda base, forward, side, z: np.array([*(base + along * forward + across * side), z])
    top = ground + 4.4
    # The plank: flat on top, deeper towards its tail.
    section = lambda base, under: [at(base, 0, -0.9, under), at(base, 0, 0.9, under), at(base, 0, 0.9, top), at(base, 0, -0.9, top)]
    middle = lambda base, under: [at(base, 0, 0, (under + top) / 2)] * 4
    a.loft([middle(nose, ground + 3.4), section(nose, ground + 3.4), section(tail, ground + 2.5), middle(tail, ground + 2.5)], paint, frame, relief=0.04)
    # The post through its nose, and the handle across the post's top.
    post = at(nose, 1.05, 0, 0)
    a.beam(post + (0, 0, ground + 1.3), post + (0, 0, ground + 9.4), 0.75, 0.75, paint, frame, side=tuple(along) + (0.0,), corner=0.2, corner_points=2, sway=0.0,
           relief=0.03)
    a.beam(at(nose, 1.05, -2.45, ground + 8.5), at(nose, 1.05, 2.45, ground + 8.5), 0.45, 0.45, wood, frame, side=(0, 0, 1), corner=0.15, corner_points=2, sway=0.0,
           relief=0.03)
    # The block on the plank.
    a.beam(at(nose, 2.6, 0, top + 0.55), at(nose, 6.2, 0, top + 0.55), 1.7, 1.1, wood, frame, side=tuple(across) + (0.0,), flat=True, corner_points=1, sway=0.0,
           relief=0.04, corner=0.12)
    # The wheels, round: one under the post, two on an axle under the tail.
    round_ = (12, 10, 8)[a.level]
    disc(a, at(nose, 1.05, 0, ground + 1.5), tuple(across) + (0.0,), 1.5, 1.0, wood, frame, sides=round_, boards=True, relief=0.04)
    for side in (-1, 1):
        disc(a, at(tail, -1.75, side * 1.9, ground + 1.75), tuple(across) + (0.0,), 1.75, 1.0, wood, frame, sides=round_, boards=True, relief=0.04)
    a.beam(at(tail, -1.75, -1.6, ground + 1.75), at(tail, -1.75, 1.6, ground + 1.75), 0.6, 0.6, wood, frame, side=(0, 0, 1), corner=0.2, corner_points=2, sway=0.0,
           relief=0.03, caps=(False, False), dark=0.85)
