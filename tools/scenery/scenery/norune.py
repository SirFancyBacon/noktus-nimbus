"""What Norune's houses share when they are made: their materials, the town's shared sheets they lie on, and the stages from a
described house to its written file (a house's script gives its levels, its frames and how it is described)."""
import os
import sys
import tempfile
import time

from . import kit


def surfaces():
    """The houses' materials, each one's mean colour the game's of that material on Norune's houses."""
    return {
        'wood': kit.wood(mean_srgb=(92, 80, 62)),
        'door_wood': kit.wood('door_wood', mean_srgb=(88, 70, 52)),
        'trim': kit.wood('trim', mean_srgb=(99, 92, 82), contrast=1.4),
        'stone': kit.photo('mortar', 'rock_face_03', (158, 134, 102), tile=9.0, contrast=0.5, roughness=(0.9, 1.0)),
        'thatch': kit.photo('thatch', 'reed_roof_04', (175, 147, 92), tile=18.0, contrast=1.2, roughness=(0.85, 1.0)),
        'dark_thatch': kit.photo('dark_thatch', 'reed_roof_04', (66, 46, 32), tile=12.0, contrast=1.1, roughness=(0.85, 1.0)),
        'brick': kit.photo('brick', 'rock_face_03', (98, 80, 75), tile=10.0, contrast=0.8, roughness=(0.8, 1.0)),
        'joint': kit.photo('joint', 'rock_face_03', (58, 51, 47), tile=7.0, contrast=0.5, roughness=(0.9, 1.0)),
        'soot': kit.plain('soot', (12, 11, 10), 0.95),
        'glass': kit.plain('glass', (30, 36, 40), 0.18),
        'forged': kit.iron('forged', paint_srgb=(60, 58, 56), rust_srgb=(78, 46, 28), bare=True),
        'patina': kit.iron('patina', paint_srgb=(60, 76, 68), rust_srgb=(34, 42, 36)),
        'lamp_glass': kit.plain('lamp_glass', (140, 165, 205), 0.15),
        'mount': kit.iron('mount', paint_srgb=(128, 118, 112), rust_srgb=(112, 84, 68)),
        'step_stone': kit.photo('step_stone', 'mossy_rock', (101, 94, 72), tile=33.0, contrast=0.8, roughness=(0.8, 1.0)),
        'tread_stone': kit.photo('tread_stone', 'mossy_rock', (138, 129, 100), tile=33.0, contrast=0.3, roughness=(0.8, 1.0)),
        'pole_wood': kit.wood('pole_wood', mean_srgb=(93, 71, 50)),
        'panel_wood': kit.wood('panel_wood', mean_srgb=(80, 70, 59)),
    }


def take_library(a, s, library):
    """The town's shared materials for a house (`library`, the folder `norune_library.py` wrote): its timber, thatch and iron
    lie on the one sheet of each, the darker or browner kinds toned from it. Returns a sheet's pictures by its name."""
    a.shared_at = '../../shared/norune/'
    sheet = lambda name: {kind: os.path.join(library, f'{name}_{kind}.png') for kind in ('color', 'normal', 'orm')}
    for name, kinds in (('norune_timber', ('wood', 'pole_wood', 'panel_wood')), ('norune_thatch', ('thatch', 'dark_thatch')), ('norune_iron', ('forged',))):
        for kind in kinds:
            a.share(s[kind], name, sheet(name), kit.mean_colour(s[kind]) / kit.picture_mean(sheet(name)['color']))
    return sheet


def make(describe, levels, frames, place='gedit/e01', stands=None):
    """A house made from the command line: `describe(level, s, window_lit, lamp_lit, library)` gives its asset; `levels` are
    its distance levels, nearest first, each (the game's model, the triangles it may have, the size its own pictures are baked
    at); `frames` the frames it names, its main one first; `stands(level)` gives where frames stand that are not at the
    model's own place (`kit.split_frames`), by the name each has at the nearest level.

        -- --library DIR [--level 0|1|2] [--size N] [--out DIR] [--masters DIR] [--shape FILE]"""
    from norune_toan_house import lit_picture          # the lit panes' pictures, the same on every house
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    option = lambda name, default: args[args.index(name) + 1] if name in args else default
    level = int(option('--level', '0'))
    name, budget, size = levels[level]
    size = int(option('--size', str(size)))
    library = option('--library', None)
    if not library:
        sys.exit("--library DIR: the folder of the town's shared pictures (norune_library.py)")
    repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
    out = option('--out', os.path.join(repo, 'port', 'datapacks', 'high_detail_meshes'))
    masters = option('--masters', None) or tempfile.mkdtemp(prefix='norune_house_')
    kit.reset()
    s = surfaces()
    started = time.time()
    asset = describe(level, s, lit_picture(masters, 'window_lit', (255, 206, 112), (214, 132, 48), bars=(0.5 / 4.9, 0.5 / 7.2) if level else None),
                  lit_picture(masters, 'lamp_lit', (255, 236, 176), (240, 176, 84)), library)
    print(f'described in {time.time() - started:.0f} s', flush=True)
    high, low, built = kit.build(asset)
    unlisted = sorted(set(built) - {asset.names.get(frame, frame) for frame in frames})
    if unlisted:
        sys.exit('frames the house uses but does not list: ' + ', '.join(unlisted))
    print(f'built by {time.time() - started:.0f} s', flush=True)
    kit.tidy(low, merge_flat=level > 0)
    print('lean model:', sum(len(p.vertices) - 2 for p in low.data.polygons), 'triangles', flush=True)
    if option('--shape', None):         # the shape alone, to look at before the bake
        for image in kit.bpy.data.images:
            if image.has_data and not image.packed_file:
                image.pack()
        kit.bpy.ops.wm.save_as_mainfile(filepath=option('--shape', None))
        return
    print('\n'.join(kit.unwrap(low, margin=0.002)), flush=True)
    print(f'unwrapped by {time.time() - started:.0f} s', flush=True)
    # A further level's coarse roof lies inside the source's, so its rays start further off.
    cage, reach = ((1.6, 3.2), (2.0, 4.0), (2.8, 5.6))[level]
    material, paths = kit.bake(asset, high, low, list(s.values()), size, masters, samples=6, occlusion_samples=64, cage=cage, reach=reach)
    for _, its_material, its_paths in asset.baked:
        kit.finish_material(its_material, its_paths)
    for obj in high:
        kit.bpy.data.objects.remove(obj)
    given = stands(level) if stands else {}
    places = {asset.names.get(frame, frame): given.get(frame, (0, 0, 0)) for frame in frames}
    objects = kit.split_frames(low, built, places)
    report, failures = kit.check(objects, budget)
    print('\n'.join('QA ' + line for line in report))
    if failures:
        print('QA FAILED, nothing written:', ', '.join(failures))
        sys.exit(1)
    kit.write(objects, os.path.join(out, place, name + '.gltf'), asset, paths)
