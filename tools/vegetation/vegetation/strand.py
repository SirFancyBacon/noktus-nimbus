"""Strands and ivy, each a higher-resolution version of the game's own card it stands in for: a length of a garland, a leafy vine or a
twisted vine, laid along each of the game's strand cards end to end so a chain of them reads as one strand, and a patch of ivy lying on a
trunk. Leaves and wisps are folded strips as the palms' are (palm._strip), their pictures painted by palm.paint_broad_leaf and paint_blade
or here (a moss wisp's, an ivy leaf's)."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from .colour import linear_to_srgb, srgb_to_linear
from .mesh import Mesh
from .paint import Picture, _blur, _downsample, normal_from_height, painterly
from .palm import _strip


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


@dataclass
class IvyPatch:
    """A patch of ivy lying on a surface as the game's do: the unit square x -0.5 to 0.5, y 0 to 1, many small leaves overlapping, their tips
    hanging (-y, down the world), facing +z out of it a little above it, on a stem wandering through it."""

    leaves: int = 26
    leaf_length: tuple[float, float] = (0.13, 0.22)
    lift: float = 0.02                        # how far off the surface the leaves stand
    stem_radius: float = 0.01
    shade: tuple[float, float] = (0.65, 1.0)


def ivy_patch(seed: int, kind: IvyPatch) -> tuple[Mesh, Mesh, dict]:
    """An ivy patch: its leaves' mesh, its stem's mesh, and notes."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)
    leaves, stems = Mesh(), Mesh()
    sway = rng.uniform(0.0, 2.0 * math.pi)
    _tube(stems, lambda t: (0.2 * math.sin(3.0 * t + sway), t, kind.stem_radius), kind.stem_radius, 8, 4)
    for i in range(kind.leaves):
        t = (i + rng.uniform(0.1, 0.9)) / kind.leaves
        x = 0.2 * math.sin(3.0 * t + sway) + rng.uniform(-0.32, 0.32)
        size = rng.uniform(*kind.leaf_length)
        turn = rng.uniform(-0.9, 0.9)
        tip_way = np.array([math.sin(turn), -math.cos(turn), 0.0])      # hanging, its tip down
        side = np.array([math.cos(turn), math.sin(turn), 0.0])
        tilt = rng.uniform(0.15, 0.45)                                  # its tip a little further off the surface
        base = np.array([x, t + 0.5 * size, kind.lift + 0.01 * (i % 3)])
        tip = base + tip_way * size + np.array([0.0, 0.0, tilt * size])
        half = 0.5 * size
        shade = float(shades.uniform(*kind.shade))
        normal = np.cross(tip - base, side)
        normal /= max(float(np.linalg.norm(normal)), 1e-6)
        if normal[2] < 0:
            normal = -normal
        # u grows against side here, as the tip hangs down: the picture unmirrored, wound counter-clockwise from +z.
        corners = [base + side * half, base - side * half, tip - side * half, tip + side * half]
        uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
        ids = [leaves.add(c, normal, uv, (0.2, 0.5), 1.0, (shade, shade, shade)) for c, uv in zip(corners, uvs)]
        leaves.triangle(ids[0], ids[1], ids[2])
        leaves.triangle(ids[0], ids[2], ids[3])
    return leaves, stems, {'triangles': leaves.triangles + stems.triangles}


@dataclass
class IvyLeaf:
    """An ivy leaf's picture: a long pointed middle lobe and shorter ones either side, a heart's notch at its stalk, pale veins running out
    to each lobe, darker at its rim, glossy."""

    light: tuple[int, int, int] = (70, 104, 56)
    dark: tuple[int, int, int] = (14, 30, 14)
    vein: tuple[int, int, int] = (110, 136, 86)
    roughness: float = 0.45


def paint_ivy_leaf(seed: int, kind: IvyLeaf, size: int = 256, supersample: int = 2) -> Picture:
    """A leaf filling the picture, its stalk at the bottom middle, five lobes spread over the upper half circle and its sides."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    ys, xs = np.mgrid[0:big, 0:big].astype(np.float32)
    cx, cy = 0.5 * big, 0.62 * big                    # where its veins meet
    dx, dy = xs - cx, cy - ys
    r = np.hypot(dx, dy) / big
    angle = np.arctan2(dx, dy)                        # 0 straight up, +-pi/2 to the sides
    # Ivy's outline: a long pointed middle lobe, two shorter either side and two short ones low down, shallow valleys between, a heart's
    # notch where the stalk meets it.
    lobes = ((0.0, 0.46), (0.82, 0.34), (-0.82, 0.34), (1.7, 0.24), (-1.7, 0.24))
    tips = tuple(a for a, _ in lobes)
    reach = np.full_like(angle, 0.2)
    for a, length in lobes:
        point = np.clip(1.0 - np.abs(angle - a) / 0.62, 0.0, 1.0) ** 1.5
        reach = np.maximum(reach, 0.2 + (length - 0.2) * point)
    notch = np.clip(1.0 - (math.pi - np.abs(angle)) / 0.5, 0.0, 1.0)
    reach = reach * (1.0 - 0.7 * notch)
    alpha = np.clip((reach - r) * big * 0.5 + 0.5, 0.0, 1.0)
    stalk = np.clip(0.012 * big - np.abs(dx) + 0.5, 0.0, 1.0) * (ys > cy) * (ys < 0.98 * big)
    alpha = np.maximum(alpha, stalk)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    vein = srgb_to_linear(np.array(kind.vein) / 255.0)
    edge = r / np.maximum(reach, 1e-3)
    tone = np.clip(0.55 + 0.25 * edge - 0.45 * np.clip((edge - 0.82) * 5.0, 0.0, 1.0) + 0.1 * (rng.random() - 0.5), 0.0, 1.0)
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
class HangingMoss:
    """A length of garland as the game's are: a thin stem with wisps of beard moss hanging off it to one side (+x, which the card's low u is,
    downward on the game's garlands), gathered in clumps, each wisp two crossed strips so it holds from any side."""

    stem_radius: float = 0.008
    wisps: int = 24
    clumps: int = 5
    wisp_length: tuple[float, float] = (0.05, 0.24)    # of its length
    wisp_width: float = 0.5                             # of its own length, so its fibres keep their proportions
    shade: tuple[float, float] = (0.7, 1.0)


def hanging_moss(seed: int, kind: HangingMoss) -> tuple[Mesh, Mesh, dict]:
    """A length of garland: its wisps' mesh and its stem's."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)
    wisps, stems = Mesh(), Mesh()
    _tube(stems, lambda t: (0.0, t, 0.0), kind.stem_radius, 4, 4)
    centres = np.sort(rng.uniform(0.05, 0.95, kind.clumps))
    for i in range(kind.wisps):
        # Most in clumps, longest at a clump's heart; a few short ones between.
        if rng.random() < 0.8:
            c = centres[rng.integers(len(centres))]
            t = float(np.clip(c + rng.normal(0.0, 0.035), 0.0, 1.0))
            near = 1.0 - min(abs(t - c) / 0.08, 1.0)
        else:
            t, near = float(rng.uniform(0.0, 1.0)), 0.0
        length = kind.wisp_length[0] + (kind.wisp_length[1] - kind.wisp_length[0]) * (0.25 + 0.75 * near) * rng.uniform(0.6, 1.0)
        lean = rng.uniform(-0.35, 0.35)                     # off straight down, along the stem
        twist = rng.uniform(-0.3, 0.3)                      # and out of the card's plane
        way = np.array([math.cos(lean) * math.cos(twist), math.sin(lean), math.cos(lean) * math.sin(twist)])
        base = np.array([0.0, t, 0.0])
        points = [base + way * length * f + np.array([0.0, 0.0, 0.02 * length * math.sin(3.0 * f + i)]) for f in (0.0, 0.5, 1.0)]
        widths = [kind.wisp_width * length * w for w in (0.75, 1.0, 0.6)]
        shade = float(shades.uniform(*kind.shade))
        for up in (np.array([0.0, 0.0, 1.0]), np.array([0.0, 1.0, 0.0])):   # crossed: one face across the stem, one along it
            _strip(wisps, points, widths, 0.0, up, [0.3, 0.65, 1.0], [0.6, 0.8, 1.0], shade)
    return wisps, stems, {'triangles': wisps.triangles + stems.triangles}


@dataclass
class MossWisp:
    """A wisp of beard moss's picture: fine fibres hanging from its root (the bottom middle, as a strip's base is) to ragged tips, thicker
    clumps along them, yellow-olive with dark flecks."""

    light: tuple[int, int, int] = (132, 136, 46)
    dark: tuple[int, int, int] = (34, 36, 8)
    fibres: int = 90
    roughness: float = 0.85


def paint_moss_wisp(seed: int, kind: MossWisp, size: int = 128, supersample: int = 2) -> Picture:
    """A wisp up the picture (its root at the bottom), twice as tall as wide."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    h, w = big * 2, big
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    colour = np.zeros((h, w, 3), np.float32)
    alpha = np.zeros((h, w), np.float32)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    for _ in range(kind.fibres):
        # From near the root, up (out along the wisp) a share of its length, wandering a little, thinning to its tip.
        x = 0.5 * w + rng.normal(0.0, 0.06) * w
        reach = rng.uniform(0.35, 1.0)
        wander = rng.uniform(-0.25, 0.25) * w
        steps = 24
        prev = (x, h * 0.99)
        tone0 = rng.uniform(0.0, 1.0)
        for k in range(1, steps + 1):
            f = k / steps
            px = x + wander * f * f + 0.04 * w * math.sin(9.0 * f + tone0 * 6.0)
            py = h * (0.99 - 0.97 * reach * f)
            thick = 1.2 * (1.0 - 0.7 * f) * supersample
            margin = math.ceil(thick) + 1
            x0, x1 = int(max(min(prev[0], px) - margin, 0)), int(min(max(prev[0], px) + margin + 1, w))
            y0, y1 = int(max(min(prev[1], py) - margin, 0)), int(min(max(prev[1], py) + margin + 1, h))
            if x0 < x1 and y0 < y1:
                sl = (slice(y0, y1), slice(x0, x1))
                ax, ay = prev
                dx, dy = px - ax, py - ay
                q = np.clip(((xs[sl] - ax) * dx + (ys[sl] - ay) * dy) / max(dx * dx + dy * dy, 1e-6), 0.0, 1.0)
                d = np.hypot(xs[sl] - (ax + q * dx), ys[sl] - (ay + q * dy))
                on = np.clip(thick - d + 0.5, 0.0, 1.0)
                tone = np.clip(0.25 + 0.6 * tone0 + 0.25 * f + rng.uniform(-0.1, 0.1), 0.0, 1.0)
                fibre = dark + (light - dark) * tone
                take = on > alpha[sl]
                colour[sl] = np.where(take[..., None], fibre, colour[sl])
                alpha[sl] = np.maximum(alpha[sl], on)
            prev = (px, py)
    height = _blur(alpha, 1) * 0.5
    normal = normal_from_height(height, alpha, strength=w / 40.0)
    occlusion = np.clip(0.55 + 0.45 * (1.0 - ys / h), 0.0, 1.0)
    colour = painterly(_downsample(colour, supersample), seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    solid = alpha > 0.5
    mean = colour[solid].mean(axis=0) if solid.any() else np.zeros(3, np.float32)
    filled = np.where((alpha > 0.02)[..., None], colour, mean)
    color_out = np.concatenate([linear_to_srgb(np.clip(filled, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, np.full_like(alpha, kind.roughness), np.zeros_like(alpha), np.ones_like(alpha)], -1)
    return Picture(color_out, normal_out, orm)


@dataclass
class Spray:
    """A length of leafy vine as the game's are: a stem zigzagging up y in the card's plane, ovate leaves alternating side to side along it,
    angled out and along (+y, the game's v, up the world), a little out of the plane."""

    leaves: int = 14
    leaf_length: tuple[float, float] = (0.17, 0.27)
    leaf_width: float = 0.5
    angle: float = 0.75                          # radians off straight out, along the stem
    stem_radius: float = 0.012
    zigzag: float = 0.025
    shade: tuple[float, float] = (0.65, 1.0)


def spray(seed: int, kind: Spray) -> tuple[Mesh, Mesh, dict]:
    """A length of leafy vine: its leaves' mesh and its stem's."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)
    leaves, stems = Mesh(), Mesh()

    def centre(t: float):
        return (kind.zigzag * math.sin(2.0 * math.pi * 3.0 * t) * math.sin(math.pi * t) ** 2, t, 0.0)

    _tube(stems, centre, kind.stem_radius, 12, 4)
    for i in range(kind.leaves):
        t = (i + rng.uniform(0.2, 0.8)) / kind.leaves
        side = 1.0 if i % 2 == 0 else -1.0
        a = kind.angle + rng.uniform(-0.45, 0.35)           # loosely, as a vine's leaves hang
        out = np.array([side * math.cos(a), math.sin(a), rng.uniform(-0.35, 0.35)])
        out /= np.linalg.norm(out)
        length = rng.uniform(*kind.leaf_length) * (0.85 + 0.3 * math.sin(math.pi * t))   # alike at both ends, so a chain doesn't pulse
        base = np.asarray(centre(t), np.float32)
        droop = np.array([0.0, -rng.uniform(0.1, 0.4), 0.0]) * length
        points = [base + out * length * f + droop * f * f for f in (0.0, 0.34, 0.67, 1.0)]
        widths = [kind.leaf_width * length * w for w in (0.6, 1.0, 0.95, 0.6)]
        _strip(leaves, points, widths, 0.2, np.array([0.0, 0.0, 1.0]), [0.3 + 0.7 * f for f in (0.0, 0.34, 0.67, 1.0)], [0.75, 0.85, 0.95, 1.0],
               float(shades.uniform(*kind.shade)))
    return leaves, stems, {'triangles': leaves.triangles + stems.triangles}


@dataclass
class TwistedVine:
    """A length of the game's twisted vine: thin stems twisting round each other up y, now and then a rosette of narrow pointed leaves
    springing from them."""

    stems: int = 3
    turns: float = 4.0 / 3.0   # a multiple of a third: each stem ends where another begins, so lengths join (three stems)
    gap: float = 0.018
    stem_radius: float = 0.01
    rosettes: int = 1
    rosette_leaves: int = 9
    leaf_length: tuple[float, float] = (0.1, 0.16)
    shade: tuple[float, float] = (0.65, 1.0)


def twisted_vine(seed: int, kind: TwistedVine) -> tuple[Mesh, Mesh, dict]:
    """A length of twisted vine: its rosettes' leaves' mesh and its stems'."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)
    leaves, stems = Mesh(), Mesh()
    for s_ in range(kind.stems):
        phase = 2.0 * math.pi * s_ / kind.stems
        _tube(stems, lambda t, phase=phase: (kind.gap * math.cos(phase + 2.0 * math.pi * kind.turns * t), t,
                                             kind.gap * math.sin(phase + 2.0 * math.pi * kind.turns * t)),
              kind.stem_radius, 12, 4)
    for r in range(kind.rosettes):
        t = rng.uniform(0.25, 0.75)
        heart = np.array([0.0, t, 0.0])
        for i in range(kind.rosette_leaves):
            heading = 2.0 * math.pi * i / kind.rosette_leaves + rng.uniform(-0.3, 0.3)
            rise = rng.uniform(0.35, 1.0)                 # out and up the stem
            way = np.array([math.cos(heading) * math.cos(rise), math.sin(rise), math.sin(heading) * math.cos(rise)])
            length = rng.uniform(*kind.leaf_length)
            points = [heart + way * length * f + np.array([0.0, -0.25 * length * f * f, 0.0]) for f in (0.0, 0.5, 1.0)]
            out = np.array([math.cos(heading), 0.0, math.sin(heading)])
            _strip(leaves, points, [0.22 * length, 0.2 * length, 0.05 * length], 0.3, out, [0.3, 0.6, 1.0], [0.6, 0.8, 1.0],
                   float(shades.uniform(*kind.shade)))
    return leaves, stems, {'triangles': leaves.triangles + stems.triangles}
