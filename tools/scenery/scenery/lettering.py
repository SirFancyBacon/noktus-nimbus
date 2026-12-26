"""The painted signs' symbols, drawn anew: each a few brush strokes typed by hand, rasterised at any size.

The marks on the game's signs are decoration, not writing: there is no alphabet to set text in. Each symbol is painted with a
broad brush in a round, heavy hand: thick down strokes and thin cross strokes, chisel ends, small flags ("hat brims") and
flicked feet, every symbol its own colour with a dark line round it, and the paint worn off in streaks. This file holds the
twelve symbols of Norune's entrance sign (five large in the upper row, seven small in the lower), each typed by eye beside an
enlargement of the game's. Nothing here reads the game's data, and no
picture of the game's is in this file.

Units. One unit is one texel of the game's sign, so a large symbol is about 14 units tall and a sign of 128 by 64 units is laid
out in the numbers one reads off an enlargement. A symbol's strokes are measured from its own corner, x to the right and y down.

    masks = lettering.sign(lettering.NORUNE_GATE, 1024)   # the gate's symbols, placed as the game's, 1024 pixels wide
    masks['fill'], masks['outline'], masks['worn']        # float arrays (rows, columns), 0 to 1
    masks['colour']                                       # (rows, columns, 3): each symbol's own colour under its ink

`render` does the same for symbols placed by hand. Numpy only (the preview at the bottom of the file also needs Pillow).
"""
import math

import numpy as np

# ------------------------------------------------------------------------------------------------------------------ glyphs

NIB_ANGLE = 30.0      # the brush's flat edge, in degrees above the horizontal, rising to the right
NIB_ROUND = 0.45      # the brush's own thickness: half of the thinnest stroke, and how round a stroke's corners are, in units


def ring(cx, cy, rx, ry, lean=0.0, steps=24):
    """A closed oval as a run of points; `lean` pushes its top to the right and its bottom to the left by that many units."""
    points = []
    for i in range(steps + 1):
        a = 2 * math.pi * i / steps
        y = ry * math.sin(a)
        points.append((cx + rx * math.cos(a) - lean * y / ry, cy + y))
    return points


class Glyph:
    """A symbol: how wide it is, its strokes, and its dots as (x, y, radius).

    A stroke is (width, points): the brush's flat edge is `width` units long and is dragged along the points without turning,
    so a stroke across the edge is thick and one along it is thin. (width, points, angle) holds the brush at another angle.
    """

    def __init__(self, advance, strokes, dots=()):
        self.advance = advance
        self.strokes = strokes
        self.dots = dots


GLYPHS = {
    # ---- The upper row's five large symbols. Their feet stand at about y = 14.
    # First and fifth, green: a leaning one-storey a painted solid: a brim at the upper left, a stem on the right with a flicked
    # foot. One drawing serves both.
    'top1': Glyph(19, [
        (2.6, [(0.4, 4.2), (4.4, 3.2)]),                                                   # the brim
        (3.4, [(13.6, 2.2), (10.2, 0.9), (6.8, 2.0), (4.6, 5.6), (4.0, 9.6), (5.0, 13.2), (7.0, 14.2),
               (9.8, 12.6), (13.0, 8.6)]),                                                 # the bowl, leaning
        (4.4, [(8.4, 4.6), (10.6, 8.4)]),                                                  # the bowl is painted solid
        (3.6, [(14.3, 1.6), (14.6, 11.2)]),                                                # the stem on the right
        (2.4, [(14.6, 11.2), (16.2, 13.2), (18.4, 13.4)]),                                 # its flicked foot
    ]),
    # Second, red: an O with a slash through it from beyond its top right, a brim at its upper left, a serif at its lower right.
    'top2': Glyph(19, [
        (3.4, ring(9.0, 9.2, 6.9, 6.0)),                                                   # the bowl
        (3.0, [(17.6, 1.5), (12.6, 2.4), (10.2, 5.5), (8.6, 10.0), (7.4, 15.0)]),          # the slash
        (2.2, [(0.6, 1.8), (3.6, 1.4)]),                                                   # the brim
        (2.2, [(14.4, 13.0), (17.0, 14.2)]),                                               # the serif
    ]),
    # Third, red: like a 1: an upright stem on a wide foot, a flag rising to its head from the left.
    'top3': Glyph(14, [
        (2.6, [(1.0, 3.4), (5.0, 2.2), (7.4, 1.2)]),                                       # the flag
        (3.2, [(8.4, 1.4), (8.4, 13.6)]),                                                  # the stem
        (2.6, [(0.8, 15.4), (4.0, 14.6), (8.4, 14.0), (11.0, 14.6), (13.8, 15.4)]),        # the foot
    ]),
    # Fourth, red: like a 0: a small closed oval with a small eye, standing high beside the third's head and touching its stem.
    'top4': Glyph(11, [
        (3.2, ring(5.3, 5.0, 3.0, 3.2, lean=0.3), 15.0),                                   # the oval
    ]),
    # ---- The lower row's seven small symbols. Tall ones start at y = 0, the others at about y = 5, all stand at about y = 14.
    # First, red: two arms that cross: the thick one runs on along the foot, the thin one a little past the crossing; a brim.
    'low1': Glyph(16, [
        (1.6, [(1.5, 8.6), (4.4, 7.6)]),                                                   # the brim
        (2.8, [(4.6, 6.2), (8.6, 12.2), (11.6, 13.0), (14.4, 12.9)]),                      # the thick arm, and on to the right
        (2.6, [(12.7, 6.4), (11.4, 8.8), (9.4, 11.4), (7.8, 14.0)]),                       # the thin arm, through the crossing
    ]),
    # Second, blue: a leaning stem with a serifed foot, a bar across it rising a little to the right, a mark over the bar, a spur.
    'low2': Glyph(9, [
        (1.0, [(0.5, 4.8), (4.0, 4.2), (8.0, 3.3)], 75.0),                                 # the bar
        (1.5, [(4.7, 2.6), (4.5, 8.0), (5.4, 12.4)]),                                      # the stem
        (1.3, [(4.9, 1.5), (6.0, 1.1)]),                                                   # the mark over the bar
        (1.6, [(1.3, 7.5), (3.5, 6.9)]),                                                   # the spur
        (1.2, [(3.5, 13.0), (6.4, 12.8)], 75.0),                                           # the foot
    ]),
    # Third, red: a stem with a head to the right, a foot turned up at its end, a dot beside it.
    'low3': Glyph(12, [
        (2.6, [(2.8, 1.0), (7.0, 1.8)]),                                                   # the head
        (3.0, [(5.0, 1.5), (5.0, 13.0)]),                                                  # the stem
        (2.6, [(1.7, 13.9), (5.0, 13.4), (8.6, 13.8), (10.0, 12.2)]),                      # the foot
    ], dots=[(8.9, 8.6, 0.9)]),
    # Fourth, red: its twin, the head heavier and hooked down on the left, the stem a little to the right.
    'low4': Glyph(12, [
        (2.6, [(2.3, 3.2), (2.5, 1.8), (5.0, 1.2), (7.5, 2.0)]),                           # the head and its hook
        (3.0, [(5.6, 1.5), (5.6, 13.0)]),                                                  # the stem
        (2.8, [(1.9, 13.8), (5.6, 13.4), (9.0, 13.8), (10.4, 12.0)]),                      # the foot
    ], dots=[(9.1, 8.2, 0.9)]),
    # Fifth, red: a short stem on the left, a round bowl with a slanted mark in it, a tail.
    'low5': Glyph(14, [
        (2.4, [(2.4, 4.4), (2.8, 11.0)]),                                                  # the stem
        (2.4, ring(7.6, 10.6, 4.9, 3.3)),                                                  # the bowl
        (1.6, [(5.6, 11.6), (9.4, 9.4)]),                                                  # the mark inside it
        (1.8, [(11.4, 13.2), (13.4, 13.4)]),                                               # the tail
    ]),
    # Sixth, blue: two loops, one on the other, an ear thrown up to the right from between them, a tail.
    'low6': Glyph(13, [
        (2.0, ring(4.5, 5.0, 3.3, 2.8)),                                                   # upper loop
        (2.0, ring(5.0, 11.5, 3.0, 2.1)),                                                  # lower loop
        (2.4, [(5.0, 8.2), (11.6, 3.4)], 120.0),                                           # the ear
        (1.8, [(8.0, 11.6), (10.8, 10.8)]),                                                # the tail
    ], dots=[(11.6, 3.0, 1.2)]),
    # Seventh, red: a round eye over a bar, a back and a leg below.
    'low7': Glyph(12, [
        (2.2, ring(5.0, 7.5, 3.3, 2.3)),                                                   # the eye
        (2.4, [(2.0, 7.0), (2.5, 14.5)]),                                                  # the back
        (2.2, [(2.0, 10.6), (10.0, 10.0)]),                                                 # the bar
        (2.6, [(7.0, 10.5), (9.6, 14.6)]),                                                 # the leg
        (2.0, [(2.5, 14.6), (5.2, 14.0)]),                                                 # the foot
    ]),
}
GLYPHS['top5'] = GLYPHS['top1']

GLYPH_HEIGHT = 17.0   # the tallest symbol's box, in units

# The symbols' colours as painted (sRGB, 0 to 255), chosen by eye: the fresh paint, a little lighter than the worn sign's average.
COLOURS = {
    'red': (88, 12, 8),
    'green': (18, 60, 16),
    'blue': (24, 62, 112),
    'outline': (24, 12, 6),
}

# Norune's entrance sign: 128 by 64 units. Each symbol: its glyph, where the game's stands (its corner), its colour, how worn its
# paint is (0 to 1) and, if not along the planks' grain, which way the wear runs ('grain', degrees above it, rising to the right).
# The green ones have lost the most.
NORUNE_GATE = {
    'size': (128, 64),
    'symbols': [
        {'glyph': 'top1', 'at': (24.0, 17.0), 'colour': 'green', 'wear': 0.5},
        {'glyph': 'top2', 'at': (46.0, 12.0), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'top3', 'at': (63.0, 17.0), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'top4', 'at': (73.0, 17.0), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'top5', 'at': (84.0, 16.0), 'colour': 'green', 'wear': 0.5},
        {'glyph': 'low1', 'at': (18.0, 35.0), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'low2', 'at': (35.0, 33.0), 'colour': 'blue', 'wear': 0.25},
        {'glyph': 'low3', 'at': (46.0, 35.0), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'low4', 'at': (58.5, 35.5), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'low5', 'at': (71.0, 35.0), 'colour': 'red', 'wear': 0.2},
        {'glyph': 'low6', 'at': (86.0, 33.0), 'colour': 'blue', 'wear': 0.25},
        {'glyph': 'low7', 'at': (99.0, 35.0), 'colour': 'red', 'wear': 0.2},
    ],
}

# ------------------------------------------------------------------------------------------------------------- rasterising

OUTLINE = 0.7         # the dark line round a symbol, in units
WEAR = 0.2            # how worn a symbol is when its placement doesn't say
WORN_EDGE = 1.2       # paint within this of a symbol's edge wears soonest, in units


def _cross(ax, ay, bx, by):
    return ax * by - ay * bx


def _point_segment(px, py, ax, ay, bx, by):
    """How far each point (px, py) is from the segment a to b."""
    dx, dy = bx - ax, by - ay
    length2 = dx * dx + dy * dy
    if length2 == 0.0:
        return np.hypot(px - ax, py - ay)
    t = np.clip(((px - ax) * dx + (py - ay) * dy) / length2, 0.0, 1.0)
    return np.hypot(px - (ax + t * dx), py - (ay + t * dy))


def _brush_distance(px, py, ax, ay, bx, by, nx, ny):
    """How far each point is outside the mark a flat brush edge (the vector n, centred on the path) leaves dragged from a to b:
    a parallelogram. Negative inside, by the depth."""
    hx, hy = nx / 2, ny / 2
    dx, dy = bx - ax, by - ay
    # Outside, the distance between two segments: the path, and the brush edge laid through the point.
    d = np.minimum(_point_segment(px - hx, py - hy, ax, ay, bx, by), _point_segment(px + hx, py + hy, ax, ay, bx, by))
    d = np.minimum(d, _point_segment(ax - px, ay - py, -hx, -hy, hx, hy))
    d = np.minimum(d, _point_segment(bx - px, by - py, -hx, -hy, hx, hy))
    area = _cross(dx, dy, nx, ny)
    if abs(area) < 1e-9:
        return d                                           # the brush moved along its own edge: a line, nothing inside
    # Inside, the depth: the point as (t along the path, s along the edge), each side's distance from its share of the area.
    t = _cross(px - ax, py - ay, nx, ny) / area
    s = _cross(dx, dy, px - ax, py - ay) / area
    depth = np.minimum(np.minimum(t, 1.0 - t) * abs(area) / math.hypot(nx, ny), (0.5 - np.abs(s)) * abs(area) / math.hypot(dx, dy))
    return np.where(depth > 0.0, -depth, d)


def glyph_distance(char, x, y):
    """How far each point (x, y), in the glyph's own units, lies outside the symbol's ink: negative inside it."""
    glyph = GLYPHS[char]
    d = np.full(np.shape(x), np.inf)
    for stroke in glyph.strokes:
        width, points = stroke[:2]
        angle = math.radians(stroke[2] if len(stroke) > 2 else NIB_ANGLE)
        nx, ny = width * math.cos(angle), -width * math.sin(angle)      # y runs down, so a rising edge has a negative y
        for (ax, ay), (bx, by) in zip(points[:-1], points[1:]):
            d = np.minimum(d, _brush_distance(x, y, ax, ay, bx, by, nx, ny) - NIB_ROUND)
    for cx, cy, r in glyph.dots:
        d = np.minimum(d, np.hypot(x - cx, y - cy) - r)
    return d


def _coverage(distance, scale):
    """Ink's share of each pixel from its distance to the ink's edge (units), at `scale` pixels to the unit."""
    return np.clip(0.5 - distance * scale, 0.0, 1.0)


_LATTICE = np.random.default_rng(1998).random((64, 64))


def _noise(x, y, cell_x, cell_y):
    """Smooth random values, 0 to 1, over cells of the given size in units; the same wherever and however finely it is asked."""
    u, v = x / cell_x, y / cell_y
    iu, iv = np.floor(u).astype(int), np.floor(v).astype(int)
    fu, fv = u - iu, v - iv
    fu, fv = fu * fu * (3 - 2 * fu), fv * fv * (3 - 2 * fv)
    a, b = _LATTICE[iv % 64, iu % 64], _LATTICE[iv % 64, (iu + 1) % 64]
    c, e = _LATTICE[(iv + 1) % 64, iu % 64], _LATTICE[(iv + 1) % 64, (iu + 1) % 64]
    return (a + (b - a) * fu) * (1 - fv) + (c + (e - c) * fu) * fv


def worn_paint(x, y, distance, amount, grain=0.0):
    """Where a symbol's paint has come off, 0 to 1, at points (x, y) of the sign in units: uneven streaks with smaller breaks
    among them, soonest near the symbol's edge. `distance` is the symbol's own (negative inside); `amount` is 0 for fresh paint,
    1 for nearly none left; the streaks run `grain` degrees above the planks' grain (the sign's width), rising to the right."""
    c, s = math.cos(math.radians(grain)), math.sin(math.radians(grain))
    along, across = x * c - y * s, x * s + y * c
    streaks = 0.6 * _noise(along, across, 6.0, 0.8) + 0.4 * _noise(along + 31.0, across + 17.0, 2.2, 0.5)
    edge = np.clip(1.0 + distance / WORN_EDGE, 0.0, 1.0)
    level = 0.80 - 0.42 * np.clip(amount + 0.25 * edge, 0.0, 1.0)
    return np.clip((streaks - level) / 0.05, 0.0, 1.0)


def render(symbols, width, height, scale, outline=OUTLINE, bold=0.0):
    """Masks of symbols placed by hand. `symbols` is a list of dicts: 'glyph' (a key of GLYPHS) and 'at' (its corner, in units),
    and if wanted 'colour' (a key of COLOURS), 'wear' (0 to 1) and 'grain' (the wear's direction, degrees above the planks').
    `scale` is pixels to the unit; `bold` thickens every stroke by that much each side, in units. Returns a dict of float arrays (height, width), 0 to 1:

    fill     the symbols' ink, as painted
    outline  the dark line round the ink, outside it
    worn     where the paint has since come off and the board shows (inside the fill)
    colour   (height, width, 3), 0 to 1 sRGB: each symbol's own colour over its ink and outline, black elsewhere
    """
    fill = np.zeros((height, width))
    line = np.zeros((height, width))
    worn = np.zeros((height, width))
    colour = np.zeros((height, width, 3))
    reach = outline + 1.0
    for symbol in symbols:
        glyph = GLYPHS[symbol['glyph']]
        ox, oy = symbol['at']
        # Only the pixels the glyph can reach: its box, with room for tails and the outline.
        x0 = max(int((ox - 3.0 - reach) * scale), 0)
        x1 = min(int((ox + glyph.advance + 3.0 + reach) * scale) + 1, width)
        y0 = max(int((oy - 3.0 - reach) * scale), 0)
        y1 = min(int((oy + GLYPH_HEIGHT + 3.0 + reach) * scale) + 1, height)
        if x0 >= x1 or y0 >= y1:
            continue
        ys, xs = np.mgrid[y0:y1, x0:x1]
        sx, sy = (xs + 0.5) / scale, (ys + 0.5) / scale
        d = glyph_distance(symbol['glyph'], sx - ox, sy - oy) - bold
        ink = _coverage(d, scale)
        halo = _coverage(d - outline, scale)
        box = (slice(y0, y1), slice(x0, x1))
        # A symbol's own line is drawn over whatever it touches, so two that stand against each other (the top row's third and
        # fourth) stay two: the line between them isn't lost in their joined ink.
        own_line = np.clip(halo - ink, 0.0, 1.0)
        fill[box] = np.maximum(fill[box] * (1.0 - own_line), ink)
        worn[box] = worn[box] * (1.0 - own_line) * (1.0 - ink)   # fresh paint over an earlier symbol's wear
        line[box] = np.maximum(line[box] * (1.0 - ink), own_line)
        worn[box] = np.maximum(worn[box], ink * worn_paint(sx, sy, d, symbol.get('wear', WEAR), symbol.get('grain', 0.0)))
        if 'colour' in symbol:
            rgb = np.array(COLOURS[symbol['colour']]) / 255.0
            colour[box] = np.where(halo[..., None] > 0.0, rgb, colour[box])
    return {'fill': fill, 'outline': line, 'worn': worn, 'colour': colour}


def sign(description, width, outline=OUTLINE, bold=0.0):
    """Masks of a whole sign's symbols (`NORUNE_GATE`), `width` pixels wide, each where the game's stands."""
    units_w, units_h = description['size']
    scale = width / units_w
    return render(description['symbols'], width, int(round(units_h * scale)), scale, outline, bold)


def paint(masks, ground=(200, 160, 90)):
    """A flat picture of the symbols for looking at: their colours, outlined, on a plain ground, the worn places showing
    the ground stained dark. 0 to 255."""
    out = np.empty(masks['fill'].shape + (3,))
    out[:] = np.array(ground) / 255.0
    dark = np.array(COLOURS['outline']) / 255.0
    bare = 0.2 * np.array(ground) / 255.0 + 0.8 * dark
    body = masks['colour'] if masks['colour'].any() else np.broadcast_to(np.array(COLOURS['red']) / 255.0, out.shape)
    a = np.clip(masks['fill'] + masks['outline'], 0.0, 1.0)[..., None]
    out = out * (1 - a) + dark * a
    out = out * (1 - masks['fill'][..., None]) + body * masks['fill'][..., None]
    out = out * (1 - masks['worn'][..., None]) + bare * masks['worn'][..., None]
    return (np.clip(out, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


if __name__ == '__main__':
    import sys

    from PIL import Image

    Image.fromarray(paint(sign(NORUNE_GATE, 1024))).save(sys.argv[1] if len(sys.argv) > 1 else 'lettering_preview.png')
