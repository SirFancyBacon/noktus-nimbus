#!/usr/bin/env python3
"""Draws the controller pictures of the Options' Controller Layout screen (port/src/options/controller_layout.cpp) into
port/lang/textures/controllers/: one picture per family of pad the button symbols name (input.glyph_device), controllers.json, where
each picture's buttons are (their centres, from 0 to 1 across and down the picture) for the screen to draw its lines to, and line.png,
the white the lines are drawn with.

    python3 tools/controllers/build_controllers.py [--out port/lang/textures/controllers]

The PS3 pad and the Steam Controller are on the owner's controller template (controller_template.svg beside this script), read from its
paths, their buttons put in it. The DualSense, the Xbox pad, the Switch 2 Pro controller and the Steam Deck are drawn here from a few
points each, their proportions measured from PadCrafter's diagrams as a reference (nothing of those drawings is used, nor any maker's
mark). All in the game's parchment with a navy outline, the buttons as sockets. Only Pillow and NumPy.
"""
import argparse
import json
import os
import re
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
TEMPLATE = os.path.join(HERE, "controller_template.svg")

WIDTH, HEIGHT = 720, 540  # the template's 4:3, past three times the 208 by 156 the screen draws it at
SS = 2                    # drawn at twice that, then halved

# The template's frame: its group is moved by (-1025.6934, -608.88194) into a 188.69779 by 141.55354 view box.
ORIGIN = (1025.6934, 608.88194)
VIEW = (188.69779, 141.55354)

PARCHMENT_TOP = np.array([238, 226, 196], float)
PARCHMENT_BOTTOM = np.array([200, 174, 128], float)
SHOULDER = np.array([182, 158, 116], float)
NAVY = (22, 30, 78)
SOCKET = np.array([150, 122, 84], float)
SOCKET_RIM = (92, 72, 48)
SCREEN = (36, 40, 62)


# The units a family is drawn in: its origin and the width and height of the picture in them (the template's, or a family's own measure,
# fitted to the picture by Frame.fit). Set by each family as it draws.
class Frame:
    def __init__(self, ox, oy, vw, vh):
        self.ox, self.oy, self.vw, self.vh = ox, oy, vw, vh

    @staticmethod
    def fit(x0, y0, x1, y1, fill=0.94):
        """The frame that fits a family's box, from x0, y0 to x1, y1 in its own units, into the picture, centred, by one scale."""
        vw = max((x1 - x0) / fill, (y1 - y0) / fill * WIDTH / HEIGHT)
        vh = vw * HEIGHT / WIDTH
        return Frame((x0 + x1) / 2 - vw / 2, (y0 + y1) / 2 - vh / 2, vw, vh)


TEMPLATE_FRAME = Frame(ORIGIN[0], ORIGIN[1], VIEW[0], VIEW[1])
FRAME = TEMPLATE_FRAME


def at(x, y):
    """A point in the family's units to the drawing's pixels."""
    return (x - FRAME.ox) / FRAME.vw * WIDTH * SS, (y - FRAME.oy) / FRAME.vh * HEIGHT * SS


def norm(x, y):
    """A point in the family's units from 0 to 1 across and down the picture."""
    return (x - FRAME.ox) / FRAME.vw, (y - FRAME.oy) / FRAME.vh


def smooth(points, steps=12):
    """A closed outline through points, as a Catmull-Rom curve."""
    out, n = [], len(points)
    for i in range(n):
        p0, p1, p2, p3 = (np.array(points[(i + k) % n], float) for k in (-1, 0, 1, 2))
        for t in np.linspace(0, 1, steps, endpoint=False):
            q = 0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3)
            out.append((float(q[0]), float(q[1])))
    return out


def mirrored(half, centre):
    """A whole outline from its right half (from the top middle round to the bottom middle), mirrored about x = centre."""
    left = [(2 * centre - x, y) for x, y in reversed(half[1:-1])]
    return half + left


def path_points(d):
    """An SVG path's outline (M, C, L, H, V and Z, absolute or relative) as points, its curves flattened."""
    tokens = re.findall(r"[MmCcLlHhVvZz]|-?\d*\.?\d+(?:e-?\d+)?", d)
    points, cur, start, cmd, i = [], (0.0, 0.0), (0.0, 0.0), None, 0

    def number():
        nonlocal i
        value = float(tokens[i])
        i += 1
        return value

    while i < len(tokens):
        if re.fullmatch(r"[A-Za-z]", tokens[i]):
            cmd = tokens[i]
            i += 1
            if cmd in "Zz":
                cur = start
                continue
        rel = cmd.islower()
        c = cmd.upper()
        if c == "M":
            x, y = number(), number()
            cur = (cur[0] + x, cur[1] + y) if rel and points else (x, y)
            start = cur
            points.append(cur)
            cmd = "l" if rel else "L"
        elif c == "L":
            x, y = number(), number()
            cur = (cur[0] + x, cur[1] + y) if rel else (x, y)
            points.append(cur)
        elif c == "H":
            x = number()
            cur = (cur[0] + x, cur[1]) if rel else (x, cur[1])
            points.append(cur)
        elif c == "V":
            y = number()
            cur = (cur[0], cur[1] + y) if rel else (cur[0], y)
            points.append(cur)
        elif c == "C":
            p = [number() for _ in range(6)]
            if rel:
                p = [p[0] + cur[0], p[1] + cur[1], p[2] + cur[0], p[3] + cur[1], p[4] + cur[0], p[5] + cur[1]]
            p0 = np.array(cur)
            p1, p2, p3 = np.array(p[0:2]), np.array(p[2:4]), np.array(p[4:6])
            for t in np.linspace(0, 1, 24)[1:]:
                q = (1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t * t * p2 + t ** 3 * p3
                points.append((float(q[0]), float(q[1])))
            cur = (p[4], p[5])
    return points


def template_paths():
    ns = {"svg": "http://www.w3.org/2000/svg"}
    root = ET.parse(TEMPLATE).getroot()
    return {p.get("id"): p.get("d") for p in root.iter("{http://www.w3.org/2000/svg}path")}


def blank():
    return Image.new("L", (WIDTH * SS, HEIGHT * SS), 0)


def polygon(points):
    mask = blank()
    ImageDraw.Draw(mask).polygon([at(x, y) for x, y in points], fill=255)
    return mask


def circle(draw, x, y, r, fill=255):
    """A circle of radius r about (x, y), in the family's units."""
    cx, cy = at(x, y)
    rx, ry = r / FRAME.vw * WIDTH * SS, r / FRAME.vh * HEIGHT * SS
    draw.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=fill)


def box(draw, x0, y0, x1, y1, r, fill=255):
    a, b = at(x0, y0)
    c, d = at(x1, y1)
    draw.rounded_rectangle([a, b, c, d], radius=r / FRAME.vh * HEIGHT * SS, fill=fill)


def shade(mask, top, bottom, bevel=1.0):
    """The part's fill: a gradient from top to bottom of the picture, lit from the top left along its edge."""
    m = np.asarray(mask, float) / 255.0
    rows = np.linspace(0.0, 1.0, m.shape[0])[:, None, None]
    colour = top[None, None, :] * (1 - rows) + bottom[None, None, :] * rows
    soft = np.asarray(mask.filter(ImageFilter.GaussianBlur(10 * SS)), float) / 255.0
    lit = np.roll(np.roll(soft, 6 * SS, 0), 6 * SS, 1) - np.roll(np.roll(soft, -6 * SS, 0), -6 * SS, 1)
    colour = colour - bevel * 38.0 * lit[..., None]
    rgba = np.zeros(m.shape + (4,), float)
    rgba[..., :3] = np.clip(colour, 0, 255)
    rgba[..., 3] = m * 255
    return Image.fromarray(rgba.astype(np.uint8), "RGBA")


def outline(mask, width):
    grown = mask.filter(ImageFilter.MaxFilter(width * 2 * SS + 1))
    ring = ImageChops.subtract(grown, mask)
    layer = Image.new("RGBA", mask.size, NAVY + (0,))
    layer.putalpha(ring)
    return layer


def compose(parts):
    """Back to front: each (mask, top colour, bottom colour), outlined in navy; a soft shadow under the whole."""
    out = Image.new("RGBA", (WIDTH * SS, HEIGHT * SS), (0, 0, 0, 0))
    union = blank()
    for mask, _, _ in parts:
        union = ImageChops.lighter(union, mask)
    shadow = union.filter(ImageFilter.MaxFilter(5 * SS + 1)).filter(ImageFilter.GaussianBlur(9 * SS))
    shadow = ImageChops.offset(shadow, 5 * SS, 9 * SS)
    shadow_layer = Image.new("RGBA", out.size, (10, 8, 20, 0))
    shadow_layer.putalpha(shadow.point(lambda v: int(v * 0.55)))
    out = Image.alpha_composite(out, shadow_layer)
    for mask, top, bottom in parts:
        out = Image.alpha_composite(out, outline(mask, 3))
        out = Image.alpha_composite(out, shade(mask, top, bottom))
    return out


def sockets(draw_list):
    """The sockets the buttons are: a darker hollow with a rim. Each a (kind, args) in the template's units."""
    mask = blank()
    d = ImageDraw.Draw(mask)
    for kind, args in draw_list:
        if kind == "circle":
            circle(d, *args)
        elif kind == "box":
            box(d, *args)
        elif kind == "cross":
            x, y, r, t = args
            box(d, x - r, y - t, x + r, y + t, t * 0.6)
            box(d, x - t, y - r, x + t, y + r, t * 0.6)
    fill = shade(mask, SOCKET, SOCKET * 0.86, bevel=-0.7)
    rim = np.asarray(outline(mask, 2)).copy()
    rim[..., :3] = SOCKET_RIM
    return Image.alpha_composite(Image.fromarray(rim, "RGBA"), fill)


# The template's buttons, in its units: the d-pad and face buttons high, the sticks low, select and start between.
DPAD = (1072.31, 672.13)
FACE = (1166.62, 672.84)
FACE_STEP = (10.94, 10.69)
LSTICK, RSTICK = (1098.07, 693.21), (1142.10, 693.21)
SELECT, START = (1107.75, 669.00), (1132.65, 669.00)
L1, R1, L2, R2 = (1076.0, 645.5), (1163.9, 645.5), (1079.4, 622.0), (1160.0, 622.0)


def face_buttons(centre, step=FACE_STEP):
    x, y = centre
    return {"triangle": (x, y - step[1]), "circle": (x + step[0], y), "cross": (x, y + step[1]), "square": (x - step[0], y)}


def dpad_points(centre, reach=6.5):
    x, y = centre
    return {"dpad": centre, "up": (x, y - reach), "down": (x, y + reach), "left": (x - reach, y), "right": (x + reach, y)}


def pad(left_stick_high=False, touchpad=False, trackpads=False):
    """A pad on the template's outline, its buttons where the family has them."""
    global FRAME
    FRAME = TEMPLATE_FRAME
    paths = template_paths()
    body = polygon(path_points(paths["path21"]))
    triggers = ImageChops.lighter(polygon(path_points(paths["path30"])), polygon(path_points(paths["path190"])))
    bumpers = ImageChops.lighter(polygon(path_points(paths["path28"])), polygon(path_points(paths["path191"])))
    dpad, lstick, rstick, face = DPAD, LSTICK, RSTICK, FACE
    select, start = SELECT, START
    if left_stick_high:
        dpad, lstick = (LSTICK[0], LSTICK[1] - 1.5), (DPAD[0] + 1.0, DPAD[1])
    shapes = []
    if trackpads:
        shapes += [("circle", (*DPAD, 12.5)), ("circle", (*FACE, 12.5)), ("circle", (*LSTICK, 7.5))]
        face = RSTICK
        step = (7.4, 7.2)
        shapes += [("circle", (*p, 3.6)) for p in face_buttons(face, step).values()]
        buttons = {**dpad_points(DPAD, 8.0), **face_buttons(face, step), "lstick": LSTICK, "rstick": FACE}
    else:
        shapes += [("cross", (*dpad, 8.6, 2.8)), ("circle", (*lstick, 8.6)), ("circle", (*rstick, 8.6))]
        shapes += [("circle", (*p, 5.0)) for p in face_buttons(face).values()]
        buttons = {**dpad_points(dpad), **face_buttons(face), "lstick": lstick, "rstick": rstick}
    if touchpad:
        shapes.append(("box", (1108.5, 646.5, 1131.5, 663.5, 2.5)))
        select, start = (1101.5, 654.0), (1138.5, 654.0)
    shapes += [("circle", (*select, 3.4)), ("circle", (*start, 3.4))]
    buttons.update({"select": select, "start": start, "l1": L1, "r1": R1, "l2": L2, "r2": R2})
    buttons["l3"], buttons["r3"] = buttons["lstick"], buttons["rstick"]
    parts = [(triggers, SHOULDER, SHOULDER * 0.88), (bumpers, SHOULDER * 1.08, SHOULDER), (body, PARCHMENT_TOP, PARCHMENT_BOTTOM)]
    return parts, shapes, buttons, None


def steamdeck():
    """The Steam Deck: a wide body with the screen between its two halves, drawn from plain shapes in the template's units."""
    body = blank()
    d = ImageDraw.Draw(body)
    box(d, 1028.5, 640.0, 1211.0, 742.0, 26.0)
    shoulders = blank()
    s = ImageDraw.Draw(shoulders)
    box(s, 1032.0, 628.0, 1062.0, 644.0, 6.0)
    box(s, 1177.5, 628.0, 1207.5, 644.0, 6.0)
    dpad, lstick, rstick, face = (1046.0, 664.0), (1058.0, 693.0), (1181.5, 693.0), (1193.5, 664.0)
    step = (7.6, 7.4)
    shapes = [("cross", (*dpad, 7.4, 2.4)), ("circle", (*lstick, 8.0)), ("circle", (*rstick, 8.0))]
    shapes += [("circle", (*p, 4.0)) for p in face_buttons(face, step).values()]
    shapes += [("box", (1043.0, 708.0, 1068.0, 731.0, 3.0)), ("box", (1171.5, 708.0, 1196.5, 731.0, 3.0))]
    select, start = (1066.0, 652.0), (1173.5, 652.0)
    shapes += [("circle", (*select, 3.0)), ("circle", (*start, 3.0))]
    buttons = {**dpad_points(dpad, 5.5), **face_buttons(face, step), "lstick": lstick, "rstick": rstick, "l3": lstick, "r3": rstick,
               "select": select, "start": start, "l1": (1047.0, 636.0), "r1": (1192.5, 636.0), "l2": (1047.0, 630.0),
               "r2": (1192.5, 630.0)}
    parts = [(shoulders, SHOULDER * 1.08, SHOULDER), (body, PARCHMENT_TOP, PARCHMENT_BOTTOM)]
    return parts, shapes, buttons, (1076.0, 646.0, 1163.5, 736.0)


# The DualSense, the Xbox pad, the Switch 2 Pro controller and the Steam Deck, each drawn here in a measure of its own (a front view 600
# across), its outline a few points of its right half mirrored and smoothed, its buttons where the pad has them. Their proportions and
# buttons' places were measured from PadCrafter's diagrams (padcrafter.com) as a reference; nothing of those drawings is used, and no
# maker's mark is drawn.
def drawn(half, bumpers, triggers, shapes, buttons, fit, extra=(), screen=None):
    global FRAME
    FRAME = Frame.fit(*fit)
    body = polygon(smooth(mirrored(half, 300.0)))
    back, front = blank(), blank()
    rb, rf = ImageDraw.Draw(back), ImageDraw.Draw(front)
    for (x0, y0, x1, y1, r) in triggers:
        box(rb, x0, y0, x1, y1, r)
        box(rb, 600 - x1, y0, 600 - x0, y1, r)
    for (x0, y0, x1, y1, r) in bumpers:
        box(rf, x0, y0, x1, y1, r)
        box(rf, 600 - x1, y0, 600 - x0, y1, r)
    if extra:
        b = ImageDraw.Draw(body)
        for (x0, y0, x1, y1, r) in extra:
            box(b, x0, y0, x1, y1, r)
    parts = [(back, SHOULDER, SHOULDER * 0.88), (front, SHOULDER * 1.08, SHOULDER), (body, PARCHMENT_TOP, PARCHMENT_BOTTOM)]
    buttons = dict(buttons)
    buttons["l3"], buttons["r3"] = buttons["lstick"], buttons["rstick"]
    return parts, shapes, buttons, screen


def dualsense():
    half = [(300, 190), (400, 188), (470, 192), (515, 200), (540, 218), (558, 250), (570, 300), (582, 370), (592, 440), (594, 500),
            (585, 535), (562, 553), (538, 552), (516, 535), (492, 488), (462, 440), (430, 423), (380, 422), (300, 424)]
    dpad, face, sticks = (125, 293), (475, 293), ((208, 370), (392, 370))
    shapes = [("box", (195, 194, 405, 305, 12)), ("cross", (*dpad, 46, 15)), ("circle", (*sticks[0], 36)), ("circle", (*sticks[1], 36)),
              ("box", (160, 220, 172, 245, 5)), ("box", (428, 220, 440, 245, 5))]
    shapes += [("circle", (*p, 20)) for p in face_buttons(face, (43, 43)).values()]
    buttons = {**dpad_points(dpad, 30), **face_buttons(face, (43, 43)), "lstick": sticks[0], "rstick": sticks[1],
               "select": (166, 232), "start": (434, 232), "l1": (117, 191), "r1": (483, 191), "l2": (117, 171), "r2": (483, 171)}
    return drawn(half, [(448, 180, 518, 202, 8)], [(455, 160, 512, 188, 10)], shapes, buttons, (6, 160, 594, 555))


def xbox():
    half = [(300, 142), (360, 140), (400, 134), (430, 140), (455, 158), (472, 190), (482, 240), (490, 300), (488, 345), (470, 375),
            (445, 380), (420, 365), (395, 330), (370, 312), (330, 308), (300, 309)]
    lstick, dpad, rstick, face = (205, 197), (250, 258), (345, 258), (392, 197)
    shapes = [("circle", (*lstick, 24)), ("cross", (*dpad, 28, 9)), ("circle", (*rstick, 24)), ("circle", (270, 198, 7)),
              ("circle", (325, 198, 7)), ("circle", (300, 160, 11)), ("box", (292, 214, 304, 222, 3))]
    shapes += [("circle", (*p, 11.5)) for p in face_buttons(face, (26, 25)).values()]
    buttons = {**dpad_points(dpad, 22), **face_buttons(face, (26, 25)), "lstick": lstick, "rstick": rstick, "select": (270, 198),
               "start": (325, 198), "l1": (205, 136), "r1": (395, 136), "l2": (205, 117), "r2": (395, 117)}
    return drawn(half, [(365, 126, 425, 146, 9)], [(372, 106, 420, 132, 10)], shapes, buttons, (110, 106, 490, 380))


def switch_pro():
    half = [(300, 128), (380, 126), (420, 124), (445, 132), (468, 158), (480, 210), (488, 280), (486, 330), (470, 362), (445, 368),
            (420, 350), (398, 315), (365, 298), (300, 296)]
    lstick, dpad, rstick, face = (200, 193), (248, 243), (340, 243), (392, 193)
    shapes = [("circle", (*lstick, 24)), ("cross", (*dpad, 26, 8.5)), ("circle", (*rstick, 24)), ("circle", (256, 165, 6.5)),
              ("circle", (343, 165, 7)), ("box", (272, 187, 284, 199, 3)), ("circle", (322, 193, 7)), ("box", (294, 262, 306, 274, 3))]
    shapes += [("circle", (*p, 11.5)) for p in face_buttons(face, (27, 26)).values()]
    buttons = {**dpad_points(dpad, 20), **face_buttons(face, (27, 26)), "lstick": lstick, "rstick": rstick, "select": (256, 165),
               "start": (343, 165), "l1": (200, 126), "r1": (400, 126), "l2": (200, 107), "r2": (400, 107)}
    return drawn(half, [(360, 116, 440, 136, 10)], [(370, 96, 430, 122, 10)], shapes, buttons, (112, 96, 488, 368))


def steam_deck():
    half = [(300, 150), (520, 150), (548, 156), (562, 175), (566, 300), (560, 345), (540, 368), (510, 374), (300, 374)]
    face = (538, 190)
    shapes = [("cross", (66, 190, 20, 7)), ("circle", (125, 198, 22)), ("circle", (500, 198, 22)), ("box", (85, 232, 145, 290, 8)),
              ("box", (455, 232, 515, 290, 8)), ("box", (115, 303, 145, 315, 6)), ("box", (478, 303, 508, 315, 6)),
              ("box", (89, 166, 101, 174, 3)), ("box", (519, 166, 531, 174, 3))]
    shapes += [("circle", (*p, 7)) for p in face_buttons(face, (13, 14)).values()]
    buttons = {**dpad_points((66, 190), 14), **face_buttons(face, (13, 14)), "lstick": (125, 198), "rstick": (500, 198),
               "select": (95, 170), "start": (525, 170), "l1": (70, 151), "r1": (530, 151), "l2": (70, 139), "r2": (530, 139)}
    return drawn(half, [(500, 144, 560, 158, 6)], [(505, 130, 555, 148, 6)], shapes, buttons, (34, 130, 566, 374),
                 screen=(150, 166, 450, 362))


FAMILIES = {
    "playstation": dualsense,
    "ps3": lambda: pad(),
    "xbox": xbox,
    "switch": switch_pro,
    "steamdeck": steam_deck,
    "steamcontroller": lambda: pad(trackpads=True),
}
# Which picture each button symbols' style (input.glyph_device, the glyph atlases' names) shows.
STYLES = {"ps3": "ps3", "ps4": "playstation", "ps5": "playstation", "ps5color": "playstation", "xbox": "xbox", "switch": "switch",
          "steamdeck": "steamdeck", "steamcontroller": "steamcontroller"}


def draw(family):
    parts, shapes, buttons, screen = FAMILIES[family]()
    picture = compose(parts)
    if screen is not None:
        a, b = at(screen[0], screen[1])
        c, e = at(screen[2], screen[3])
        ImageDraw.Draw(picture).rounded_rectangle([a, b, c, e], radius=8 / FRAME.vh * HEIGHT * SS, fill=SCREEN + (255,),
                                                  outline=NAVY + (255,), width=3 * SS)
    picture = Image.alpha_composite(picture, sockets(shapes))
    return picture.resize((WIDTH, HEIGHT), Image.LANCZOS), {k: norm(*v) for k, v in buttons.items()}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=os.path.join(HERE, "..", "..", "port", "lang", "textures", "controllers"))
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    index = {"schema_version": 1, "kind": "controllers", "styles": STYLES, "line": "line.png", "families": {}}
    for family in FAMILIES:
        picture, buttons = draw(family)
        picture.save(os.path.join(args.out, f"{family}.png"), optimize=True)
        index["families"][family] = {"picture": f"{family}.png",
                                     "buttons": {k: [round(x, 4), round(y, 4)] for k, (x, y) in sorted(buttons.items())}}
        print(family)
    Image.new("RGBA", (4, 4), (255, 255, 255, 255)).save(os.path.join(args.out, "line.png"))
    with open(os.path.join(args.out, "controllers.json"), "w", encoding="utf-8") as out:
        json.dump(index, out, indent=1)
        out.write("\n")


if __name__ == "__main__":
    main()
