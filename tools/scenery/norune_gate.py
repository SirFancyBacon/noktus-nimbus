"""Norune's entrance gate (the town's `gedit/e01/scene.scn.offset_3411136`): two posts and a lintel of rough timber, braced, the village
sign hung from iron straps, an iron collar on each post carrying a fire cup, and a low cross-braced gate of two leaves.

    blender --background --factory-startup --python tools/scenery/norune_gate.py -- [--size 2048] [--out DIR] [--masters DIR]

Role: a medium environment asset, 1,000 to 3,000 triangles, one level (the game has one model of it). Its measurements are typed here
from the game's gate looked at beside it: posts 5.6 square and 100 tall, 100 apart; the lintel 6.4 square, 111.4 long; the sign 60 by
26.5; the leaves 51 long, 1.0 to 9.3 off the ground. Where the game's two cards of firelight lie on the
ground are the game's own numbers, typed. Frames: `obj4` (the gate), `mon1` and `mon2` (the leaves, hung at each post).
The sign's two faces are our own painting of the game's sign (`scenery/signboard.py`, its symbols `scenery/lettering.py`).
"""
import math
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scenery import kit, signboard  # noqa: E402

NAME = 'scene.scn.offset_3411136'
PLACE = 'gedit/e01'
BUDGET = (1000, 3000)
FRAMES = {'obj4': (0, 0, 0), 'mon1': (4.3, 50.0, 0), 'mon2': (4.3, -50.0, 0), 'effect1__cfapp': (0, 0, 0)}  # Blender's axes: the game's z is -y here


def gate(wood, plate, forged, sign):
    a = kit.Asset('norune_gate', seed=31)
    for y in (-50.0, 50.0):
        s = 1 if y > 0 else -1
        # A post, its foot damp and dark; its top lies under the lintel and its foot in the ground, so neither is capped.
        a.beam((0, y, -0.3), (0, y, 100.4), 5.6, 5.6, wood, 'obj4', caps=(False, False), corner=0.75, corner_points=3, rings=6, grime=16.0)
        # The brace from the post up to the lintel, let into both.
        a.beam((0, y - s * 0.6, 78.0), (0, y - s * 24.3, 101.6), 5.2, 1.9, wood, 'obj4', caps=(False, False), corner=0.3, rings=2, dark=0.93)
        # The collar round the post, riveted, and the fire cup it carries on a forged arm.
        r = 3.16
        a.band([(r, y - r, 36.9), (r, y + r, 36.9), (-r, y + r, 36.9), (-r, y - r, 36.9)], 0.7, 8.4, (0, 0, 1), plate, 'obj4')
        for face, (nx, ny) in enumerate(((1, 0), (0, 1), (-1, 0), (0, -1))):
            for across in (-2.3, 2.3):
                for up in (34.0, 39.8):
                    a.rivet((nx * 3.5 - ny * across, y + ny * 3.5 + nx * across, up), (nx, ny, 0), 0.42, plate, dark=0.8)
        a.beam((3.3, y, 35.2), (9.4, y, 39.6), 1.5, 0.6, forged, 'obj4', side=(0, 1, 0), caps=(False, False), corner=0.12, sway=0.0, relief=0.0, flat=True)
        a.beam((3.3, y, 33.6), (8.4, y, 38.4), 0.9, 0.5, forged, 'obj4', side=(0, 1, 0), caps=(False, False), corner=0.1, sway=0.0, relief=0.0, flat=True, low=False)
        a.cup((11.3, y, 0), [(0.0, 38.9), (1.7, 38.9), (2.7, 40.3), (3.45, 42.4), (3.7, 43.1), (3.3, 43.1), (3.05, 42.3), (2.35, 40.6), (1.5, 39.7), (0.0, 39.7)],
              forged, 'obj4', sides=12)
        # The hinge block the leaf hangs on.
        a.beam((3.5, y, 2.4), (3.5, y, 7.6), 2.0, 2.6, forged, 'obj4', side=(1, 0, 0), corner=0.2, sway=0.0, relief=0.0, flat=True, corner_points=1)
    # The lintel, its ends standing past the posts.
    a.beam((0, -55.7, 103.2), (0, 55.7, 103.2), 6.4, 6.4, wood, 'obj4', side=(1, 0, 0), corner=0.8, corner_points=3, rings=6)
    for y in (-20.0, 20.0):
        # A strap round the lintel, and the two flat bars that carry the sign from it, each ending in a riveted plate on the board.
        r = 3.45
        a.band([(r, y, 99.75), (r, y, 106.65), (-r, y, 106.65), (-r, y, 99.75)], 0.5, 7.4, (0, -1, 0), plate, 'obj4')
        for x in (-1.0, 1.0):
            s = 1 if x > 0 else -1
            # The plate lies on the board's face (0.4 thick) and the bar on the plate, from the strap's underside down: neither
            # runs through the other.
            a.beam((x + s * 0.2, y - 3.6, 90.6), (x + s * 0.2, y + 3.6, 90.6), 3.4, 0.4, plate, 'obj4', side=(0, 0, 1), corner=0.08, sway=0.0, relief=0.0, flat=True, corner_points=1)
            a.beam((x + s * 0.65, y, 99.5), (x + s * 0.65, y, 89.5), 1.6, 0.5, forged, 'obj4', side=(0, 1, 0), caps=(False, True), corner=0.1, sway=0.0, relief=0.0, flat=True, corner_points=1)
            for across in (-2.6, 2.6):
                a.rivet((x + s * 0.4, y + across, 90.6), (s, 0, 0), 0.36, plate, dark=0.8)
            for across in (-2.4, 2.4):
                for up in (101.4, 105.0):
                    a.rivet((s * 3.7, y + across, up), (s, 0, 0), 0.42, plate, dark=0.8)
    # The sign: a board whose two faces are our painting of the game's sign (scenery/signboard.py).
    a.beam((0, -30, 78.75), (0, 30, 78.75), 2.0, 26.5, wood, 'obj4', side=(1, 0, 0), corner=0.0, corner_points=1, sway=0.0, relief=0.02, flat=True, drop=(0, 2), dark=0.9)
    for x in (1, -1):
        # Each face reads the right way round to whoever stands before it, as the game's does.
        a.painted_face('obj4', [(x, x * 30, 65.5), (x, x * 30, 92.0), (x, -x * 30, 92.0), (x, -x * 30, 65.5)], [(1, 1), (1, 0), (0, 0), (0, 1)], 'sign', sign)
    # The light the game lays on the ground under each fire: its own card, kept, as its own frame.
    for y0, y1, x0 in ((0.5, 100.5, -30.7), (-100.5, -0.5, -30.8)):
        a.game_face('effect1__cfapp', [(x0, y0, 0.2), (x0 + 100, y0, 0.2), (x0 + 100, y1, 0.2), (x0, y1, 0.2)],
                    [(0, 1), (1, 1), (1, 0), (0, 0)], 'e01b26', glow='cfapp')
    # The two leaves of the low gate: rails, uprights and crossed braces of squared timber.
    for frame, s in (('mon1', 1), ('mon2', -1)):
        x = 4.35
        bar = dict(surface=wood, frame=frame, sway=0.012, relief=0.04, flat=True, corner_points=1)
        for z in (1.65, 8.65):
            a.beam((x, s * 51.0, z), (x, s * 0.1, z), 1.3, 1.3, side=(1, 0, 0), corner=0.14, rings=3, grime=5.0, **bar)
        uprights = (50.0, 33.5, 17.3, 0.7)
        for y in uprights:
            a.beam((x, s * y, 2.1), (x, s * y, 8.2), 1.15, 1.0, side=(1, 0, 0), caps=(False, False), corner=0.12, grime=5.0, **bar)
        for near, far in zip(uprights, uprights[1:]):
            for way, lean in ((0, 0.22), (1, -0.22)):
                low, high = (near - 0.5, far + 0.5) if way else (far + 0.5, near - 0.5)
                a.beam((x + lean, s * low, 2.2), (x + lean, s * high, 8.1), 0.5, 0.85, side=(1, 0, 0), caps=(False, False), corner=0.08, grime=5.0, **bar)
    return a


def main():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    option = lambda name, default: args[args.index(name) + 1] if name in args else default
    size = int(option('--size', '2048'))
    repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    out = option('--out', os.path.join(repo, 'port', 'datapacks', 'high_detail_meshes'))
    masters = option('--masters', None) or tempfile.mkdtemp(prefix='norune_gate_')   # the baked masters: never left in the pack
    kit.reset()
    # The game's timber's picture averages sRGB (80, 69, 46); drawn in the game on 2026-12-25 ours came out about a tenth darker
    # than the game's own from the same places, so its mean is set that much higher.
    wood = kit.wood(mean_srgb=(86, 74, 49))
    plate = kit.iron('plate')
    forged = kit.iron('forged', paint_srgb=(86, 84, 82), rust_srgb=(84, 50, 30), bare=True)
    # The sign's painting, at its own size: 2048 by 1024 on a board six metres long.
    os.makedirs(masters, exist_ok=True)
    encoded, _, _, height = kit.healed_wood()
    pictures = signboard.paint(encoded, height, 2 * size if size < 1024 else 2048)
    sign = {kind: kit.save_picture(values, os.path.join(masters, f'norune_gate_sign_{kind}.png'), kind == 'color')
            for kind, values in zip(('color', 'normal', 'orm'), pictures)}
    asset = gate(wood, plate, forged, sign)
    high, low, frames = kit.build(asset)
    kit.tidy(low)
    kit.unwrap(low)
    material, paths = kit.bake(asset, high, low, [wood, plate, forged], size, masters)
    kit.finish_material(material, paths)
    for obj in high:
        kit.bpy.data.objects.remove(obj)
    objects = kit.split_frames(low, frames, FRAMES)
    report, failures = kit.check(objects, BUDGET)
    print('\n'.join('QA ' + line for line in report))
    if failures:
        print('QA FAILED, nothing written:', ', '.join(failures))
        sys.exit(1)
    kit.write(objects, os.path.join(out, PLACE, NAME + '.gltf'), asset, paths)


main()
