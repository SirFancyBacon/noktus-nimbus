"""Norune's cottages: a rectangular wall of the town's shared rubble (`roundhouse.wall` on a `roundhouse.Box`) under a hipped
thatch roof whose eave rises to a flat-topped gable over each upper window, a ridge of dark bound straw along its top, and a
lean-to shed of planks at its end. A house's script gives the measures, the game's."""
import math

import numpy as np

from .joinery import planks

UP = np.array([0.0, 0.0, 1.0])


def outline(low, high, cut):
    """A rectangle's corners with each corner cut off `cut` along both sides, anticlockwise from above."""
    (x0, y0), (x1, y1) = low, high
    if cut <= 0:
        return [np.array(p, dtype=float) for p in ((x1, y0), (x1, y1), (x0, y1), (x0, y0))]
    return [np.array(p, dtype=float) for p in ((x1, y0 + cut), (x1, y1 - cut), (x1 - cut, y1), (x0 + cut, y1), (x0, y1 - cut), (x0, y0 + cut), (x0 + cut, y0),
                                               (x1 - cut, y0))]


def nearest(point, corners):
    """The point of an outline nearest a point of the plan."""
    best = None
    for p, q in zip(corners, corners[1:] + corners[:1]):
        edge = q - p
        share = min(1.0, max(0.0, float((point - p) @ edge / (edge @ edge))))
        found = p + edge * share
        if best is None or np.linalg.norm(found - point) < np.linalg.norm(best - point):
            best = found
    return best


def along_outline(corners, step):
    """Points round an outline about `step` apart, its corners among them."""
    points = []
    for p, q in zip(corners, corners[1:] + corners[:1]):
        count = max(1, int(np.linalg.norm(q - p) / step))
        points.extend(p + (q - p) * k / count for k in range(count))
    return points


def hipped_thatch(a, box, thatch, dark_thatch, frame, eave, slope, ridge, gables, thick=6.9, feet=18.8, shoulder=(11.5, 1.7, 4.1), flat=(5.4, 3.7, 11.6),
                  lift=2.8, step=3.0):
    """A cottage's roof. `eave`, `slope` and `ridge` are each ((x0, y0), (x1, y1), corner cut, height): the eave's lower edge, the
    ring the roof draws in to above the wall, and the ridge's flat strip. `gables` are each (the way its side faces as a unit
    (x, y), where its middle lies along that side): there the edge climbs from `feet` either side of the middle through
    `shoulder` to a flat top `flat` (each: half its width, how far it stands out past the side, its rise), and its ridge runs
    back nearly level to the slope's ring, `lift` above it. The thatch is `thick` at its edge; its underside runs in to the wall."""
    centre = np.array([(ridge[0][0] + ridge[1][0]) / 2, (ridge[0][1] + ridge[1][1]) / 2])
    rings = {name: outline(low, high, cut) for name, (low, high, cut, _) in (('eave', eave), ('slope', slope), ('ridge', ridge))}
    rings['under'] = outline(box.low - 0.8, box.high + 0.8, 0.0)
    eave_z, slope_z, ridge_z = eave[3], slope[3], ridge[3]
    steps = ((0.0, flat[1], flat[2]), flat, shoulder, (feet, 0.0, 0.0))

    def gable(point):
        """What a gable does to the eave at a point of it: (the way it stands out, how far, its rise, how far into it from 0 to
        1, how far onto its ridge), or nothing of one."""
        for out, where in gables:
            out = np.array(out, dtype=float)
            along = np.array([-out[1], out[0]])
            if (point - centre) @ out < max((c - centre) @ out for c in rings['eave']) - 0.05:
                continue                # not on that side
            off = abs(point @ along - where)
            if off >= feet:
                continue
            for (d0, o0, r0), (d1, o1, r1) in zip(steps, steps[1:]):
                if off <= d1:
                    share = (off - d0) / (d1 - d0) if d1 > d0 else 0.0
                    return out, o0 + (o1 - o0) * share, r0 + (r1 - r0) * share, (r0 + (r1 - r0) * share) / flat[2], min(1.0, (feet - off) / (feet - (shoulder[0] + flat[0]) / 2))
        return np.zeros(2), 0.0, 0.0, 0.0, 0.0

    # Round the eave, each point of it and the point of every ring above nearest it: so a side's thatch runs straight up to the
    # ridge, a corner's to the ridge's end, and a gable's ridge straight back from the wall. The lean roof further off has only
    # the points its outline turns at: the eave's corners, where the rings above turn, and each gable's feet, shoulders and flat top.
    def order(points):
        return sorted(points, key=lambda point: math.atan2(point[1] - centre[1], point[0] - centre[0]))

    turns = list(rings['eave']) + [nearest(c, rings['eave']) for name in ('slope', 'ridge') for c in rings[name]]
    for out, where in gables:
        out = np.array(out, dtype=float)
        along = np.array([-out[1], out[0]])
        reach = max((c - centre) @ out for c in rings['eave'])
        turns.extend(centre + out * reach + along * (where + sign * off - centre @ along) for off in (feet, shoulder[0], flat[0]) for sign in (-1, 1))
    turns = order(turns)
    spots = order(turns + along_outline(rings['eave'], step))

    def skirt(level, at_):
        points = []
        for edge in at_:
            out, stand, rise, g, onto = gable(edge)
            inward = nearest(edge, rings['slope']) - edge
            inward = inward / np.linalg.norm(inward)
            x, y, z = {
                'under': lambda: (*nearest(edge, rings['under']), min(eave_z + rise + thick - 0.6 + 2.0 * g, box.top - 0.5)),
                'edge': lambda: (*(edge + out * stand), eave_z + rise),
                'brow': lambda: (*(edge + inward * 0.6 + out * stand), eave_z + rise + thick),
                'middle': lambda: (*((edge + nearest(edge, rings['slope'])) / 2 + out * stand * 0.5),
                                   (eave_z + thick + slope_z) / 2 + ((eave_z + thick + flat[2] + slope_z + lift) / 2 - (eave_z + thick + slope_z) / 2) * g),
                'slope': lambda: (*nearest(edge, rings['slope']), slope_z + lift * onto),
                'ridge': lambda: (*nearest(edge, rings['ridge']), ridge_z),
            }[level]()
            points.append(np.array([x, y, z]))
        return points

    further = a.level > 0
    lean = lambda names: [skirt(name, turns) for name in names] if further else None
    a.loft([skirt('under', spots), skirt('edge', spots)], dark_thatch, frame, relief=0.25, lean=lean(('under', 'edge')))
    names = ('edge', 'brow', 'middle', 'slope', 'ridge')
    a.loft([skirt(name, spots) for name in names], thatch, frame, relief=0.3, lean=lean(names))
    # The ridge: a roll of dark bound straw along the top, closed at its crest.
    (x0, y0), (x1, y1) = ridge[0], ridge[1]
    mid = (y0 + y1) / 2
    roll = [outline((x0 - 0.5, y0 - 0.5), (x1 + 0.5, y1 + 0.5), 0.0), outline((x0 + 0.4, y0 + 0.8), (x1 - 0.4, y1 - 0.8), 0.0),
            outline((x0 + 2.2, mid - 2.4), (x1 - 2.2, mid + 2.4), 0.0), outline((x0 + 3.6, mid - 0.5), (x1 - 3.6, mid + 0.5), 0.0)]
    heights = (ridge_z - 0.6, ridge_z + 0.9, ridge_z + 3.1, ridge_z + 3.9)
    around = order(along_outline(roll[0], 4.0))
    ring = lambda corners, z, at_: [np.array([*nearest(point, corners), z]) for point in at_]
    a.loft([ring(corners, z, around) for corners, z in zip(roll, heights)], dark_thatch, frame, relief=0.3, dark=1.3,
           lean=[ring(corners, z, order(roll[0])) for corners, z in zip(roll, heights)] if further else None)
    a.patch([tuple(np.array([*c, heights[-1]]) for c in roll[-1])], dark_thatch, frame, dark=1.3)


def shed(a, low, high, foot, back, front, wood, frame, board=3.5, eave=4.1, turned=False):
    """A lean-to of upright planks against a cottage's end: from (x0, y0) to (x1, y1) on the plan, its roof falling from `front`
    high at x1 (the cottage's side; at x0 if `turned`) to `back` at the other end, a roof of planks over it standing `eave` past
    the walls."""
    (x0, y0), (x1, y1) = low, high
    near, far, way = (x0, x1, -1.0) if turned else (x1, x0, 1.0)         # the high end, the low end, and which way x runs from the low to the high
    wall = dict(surface=wood, frame=frame, grime=foot + 6.0)
    count = max(1, round((y1 - y0) / board))
    planks(a, (far, y0, foot), (0, 1, 0), UP, back - foot, count, (y1 - y0) / count, 0.8, **wall)                      # the low end
    count = max(1, round((x1 - x0) / board))
    width = (x1 - x0) / count
    lengths = [back - foot + (front - back) * (k + 0.5) / count for k in range(count)]
    for y in (y0, y1):               # each board to the roof over it, at every level: the parts keep their numbers
        planks(a, (far, y, foot), (way, 0, 0), UP, 0.0, count, width, 0.8, lengths=lengths, **wall)
    # The roof: boards running down the fall, on a slab's thickness.
    fall = np.array([(far - near) - way * eave, 0.0, back - front - eave * (front - back) / (x1 - x0)])
    count = max(1, round((y1 - y0 + 2 * eave) / board))
    planks(a, (near, y0 - eave, front + 0.6), (0, 1, 0), fall / np.linalg.norm(fall), float(np.linalg.norm(fall)), count, (y1 - y0 + 2 * eave) / count, 1.1,
           surface=wood, frame=frame)
