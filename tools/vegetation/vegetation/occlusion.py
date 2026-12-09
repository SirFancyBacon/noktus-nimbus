"""Ambient occlusion baked into a plant's vertices: how much of the sky each vertex sees past the plant's own leaves, rays cast up through
the sky's hemisphere (weighted to the overhead, as the sky's light falls) against its triangles, a leaf counted only where its picture is
solid, so light between leaflets and through a card's clear texels gets by."""

from __future__ import annotations

import math

import numpy as np


def _sky_rays(count: int) -> np.ndarray:
    """count directions over the upper hemisphere, cosine-weighted about +y (more overhead, as the sky's light comes), evenly spread."""
    golden = math.pi * (3.0 - math.sqrt(5.0))
    i = np.arange(count, dtype=np.float32) + 0.5
    r = np.sqrt(i / count)                 # cosine-weighted: a disc's even spread lifted onto the hemisphere
    a = golden * i
    x, z = r * np.cos(a), r * np.sin(a)
    y = np.sqrt(np.maximum(1.0 - x * x - z * z, 0.0))
    return np.stack([x, y, z], -1).astype(np.float32)


def bake(positions: np.ndarray, indices: np.ndarray, uvs: np.ndarray, alpha: np.ndarray | None, rays: int = 64, floor: float = 0.35,
         normals: np.ndarray | None = None, opacity: float = 1.0) -> np.ndarray:
    """Each vertex's share of the sky it sees (floor to 1): positions (N, 3), indices (T*3), uvs (N, 2, v down the picture) and the leaves'
    picture's alpha (rows, columns; None: every triangle solid). With normals (N, 3), the rays spread about each vertex's own (a crown's leaf
    facing out of it sees the light beside it, as a dome's side does), else about +y. Each leaf a ray passes takes opacity of what reaches
    along it (below 1, leaves letting light through, as a crown's thin ones do: a ray through two passes (1 - opacity) squared)."""
    positions = np.asarray(positions, np.float32).reshape(-1, 3)
    tris = np.asarray(indices, np.int64).reshape(-1, 3)
    uvs = np.asarray(uvs, np.float32).reshape(-1, 2)
    p0, p1, p2 = positions[tris[:, 0]], positions[tris[:, 1]], positions[tris[:, 2]]
    e1, e2 = p1 - p0, p2 - p0
    t0, t1, t2 = uvs[tris[:, 0]], uvs[tris[:, 1]], uvs[tris[:, 2]]
    size = float(np.linalg.norm(positions.max(0) - positions.min(0)))
    lift = 1e-3 * max(size, 1e-6)          # off the vertex's own triangles
    directions = _sky_rays(rays)
    if normals is None:
        origins = np.repeat(positions + np.array([0.0, lift, 0.0], np.float32), rays, axis=0)
        ways = np.tile(directions, (len(positions), 1))
    else:
        # Each vertex's rays turned from +y onto its normal: a frame (side, normal, other) at each, the sky's directions in it.
        up = np.asarray(normals, np.float32).reshape(-1, 3)
        up = up / np.maximum(np.linalg.norm(up, axis=1, keepdims=True), 1e-6)
        hint = np.where(np.abs(up[:, 1:2]) < 0.9, np.array([[0.0, 1.0, 0.0]], np.float32), np.array([[1.0, 0.0, 0.0]], np.float32))
        side = np.cross(hint, up)
        side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-6)
        other = np.cross(up, side)
        ways = (side[:, None, :] * directions[None, :, 0:1] + up[:, None, :] * directions[None, :, 1:2] +
                other[:, None, :] * directions[None, :, 2:3]).reshape(-1, 3).astype(np.float32)
        origins = np.repeat(positions, rays, axis=0) + ways * lift
    vertex_of = np.repeat(np.arange(len(positions)), rays)
    seen = np.ones(len(origins), np.float32)
    chunk = max(64, 1_500_000 // max(len(tris), 1))   # rays at a time: every one against every triangle, in a few hundred MB
    for start in range(0, len(origins), chunk):
        o, d = origins[start:start + chunk], ways[start:start + chunk]
        # A vertex's own triangles never shade it: a ray behind a tilted leaf's plane would cross them just off the vertex.
        own = (tris[None, :, :] == vertex_of[start:start + chunk, None, None]).any(axis=-1)
        # Möller–Trumbore, every ray against every triangle.
        pvec = np.cross(d[:, None, :], e2[None, :, :])
        det = np.einsum('rtk,tk->rt', pvec, e1)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tvec = o[:, None, :] - p0[None, :, :]
        u = np.einsum('rtk,rtk->rt', tvec, pvec) * inv
        qvec = np.cross(tvec, e1[None, :, :])
        v = np.einsum('rk,rtk->rt', d, qvec) * inv
        t = np.einsum('tk,rtk->rt', e2, qvec) * inv
        hit = ok & (u >= 0.0) & (v >= 0.0) & (u + v <= 1.0) & (t > lift) & ~own
        if alpha is not None and hit.any():
            rows, cols = alpha.shape
            r_i, t_i = np.nonzero(hit)
            w = 1.0 - u[r_i, t_i] - v[r_i, t_i]
            at = t0[t_i] * w[:, None] + t1[t_i] * u[r_i, t_i, None] + t2[t_i] * v[r_i, t_i, None]
            x = np.clip(at[:, 0] * cols, 0, cols - 1).astype(np.int64)
            y = np.clip(at[:, 1] * rows, 0, rows - 1).astype(np.int64)
            solid = alpha[y, x] >= 0.5
            hit[r_i[~solid], t_i[~solid]] = False
        seen[start:start + chunk] = (1.0 - opacity) ** hit.sum(axis=1)
    visible = seen.reshape(len(positions), rays).mean(axis=1)
    return (floor + (1.0 - floor) * visible).astype(np.float32)
