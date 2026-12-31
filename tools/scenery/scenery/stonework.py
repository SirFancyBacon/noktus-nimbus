"""Masonry modelled stone by stone for the detailed source: a rubble wall's stones, each a shape of its own bedded in mortar, for
the bake to take its normals, depth and shadow from. The lean model is whatever plain wall stands behind them."""
import math

import numpy as np

from . import kit


def _clip(polygon, point, way):
    """What of a convex polygon lies behind the line through `point` square to `way`."""
    kept, count = [], len(polygon)
    sides = (polygon - point) @ way
    for k in range(count):
        a, b, sa, sb = polygon[k], polygon[(k + 1) % count], sides[k], sides[(k + 1) % count]
        if sa <= 0:
            kept.append(a)
        if (sa < 0) != (sb < 0) and sa != 0 and sb != 0:       # a corner on the line itself is kept as that corner, once
            kept.append(a + (b - a) * sa / (sa - sb))
    return np.array(kept) if len(kept) >= 3 else np.zeros((0, 2))


def _area(polygon):
    x, y = polygon[:, 0], polygon[:, 1]
    return 0.5 * abs(x @ np.roll(y, -1) - y @ np.roll(x, -1)) if len(polygon) >= 3 else 0.0


def _outside(polygon, outline, joint):
    """What of a convex polygon lies outside an outline without hollows (its corners anticlockwise): the pieces, each convex, a
    joint between each and the outline and between one and the next."""
    sides = [(a, np.array([b[1] - a[1], a[0] - b[0]]) / np.linalg.norm(b - a)) for a, b in zip(outline, np.roll(outline, -1, axis=0))]
    within = polygon
    for a, way in sides:                                    # out of an anticlockwise outline
        within = _clip(within, a + way * joint / 2, way) if len(within) else within
    if not len(within):
        return [polygon]                                    # clear of it: left whole
    pieces, rest = [], polygon
    for a, way in sides:
        if not len(rest):
            break
        pieces.append(_clip(rest, a + way * joint / 2, -way))
        rest = _clip(rest, a - way * joint / 2, way)
    return [piece for piece in pieces if len(piece)]


def stop_at(cells, holes, joint, least, width=None):
    """Cells with what lies in `holes` taken out of them: a cell an opening cuts through is left as its pieces round the opening,
    those smaller than `least` dropped. `holes` are each (x0, x1, y0, y1) or an outline's corners, anticlockwise, without
    hollows. `width` is the sheet's, if it joins its two ends."""
    outlines = [np.array([(h[0], h[2]), (h[1], h[2]), (h[1], h[3]), (h[0], h[3])] if np.ndim(h) == 1 else h, dtype=float) for h in holes]
    for outline in outlines:
        for shift in ((0.0, -width, width) if width else (0.0,)):
            cells = [piece for cell in cells for piece in _outside(cell, outline + (shift, 0.0), joint)]
    return [cell for cell in cells if _area(cell) > least]


def rubble_cells(width, height, across, up, joint, seed, wrap=True, holes=(), large=0.18, wrap_up=False):
    """A sheet `width` by `height` parted into rubble stones: each the ground nearer its own middle than any other's (middles on a
    shaken grid about `across` by `up` apart, each row shifted), drawn back `joint` / 2 for the mortar. `wrap` joins the sheet's two
    ends (a tower's wall), `wrap_up` its top and bottom too (a sheet that repeats both ways: a shared wall material). A share `large` of the middles is left out, so their neighbours grow into larger stones. `holes` are what the stones stop at (an opening, a plate on the wall), as `stop_at` takes them. Returns each stone's
    outline, anticlockwise."""
    # Worked out on a sheet stretched upwards until the stones are as tall as wide, then pressed back: flat stones lying in rough courses.
    stretch = across / up
    height, up, joint = height * stretch, across, joint * math.sqrt(stretch)
    holes = [np.array([(h[0], h[2]), (h[1], h[2]), (h[1], h[3]), (h[0], h[3])] if np.ndim(h) == 1 else h, dtype=float) * (1.0, stretch) for h in holes]
    rng = np.random.default_rng(seed)
    columns, rows = max(3, round(width / across)), max(2, round(height / up))
    rows += rows % 2 if wrap_up else 0                       # the rows' shift comes round whole
    dx, dy = width / columns, height / rows
    middles = np.array([((i + 0.5 * (j % 2) + rng.uniform(0.18, 0.82)) * dx, (j + rng.uniform(0.2, 0.8)) * dy) for j in range(rows) for i in range(columns)])
    middles = middles[rng.random(len(middles)) >= large]
    middles[:, 0] %= width
    around = np.concatenate([middles, middles + (width, 0), middles - (width, 0)]) if wrap else middles
    if wrap_up:
        middles[:, 1] %= height
        around = np.concatenate([around, around + (0, height), around - (0, height)])
    stones = []
    for middle in middles:
        near = around[(np.abs(around[:, 0] - middle[0]) < 6 * dx) & (np.abs(around[:, 1] - middle[1]) < 6 * dy)]
        polygon = np.array([(-2 * dx, -2 * dy), (2 * dx, -2 * dy), (2 * dx, 2 * dy), (-2 * dx, 2 * dy)]) + middle
        for other in near:
            gap = np.linalg.norm(other - middle)
            if gap < 1e-9:
                continue
            way = (other - middle) / gap
            polygon = _clip(polygon, middle + way * (gap - joint) / 2, way)
            if not len(polygon):
                break
        for way, point in (() if wrap_up else (((0, -1), (0, joint / 2)), ((0, 1), (0, height - joint / 2)))) + (() if wrap else (((-1, 0), (joint / 2, 0)), ((1, 0), (width - joint / 2, 0)))):
            polygon = _clip(polygon, np.array(point, dtype=float), np.array(way, dtype=float)) if len(polygon) else polygon
        if len(polygon):
            stones.append(polygon)
    # A stone an opening cuts through stays as its pieces round the opening; slivers go.
    stones = stop_at(stones, holes, joint, 0.07 * dx * dy, width if wrap else None)
    stones = [stone / (1.0, stretch) for stone in stones if _area(stone) > 0.07 * dx * dy]
    return stones


def brick_cells(width, height, long, tall, joint, seed, wrap=True):
    """A sheet `width` by `height` parted into bricks in running bond: courses about `tall` high of bricks about `long`, a whole
    number of them round a wrapped sheet, each course shifted half a brick from the last; the joints not quite straight nor even."""
    rng = np.random.default_rng(seed)
    rows, columns = max(1, round(height / tall)), max(2, round(width / long))
    dy, dx = height / rows, width / columns
    beds = [j * dy + (rng.uniform(-0.06, 0.06) if 0 < j < rows else 0.0) for j in range(rows + 1)]
    bricks = []
    for j in range(rows):
        ends = [(i + 0.5 * (j % 2)) * dx + rng.uniform(-0.12, 0.12) for i in range(columns + 1)]
        if wrap:
            ends[-1] = ends[0] + width                       # the last brick ends where the first begins
        else:
            ends = [0.0] + [e for e in ends if 0.35 * dx < e < width - 0.35 * dx] + [width]
        for x0, x1 in zip(ends, ends[1:]):
            lean = rng.uniform(-0.05, 0.05, 4)                   # each corner a little out of square
            bricks.append(np.array([(x0 + joint / 2, beds[j] + joint / 2 + lean[0]), (x1 - joint / 2, beds[j] + joint / 2 + lean[1]),
                                    (x1 - joint / 2, beds[j + 1] - joint / 2 + lean[2]), (x0 + joint / 2, beds[j + 1] - joint / 2 + lean[3])]))
    return bricks


def wall_place(outline, foot, blend=0.7):
    """Where a point of a sheet lies on an upright wall that turns corners. `outline(z)` is the wall's plan at height z: its corners
    in order, closed, anticlockwise from above; the sheet's x runs round it from the first corner (by the plan at `foot`, each side
    keeping its share of the way at every height), its y up from `foot`. Gives the point and the way out of the wall there, turning
    smoothly within `blend` of a corner so that a stone lying round one stays whole."""
    base = np.asarray(outline(foot), dtype=float)
    count = len(base)
    sides = np.linalg.norm(np.roll(base, -1, axis=0) - base, axis=1)
    starts = np.concatenate([[0.0], np.cumsum(sides)])

    def place(x, y):
        x = x % starts[-1]
        k = min(int(np.searchsorted(starts, x, side='right')) - 1, count - 1)
        share = (x - starts[k]) / sides[k]
        plan = np.asarray(outline(foot + y), dtype=float)
        a, b = plan[k], plan[(k + 1) % count]
        way = (b - a) / np.linalg.norm(b - a)
        out = np.array([way[1], -way[0]])
        near, other = (share * sides[k], plan[k - 1]) if share < 0.5 else ((1 - share) * sides[k], plan[(k + 2) % count])
        if near < blend:                                        # toward the neighbouring side's way out, half of each at the corner
            corner = a if share < 0.5 else b
            beside = (corner - other) if share < 0.5 else (other - corner)
            beside = beside / np.linalg.norm(beside)
            out = out + (np.array([beside[1], -beside[0]]) - out) * 0.5 * (1 - near / blend)
            out = out / np.linalg.norm(out)
        point = a + (b - a) * share
        return np.array([point[0], point[1], foot + y]), np.array([out[0], out[1], 0.0])
    return place, float(starts[-1])


def _finer(polygon, most):
    """A polygon with points added along its sides, none further than `most` from the next: a stone lying round a corner bends there."""
    points = []
    for a, b in zip(polygon, np.roll(polygon, -1, axis=0)):
        pieces = max(1, int(math.ceil(np.linalg.norm(b - a) / most)))
        points.extend(a + (b - a) * k / pieces for k in range(pieces))
    return np.array(points)


def _rounded(polygon, cuts=(0.1, 0.16)):
    """A polygon's corners cut, each by a share of its sides, then those cuts' corners again: broken rock, not a pebble."""
    for cut in cuts:
        after = np.roll(polygon, -1, axis=0)
        polygon = np.stack([polygon * (1 - cut) + after * cut, polygon * cut + after * (1 - cut)], axis=1).reshape(-1, 2)
    return polygon


# A stone from its rim to its crown: how far in toward its middle (a share of the way), and how high (a share of its height).
STONE_RINGS = ((0.0, -0.45), (0.012, 0.3), (0.045, 0.66), (0.11, 0.88), (0.24, 0.97), (0.5, 1.0), (0.8, 1.0))


# A weathered stone's: its edges worn back into a dome, where a dressed one's rise steeply to a flat face.
WORN_RINGS = ((0.0, -0.45), (0.012, 0.12), (0.05, 0.4), (0.12, 0.64), (0.25, 0.84), (0.45, 0.95), (0.75, 1.0))


def stones(a, cells, place, faces, proud=(0.45, 0.95), seed=0, grime=None, cuts=(0.1, 0.16), chips=(2, 5), tones=None, light=0.11, warm=0.025,
           rings=STONE_RINGS, rough=1.0, weather=0.0, stains=1.0, uneven=0.0):
    """The stones (or bricks) of a sheet's cells, modelled into the detailed source: each with its corners broken (`cuts`), rising
    from under the mortar to a face `proud` of the wall (each its own height, tilt and chipped flats, `chips` of them), toned by
    itself (lighter or darker by `light`, warmer or greyer by `warm`; or one of `tones`, (share, colour factor) each, for a wall
    of bricks fired and weathered differently), and its face one of `faces`, the surfaces, laid its own way round: no two
    alike, nothing repeating. `place(x, y)` gives where a point of the sheet is on the wall and the way out of it there. `rings` is
    a stone's profile from its edge in ((share of the way in, share of its height) each), `rough` how strongly its face is pitted,
    and `weather` how much the wall has weathered: dirt lying in the pits and chips, and broad dark stains
    wandering over the wall whatever stone they cross (`stains` their share: less on a sheet that repeats, where a stain coming
    round again would show it). `uneven` (0 to 1) is how unlike each other the stones have worn, an old wall's: some sunk back
    nearly to the mortar and some left standing proud, tilted more, a wider or narrower joint round each, corners broken off
    further, shoulders worn rounder or left sharper."""
    wear = np.random.default_rng(a.seed * 977 + seed * 13 + 5)                      # its own numbers, so a wall without it is as it was
    rng = np.random.default_rng(a.seed * 211 + seed)
    coarse, fine = kit.waves(a.seed * 31 + seed + 1), kit.waves(a.seed * 31 + seed + 2, count=7)
    stain, streak = kit.waves(a.seed * 31 + seed + 3), kit.waves(a.seed * 31 + seed + 4, count=7)
    faces = list(faces) if isinstance(faces, (list, tuple)) else [faces]
    shapes, toned, faded = [kit.Shape() for _ in faces], [[] for _ in faces], []
    for polygon in cells:
        which = int(rng.integers(len(faces)))
        shape, tile = shapes[which], faces[which].tile
        own_cuts = tuple(c * wear.uniform(1.0, 1.0 + 1.6 * uneven) for c in cuts) if uneven else cuts
        outline = _finer(_rounded(polygon, own_cuts), 0.55)
        middle = outline.mean(0)
        if uneven:                      # a wider joint round some: the stone drawn in a little toward its middle
            outline = middle + (outline - middle) * (1.0 - wear.uniform(0.0, 0.07 * uneven))
        size = np.sqrt(_area(outline))
        high = rng.uniform(*proud) * min(1.0, 0.55 + size / 6.0)                 # a small stone stands less proud
        tilt = rng.normal(0.0, 0.05, 2)
        shoulder = 1.0
        if uneven:
            high *= float(np.clip(1.0 + 0.55 * uneven * wear.normal(), 0.4, 2.0)) * (0.4 if wear.random() < 0.14 * uneven else 1.0)
            high = min(high, 1.3 * proud[1])           # within what a bake's rays reach: a face past them bakes black
            tilt = tilt * (1.0 + 2.2 * uneven * wear.random())
            shoulder = wear.uniform(1.0 - 0.3 * uneven, 1.0 + 0.9 * uneven)
        flats = [(rng.normal(size=2), rng.uniform(0.0, 0.45) * size, rng.uniform(0.12, 0.4)) for _ in range(rng.integers(*chips))]
        own = rng.normal(0.0, 1.0, 3)
        colour = float(np.clip(1.0 + light * own[0], 0.6, 1.35)) * np.array([1.0 + warm * own[1], 1.0, 1.0 - 1.8 * warm * own[1] - 0.8 * warm * abs(own[2])])
        if tones:
            pick = rng.random() * sum(share for share, _ in tones)
            for share, factor in tones:
                pick -= share
                if pick <= 0:
                    break
            colour = colour * np.asarray(factor, dtype=float)
        turn = rng.uniform(0, 2 * math.pi)
        count = len(outline)
        vertices, index, tone = [], [], []
        u0, v0 = rng.uniform(0, 1, 2)
        for inward, rise in rings:
            ring = middle + (outline - middle) * (1 - inward)
            index.append(range(len(vertices), len(vertices) + count)), vertices.extend(ring)
            tone.extend([rise] * count)
        index.append([len(vertices)] * count), vertices.append(middle), tone.append(1.0)
        flat = np.array(vertices)
        rise = np.array(tone)
        rise = np.where(rise > 0, np.abs(rise) ** shoulder, rise)
        off = flat - middle
        lift = high * rise + (off @ tilt) * np.clip(rise, 0, 1)
        whole = lift.copy()                                                       # as it stands before anything is cut from it
        for way, at, steep in flats:                                              # chipped flats: a plane cutting the face down toward a side
            way = way / np.linalg.norm(way)
            lift -= np.clip(off @ way - at, 0.0, None) * steep * np.clip(rise, 0, 1)
        where = np.array([place(x, y) for x, y in flat])                          # (n, 2, 3): the point and the way out
        bumps = rough * (0.07 * coarse(where[:, 0], 1.6) + 0.035 * fine(where[:, 0], 0.45)) * np.clip(rise, 0, 1) * high / 0.7
        # Never cut or pitted down under the mortar: a face down there bakes black.
        lift = np.where(rise > 0, np.maximum(lift + bumps, 0.3 * high * rise), lift)
        points = where[:, 0] + where[:, 1] * lift[:, None]
        quads, uvs = [], []
        uv = (flat - middle) @ np.array([[math.cos(turn), -math.sin(turn)], [math.sin(turn), math.cos(turn)]]) / tile + (u0, v0)
        for j in range(len(index) - 1):
            for s in range(count):
                n = (s + 1) % count
                corners = [index[j][s], index[j][n], index[j + 1][n], index[j + 1][s]]
                keep = [c for c in range(4) if corners[c] != corners[c - 1]]
                if len(keep) >= 3:
                    quads.append(tuple(corners[c] for c in keep)), uvs.extend([tuple(uv[corners[c]]) for c in keep])
        shape.add([tuple(p) for p in points], quads, uvs)
        # Dark in the joint, where dirt lies and little light reaches; its own colour on its face.
        shade = 0.45 + 0.55 * kit.smoothstep(-0.2, 0.55, rise)
        if weather:
            # Dirt where the face is cut or pitted below its height, and the wall's stains: broad ones, and narrow ones run down it.
            sunk = np.clip((whole - lift) / max(high, 1e-6), 0, 1)
            run = points * np.array([1.0, 1.0, 0.25])
            dirt = 0.9 * np.clip(sunk, 0, 1) + stains * (0.6 * kit.smoothstep(0.35, 1.1, stain(points, 16.0)) + 0.5 * kit.smoothstep(0.5, 1.1, streak(run, 2.6)))
            worn = 1 - weather * np.clip(dirt, 0, 1) * np.clip(rise, 0, 1)
            shade = shade * worn
            faded.append(worn[rise > 0.8])
        toned[which].append((shade, colour, np.clip(rise, 0, 1)))
    # The weathering darkens here and there, not the wall as a whole: the faces keep their surfaces' mean colour.
    even = 1.0 / np.concatenate(faded).mean() if faded else 1.0
    for shape, tone, face in zip(shapes, toned, faces):
        if not tone:
            continue
        # ...the faces only: the joints stay as dark as they were.
        tone = np.concatenate([(shade * (1 + (even - 1) * face_share))[:, None] * colour[None, :] for shade, colour, face_share in tone])
        tone = np.minimum(tone, 1.3)                                              # the palest stones stop short of white
        if grime is not None:
            damp = kit.smoothstep(grime, 0.0, np.array(shape.vertices)[:, 2] - a.ground)[:, None]
            tone = tone * (1 - damp * np.array([0.42, 0.34, 0.40]))
        a.high.append((shape, face, tone))
