"""The scenery kit, for Blender run headless: parts of timber and iron, each made twice from one description (a detailed source and a
lean model of it), the source's detail baked onto the lean model's own uvs, the result written as glTF for a pack
(docs/HIGH_DETAIL_MESHES.md, stages 1 to 5).

Lengths are the game's units, ten to a metre, in Blender's axes (z up); the exporter turns them to glTF's (+y up). Nothing here reads
the game's data: an asset's script holds its own measurements.
"""
import contextlib
import json
import math
import os
import shutil
import time

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

from . import heal

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = os.path.join(HERE, 'sources')

# ---------------------------------------------------------------------------------------------------------------- pictures


def srgb_to_linear(c):
    c = np.asarray(c, dtype=np.float64)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def linear_to_srgb(c):
    c = np.clip(np.asarray(c, dtype=np.float64), 0.0, None)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def read_picture(path):
    """A picture's values as the file holds them, 0 to 1, its first row the picture's bottom (Blender's order), RGBA."""
    image = bpy.data.images.load(path, check_existing=False)
    image.colorspace_settings.name = 'Non-Color'
    w, h = image.size
    values = np.empty(w * h * 4, dtype=np.float32)
    image.pixels.foreach_get(values)
    bpy.data.images.remove(image)
    return values.reshape(h, w, 4).astype(np.float64)


def make_picture(name, values, colour):
    """A picture in Blender's memory from values 0 to 1 (h, w, 3 or 4), its first row the bottom; `colour` says its values are sRGB."""
    h, w = values.shape[:2]
    rgba = np.ones((h, w, 4), dtype=np.float32)
    rgba[..., :values.shape[2]] = np.clip(values, 0.0, 1.0)
    image = bpy.data.images.new(name, w, h, alpha=False)
    image.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
    image.pixels.foreach_set(rgba.ravel())
    image.update()
    return image


def smoothstep(lo, hi, x):
    t = np.clip((x - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def shrink(values, factor):
    h, w = values.shape[:2]
    return values.reshape(h // factor, factor, w // factor, factor, -1).mean((1, 3))


class Surface:
    """One kind of surface: its pictures for the detailed source (colour; a material picture of the source's occlusion in red, roughness
    in green and metal in blue; a normal map; a coarse height for the source's shape), and how large a tile of them is."""

    def __init__(self, name, colour, material, normal, height, tile):
        self.name, self.tile = name, tile
        self.colour = make_picture(name + '_colour', colour, True)
        self.material = make_picture(name + '_material', material, False)
        self.normal = make_picture(name + '_normal', normal, False)
        self.height = height  # (n, n) about its mean, in tiles of its own depth
        self.blender = None


_HEALED = {}


def healed_wood():
    """The Rough Wood source's maps (colour as the file has it, occlusion-roughness-metal, normal, height; rows up the grain) with
    the photograph's nicks, scar and knot taken out of every map alike (heal.py): they would come round at every tile, in step."""
    if 'wood' not in _HEALED:
        folder = os.path.join(SOURCES, 'rough_wood')
        read = lambda file, channels: read_picture(os.path.join(folder, file))[..., :channels]
        encoded, arm, normal, height = read('diff.png', 3), read('arm.png', 3), read('nor_gl.png', 3), read('disp.png', 1)
        _HEALED['wood'], covered = heal.heal([encoded, arm, normal, height], encoded @ np.array([0.2126, 0.7152, 0.0722]))
        if covered > 0.3:
            raise ValueError(f'heal.py marked {covered:.0%} of the wood: more a texture than a few marks, nothing clean left to paint over with')
    return _HEALED['wood']


def save_picture(values, path, colour):
    """A picture written as an 8-bit PNG from values 0 to 1 (h, w, 3), its first row the picture's TOP."""
    h, w = values.shape[:2]
    image = bpy.data.images.new(os.path.basename(path), w, h, alpha=False)
    image.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
    image.pixels.foreach_set(np.concatenate([np.clip(values[::-1], 0, 1), np.ones((h, w, 1))], axis=-1).astype(np.float32).ravel())
    image.filepath_raw, image.file_format = path, 'PNG'
    image.save()
    bpy.data.images.remove(image)
    return path


def wood(name='wood', mean_srgb=(80, 69, 46), tile=7.0, contrast=1.3):
    """Weathered, cracked timber from the Rough Wood source, its colour scaled in linear light to a mean (the game's timber's)."""
    encoded, arm, normal, height = healed_wood()
    colour = srgb_to_linear(encoded)
    colour = colour.mean((0, 1)) * (colour / colour.mean((0, 1))) ** contrast  # its grain and cracks told a little stronger
    colour *= srgb_to_linear(np.array(mean_srgb) / 255.0) / colour.mean((0, 1))
    material = np.stack([arm[..., 0], 0.72 + 0.28 * arm[..., 1], np.zeros_like(arm[..., 0])], axis=-1)
    height = shrink(height, 16)[..., 0]
    return Surface(name, linear_to_srgb(colour), material, normal, height - height.mean(), tile)


def photo(name, folder, mean_srgb, tile, contrast=1.0, roughness=(0.7, 1.0), relief=1.0):
    """A photographed surface from `sources/<folder>` as it is, its colour scaled in linear light to a mean (the game's of that
    material) and its light and dark told stronger by `contrast`; its roughness spread over a range; its normal map's
    slopes scaled by `relief` (under 1 for a smoother surface than the photograph's)."""
    folder = os.path.join(SOURCES, folder)
    read = lambda file, channels: read_picture(os.path.join(folder, file))[..., :channels]
    colour = srgb_to_linear(read('diff.png', 3))
    colour = colour.mean((0, 1)) * (colour / colour.mean((0, 1))) ** contrast
    colour *= srgb_to_linear(np.array(mean_srgb) / 255.0) / colour.mean((0, 1))
    arm = read('arm.png', 3)
    material = np.stack([arm[..., 0], roughness[0] + (roughness[1] - roughness[0]) * arm[..., 1], np.zeros_like(arm[..., 0])], axis=-1)
    height = shrink(read('disp.png', 1), 8)[..., 0]
    normal = read('nor_gl.png', 3)
    if relief != 1.0:
        normal = normal * 2.0 - 1.0
        normal[..., :2] *= relief
        normal = normal / np.linalg.norm(normal, axis=2, keepdims=True) * 0.5 + 0.5
    return Surface(name, linear_to_srgb(colour), material, normal, height - height.mean(), tile)


def shared_pictures(surface, folder, name):
    """A surface's own pictures written as the shared material `name`'s (<name>_color.png, _normal.png, _orm.png in `folder`): they
    repeat as they are, a tile of the surface a repeat. Returns their paths."""
    os.makedirs(folder, exist_ok=True)
    paths = {}
    for kind, picture, colour in (('color', surface.colour, True), ('normal', surface.normal, False), ('orm', surface.material, False)):
        image = bpy.data.images.new(f'{name}_{kind}_shared', picture.size[0], picture.size[1], alpha=False)
        image.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
        values = np.empty(picture.size[0] * picture.size[1] * 4, dtype=np.float32)
        picture.pixels.foreach_get(values)
        image.pixels.foreach_set(values)
        image.filepath_raw, image.file_format = os.path.join(folder, f'{name}_{kind}.png'), 'PNG'
        image.save()
        bpy.data.images.remove(image)
        paths[kind] = os.path.join(folder, f'{name}_{kind}.png')
    return paths


def picture_mean(path):
    """A colour picture's mean, in linear light."""
    return srgb_to_linear(read_picture(path)[..., :3]).reshape(-1, 3).mean(0)


def mean_colour(surface):
    """A surface's mean colour, in linear light."""
    values = np.empty(surface.colour.size[0] * surface.colour.size[1] * 4, dtype=np.float32)
    surface.colour.pixels.foreach_get(values)
    return srgb_to_linear(values.reshape(-1, 4)[:, :3]).mean(0)


def plain(name, srgb, roughness, metal=0.0):
    """A surface of one colour and finish, with no relief: glass, soot."""
    flat = np.ones((8, 8, 3))
    return Surface(name, flat * np.array(srgb) / 255.0, flat * np.array([1.0, roughness, metal]), flat * np.array([0.5, 0.5, 1.0]),
                   np.zeros((8, 8)), 10.0)


def iron(name='iron', paint_srgb=(62, 90, 116), rust_srgb=(98, 58, 32), bare=False, tile=5.0):
    """Iron from the Rusty Metal 02 source: its paint and its rust each recoloured, keeping the source's light and dark. Painted iron
    is no metal (paint and rust aren't); `bare` iron is dark forged metal where it hasn't rusted."""
    folder = os.path.join(SOURCES, 'rusty_metal_02')
    source = srgb_to_linear(read_picture(os.path.join(folder, 'diff.png'))[..., :3])
    red, blue = source[..., 0], source[..., 2]
    rust = smoothstep(0.62, 0.93, (red - blue) / (red + blue + 1e-6))  # the source's paint is warm itself: only its orange is rust
    light = source @ np.array([0.2126, 0.7152, 0.0722])
    shade = lambda mask: (light / (light * mask).sum() * mask.sum()) ** 0.7
    paint_colour, rust_colour = srgb_to_linear(np.array(paint_srgb) / 255.0), srgb_to_linear(np.array(rust_srgb) / 255.0)
    colour = (1 - rust)[..., None] * paint_colour * shade(1 - rust)[..., None] + rust[..., None] * rust_colour * shade(rust)[..., None]
    arm = read_picture(os.path.join(folder, 'arm.png'))[..., :3]
    smooth = 0.50 if bare else 0.58
    roughness = (smooth + 0.2 * (arm[..., 1] - arm[..., 1].mean())) * (1 - rust) + 0.93 * rust
    metal = (1 - rust) if bare else np.zeros_like(rust)
    material = np.stack([arm[..., 0], np.clip(roughness, 0.3, 1.0), metal], axis=-1)
    normal = read_picture(os.path.join(folder, 'nor_gl.png'))[..., :3]
    height = shrink(read_picture(os.path.join(folder, 'disp.png'))[..., :1], 16)[..., 0]
    return Surface(name, linear_to_srgb(colour), material, normal, height - height.mean(), tile)


# ---------------------------------------------------------------------------------------------------------------- shapes


def waves(seed, count=5):
    """A smooth field over space from a seed, about -1 to 1: a few waves of random directions and lengths."""
    rng = np.random.default_rng(seed)
    directions = rng.normal(size=(count, 3))
    directions /= np.linalg.norm(directions, axis=1)[:, None]
    phases = rng.uniform(0, 2 * math.pi, count)
    lengths = rng.uniform(0.6, 1.6, count)
    return lambda points, scale: np.sin((points / scale) @ (directions / lengths[:, None]).T + phases).mean(1) * 1.8


def tone_of(points, seed, grime_below=None):
    """The painted variation laid over a surface's colour, at points: broad lighter, warmer and darker, cooler patches and a middle
    mottling (paint.painterly's idea, in space so no tile shows), and the damp dark near the ground."""
    broad, middle = waves(seed)(points, 22.0), waves(seed + 1)(points, 5.0)
    light = 1.0 + 0.11 * broad + 0.07 * middle
    tone = np.stack([light * (1 + 0.035 * broad), light, light * (1 - 0.05 * broad)], axis=1)
    if grime_below is not None:
        damp = smoothstep(grime_below, 0.0, points[:, 2])[:, None]
        tone = tone * (1 - damp * np.array([0.42, 0.34, 0.40]))
    return tone


def section_points(w, d, corner, corner_points, step=None):
    """A rectangle's outline about its middle, anticlockwise, w across and d deep, its corners cut or rounded by `corner` in
    `corner_points` points each; with `step`, its flats divided that finely. Each point's outward direction comes with it."""
    points, normals = [], []
    hw, hd = w / 2, d / 2
    corner = min(corner, hw * 0.49, hd * 0.49)
    centres = [(hw - corner, -hd + corner, -90), (hw - corner, hd - corner, 0), (-hw + corner, hd - corner, 90), (-hw + corner, -hd + corner, 180)]
    for index, (cx, cy, start) in enumerate(centres):
        arc = []
        for k in range(corner_points):
            angle = math.radians(start + (90 * k / (corner_points - 1) if corner_points > 1 else 45))
            if corner_points == 1:
                arc.append(((cx + corner * (1 if cx > 0 else -1), cy + corner * (1 if cy > 0 else -1)), (math.cos(angle), math.sin(angle))))
            else:
                arc.append(((cx + corner * math.cos(angle), cy + corner * math.sin(angle)), (math.cos(angle), math.sin(angle))))
        for point, normal in arc:
            points.append(point), normals.append(normal)
        if step:
            ax, ay = arc[-1][0]
            nx, ny, nstart = centres[(index + 1) % 4]
            angle = math.radians(nstart)
            bx, by = (nx + corner * math.cos(angle), ny + corner * math.sin(angle)) if corner_points > 1 else (
                nx + corner * (1 if nx > 0 else -1), ny + corner * (1 if ny > 0 else -1))
            length = math.hypot(bx - ax, by - ay)
            flat_normal = (math.cos(math.radians(start + 90)), math.sin(math.radians(start + 90)))
            for k in range(1, max(1, int(length / step))):
                t = k / max(1, int(length / step))
                points.append((ax + (bx - ax) * t, ay + (by - ay) * t)), normals.append(flat_normal)
    return np.array(points), np.array(normals)


class Shape:
    """A mesh being gathered: vertices, faces, and a uv a face corner."""

    def __init__(self):
        self.vertices, self.faces, self.uvs = [], [], []
        self.lay = None     # a source shape's own share of its surface's second lay at each vertex, where `build` isn't to work it out

    def add(self, vertices, faces, uvs):
        base = len(self.vertices)
        self.vertices.extend(vertices)
        self.faces.extend([tuple(base + i for i in face) for face in faces])
        self.uvs.extend(uvs)


def frame_of(axis, side):
    axis = Vector(axis).normalized()
    side = Vector(side)
    a = (side - axis * side.dot(axis)).normalized()
    return axis, a, axis.cross(a)


def sample_height(surface, u, v):
    n = surface.height.shape[0]
    x, y = (u % 1.0) * n, (v % 1.0) * n
    x0, y0 = np.floor(x).astype(int) % n, np.floor(y).astype(int) % n
    fx, fy = x - np.floor(x), y - np.floor(y)
    x1, y1 = (x0 + 1) % n, (y0 + 1) % n
    h = surface.height
    return (h[y0, x0] * (1 - fx) + h[y0, x1] * fx) * (1 - fy) + (h[y1, x0] * (1 - fx) + h[y1, x1] * fx) * fy


def swept(path, closed, w, d, side, surface, seed, detailed, corner, corner_points, caps, sway, relief, rings_low, offset_uv, drop=()):
    """A section carried along a path (a straight beam's two ends, or a ring's corners): the lean model's few rings and cut corners,
    or the detailed source's fine rings, rounded corners and surface relief. `sway` bows and swells it along its length, the same in
    both, so the lean model's outline is the source's."""
    rng = np.random.default_rng(seed)
    path = [Vector(p) for p in path]
    lengths = [(path[(i + 1) % len(path)] - path[i]).length for i in range(len(path) if closed else len(path) - 1)]
    total = sum(lengths)
    small = min(w, d)
    step = max(0.12, min(0.32, small / 5)) if detailed else None
    points, normals = section_points(w, d, corner, (max(corner_points, 5) if detailed else corner_points), step)
    count = len(points)
    perimeter = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.roll(points, -1, axis=0) - points, axis=1))])
    phases = rng.uniform(0, 2 * math.pi, 5)
    waves_per = rng.uniform(0.6, 1.4, 3) * 2 * math.pi / max(total, 30.0) * (2.2 if total > 30 else 1.0)
    u0, v0 = offset_uv if offset_uv is not None else rng.uniform(0, 1, 2)
    shape = Shape()
    rings = []  # (place along, centre, a, b, scale)
    if closed:
        # A ring: its section turned at each corner of the path to the bisector, so the band keeps its thickness round a corner.
        if detailed:
            fine = []
            for i, p in enumerate(path):
                after = path[(i + 1) % len(path)]
                pieces = max(1, int((after - p).length / step))
                fine.extend([p.lerp(after, k / pieces) for k in range(pieces)])
            path = fine
            lengths = [(path[(i + 1) % len(path)] - path[i]).length for i in range(len(path))]
        for i, p in enumerate(path):
            before, after = (p - path[i - 1]).normalized(), (path[(i + 1) % len(path)] - p).normalized()
            along = (before + after).normalized() if (before + after).length > 1e-6 else after
            up = Vector(side).normalized()
            out = along.cross(up).normalized()
            stretch = 1.0 / max(0.3, before.dot(along))
            rings.append((sum(lengths[:i]), p, out * stretch, up, 1.0))
    else:
        axis, a, b = frame_of(path[1] - path[0], side)
        n = max(2, int(total / step) + 1) if detailed else max(2, rings_low)
        for j in range(n):
            t = total * j / (n - 1)
            bow = sway * small
            centre = path[0] + axis * t + a * (bow * math.sin(waves_per[0] * t + phases[0])) + b * (bow * math.sin(waves_per[1] * t + phases[1]))
            rings.append((t, centre, a, b, 1.0 + sway * 1.4 * math.sin(waves_per[2] * t + phases[2])))
    vertices, ring_uv = [], []
    for t, centre, a, b, scale in rings:
        u, v = u0 + perimeter[:count] / surface.tile, np.full(count, v0 + t / surface.tile)
        lift = sample_height(surface, u, v) * relief * small if detailed and relief else np.zeros(count)
        for (x, y), (nx, ny), h in zip(points, normals, lift):
            vertices.append(tuple(centre + a * ((x + nx * h) * scale) + b * ((y + ny * h) * scale)))
        ring_uv.append(v[0])
    faces, uvs = [], []
    spans = len(rings) if closed else len(rings) - 1
    for j in range(spans):
        k = (j + 1) % len(rings)
        v_a = ring_uv[j]
        v_b = ring_uv[k] if k else v0 + total / surface.tile
        for i in range(count):
            if i in drop:
                continue
            n = (i + 1) % count
            faces.append((j * count + i, j * count + n, k * count + n, k * count + i))
            ua, ub = u0 + perimeter[i] / surface.tile, u0 + perimeter[i + 1] / surface.tile
            uvs.extend([(ua, v_a), (ub, v_a), (ub, v_b), (ua, v_b)])
    shape.add(vertices, faces, uvs)
    if not closed:
        for end, wanted in ((0, caps[0]), (len(rings) - 1, caps[1])):
            if not wanted:
                continue
            t, centre, a, b, scale = rings[end]
            cu, cv = rng.uniform(0, 1, 2)
            base = end * count
            levels = [0.72, 0.44, 0.18] if detailed else []
            extra, extra_uv = [], []
            for level in levels:
                for (x, y) in points:
                    extra.append(tuple(centre + a * (x * scale * level) + b * (y * scale * level)))
            start = len(shape.vertices)
            shape.vertices.extend(extra)
            uv_of = lambda x, y: (cu + x / surface.tile, cv + y / surface.tile)
            loops = [[base + i for i in range(count)]] + [[start + l * count + i for i in range(count)] for l in range(len(levels))]
            scales = [1.0] + levels
            flip = end == 0
            for l in range(len(loops) - 1):
                for i in range(count):
                    n = (i + 1) % count
                    quad = (loops[l][i], loops[l][n], loops[l + 1][n], loops[l + 1][i])
                    quad_uv = [uv_of(*(points[i] * scales[l])), uv_of(*(points[n] * scales[l])), uv_of(*(points[n] * scales[l + 1])), uv_of(*(points[i] * scales[l + 1]))]
                    shape.faces.append(quad[::-1] if flip else quad)
                    shape.uvs.extend(quad_uv[::-1] if flip else quad_uv)
            inner, s = loops[-1], scales[-1]
            shape.faces.append(tuple(inner[::-1] if flip else inner))
            inner_uv = [uv_of(*(p * s)) for p in points]
            shape.uvs.extend(inner_uv[::-1] if flip else inner_uv)
    return shape


def lofted(rings, surface, seed, detailed, relief, step=0.45, open=()):
    """A skin over closed rings of points, one above the next (a wall's courses, a roof's from its eave to its top), each ring
    anticlockwise seen from above and of as many points. The lean model is the rings as given; the detailed source divides every
    side and every rise finely and raises the surface by its material's height, `relief` units for each deviation of it. A ring
    whose points are all one is a tip. `open` names the skin's panels left out, a window's opening: (ring, point) of each panel's
    lower first corner in the rings as given."""
    rng = np.random.default_rng(seed)
    rings = [np.asarray(ring, dtype=np.float64) for ring in rings]
    count = len(rings[0])
    column, row = list(range(count)), list(range(len(rings) - 1))            # which panel as given each side and each rise is of
    if detailed:
        pieces = [max(1, int(max(np.linalg.norm(ring[(i + 1) % count] - ring[i]) for ring in rings) / step)) for i in range(count)]
        around = [np.array([ring[i] + (ring[(i + 1) % count] - ring[i]) * k / pieces[i] for i in range(count) for k in range(pieces[i])]) for ring in rings]
        column = [i for i in range(count) for _ in range(pieces[i])]
        rings, row = [], []
        for number, (low, high) in enumerate(zip(around, around[1:])):
            rise = max(1, int(np.linalg.norm(high - low, axis=1).max() / step))
            rings.extend([low + (high - low) * k / rise for k in range(rise)])
            row.extend([number] * rise)
        rings.append(around[-1])
        count = len(rings[0])
    open = set(open)
    grid = np.stack(rings)                                                   # (rings, points, 3)
    sides = np.linalg.norm(np.roll(grid, -1, axis=1) - grid, axis=2)
    widest = int(np.argmax(sides.sum(1)))
    girth = sides[widest].sum()
    along = np.concatenate([[0.0], np.cumsum(sides[widest])]) / girth        # each point's share of the way round, one more to close
    rises = np.concatenate([[0.0], np.cumsum(np.linalg.norm(grid[1:] - grid[:-1], axis=2).mean(1))])
    u0, v0 = rng.uniform(0, 1, 2)
    turns = max(1, round(girth / surface.tile))                              # a whole number of tiles round, so no seam shows
    u, v = u0 + along * turns, v0 + rises / surface.tile
    if detailed and relief:
        round_ = np.roll(grid, -1, axis=1) - np.roll(grid, 1, axis=1)
        up = np.gradient(grid, axis=0)
        normal = np.cross(round_, up)
        length = np.linalg.norm(normal, axis=2, keepdims=True)
        normal = np.where(length > 1e-9, normal / np.maximum(length, 1e-9), 0.0)
        spread = max(float(surface.height.std()), 1e-6)
        lift = np.array(sample_height(surface, np.broadcast_to(u[:count], (len(grid), count)), np.broadcast_to(v[:, None], (len(grid), count)))) / spread
        for j in range(len(grid) - 1):                                       # an opening's edge stays where it was put, for what lines it
            for i in range(count):
                if (row[j], column[i]) in open:
                    lift[j:j + 2, [i, (i + 1) % count]] = 0.0
        grid = grid + normal * (np.clip(lift, -2.0, 2.0) * relief)[..., None]
    shape = Shape()
    faces, uvs = [], []
    for j in range(len(grid) - 1):
        tip, foot = np.allclose(grid[j + 1], grid[j + 1][0]), np.allclose(grid[j], grid[j][0])
        for i in range(count):
            n = (i + 1) % count
            a, b, c, d = j * count + i, j * count + n, (j + 1) * count + n, (j + 1) * count + i
            ua, ub = u[i], u[i + 1]
            if (tip and foot) or (row[j], column[i]) in open:
                continue
            if foot:
                faces.append((j * count, c, d)), uvs.extend([((ua + ub) / 2, v[j]), (ub, v[j + 1]), (ua, v[j + 1])])
            elif tip:
                faces.append((a, b, (j + 1) * count)), uvs.extend([(ua, v[j]), (ub, v[j]), ((ua + ub) / 2, v[j + 1])])
            else:
                faces.append((a, b, c, d)), uvs.extend([(ua, v[j]), (ub, v[j]), (ub, v[j + 1]), (ua, v[j + 1])])
    shape.add([tuple(point) for point in grid.reshape(-1, 3)], faces, uvs)
    return shape


def turned(centre, profile, sides, surface, seed, detailed):
    """A profile of (radius, height) points turned about the upright through `centre`: a cup, a bowl. Its first and last points lie on
    the axis."""
    rng = np.random.default_rng(seed)
    profile = [tuple(p) for p in profile]
    if detailed:
        fine = []
        for (r0, z0), (r1, z1) in zip(profile, profile[1:]):
            fine.extend([(r0 + (r1 - r0) * k / 3, z0 + (z1 - z0) * k / 3) for k in range(3)])
        profile = fine + [profile[-1]]
    lengths = np.concatenate([[0.0], np.cumsum([math.hypot(r1 - r0, z1 - z0) for (r0, z0), (r1, z1) in zip(profile, profile[1:])])])
    u0, v0 = rng.uniform(0, 1, 2)
    centre = Vector(centre)
    shape = Shape()
    vertices, index = [], []
    for r, z in profile:
        if r < 1e-6:
            index.append([len(vertices)] * sides)
            vertices.append(tuple(centre + Vector((0, 0, z))))
        else:
            index.append([len(vertices) + s for s in range(sides)])
            vertices.extend([tuple(centre + Vector((r * math.cos(2 * math.pi * s / sides), r * math.sin(2 * math.pi * s / sides), z))) for s in range(sides)])
    faces, uvs = [], []
    mean_radius = max(r for r, _ in profile) * 0.7
    for j in range(len(profile) - 1):
        for s in range(sides):
            n = (s + 1) % sides
            corners = [index[j][s], index[j + 1][s], index[j + 1][n], index[j][n]]
            ua, ub = u0 + 2 * math.pi * mean_radius * s / sides / surface.tile, u0 + 2 * math.pi * mean_radius * (s + 1) / sides / surface.tile
            va, vb = v0 + lengths[j] / surface.tile, v0 + lengths[j + 1] / surface.tile
            corner_uv = [(ua, va), (ua, vb), (ub, vb), (ub, va)]
            keep = [c for c in range(4) if corners[c] != corners[c - 1]]
            if len(keep) >= 3:
                faces.append(tuple(corners[c] for c in keep)), uvs.extend([corner_uv[c] for c in keep])
    shape.add(vertices, faces, uvs)
    return shape


def dome(centre, normal, radius, surface, seed):
    """A rivet's head, for the detailed source alone: the lean model has it in its normal map."""
    rng = np.random.default_rng(seed)
    axis = Vector(normal).normalized()
    a = axis.orthogonal().normalized()
    b = axis.cross(a)
    centre = Vector(centre)
    u0, v0 = rng.uniform(0, 1, 2)
    profile = [(radius * math.cos(math.radians(e)), radius * 0.62 * math.sin(math.radians(e))) for e in (0, 30, 55, 75)] + [(0.0, radius * 0.62)]
    shape, sides = Shape(), 12
    vertices, index = [], []
    for r, h in profile:
        if r < 1e-6:
            index.append([len(vertices)] * sides), vertices.append(tuple(centre + axis * h))
        else:
            index.append([len(vertices) + s for s in range(sides)])
            vertices.extend([tuple(centre + axis * h + a * (r * math.cos(2 * math.pi * s / sides)) + b * (r * math.sin(2 * math.pi * s / sides))) for s in range(sides)])
    faces, uvs = [], []
    for j in range(len(profile) - 1):
        for s in range(sides):
            n = (s + 1) % sides
            corners = [index[j][s], index[j][n], index[j + 1][n], index[j + 1][s]]
            keep = [c for c in range(4) if corners[c] != corners[c - 1]]
            if len(keep) >= 3:
                faces.append(tuple(corners[c] for c in keep))
                uvs.extend([(u0 + 0.02 * c, v0 + 0.02 * j) for c in keep])
    shape.add(vertices, faces, uvs)
    return shape


# ---------------------------------------------------------------------------------------------------------------- an asset

RUST_OVER_PAINT = np.array([1.5, 0.72, 0.4])  # what turns the plates' blue-grey paint to rust brown, as a tone


class Asset:
    """An asset's parts, gathered as its script describes them, each into the detailed source and the lean model."""

    def __init__(self, name, seed=1, level=0, names=None, sheets_to=0):
        self.name, self.seed, self.count = name, seed, 0
        self.level = level            # which of the model's distance levels its lean model is: 0 the nearest. The parts' numbers are the same at each
        self.names = names or {}      # a frame's name at this level, where the game names it otherwise there
        self.nearest = None           # inside `near`: the last level whose lean model has the parts described
        self.ground = 0.0             # how high the ground lies under the asset: damp and dirt are reckoned up from it
        self.high, self.low = [], []  # (Shape, Surface, tone)  /  (Shape, frame, 0, flat)
        self.as_given = set()         # ids of the shapes whose faces keep the facing they were given (patch)
        self.game_faces = []          # (frame, corners, uvs, which of game_textures, from 1, whether it stands by itself)
        self.game_textures = []       # (the game's texture's name, its codes if a card of light), or ('own:<name>', None)
        self.own_pictures = {}        # name: {'color', 'normal', 'orm'} paths of a painting of our own
        self.sheets = ['']            # the lean model's sheets of pictures: the first the model's own, the rest named (`sheet`)
        self.sheet_sizes = {}         # a named sheet's side, where it isn't the model's
        self.sheets_to = sheets_to    # the last distance level that has the named sheets: further off all is on the model's own
        self.current = 0              # inside `sheet`: which of `sheets` the parts described go on
        self.kept_to = {}             # a part of the source's number in `high`: the one sheet whose faces take from it (`own_source`)
        self.baked = []               # (sheet's name, material, {'color', 'normal', 'orm'} paths), as `bake` leaves them
        self.markers = []             # (name, place, frame): named places with no shape, written as empty nodes under their frame
        self.laid = None              # inside `shared`: (name, pictures, uv, around) of the shared material the lean faces take
        self.turned = set()           # which of `game_faces` are turned outwards with the model's own (a shared material's)
        self.tints = {}               # which of `game_faces`: a colour factor a corner, written as the vertices' colour (`shared`'s tint)
        self.library = {}             # a surface's name: (the shared material's name, its pictures, a colour factor) its lean faces take (`share`)
        self.own = 0                  # inside `unique`: parts keep to the model's own bake whatever the library holds
        self.shared_faces = set()     # which of `game_faces` lie on a shared material
        self.shared_names = set()     # the paintings that are shared materials: their pictures are written once, at `shared_at`
        self.shared_at = None         # where from the model's folder the shared materials' pictures lie ('../../shared/norune/')

    def _seed(self):
        self.count += 1
        return self.seed * 1000 + self.count

    @contextlib.contextmanager
    def near(self, level):
        """Parts described inside are in the lean model only up to that distance level; further off they are left to the bake,
        which lays them on what stands behind them. The detailed source has them at every level."""
        before, self.nearest = self.nearest, level if self.nearest is None else min(level, self.nearest)
        try:
            yield
        finally:
            self.nearest = before

    @contextlib.contextmanager
    def sheet(self, name, size=None):
        """Parts described inside take their pictures from a sheet of their own, named `name` (its side `size`, or the model's),
        not the model's one sheet: a broad surface seen close, a wall, keeps its sharpness so, and leaves the model's sheet to
        the rest. It costs the pictures' memory again, so it is for what is seen close. Past level `sheets_to` it does nothing."""
        if not name.isidentifier() or name.startswith('game'):
            raise ValueError(f'a sheet is named plainly (letters, digits, _) and not game...: {name!r}')
        before = self.current
        if self.level <= self.sheets_to:
            if name not in self.sheets:
                self.sheets.append(name)
            self.current = self.sheets.index(name)
            if size:
                self.sheet_sizes[name] = size
        try:
            yield
        finally:
            self.current = before

    @contextlib.contextmanager
    def own_source(self):
        """Source described inside is taken from, and shaded by, only on the sheet it is described on. A wall's stones stand
        proud beside a door's frame: the frame's faces, on another sheet, would otherwise take the stones' ends that stand before
        them, and the dark of being inside them."""
        start, sheet = len(self.high), self.current
        try:
            yield
        finally:
            for number in range(start, len(self.high)):
                self.kept_to[number] = sheet

    def share(self, surface, name, pictures, factor=(1.0, 1.0, 1.0)):
        """From here on, the lean faces of parts of `surface` take the shared material `name` (its pictures the surface's own,
        `shared_pictures`, or another surface's of the same grain) by the repeats the surface lies in on them, and take nothing
        from the bake. Each part's tone lies in its vertices' colour, times `factor`: a darker timber is the same sheet, toned."""
        self.library[surface.name] = (name, pictures, tuple(factor))

    @contextlib.contextmanager
    def unique(self):
        """Parts described inside keep to the model's own bake: a door, whose rivets and worn edges are its own."""
        self.own += 1
        try:
            yield
        finally:
            self.own -= 1

    @contextlib.contextmanager
    def shared(self, name, pictures, uv, around=None, tint=None):
        """The lean faces of parts described inside take a shared material: pictures that repeat ('color', 'normal', 'orm' paths),
        laid by `uv(point)`, which gives how many repeats along and up the point lies (up the picture as up the wall). They take
        nothing from the bake; the source described inside still stands in it, for what is beside it. `around` is how many repeats
        come round a closed wall: a face over the join counts on past it. `tint(point)` is what the building itself lays over
        the shared pictures, a colour factor at each of its vertices (the damp at a wall's foot): the game multiplies the colour by it."""
        before, self.laid = self.laid, (name, pictures, uv, around, tint)
        try:
            yield
        finally:
            self.laid = before

    def marker(self, name, place, frame):
        """A named place with no shape, for the game to find by its name (a door's handle: `door_handle`, the middle of its grip).
        It is written as an empty node under `frame`, in the nearest level's file only; a second of one name is numbered as
        Blender would (`door_handle.001`)."""
        if self.level == 0:
            same = sum(1 for given, _, _ in self.markers if given == name or given.rsplit('.', 1)[0] == name)
            self.markers.append((f'{name}.{same:03d}' if same else name, tuple(float(v) for v in place), self.names.get(frame, frame)))

    def hide(self, name, under):
        """One of the game's frames drawn no longer, at every level: an empty node of its name under the frame `under` (a card
        the game cut a wheel's hub from, where the hub is now modelled)."""
        self.markers.append((self.names.get(name, name), None, self.names.get(under, under)))

    def _lean(self, shape, frame, flat, surface=None, tone=None):
        if self.nearest is not None and self.level > self.nearest:
            return
        given = id(shape) in self.as_given
        if self.laid:
            name, pictures, uv, around, tint = self.laid
            for face in shape.faces:
                corners = [np.asarray(shape.vertices[i], dtype=np.float64) for i in face]
                uvs = [uv(corner) for corner in corners]
                most = max(u for u, _ in uvs)
                uvs = [(u + around if around and u < most - around / 2 else u, v) for u, v in uvs]
                self._shared_face(frame, corners, uvs, name, pictures, flat, given, [tuple(tint(corner)) for corner in corners] if tint else None)
        elif surface is not None and surface.name in self.library and not self.own:
            name, pictures, factor = self.library[surface.name]
            tints = (tone(shape) if tone else np.ones((len(shape.vertices), 3))) * np.array(factor)
            at = 0
            for face in shape.faces:
                self._shared_face(frame, [np.asarray(shape.vertices[i], dtype=np.float64) for i in face], shape.uvs[at:at + len(face)], name, pictures,
                                  flat, given, [tuple(tints[i]) for i in face])
                at += len(face)
        else:
            self.low.append((shape, self.names.get(frame, frame), self.current, flat))

    def _shared_face(self, frame, corners, uvs, name, pictures, flat, given, tints):
        """One lean face on a shared material: its uvs in repeats, v up the picture."""
        self.painted_face(frame, corners, [(u, 1 - v) for u, v in uvs], name, pictures)
        self.shared_names.add(name)
        self.shared_faces.add(len(self.game_faces) - 1)
        self.game_faces[-1] = self.game_faces[-1][:4] + (flat,)
        if not given:
            self.turned.add(len(self.game_faces) - 1)
        if tints:
            self.tints[len(self.game_faces) - 1] = tints

    def _tone(self, shape, seed, grime, dark):
        points = np.array(shape.vertices)
        return tone_of(points - np.array([0.0, 0.0, self.ground]), seed, grime) * dark

    def beam(self, p0, p1, w, d, surface, frame, side=(1, 0, 0), caps=(True, True), corner=None, corner_points=2, sway=0.02, relief=0.05,
             rings=2, grime=None, dark=1.0, flat=False, low=True, high=True, uv=None, drop=()):
        """A straight length of w by d from p0 to p1, `side` the way its width lies. `corner` cuts its edges (a share of its lesser
        side by default); `flat` keeps the lean model's faces hard-edged (a small squared bar). `low` and `high` leave it out of
        the lean model or of the source (a plain slab standing in, further off, for boards the source has one by one). Past the
        nearest level its lean section is the plain rectangle."""
        seed = self._seed() if high else self.seed * 1000 + self.count      # a stand-in takes no number: the others keep theirs at every level
        corner = (0.09 * min(w, d)) if corner is None else corner
        args = dict(path=[p0, p1], closed=False, w=w, d=d, side=side, surface=surface, seed=seed, corner=corner, caps=caps, sway=sway,
                    relief=relief, rings_low=rings, offset_uv=uv)
        if high:
            detailed = swept(detailed=True, corner_points=5, **args)
            self.high.append((detailed, surface, self._tone(detailed, seed, grime, dark)))
        if low:
            plain = self.level > 0 and not drop                              # `drop` counts the sides of the section as asked for
            # A stand-in (`high=False`) has what it stands for baked onto it: it keeps to the model's own bake.
            self._lean(swept(detailed=False, corner_points=1 if plain else corner_points, drop=drop, **args), frame, flat, surface if high else None,
                       lambda shape: self._tone(shape, seed, grime, dark))

    def band(self, path, w, d, up, surface, frame, corner=0.06, dark=1.0, rusty=1.0):
        """A closed band round `path`'s corners, w thick outwards and d wide along `up`: a collar round a post, a strap round a beam."""
        seed = self._seed()
        args = dict(path=path, closed=True, w=w, d=d, side=up, surface=surface, seed=seed, corner=corner, caps=(False, False), sway=0.0,
                    relief=0.012, rings_low=0, offset_uv=None)
        detailed = swept(detailed=True, corner_points=4, **args)
        tone = self._tone(detailed, seed, None, dark)
        if rusty:
            # Rust where water sits: along the band's two edges, and in patches.
            points = np.array(detailed.vertices)
            across = np.abs((points - np.array(path[0])) @ np.array(Vector(up).normalized())) / (d / 2)
            rust = np.clip(smoothstep(0.78, 1.0, across) * 0.75 + smoothstep(0.55, 1.0, waves(seed + 7)(points, 1.3)) * 0.35, 0, 1)[:, None]
            tone = tone * (1 - rust + rust * RUST_OVER_PAINT * rusty)
        self.high.append((detailed, surface, tone))
        self._lean(swept(detailed=False, corner_points=1, **args), frame, True, surface, lambda shape: np.tile(tone.mean(0), (len(shape.vertices), 1)))

    def loft(self, rings, surface, frame, relief=0.3, grime=None, dark=1.0, open=(), lean=None):
        """A skin over closed rings of points, lowest first (`lofted`): a wall, a roof. `open` leaves panels out of it. `lean` is
        the lean model's own rings where they differ from the source's (fewer points round, at a further level)."""
        seed = self._seed()
        detailed = lofted(rings, surface, seed, True, relief, open=open)
        self.high.append((detailed, surface, self._tone(detailed, seed, grime, dark)))
        self._lean(lofted(rings if lean is None else lean, surface, seed, False, relief, open=open if lean is None else ()), frame, False, surface,
                   lambda shape: self._tone(shape, seed, grime, dark))

    def patch(self, quads, surface, frame, grime=None, dark=1.0):
        """Flat four-cornered faces, each anticlockwise as seen from where it is looked at, kept facing as given: the inside of a
        hollow (a window's reveal), which has no outside for the tidying to find. The same in the detailed source and the lean model."""
        seed = self._seed()
        rng = np.random.default_rng(seed)
        shape = Shape()
        for corners in quads:
            corners = [np.asarray(c, dtype=np.float64) for c in corners]
            u0, v0 = rng.uniform(0, 1, 2)
            across, rise = np.linalg.norm(corners[1] - corners[0]) / surface.tile, np.linalg.norm(corners[3] - corners[0]) / surface.tile
            shape.add([tuple(c) for c in corners], [(0, 1, 2, 3)], [(u0, v0), (u0 + across, v0), (u0 + across, v0 + rise), (u0, v0 + rise)])
        self.as_given.add(id(shape))
        self.high.append((shape, surface, self._tone(shape, seed, grime, dark)))
        self._lean(shape, frame, True, surface, lambda shape: self._tone(shape, seed, grime, dark))

    def cup(self, centre, profile, surface, frame, sides=12, dark=1.0):
        seed = self._seed()
        detailed = turned(centre, profile, 48, surface, seed, True)
        self.high.append((detailed, surface, self._tone(detailed, seed, None, dark)))
        self._lean(turned(centre, profile, sides, surface, seed, False), frame, False, surface, lambda shape: self._tone(shape, seed, None, dark))

    def rivet(self, centre, normal, radius, surface, dark=1.0):
        seed = self._seed()
        detailed = dome(centre, normal, radius, surface, seed)
        self.high.append((detailed, surface, self._tone(detailed, seed, None, dark)))

    def game_face(self, frame, corners, uvs, game_texture, glow=None, smooth=False):
        """A flat face that keeps one of the game's own pictures (the light the game lays under a fire): its corners anticlockwise from outside, and where
        each lies on the game's picture, v down it as glTF has it. `glow` is the game's codes for a card of light it lays itself (a
        torch's glow on the ground), drawn unlit and blended as the game's own model has it. `smooth` faces shade as one rounded surface
        with their neighbours of the same picture (a mound of earth); the others stand each by itself."""
        frame = self.names.get(frame, frame)
        if (game_texture, glow) not in self.game_textures:
            self.game_textures.append((game_texture, glow))
        self.game_faces.append((frame, corners, uvs, self.game_textures.index((game_texture, glow)) + 1, not smooth))

    def painted_face(self, frame, corners, uvs, name, pictures, lit=None):
        """A flat face with a painting of our own (a sign's board): its corners anticlockwise from outside, where each lies on the
        painting (v down it), a name for its files, and the painting's pictures' paths ('color', 'normal', 'orm'). It takes
        nothing from the bake: its picture is its own, at its own size. `lit` says the face is a light of its own (a window lit at
        night, on the frame the game shows then): its 'color' picture alone, glowing with it, unlit, drawn by its frame's codes."""
        frame = self.names.get(frame, frame)
        if lit:
            if '__' not in frame:
                raise ValueError(f'the lit face {name} is on {frame}, which has no codes to be drawn by')
            lit = frame.split('__')[1]               # the codes of the frame as this level names it
        key = ('own:' + name, lit)
        if key not in self.game_textures:
            self.game_textures.append(key)
            self.own_pictures[name] = pictures
        elif self.own_pictures[name] != pictures:
            raise ValueError(f'two different paintings named {name}')
        self.game_faces.append((frame, corners, uvs, self.game_textures.index(key) + 1, True))


# ---------------------------------------------------------------------------------------------------------------- Blender


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 24
    scene.cycles.use_denoising = False
    world = bpy.data.worlds.new('world')
    scene.world = world
    return scene


def mesh_object(name, shape, collection=None, outwards=True):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(shape.vertices, [], shape.faces)
    layer = mesh.uv_layers.new(name='UVMap')
    layer.data.foreach_set('uv', np.array(shape.uvs, dtype=np.float32).ravel())
    mesh.update()
    if outwards:
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.to_mesh(mesh)
        bm.free()
    obj = bpy.data.objects.new(name, mesh)
    (collection or bpy.context.scene.collection).objects.link(obj)
    return obj


def source_material(surface):
    """The detailed source's material: the surface's colour times the part's painted tone, its roughness and metal, its normal map; and
    sockets a bake of the source's own occlusion or metal reads (`show`)."""
    if surface.blender:
        return surface.blender
    material = bpy.data.materials.new(surface.name)
    material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    nodes.clear()
    out = nodes.new('ShaderNodeOutputMaterial')
    shader = nodes.new('ShaderNodeBsdfPrincipled')
    tone = nodes.new('ShaderNodeAttribute'); tone.attribute_name = 'tone'
    coordinates = nodes.new('ShaderNodeUVMap'); coordinates.uv_map = 'UVMap'
    second = nodes.new('ShaderNodeMapping')
    second.inputs['Scale'].default_value = (0.63, 0.71, 1.0)
    second.inputs['Location'].default_value = (0.37, 0.19, 0.0)
    links.new(coordinates.outputs['UV'], second.inputs['Vector'])

    def laid(image):
        """A picture laid twice, the second lay shifted and of another size, each showing where the part's tone says."""
        first, other = nodes.new('ShaderNodeTexImage'), nodes.new('ShaderNodeTexImage')
        first.image = other.image = image
        links.new(coordinates.outputs['UV'], first.inputs['Vector']); links.new(second.outputs['Vector'], other.inputs['Vector'])
        both = nodes.new('ShaderNodeMix'); both.data_type = 'RGBA'
        links.new(tone.outputs['Alpha'], both.inputs[0]); links.new(first.outputs['Color'], both.inputs[6]); links.new(other.outputs['Color'], both.inputs[7])
        return both.outputs[2]

    mix = nodes.new('ShaderNodeVectorMath'); mix.operation = 'MULTIPLY'; mix.name = 'colour'
    links.new(laid(surface.colour), mix.inputs[0]); links.new(tone.outputs['Color'], mix.inputs[1])
    links.new(mix.outputs['Vector'], shader.inputs['Base Color'])
    split = nodes.new('ShaderNodeSeparateColor'); split.name = 'split'
    links.new(laid(surface.material), split.inputs['Color'])
    links.new(split.outputs['Green'], shader.inputs['Roughness']); links.new(split.outputs['Blue'], shader.inputs['Metallic'])
    bump = nodes.new('ShaderNodeNormalMap'); bump.uv_map = 'UVMap'
    links.new(laid(surface.normal), bump.inputs['Color']); links.new(bump.outputs['Normal'], shader.inputs['Normal'])
    emit = nodes.new('ShaderNodeEmission'); emit.name = 'emit'
    material.cycles.emission_sampling = 'NONE'   # its glow is only ever read off by a bake: no light to gather from a million triangles
    shader.name = 'shader'; out.name = 'out'
    links.new(shader.outputs['BSDF'], out.inputs['Surface'])
    surface.blender = material
    return material


def show(surfaces, what):
    """Each source material as itself ('surface'), or glowing with its own colour ('Colour': a metal has no diffuse colour for a
    diffuse bake to read), occlusion ('Red') or metal ('Blue') for a bake to read."""
    for surface in surfaces:
        if surface.blender is None:         # a surface no part was made of
            continue
        nodes, links = surface.blender.node_tree.nodes, surface.blender.node_tree.links
        for link in list(nodes['out'].inputs['Surface'].links):
            links.remove(link)
        if what == 'surface':
            links.new(nodes['shader'].outputs['BSDF'], nodes['out'].inputs['Surface'])
        elif what == 'Colour':
            links.new(nodes['colour'].outputs['Vector'], nodes['emit'].inputs['Color'])
            links.new(nodes['emit'].outputs['Emission'], nodes['out'].inputs['Surface'])
        else:
            links.new(nodes['split'].outputs[what], nodes['emit'].inputs['Color'])
            links.new(nodes['emit'].outputs['Emission'], nodes['out'].inputs['Surface'])


def lay_of(shape, number):
    """Which of its surface's two lays shows at each of a source shape's vertices, the `number`th of its asset's."""
    return smoothstep(-0.35, 0.35, waves(number + 77)(np.array(shape.vertices), 7.0))


def build(asset):
    """The asset's detailed source as objects, and its lean model as one object (its frames told apart by a face attribute)."""
    scene = bpy.context.scene
    high = []
    for number, (shape, surface, tone) in enumerate(asset.high):
        obj = mesh_object(f'high{number}', shape, outwards=id(shape) not in asset.as_given)
        attribute = obj.data.color_attributes.new('tone', 'FLOAT_COLOR', 'POINT')
        # Its alpha says which of the surface's two lays shows there (source_material), so a tile's marks don't come round in step.
        lay = (lay_of(shape, number) if shape.lay is None else np.asarray(shape.lay, dtype=np.float64))[:, None]
        attribute.data.foreach_set('color', np.concatenate([tone, lay], axis=1).astype(np.float32).ravel())
        obj.data.materials.append(source_material(surface))
        for polygon in obj.data.polygons:
            polygon.use_smooth = True
        high.append(obj)
    frames = sorted({frame for _, frame, _, _ in asset.low} | {frame for frame, *_ in asset.game_faces})
    whole, frame_of_face, flat_of_face, kept, given, sheet_of_face = Shape(), [], [], [], [], []
    for shape, frame, slot, flat in asset.low:
        whole.add(shape.vertices, shape.faces, shape.uvs)
        frame_of_face.extend([frames.index(frame)] * len(shape.faces)), flat_of_face.extend([flat] * len(shape.faces))
        kept.extend([0] * len(shape.faces)), given.extend([int(id(shape) in asset.as_given)] * len(shape.faces))
        sheet_of_face.extend([slot] * len(shape.faces))
    tints = [(1.0, 1.0, 1.0, 1.0)] * len(whole.uvs)
    for number, (frame, corners, uvs, which, hard) in enumerate(asset.game_faces):
        tints.extend((*tint, 1.0) for tint in asset.tints.get(number, [(1.0, 1.0, 1.0)] * len(corners)))
        whole.add([tuple(c) for c in corners], [tuple(range(len(corners)))], [(u, 1 - v) for u, v in uvs])
        frame_of_face.append(frames.index(frame)), flat_of_face.append(hard), kept.append(which), given.append(int(number not in asset.turned))
        sheet_of_face.append(0)
    shared_of_face = [0] * (len(kept) - len(asset.game_faces)) + [int(number in asset.shared_faces) for number in range(len(asset.game_faces))]
    low = mesh_object(asset.name, whole, outwards=False)  # tidy turns its parts outwards, leaving the game faces as given
    mesh = low.data
    mesh.attributes.new('frame', 'INT', 'FACE').data.foreach_set('value', frame_of_face)
    mesh.attributes.new('hard', 'INT', 'FACE').data.foreach_set('value', [int(f) for f in flat_of_face])
    mesh.attributes.new('game', 'INT', 'FACE').data.foreach_set('value', kept)
    mesh.attributes.new('given', 'INT', 'FACE').data.foreach_set('value', given)
    mesh.attributes.new('sheet', 'INT', 'FACE').data.foreach_set('value', sheet_of_face)
    mesh.attributes.new('shared', 'INT', 'FACE').data.foreach_set('value', shared_of_face)
    if asset.tints:
        # Held at half: the exporter keeps only 0 to 1, and a factor may lighten (up to 2). `write` sets them back.
        halved = np.array(tints, dtype=np.float32) * np.array([0.5, 0.5, 0.5, 1.0], dtype=np.float32)
        if halved[:, :3].max() > 1.0:
            raise ValueError(f'a colour factor of {2 * halved[:, :3].max():.2f}: the vertices carry up to 2 (a surface far lighter than its shared sheet)')
        mesh.color_attributes.new('tint', 'FLOAT_COLOR', 'CORNER').data.foreach_set('color', halved.ravel())
    return high, low, frames


def tidy(low, sharp_degrees=50.0, merge_flat=False):
    """Stage 2's hygiene on the lean model: doubles welded, normals outwards, smooth with the hard edges split. `merge_flat`
    (a further level) joins neighbouring faces that lie in one plane into one, within a frame and a kind of face."""
    mesh = low.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    hard = bm.faces.layers.int['hard']
    game = bm.faces.layers.int['game']
    given = bm.faces.layers.int['given']
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')   # left by a part whose sides were dropped
    bmesh.ops.recalc_face_normals(bm, faces=[f for f in bm.faces if not f[given]])
    if merge_flat:
        frame = bm.faces.layers.int['frame']
        sheet = bm.faces.layers.int['sheet']
        kind = lambda f: (f[frame], f[hard], f[game], f[given], f[sheet])
        # Faces on a shared material join too, where the material runs unbroken over their edge and their vertices' colour is
        # even (a wall's damp foot keeps its vertices; plain wall above it joins).
        tint = bm.loops.layers.float_color.get('tint')
        uv = bm.loops.layers.uv.active
        shared = bm.faces.layers.int.get('shared')

        def unbroken(edge):
            first, second = edge.link_faces
            if tint is None or uv is None or shared is None or not (first[shared] and second[shared]):
                return False            # a game's picture or a lit pane stands by itself, as ever
            for vert in edge.verts:
                ends = [next(loop for loop in face.loops if loop.vert == vert)[uv].uv for face in (first, second)]
                if (ends[0] - ends[1]).length > 1e-4:
                    return False
            colours = np.array([loop[tint][:3] for face in (first, second) for loop in face.loops])
            return float((colours.max(axis=0) - colours.min(axis=0)).max()) < 0.05      # the colours are held at half (build)

        for edge in bm.edges:
            edge.seam = (len(edge.link_faces) != 2 or kind(edge.link_faces[0]) != kind(edge.link_faces[1])
                         or (bool(edge.link_faces[0][game]) and not unbroken(edge)))
        bmesh.ops.dissolve_limit(bm, angle_limit=math.radians(0.5), use_dissolve_boundaries=False, verts=bm.verts[:], edges=bm.edges[:], delimit={'SEAM'})
        for edge in bm.edges:
            edge.seam = False
    for face in bm.faces:
        face.smooth = True
    for edge in bm.edges:
        faces = edge.link_faces
        if len(faces) != 2:
            edge.smooth = False
        else:
            angle = math.degrees(faces[0].normal.angle(faces[1].normal, 0.0))
            stiff = faces[0][hard] or faces[1][hard]
            # A face keeping a game picture stands by itself, but for those asked to be smooth with their like.
            apart = (faces[0][game] or faces[1][game]) and (stiff or faces[0][game] != faces[1][game])
            edge.smooth = angle <= (30.0 if stiff else sharp_degrees) and not apart
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()


def unwrap(low, margin=0.004):
    """Stage 3: the lean model's own uvs, cut where its faces turn more than 50 degrees, each sheet's islands packed at one texel
    density over the whole of that sheet. Faces keeping a game picture keep the uvs they were given."""
    bpy.context.view_layer.objects.active = low
    for obj in bpy.context.scene.objects:
        obj.select_set(obj is low)
    mesh = low.data
    game, sheet = np.zeros(len(mesh.polygons), dtype=np.int32), np.zeros(len(mesh.polygons), dtype=np.int32)
    mesh.attributes['game'].data.foreach_get('value', game)
    mesh.attributes['sheet'].data.foreach_get('value', sheet)
    for number in sorted(set(sheet[game == 0].tolist())):
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_mode(type='FACE')
        bpy.ops.mesh.select_all(action='DESELECT')
        bpy.ops.object.mode_set(mode='OBJECT')
        for polygon in mesh.polygons:
            polygon.select = bool(not game[polygon.index] and sheet[polygon.index] == number)
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.uv.smart_project(angle_limit=math.radians(50), island_margin=margin, area_weight=0.0, correct_aspect=True, scale_to_bounds=False)
        bpy.ops.uv.average_islands_scale()
        bpy.ops.uv.pack_islands(margin=margin, rotate=True)
        bpy.ops.object.mode_set(mode='OBJECT')
    return uv_report(low)


def uv_report(low):
    """Each sheet's use, said as a line: the share of the sheet its faces cover, and their texels a unit on a sheet 4096 across."""
    mesh = low.data
    count = len(mesh.polygons)
    game, sheet, area = np.zeros(count, dtype=np.int32), np.zeros(count, dtype=np.int32), np.zeros(count)
    mesh.attributes['game'].data.foreach_get('value', game)
    mesh.attributes['sheet'].data.foreach_get('value', sheet)
    mesh.polygons.foreach_get('area', area)
    uvs = np.zeros(len(mesh.loops) * 2)
    mesh.uv_layers.active.data.foreach_get('uv', uvs)
    uvs = uvs.reshape(-1, 2)
    covered = np.zeros(count)
    for polygon in mesh.polygons:
        ring = uvs[polygon.loop_start:polygon.loop_start + polygon.loop_total]
        x, y = ring[:, 0], ring[:, 1]
        covered[polygon.index] = abs(float(np.dot(x, np.roll(y, -1)) - np.dot(y, np.roll(x, -1)))) / 2
    lines = []
    for number in sorted(set(sheet[game == 0].tolist())):
        which = (game == 0) & (sheet == number)
        share = covered[which].sum()
        lines.append(f'sheet {number}: {which.sum()} faces, {share * 100:.0f}% of the sheet covered, {4096 * math.sqrt(share / max(area[which].sum(), 1e-9)):.1f} texels a unit at 4096')
    return lines


def bake(asset, high, low, surfaces, size, folder, samples=24, occlusion_samples=None, cage=0.35, reach=1.2):
    """Stage 4: colour, normal, roughness, occlusion (the shape's times the source's own) and metal from the detailed source onto the
    lean model's uvs, written to `folder` as <name>_color.png, _normal.png and _orm.png, and for each named sheet as
    <name>_<sheet>_color.png and so on. One bake fills every sheet. Returns the model's own material and pictures; all of them
    are left in `asset.baked`."""
    scene = bpy.context.scene
    os.makedirs(folder, exist_ok=True)
    low.data.materials.clear()
    sheets = [(name, asset.sheet_sizes.get(name, size), bpy.data.materials.new(f'{asset.name}_{name}' if name else asset.name)) for name in asset.sheets]
    targets = []
    for _, _, material in sheets:
        material.use_nodes = True
        targets.append(material.node_tree.nodes.new('ShaderNodeTexImage'))
        material.node_tree.nodes.active = targets[-1]
    low.data.materials.append(sheets[0][2])
    for number, _ in enumerate(asset.game_textures):
        # A face keeping a game picture takes nothing from the bake: a material of its own, with a spare picture for the bake to pass by.
        game = bpy.data.materials.new(f'{asset.name}_game{number}')
        game.use_nodes = True
        spare = game.node_tree.nodes.new('ShaderNodeTexImage')
        spare.image = bpy.data.images.new('spare', 8, 8)
        game.node_tree.nodes.active = spare
        low.data.materials.append(game)
    for _, _, material in sheets[1:]:
        low.data.materials.append(material)
    kept, sheet = np.zeros(len(low.data.polygons), dtype=np.int32), np.zeros(len(low.data.polygons), dtype=np.int32)
    low.data.attributes['game'].data.foreach_get('value', kept)
    low.data.attributes['sheet'].data.foreach_get('value', sheet)
    # The materials in order: the model's own, the game pictures', the named sheets'.
    low.data.polygons.foreach_set('material_index', np.where(kept > 0, kept, np.where(sheet > 0, len(asset.game_textures) + sheet, 0)).astype(np.int32))
    for obj in scene.objects:
        obj.select_set(obj in high or obj is low)
    bpy.context.view_layer.objects.active = low
    settings = scene.render.bake
    settings.use_selected_to_active = True
    settings.cage_extrusion = cage       # how far off the lean model a ray starts: past the source's highest relief
    settings.max_ray_distance = reach
    settings.margin = max(4, size // 256)
    settings.margin_type = 'EXTEND'
    settings.use_clear = True
    scene.world.light_settings.distance = 5.0
    scene.cycles.samples = samples
    results = {}
    # Sheets that take from the same parts of the source are baked together; one whose faces don't see a part (`own_source`) by itself.
    groups = {}
    for number in range(len(sheets)):
        groups.setdefault(frozenset(n for n in range(len(high)) if asset.kept_to.get(n, number) == number), []).append(number)
    spare = bpy.data.images.new('spare_sheet', 8, 8)

    def one(name, kind, colour, what='surface', **more):
        images = []
        for (sheet_name, side, _), target in zip(sheets, targets):
            images.append(bpy.data.images.new(f'{asset.name}_{sheet_name}_{name}', side, side, alpha=False, float_buffer=not colour))
            images[-1].colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
        show(surfaces, what)
        started = time.time()
        for visible, members in groups.items():
            for number, target in enumerate(targets):
                target.image = images[number] if number in members else spare
            for number, obj in enumerate(high):
                obj.select_set(number in visible)
                obj.hide_render = number not in visible   # nor does a part these sheets don't see shade them: it isn't drawn there
            low.select_set(True)
            bpy.context.view_layer.objects.active = low
            bpy.ops.object.bake(type=kind, use_selected_to_active=True, cage_extrusion=settings.cage_extrusion, max_ray_distance=settings.max_ray_distance,
                                margin=settings.margin, margin_type='EXTEND', use_clear=True, target='IMAGE_TEXTURES', save_mode='INTERNAL', **more)
        for obj in high:
            obj.hide_render = False
        results[name] = []
        for (_, side, _), image in zip(sheets, images):
            values = np.empty(side * side * 4, dtype=np.float32)
            image.pixels.foreach_get(values)
            results[name].append(values.reshape(side, side, 4)[..., :3].astype(np.float32))
            bpy.data.images.remove(image)
        print(f'baked {name} in {time.time() - started:.0f} s', flush=True)

    one('color', 'EMIT', True, what='Colour')
    one('normal', 'NORMAL', False, normal_space='TANGENT')
    one('roughness', 'ROUGHNESS', False)
    scene.cycles.samples = occlusion_samples or samples * 4   # the one pass that is light gathered, not a surface read off
    one('shape', 'AO', False)
    scene.cycles.samples = samples
    one('occlusion', 'EMIT', False, what='Red')
    one('metal', 'EMIT', False, what='Blue')
    show(surfaces, 'surface')
    asset.baked = []
    for number, (sheet_name, side, material) in enumerate(sheets):
        orm = np.stack([np.clip(results['shape'][number][..., 0] ** 0.8, 0, 1) * results['occlusion'][number][..., 0], results['roughness'][number][..., 0],
                        results['metal'][number][..., 0]], axis=-1)
        stem = f'{asset.name}_{sheet_name}' if sheet_name else asset.name
        paths = {}
        for name, values, colour in (('color', results['color'][number], True), ('normal', results['normal'][number], False), ('orm', orm, False)):
            image = bpy.data.images.new(f'{stem}_{name}_out', side, side, alpha=False)
            image.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
            image.pixels.foreach_set(np.concatenate([np.clip(values, 0, 1), np.ones((side, side, 1))], axis=-1).astype(np.float32).ravel())
            image.filepath_raw = os.path.join(folder, f'{stem}_{name}.png')
            image.file_format = 'PNG'
            image.save()
            bpy.data.images.remove(image)
            paths[name] = os.path.join(folder, f'{stem}_{name}.png')
        asset.baked.append((sheet_name, material, paths))
    return asset.baked[0][1], asset.baked[0][2]


def finish_material(material, paths):
    """The lean model's material as the exporter reads it: its colour and its normal map (its third picture is added to the file by
    `write`, which the exporter has no plain way to say)."""
    nodes, links = material.node_tree.nodes, material.node_tree.links
    nodes.clear()
    out = nodes.new('ShaderNodeOutputMaterial')
    shader = nodes.new('ShaderNodeBsdfPrincipled')
    colour = nodes.new('ShaderNodeTexImage'); colour.image = bpy.data.images.load(paths['color'])
    normal = nodes.new('ShaderNodeTexImage'); normal.image = bpy.data.images.load(paths['normal']); normal.image.colorspace_settings.name = 'Non-Color'
    bump = nodes.new('ShaderNodeNormalMap')
    links.new(colour.outputs['Color'], shader.inputs['Base Color'])
    links.new(normal.outputs['Color'], bump.inputs['Color']); links.new(bump.outputs['Normal'], shader.inputs['Normal'])
    links.new(shader.outputs['BSDF'], out.inputs['Surface'])
    material.use_backface_culling = True


def split_frames(low, frames, places):
    """The lean model as the game's frames: an object each, named as its frame and standing where the frame does (`places`, in
    Blender's axes), the first of `places` the parent of the rest. A place is where the frame stands, or its whole matrix where
    the game's frame is turned or scaled at rest (a ladder the game stretches from a unit one): a frame's mesh lies in the
    frame's own space, so its points are taken back through that matrix."""
    scene = bpy.context.scene
    made = []

    def stands(frame):
        place = places.get(frame, (0, 0, 0))
        return place.copy() if isinstance(place, Matrix) else Matrix.Translation(Vector(place))

    for number, frame in enumerate(frames):
        obj = low.copy()
        obj.data = low.data.copy()
        obj.name = obj.data.name = frame
        scene.collection.objects.link(obj)
        bm = bmesh.new()
        bm.from_mesh(obj.data)
        layer = bm.faces.layers.int['frame']
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if f[layer] != number], context='FACES')
        stretched = isinstance(places.get(frame), Matrix) and any(abs(scale - 1.0) > 1e-6 for scale in stands(frame).to_scale())
        if not stretched:
            bmesh.ops.transform(bm, matrix=stands(frame).inverted(), verts=bm.verts)
        bm.to_mesh(obj.data)
        bm.free()
        if stretched:
            # The game turns a frame's normals by its axes at unit length, whatever its scale: the mesh keeps the normals it has
            # as it stands, turned back only, not those its stretched shape would give.
            back = stands(frame).to_quaternion().to_matrix().inverted()
            normals = [tuple(back @ Vector(corner.vector)) for corner in obj.data.corner_normals]
            obj.data.transform(stands(frame).inverted())
            obj.data.normals_split_custom_set(normals)
        obj.matrix_world = stands(frame)
        made.append(obj)
    bpy.data.objects.remove(low)
    root = next(obj for obj in made if obj.name == next(iter(places)))  # the first place named is the model's first frame
    for obj in made:
        if obj is not root:
            obj.parent = root
            obj.matrix_parent_inverse.identity()
            obj.matrix_basis = stands(root.name).inverted() @ stands(obj.name)
    return [root] + [obj for obj in made if obj is not root]


def check(objects, budget):
    """Stage 5: each frame's mesh checked (no loose vertices, no faces of no area, no face twice, no edge of more than two faces), and
    the triangles counted against the role's budget. Open edges are counted and said, not failed: parts let into each other are open
    there by design, so a cap left off by mistake isn't caught here. Not done here: the vertex cache order and the colour's mean
    against the original's (the standard's stage 5 and section 6), nor do tools/vegetation's qa.py and blender_qa.py read these files."""
    report, triangles, failures = [], 0, []
    for obj in objects:
        bm = bmesh.new()
        bm.from_mesh(obj.data)
        bmesh.ops.triangulate(bm, faces=bm.faces)
        loose = sum(1 for v in bm.verts if not v.link_faces)
        flat = sum(1 for f in bm.faces if f.calc_area() < 1e-8)
        seen, twice = set(), 0
        for face in bm.faces:
            key = tuple(sorted(v.index for v in face.verts))
            twice += key in seen
            seen.add(key)
        open_edges = sum(1 for e in bm.edges if len(e.link_faces) == 1)
        crowded = sum(1 for e in bm.edges if len(e.link_faces) > 2)
        triangles += len(bm.faces)
        report.append(f'{obj.name}: {len(bm.faces)} triangles, loose vertices {loose}, faces of no area {flat}, faces twice {twice}, '
                      f'open edges {open_edges} (open ends by design), edges of more than two faces {crowded}')
        if loose or flat or twice or crowded:
            failures.append(obj.name)
        bm.free()
    report.append(f'total {triangles} / {budget[1]} triangles (role {budget[0]} to {budget[1]}): ' + ('pass' if triangles <= budget[1] else 'FAIL'))
    if triangles > budget[1]:
        failures.append('budget')
    return report, failures


def add_markers(gltf, markers):
    """The asset's markers added to a written file's nodes: each an empty node under its frame's, at its place (given in Blender's
    axes, written in the file's). The frames are only placed, never turned (split_frames), which is checked."""
    nodes = gltf['nodes']
    parent = {child: number for number, node in enumerate(nodes) for child in node.get('children', [])}
    for name, place, frame in markers:
        under = next((number for number, node in enumerate(nodes) if node.get('name') == frame), None)
        if under is None:
            raise ValueError(f'the marker {name} names the frame {frame}, which the file has not')
        if place is None:               # a frame hidden: its node alone, at its parent's place
            nodes.append({'name': name})
            nodes[under].setdefault('children', []).append(len(nodes) - 1)
            continue
        there = np.array([place[0], place[2], -place[1]])
        number = under
        while number is not None:
            if any(key in nodes[number] for key in ('rotation', 'scale', 'matrix')):
                raise ValueError(f'{nodes[number].get("name")} is turned or scaled: a marker under it needs more than its place')
            there -= np.array(nodes[number].get('translation', (0.0, 0.0, 0.0)))
            number = parent.get(number)
        nodes.append({'name': name, 'translation': [round(float(v), 5) for v in there]})
        nodes[under].setdefault('children', []).append(len(nodes) - 1)


def whole_tints(gltf, folder):
    """The vertices' colours of a written file set back from the half they were held at (`build`), as floats: a factor over 1
    lightens. Each colour accessor's values are written anew at the buffer's end."""
    buffer = gltf['buffers'][0]
    file = os.path.join(folder, buffer['uri'])
    with open(file, 'rb') as stream:
        data = bytearray(stream.read())
    kinds = {5121: (np.uint8, 255.0), 5123: (np.uint16, 65535.0), 5126: (np.float32, 1.0)}
    for number in sorted({primitive['attributes']['COLOR_0'] for mesh in gltf['meshes'] for primitive in mesh['primitives'] if 'COLOR_0' in primitive['attributes']}):
        accessor = gltf['accessors'][number]
        view = gltf['bufferViews'][accessor['bufferView']]
        kind, full = kinds[accessor['componentType']]
        width = {'VEC3': 3, 'VEC4': 4}[accessor['type']]
        size = np.dtype(kind).itemsize * width
        start, stride = view.get('byteOffset', 0) + accessor.get('byteOffset', 0), view.get('byteStride', size)
        rows = np.array([np.frombuffer(data, dtype=kind, count=width, offset=start + i * stride) for i in range(accessor['count'])], dtype=np.float32) / full
        rows[:, :3] *= 2.0
        data.extend(b'\0' * (-len(data) % 4))
        gltf['bufferViews'].append({'buffer': 0, 'byteOffset': len(data), 'byteLength': rows.size * 4, 'target': 34962})
        data.extend(rows.astype('<f4').tobytes())
        accessor.update({'bufferView': len(gltf['bufferViews']) - 1, 'componentType': 5126})
        accessor.pop('byteOffset', None), accessor.pop('normalized', None)
        accessor.pop('min', None), accessor.pop('max', None)
    buffer['byteLength'] = len(data)
    with open(file, 'wb') as stream:
        stream.write(data)


def write(objects, path, asset, paths):
    """The frames written as a .gltf with its buffer and pictures beside it, then the file's materials completed: each sheet's
    occlusion, roughness and metal picture, and the game's own picture named where a face keeps one (no pixel of the game's is
    written). `paths` is the model's own sheet's pictures; the named sheets' are `asset.baked`'s."""
    folder = os.path.dirname(path)
    missing = [f'{name} under {frame}' for name, _, frame in asset.markers if frame not in {obj.name for obj in objects}]
    if missing:                         # said before anything is written: a marker's frame is one of the model's
        raise ValueError('markers under frames the model lacks: ' + ', '.join(missing))
    os.makedirs(folder, exist_ok=True)
    for obj in bpy.context.scene.objects:
        obj.select_set(obj in objects)
    bpy.ops.export_scene.gltf(filepath=path, export_format='GLTF_SEPARATE', use_selection=True, export_yup=True, export_apply=False,
                              export_tangents=False, export_materials='EXPORT', export_image_format='AUTO', export_extras=False,
                              export_animations=False, export_skins=False, export_morph=False,
                              **({'export_vertex_color': 'NAME', 'export_vertex_color_name': 'tint', 'export_all_vertex_colors': False} if asset.tints else {}))
    with open(path) as file:
        gltf = json.load(file)
    if asset.tints:
        whole_tints(gltf, folder)
    stem = os.path.splitext(os.path.basename(path))[0]
    gltf.setdefault('samplers', [{}])
    orm_of = {}                         # by a baked material's name, its occlusion, roughness and metal picture's texture
    written = {material['name'] for material in gltf['materials']}
    for sheet, baked, its in asset.baked or [('', None, paths)]:
        source, tag = (f'{asset.name}_{sheet}', f'{stem}_{sheet}') if sheet else (asset.name, stem)
        if baked is not None and baked.name not in written:        # a sheet none of the lean model's faces is on: nothing of it is written
            continue
        if sheet in asset.own_pictures:
            raise ValueError(f'the sheet {sheet!r} and a painting of that name would share their files')
        wanted = {'color': f'{tag}_color.png', 'normal': f'{tag}_normal.png', 'orm': f'{tag}_orm.png'}
        for image in gltf.get('images', []):
            uri = image.get('uri', '')
            for kind in ('color', 'normal'):
                if os.path.basename(uri) == f'{source}_{kind}.png' and uri != wanted[kind]:
                    os.replace(os.path.join(folder, uri), os.path.join(folder, wanted[kind]))
                    image['uri'] = wanted[kind]
        if os.path.dirname(os.path.abspath(its['orm'])) == os.path.abspath(folder):
            os.replace(its['orm'], os.path.join(folder, wanted['orm']))
        else:
            shutil.copyfile(its['orm'], os.path.join(folder, wanted['orm']))
        gltf['images'].append({'uri': wanted['orm'], 'name': f'{tag}_orm'})
        gltf['textures'].append({'source': len(gltf['images']) - 1, 'sampler': 0})
        orm_of[baked.name if baked is not None else source] = len(gltf['textures']) - 1
    for material in gltf['materials']:
        pbr = material.setdefault('pbrMetallicRoughness', {})
        game = [(texture, glow) for number, (texture, glow) in enumerate(asset.game_textures) if material['name'] == f'{asset.name}_game{number}']
        if game and game[0][0].startswith('own:'):
            # A painting of our own: its three pictures beside the file, shaded as the baked material is.
            own, lit = game[0][0][4:], game[0][1]
            index = {}
            for kind, source in asset.own_pictures[own].items():
                # A shared material's pictures lie once in the pack, under their own names, for every model that takes them.
                uri = asset.shared_at + os.path.basename(source) if own in asset.shared_names and asset.shared_at else f'{stem}_{own}_{kind}.png'
                os.makedirs(os.path.dirname(os.path.join(folder, uri)), exist_ok=True)
                shutil.copyfile(source, os.path.join(folder, uri))
                gltf['images'].append({'uri': uri, 'name': f'{stem}_{own}_{kind}'})
                gltf['textures'].append({'source': len(gltf['images']) - 1, 'sampler': 0})
                index[kind] = len(gltf['textures']) - 1
            if lit:
                # A light as export-model writes the game's: its picture its own glow, unlit, the game's codes kept.
                pbr.update({'baseColorFactor': [1.0, 1.0, 1.0, 1.0], 'baseColorTexture': {'index': index['color']}, 'metallicFactor': 0.0,
                            'roughnessFactor': 1.0})
                material.update({'emissiveFactor': [1.0, 1.0, 1.0], 'emissiveTexture': {'index': index['color']}, 'extras': {'game_codes': lit}})
                material.pop('normalTexture', None)
                material.setdefault('extensions', {})['KHR_materials_unlit'] = {}
                if 'KHR_materials_unlit' not in gltf.setdefault('extensionsUsed', []):
                    gltf['extensionsUsed'].append('KHR_materials_unlit')
            else:
                pbr.update({'baseColorFactor': [1.0, 1.0, 1.0, 1.0], 'baseColorTexture': {'index': index['color']}, 'metallicFactor': 1.0,
                            'roughnessFactor': 1.0, 'metallicRoughnessTexture': {'index': index['orm']}})
                material['normalTexture'] = {'index': index['normal']}
                material['occlusionTexture'] = {'index': index['orm']}
        elif game:
            # A material as export-model writes the game's: matte, no maps, the picture the game's own by its name. The file beside it is
            # a blank the size of nothing: glTF wants a picture there, the game reads the name.
            texture, glow = game[0]
            pbr.update({'baseColorFactor': [1.0, 1.0, 1.0, 1.0], 'metallicFactor': 0.0, 'roughnessFactor': 1.0})
            placeholder = os.path.join(folder, f'{stem}_game.png')
            if not os.path.exists(placeholder):
                image = bpy.data.images.new('placeholder', 4, 4)
                image.filepath_raw, image.file_format = placeholder, 'PNG'
                image.save()
            gltf['images'].append({'uri': os.path.basename(placeholder), 'name': texture, 'extras': {'game_texture': texture}})
            gltf['textures'].append({'source': len(gltf['images']) - 1, 'sampler': 0})
            pbr['baseColorTexture'] = {'index': len(gltf['textures']) - 1}
            material.pop('normalTexture', None)
            if glow:
                material.update({'alphaMode': 'BLEND', 'doubleSided': True, 'extras': {'game_codes': glow}})
                material.setdefault('extensions', {})['KHR_materials_unlit'] = {}
                if 'KHR_materials_unlit' not in gltf.setdefault('extensionsUsed', []):
                    gltf['extensionsUsed'].append('KHR_materials_unlit')
        else:
            orm = orm_of[material['name']]
            pbr.update({'metallicFactor': 1.0, 'roughnessFactor': 1.0, 'metallicRoughnessTexture': {'index': orm}})
            material['occlusionTexture'] = {'index': orm}
    add_markers(gltf, asset.markers)
    with open(path, 'w') as file:
        json.dump(gltf, file, indent=1)
    return gltf
