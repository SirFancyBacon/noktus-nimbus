#!/usr/bin/env python3
"""Writes the Improved Weapon UI pack's tablet scenes (port/datapacks/improved_weapon_ui/gameplay/ui/scenes), in the weapon card's own
units: the card stand-in, made from the game's own card (port/gameplay/ui/scenes/game.weapon_card.json), and the tablet's parts. Run it
again after changing the layout here; the scenes are its output. docs/UI_FRAMEWORK.md, "Packs standing in for the game's screens"."""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "port", "datapacks", "improved_weapon_ui", "gameplay", "ui", "scenes")
PACK = "improved_weapon_ui"
DIGITS = [212, 500, 12, 13]
RAISED = [438.28125, 0, 0]


def scene(name, root, text=None, replaces=None):
    doc = {"schema_version": 2, "kind": "ui_scene", "id": f"{PACK}:{name}"}
    if replaces:
        doc["replaces"] = replaces
    if text:
        doc["text"] = text
    doc["root"] = root
    return doc


def well(name, x, y, w, h=9, look="dark"):
    return {"type": "panel", "name": name, "position": [x, y], "size": [w, h],
            "looks": {"styles": {"panel": {"carved": look}}}, "bind": {"alpha": "alpha"}}


def picture(name, region, x, y, w=None, h=None, **extra):
    node = {"type": "texture_rect", "name": name, "region": region, "expand": True, "position": [x, y],
            "size": [w or region[2], h or region[3]], "bind": {"picture": "sheet", "alpha": "alpha"}}
    node["bind"].update(extra.pop("bind", {}))
    node.update(extra)
    return node


SHADOW = [0, 0, 0, 150]


def cast(node):
    """A black copy of a picture or number, faded with the board through its holder (depth), for its shadow."""
    copy = json.loads(json.dumps(node))
    copy.pop("call", None)
    copy["modulate"] = SHADOW
    bind = copy.get("bind", {})
    for gone in ("alpha", "visible"):
        bind.pop(gone, None)
    for child in copy.get("children", []):
        child.update(cast(child))
        child.pop("modulate", None)  # Black once: a holder's modulate reaches what it holds.
    return copy


def depth(*nodes):
    """The numbers' depth, as the labels': their shadow a unit down and right, under them."""
    return {"type": "control", "name": "depth", "position": [1, 1], "bind": {"alpha": "alpha"}, "children": [cast(n) for n in nodes]}


def numbers(row, x, y):
    """The row's value, its last digit ending at x, over its shadow; red where a build-up raises it, as retail's."""
    face = {"type": "sprite_number", "name": "number", "digits": DIGITS, "overlap": 2, "position": [x, y],
            "bind": {"picture": "sheet", "number": f"{row}.value", "alpha": "alpha", "visible": f"{row}.kept"}}
    return [
        depth(face),
        {"type": "sprite_number", "name": "number", "digits": DIGITS, "overlap": 2, "position": [x, y],
         "bind": {"picture": "sheet", "number": f"{row}.value", "alpha": "alpha", "visible": f"{row}.kept"}},
        {"type": "sprite_number", "name": "number_raised", "digits": DIGITS, "overlap": 2, "call": "menu_coloured",
         "modulate": RAISED, "position": [x, y],
         "bind": {"picture": "sheet", "number": f"{row}.value", "alpha": "alpha", "visible": f"{row}.raised"}},
    ]


def bar(row, shade, x, y, w, share=None):
    """A gauge cut into the stone: the framework's progress bar, its groove carved and its fill shaded and set in it, filled as far as the
    row's share. The same few lines put one on any panel."""
    return [
        {"type": "progress_bar", "name": "bar", "position": [x - 1, y - 2], "size": [w + 2, 11], "max": 1,
         "looks": {"styles": {"background": {"carved": "groove", "margins": [1, 2, 1, 1]}, "fill": {"shade": shade}}},
         "bind": {"value": share or f"{row}.share", "alpha": "alpha"}},
    ]


def attachment(row, x, y, size):
    """The attachment that raises the row (Fire, Dinoslayer...), its icon as the attachment board draws it, over its soft shadow."""
    return {"type": "control", "name": "attachment", "position": [0, 0], "bind": {"visible": f"{row}.has_icon"}, "children": [
        {"type": "texture_rect", "name": "shadow", "call": "plain", "modulate": [0, 0, 0], "expand": True, "position": [x + 1, y + 1],
         "size": [size, size], "bind": {"picture": f"{row}.icon.picture", "region": f"{row}.icon.cell", "alpha": f"{row}.icon.shadow_alpha"}},
        {"type": "texture_rect", "name": "icon", "expand": True, "position": [x, y], "size": [size, size],
         "bind": {"picture": f"{row}.icon.picture", "region": f"{row}.icon.cell", "alpha": f"{row}.icon.alpha"}}]}


def limit(row, x, y):
    return picture("limit", [248, 344, 30, 10], x, y, bind={"visible": f"{row}.full"})


def cursor(index, x, y, w, h):
    return {"type": "control", "name": str(index), "position": [0, 0], "children": [
        {"type": "control", "name": "cursor", "position": [x, y], "size": [w, h]}]}


def cursors(name, places):
    return {"type": "control", "name": name, "position": [0, 0], "children": [cursor(i, *p) for i, p in enumerate(places)]}


# Columns: the left's labels at -50, bars -2..74; the right's labels at 87, bars 138..214.
# The stone's edges and its bevel's width; what's on it keeps GAP inside the bevel, so it stays clear of the shading (owner, 2026-12-29),
# and everything is placed from these: L and R, the content's left and right.
STONE_LEFT, STONE_TOP, STONE_RIGHT, STONE_BOTTOM = -69, 163, 236, 458
BEVEL, GAP = 10, 5
L, R = STONE_LEFT + BEVEL + GAP, STONE_RIGHT - BEVEL - GAP
NUM_GAP = 6  # From a number's last digit to its bar.
MID = 85     # The right column's labels.
BAR_W = 65
LEFT_NUM_END = 5
LEFT_BAR = LEFT_NUM_END + NUM_GAP
RIGHT_BAR = R - 6 - BAR_W
RIGHT_NUM_END = RIGHT_BAR - NUM_GAP

# --- Status: WHp and Abs over At, Ed, Sp, Mp in two columns.
STATS = [  # name, label region, label place, bar x, bar y, numbers' right end, shade
    ("attack", "at", (L, 289), LEFT_BAR, 294, LEFT_NUM_END, [[29, 247, 161], [97, 186, 157], [10, 123, 10], [16, 68, 47]]),
    ("endurance", "ed", (MID, 289), RIGHT_BAR, 294, RIGHT_NUM_END, [[254, 196, 0], [153, 169, 99], [85, 98, 0], [34, 60, 22]]),
    ("speed", "sp", (L, 306), LEFT_BAR, 311, LEFT_NUM_END, [[33, 191, 253], [64, 186, 180], [11, 95, 110], [5, 68, 56]]),
    ("magic", "mp", (MID, 306), RIGHT_BAR, 311, RIGHT_NUM_END, [[221, 150, 253], [145, 149, 177], [70, 75, 110], [31, 50, 55]]),
]


OUTLINE = [6, 54, 56]
LABELS = {  # its text's name: its colour at the foot (the status font shades up to white), as retail's lettering
    "whp": [230, 165, 95], "abs": [110, 150, 245], "at": [110, 240, 170], "ed": [245, 200, 50], "sp": [125, 215, 210], "mp": [230, 160, 210],
}


def label(text, x, y):
    """A row's name in retail's lettering: the status font shading from white down to its colour, a thin dark outline, its shadow."""
    return {"type": "label", "name": "label", "text": text, "align": "left", "grow": {"h": "end"}, "position": [x, y - 5],
            "bind": {"alpha": "alpha"},
            "looks": {"fonts": {"font": "status"}, "font_sizes": {"font_size": LABEL_SIZE},
                      "colors": {"font_color": LABELS[text], "font_outline_color": OUTLINE}, "constants": {"outline_size": 1.5}}}


LABEL_SIZE = 0.9


def gauge(name, label_text, label_at, bar_x, shade, most_end, most, gained, before, share):
    """WHp or Abs: its label, gained/most right-aligned at most_end above the bar's start, the bar."""
    return {"type": "control", "name": name, "position": [0, 0], "children": [
        label(label_text, *label_at),
        *bar(name, shade, bar_x, 279, BAR_W, share),
        numbers_of(most_end, most, gained, before)]}


def numbers_of(most_end, most, gained, before):
    """gained/most, most's last digit ending at most_end, over their shadow."""
    faces = [
        {"type": "sprite_number", "name": "most", "digits": DIGITS, "overlap": 1, "position": [0, 0],
         "bind": {"picture": "sheet", "number": most, "alpha": "alpha"}},
        {"type": "control", "name": "before", "position": [0, 0], "bind": {"position": before}, "children": [
            picture("stroke", [332, 500, 12, 12], -11, 0, 12, 11),
            {"type": "sprite_number", "name": "gained", "digits": DIGITS, "overlap": 1, "position": [-11, 0],
             "bind": {"picture": "sheet", "number": gained, "alpha": "alpha"}}]},
    ]
    return {"type": "control", "name": "numbers", "position": [most_end, 263], "children": [depth(*faces), *faces]}


status_children = [
    gauge("durability", "whp", (L, 265), LEFT_BAR, [[255, 128, 0], [255, 32, 0], [128, 64, 0], [128, 16, 0]], LEFT_BAR + BAR_W,
          "durability.most", "durability.left", "durability.before", "durability.share"),
    gauge("experience", "abs", (MID, 265), RIGHT_BAR, [[60, 142, 242], [134, 181, 247], [30, 71, 121], [67, 90, 124]], RIGHT_BAR + BAR_W,
          "experience.most", "experience.gained", "experience.before", "experience.share"),
]
for name, region, label_at, bx, by, num_end, shade in STATS:
    status_children.append({"type": "control", "name": name, "position": [0, 0], "children": [
        label(region, *label_at),
        *bar(name, shade, bx, by, BAR_W),
        *numbers(name, num_end, by - 2),
        limit(name, bx + BAR_W - 31, by - 1)]})
status_children += [
    cursors("gauge_cursors", [(L - 2, 262, MID - L, 24), (MID - 2, 262, R - MID + 4, 24)]),
    cursors("value_cursors", [(L - 2, 285, MID - L, 18), (MID - 2, 285, R - MID + 4, 18), (L - 2, 302, MID - L, 18), (MID - 2, 302, R - MID + 4, 18)]),
]
status = scene("tablet_status", {"type": "control", "name": "weapon_page_status", "position": [0, 0], "children": status_children},
               text={name: {"key": f"ui.{PACK}.weapon_board.{name}", "text": english} for name, english in
                     [("whp", "WHp."), ("abs", "Abs."), ("at", "At"), ("ed", "Ed"), ("sp", "Sp"), ("mp", "Mp")]})

# --- Elements: a socket each for retail's gem, the value, a short etched bar, ACTIVE on the weapon's own.
ROW0, STEP = 348, 18
ELEM_NUM_END = L + 45
ELEM_BAR = ELEM_NUM_END + NUM_GAP
ELEM_END = 34
MON_LEFT, MON_COLUMN = 44, 89  # The first column's icon, and how far the second's stands from it.
ELEMENTS = [
    ("fire", [[237, 0, 0], [152, 111, 100], [101, 0, 0], [55, 44, 36]]),
    ("ice", [[31, 46, 241], [84, 148, 201], [13, 27, 125], [26, 66, 88]]),
    ("thunder", [[238, 190, 0], [179, 215, 98], [101, 110, 0], [66, 105, 35]]),
    ("wind", [[15, 149, 0], [77, 215, 101], [6, 87, 0], [23, 105, 36]]),
    ("holy", [[238, 21, 241], [171, 145, 185], [101, 12, 125], [62, 64, 80]]),
]
element_children = []
for i, (name, shade) in enumerate(ELEMENTS):
    y = ROW0 + i * STEP
    element_children.append({"type": "control", "name": name, "position": [0, 0], "children": [
        well("socket", L + 3, y - 1, 19, 19, "round"),
        attachment(name, L + 4, y, 17),
        *numbers(name, ELEM_NUM_END, y + 1),
        *bar(name, shade, ELEM_BAR, y + 4, ELEM_END - ELEM_BAR),
        limit(name, ELEM_BAR + 6, y + 3),
        picture("active", [212, 400, 66, 22], ELEM_BAR + 5, y + 2, 33, 11, bind={"visible": f"{name}.active", "alpha": "mark_alpha"})]})
element_children += [
    cursors("cursors", [(L - 2, ROW0 - 3 + i * STEP, 86, 20) for i in range(5)]),
    cursors("choice_cursors", [(L - 4, ROW0 - 3 + i * STEP, 86, 20) for i in range(5)]),
]
element = scene("tablet_element", {"type": "control", "name": "weapon_page_element", "position": [0, 0], "children": element_children})

# --- VS monster: two columns of five, each icon in its socket.
MONSTERS = [
    ("dinosaur", [[56, 195, 11], [89, 196, 109], [21, 102, 0], [27, 85, 42]]),
    ("undead", [[119, 86, 229], [111, 148, 161], [44, 43, 110], [34, 61, 62]]),
    ("marine", [[82, 194, 237], [98, 195, 167], [31, 102, 113], [30, 85, 64]]),
    ("rock", [[176, 125, 12], [130, 151, 106], [65, 65, 2], [41, 62, 36]]),
    ("plant", [[140, 238, 8], [118, 168, 105], [52, 133, 0], [37, 71, 36]]),
    ("beast", [[204, 128, 7], [140, 162, 99], [76, 66, 0], [45, 67, 33]]),
    ("sky", [[36, 212, 243], [82, 156, 179], [13, 118, 115], [24, 64, 69]]),
    ("metal", [[192, 188, 188], [135, 195, 161], [71, 98, 89], [43, 85, 26]]),
    ("mimic", [[204, 177, 4], [140, 195, 84], [76, 92, 0], [44, 85, 26]]),
    ("mage", [[212, 56, 204], [142, 134, 162], [79, 26, 97], [45, 54, 62]]),
]
monster_children = []
for i, (name, shade) in enumerate(MONSTERS):
    column, row = divmod(i, 5)
    y = ROW0 + row * STEP
    icon_x = MON_LEFT + MON_COLUMN * column
    num_end = icon_x + 41
    bar_x = num_end + NUM_GAP
    # The first column's bar ends short of the second's socket; the second's, short of the content's edge.
    bar_end = MON_LEFT + MON_COLUMN - 4 if column == 0 else R - 3
    monster_children.append({"type": "control", "name": name, "position": [0, 0], "children": [
        well("socket", icon_x - 1, y - 1, 19, 19, "shallow"),
        attachment(name, icon_x, y, 17),
        *numbers(name, num_end, y + 1),
        *bar(name, shade, bar_x, y + 4, bar_end - bar_x),
        limit(name, bar_x + 5, y + 3)]})
monster_children += [
    cursors("left_cursors", [(MON_LEFT - 2, ROW0 - 3 + i * STEP, MON_COLUMN - 2, 20) for i in range(5)]),
    cursors("right_cursors", [(MON_LEFT + MON_COLUMN - 2, ROW0 - 3 + i * STEP, R + 2 - MON_LEFT - MON_COLUMN, 20) for i in range(5)]),
]
monster = scene("tablet_monster", {"type": "control", "name": "weapon_page_monster", "position": [0, 0], "children": monster_children})


FADE = "status.alpha"  # The board's own fade, as its pages publish it.


def header(name, text, x, w):
    return {"type": "panel", "name": name, "position": [x, 324], "size": [w, 18], "bind": {"alpha": FADE},
            "looks": {"styles": {"panel": {"carved": "raised"}}}, "children": [
                # The game font stands its capitals' middle 10.25 below a line's top, whatever its size; set there, the capitals with their
                # shadow looked low, and the owner had it split with the first board's -5 (2026-12-29).
                {"type": "label", "name": "title", "text": text, "align": "center", "grow": {"h": "both"}, "position": [w / 2, -3.1],
                 "looks": {"font_sizes": {"font_size": 0.62}}}]}




def area(index, x, y, w, h):
    return {"type": "control", "name": str(index), "position": [0, 0], "children": [
        {"type": "control", "name": "area", "position": [x, y], "size": [w, h]}]}


# --- The tablet: one stone holding the sockets' well, a rule, and all three pages.
tablet = scene("tablet", {"type": "control", "name": "weapon_board", "position": [0, 0], "children": [
    {"type": "panel", "name": "stone", "position": [STONE_LEFT, STONE_TOP], "size": [STONE_RIGHT - STONE_LEFT, STONE_BOTTOM - STONE_TOP],
     "looks": {"styles": {"panel": {"retail_window": "blue_stone", "bevel": BEVEL, "chiselled": True}}}, "bind": {"alpha": FADE}},
    {"type": "panel", "name": "sockets_well", "position": [L + 2, 176], "size": [R - L - 4, 60],
     "looks": {"styles": {"panel": {"carved": "shallow"}}}, "bind": {"alpha": FADE}},
    {"type": "panel", "name": "band", "position": [L, 240], "size": [R - L, 16], "looks": {"styles": {"panel": {"carved": "band"}}},
     "bind": {"alpha": FADE}},
    {"type": "scene", "name": "status", "scene": f"{PACK}:tablet_status", "values": "status"},
    {"type": "scene", "name": "element", "scene": f"{PACK}:tablet_element", "values": "element"},
    {"type": "scene", "name": "monster", "scene": f"{PACK}:tablet_monster", "values": "monster"},
    header("elements_header", "elements", L, MON_LEFT - 6 - L),
    header("monsters_header", "monsters", MON_LEFT - 2, R - MON_LEFT + 2),
    # Where retail's board had its tabs: each page's section of the stone, clicked to walk its rows.
    {"type": "control", "name": "tab_areas", "position": [0, 0], "children": [
        area(0, L - 2, 258, R - L + 4, 62), area(1, L - 2, 344, MON_LEFT - L - 2, 96),
        area(2, MON_LEFT - 4, 344, R + 6 - MON_LEFT, 96)]},
]}, text={
    "elements": {"key": f"ui.{PACK}.weapon_board.elements", "text": "ELEMENTS"},
    "monsters": {"key": f"ui.{PACK}.weapon_board.monsters", "text": "VS MONSTER"},
})

# --- The card: the game's own, with the tablet standing where the board and its page arrows were: over the weapon's model, under the rest
# of the weapon's parts (its name, its sockets).
with open(os.path.join(ROOT, "port", "gameplay", "ui", "scenes", "game.weapon_card.json")) as f:
    card = json.load(f)
children = card["root"]["children"]
children = [c for c in children if c["name"] not in ("arrows", "board")]
at = next(i for i, c in enumerate(children) if c["name"] == "weapon")
weapon = children[at]
model = next(c for c in weapon["children"] if c["name"] == "model")
weapon["children"] = [c for c in weapon["children"] if c["name"] != "model"]
# EQUIP stays in the list of weapons, but not over the tablet: shown with the summary, which the fitting screen hides.
weapon["children"] = [{"type": "control", "name": "equipped_mark", "position": [0, 0], "bind": {"visible": "has_summary"}, "children": [c]}
                      if c["name"] == "equipped" else c for c in weapon["children"]]
children.insert(at, {"type": "control", "name": "model_under", "position": [0, 0], "bind": dict(weapon["bind"]), "children": [model]})
at += 1
children.insert(at, {"type": "scene", "name": "board", "scene": f"{PACK}:tablet", "values": "board", "position": [0, 0],
                     "bind": {"visible": "has_board"}})
card["root"]["children"] = children
del card["id"]
weapon_card = scene("weapon_card", card["root"], replaces={"scene": "game:weapon_card", "setting": "enabled"})


def write(doc):
    path = os.path.join(OUT, doc["id"].replace(":", ".") + ".json")
    with open(path, "w") as f:
        json.dump(doc, f, indent=1, ensure_ascii=False)
        f.write("\n")


for doc in (weapon_card, tablet, status, element, monster):
    write(doc)
