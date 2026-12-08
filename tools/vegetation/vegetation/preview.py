"""A plain preview of a generated plant, drawn on the CPU for the gallery: a z-buffer, the cutout tested at half, the sun and the sky's
light with the plant's own occlusion and normal maps. Only to look at; the game draws them with Noktus's own light."""

from __future__ import annotations

import math

import numpy as np

from .colour import linear_to_srgb, srgb_to_linear


def _look(eye, target):
    forward = target - eye
    forward /= np.linalg.norm(forward)
    right = np.cross(forward, [0.0, 1.0, 0.0])
    right /= np.linalg.norm(right)
    up = np.cross(right, forward)
    return right, up, forward


def render(parts, eye, target, size=(640, 640), fov=40.0, sun=(0.45, 0.8, 0.35), sky=(0.55, 0.62, 0.75), background=(0.62, 0.72, 0.86)):
    """parts: (arrays from Mesh.arrays(), base colour sRGB RGBA picture as floats, normal picture or None, cutout?). Returns sRGB uint8."""
    w, h = size
    eye = np.asarray(eye, np.float64)
    right, up, forward = _look(eye, np.asarray(target, np.float64))
    focal = 0.5 * h / math.tan(math.radians(fov) / 2)
    depth = np.full((h, w), np.inf)
    out = np.zeros((h, w, 3))
    out[:] = srgb_to_linear(np.array(background))
    sun_dir = np.asarray(sun, np.float64)
    sun_dir /= np.linalg.norm(sun_dir)
    sun_light = np.array([1.0, 0.96, 0.88]) * 2.6
    sky_light = srgb_to_linear(np.array(sky)) * 1.4
    ground_light = np.array([0.16, 0.15, 0.1])
    ys, xs = np.mgrid[0:h, 0:w]
    for arrays, picture, normals, cutout in parts:
        pos = arrays['POSITION'].astype(np.float64)
        rel = pos - eye
        cx = rel @ right
        cy = rel @ up
        cz = rel @ forward
        sx = w / 2 + focal * cx / cz
        sy = h / 2 - focal * cy / cz
        tex = srgb_to_linear(picture[..., :3])
        alpha = picture[..., 3]
        th, tw = alpha.shape
        idx = arrays['indices'].reshape(-1, 3)
        for a, b, c in idx:
            if min(cz[a], cz[b], cz[c]) < 0.05:
                continue
            x0, x1 = int(max(0, math.floor(min(sx[a], sx[b], sx[c])))), int(min(w - 1, math.ceil(max(sx[a], sx[b], sx[c]))))
            y0, y1 = int(max(0, math.floor(min(sy[a], sy[b], sy[c])))), int(min(h - 1, math.ceil(max(sy[a], sy[b], sy[c]))))
            if x0 > x1 or y0 > y1:
                continue
            px = xs[y0:y1 + 1, x0:x1 + 1] + 0.5
            py = ys[y0:y1 + 1, x0:x1 + 1] + 0.5
            area = (sx[b] - sx[a]) * (sy[c] - sy[a]) - (sx[c] - sx[a]) * (sy[b] - sy[a])
            if abs(area) < 1e-9:
                continue
            wa = ((sx[b] - px) * (sy[c] - py) - (sx[c] - px) * (sy[b] - py)) / area
            wb = ((sx[c] - px) * (sy[a] - py) - (sx[a] - px) * (sy[c] - py)) / area
            wc = 1 - wa - wb
            inside = (wa >= 0) & (wb >= 0) & (wc >= 0)
            if not inside.any():
                continue
            # perspective-correct
            iz = wa / cz[a] + wb / cz[b] + wc / cz[c]
            z = 1 / iz
            pa, pb, pc = wa / cz[a] * z, wb / cz[b] * z, wc / cz[c] * z
            uv = pa[..., None] * arrays['TEXCOORD_0'][a] + pb[..., None] * arrays['TEXCOORD_0'][b] + pc[..., None] * arrays['TEXCOORD_0'][c]
            tx = np.clip((uv[..., 0] % 1.0) * tw, 0, tw - 1).astype(int)
            ty = np.clip((uv[..., 1] % 1.0) * th, 0, th - 1).astype(int)
            keep = inside & (z < depth[y0:y1 + 1, x0:x1 + 1])
            if cutout:
                keep &= alpha[ty, tx] >= 0.5
            if not keep.any():
                continue
            n = pa[..., None] * arrays['NORMAL'][a] + pb[..., None] * arrays['NORMAL'][b] + pc[..., None] * arrays['NORMAL'][c]
            n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
            occ = pa * arrays['_OCCLUSION'][a, 0] + pb * arrays['_OCCLUSION'][b, 0] + pc * arrays['_OCCLUSION'][c, 0]
            albedo = tex[ty, tx]
            if 'COLOR_0' in arrays:
                # As the game does: the vertex colour times the picture in its encoding, then into linear light.
                tint = pa[..., None] * arrays['COLOR_0'][a] + pb[..., None] * arrays['COLOR_0'][b] + pc[..., None] * arrays['COLOR_0'][c]
                albedo = srgb_to_linear(np.clip(picture[ty, tx, :3] * tint, 0, 1))
            if normals is not None:
                tn = normals[ty, tx, :3] * 2 - 1
                # Tilt the vertex normal by the map's slope, roughly (no tangents in the preview).
                n = n + 0.35 * (tn[..., 0:1] * right + tn[..., 1:2] * up)
                n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
            ndl = n @ sun_dir
            wrap = np.clip((ndl + 0.35) / 1.35, 0, 1) if cutout else np.clip(ndl, 0, 1)
            transmit = (0.25 * np.clip(-ndl, 0, 1))[..., None] * (albedo * 1.4) if cutout else 0
            sky_amount = np.clip(n[..., 1] * 0.5 + 0.5, 0, 1)[..., None]
            ambient = sky_light * sky_amount + ground_light * (1 - sky_amount)
            colour = albedo * (sun_light * wrap[..., None] + ambient * occ[..., None]) + transmit
            region = out[y0:y1 + 1, x0:x1 + 1]
            region[keep] = colour[keep]
            depth[y0:y1 + 1, x0:x1 + 1][keep] = z[keep]
    return (linear_to_srgb(out / (1 + out * 0.15)) * 255 + 0.5).astype(np.uint8)
