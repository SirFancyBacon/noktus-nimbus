"""Marks taken out of a photographed surface whose grain runs up it: a saw nick, a pale scar or a knot is seen once in the photograph
and again at every tile, in step. Each is found (it crosses the grain, or stands out pale or dark from its surroundings) and painted over
with the same columns of grain from further up the picture, so the grain runs on through it."""
import numpy as np


def box(values, radius, axis):
    """A box blur along an axis, wrapping, as the pictures tile."""
    total = np.cumsum(np.concatenate([values, values, values], axis=axis), axis=axis)
    n = values.shape[axis]
    upper = np.take(total, np.arange(n) + n + radius, axis=axis)
    lower = np.take(total, np.arange(n) + n - radius - 1, axis=axis)
    return (upper - lower) / (2 * radius + 1)


def blur(values, radius):
    return box(box(values, radius, 0), radius, 1)


def marks(light, strength=1.0):
    """Where a picture's light (rows running up the grain) holds a mark, 0 to 1, feathered."""
    n = light.shape[0]
    r = max(1, n // 340)
    # Across the grain little changes from row to row; a nick or a scar's edge does.
    step = np.abs(light - np.roll(light, 2 * r, axis=0))
    crossing = blur(step, 3 * r)
    # A scar or a filled knot stands out from the grain about it, over a wider patch than a crack.
    patch = np.abs(blur(light, 4 * r) - blur(light, 24 * r))
    found = (crossing > crossing.mean() + 3.2 / strength * crossing.std()) | (patch > patch.mean() + 3.6 / strength * patch.std())
    grown = blur(found.astype(np.float64), 8 * r) > 0.04
    return np.clip(blur(grown.astype(np.float64), 5 * r) * 1.6, 0.0, 1.0)


def heal(pictures, light, strength=1.0, passes=3):
    """The pictures (each rows by columns by channels, one surface's maps) with the marks found in `light` painted over, all alike."""
    n = light.shape[0]
    mask = marks(light, strength)
    covered = float((mask > 0.5).mean())
    for attempt in range(passes):
        if (mask > 0.05).mean() < 0.002:
            break
        # The shift up the grain under which the fewest marks land on marks.
        shifts = [int(n * f) for f in (0.19, 0.27, 0.36, 0.44, 0.53, 0.61, 0.72, 0.81)]
        shift = min(shifts, key=lambda s: float((mask * np.roll(mask, s, axis=0)).sum()))
        pictures = [p * (1 - mask[..., None]) + np.roll(p, shift, axis=0) * mask[..., None] for p in pictures]
        light = light * (1 - mask) + np.roll(light, shift, axis=0) * mask
        mask = mask * np.roll(mask, shift, axis=0)  # what is still a mark: where a mark was copied onto a mark
        mask = np.clip(blur((mask > 0.25).astype(np.float64), max(1, n // 200)) * 2.0, 0.0, 1.0)
    return pictures, covered
