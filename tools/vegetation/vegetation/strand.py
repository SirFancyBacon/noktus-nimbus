"""Strands and ivy: a length of a vine or a moss garland, laid along each of the game's strand cards end to end so a chain of them reads as
one strand, and a patch of ivy lying on a trunk. Leaves are folded strips as the palms' are (palm._strip), their pictures painted by
palm.paint_broad_leaf or here (an ivy leaf's)."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from .colour import linear_to_srgb, srgb_to_linear
from .mesh import Mesh
from .paint import Picture, _blur, _downsample, normal_from_height, painterly
from .palm import _strip


@dataclass
class Strand:
    """A length of strand, one unit up y from 0 to 1 about the y axis: a stem (or two twisting round each other) from end to end, so lengths
    laid end to end join, and leaves all round it, leaning out from it, so it reads the same whichever way its card faced."""

    stems: int = 1
    twist: float = 0.0                       # turns two stems make round each other over its length
    stem_radius: float = 0.03
    leaves: int = 10                         # along its length
    leaf_length: tuple[float, float] = (0.18, 0.26)
    leaf_width: float = 0.45                 # of its length
    spread: float = 1.0                      # radians a leaf leans out from the stem (0 along it, pi/2 square out)
    fold: float = 0.25
    shade: tuple[float, float] = (0.75, 1.0)
    sides: int = 5


def _tube(mesh: Mesh, centre, radius: float, rings: int, sides: int) -> None:
    """A tube along centre(t) (t 0 to 1), its uvs round it and along it."""
    rows = []
    for r in range(rings + 1):
        t = r / rings
        c = np.asarray(centre(t), np.float32)
        ahead = np.asarray(centre(min(t + 1e-3, 1.0)), np.float32) - np.asarray(centre(max(t - 1e-3, 0.0)), np.float32)
        ahead /= max(float(np.linalg.norm(ahead)), 1e-6)
        side = np.cross(ahead, np.array([0.0, 0.0, 1.0]))
        if np.linalg.norm(side) < 1e-3:
            side = np.cross(ahead, np.array([1.0, 0.0, 0.0]))
        side /= np.linalg.norm(side)
        other = np.cross(ahead, side)
        row = []
        for k in range(sides + 1):
            a = 2.0 * math.pi * k / sides
            n = side * math.cos(a) + other * math.sin(a)
            row.append(mesh.add(c + n * radius, n, (k / sides, t), (t, 0.0), 1.0))
        rows.append(row)
    for r in range(rings):
        for k in range(sides):
            a, b, c, d = rows[r][k], rows[r][k + 1], rows[r + 1][k], rows[r + 1][k + 1]
            mesh.triangle(a, c, b)
            mesh.triangle(b, c, d)


def strand(seed: int, kind: Strand) -> tuple[Mesh, Mesh, dict]:
    """A length of strand: its leaves' mesh, its stems' mesh, and notes."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)
    leaves, stems = Mesh(), Mesh()
    gap = kind.stem_radius * 1.4 if kind.stems > 1 else 0.0

    def stem_centre(s: int):
        def at(t: float):
            a = 2.0 * math.pi * (kind.twist * t + s / max(kind.stems, 1))
            return (gap * math.cos(a), t, gap * math.sin(a))
        return at

    for s in range(kind.stems):
        _tube(stems, stem_centre(s), kind.stem_radius, 6, kind.sides)
    golden = math.pi * (3.0 - math.sqrt(5.0))
    for i in range(kind.leaves):
        t = (i + rng.uniform(0.2, 0.8)) / kind.leaves
        heading = golden * i * 2.0 + rng.uniform(-0.3, 0.3)
        out = np.array([math.cos(heading), 0.0, math.sin(heading)])
        lean = kind.spread + rng.uniform(-0.2, 0.2)
        way = out * math.sin(lean) + np.array([0.0, 1.0, 0.0]) * math.cos(lean)
        length = rng.uniform(*kind.leaf_length)
        base = np.array([0.0, t, 0.0]) + out * (kind.stem_radius + gap)
        points = [base + way * length * f for f in (0.0, 0.34, 0.67, 1.0)]
        widths = [kind.leaf_width * length * w for w in (0.7, 1.0, 1.0, 0.85)]
        _strip(leaves, points, widths, kind.fold, out, [0.3 + 0.7 * f for f in (0.0, 0.34, 0.67, 1.0)], [1.0] * 4,
               float(shades.uniform(*kind.shade)))
    return leaves, stems, {'triangles': leaves.triangles + stems.triangles}


@dataclass
class IvyPatch:
    """A patch of ivy lying on a surface: the unit square x -0.5 to 0.5, y 0 to 1, leaves facing +z out of it a little above it, on a stem
    wandering up through it."""

    leaves: int = 14
    leaf_length: tuple[float, float] = (0.2, 0.3)
    lift: float = 0.03                        # how far off the surface the leaves stand
    stem_radius: float = 0.012
    shade: tuple[float, float] = (0.7, 1.0)


def ivy_patch(seed: int, kind: IvyPatch) -> tuple[Mesh, Mesh, dict]:
    """An ivy patch: its leaves' mesh, its stem's mesh, and notes."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)
    leaves, stems = Mesh(), Mesh()
    sway = rng.uniform(0.0, 2.0 * math.pi)
    _tube(stems, lambda t: (0.18 * math.sin(3.0 * t + sway), t, kind.stem_radius), kind.stem_radius, 8, 4)
    for i in range(kind.leaves):
        t = (i + rng.uniform(0.1, 0.9)) / kind.leaves
        x = 0.18 * math.sin(3.0 * t + sway) + rng.uniform(-0.3, 0.3)
        size = rng.uniform(*kind.leaf_length)
        turn = rng.uniform(-0.6, 0.6)
        up = np.array([math.sin(turn), math.cos(turn), 0.0])
        side = np.array([math.cos(turn), -math.sin(turn), 0.0])
        tilt = rng.uniform(0.1, 0.35)                 # leaning out of the surface, its tip a little further off
        base = np.array([x, t - 0.5 * size, kind.lift])
        tip = base + up * size + np.array([0.0, 0.0, tilt * size])
        half = 0.5 * size
        shade = float(shades.uniform(*kind.shade))
        normal = np.cross(side, tip - base)
        normal /= max(float(np.linalg.norm(normal)), 1e-6)
        if normal[2] < 0:
            normal = -normal
        corners = [base - side * half, base + side * half, tip + side * half, tip - side * half]
        uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
        ids = [leaves.add(c, normal, uv, (0.2, 0.5), 1.0, (shade, shade, shade)) for c, uv in zip(corners, uvs)]
        leaves.triangle(ids[0], ids[1], ids[2])
        leaves.triangle(ids[0], ids[2], ids[3])
    return leaves, stems, {'triangles': leaves.triangles + stems.triangles}


@dataclass
class IvyLeaf:
    """An ivy leaf's picture: five pointed lobes from its stalk, pale veins running out to them, glossy and dark."""

    light: tuple[int, int, int] = (70, 104, 56)
    dark: tuple[int, int, int] = (14, 30, 14)
    vein: tuple[int, int, int] = (110, 136, 86)
    roughness: float = 0.45


def paint_ivy_leaf(seed: int, kind: IvyLeaf, size: int = 256, supersample: int = 2) -> Picture:
    """A leaf filling the picture, its stalk at the bottom middle, five lobes spread over the upper half circle and its sides."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    ys, xs = np.mgrid[0:big, 0:big].astype(np.float32)
    cx, cy = 0.5 * big, 0.78 * big                    # where its veins meet, low in the picture
    dx, dy = xs - cx, cy - ys
    r = np.hypot(dx, dy) / big
    angle = np.arctan2(dx, dy)                        # 0 straight up, +-pi/2 to the sides
    tips = (0.0, 0.78, -0.78, 1.5, -1.5)                # its five lobes' tips, radians from straight up
    bump = np.zeros_like(angle)
    for tip in tips:
        bump = np.maximum(bump, np.exp(-((angle - tip) / 0.24) ** 2) * (0.85 if abs(tip) > 1.0 else 1.0))
    reach = (0.17 + 0.25 * bump) * np.clip(1.0 - (np.abs(angle) - 1.75) / 0.8, 0.3, 1.0)
    alpha = np.clip((reach - r) * big * 0.5 + 0.5, 0.0, 1.0)
    stalk = np.clip(0.012 * big - np.abs(dx) + 0.5, 0.0, 1.0) * (ys > cy) * (ys < 0.98 * big)
    alpha = np.maximum(alpha, stalk)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    vein = srgb_to_linear(np.array(kind.vein) / 255.0)
    tone = np.clip(0.35 + 0.5 * r / np.maximum(reach, 1e-3) + 0.1 * (rng.random() - 0.5), 0.0, 1.0)
    colour = dark + (light - dark) * tone[..., None]
    # Its veins: from the middle out to each lobe's tip.
    veins = np.zeros_like(r)
    for a in tips:
        along = dx * math.sin(a) + dy * math.cos(a)
        across = np.abs(-dx * math.cos(a) + dy * math.sin(a))
        veins = np.maximum(veins, np.clip(1.0 - across / (0.006 * big + 0.01 * np.maximum(along, 0.0)), 0.0, 1.0) * (along > 0))
    veins *= alpha
    colour = colour + (vein - colour) * (0.55 * veins)[..., None]
    height = (1.0 - np.clip(r / np.maximum(reach, 1e-3), 0.0, 1.0) ** 2) * 0.4 - 0.15 * veins
    normal = normal_from_height(height * alpha, alpha, strength=big / 24.0)
    occlusion = np.clip(0.75 + 0.25 * r / np.maximum(reach, 1e-3) - 0.1 * veins, 0.0, 1.0)
    colour = painterly(_downsample(colour, supersample), seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    covered = alpha > 0.5
    mean = colour[covered].mean(axis=0) if covered.any() else np.zeros(3, np.float32)
    filled = np.where((alpha > 0.02)[..., None], colour, _blur(colour * alpha[..., None], 4) / np.maximum(_blur(alpha, 4), 1e-3)[..., None])
    filled = np.where((_blur(alpha, 4) < 1e-3)[..., None], mean, filled)
    color_out = np.concatenate([linear_to_srgb(np.clip(filled, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, np.full_like(alpha, kind.roughness), np.zeros_like(alpha), np.ones_like(alpha)], -1)
    return Picture(color_out, normal_out, orm)


@dataclass
class MossyVine:
    """A length of mossy vine, one unit up y from 0 to 1 about the y axis (a hanging garland's): a thick stem wandering a little (straight
    out of its ends, so lengths laid end to end join) in mossy bark, furred all round with tufts of moss, a few fern sprigs and thin
    tendrils curling off it."""

    radius: float = 0.045
    wander: float = 0.03                    # how far it strays sideways, none at its ends
    tufts: int = 22
    tuft_size: tuple[float, float] = (0.08, 0.13)
    sprigs: int = 2
    sprig_length: tuple[float, float] = (0.16, 0.24)
    tendrils: int = 2
    tendril_length: tuple[float, float] = (0.2, 0.35)
    sides: int = 6


def mossy_vine(seed: int, kind: MossyVine) -> tuple[Mesh, Mesh, Mesh, dict]:
    """A length of mossy vine: its stem's and tendrils' mesh (mossy bark), its moss tufts' and its fern sprigs'."""
    rng = np.random.default_rng(seed)
    stems, tufts, sprigs = Mesh(), Mesh(), Mesh()
    phase = rng.uniform(0.0, 2.0 * math.pi)

    def centre(t: float):
        bow = kind.wander * math.sin(math.pi * t) ** 2   # level at its ends, so lengths join without a bend
        return (bow * math.cos(phase + 2.0 * t), t, bow * math.sin(phase + 2.0 * t))

    _tube(stems, centre, kind.radius, 8, kind.sides)
    golden = math.pi * (3.0 - math.sqrt(5.0))
    # Moss: tufts of two crossed cards each, standing out of the stem's surface all round it.
    for i in range(kind.tufts):
        t = (i + rng.uniform(0.0, 1.0)) / kind.tufts
        heading = golden * i * 3.0 + rng.uniform(-0.4, 0.4)
        out = np.array([math.cos(heading), 0.0, math.sin(heading)])
        size = rng.uniform(*kind.tuft_size)
        middle = np.asarray(centre(t), np.float32) + out * (kind.radius * 0.6)
        along = np.array([0.0, 1.0, 0.0])
        shade = rng.uniform(0.7, 1.0)
        # Long along the vine, overlapping its neighbours into one fur, and across it.
        for side, span in ((along, 2.2), (np.cross(out, along), 1.0)):
            corners = [middle - side * size * 0.5 * span, middle + side * size * 0.5 * span, middle + side * size * 0.5 * span + out * size * 0.7,
                       middle - side * size * 0.5 * span + out * size * 0.7]
            uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
            # Its card's own facing, leaning out: a normal in the card's plane would leave its normal map no frame to tilt in.
            facing = np.cross(side, out)
            facing = facing / max(float(np.linalg.norm(facing)), 1e-6) + 0.5 * out
            facing /= np.linalg.norm(facing)
            ids = [tufts.add(c, facing, uv, (0.3, 0.6), 1.0, (shade, shade, shade)) for c, uv in zip(corners, uvs)]
            tufts.triangle(ids[0], ids[1], ids[2])
            tufts.triangle(ids[0], ids[2], ids[3])
    # A few fern sprigs, out and a little down.
    for i in range(kind.sprigs):
        t = rng.uniform(0.15, 0.85)
        heading = rng.uniform(0.0, 2.0 * math.pi)
        out = np.array([math.cos(heading), 0.0, math.sin(heading)])
        length = rng.uniform(*kind.sprig_length)
        way = out * 0.85 + np.array([0.0, -0.5, 0.0])
        way /= np.linalg.norm(way)
        base = np.asarray(centre(t), np.float32) + out * kind.radius
        points = [base + way * length * f for f in (0.0, 0.5, 1.0)]
        _strip(sprigs, points, [0.45 * length, 0.4 * length, 0.15 * length], 0.2, out, [0.3, 0.6, 1.0], [0.8, 0.9, 1.0])
    # Thin tendrils curling off and hanging.
    for i in range(kind.tendrils):
        t = rng.uniform(0.1, 0.9)
        heading = rng.uniform(0.0, 2.0 * math.pi)
        length = rng.uniform(*kind.tendril_length)
        start = np.asarray(centre(t), np.float32)

        def curl(s: float, start=start, heading=heading, length=length):
            out = np.array([math.cos(heading), 0.0, math.sin(heading)]) * (kind.radius + 0.4 * length * math.sin(0.5 * math.pi * s))
            return tuple(start + out + np.array([0.0, -length * s * s, 0.0]))

        _tube(stems, curl, kind.radius * 0.14, 5, 3)
    return stems, tufts, sprigs, {'triangles': stems.triangles + tufts.triangles + sprigs.triangles}


@dataclass
class MossTuft:
    """A tuft of moss's picture: a band of short fine fibres fanning out from its foot every way, nearly as wide as the picture, so tufts
    side by side read as one fur; green and yellow-green."""

    light: tuple[int, int, int] = (110, 130, 44)
    dark: tuple[int, int, int] = (26, 40, 10)
    fibres: int = 900
    roughness: float = 0.9


def paint_moss_tuft(seed: int, kind: MossTuft, size: int = 128, supersample: int = 2) -> Picture:
    """A tuft up the picture, its foot at the bottom middle, fibres fanning up to a rounded top."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    ys, xs = np.mgrid[0:big, 0:big].astype(np.float32)
    colour = np.zeros((big, big, 3), np.float32)
    alpha = np.zeros((big, big), np.float32)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    for _ in range(kind.fibres):
        a = rng.uniform(-1.45, 1.45)                       # its lean from straight up
        # From somewhere in the cushion, short, its tip within the cushion's dome.
        sx, sy = rng.uniform(-0.48, 0.48), rng.uniform(0.0, 0.45)
        x0, y0 = (0.5 + sx) * big, (0.98 - sy * max(1.0 - (sx / 0.5) ** 8, 0.0) ** 0.5) * big   # a band, rounded only at its ends
        reach = rng.uniform(0.08, 0.22)
        x1, y1 = x0 + math.sin(a) * reach * big, y0 - math.cos(a) * reach * big
        lo_x, hi_x = int(max(min(x0, x1) - 3, 0)), int(min(max(x0, x1) + 4, big))
        lo_y, hi_y = int(max(min(y0, y1) - 3, 0)), int(min(max(y0, y1) + 4, big))
        if lo_x >= hi_x or lo_y >= hi_y:
            continue
        sl = (slice(lo_y, hi_y), slice(lo_x, hi_x))
        px, py = xs[sl], ys[sl]
        dx, dy = x1 - x0, y1 - y0
        q = np.clip(((px - x0) * dx + (py - y0) * dy) / max(dx * dx + dy * dy, 1e-6), 0.0, 1.0)
        d = np.hypot(px - (x0 + q * dx), py - (y0 + q * dy))
        on = np.clip(1.4 * (1.0 - 0.6 * q) - d + 0.5, 0.0, 1.0)
        tone = np.clip(0.3 + 0.6 * q + rng.uniform(-0.15, 0.15), 0.0, 1.0)
        fibre = dark + (light - dark) * tone[..., None]
        take = on > alpha[sl]
        colour[sl] = np.where(take[..., None], fibre, colour[sl])
        alpha[sl] = np.maximum(alpha[sl], on)
    height = _blur(alpha, 2) * 0.6
    normal = normal_from_height(height, alpha, strength=big / 32.0)
    occlusion = np.clip(0.55 + 0.45 * (1.0 - ys / big), 0.0, 1.0)
    colour = painterly(_downsample(colour, supersample), seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    solid = alpha > 0.5
    mean = colour[solid].mean(axis=0) if solid.any() else np.zeros(3, np.float32)
    filled = np.where((alpha > 0.02)[..., None], colour, mean)   # each fibre's colour as painted, never brightened at its edges
    color_out = np.concatenate([linear_to_srgb(np.clip(filled, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, np.full_like(alpha, kind.roughness), np.zeros_like(alpha), np.ones_like(alpha)], -1)
    return Picture(color_out, normal_out, orm)
