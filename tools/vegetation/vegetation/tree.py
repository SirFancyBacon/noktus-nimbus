"""A broad-leaved tree's crown and the limbs carrying it, as Norune's trees have: a cloud of rounded lobes of leaf clusters on limbs that
rise from the top of the game's own trunk. The crown is made to a unit size (its width 2, its height crown_height, the trunk's top at
the origin) and fitted to the game's crown where it's placed."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from .mesh import Mesh


@dataclass
class Crown:
    lobes: tuple[int, int] = (10, 13)     # rounded masses of leaves
    lobe_size: tuple[float, float] = (0.36, 0.5)  # their radius, of the crown's half width
    height: float = 1.35                  # the crown's height, of its half width
    base: float = 0.15                    # how far above the trunk's top the crown's underside is, of its half width
    cards: int = 1000                     # leaf cards at the nearest level
    card_size: tuple[float, float] = (0.3, 0.42)  # a card's side, of the crown's half width
    limb_radius: float = 0.07             # a limb's radius where it leaves the trunk, of the crown's half width
    sides: int = 6                        # a limb's sides


def _frame(direction: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Two unit vectors across a direction."""
    helper = np.array([0.0, 1.0, 0.0]) if abs(direction[1]) < 0.9 else np.array([1.0, 0.0, 0.0])
    side = np.cross(direction, helper)
    side /= np.linalg.norm(side)
    return side, np.cross(side, direction)


def _bezier(p0, p1, p2, p3, t):
    u = 1.0 - t
    return u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3


def _tube(mesh: Mesh, points: list[np.ndarray], radii: list[float], sides: int, sway: list[float], occlusion: list[float]) -> None:
    """A tapered tube along points, its bark's v running along it in its own circumferences."""
    rings = []
    along = 0.0
    for i, (p, r) in enumerate(zip(points, radii)):
        ahead = points[min(i + 1, len(points) - 1)] - points[max(i - 1, 0)]
        ahead /= max(np.linalg.norm(ahead), 1e-6)
        side, up = _frame(ahead)
        if i > 0:
            along += np.linalg.norm(points[i] - points[i - 1]) / max(2 * math.pi * radii[0], 1e-3)
        ring = []
        for s in range(sides + 1):
            a = 2 * math.pi * s / sides
            n = side * math.cos(a) + up * math.sin(a)
            ring.append(mesh.add(p + n * r, n, (s / sides, along), (sway[i], 0.0), occlusion[i]))
        rings.append(ring)
    for i in range(len(rings) - 1):
        for s in range(sides):
            a, b, c, d = rings[i][s], rings[i][s + 1], rings[i + 1][s], rings[i + 1][s + 1]
            mesh.triangle(a, c, b)
            mesh.triangle(b, c, d)


def crown(seed: int, kind: Crown, cells: list[tuple[float, float, float, float]], level: int = 0) -> tuple[Mesh, Mesh, dict]:
    """A crown at a level of detail (0 nearest): its leaf cards (on the cluster picture's cells, each u0, v0, u1, v1 in uvs, its twig's
    base at the middle of v1's edge) and its limbs. Returns the leaves, the limbs and notes (its bounds, counts)."""
    rng = np.random.default_rng(seed)
    half = 1.0
    centre_y = kind.base + kind.height * 0.5
    radii = np.array([half, kind.height * 0.5, half])

    # Lobes: one in the middle, the rest round it, more on top, none hanging far under.
    count = int(rng.integers(kind.lobes[0], kind.lobes[1] + 1))
    lobes = [(np.array([0.0, centre_y + 0.1, 0.0]), 0.62)]
    golden = math.pi * (3 - math.sqrt(5))
    for i in range(count):
        y = 1.0 - 1.6 * (i + 0.5) / count               # from the top down to a little under the middle
        ring = math.sqrt(max(0.0, 1 - y * y))
        a = golden * i + rng.uniform(-0.3, 0.3)
        direction = np.array([math.cos(a) * ring, y, math.sin(a) * ring])
        size = rng.uniform(*kind.lobe_size)
        at = np.array([0.0, centre_y, 0.0]) + direction * (radii - size) * rng.uniform(1.0, 1.12)
        lobes.append((at, size))

    def coverage_depth(p: np.ndarray) -> float:
        """How far inside the crown's surface a place is (negative outside)."""
        return max(size - np.linalg.norm(p - at) for at, size in lobes)

    leaves = Mesh()
    limbs = Mesh()

    # Limbs: from the trunk's top up to each lobe, curving out, a smaller branch on to its far side.
    sides = kind.sides if level == 0 else 4
    steps = 7 if level == 0 else 4
    for at, size in lobes[1:]:
        out = at.copy()
        out[1] = 0.0
        p0 = np.array([0.0, 0.0, 0.0])
        p1 = np.array([0.0, centre_y * 0.5, 0.0]) + out * 0.15
        p2 = at * np.array([0.55, 0.7, 0.55])
        p3 = at
        points = [_bezier(p0, p1, p2, p3, t) for t in np.linspace(0, 1, steps)]
        r0 = kind.limb_radius * (0.8 + 0.4 * size / kind.lobe_size[1])
        rs = [r0 * (1.0 - 0.75 * t) for t in np.linspace(0, 1, steps)]
        sway = [np.linalg.norm(p) / 1.6 for p in points]
        occ = [0.35 + 0.3 * t for t in np.linspace(0, 1, steps)]
        _tube(limbs, points, rs, sides, sway, occ)
        if level == 0:
            # On towards the lobe's far side, ending well inside the crown so no stick shows through its leaves.
            beyond = at + (at - np.array([0.0, centre_y * 0.6, 0.0])) * 0.45 + rng.normal(0, 0.08, 3)
            for _ in range(8):
                if coverage_depth(beyond) > 0.18:
                    break
                beyond = at + (beyond - at) * 0.7
            twig = [at + (beyond - at) * t for t in np.linspace(0, 1, 3)]
            _tube(limbs, twig, [rs[-1], rs[-1] * 0.6, rs[-1] * 0.25], 4, [np.linalg.norm(p) / 1.6 for p in twig], [0.6, 0.7, 0.8])

    # Leaf cards over the lobes' surfaces, where they show: a card's twig rooted inwards, its leaves reaching out; its normals the
    # crown's rounded shape, so the light falls across the crown as over a cloud, not card by card.
    target = kind.cards if level == 0 else kind.cards * 2 // 5
    size_scale = 1.0 if level == 0 else 1.5
    placed = 0
    tries = 0
    total_area = sum(size * size for _, size in lobes)
    while placed < target and tries < target * 40:
        tries += 1
        weights = np.array([size * size for _, size in lobes]) / total_area
        lobe = int(rng.choice(len(lobes), p=weights))
        at, size = lobes[lobe]
        direction = rng.normal(size=3)
        direction /= np.linalg.norm(direction)
        if direction[1] < -0.55 and rng.random() < 0.7:
            continue                                    # fewer on the underside
        point = at + direction * size * rng.uniform(0.78, 1.02)
        depth = coverage_depth(point)
        if depth > 0.16:
            continue                                    # buried in another lobe: never seen
        side_len = rng.uniform(*kind.card_size) * size_scale
        # The card's up (base to tip) leans outwards and upwards; its face turned about it at random.
        outward = point - np.array([0.0, centre_y, 0.0])
        outward /= np.linalg.norm(outward)
        up = direction * 0.65 + outward * 0.2 + np.array([0.0, 0.35, 0.0]) + rng.normal(0, 0.25, 3)
        up /= np.linalg.norm(up)
        across, _ = _frame(up)
        turn = rng.uniform(0, math.pi)
        side_axis = across * math.cos(turn) + np.cross(up, across) * math.sin(turn)
        face = np.cross(side_axis, up)
        base = point - up * side_len * 0.45
        u0, v0, u1, v1 = cells[int(rng.integers(len(cells)))]
        flip = rng.random() < 0.5
        corners = [(-0.5, 0.0), (0.5, 0.0), (0.5, 1.0), (-0.5, 1.0)]
        indices = []
        for cx, cy in corners:
            p = base + side_axis * cx * side_len + up * cy * side_len
            normal = (p - at) / max(np.linalg.norm(p - at), 1e-6) * 0.85 + outward * 0.15
            normal /= np.linalg.norm(normal)
            u = u0 + (cx + 0.5) * (u1 - u0)
            if flip:
                u = u0 + u1 - u
            v = v1 - cy * (v1 - v0)
            # Occlusion: deeper in the crown and lower down, darker.
            radial = np.linalg.norm((p - np.array([0.0, centre_y, 0.0])) / radii)
            occlusion = np.clip(0.2 + 0.8 * radial ** 2.0, 0.2, 1.0) * (0.7 + 0.3 * np.clip((p[1] - kind.base) / kind.height, 0, 1))
            # In the crease between lobes, in their shadow.
            crease = max((s_ - np.linalg.norm(p - c_)) / s_ for k, (c_, s_) in enumerate(lobes) if k != lobe)
            occlusion *= 1.0 - 0.65 * np.clip(crease * 3.0, 0.0, 1.0)
            sway = np.linalg.norm(p) / 1.6
            indices.append(leaves.add(p, normal, (u, v), (sway, cy), occlusion))
        leaves.triangle(indices[0], indices[1], indices[2])
        leaves.triangle(indices[0], indices[2], indices[3])
        placed += 1

    everything = np.array(leaves.positions + limbs.positions)
    notes = {'leaf_triangles': leaves.triangles, 'limb_triangles': limbs.triangles, 'cards': placed,
             'low': everything.min(0).tolist(), 'high': everything.max(0).tolist()}
    return leaves, limbs, notes
