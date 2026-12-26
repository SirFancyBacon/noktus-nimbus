"""Norune's entrance sign painted whole, at any size: five boards of weathered wood, a yellow field with a toothed edge on a green
border, the sign's twelve symbols (lettering.py), and the stains and wear of years outdoors. A higher-resolution painting of the
game's sign, made from numbers typed here while looking at it; it reads no game data.

The board is 128 by 64 units, as the game's picture of it is texels, x to the right and y down.
"""
import numpy as np

from . import lettering

SIZE = (128.0, 64.0)
SEAMS = (8.5, 20.5, 34.5, 51.5)     # where one board meets the next, down the sign: five boards, of unequal widths
FIELD = (6.5, 7.5, 121.5, 56.5)     # the yellow field's rectangle: left, top, right, bottom
TEETH = (7, 3)                      # the teeth along the field's top and bottom, and along each side
TOOTH = (7.0, 6.0)                  # how far a tooth stands out: top and bottom, sides
BLUNT = 0.8                         # a tooth's tip is cut off at this share of its height: brushed, not ruled to a point
BOLD = 0.3                          # the symbols' strokes a little heavier than drawn, as the game's read from the square
STRAPS = (21.3, 106.7)              # where the two iron plates that carry the sign sit on its top edge: rust runs down from them
PAINT = {                           # sRGB, 0 to 255, by eye from the game's sign: dark and dulled, as old paint outdoors is
    'wood': (112, 92, 60),
    'yellow': (158, 124, 26),
    'pale': (156, 134, 90),         # the board where the paint has gone
    'grey': (104, 100, 90),         # bare wood silvered by weather
    'green': (17, 58, 17),
    'stain': (44, 29, 14),
    'rust': (92, 44, 16),
    'mould': (20, 26, 14),
}


def _srgb_to_linear(c):
    c = np.asarray(c, dtype=np.float64)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def _linear_to_srgb(c):
    c = np.clip(c, 0.0, None)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def _lin(name):
    return _srgb_to_linear(np.array(PAINT[name]) / 255.0)


def _step(lo, hi, x):
    t = np.clip((x - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def cloud(x, y, cell_x, cell_y, seed, octaves=4):
    """Smooth noise over the board, 0 to 1, its cells cell_x by cell_y units: a few octaves of a random lattice."""
    total, weight, amount = np.zeros_like(x), 0.0, 1.0
    for octave in range(octaves):
        lattice = np.random.default_rng(seed + octave).random((97, 89))
        u, v = x / cell_x * 2 ** octave, y / cell_y * 2 ** octave
        i, j = np.floor(u).astype(int), np.floor(v).astype(int)
        fu, fv = u - i, v - j
        fu, fv = fu * fu * (3 - 2 * fu), fv * fv * (3 - 2 * fv)
        at = lambda a, b: lattice[b % 97, a % 89]
        total += amount * ((at(i, j) * (1 - fu) + at(i + 1, j) * fu) * (1 - fv) + (at(i, j + 1) * (1 - fu) + at(i + 1, j + 1) * fu) * fv)
        weight += amount
        amount *= 0.5
    return total / weight


def _sample(picture, u, v):
    """A tiling picture (rows up the grain) read at u across and v along the grain, in tiles, bilinear."""
    n, m = picture.shape[:2]
    a, b = (v % 1.0) * n, (u % 1.0) * m
    a0, b0 = np.floor(a).astype(int) % n, np.floor(b).astype(int) % m
    fa, fb = (a - np.floor(a))[..., None], (b - np.floor(b))[..., None]
    a1, b1 = (a0 + 1) % n, (b0 + 1) % m
    picture = picture if picture.ndim == 3 else picture[..., None]
    return (picture[a0, b0] * (1 - fb) + picture[a0, b1] * fb) * (1 - fa) + (picture[a1, b0] * (1 - fb) + picture[a1, b1] * fb) * fa


def field_edge(x, y):
    """How far inside the yellow field (its rectangle and its teeth) a point lies, in units; below 0 is the green border."""
    left, top, right, bottom = FIELD
    inside = np.minimum(np.minimum(x - left, right - x), np.minimum(y - top, bottom - y))
    across, down = TEETH
    tx = ((x - left) / ((right - left) / across)) % 1.0
    ty = ((y - top) / ((bottom - top) / down)) % 1.0
    rise_x = TOOTH[0] * np.minimum(1.3 * (1 - np.abs(2 * tx - 1)), BLUNT)   # a top or bottom tooth's height above the field's edge, here
    rise_y = TOOTH[1] * np.minimum(1.3 * (1 - np.abs(2 * ty - 1)), BLUNT)
    within_x, within_y = (x > left) & (x < right), (y > top) & (y < bottom)
    teeth = np.full_like(x, -1e3)
    # Over one of the rectangle's sides: inside a tooth by how far below the tooth's slope the point lies (carried on a little
    # way into the field, so no hair of border shows along the field's own edge).
    teeth = np.where(within_x & (y <= (top + bottom) / 2), (rise_x - (top - y)) * 0.7, teeth)
    teeth = np.where(within_x & (y > (top + bottom) / 2), (rise_x - (y - bottom)) * 0.7, teeth)
    teeth = np.where(within_y & (x <= left + 1.0), np.maximum(teeth, (rise_y - (left - x)) * 0.7), teeth)
    teeth = np.where(within_y & (x >= right - 1.0), np.maximum(teeth, (rise_y - (x - right)) * 0.7), teeth)
    return np.maximum(inside, teeth)


def paint(wood_colour, wood_height, width, seed=7):
    """The sign's pictures, `width` pixels wide and half as tall, their first row the board's top: its colour (sRGB, 0 to 1), its
    normal map (glTF's, green up) and its occlusion, roughness and metal. `wood_colour` (sRGB, 0 to 1) and `wood_height` (0 to 1) are
    a tiling wood's pictures, its grain running up their rows; the board's grain runs along it.

    The paint is a film lying on the wood, not a tint of it: it hides the grain, shows the brush's streaks, has cracked finely with
    age and has come away in flakes with crisp edges, the pale board bare where it has gone."""
    if width % 2:
        raise ValueError('the sign is twice as wide as tall: an even width, please')
    height = width // 2
    scale = width / SIZE[0]
    ys, xs = np.mgrid[0:height, 0:width]
    x, y = (xs + 0.5) / scale, (ys + 0.5) / scale

    # The boards: each its own length of the wood, its grain along the sign, a little lighter or darker than its neighbours.
    board = np.searchsorted(np.array(SEAMS), y)
    count = len(SEAMS) + 1
    rng = np.random.default_rng(seed)
    shift_u, shift_v, shade = rng.uniform(0, 1, count)[board], rng.uniform(0, 1, count)[board], rng.uniform(0.9, 1.08, count)[board]
    tile = 26.0                                       # the wood's tile along the sign, in units: its grain bold, as the game paints it
    u, v = y / tile + shift_u, x / tile * 0.55 + shift_v
    grain = _srgb_to_linear(_sample(wood_colour, u, v))
    grain = grain / grain.mean((0, 1))                # the wood's light and dark alone, about 1
    relief = _sample(wood_height, u, v)[..., 0]
    low, high = np.percentile(relief, [5, 95])       # a photograph's height sits where it likes: spread it over 0 to 1
    relief = np.clip((relief - low) / max(high - low, 1e-6), 0.0, 1.0)
    seam = np.min(np.abs(y[..., None] - np.array(SEAMS)), axis=-1)
    gap = 1 - _step(0.0, 0.42, seam)                  # the dark gap between two boards
    wood = _lin('wood') * grain * shade[..., None]
    silver = _step(0.35, 0.7, cloud(x, y, 18.0, 5.0, seed + 140))[..., None]                 # weather greys bare wood, in patches
    bare_board = (_lin('pale') * (1 - 0.7 * silver) + _lin('grey') * 0.7 * silver) * grain ** 0.9 * shade[..., None]

    # Where each paint was laid: a brushed edge, not a ruled one.
    lumpy = (cloud(x, y, 9.0, 3.0, seed + 10) - 0.5) * 2.2 + (cloud(x, y, 1.6, 0.5, seed + 20) - 0.5) * 0.9
    yellow = _step(-0.12, 0.12, field_edge(x, y) + lumpy * 0.55)

    # How likely the paint is to have gone: most in the field's middle, along the grain's proud lines and at the boards' edges.
    left, top, right, bottom = FIELD
    inward = np.clip(np.minimum(np.minimum(x - left, right - x), np.minimum(y - top, bottom - y)), 0.0, None) + lumpy * 0.8
    streaks = cloud(x, y, 22.0, 0.9, seed + 30)
    patches = cloud(x, y, 14.0, 6.0, seed + 40)
    proud = _step(0.45, 0.8, relief)
    at_seam = 1 - _step(0.2, 1.6, seam)
    lost_yellow = np.clip(_step(0.5, 8.0, inward) * (0.45 + 0.5 * patches) + 0.3 * _step(0.5, 0.8, streaks) + 0.15 * proud + 0.3 * at_seam, 0.0, 1.0)
    lost_green = np.clip(0.38 * _step(0.55, 0.85, streaks) + 0.2 * proud + 0.3 * at_seam, 0.0, 1.0)
    lost = np.where(yellow > 0.5, lost_yellow, lost_green)
    # Flakes: the paint is there or it isn't. A fine noise against that likelihood, the edge between kept crisp.
    flakes = cloud(x, y, 2.4, 1.0, seed + 120)
    margin = flakes - (1.0 - 0.72 * lost)
    gone = _step(-0.012, 0.012, margin)
    lip = np.exp(-(margin / 0.03) ** 2) * (1 - gone)   # the film's edge beside a flake: lifted, catching dirt

    # The film itself: the brush's long streaks, thick and thin; fine cracks all through it.
    brush = cloud(x, y, 11.0, 0.32, seed + 110, 3)
    body = (0.84 + 0.32 * brush) * (0.93 + 0.14 * cloud(x, y, 16.0, 7.0, seed + 50))
    crack = 1 - _step(0.004, 0.013, np.abs(cloud(x, y, 1.5, 1.2, seed + 130, 2) - 0.5))
    crack *= _step(0.35, 0.6, cloud(x, y, 12.0, 8.0, seed + 135))     # in some places more than others
    film = (_lin('green') * (1 - yellow[..., None]) + _lin('yellow') * yellow[..., None]) * body[..., None]
    faded = (0.45 * _step(0.4, 0.75, cloud(x, y, 24.0, 10.0, seed + 150)))[..., None]            # sun-bleached: chalky, its colour gone flat
    film = film * (1 - faded) + (film @ np.array([0.2126, 0.7152, 0.0722]))[..., None] * np.array([1.15, 1.1, 0.95]) * faded
    film = film * (1 - 0.55 * crack[..., None]) * (1 - 0.35 * lip[..., None])
    under = bare_board * (1 - yellow[..., None]) * 0.8 + bare_board * yellow[..., None]
    colour = film * (1 - gone[..., None]) + under * gone[..., None]

    # The symbols: a dark line, then thick paint with its own brush marks; where it has flaked the board shows stained dark.
    masks = lettering.sign(lettering.NORUNE_GATE, width, bold=BOLD)
    dark = _srgb_to_linear(np.array(lettering.COLOURS['outline']) / 255.0)
    stroke = cloud(x, y, 2.2, 0.45, seed + 70, 3)
    bristle = cloud(x, y, 6.0, 0.16, seed + 72, 2)                                             # the brush's hairs, dragged along the stroke
    ink = _srgb_to_linear(masks['colour']) * (0.74 + 0.4 * stroke + 0.34 * bristle)[..., None] * (1 - 0.4 * crack[..., None])
    ink = ink * (1 - faded * 0.25) + (ink @ np.array([0.2126, 0.7152, 0.0722]))[..., None] * faded * 0.25   # the symbols' paint has kept its colour better
    line = masks['outline'] * (0.93 + 0.07 * cloud(x, y, 2.0, 2.0, seed + 80))   # blended in linear light, a thin line must be nearly whole to read dark
    colour = colour * (1 - line[..., None]) + dark * line[..., None]
    colour = colour * (1 - masks['fill'][..., None]) + ink * masks['fill'][..., None]
    chipped = _step(0.5, 0.58, masks['worn'] * (0.55 + 0.8 * cloud(x, y, 5.0, 1.4, seed + 75)))
    colour = colour * (1 - chipped[..., None]) + (0.35 * bare_board + 0.65 * dark) * chipped[..., None]

    # Years outdoors. Brown stains in blotches; water run down from each seam and, rusty, from the two iron plates; dirt in the
    # seams and round the sign's edges; mould creeping up from the bottom edge, where it stays damp; fine speckle everywhere.
    blotch = _step(0.46, 0.72, cloud(x, y, 20.0, 9.0, seed + 90)) * 0.7 + _step(0.58, 0.8, cloud(x, y, 5.0, 3.0, seed + 95)) * 0.35
    below = np.min(np.where(y[..., None] > np.array(SEAMS), y[..., None] - np.array(SEAMS), 99.0), axis=-1)
    trickle = _step(0.55, 0.85, cloud(x, y, 1.8, 30.0, seed + 100))
    runs = trickle * (1 - _step(0.0, 11.0, below)) * 0.42
    rim = 1 - _step(0.0, 6.0, np.minimum(np.minimum(x, SIZE[0] - x), np.minimum(y, SIZE[1] - y)))
    speckle = _step(0.7, 0.8, cloud(x, y, 0.7, 0.7, seed + 160, 2)) * 0.3
    dirt = np.clip(0.8 * blotch + runs + 0.4 * rim + 0.6 * (1 - _step(0.3, 3.5, seam)) + speckle, 0.0, 0.9)
    colour = colour * (1 - dirt[..., None]) + colour * _lin('stain') * 3.0 * dirt[..., None]
    from_strap = np.min(np.abs(x[..., None] - np.array(STRAPS)), axis=-1)
    rust = (1 - _step(2.0, 5.5, from_strap + (cloud(x, y, 3.0, 8.0, seed + 170) - 0.5) * 3.0)) * (1 - _step(8.0, 44.0, y)) \
        * (0.35 + 0.65 * _step(0.4, 0.7, cloud(x, y, 1.1, 22.0, seed + 175))) * 0.75
    colour = colour * (1 - rust[..., None]) + (0.45 * colour + 0.55 * _lin('rust') * (0.7 + 0.6 * brush[..., None])) * rust[..., None]
    mould = _step(0.5, 0.75, cloud(x, y, 6.0, 4.0, seed + 180) + 0.5 * _step(40.0, 64.0, y) + 0.25 * rim - 0.25) * 0.38
    colour = colour * (1 - mould[..., None]) + (0.3 * colour + 0.7 * _lin('mould')) * mould[..., None]
    colour = colour * (1 - 0.9 * gap[..., None])

    # The surface: bare wood keeps its relief; the film lies over it, smoothing the grain, a step up at every flake's edge; the
    # symbols' paint is thicker again; cracks and seams are sunk.
    painted = (1 - gone) * (1 - masks['fill']) + masks['fill'] * (1 - chipped)
    thick = 0.22 * (1 - gone) + 0.05 * brush * (1 - gone) + 0.06 * lip + masks['fill'] * (1 - chipped) * (0.2 + 0.06 * stroke)
    surface = relief * (0.9 - 0.55 * painted) + thick - 0.08 * crack * painted - 1.6 * gap
    step = SIZE[0] / width
    dx = (np.roll(surface, -1, axis=1) - np.roll(surface, 1, axis=1)) / (2 * step)
    dy = (np.roll(surface, -1, axis=0) - np.roll(surface, 1, axis=0)) / (2 * step)   # y runs down the picture
    normal = np.stack([-dx * 0.9, dy * 0.9, np.ones_like(dx)], axis=-1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    occlusion = np.clip(1 - 0.75 * gap - 0.25 * (1 - _step(0.2, 0.6, relief)) * (1 - painted) - 0.3 * crack * painted, 0.0, 1.0)
    # Paint keeps some of its sheen; bare, weathered wood has none.
    roughness = np.clip(0.92 - painted * (0.26 + 0.08 * brush) * (1 - faded[..., 0]) - 0.06 * masks['fill'] * (1 - chipped) + 0.12 * dirt + 0.1 * mould, 0.0, 1.0)
    orm = np.stack([occlusion, roughness, np.zeros_like(occlusion)], axis=-1)
    return np.clip(_linear_to_srgb(colour), 0.0, 1.0), normal * 0.5 + 0.5, orm
