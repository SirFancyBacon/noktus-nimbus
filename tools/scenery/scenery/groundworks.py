"""What stands on and in the ground round a building, shared between plots: a flight of stone steps between two cheek blocks, a
fence of poles, a leaf of upright boards on two ledges (a gate, a fence's panel)."""
import numpy as np

from .joinery import planks

UP = np.array([0.0, 0.0, 1.0])


def stone_steps(a, foot, back, width, count, rise, going, stone, frame, landing=None, cheek_wide=6.0, cheek_in=1.1, cheek_front=4.5,
                cheek_low=3.5, cheek_over=2.0, cheek_slope=16.8, cheek_flat=10.0, grime=4.0, cheek_stone=None):
    """A flight of `count` stone treads, each a slab `rise` high and `going` deep (the top one `landing` deep), `width` across,
    climbing `back` from `foot`: the middle of the first riser's foot. Each side a cheek block `cheek_wide` across, the treads' ends
    `cheek_in` inside it: it starts `cheek_front` before the first riser and `cheek_low` high, climbs over `cheek_slope` to
    `cheek_over` above the top tread and runs on level for `cheek_flat`. No cheeks with `cheek_wide` 0. At the furthest level the
    lean model's flight is one ramp over the treads' edges and the landing, the treads baked onto it. The cheeks are of `cheek_stone`
    if given: the treads lie in each other's shade, and may want a paler stone to read as the cheeks do."""
    foot, back = np.asarray(foot, dtype=float), np.asarray(back, dtype=float)
    across = np.cross(back, UP)
    rng = np.random.default_rng(a.seed * 131 + a.count)
    for k in range(count):
        deep = (landing if landing is not None and k == count - 1 else going) + (0.8 if k < count - 1 else 0.0)
        middle = foot + back * (k * going + deep / 2) + UP * ((k + 1) * rise - (rise + 0.7) / 2)
        a.beam(middle - across * width / 2, middle + across * width / 2, deep, rise + 0.7, stone, frame, side=tuple(back), caps=(not cheek_wide,) * 2,
               corner=0.4, corner_points=2, sway=0.004, relief=0.12, grime=grime, dark=float(rng.uniform(0.9, 1.06)), low=a.level < 2)
    if a.level >= 2:
        ends = (not cheek_wide,) * 2
        slab = dict(surface=stone, frame=frame, corner=0.0, corner_points=1, sway=0.0, relief=0.0, flat=True, high=False, caps=ends)
        span = lambda at: (at - across * width / 2, at + across * width / 2)
        way, out = (back * going + UP * rise) / np.hypot(going, rise), (UP * going - back * rise) / np.hypot(going, rise)
        first, last = foot + UP * rise, foot + back * (count - 1) * going + UP * count * rise      # the first and last treads' edges
        a.beam(*span((first + last) / 2 - out * 0.5), np.linalg.norm(last - first), 1.0, side=tuple(way), **slab)
        # The first riser and the landing, each a hair clear of the ramp's edge: edges that met exactly would be welded into one.
        a.beam(*span(foot + UP * (rise - 0.04) / 2 + back * 0.38), 0.8, rise - 0.04, side=tuple(back), **slab)
        deep = landing if landing is not None else going
        a.beam(*span(last + back * (deep / 2 + 0.02) - UP * 0.52), deep, 1.0, side=tuple(back), **slab)
    if not cheek_wide:
        return
    top = count * rise + cheek_over
    for sign in (-1, 1):
        inner, outer = sign * (width / 2 - cheek_in), sign * (width / 2 - cheek_in + cheek_wide)

        def ring(along, high, cut):
            at = foot + back * (along - cheek_front)
            corners = [(inner, -0.6), (outer, -0.6), (outer, high), (inner, high)]
            if cut:                 # the source's top edges worn round
                corners = [(inner, -0.6), (outer, -0.6), (outer, high - cut), (outer - sign * cut, high), (inner + sign * cut, high), (inner, high - cut)]
            corners = corners if sign < 0 else corners[::-1]        # the same way round on both sides, for the relief to stand outwards
            return [at + across * x + UP * z for x, z in corners]

        def rings(cut):
            stations = [(0.0, cheek_low), (cheek_slope, top), (cheek_slope + cheek_flat, top)]
            return [ring(along, high, cut) for along, high in stations]
        a.loft(rings(0.5), cheek_stone or stone, frame, relief=0.1, grime=grime, lean=rings(0.0))
        # Its two ends, a flat face each: the back one stands above the ground where that is lower than the block.
        low_, high_ = min(inner, outer), max(inner, outer)
        end = lambda along, high: [foot + back * (along - cheek_front) + across * x + UP * z for x, z in ((low_, -0.6), (high_, -0.6), (high_, high), (low_, high))]
        a.patch([tuple(end(0.0, cheek_low)), tuple(end(cheek_slope + cheek_flat, top)[::-1])], cheek_stone or stone, frame, grime=grime)


def pole(a, p0, p1, thick, wood, frame, **more):
    """A round pole from p0 to p1, `thick` through: a fence's post or rail. Eight-sided in the nearest lean model, square past it."""
    p0, p1 = np.asarray(p0, dtype=float), np.asarray(p1, dtype=float)
    axis = (p1 - p0) / np.linalg.norm(p1 - p0)
    side = np.cross(axis, UP if abs(axis[2]) < 0.9 else np.array([1.0, 0.0, 0.0]))
    a.beam(p0, p1, thick, thick, wood, frame, side=tuple(side / np.linalg.norm(side)), corner=thick * 0.3, corner_points=2, sway=0.03, relief=0.06,
           **more)


def pole_fence(a, posts, rails, thick, wood, frame, grime=None):
    """A fence of poles: `posts` and `rails` each a list of (from, to), as measured where it stands. The posts' feet go a little into the ground."""
    rng = np.random.default_rng(a.seed * 173 + a.count)
    for p0, p1 in posts:
        low, high = (p0, p1) if p0[2] < p1[2] else (p1, p0)
        low = np.asarray(low, dtype=float) - (np.asarray(high, dtype=float) - np.asarray(low, dtype=float)) * 0.06
        pole(a, low, high, thick, wood, frame, caps=(False, True), grime=grime, dark=float(rng.uniform(0.88, 1.05)))
    for p0, p1 in rails:
        pole(a, p0, p1, thick * 0.9, wood, frame, grime=grime, dark=float(rng.uniform(0.88, 1.05)))


def board_leaf(a, hinge, end, tall, wood, frame, face, boards=8, ledges=(0.3, 0.8), stile=0.0, tops=None, grime=None):
    """A leaf of upright boards from `hinge` to `end` (both at its foot), `tall` high, on two ledges across its `face` side at those
    shares of its height: a gate's leaf, a fence's panel. `stile` is the size of an upright at its free end, if it has one; `tops`
    (the height at the hinge, at the end) slants its top: past the nearest level the lean model is one slab of its middle height."""
    hinge, end, face = np.asarray(hinge, dtype=float), np.asarray(end, dtype=float), np.asarray(face, dtype=float)
    run = np.linalg.norm(end - hinge)
    along = (end - hinge) / run
    face = face - along * (face @ along)
    face = face / np.linalg.norm(face)
    width = run / boards
    lengths = [tops[0] + (tops[1] - tops[0]) * (k + 0.5) / boards - 0.3 for k in range(boards)] if tops else None
    tall_ = (tops[0] + tops[1]) / 2 if tops else tall
    planks(a, hinge + UP * 0.2, along, UP, tall_ - 0.3, boards, width, 0.6, wood, frame, lengths=lengths, caps=(False, True), grime=grime)
    low_top = min(tops) if tops else tall
    for share in ledges:
        at = hinge + face * 0.55 + UP * (low_top * share)
        a.beam(at + along * 0.4, at + along * (run - 0.4), 1.6, 0.5, wood, frame, side=(0, 0, 1), corner=0.08, corner_points=1, sway=0.004, relief=0.05,
               flat=True, grime=grime, dark=0.9, low=a.level == 0)
    if stile:
        a.beam(end + along * stile * 0.3, end + along * stile * 0.3 + UP * tall, stile, stile, wood, frame, side=tuple(along), corner=0.1, corner_points=1,
               sway=0.004, relief=0.05, flat=True, grime=grime, low=a.level < 2)
