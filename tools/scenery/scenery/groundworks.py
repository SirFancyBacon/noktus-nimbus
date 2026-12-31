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


GROUND = 10.0                       # the mound's top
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


def norune_plot(a, step_stone, tread_stone, pole_wood, panel_wood, frame='dodai', fence='dodai'):
    """A Norune house's plot, the same under each of them: the mound with the game's grass on it, the stone steps up its front
    (the frame `frame`), and the pole fence and the gate (the frame `fence`, which some houses name by itself): a post each
    side of the steps' head, a short panel from it to the fence, its leaf swung open inwards."""
    # The mound: a flat top and a sloping rim, the game's grass picture laid over it from above, mirrored about the middle as the game lays it.
    lay = lambda x, y: (1.0 - abs(x) / 133.3, (y + 93.0) / 185.0)
    count = len(MOUND_TOP)
    for k in range(count):
        t0, t1, f0, f1 = MOUND_TOP[k], MOUND_TOP[(k + 1) % count], MOUND_FOOT[k], MOUND_FOOT[(k + 1) % count]
        a.game_face(frame, [(0.0, 0.0, GROUND), (*t0, GROUND), (*t1, GROUND)], [lay(0, 0), lay(*t0), lay(*t1)], 'e01t03')        # the top flat, the rim rounded
        a.game_face(frame, [(*f0, 0.0), (*f1, 0.0), (*t1, GROUND), (*t0, GROUND)], [lay(*f0), lay(*f1), lay(*t1), lay(*t0)], 'e01t03', smooth=True)
    # The steps: four treads 50 across to 10.5 up, the first riser 95.5 before the middle.
    stone_steps(a, (0.0, -95.5, 0.0), (0.0, 1.0, 0.0), 50.0, 4, 10.5 / 4, 4.5, tread_stone, frame, landing=6.4, cheek_stone=step_stone)
    with a.near(1):                  # the furthest level keeps the mound, the steps and the gate's boards
        pole_fence(a, [((x0, y0, GROUND), head) for (x0, y0, _), head in FENCE_POSTS], FENCE_RAILS, 1.8, pole_wood, fence, grime=GROUND + 5.0)
    for sign, post, fence_post, leaf_end in ((-1, (-21.1, -61.4), (-31.4, -60.0), (-34.7, -47.3)), (1, (21.2, -61.2), (31.4, -60.1), (38.7, -52.5))):
        foot = np.array([post[0], post[1], GROUND])
        a.beam(foot - (0, 0, 0.5), foot + (0, 0, 12.0), 2.2, 2.2, panel_wood, fence, side=(1, 0, 0), corner=0.2, corner_points=1, sway=0.006, relief=0.05,
               flat=True, caps=(False, True), grime=GROUND + 5.0)
        outwards = (0.0, -1.0, 0.0)
        board_leaf(a, foot + (sign * 1.2, 0.2, 0), (fence_post[0] - sign * 1.0, fence_post[1], GROUND), 8.0, panel_wood, fence, outwards, boards=4,
                   tops=(8.0, 5.0), grime=GROUND + 5.0)
        board_leaf(a, foot + (sign * 0.3, 1.3, 0), (leaf_end[0], leaf_end[1], GROUND), 10.0, panel_wood, fence, outwards, boards=8, stile=1.0,
                   grime=GROUND + 5.0)
