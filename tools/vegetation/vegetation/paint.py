"""Pictures painted in code for generated plants: leaf clusters and bark, as glTF metallic-roughness sets (base colour with alpha, a
tangent-space normal map, occlusion-roughness-metal). Every value comes from the parameters and a seed, so the same call paints the same
picture on every machine; nothing is traced from the game's art."""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

from .colour import linear_to_srgb, srgb_to_linear


@dataclass
class Leaves:
    """A kind of leaf and how a twig carries it. Colours are sRGB, as painted; lengths are shares of a cluster's cell."""

    light: tuple[int, int, int] = (72, 100, 42)    # a leaf in its full colour
    dark: tuple[int, int, int] = (20, 32, 16)       # the darkest a leaf is painted
    vein: tuple[int, int, int] = (82, 100, 52)     # its midrib and veins
    twig: tuple[int, int, int] = (70, 54, 38)
    length: tuple[float, float] = (0.2, 0.27)      # a leaf's length, smallest to largest
    forks: tuple[int, int] = (2, 3)                 # side shoots off a twig
    width: float = 0.42                             # its width at its widest, of its length
    widest: float = 0.38                            # how far along it's widest
    tip: float = 1.6                                # how sharply it narrows to its tip
    per_twig: tuple[int, int] = (11, 15)
    hue_spread: float = 0.08                        # how much leaves differ in colour
    roughness: float = 0.55
    fold: float = 0.55                              # how sharply each leaf is folded along its midrib (normal map)
    micro_shadow: float = 0.4                       # how much of a leaf's shadow on the leaf under it is painted into its colour


@dataclass
class Picture:
    """A painted picture set, each width by height by 4 (sRGB colour and alpha; normal xyz and 1; occlusion, roughness, metal, 1)."""

    color: np.ndarray
    normal: np.ndarray
    orm: np.ndarray
    notes: dict = field(default_factory=dict)


# A leaf's thickness, as a plant's material map holds it in its blue (glTF's metal, which plants never are): how little light passes through.
# A blade's thin (0: as much as the foliage light lets through any leaf, as it was tuned), its veins and midrib less so, a stalk or a twig
# hardly lets any through.
THIN = 0.0
VEINED = 0.35
WOODY = 0.85


def _leaf_half_width(along: np.ndarray, kind: Leaves) -> np.ndarray:
    """A leaf's half width at a place along it (0 its stalk, 1 its tip), of its length: ovate, its tip drawn out."""
    t = np.clip(along, 0.0, 1.0)
    rise = np.where(t < kind.widest, np.sin(0.5 * math.pi * np.minimum(t / kind.widest, 1.0)) ** 0.7, 1.0)
    fall = np.where(t > kind.widest, (1.0 - (t - kind.widest) / (1.0 - kind.widest)) ** kind.tip, 1.0)
    shape = np.where(t < kind.widest, rise, np.sqrt(np.clip(1.0 - (np.maximum(t - kind.widest, 0) / (1.0 - kind.widest)) ** 2, 0, 1)) * fall ** 0.35)
    return 0.5 * kind.width * shape


def _value_noise(rng: np.random.Generator, size: int, cells: int) -> np.ndarray:
    """A smooth noise over size by size, cells to the side, 0 to 1, tiling."""
    lattice = rng.random((cells, cells))
    coords = np.arange(size) * cells / size
    i0 = np.floor(coords).astype(int) % cells
    i1 = (i0 + 1) % cells
    f = coords - np.floor(coords)
    f = f * f * (3 - 2 * f)
    rows = lattice[i0][:, i0] * (1 - f)[None, :] + lattice[i0][:, i1] * f[None, :]
    rows1 = lattice[i1][:, i0] * (1 - f)[None, :] + lattice[i1][:, i1] * f[None, :]
    return rows * (1 - f)[:, None] + rows1 * f[:, None]


def _blur(image: np.ndarray, radius: int) -> np.ndarray:
    """A box blur, three passes (near a Gaussian), edges clamped."""
    out = image.astype(np.float32)
    for _ in range(3):
        for axis in (0, 1):
            padded = np.pad(out, [(radius, radius) if a == axis else (0, 0) for a in range(out.ndim)], mode='edge')
            summed = np.cumsum(padded, axis=axis, dtype=np.float64)
            summed = np.concatenate([np.zeros_like(np.take(summed, [0], axis=axis)), summed], axis=axis)
            hi = np.take(summed, np.arange(2 * radius + 1, summed.shape[axis]), axis=axis)
            lo = np.take(summed, np.arange(0, summed.shape[axis] - 2 * radius - 1), axis=axis)
            out = ((hi - lo) / (2 * radius + 1)).astype(np.float32)
    return out


def _field(rng: np.random.Generator, h: int, w: int, radius: float, tiling: bool = False) -> np.ndarray:
    """Smooth noise of about radius pixels' grain, mean 0 and one standard deviation 1; tiling, seamless across its edges."""
    noise = rng.random((h, w)).astype(np.float32)
    if tiling:
        noise = _blur(np.tile(noise, (3, 3)), max(1, int(radius)))[h:2 * h, w:2 * w]
    else:
        noise = _blur(noise, max(1, int(radius)))
    return (noise - noise.mean()) / max(float(noise.std()), 1e-6)


def painterly(colour: np.ndarray, seed: int, strength: float = 1.0, tiling: bool = False) -> np.ndarray:
    """Dark Cloud's painted look over a picture's colour (linear light): broad patches lighter and a little warmer or darker and cooler, a
    middle scale of mottling and a fine grain, as its own textures are painted, never a flat gradient (the owner, 2026-12-08). Its own random
    numbers (from seed), so a painter's shapes stay as they were; tiling, seamless (bark wrapping round a branch)."""
    rng = np.random.default_rng(seed + 2000)
    h, w = colour.shape[:2]
    broad, mid, fine = (_field(rng, h, w, w / 6, tiling), _field(rng, h, w, w / 24, tiling), _field(rng, h, w, 1, tiling))
    light = 1.0 + strength * (0.22 * broad + 0.12 * mid + 0.06 * fine)
    warm = strength * 0.07 * (broad + 0.5 * mid)
    tint = np.stack([1.0 + warm, 1.0 + 0.4 * warm, 1.0 - warm], -1)
    return np.clip(colour * light[..., None] * tint, 0.0, None)


def paint_twig(rng: np.random.Generator, kind: Leaves, size: int) -> dict[str, np.ndarray]:
    """One cluster: a twig from the cell's lower middle up across it, leaves on stalks along both sides, painted at size by size.
    Returns linear colour, alpha, height (for the normal map) and occlusion, all floats."""
    colour = np.zeros((size, size, 3), np.float32)
    alpha = np.zeros((size, size), np.float32)
    height = np.zeros((size, size), np.float32)
    thickness = np.zeros((size, size), np.float32)
    occlusion = np.ones((size, size), np.float32)
    ys, xs = np.mgrid[0:size, 0:size].astype(np.float32) / size

    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    vein = srgb_to_linear(np.array(kind.vein) / 255.0)
    twig_colour = srgb_to_linear(np.array(kind.twig) / 255.0)

    # The twig: a gentle curve from the bottom middle to near the top, and side shoots forking off it, each carrying leaves.
    def curve(start, angle, length, bend):
        def at(t):
            a = angle + bend * t
            # integrate a constant-curvature arc
            if abs(bend) < 1e-4:
                return start + length * t * np.array([math.cos(angle), math.sin(angle)])
            return start + length / bend * np.array([math.sin(a) - math.sin(angle), -math.cos(a) + math.cos(angle)])
        return at

    main = curve(np.array([0.5 + rng.uniform(-0.04, 0.04), 0.97]), -math.pi / 2 + rng.uniform(-0.15, 0.15), 0.6, rng.uniform(-0.5, 0.5))
    shoots = [(main, 1.0, 0.0)]
    for n in range(int(rng.integers(kind.forks[0], kind.forks[1] + 1))):
        t = rng.uniform(0.18, 0.6)
        at = main(t)
        ahead = main(min(t + 0.01, 1.0)) - at
        heading = math.atan2(ahead[1], ahead[0])
        side = -1.0 if n % 2 == 0 else 1.0
        shoots.append((curve(at, heading + side * rng.uniform(0.5, 0.85), rng.uniform(0.26, 0.36), -side * rng.uniform(0.3, 0.9)), rng.uniform(0.55, 0.8), t))

    leaves = []
    for shoot, scale, joined in shoots:
        count = max(3, int(rng.integers(kind.per_twig[0], kind.per_twig[1] + 1) * (0.6 if scale < 1.0 else 1.0)))
        for n in range(count):
            t = 0.12 + 0.88 * (n + rng.uniform(0.0, 0.6)) / count
            side = -1.0 if n % 2 == 0 else 1.0
            at = shoot(min(t, 1.0))
            ahead = shoot(min(t + 0.01, 1.0)) - at
            heading = math.atan2(ahead[1], ahead[0])
            spread = (1.05 - 0.6 * t) * side + rng.uniform(-0.25, 0.25)
            length = rng.uniform(*kind.length) * (1.0 - 0.25 * t) * (0.75 + 0.25 * scale)
            leaves.append((joined + t * 0.5, at, heading + spread, length, rng.uniform(-1.0, 1.0) * kind.hue_spread, rng.uniform()))
        end = shoot(1.0)
        ahead = end - shoot(0.99)
        leaves.append((joined + 0.6, end, math.atan2(ahead[1], ahead[0]) + rng.uniform(-0.15, 0.15), kind.length[1] * (0.75 + 0.25 * scale),
                       rng.uniform(-1, 1) * kind.hue_spread, rng.uniform()))
    leaves.sort(key=lambda leaf: leaf[0])

    # The twig itself, under the leaves.
    for shoot, scale, _ in shoots:
        for s in np.linspace(0.0, 1.0, 160):
            p = shoot(s)
            r = (0.010 - 0.006 * s) * scale
            d = np.hypot(xs - p[0], ys - p[1])
            inside = np.clip((r - d) * size, 0.0, 1.0)
            colour = colour * (1 - inside[..., None]) + twig_colour * inside[..., None]
            alpha = np.maximum(alpha, inside)
            height = np.maximum(height, inside * 0.3)
            thickness = np.maximum(thickness, inside * WOODY)

    # Leaves lower on the twig lie under the ones above: painted from the base up, each shading what it covers a little.
    for t, at, angle, length, hue, shade in leaves:
        stalk = 0.06 * length
        direction = np.array([math.cos(angle), math.sin(angle)])
        across = np.array([-direction[1], direction[0]])
        start = at + direction * stalk
        rel_x = xs - start[0]
        rel_y = ys - start[1]
        along = (rel_x * direction[0] + rel_y * direction[1]) / length
        side = (rel_x * across[0] + rel_y * across[1]) / length
        # A slight sideways curve, so no two leaves are straight copies.
        curve = 0.06 * rng.uniform(-1, 1)
        side = side - curve * np.sin(math.pi * np.clip(along, 0, 1))
        half = _leaf_half_width(along, kind)
        edge = (half - np.abs(side)) * length * size  # in pixels, positive inside
        inside = np.clip(edge + 0.5, 0.0, 1.0) * (along >= 0) * (along <= 1)
        if not inside.any():
            continue
        # Its shadow on what's under it, before it's painted.
        cast = _blur(inside, max(1, size // 96))
        occlusion = occlusion * (1.0 - 0.55 * np.roll(np.roll(cast, size // 128, 0), size // 160, 1) * (alpha > 0))
        across_share = np.clip(np.abs(side) / np.maximum(half, 1e-4), 0, 1)
        # Colour: lighter at its tip and along the middle, darker at its base and edges; veins lighter lines.
        tone = np.clip(0.4 + 0.45 * along - 0.3 * across_share ** 2 + 0.45 * (shade - 0.5), 0.0, 1.0)
        leaf = dark + (light - dark) * tone[..., None]
        leaf = leaf * np.array([1.0 + hue * 0.6, 1.0, 1.0 - hue])  # warmer or cooler
        midrib = np.clip(1.0 - np.abs(side) * size * length / (0.9 + 1.4 * (1 - along)), 0, 1) * (along < 0.95)
        # Secondary veins: lines leaving the midrib at an angle towards the tip.
        vein_phase = (along * 9.0 - np.abs(side) * 9.0 / 0.7) % 1.0
        veins = np.clip(1.0 - np.abs(vein_phase - 0.5) * size * length / 6.0, 0, 1) * (across_share < 0.85) * (along > 0.08) * (along < 0.9)
        leaf = leaf + (vein - leaf) * np.clip(midrib * 0.8 + veins * 0.25, 0, 1)[..., None]
        # The stalk.
        stalk_d = np.abs(side) * length * size
        stalk_in = np.clip(1.2 - stalk_d, 0, 1) * (along < 0) * (along > -stalk / length)
        mask = np.maximum(inside, stalk_in)
        colour = colour * (1 - mask[..., None]) + np.where(stalk_in[..., None] > inside[..., None], twig_colour, leaf) * mask[..., None]
        alpha = np.maximum(alpha, mask)
        thickness = np.where(stalk_in > inside, np.maximum(thickness, WOODY * stalk_in),
                             np.where(inside > 0.5, THIN + (VEINED - THIN) * np.clip(midrib + 0.3 * veins, 0.0, 1.0), thickness))
        # Height: folded along its midrib, its tip bending down a little, laid above what's under it.
        fold = (1.0 - across_share) * kind.fold
        droop = -0.25 * np.clip(along - 0.6, 0, 1)
        leaf_height = 1.0 + fold + droop + 0.5 * t
        height = np.where(inside > 0.5, leaf_height, height)
        occlusion = np.where(inside > 0.5, np.maximum(occlusion, 0.92 + 0.08 * (1 - across_share)), occlusion)
    return {'colour': colour, 'alpha': alpha, 'height': height, 'occlusion': occlusion, 'thickness': thickness}


def normal_from_height(height: np.ndarray, alpha: np.ndarray, strength: float) -> np.ndarray:
    """A tangent-space normal map (glTF: +x right, +y up in the picture) from a height, its slopes softened over a pixel."""
    h = _blur(height, 1)
    dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5 * strength
    dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5 * strength
    n = np.stack([-dx, dy, np.ones_like(h)], -1)  # the picture's rows run down, glTF's +y up
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    n = np.where(alpha[..., None] > 0.01, n, np.array([0.0, 0.0, 1.0]))
    return n


def _downsample(image: np.ndarray, factor: int) -> np.ndarray:
    h, w = image.shape[:2]
    return image.reshape(h // factor, factor, w // factor, factor, *image.shape[2:]).mean(axis=(1, 3))


def leaf_clusters(seed: int, kind: Leaves, size: int = 1024, cells: int = 2, supersample: int = 2) -> Picture:
    """A picture of cells by cells leaf clusters, each a twig of its own, at size by size: a leaf card's art."""
    rng = np.random.default_rng(seed)
    big = size * supersample
    cell = big // cells
    colour = np.zeros((big, big, 3), np.float32)
    alpha = np.zeros((big, big), np.float32)
    height = np.zeros((big, big), np.float32)
    occlusion = np.ones((big, big), np.float32)
    thickness = np.zeros((big, big), np.float32)
    for row in range(cells):
        for col in range(cells):
            twig = paint_twig(rng, kind, cell)
            sl = (slice(row * cell, (row + 1) * cell), slice(col * cell, (col + 1) * cell))
            colour[sl] = twig['colour']
            alpha[sl] = twig['alpha']
            height[sl] = twig['height']
            occlusion[sl] = twig['occlusion']
            thickness[sl] = twig['thickness']
    # A little mottling, no two places of a leaf quite the same.
    mottle = _value_noise(rng, big, 64)
    colour *= (0.9 + 0.2 * mottle)[..., None]
    # A leaf's shadow on the leaf under it, in its colour too, mildly (micro-shadow): the sun's shadow map is far too coarse to cast it.
    colour *= (1.0 - kind.micro_shadow * (1.0 - occlusion))[..., None]
    normal = normal_from_height(height * supersample, alpha, strength=big / 64.0)

    colour = _downsample(colour, supersample)
    colour = painterly(colour, seed)
    alpha = _downsample(alpha, supersample)
    normal = _downsample(normal, supersample)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-6)
    occlusion = _downsample(occlusion, supersample)
    thickness = _downsample(thickness, supersample)

    # Colour bled out under clear texels, so filtering and mips at the cutout's edge take leaf colour, not black.
    covered = alpha > 0.02
    filled = colour * covered[..., None]
    weight = covered.astype(np.float32)
    for radius in (1, 2, 4, 8, 16):
        spread = _blur(filled, radius)
        spread_w = _blur(weight, radius)
        need = weight < 0.5
        filled = np.where(need[..., None], spread / np.maximum(spread_w, 1e-6)[..., None] * (spread_w > 1e-4)[..., None], filled)
        weight = np.where(need, (spread_w > 1e-4).astype(np.float32), weight)
    # Further out, its mean colour: never black, which a far level's raised coverage would show as specks.
    solid = alpha > 0.5
    mean = colour[solid].mean(axis=0) if solid.any() else np.zeros(3, np.float32)
    filled = np.where((weight < 0.5)[..., None], mean, filled)

    color_out = np.concatenate([linear_to_srgb(np.clip(filled, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, np.ones_like(alpha)[..., None]], -1)
    orm = np.stack([occlusion, np.full_like(alpha, kind.roughness), thickness, np.ones_like(alpha)], -1)
    # Each cluster's own rectangle, in uvs, its twig's base at the middle of its lower edge: what a leaf card shows.
    rects = []
    step = size // cells
    for row in range(cells):
        for col in range(cells):
            cell_alpha = alpha[row * step:(row + 1) * step, col * step:(col + 1) * step]
            ys_in, xs_in = np.nonzero(cell_alpha > 0.02)
            reach = max(step / 2 - xs_in.min(), xs_in.max() + 1 - step / 2) + 2
            top = max(ys_in.min() - 2, 0)
            rects.append(((col * step + step / 2 - reach) / size, (row * step + top) / size,
                          (col * step + step / 2 + reach) / size, (row + 1) * step / size))
    coverage = float(alpha.mean())
    return Picture(color_out, normal_out, orm, {'coverage': coverage, 'cells': cells, 'rects': rects})


@dataclass
class Bark:
    light: tuple[int, int, int] = (96, 80, 60)
    dark: tuple[int, int, int] = (44, 36, 28)
    moss: tuple[int, int, int] = (70, 84, 44)
    ridges: int = 9           # vertical ridges across the picture (it wraps round a branch once)
    roughness: float = 0.85


def bark(seed: int, kind: Bark, size: int = 512) -> Picture:
    """Bark: ridged and furrowed along a branch (the picture's v), tiling both ways."""
    rng = np.random.default_rng(seed)
    warp = _value_noise(rng, size, 8) * 2 - 1
    fine = _value_noise(rng, size, 48)
    coarse = _value_noise(rng, size, 6)
    ys, xs = np.mgrid[0:size, 0:size].astype(np.float32) / size
    ridge_phase = (xs * kind.ridges + 0.35 * warp + 0.15 * np.sin(ys * 2 * math.pi * 3 + xs * 7)) % 1.0
    ridge = 1.0 - np.abs(ridge_phase - 0.5) * 2.0
    ridge = np.clip(ridge * 1.3, 0, 1) ** 0.6
    # Cracks across the ridges.
    crack_phase = (ys * 14 + 0.4 * warp + xs * 3) % 1.0
    cracks = np.clip(1.0 - np.abs(crack_phase - 0.5) * 18.0, 0, 1) * (fine > 0.55)
    height = ridge * 0.8 + fine * 0.3 - cracks * 0.6
    light = srgb_to_linear(np.array(kind.light) / 255.0)
    dark = srgb_to_linear(np.array(kind.dark) / 255.0)
    moss = srgb_to_linear(np.array(kind.moss) / 255.0)
    colour = dark + (light - dark) * np.clip(height * 0.8 + 0.1, 0, 1)[..., None]
    mossy = np.clip((coarse - 0.55) * 4.0, 0, 1) * np.clip(1.0 - ridge, 0, 1)
    colour = colour + (moss - colour) * (mossy * 0.6)[..., None]
    alpha = np.ones((size, size), np.float32)
    normal = normal_from_height(height, alpha, strength=size / 40.0)
    occlusion = np.clip(0.55 + 0.45 * ridge, 0, 1)
    colour = painterly(colour, seed, 0.7, tiling=True)
    color_out = np.concatenate([linear_to_srgb(np.clip(colour, 0, 1)), alpha[..., None]], -1)
    normal_out = np.concatenate([normal * 0.5 + 0.5, alpha[..., None]], -1)
    orm = np.stack([occlusion, np.full_like(alpha, kind.roughness), np.zeros_like(alpha), alpha], -1)
    return Picture(color_out, normal_out, orm)
