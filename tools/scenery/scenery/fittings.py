"""Fittings shared between buildings: Norune's wall lantern, which the game hangs, one model, by a door of each of its houses."""
import math

import numpy as np


def wall_lamp(a, wall, out, along, mount, patina, glass, lit, frame='light1__N', lit_frame='light2__CFN'):
    """Norune's wall lantern, in the game's shape and fixing: a small plate bolted flat on the wall with a round boss, a rod out
    from it, and the lantern standing clear of the wall on the rod's end, held by its base. Six-sided: a foot that flares out
    below, pale glass narrow at the foot and widening upward, a low roof wider than the glass with a flat top; green-grey metal.
    `wall` is the point on the wall's face at the rod's height, `out` the way the wall faces, `along` to the right of someone
    facing it. By night its six panes are lit, on `lit_frame`: the frame the game shows then."""
    wall, out, along = np.asarray(wall, dtype=float), np.asarray(out, dtype=float), np.asarray(along, dtype=float)
    up = np.array([0.0, 0.0, 1.0])
    middle = wall + out * 3.2
    turn = math.degrees(math.atan2(out[1], out[0])) + 28.0          # its six sides' turn to the wall, as the game's stands

    def ring(radius, z):
        return [np.array([middle[0] + radius * math.cos(math.radians(turn + 60 * k)), middle[1] + radius * math.sin(math.radians(turn + 60 * k)), wall[2] + z])
                for k in range(6)]

    iron = dict(surface=mount, frame=frame, sway=0.0, relief=0.0, flat=True, corner_points=1)
    # The wall plate, broadside to the masonry (a beam's first measure lies along `side`: here its thickness, out from the wall), and
    # a bolt through each of its corners, in the detailed source alone.
    a.beam(wall - up * 0.9 + out * 0.08, wall + up * 3.0 + out * 0.08, 0.16, 2.0, side=tuple(out), corner=0.05, **iron)
    for dx in (-0.68, 0.68):
        for dz in (-0.58, 2.68):
            a.rivet(wall + out * 0.16 + along * dx + up * dz, tuple(out), 0.17, mount, dark=0.7)
    with a.near(0):
        a.beam(wall + out * 0.2, wall + out * 0.6, 1.0, 1.0, side=(0, 0, 1), corner=0.3, **dict(iron, corner_points=2))  # its boss
    a.beam(wall + out * 0.5, middle - out * 0.9, 0.5, 0.5, side=(0, 0, 1), corner=0.12, caps=(False, False), **iron)       # the rod, into the foot
    a.loft([ring(0.0, -0.6), ring(1.4, -0.6), ring(1.4, -0.35), ring(0.66, 0.4)], patina, frame, relief=0.0)                # the foot
    a.loft([ring(0.6, 0.4), ring(1.7, 4.0)], glass, frame, relief=0.0)                                                     # the glass
    a.loft([ring(1.72, 3.9), ring(2.15, 3.7), ring(2.15, 3.95), ring(0.85, 5.3), ring(0.0, 5.3)], patina, frame, relief=0.0)
    low, high = ring(0.63, 0.4), ring(1.73, 4.0)
    lean = dict(iron, surface=patina)
    for k in range(6):                                   # a thin rib up each edge of the glass, and the pane to the next, lit by night
        with a.near(0):
            a.beam(low[k], high[k], 0.14, 0.14, side=tuple(out), corner=0.03, caps=(False, False), **lean)
        n = (k + 1) % 6
        a.painted_face(lit_frame, [low[k], low[n], high[n], high[k]], [(0.2, 1), (0.8, 1), (1, 0), (0, 0)], 'lamp_lit', lit, lit=True)
