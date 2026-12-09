"""Palms and rosettes: a palm's crown of feathered fronds arching out from a hub on its trunk's top (and a fern's from the ground), and a
rosette of stiff blade-like leaves on the ground (the desert towns' spiky plants) or of broad leaves (the forest floor's). Fronds, blades and
leaves are folded strips along curves, their pictures painted here."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from .colour import linear_to_srgb, srgb_to_linear
from .mesh import Mesh
from .paint import THIN, VEINED, WOODY, Picture, _blur, _downsample, normal_from_height, painterly


@dataclass
class Frond:
    """A feathered frond's picture: a midrib up the middle, narrow leaflets angled up from it both ways, shorter towards the tip."""

    light: tuple[int, int, int] = (74, 106, 44)
    dark: tuple[int, int, int] = (20, 38, 15)
    rib: tuple[int, int, int] = (120, 124, 72)
    leaflets: int = 46          # each side
    leaflet_width: float = 0.018  # of the picture's width, at a leaflet's widest
    angle: float = 0.55          # how far a leaflet leans towards the tip, radians from square across
    droop: float = 0.18          # how much a leaflet's tip curves back down
    leaflet_tip: float = 0.5     # how sharply a leaflet narrows to its tip (lower, rounder)
    leaflet_stretch: float = 2.0 # how much further a leaflet's width reaches up and down the picture than across it (a palm's, broad)
    pinnules: int = 0            # a fern's: each leaflet (pinna) a rib lined with this many small rounded lobes each side; 0, one blade
    triangular: bool = False     # a fern's outline: its leaflets longest at its base, shorter to its tip (a palm's longest midway)
    leaflet_jitter: float = 0.5  # how unevenly its leaflets are spaced, of the space between them
    lobes_full: float = 0.3      # a fern's pinna this long (of the picture's width) or longer has all its pinnules; a shorter, fewer
    roughness: float = 0.5       # a fern's matte, a palm's waxier


def frond_taper(t: float) -> float:
    """A fern frond's outline (Frond.triangular, PalmCrown.triangular): how long its leaflets are at t up it, 1 at its base, to none at its tip."""
    return min(t * 6.0 + 0.3, 1.0) * max(1.0 - t, 0.0) ** 0.9


def _capsule(px: np.ndarray, py: np.ndarray, a: np.ndarray, b: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Each pixel's distance from the segment a to b, and how far along it its nearest point lies (0 to 1)."""
    ab = b - a
    q = np.clip(((px - a[0]) * ab[0] + (py - a[1]) * ab[1]) / max(float(ab @ ab), 1e-6), 0.0, 1.0)
    return np.hypot(px - (a[0] + q * ab[0]), py - (a[1] + q * ab[1])), q


def _pinna(line: np.ndarray, kind: "Frond", widest: float, shade: float, rng: np.random.Generator, colour: np.ndarray, alpha: np.ndarray,
           height: np.ndarray, thickness: np.ndarray, light: np.ndarray, dark: np.ndarray, rib: np.ndarray, xs: np.ndarray, ys: np.ndarray) -> None:
    """A fern's leaflet (pinna) along line (pixels, from the frond's rib out): a thin rib of its own lined each side with small oblong lobes
    (pinnules), rounded at their tips, leaning towards its tip, shorter towards it, a gap between each, each folded along its middle."""
    h, w = alpha.shape
    steps = len(line) - 1
    total = float(np.sum(np.linalg.norm(np.diff(line, axis=0), axis=1)))

    def at(f: float) -> tuple[np.ndarray, np.ndarray]:
        k = min(int(f * steps), steps - 1)
        q = f * steps - k
        point = line[k] + (line[k + 1] - line[k]) * q
        way = line[k + 1] - line[k]
        return point, way / max(float(np.linalg.norm(way)), 1e-6)

    def paint(a: np.ndarray, b: np.ndarray, radius: float, tone_base: float, tone_tip: float, lift: float) -> None:
        x0, x1 = max(int(min(a[0], b[0]) - radius - 2), 0), min(int(max(a[0], b[0]) + radius + 3), w)
        y0, y1 = max(int(min(a[1], b[1]) - radius - 2), 0), min(int(max(a[1], b[1]) + radius + 3), h)
        if x0 >= x1 or y0 >= y1:
            return
        sl = (slice(y0, y1), slice(x0, x1))
        d, q = _capsule(xs[sl], ys[sl], a, b)
        inside = np.clip(radius - d + 0.5, 0.0, 1.0)
        if not inside.any():
            return
        tone = np.clip(tone_base + (tone_tip - tone_base) * q, 0.0, 1.0)
        leaf = dark + (light - dark) * tone[..., None]
        take = inside > alpha[sl]
        colour[sl] = np.where(take[..., None], leaf, colour[sl])
        alpha[sl] = np.maximum(alpha[sl], inside)
        thickness[sl] = np.where(take, THIN, thickness[sl])
        dome = (1.0 - np.clip(d / max(radius, 1e-3), 0.0, 1.0) ** 2) * lift * inside
        height[sl] = np.where(take, np.maximum(height[sl], dome), height[sl])

    # A short pinna has fewer lobes, about as large as a long one's, so they still read as lobes (as a fern's upper pinnae have).
    count = max(3, min(kind.pinnules, round(kind.pinnules * total / max(kind.lobes_full * w, 1e-6))))
    spacing = total * 0.9 / count
    for j in range(count):
        f = 0.06 + 0.9 * (j + 0.5) / count
        point, way = at(f)
        across = np.array([-way[1], way[0]], np.float32)
        length = widest * min(f * 6.0 + 0.4, 1.0) * (1.0 - f) ** 0.55
        if length < 1.5:
            continue
        radius = min(length * 0.38, spacing * 0.33)
        for side in (-1.0, 1.0):
            lean = 0.55 + rng.uniform(-0.08, 0.08)
            out = across * side * math.cos(lean) + way * math.sin(lean)
            a = point + out * radius * 0.4
            b = point + out * max(length - radius, radius * 0.5)
            tone = 0.4 + 0.3 * (shade - 0.5) + rng.uniform(-0.06, 0.06)
            paint(a, b, radius, tone, tone + 0.2, 0.6)
    # Its rib, over the lobes' bases.
    rib_width = max(0.07 * widest, 0.8)
    x0, x1 = max(int(line[:, 0].min() - 3), 0), min(int(line[:, 0].max() + 4), w)
    y0, y1 = max(int(line[:, 1].min() - 3), 0), min(int(line[:, 1].max() + 4), h)
    if x0 < x1 and y0 < y1:
        sl = (slice(y0, y1), slice(x0, x1))
        nearest = np.full(xs[sl].shape, np.inf, np.float32)
        along = np.zeros(xs[sl].shape, np.float32)
        for k in range(steps):
            d, q = _capsule(xs[sl], ys[sl], line[k], line[k + 1])
            closer = d < nearest
            nearest = np.where(closer, d, nearest)
            along = np.where(closer, (k + q) / steps, along)
        on = np.clip(rib_width * (1.0 - 0.7 * along) - nearest + 0.5, 0.0, 1.0)
        # Over a lobe, mostly the rib's colour; where nothing's under it (between lobes, past the last), all of it.
        share = np.where(alpha[sl] > 0.01, 0.7, 1.0) * on
        colour[sl] = colour[sl] + (rib - colour[sl]) * share[..., None]
        alpha[sl] = np.maximum(alpha[sl], on)
        height[sl] = np.maximum(height[sl], 0.7 * on)
        thickness[sl] = np.maximum(thickness[sl], VEINED * on)


def paint_frond(seed: int, kind: Frond, size: int = 512, supersample: int = 2) -> Picture:
    """A frond up the picture (its base at the bottom, its tip at the top), its leaflets reaching the picture's sides at its widest."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    h, w = big * 2, big  # twice as tall as wide
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xs / w - 0.5          # across, -0.5 to 0.5
    v = 1.0 - ys / h          # up, 0 base to 1 tip
    colour = np.zeros((h, w, 3), np.float32)
    alpha = np.zeros((h, w), np.float32)
    height = np.zeros((h, w), np.float32)
    thickness = np.zeros((h, w), np.float32)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    rib = srgb_to_linear(np.array(kind.rib) / 255.0)
    for side in (-1.0, 1.0):
        for n in range(kind.leaflets):
            t = 0.05 + 0.93 * (n + rng.uniform(0.0, kind.leaflet_jitter)) / kind.leaflets   # where along the rib it leaves
            if kind.triangular:
                reach = 0.5 * frond_taper(t) * rng.uniform(0.9, 1.0)   # inside its strip, as a leaflet angled up reaches a narrower row
                if t > 0.9:
                    continue   # its tip a bare point: segments there come out as specks on so narrow a strip
            else:
                reach = 0.48 * math.sin(math.pi * min(t * 1.15, 1.0)) ** 0.6 * rng.uniform(0.85, 1.05)  # its length, of the width
            lean = kind.angle + rng.uniform(-0.1, 0.1)
            shade = rng.uniform(0.0, 1.0)
            # A leaflet: its middle line from (0, t) out along (side*cos lean, sin lean), curving back by droop, in pixels; one smooth shape round
            # it, quickly to its widest and narrowing to its tip, folded along its own midvein.
            steps = 12
            line = []
            for s_ in range(steps + 1):
                f = s_ / steps
                cx = side * reach * f * math.cos(lean)
                cy = t + reach * f * math.sin(lean) * 0.5 - kind.droop * reach * f * f * 0.5
                line.append(((cx + 0.5) * w, (1.0 - cy) * h))
            line = np.array(line, np.float32)
            if reach < 0.02:
                continue   # none to speak of, at the frond's very tip
            widest = kind.leaflet_width * w
            tall = widest * kind.leaflet_stretch
            x0, x1 = max(int(line[:, 0].min() - widest - 2), 0), min(int(line[:, 0].max() + widest + 3), w)
            y0, y1 = max(int(line[:, 1].min() - tall - 2), 0), min(int(line[:, 1].max() + tall + 3), h)
            if x0 >= x1 or y0 >= y1:
                continue
            if kind.pinnules > 0:
                # Its lobes as long as its own length allows: a short pinna's shorter, keeping their shape.
                _pinna(line, kind, widest * min(1.0, reach / 0.3) ** 0.5, shade, rng, colour, alpha, height, thickness, light, dark, rib, xs, ys)
                continue
            sl = (slice(y0, y1), slice(x0, x1))
            px, py = xs[sl], ys[sl]
            # Each pixel's nearest point on the line: how far from it, and how far along (0 at the rib, 1 at the tip).
            distance = np.full(px.shape, np.inf, np.float32)
            along = np.zeros(px.shape, np.float32)
            # Measured with the picture's height shrunk by the stretch, so the shape is broader up and down it.
            squeezed = line / np.array([1.0, kind.leaflet_stretch], np.float32)
            sy = py / kind.leaflet_stretch
            for k in range(steps):
                a, b = squeezed[k], squeezed[k + 1]
                ab = b - a
                length2 = max(float(ab @ ab), 1e-6)
                q = np.clip(((px - a[0]) * ab[0] + (sy - a[1]) * ab[1]) / length2, 0.0, 1.0)
                d = np.hypot(px - (a[0] + q * ab[0]), sy - (a[1] + q * ab[1]))
                nearer = d < distance
                distance = np.where(nearer, d, distance)
                along = np.where(nearer, (k + q) / steps, along)
            width = widest * np.clip(along * 10.0, 0.0, 1.0) * np.clip(1.0 - along, 0.0, 1.0) ** kind.leaflet_tip
            inside = np.clip(width - distance + 0.5, 0.0, 1.0) * (along < 0.999)
            if not inside.any():
                continue
            across = np.clip(distance / np.maximum(width, 1e-3), 0.0, 1.0)
            # Its own shade, darker by the rib, a little lighter to its edges; its midvein lighter.
            tone = np.clip(0.45 + 0.3 * (shade - 0.5) + 0.25 * along + 0.1 * across, 0, 1)
            leaf = dark + (light - dark) * tone[..., None]
            midvein = np.clip(1.0 - distance / max(0.12 * widest, 0.8), 0.0, 1.0) * (along > 0.05)
            leaf = leaf + (rib - leaf) * (0.45 * midvein)[..., None]
            take = inside > alpha[sl]
            colour[sl] = np.where(take[..., None], leaf, colour[sl])
            alpha[sl] = np.maximum(alpha[sl], inside)
            thickness[sl] = np.where(take, THIN + (VEINED - THIN) * midvein, thickness[sl])
            # Folded along its midvein: highest there, down to its edges.
            fold = (1.0 - across ** 2) * 0.6 * inside
            height[sl] = np.where(take, fold, height[sl])
    # The midrib over them, tapering to the tip.
    rib_width = (0.012 * (1.0 - v) + 0.003) * w
    # A fern's ends where its last segments do: past them, its strip is so narrow the rib would show as specks.
    on_rib = np.clip(rib_width - np.abs(u) * w + 0.5, 0, 1) * (v > 0.0) * (v < (0.9 if kind.triangular else 0.99))
    colour = colour * (1 - on_rib[..., None]) + rib * on_rib[..., None]
    alpha = np.maximum(alpha, on_rib)
    height = np.maximum(height, on_rib)
    thickness = np.maximum(thickness, WOODY * on_rib)
    occlusion = np.clip(1.0 - 0.4 * _blur(alpha, max(1, w // 200)) * (1.0 - height), 0.5, 1.0)
    normal = normal_from_height(height, alpha, strength=w / 48.0)
    # Its sheen following its shape: a little rougher off the crowns of its leaflets and lobes (never smoother than its own).
    roughness = _downsample(np.clip(kind.roughness + 0.1 * np.maximum(0.6 - height, 0.0), 0.2, 1.0), supersample)
    colour = painterly(_downsample(colour, supersample), seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    thickness = _downsample(thickness, supersample)
    # Colour under the clear texels, so mips keep the frond's.
    covered = alpha > 0.02
    filled = colour * covered[..., None]
    weight = covered.astype(np.float32)
    for radius in (1, 2, 4, 8, 16):
        spread = _blur(filled, radius)
        spread_w = _blur(weight, radius)
        need = weight < 0.5
        filled = np.where(need[..., None], spread / np.maximum(spread_w, 1e-6)[..., None] * (spread_w > 1e-4)[..., None], filled)
        weight = np.where(need, (spread_w > 1e-4).astype(np.float32), weight)
    # Further out, its mean colour: never black, which a far level's raised coverage would show (specks at a fern frond's tip).
    solid = alpha > 0.5
    mean = colour[solid].mean(axis=0) if solid.any() else np.zeros(3, np.float32)
    filled = np.where((weight < 0.5)[..., None], mean, filled)
    color_out = np.concatenate([linear_to_srgb(np.clip(filled, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, roughness, thickness, np.ones_like(alpha)], -1)
    return Picture(color_out, normal_out, orm, {'coverage': float(alpha.mean())})


@dataclass
class Blade:
    """A stiff blade-like leaf's picture (a rosette's): pointed, a pale edge and a darker heart, faint lines along it."""

    light: tuple[int, int, int] = (76, 100, 46)
    dark: tuple[int, int, int] = (24, 40, 16)
    edge: tuple[int, int, int] = (132, 136, 72)
    roughness: float = 0.45


def paint_blade(seed: int, kind: Blade, size: int = 256, supersample: int = 2) -> Picture:
    """A blade up the picture (base at the bottom), widest a fifth along, to a sharp tip."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    h, w = big * 4, big
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xs / w - 0.5
    v = 1.0 - ys / h
    half = 0.48 * np.where(v < 0.2, 0.7 + 1.5 * v, np.clip((1.0 - v) / 0.8, 0.0, 1.0) ** 0.9)
    across = np.abs(u) / np.maximum(half, 1e-4)
    alpha = np.clip((half - np.abs(u)) * w + 0.5, 0.0, 1.0) * (v < 0.995)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    edge = srgb_to_linear(np.array(kind.edge) / 255.0)
    tone = np.clip(0.25 + 0.65 * v + 0.15 * (rng.random() - 0.5), 0, 1)
    colour = dark + (light - dark) * tone[..., None]
    lines = 0.5 + 0.5 * np.cos(u * w / 3.0)
    colour = colour * (0.92 + 0.08 * lines)[..., None]
    rim = np.clip((across - 0.82) * 8.0, 0, 1)
    colour = colour + (edge - colour) * rim[..., None]
    height = (1.0 - across ** 2) * 0.8  # its fold: a groove down its middle seen from the inside is the shape's; here a ridge
    normal = normal_from_height(height * alpha, alpha, strength=w / 16.0)
    occlusion = np.clip(0.7 + 0.3 * v, 0, 1)
    # Thin, thicker down its fold and towards its base.
    thickness = (THIN + (VEINED - THIN) * np.clip(1.0 - across * 4.0, 0.0, 1.0) + 0.15 * np.clip(0.3 - v, 0.0, 0.3) / 0.3) * alpha
    thickness = _downsample(thickness, supersample)
    colour = painterly(_downsample(colour, supersample), seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    color_out = np.concatenate([linear_to_srgb(np.clip(colour, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, np.full_like(alpha, kind.roughness), thickness, np.ones_like(alpha)], -1)
    return Picture(color_out, normal_out, orm)


def _cells(h: int, w: int, size: float, rng: np.random.Generator) -> tuple[np.ndarray, np.ndarray]:
    """Polygonal cells over h by w pixels, about size pixels across (a jittered grid's Voronoi cells, as a leaf's veins net it into areoles):
    for each pixel, how far it lies inside its cell from the nearest edge, in pixels, and how far from its cell's own point."""
    rows, cols = int(np.ceil(h / size)) + 4, int(np.ceil(w / size)) + 4
    points = rng.random((rows, cols, 2)).astype(np.float32)
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    row, col = np.floor(ys / size).astype(np.int32), np.floor(xs / size).astype(np.int32)
    first = np.full((h, w), np.inf, np.float32)
    second = np.full((h, w), np.inf, np.float32)
    # Five cells each way: a point jittered over its whole cell can be nearer, as the second nearest, from two cells away.
    for dy in (-2, -1, 0, 1, 2):
        for dx in (-2, -1, 0, 1, 2):
            r, c = row + dy, col + dx
            point = points[np.clip(r + 2, 0, rows - 1), np.clip(c + 2, 0, cols - 1)]
            d = np.hypot(xs - (c + point[..., 1]) * size, ys - (r + point[..., 0]) * size)
            second = np.where(d < first, first, np.minimum(second, d))
            first = np.minimum(first, d)
    return 0.5 * (second - first), first


@dataclass
class BroadLeaf:
    """A broad leaf's picture (a forest floor plant's): widest near halfway, rounding to a short point, a pale midrib and side veins curving to
    its tip with finer ones netted between, mottled with lighter patches, darker at its rim; its roughness broken up by them."""

    light: tuple[int, int, int] = (82, 108, 50)
    dark: tuple[int, int, int] = (16, 28, 11)
    rib: tuple[int, int, int] = (118, 132, 70)
    veins: int = 9                # each side
    mottle: float = 0.45          # how much lighter its light patches
    vein_light: float = 0.35      # how far its veins go towards the rib's colour
    net_cells: float = 9.0        # the coarser net of veins: meshes across its width
    areoles: float = 30.0         # the small cells inside them, across its width
    pointed: float = 0.0          # 0 rounding to a short point, 1 narrowing straight to a long one (a vine's leaf)
    roughness: float = 0.45


def paint_broad_leaf(seed: int, kind: BroadLeaf, size: int = 256, supersample: int = 2) -> Picture:
    """A leaf up the picture (its stalk at the bottom), three times as tall as wide."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    h, w = big * 3, big
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xs / w - 0.5
    v = 1.0 - ys / h
    # Its outline: a short stalk, then out to its widest near halfway and rounding in to a short point.
    leaf_v = np.clip((v - 0.06) / 0.93, 0.0, 1.0)
    upper = np.maximum(leaf_v - 0.45, 0.0) / 0.55
    tip = (1.0 - kind.pointed) * np.clip(1.0 - upper ** 1.8, 0.0, 1.0) ** 0.75 + kind.pointed * np.clip(1.0 - upper, 0.0, 1.0) ** 1.2
    half = 0.47 * np.where(leaf_v < 0.45, np.sin(np.minimum(leaf_v / 0.45, 1.0) * math.pi / 2) ** 0.6, tip) * (v > 0.06)
    stalk = (v <= 0.06) * 0.025
    half = np.maximum(half, stalk)
    across = np.abs(u) / np.maximum(half, 1e-4)
    alpha = np.clip((half - np.abs(u)) * w + 0.5, 0.0, 1.0) * (v < 0.995)
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    rib = srgb_to_linear(np.array(kind.rib) / 255.0)
    # Lighter towards its edges and tip where it catches the light, darker by the midrib where it folds.
    tone = np.clip(0.3 + 0.35 * leaf_v + 0.35 * across + 0.1 * (rng.random() - 0.5), 0, 1)
    colour = dark + (light - dark) * tone[..., None]
    # Lighter patches over it, soft-edged, broad and fine.
    def field(radius: int) -> np.ndarray:
        noise = _blur(rng.random((h, w)).astype(np.float32), max(1, radius))
        return (noise - noise.mean()) / max(float(noise.std()), 1e-6)
    broad, fine = field(w // 10), field(w // 40)
    patches = np.clip(0.5 * broad + 0.25, 0.0, 1.0)
    colour = colour * (1.0 + kind.mottle * patches[..., None]) * (1.0 + 0.14 * fine[..., None])
    height = (1.0 - across ** 2) * 0.5 + 0.02 * fine          # its blade a little uneven
    # Its veins, as a leaf's are: side veins from the midrib out and up towards the tip; between them a coarser net of smaller veins, and in
    # each mesh of that net small polygonal cells (areoles) bounded by the finest; each cell a little domed between its sunk veins.
    vein = np.zeros_like(u)
    for n in range(kind.veins):
        start = 0.08 + 0.8 * (n + rng.uniform(0.2, 0.6)) / kind.veins
        along = v - start - np.abs(u) * 1.6 * (1.0 - 0.4 * across)   # rising from the rib as it goes out
        vein = np.maximum(vein, np.clip(1.5 - np.abs(along) * h / 3.0, 0, 1) * (across < 0.94))
    inside = (across < 0.95) * (v > 0.07)
    coarse_edge, _ = _cells(h, w, w / kind.net_cells, rng)
    fine_edge, fine_middle = _cells(h, w, w / kind.areoles, rng)
    net = np.clip(1.0 - coarse_edge / (0.006 * w), 0.0, 1.0) * inside
    areole = np.clip(1.0 - fine_edge / (0.0035 * w), 0.0, 1.0) * inside
    dome = np.clip(fine_edge / (0.012 * w), 0.0, 1.0) * inside
    on_rib = np.clip(0.012 * w * (1.2 - v) - np.abs(u) * w + 0.5, 0, 1) * (v < 0.97)
    veins = np.maximum(vein, np.maximum(0.75 * net, 0.5 * areole))
    # Darker at its rim, where the blade thins; its veins a little lighter than the blade, its cells a little lighter in their middles.
    rim = np.clip((across - 0.8) * 5.0, 0.0, 1.0)
    colour = colour * (1.0 + 0.06 * dome[..., None]) * (1.0 - 0.3 * rim[..., None])
    colour = colour + (rib - colour) * (kind.vein_light * veins)[..., None]
    colour = colour + (rib - colour) * on_rib[..., None]
    height = height - 0.32 * vein - 0.12 * net - 0.06 * areole + 0.04 * dome + 0.25 * on_rib
    normal = normal_from_height(height * alpha, alpha, strength=w / 14.0)
    occlusion = np.clip(0.65 + 0.35 * leaf_v - 0.15 * vein - 0.1 * net - 0.06 * areole, 0, 1)
    # Its sheen broken up: rougher in the veins and the patches, smoother on the rib and the cells' domes.
    roughness = np.clip(kind.roughness + 0.1 * veins + 0.08 * broad - 0.06 * dome - 0.1 * on_rib, 0.2, 1.0)
    thickness = np.clip(THIN + (VEINED - THIN) * np.maximum(vein, 0.5 * net) + (WOODY - THIN) * on_rib + (WOODY - THIN) * (v <= 0.06), 0.0, 1.0)
    thickness = _downsample(thickness * alpha, supersample)
    colour = painterly(_downsample(colour, supersample), seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    roughness = _downsample(roughness, supersample)
    color_out = np.concatenate([linear_to_srgb(np.clip(colour, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, roughness, thickness, np.ones_like(alpha)], -1)
    return Picture(color_out, normal_out, orm)


def _strip(mesh: Mesh, points: list[np.ndarray], widths: list[float], fold: float, up_hint: np.ndarray, sway: list[float], occlusion: list[float],
           shade: float = 1.0, spans: list[float] | None = None) -> None:
    """A folded strip along points: three corners across it at each (an edge, the middle, the other edge), the edges raised by fold of its
    width (a V, its leaflets angled up from the midrib); uvs across 0 to 1, up its length 0 (base) to 1 (tip) as the picture runs (v down);
    shade its colour (COLOR_0, 1 as painted); spans, each row's share of the picture's width across it about its middle (all of it without):
    a picture as narrow as the strip, its texels kept square."""
    rows = []
    count = len(points)
    for i, p in enumerate(points):
        ahead = points[min(i + 1, count - 1)] - points[max(i - 1, 0)]
        ahead /= max(np.linalg.norm(ahead), 1e-6)
        side = np.cross(ahead, up_hint)
        if np.linalg.norm(side) < 1e-4:
            side = np.cross(ahead, np.array([1.0, 0.0, 0.0]))
        side /= np.linalg.norm(side)
        face = np.cross(side, ahead)
        face /= max(np.linalg.norm(face), 1e-6)
        if face[1] < 0:
            face = -face
        t = i / (count - 1)
        half = 0.5 * widths[i]
        row = []
        for k, a in enumerate((-1.0, 0.0, 1.0)):
            q = p + side * a * half + face * abs(a) * fold * half
            normal = face * 0.85 + side * a * 0.35
            normal /= np.linalg.norm(normal)
            span = 1.0 if spans is None else spans[i]
            row.append(mesh.add(q, normal, (0.5 + 0.5 * a * span, 1.0 - t), (sway[i], t), occlusion[i], (shade, shade, shade)))
        rows.append(row)
    for i in range(count - 1):
        for k in range(2):
            a, b, c, d = rows[i][k], rows[i][k + 1], rows[i + 1][k], rows[i + 1][k + 1]
            mesh.triangle(a, c, b)
            mesh.triangle(b, c, d)


@dataclass
class PalmCrown:
    fronds: tuple[int, int] = (20, 24)
    length: tuple[float, float] = (0.95, 1.15)  # a frond's length, of the crown's half width (fitted later)
    width: float = 0.5                          # its width at its widest, of its length
    rise: tuple[float, float] = (0.15, 1.1)     # how steeply fronds leave the hub, radians up from level: the young ones upright
    droop: float = 0.7                           # how far a frond's tip falls under its own weight, of its length
    fold: float = 0.35                           # how deep its V
    segments: int = 10
    shade: tuple[float, float] = (1.0, 1.0)      # each frond's colour, between these (COLOR_0)
    triangular: bool = False                     # a fern's: each frond widest at its base, to a point (frond_taper, as its picture)


def palm_crown(seed: int, kind: PalmCrown, level: int = 0) -> tuple[Mesh, dict]:
    """A palm's crown: fronds arching out from the hub (the origin, the trunk's top), all round, the higher ones younger and more upright, each
    drooping to its tip. Returns the fronds' mesh and notes (its hub and box)."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)   # apart, so a kind without shades draws as it did
    fronds = Mesh()
    count = int(rng.integers(kind.fronds[0], kind.fronds[1] + 1))
    if level > 0:
        count = max(6, count * 2 // 3)
    segments = kind.segments if level == 0 else max(4, kind.segments // 2)
    golden = math.pi * (3 - math.sqrt(5))
    for n in range(count):
        heading = golden * n + rng.uniform(-0.2, 0.2)
        young = n / max(count - 1, 1)                     # later fronds younger, standing up
        rise = kind.rise[0] + (kind.rise[1] - kind.rise[0]) * young ** 1.5 + rng.uniform(-0.1, 0.1)
        length = rng.uniform(*kind.length) * (1.0 - 0.35 * young)
        out = np.array([math.cos(heading), 0.0, math.sin(heading)])
        start = np.array([0.0, 0.03 * young, 0.0])
        points, widths, spans, sway, occlusion = [], [], [], [], []
        for s in range(segments + 1):
            t = s / segments
            along = length * t
            p = start + out * along * math.cos(rise) + np.array([0.0, along * math.sin(rise) - kind.droop * length * t * t * (1.0 - 0.6 * young), 0.0])
            points.append(p)
            if kind.triangular:
                # As wide as the frond's outline, taking only that share of its picture across, so its lobes keep their shape.
                widths.append(kind.width * length * max(frond_taper(t), 0.04))
                spans.append(max(frond_taper(t), 0.04))
            else:
                widths.append(kind.width * length * (math.sin(math.pi * min(t * 1.3 + 0.05, 1.0)) ** 0.6) * (1.0 - 0.5 * t))
            sway.append(t)
            occlusion.append(0.55 + 0.45 * t)
        _strip(fronds, points, widths, kind.fold, np.array([0.0, 1.0, 0.0]), sway, occlusion, float(shades.uniform(*kind.shade)),
               spans if kind.triangular else None)
    everything = np.array(fronds.positions)
    return fronds, {'triangles': fronds.triangles, 'fronds': count, 'low': everything.min(0).tolist(), 'high': everything.max(0).tolist()}


@dataclass
class Rosette:
    blades: tuple[int, int] = (32, 38)
    length: tuple[float, float] = (0.5, 0.75)
    width: float = 0.42
    rise: tuple[float, float] = (0.2, 1.05)   # radians up from level: the outer ones low, the inner ones near upright
    curl: float = 0.08                          # how far a blade bends out and down near its tip, of its length
    fold: float = 0.5
    segments: int = 5
    shade: tuple[float, float] = (1.0, 1.0)     # each blade's colour, between these (COLOR_0)


def rosette(seed: int, kind: Rosette, level: int = 0) -> tuple[Mesh, dict]:
    """A rosette of stiff blades from its heart (the origin, on the ground), outer ones low and long, inner ones upright and shorter."""
    rng = np.random.default_rng(seed)
    shades = np.random.default_rng(seed + 1000)   # apart, so a kind without shades draws as it did
    blades = Mesh()
    count = int(rng.integers(kind.blades[0], kind.blades[1] + 1))
    if level > 0:
        count = max(8, count // 2)
    segments = kind.segments if level == 0 else 3
    golden = math.pi * (3 - math.sqrt(5))
    for n in range(count):
        heading = golden * n + rng.uniform(-0.25, 0.25)
        inner = 1.0 - n / max(count - 1, 1)               # the first the outermost
        rise = kind.rise[0] + (kind.rise[1] - kind.rise[0]) * (1.0 - inner) + rng.uniform(-0.1, 0.1)
        length = rng.uniform(*kind.length) * (0.7 + 0.3 * inner)
        out = np.array([math.cos(heading), 0.0, math.sin(heading)])
        points, widths, sway, occlusion = [], [], [], []
        for s in range(segments + 1):
            t = s / segments
            along = length * t
            p = out * along * math.cos(rise) + np.array([0.0, along * math.sin(rise), 0.0]) + (out * 0.6 - np.array([0, 1.0, 0])) * kind.curl * length * t ** 3
            points.append(p)
            widths.append(kind.width * length * (1.0 - 0.2 * t))
            sway.append(t * 0.5)
            occlusion.append(0.5 + 0.5 * t)
        _strip(blades, points, widths, kind.fold, np.array([0.0, 1.0, 0.0]), sway, occlusion, float(shades.uniform(*kind.shade)))
    everything = np.array(blades.positions)
    return blades, {'triangles': blades.triangles, 'blades': count, 'low': everything.min(0).tolist(), 'high': everything.max(0).tolist()}
