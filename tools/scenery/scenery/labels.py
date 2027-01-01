"""Paintings of our own for Norune's yard props, each drawn after the game's at a size the game's never had: the label on
Claude's crates (a prawn on a blue ground), and the bands painted round the Hag's pots."""
import numpy as np


def _step(low, high, x):
    t = np.clip((x - low) / (high - low), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def _cloud(x, y, cell, seed, octaves=4):
    """Soft noise over the picture, 0 to 1."""
    rng = np.random.default_rng(seed)
    total, weight = np.zeros_like(x), 0.0
    for octave in range(octaves):
        size = max(2, int(round(1.0 / cell * 2 ** octave)) + 1)
        grid = rng.uniform(0, 1, (size + 1, size + 1))
        gx, gy = x * (size - 1), y * (size - 1)
        ix, iy = np.clip(gx.astype(int), 0, size - 1), np.clip(gy.astype(int), 0, size - 1)
        fx, fy = _step(0, 1, gx - ix), _step(0, 1, gy - iy)
        value = (grid[iy, ix] * (1 - fx) + grid[iy, ix + 1] * fx) * (1 - fy) + (grid[iy + 1, ix] * (1 - fx) + grid[iy + 1, ix + 1] * fx) * fy
        total, weight = total + value / 2 ** octave, weight + 1 / 2 ** octave
    return total / weight


def _stroke(x, y, p, q):
    """How far each point lies from the line from p to q."""
    px, py, qx, qy = *p, *q
    dx, dy = qx - px, qy - py
    t = np.clip(((x - px) * dx + (y - py) * dy) / (dx * dx + dy * dy), 0.0, 1.0)
    return np.hypot(x - px - dx * t, y - py - dy * t)


def _taper(x, y, p, q, first, last):
    """How far each point lies outside a stroke from p to q whose half width runs from `first` to `last` (under 0 inside)."""
    px, py, qx, qy = *p, *q
    dx, dy = qx - px, qy - py
    t = np.clip(((x - px) * dx + (y - py) * dy) / (dx * dx + dy * dy), 0.0, 1.0)
    return np.hypot(x - px - dx * t, y - py - dy * t) - (first + (last - first) * t)


def _arc(x, y, centre, radius, first, last):
    """How far each point lies from an arc of a circle, from angle `first` to `last` in degrees (anticlockwise, first < last),
    and its share of the way along the arc (0 at and past `first`, 1 at and past `last`)."""
    dx, dy = x - centre[0], y - centre[1]
    angle = (np.degrees(np.arctan2(dy, dx)) - first) % 360.0
    span = last - first
    inside = angle <= span
    nearer = np.where(angle - span < 360.0 - angle, last, first)             # outside the arc: its nearer end
    ex, ey = centre[0] + radius * np.cos(np.radians(nearer)), centre[1] + radius * np.sin(np.radians(nearer))
    return np.where(inside, np.abs(np.hypot(dx, dy) - radius), np.hypot(x - ex, y - ey)), np.where(inside, angle / span, (nearer == last) * 1.0)


def prawn_label(size=512, seed=3):
    """The crates' label, 1.78 times as wide as it is high (`size`): a paper label pasted on the slats, printed with a
    prawn's shape in one yellow, as a stencil leaves it, on a blue ground: its curled back cut across at the joints, its tail's fan, its legs, its head with the eye
    left blue, and two feelers arched up from it. Returns its colour (encoded as the file holds it), normal and
    occlusion-roughness-metal pictures, top row first."""
    wide = int(round(size * 1.78))
    ys, xs = np.mgrid[0:size, 0:wide]
    x, y = (xs + 0.5) / size, 1.0 - (ys + 0.5) / size                      # x runs 0 to 1.78, y 0 to 1 upwards
    soft = 1.5 / size
    grain = _cloud(x / 1.78, y, 0.06, seed)
    at = lambda angle, reach: (centre[0] + reach * np.cos(np.radians(angle)), centre[1] + reach * np.sin(np.radians(angle)))
    whole, shrink = (x, y), 0.86                                              # the prawn drawn a little smaller, clear of the margin
    x, y = (x - 0.89) / shrink + 0.89, (y - 0.5) / shrink + 0.5
    # The back: a broad arc from the head, at the left, over to the tail, at the right, narrowing as it goes; the stencil's
    # bridges leave the joints across it blue.
    centre, radius = (1.0, 0.04), 0.6
    away, along = _arc(x, y, centre, radius, 24.0, 150.0)
    along = 1 - along                                                        # 0 at the head, 1 at the tail
    shape = away - (0.15 - 0.1 * along)                                      # under 0 inside the prawn
    for k in range(6):
        cut = _stroke(x, y, at(118.0 - 14.0 * k, radius - 0.2), at(121.0 - 14.0 * k, radius + 0.2))
        shape = np.maximum(shape, 0.01 - cut)
    # The tail's fan: three blades widening from the back's end.
    end = at(24.0, radius)
    for lean in (-34.0, -66.0, -98.0):
        tip = (end[0] + 0.2 * np.cos(np.radians(lean)), end[1] + 0.2 * np.sin(np.radians(lean)))
        shape = np.minimum(shape, _taper(x, y, end, tip, 0.05, 0.05))
    # The legs: five walking legs under the head's end, bent forward, and the short swimming legs behind them.
    for k in range(5):
        root, knee = at(141.0 - 7.0 * k, radius - 0.1), at(146.0 - 7.0 * k, radius - 0.22)
        foot = (knee[0] - 0.075, knee[1] - 0.09)
        shape = np.minimum(shape, np.minimum(_stroke(x, y, root, knee), _stroke(x, y, knee, foot)) - 0.011)
    for k in range(5):
        root, tip = at(96.0 - 12.0 * k, radius - 0.06), at(102.0 - 12.0 * k, radius - 0.17 + 0.012 * k)
        shape = np.minimum(shape, _taper(x, y, root, tip, 0.03, 0.012))
    # The head: the back's thick end drawn out to a beak, the eye left blue, and two feelers arched up from it.
    brow, beak = at(150.0, radius), at(171.0, radius + 0.17)
    shape = np.minimum(shape, _taper(x, y, brow, beak, 0.15, 0.004))
    eye = at(156.0, radius + 0.02)
    shape = np.maximum(shape, 0.03 - np.hypot(x - eye[0], y - eye[1]))
    front = at(163.0, radius + 0.1)
    for bend, tip in (((0.08, 0.62), (0.44, 0.9)), ((0.24, 0.5), (0.07, 0.5))):
        last = front
        for k in range(1, 25):                                               # a curve up from the head and back, in short strokes
            t = k / 24.0
            point = tuple((1 - t) ** 2 * front[i] + 2 * t * (1 - t) * bend[i] + t * t * tip[i] for i in (0, 1))
            shape = np.minimum(shape, _stroke(x, y, last, point) - 0.011)
            last = point
    shape, (x, y) = shape * shrink, whole
    # A paper label, printed and pasted over the crate's slats: a bare margin round the blue print, the inks soaked in and
    # faded, the paper sunk a little into the two gaps between the slats behind it and rubbed there, creased, and stained.
    fibre = _cloud(np.abs((x / 1.78 * 1.5) % 2.0 - 1.0), y, 0.012, seed + 2, 3)
    blotch = _cloud(x / 1.78, y, 0.25, seed + 7, 3)
    edge = np.minimum(np.minimum(x, 1.78 - x), np.minimum(y, 1 - y))
    printed = _step(0.05, 0.05 + soft * 2, edge + 0.006 * (grain - 0.5))
    gaps = np.maximum(1 - _step(0.012, 0.04, np.abs(y - 0.15 + 0.01 * (blotch - 0.5))), 1 - _step(0.012, 0.04, np.abs(y - 0.85 + 0.01 * (blotch - 0.5))))
    crease = 1 - _step(0.0, 0.012, np.abs(_cloud(x / 1.78, y, 0.3, seed + 11, 2) - 0.5) * 0.6)
    worn = np.clip(_step(0.6, 0.9, _cloud(x / 1.78, y, 0.035, seed + 5)) * 0.55 + gaps * 0.45 + crease * 0.25 + (1 - _step(0.0, 0.03, edge - 0.05)) * 0.3, 0.0, 0.9)
    paper = np.array([196, 182, 146]) / 255.0 * (0.88 + 0.16 * fibre[..., None] + 0.08 * (grain[..., None] - 0.5))
    blue = np.array([40, 82, 158]) / 255.0 * (0.84 + 0.3 * grain[..., None])
    yellow = np.array([216, 170, 62]) / 255.0 * (0.88 + 0.2 * grain[..., None])
    ink = blue + (yellow - blue) * (1 - _step(-soft, soft, shape))[..., None]
    picture = paper + (ink - paper) * (printed * (1 - worn) * (0.86 + 0.14 * fibre))[..., None]
    stain = _step(0.5, 0.85, blotch) * 0.3 + (1 - _step(0.0, 0.12, edge)) * 0.22 + gaps * 0.12
    picture = picture * (1 - stain[..., None] * (1 - np.array([0.62, 0.5, 0.36])))
    height = -0.6 * gaps - 0.35 * crease + 0.12 * fibre
    slope_x = np.gradient(height, axis=1) * size / 40.0
    slope_y = -np.gradient(height, axis=0) * size / 40.0                     # rows run downwards, the picture's y upwards
    normal = np.dstack([-slope_x, -slope_y, np.ones_like(height)])
    normal = normal / np.linalg.norm(normal, axis=2, keepdims=True) * 0.5 + 0.5
    material = np.ones((size, wide, 3)) * np.array([1.0, 0.9, 0.0])
    material[..., 0] -= 0.35 * gaps + 0.2 * crease
    material[..., 1] += 0.06 * worn
    return picture, normal, material


def pot_bands(around, height, repeats=4):
    """How much of the Hag's pots' painting lies at a place on a pot: `around` its share of the way round (0 to 1), `height`
    its share of the pot's height. Returns (slate, maroon), each 0 to 1: the slate fans and curls of the shoulder and the
    foot, and the maroon lattice between two lines round the belly."""
    u = (around * repeats) % 1.0 - 0.5                                       # across one repeat, its middle at 0
    wide = 0.012
    line = lambda distance, half=wide: 1 - _step(half, half + 0.012, distance)
    slate = np.zeros_like(u)
    # The shoulder: a fan of five strokes rising from a point, a curl over it.
    for lean in (-0.34, -0.17, 0.0, 0.17, 0.34):
        slate = np.maximum(slate, line(_stroke(u, height, (lean * 0.25, 0.6), (lean, 0.78))))
    for side in (-1, 1):
        curl, _ = _arc(u, height, (side * 0.07, 0.86), 0.055, 0.0 if side > 0 else 30.0, 150.0 if side > 0 else 180.0)
        slate = np.maximum(slate, line(curl * 1.0))
    # The foot: a small fan hanging from the lower line.
    for lean in (-0.2, 0.0, 0.2):
        slate = np.maximum(slate, line(_stroke(u, height, (lean * 0.3, 0.2), (lean, 0.1)), 0.01))
    # The belly: two zigzags crossing into a lattice, a dot in each of its diamonds and between them, a line under it.
    zig = np.abs(((around * repeats * 2) % 1.0) - 0.5) * 2.0                 # 0 to 1 and back, twice a repeat
    maroon = np.zeros_like(u)
    for sign in (-1, 1):
        maroon = np.maximum(maroon, line(np.abs(height - (0.41 + sign * 0.1 * (zig * 2 - 1))) * 0.6, 0.011))
    for shift in (0.0, 0.5):                                                # a dot in each diamond and at each crossing's side
        dots = np.hypot((((around * repeats * 2 + shift) % 1.0) - 0.5) * 0.5, height - 0.41)
        slate = np.maximum(slate, line(dots, 0.014 if shift else 0.01))
    slate = np.maximum(slate, line(np.abs(height - 0.27), 0.018))
    maroon = np.maximum(maroon, line(np.abs(height - 0.56), 0.006))
    return slate, maroon
