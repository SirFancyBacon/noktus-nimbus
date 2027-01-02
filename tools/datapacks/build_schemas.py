"""Writes schema/*.schema.json, vanilla.json, vscode-settings.json, docs/DOCUMENT_KINDS.md and docs/MODDING.md's list of gameplay/
folders from the game's source.

    python tools/datapacks/build_schemas.py [--check] [--local]

The source is read from this checkout: the vanilla item IDs from port/include/game/itemdata.hpp and
port/src/item/item_ids.inc, the table rows and the fields a document cannot change from port/gameplay/.
Everything else here was read off the readers by hand; each description names the reader function it came
from, so check a reader's diff when it changes.

--check writes nothing and fails when a file is not what this would write. --local prints a json.schemas
block for VS Code that points at schema/ on disk instead of the repository on GitHub.

Each schema is written whole, with the shared pieces copied into its own $defs, so an editor needs no
network and no cross-file references to use it.
"""

import argparse
import copy
import json
import re
import sys
import textwrap
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT = HERE.parents[1] / "port"
# Each schema's $id: where it is on the main branch, so an editor can fetch it without this checkout.
BASE = "https://raw.githubusercontent.com/SirFancyBacon/noktus-nimbus/main/tools/datapacks/schema/"
LANGUAGES = ["ja_jp", "en_us", "en_gb", "fr_fr", "de_de", "it_it", "es_es"]  # localize.cpp kLanguageFiles
CHARACTERS = ["toan", "xiao", "goro", "ruby", "ungaga", "osmond"]  # quest/documents.cpp kCharacters
GEORAMA_TOWNS = ["norune", "matataki", "queens", "muska_lacka", "yellow_drops", "dark_heaven_castle"]  # georama/tables.cpp
GEORAMA_DUNGEONS = ["divine_beast_cave", "wise_owl_forest", "shipwreck", "sun_and_moon_temple", "moon_sea", "gallery_of_time"]
# The IDs documents name dungeons and towns by (port/src/world/ids.cpp); the bare names and the numbers of earlier
# documents still read (world::Dungeon, world::Town).
DUNGEON_NAMES = GEORAMA_DUNGEONS + ["demon_shaft"]
DUNGEON_IDS = ["vanilla:" + name for name in DUNGEON_NAMES]
TOWN_IDS = ["vanilla:" + name for name in GEORAMA_TOWNS]
ATLA_FLOORS = [15, 17, 18, 18, 15, 25]  # game/dungeonparts.cpp MaxFloorTbl, AtraFloorCount
PLACES = ["vanilla:norune", "vanilla:matataki_1", "vanilla:matataki_2", "vanilla:queens", "vanilla:muska_lacka"]  # fishing/host.cpp PlacesDocument


def read_json(path):
    with open(path, encoding="utf-8") as stream:
        return json.load(stream)


# ---- vanilla data, from the checkout ----

def vanilla():
    header = (PORT / "include/game/itemdata.hpp").read_text(encoding="utf-8")
    values = {name: int(value, 0) for name, value in re.findall(r"(ITEM_\w+)\s*=\s*(-?\w+)", re.search(r"enum Item \{(.*?)\};", header, re.S).group(1))}
    names = {}
    for enumerator, name in re.findall(r'\{(ITEM_\w+),\s*"(\w+)"\}', (PORT / "src/item/item_ids.inc").read_text(encoding="utf-8")):
        names.setdefault(values[enumerator], name)
    gameplay = PORT / "gameplay"
    common = read_json(gameplay / "items/item_common.json")["records"]
    ids = {row["item_no"]: f"vanilla:{names[row['item_no']]}" if row["item_no"] in names else f"vanilla:item_{row['item_no']}" for row in common}
    tables = {}
    for kind, rows in [("item_common", "records"), ("items", "items"), ("attachments", "attachments"), ("weapons", "weapons"), ("bait", "bait"), ("prices", "prices")]:
        tables[kind] = [row["item_no"] for row in read_json(gameplay / f"items/{kind}.json")[rows]]
    weapons = read_json(gameplay / "items/weapons.json")["weapons"]
    fish = read_json(gameplay / "fishing/fish.json")["fish"]
    names_block = re.search(r"kNames = \{(.*?)\};", (PORT / "src/enemies/species.cpp").read_text(encoding="utf-8"), re.S).group(1)
    monsters = ["vanilla:" + name for name in re.findall(r'"(\w+)"', names_block)]
    # The monster table's rows, one a line in its order: a boss, or a boss's part or effect, can't be a custom species' base.
    table = re.search(r"MonstorTable\[167\] = \{(.*?)\n\};", (PORT / "src/game/monstorunit.cpp").read_text(encoding="utf-8"), re.S).group(1)
    rows = [line for line in table.splitlines() if line.strip().startswith("{{")]
    assert len(rows) == len(monsters), (len(rows), len(monsters))
    bosses = [ident for ident, row in zip(monsters, rows) if "MONSTER_KIND_NO_LOCK_ON" in row]
    floors = read_json(gameplay / "enemies/floors.json")["dungeons"]
    # A weapon's character is the run its number falls in (item::WeaponOwner, kWeaponRuns: each run starts at the
    # character's broken weapon); its place in the run is item::WeaponModelIndex, 0 broken and 1 starting.
    runs = [values[name] for name in ("ITEM_WEAPON_DAGGER_BROKEN", "ITEM_WEAPON_WOODENSLINGSHOT_BROKEN", "ITEM_WEAPON_MALLET_BROKEN",
                                      "ITEM_WEAPON_GOLD_RING_BROKEN", "ITEM_WEAPON_FIGHTING_STICK_BROKEN", "ITEM_WEAPON_MACHINE_GUN_BROKEN",
                                      "ITEM_WEAPON_END")]
    weapons_by_id = {}
    for number in range(values["ITEM_WEAPON_START"], values["ITEM_WEAPON_END"]):
        if number in names:  # a number retail leaves unnamed is a blank row (item::VanillaWeaponNumber)
            owner = next(chara for chara in range(6) if runs[chara] <= number < runs[chara + 1])
            weapons_by_id[ids[number]] = {"owner": owner, "place": number - runs[owner]}
    # item::VanillaAttachmentNumber: a named attachment, not the synthesis sphere.
    sphere = values["ITEM_ATTACH_SYNTHESIS_SPHERE"]
    attachments = [ids[n] for n in tables["attachments"] if n in names and n != sphere]
    stat_attachments = {ids[n]: n - values["ITEM_ATTACH_ATTACK"] for n in range(values["ITEM_ATTACH_ATTACK"], values["ITEM_ATTACH_MAGICAL_POWER"] + 1)}
    return {
        "source": "written by build_schemas.py from port/gameplay and port/src/item/item_ids.inc",
        "items": {str(number): item for number, item in sorted(ids.items())},
        "tables": tables,
        "models": [row["item_no"] for row in common if "model" in row],
        "fixed": {
            "item_common": {str(row["item_no"]): {"kind": row["kind"], "index": row["index"]} for row in common},
            "weapons": {str(row["item_no"]): {"owner": row["owner"], "hole_num": row["hole_num"]} for row in weapons},
        },
        # What item::CheckWeapons (item/host.cpp) holds a weapons row to: where its holes are.
        "weapon_holes": {str(row["item_no"]): [1 if hole else 0 for hole in row["hole"]] for row in weapons},
        # Each named vanilla weapon's character (0 Toan to 5 Osmond) and place in that character's run (0 broken, 1 starting).
        "weapons": weapons_by_id,
        "attachments": attachments,
        # The stat attachments, each with the stat (0 attack to 3 magic) a custom one on it rolls into by default.
        "stat_attachments": stat_attachments,
        "baits": [ids[number] for number in tables["bait"]],
        "species": [row["id"] for row in fish],
        "places": PLACES,
        "fish_kinds": len(fish),
        "prizes": len(read_json(gameplay / "fishing/prizes.json")["prizes"]),
        "monsters": monsters,
        "monster_bases": [ident for ident in monsters if ident not in bosses],
        # The IDs documents name dungeons and towns by, in the game's numbering (world/ids.cpp).
        "dungeons": DUNGEON_IDS,
        "towns": TOWN_IDS,
        # Each dungeon's floor count, in the game's numbering, whichever way the document names it.
        "enemy_floors": [next(len(row["floors"]) for row in floors if row["dungeon"] in (ident, ident.removeprefix("vanilla:"), number))
                         for number, ident in enumerate(DUNGEON_IDS)],
    }


V = vanilla()
ITEM_IDS = list(V["items"].values())


# ---- shared pieces ----

def integer(bits, signed, what=""):
    low, high = (-(1 << (bits - 1)), (1 << (bits - 1)) - 1) if signed else (0, (1 << bits) - 1)
    schema = {"type": "integer", "minimum": low, "maximum": high}
    if what:
        schema["description"] = what
    return schema


INT32 = integer(32, True)


def place_ref(what, ids, description):
    """A dungeon or town: its ID, or, as documents before the IDs had it, its bare name or its number (world::Dungeon, world::Town)."""
    return {
        "description": f"{description}; the bare name or number earlier documents gave still reads.",
        "anyOf": [
            {"enum": ids},
            {"description": f"The {what}'s bare name, as earlier documents gave it.", "enum": [i[len("vanilla:"):] for i in ids]},
            {"description": f"The {what}'s number, as earlier documents gave it.", "type": "integer", "minimum": 0, "maximum": len(ids) - 1},
        ],
    }


def list_edit(items, description, most=None, least=None, remove=None):
    """A list a patch changes (native_config::EditList): a list replaces it; an object adds to and takes from it (remove's entries
    remove's own form where it differs)."""
    whole = {"type": "array", "items": items}
    if most is not None:
        whole["maxItems"] = most
    if least is not None:
        whole["minItems"] = least
    return {
        "description": description + " Given as a list, it replaces the one before; as an object, \"remove\" takes away every copy of each entry it names, then \"add\" puts its entries at the end, so packs adding to one list all keep theirs (docs/DOCUMENTS.md, \"Patches\").",
        "anyOf": [
            whole,
            {"type": "object", "properties": {"add": {"type": "array", "items": items}, "remove": {"type": "array", "items": remove or items}}, "additionalProperties": False},
        ],
    }

DEFS = {
    "schema_version_2": {
        "description": "The kind's schema version, 2 for every kind today (native_config::Kind, port/src/platform/native_config.hpp). A document of an older version is brought up to it as it is read; one of a later version is refused, saying so, and the next document is tried (docs/DOCUMENTS.md, \"Versions\").",
        "const": 2,
    },
    "namespaced_id": {
        "description": "namespace:name, each part lower-case letters, digits and underscores (item::ValidId, port/src/item/framework.cpp).",
        "type": "string",
        "pattern": "^[a-z0-9_]+:[a-z0-9_]+$",
    },
    "custom_id": {
        "description": "namespace:name in lower-case letters, digits and underscores, not in vanilla:, which is retail's (item::ParseCustom, fishing::ParseCustomSpecies).",
        "type": "string",
        "pattern": "^(?!vanilla:)[a-z0-9_]+:[a-z0-9_]+$",
    },
    "item_id": {
        "description": "An item's ID: a vanilla one (listed) or a custom item's, namespace:name (item::ValidId). Whether an item has it is checked by validate.py --check-ids.",
        "anyOf": [{"enum": ITEM_IDS}, {"$ref": "#/$defs/namespaced_id"}],
    },
    "species_id": {
        "description": "A fish species: vanilla:fish_0 to vanilla:fish_17, or a custom species' ID (fishing::FindSpecies).",
        "anyOf": [{"enum": V["species"]}, {"$ref": "#/$defs/namespaced_id"}],
    },
    "language": {
        "description": "A language file's name (localize.cpp kLanguageFiles). The reader takes any key and looks the current language up, then en_gb, then en_us, then the first given; the schema keeps to the seven the game has.",
        "enum": LANGUAGES,
    },
    "s8": integer(8, True),
    "u8": integer(8, False),
    "s16": integer(16, True),
    "u16": integer(16, False),
    "s32": integer(32, True),
    "u32": integer(32, False),
    "int32": INT32,
    "ticks": {"description": "A whole number of 60ths of a second, 1 to 100000 (fishing/stages.cpp Ticks).", "type": "integer", "minimum": 1, "maximum": 100000},
    "span": {
        "description": "The fewest and the most ticks, each 1 to 100000, the second not below the first (fishing/stages.cpp ParseSpan).",
        "type": "array",
        "prefixItems": [{"$ref": "#/$defs/ticks"}, {"$ref": "#/$defs/ticks"}],
        "minItems": 2,
        "maxItems": 2,
    },
    "chance": {"description": "A chance from 0 to 1 (fishing/stages.cpp Chance).", "type": "number", "minimum": 0, "maximum": 1},
    "pack_path": {
        "description": "A file's path in the packs, from a pack's root, with / between folders: not absolute, no .. (datapacks::Find; the game compares it ignoring case).",
        "type": "string",
        "pattern": "^(?![/\\\\])(?![A-Za-z]:)(?!(.*/)?\\.\\.(/|$))[^\\\\]+$",
    },
    "icon_picture": {
        "description": "A PNG or KTX2 picture in the packs: square, 32 pixels or 64, 128 or 256 (item::ParseIconPicture). The highest-priority pack holding the path gives it; a path no pack holds refuses the document, and a document in the data folder can't name one.",
        "allOf": [{"$ref": "#/$defs/pack_path"}, {"pattern": "\\.([pP][nN][gG]|[kK][tT][xX]2)$", "patternErrorMessage": "Should end in .png or .ktx2"}],
    },
    "model_file": {
        "description": "A glTF in the packs, .glb or .gltf, drawn on its base's model's frames (item::ParsePackModel, docs/ITEM_FRAMEWORK.md \"Custom models\"). A path no pack holds refuses the document.",
        "allOf": [{"$ref": "#/$defs/pack_path"}, {"pattern": "\\.([gG][lL][bB]|[gG][lL][tT][fF])$", "patternErrorMessage": "Should end in .glb or .gltf"}],
    },
    "static_when": {
        "description": "A document's own condition, checked as it's read: which packs are loaded, and all, any and not of that. One not met leaves the document out without a report, so a lower one is used instead (native_config::Holds; docs/DOCUMENTS.md, \"Conditions\").",
        "type": "object", "minProperties": 1, "maxProperties": 1, "additionalProperties": False,
        "properties": {
            "pack_loaded": {"description": "A pack is loaded, by its manifest's id (else its folder's name).", "type": "string", "minLength": 1},
            "all": {"description": "Every condition holds.", "type": "array", "items": {"$ref": "#/$defs/static_when"}},
            "any": {"description": "One condition holds.", "type": "array", "items": {"$ref": "#/$defs/static_when"}},
            "not": {"$ref": "#/$defs/static_when", "description": "The condition does not hold."},
        },
    },
    "tag_ref": {
        "description": "A tag, #namespace:name, standing for its members in their order (tags::Expand, docs/DOCUMENTS.md \"Tags\"); the game's own items' traits are #vanilla:trait/<trait>.",
        "type": "string",
        "pattern": "^#[a-z0-9_]+:[a-z0-9_]+(/[a-z0-9_]+)*$",
    },
    "item_or_tag": {"description": "An item's ID, or a tag of items (#namespace:name) for each of its items.", "anyOf": [{"$ref": "#/$defs/item_id"}, {"$ref": "#/$defs/tag_ref"}]},
    "town": place_ref("town", TOWN_IDS[:5], "A town with villagers by its ID (world::Town, quest/documents.cpp)"),
    "georama_town": place_ref("town", TOWN_IDS, "A town by its ID (world::Town, georama/tables.cpp)"),
    "dungeon": place_ref("dungeon", DUNGEON_IDS, "A dungeon by its ID (world::Dungeon)"),
    "atla_dungeon": place_ref("dungeon", DUNGEON_IDS[:6], "A dungeon that hands out Atla, by its ID (world::Dungeon, georama/tables.cpp)"),
}


def refs_in(node, found):
    if isinstance(node, dict):
        ref = node.get("$ref")
        if isinstance(ref, str) and ref.startswith("#/$defs/"):
            name = ref[len("#/$defs/"):]
            if name not in found:
                found.add(name)
                refs_in(SCHEMA_DEFS.get(name), found)
        for value in node.values():
            refs_in(value, found)
    elif isinstance(node, list):
        for value in node:
            refs_in(value, found)


SCHEMA_DEFS = {}


def pattern_messages(node):
    """VS Code shows patternErrorMessage in place of the bare regex; validate.py shows the description."""
    if isinstance(node, dict):
        if "pattern" in node and "description" in node:
            node.setdefault("patternErrorMessage", "Should be " + node["description"][0].lower() + node["description"][1:])
        for value in node.values():
            pattern_messages(value)
    elif isinstance(node, list):
        for value in node:
            pattern_messages(value)


def document(kind, title, description, body, defs=None, file_kind=None):
    """A schema: body's keys, and the $defs it uses copied in."""
    global SCHEMA_DEFS
    SCHEMA_DEFS = dict(DEFS)
    SCHEMA_DEFS.update(defs or {})
    schema = {"$schema": "https://json-schema.org/draft/2020-12/schema", "$id": f"{BASE}{file_kind or kind}.schema.json", "title": title, "description": description}
    schema.update(body)
    used = set()
    refs_in(schema, used)
    pattern_messages(schema)
    for name in used:
        pattern_messages(SCHEMA_DEFS[name])
    if used:
        schema["$defs"] = {name: copy.deepcopy(SCHEMA_DEFS[name]) for name in sorted(used)}
    return file_kind or kind, schema


def gameplay(kind, title, description, properties, required, defs=None, extra=None):
    body = {
        "type": "object",
        "properties": {"schema_version": {"$ref": "#/$defs/schema_version_2"}, "kind": {"description": f"Must be {kind} (native_config::Read, ReadEach).", "const": kind},
                       "when": {"$ref": "#/$defs/static_when"}, **properties},
        "required": ["schema_version", "kind", *required],
        "additionalProperties": False,
    }
    body.update(extra or {})
    return document(kind, title, description, body, defs)


SCHEMAS = []


def add(entry):
    SCHEMAS.append(entry)


# ---- item tables (port/src/item/host.cpp) ----

def field(schema, description=""):
    schema = copy.deepcopy(schema)
    if description:
        schema["description"] = description
    return schema


def array_of(element, count, description=""):
    return {"description": description, "type": "array", "items": element, "minItems": count, "maxItems": count}


S8, U8, S16, U16, S32, U32 = (integer(8, True), integer(8, False), integer(16, True), integer(16, False), integer(32, True), integer(32, False))
FLOAT = {"type": "number"}

COMMON_FIELDS = {
    "kind": field(S8, "0 attachment, 1 item, 2 weapon (COM_ITEM_INFO::kind, s8). Fixed: it decides where a save's copies sit, so a value other than the compiled one is refused (item::PutFields)."),
    "unk_01": field(U8, "Unknown (COM_ITEM_INFO::unk_01, a char, read as unsigned)."),
    "index": field(S16, "Row in the attachment, item or weapon list (COM_ITEM_INFO::index, s16). Fixed: a value other than the compiled one is refused (item::PutFields)."),
    "icon_index": field(S16, "Icon the menus draw, below zero for none (COM_ITEM_INFO::icon_index, s16)."),
    "msg": field(S16, "Message id of the item's name (COM_ITEM_INFO::msg, s16)."),
}
ITEM_FIELDS = {
    "sort_key": field(S16, "Menu sort group (ITEM_DATA::sort_key, s16): 0 none, 1 food, 2 throwing, 3 powder, 4 dungeon quest item (QuestItem trait), 5 story item (KeyItem), 6 goods, 7 fish (Fish), 8 rotten fish."),
    "unk_02": field(S16, "Unknown (ITEM_DATA::unk_02, s16)."),
    "use_flags": field(U32, "What using it does (ITEM_DATA::use_flags, u32): 0x20 grants a status, 0x40 heals HP, 0x80 restores water."),
    "kind_flags": field(S16, "Kind bits (ITEM_DATA::kind_flags, s16): 0x1 using it has an effect, 0x2 thrown (Throwable trait), 0x4 eaten or drunk (Consumable), 0x8 unknown and unread, 0x10 kept: can't be thrown away or sold (Kept), 0x20 a random effect. A pack adds to the traits' groups through their tags instead of these bits where it can (docs/DOCUMENTS.md, \"Tags\")."),
    "vol": field(S16, "Volume a fresh copy starts with (ITEM_DATA::vol, s16)."),
    "vol_range": field(S16, "Random range of the volume (ITEM_DATA::vol_range, s16)."),
    "unk_0E": field(S16, "Unknown (ITEM_DATA::unk_0E, s16)."),
    "stack_kind": field(S32, "Quick slots (ITEM_DATA::stack_kind, s32): 0 stacks, 1 sits alone, 2 never goes in one. 0 and 1 give the QuickSlot trait."),
}
ATTACH_FIELDS = {
    "sphere_weapon_no": field(S16, "Weapon a synthesis sphere was made from (ATTACH_DATA, s16)."),
    "sphere_flags": field(S16, "That weapon's special flags (s16)."),
    "sphere_level": field(S16, "That weapon's level (s16)."),
    "attack": field(S16, "Attack added (s16)."),
    "endurance": field(S16, "Endurance added (s16)."),
    "speed": field(S16, "Speed added (s16)."),
    "magic": field(S16, "Magic added (s16)."),
    "elem": array_of(U8, 5, "Fire, ice, thunder, wind, holy (ATTACH_DATA::elem, 5 x u8). item::PutFields needs exactly 5."),
    "vs_monster": array_of(U8, 10, "Monster effectiveness (ATTACH_DATA::vs_monster, 10 x u8). Exactly 10."),
    "unk_1F": field(U8, "Unknown (u8)."),
}
WEAPON_FIELDS = {
    "durability": field(S16, "Durability it starts with (WEAPON_DATA, s16)."),
    "attack": field(S16, "Attack it starts with (s16)."),
    "endurance": field(S16, "Endurance (s16)."),
    "speed": field(S16, "Speed (s16)."),
    "magic": field(S16, "Magic (s16)."),
    "owner": field(U8, "Character who owns it (u8). Fixed: a value other than the compiled one is refused (item::PutFields)."),
    "hole": array_of(S8, 6, "Attachment sockets (6 x s8). Exactly 6."),
    "hole_num": field(U8, "Number of sockets (u8). Fixed: a value other than the compiled one is refused."),
    "elem": array_of(S16, 5, "Fire, ice, thunder, wind, holy (5 x s16). Exactly 5."),
    "vs_monster": array_of(S16, 10, "Monster effectiveness (10 x s16). Exactly 10."),
    "exp_base": field(S16, "Base exp (s16)."),
    "exp_per_level": field(S16, "Exp per level-up (s16)."),
    "unk_34": field(S16, "Unknown (s16)."),
    "unk_36": field(S16, "Unknown (s16)."),
    "flags": field(S16, "Abilities, one WeaponFlag bit each (s16; item::kWeaponAbilities names them). Special behaviours are traits of the weapon's kind, not flags (item::TraitsOf)."),
    "unk_3A": field(S16, "Unknown (s16)."),
    "buildup_mask0": field(U32, "Places 2 to 20 in its owner's run it builds up into, one bit each (u32): vanilla's build-up links, in retail's order (item::BuildUpLinks). gameplay/items/buildup.patch.json changes single links over them."),
    "buildup_mask1": field(U32, "Places above 20, one bit each counted from 20 (u32)."),
    "attack_max": field(S16, "Max attack (s16)."),
    "magic_max": field(S16, "Max magic (s16)."),
    "chain_pos": field(S16, "Position in its owner's chain (s16)."),
    "unk_4A": field(S16, "Unknown (s16)."),
}
BAIT_FIELDS = {"radius": field({"type": "number"}, "Distance from which fish notice it (EsaInfo::radius, a float; item::Put needs a finite number).")}
PRICE_FIELDS = {
    "buy_price": field(S16, "What a shop charges (ITEM_MONEY_ENTRY::buy_price, s16)."),
    "sell_price": field(S16, "What a shop pays (s16)."),
}

TABLES = [
    ("item_common", "records", COMMON_FIELDS, "item_common.json", "ComItemInfo: each item's kind, row, icon and name message, with its model (ITEM_NAME_TBL_NEW)."),
    ("items", "items", ITEM_FIELDS, "items.json", "ITEM_LIST: bag items' properties."),
    ("attachments", "attachments", ATTACH_FIELDS, "attachments.json", "AttachList: attachments' stats."),
    ("weapons", "weapons", WEAPON_FIELDS, "weapons.json", "WeaponList: weapons' base stats."),
    ("bait", "bait", BAIT_FIELDS, "bait.json", "esa_info: each bait's radius."),
    ("prices", "prices", PRICE_FIELDS, "prices.json", "PriceList: buy and sell prices."),
]

QUICK_SLOT_MAX = {
    "description": "The most a quick slot's stack of the item holds, 1 to 99 (the counters' two digits); retail's 9 if left out. It matters where stack_kind is 0 (item::QuickSlotMost; docs/ITEM_FRAMEWORK.md, \"Quick slots\"). A stack a save holds past a later limit is used up, never added to.",
    "type": "integer", "minimum": 1, "maximum": 99, "default": 9,
}

STAMINA_COST = {
    "description": "What using it from a dungeon's quick slot takes from the action gauge, 0 to 100; 0 if left out. With less on the gauge the use is refused, as one that would do nothing; a use from a menu costs nothing (item::QuickUseStaminaCost; docs/ITEM_FRAMEWORK.md, \"Using items\").",
    "type": "number", "minimum": 0, "maximum": 100, "default": 0,
}

WEAPON_SCALES = {
    "poise_scale": {"description": "Scales the poise damage its hits deal (an action event's poise), 0 to 10; 1 if left out (item::ScalesOf; docs/ITEM_FRAMEWORK.md, \"Weapons in combat\").",
                    "type": "number", "minimum": 0, "maximum": 10, "default": 1},
    "stamina_scale": {"description": "Scales what its attacks take from the action gauge, but for those that take the whole gauge (a charge), 0 to 10; 1 if left out.",
                      "type": "number", "minimum": 0, "maximum": 10, "default": 1},
    "guard_cost_scale": {"description": "Scales what a hit guarded with it takes from the gauge (the monster attack's stamina), 0 to 10; 1 if left out.",
                         "type": "number", "minimum": 0, "maximum": 10, "default": 1},
}

MODEL = {
    "description": "The item's model file name in lower-case letters, digits and underscores (\"\" is retail's empty name), or null for none (item::ModelName, ValidModel). Only rows with a model entry (item numbers 81 to 255) may name one.",
    "anyOf": [{"type": "string", "pattern": "^[a-z0-9_]*$"}, {"type": "null"}],
}

for kind, rows, fields, path, what in TABLES:
    numbers = V["tables"][kind]
    for patch in (False, True):
        row_ids = [V["items"][str(n)] for n in numbers]
        row_props = {
            "id": {"description": "The item's ID, one this table holds; or name it by item_no, or both when they agree (item::RowsByItem refuses others and one listed twice).", "enum": row_ids},
            "item_no": {"description": f"The item's number, one this table holds ({len(numbers)} rows); or name it by id, or both when they agree.", "enum": numbers},
        }
        row_props.update(copy.deepcopy(fields))
        row = {"type": "object", "properties": row_props, "required": [] if patch else [*fields], "anyOf": [{"required": ["id"]}, {"required": ["item_no"]}],
               "additionalProperties": False}
        if kind == "items":
            row["properties"]["quick_slot_max"] = copy.deepcopy(QUICK_SLOT_MAX)
            row["properties"]["stamina_cost"] = copy.deepcopy(STAMINA_COST)
        if kind == "weapons":
            row["properties"].update(copy.deepcopy(WEAPON_SCALES))
        if kind == "item_common":
            row["properties"]["model"] = copy.deepcopy(MODEL)
            no_model = [n for n in numbers if n not in V["models"]]
            no_model_ids = [V["items"][str(n)] for n in no_model]
            model_ids = [V["items"][str(n)] for n in V["models"]]
            if patch:
                row["allOf"] = [{"if": {"anyOf": [{"properties": {"item_no": {"enum": no_model}}, "required": ["item_no"]}, {"properties": {"id": {"enum": no_model_ids}}, "required": ["id"]}]},
                                 "then": {"not": {"required": ["model"]}, "errorMessage": "This item has no model to name (item::ParsePatch)."}}]
            else:
                row["allOf"] = [{"if": {"anyOf": [{"properties": {"item_no": {"enum": V["models"]}}, "required": ["item_no"]}, {"properties": {"id": {"enum": model_ids}}, "required": ["id"]}]},
                                 "then": {"required": ["model"]}}]
        name = f"{kind}_patch" if patch else kind
        if patch:
            description = (
                f"gameplay/items/{path.replace('.json', '.patch.json')}: changes some rows of {path} ({what}) Each active pack's patch applies over the table "
                "as the full documents left it, the lowest priority's first, so a higher pack's field wins (item::ApplyPatches); two packs setting one field otherwise is said, a conflict in the mod report. A row names its item (id or item_no) and "
                "only the fields it changes. A field retail cannot hold, a fixed field, an item the table lacks or one listed twice refuses that pack's whole patch."
            )
            array = {"description": "The rows changed.", "type": "array", "items": row}
        else:
            description = (
                f"gameplay/items/{path}: {what} Read from the highest-priority pack down, then the data's own, then the compiled table (item::Load). "
                f"It must hold every one of the table's {len(numbers)} rows, each with every field (item::Parse); validate.py checks the rows are all there once each."
            )
            array = {"description": f"Every row, once each ({len(numbers)}).", "type": "array", "items": row, "minItems": len(numbers), "maxItems": len(numbers)}
        add(gameplay(name, f"Noktus {name}", description, {rows: array}, [rows]))

# ---- custom item (item::ParseCustom) ----

ITEM_TEXT = {
    "description": "The item's name and description by language file, at least one. Shown where the disc's messages have none; falls back to en_gb, en_us, then the first given (item::CustomText).",
    "type": "object",
    "propertyNames": {"$ref": "#/$defs/language"},
    "minProperties": 1,
    "additionalProperties": {
        "type": "object",
        "properties": {"name": {"type": "string"}, "description": {"type": "string", "description": "\\n breaks a line, as in the disc's text."}},
        "required": ["name", "description"],
        "additionalProperties": False,
    },
}
item_props = {"id": {"$ref": "#/$defs/custom_id", "description": "The item's ID. The file must be named for it, ':' as '.', case aside: chronicle:sea_rod is chronicle.sea_rod.json (item::ParseCustom)."}}
for key, value in {**ITEM_FIELDS, **PRICE_FIELDS}.items():
    value = copy.deepcopy(value)
    value["description"] += " 0 if left out (item::PutOptional)."
    value["default"] = 0
    item_props[key] = value
item_props["quick_slot_max"] = copy.deepcopy(QUICK_SLOT_MAX)
item_props["stamina_cost"] = copy.deepcopy(STAMINA_COST)
item_props.update({
    "icon": {
        "description": "A retail icon number, -1 for none (the default), or a picture in the packs (item::ParseCustom, docs/ITEM_FRAMEWORK.md \"Icon pictures\").",
        "anyOf": [{"type": "integer", "minimum": -1, "maximum": 32767}, {"$ref": "#/$defs/icon_picture"}],
        "default": -1,
    },
    "model": {"description": "A model in dun/item/main_data, lower-case letters, digits and underscores, not empty; null or left out for none.", "anyOf": [{"type": "string", "pattern": "^[a-z0-9_]+$"}, {"type": "null"}]},
    "text": ITEM_TEXT,
    "bait": {
        "description": "Makes the item a bait (the Bait trait; docs/FISHING_FRAMEWORK.md, \"Baits\").",
        "type": "object",
        "properties": {
            "radius": {"description": "Distance from which fish notice it, above 0.", "type": "number", "exclusiveMinimum": 0},
            "lure": {"description": "True for a lure: back to the bag after a catch, never lost. False if left out.", "type": "boolean", "default": False},
            "default_affinity": {"description": "How much a species that doesn't name it likes it, 0 to 2; 0 if left out.", "type": "number", "minimum": 0, "maximum": 2, "default": 0},
        },
        "required": ["radius"],
        "additionalProperties": False,
    },
    "rod": {
        "description": "Makes the item a fishing rod (the Rod trait), read by Enhanced fishing's stages. Each stat is 0 to 100; one left out is retail's rod's (item::ParseCustom).",
        "type": "object",
        "properties": {stat: {"type": "number", "minimum": 0, "maximum": 100} for stat in ("heft", "control", "spring", "balance", "lure")},
        "additionalProperties": False,
    },
    "state": {"description": "Names to the numbers a new copy starts with: each copy keeps state of its own (docs/ITEM_FRAMEWORK.md, \"Copies\"). Needs state_version.", "type": "object", "additionalProperties": {"type": "number"}},
    "state_version": {"description": "The version of state's keys, 0 or more. Required with state.", "type": "integer", "minimum": 0, "maximum": 2147483647},
})
add(gameplay(
    "item", "Noktus custom item",
    "gameplay/items/custom/<namespace>.<name>.json: a bag item of a pack's own (item::ParseCustom, port/src/item/host.cpp). Fields the reader does not know are reported and ignored.",
    item_props, ["id", "text"], extra={"dependentRequired": {"state": ["state_version"]}},
))

# ---- custom weapons and attachments, build-up (port/src/item/host.cpp, buildup.cpp; docs/ITEM_FRAMEWORK.md) ----

ELEMENTS = ["fire", "ice", "thunder", "wind", "holy"]  # item::kWeaponElements
FAMILIES = ["dragon", "undead", "marine", "rock", "plant", "beast", "sky", "metal", "mimic", "mage"]  # item::kMonsterFamilies
ABILITIES = ["money_up", "money_down", "quench", "thirst", "poison", "stop", "steal", "fragile", "durable", "drain", "heal", "critical", "abs_up"]  # item::kWeaponAbilities
WEAPON_IDS = sorted(V["weapons"])
# item::VanillaWeaponNumber, and not a broken one (WeaponModelIndex below 1).
WEAPON_BASES = [w for w in WEAPON_IDS if V["weapons"][w]["place"] >= 1]


def named_values(names, low, high, description):
    return {"description": description, "type": "object", "properties": {n: {"type": "integer", "minimum": low, "maximum": high} for n in names}, "additionalProperties": False}


NEEDS = {
    "description": "What the held weapon must have to build up (item::ParseNeeds). A value is the least it must have, a negative one the most of its size. A need left out is the target's own value, as retail's build-up asks, unless unstated is \"none\".",
    "type": "object",
    "properties": {
        "attack": {"type": "integer", "minimum": -32767, "maximum": 32767},
        "magic": {"type": "integer", "minimum": -32767, "maximum": 32767},
        **{n: {"type": "integer", "minimum": -127, "maximum": 127} for n in ELEMENTS + FAMILIES},
        "mardan_caught": {"description": "The Mardan Garayan caught, 0 to 10000 (retail's count, which building up from a weapon with the clears_mardan_count trait resets).", "type": "integer", "minimum": 0, "maximum": 10000},
        "unstated": {"description": "\"target\": a need left out is the target's value (the default for a new link); \"none\": only the needs stated count.", "enum": ["target", "none"]},
    },
    "additionalProperties": False,
}
BUILDUP_DEFS = {
    "weapon_id": {
        "description": "A weapon: a vanilla one (listed) or a custom weapon's ID. A link naming a weapon no loaded pack has is reported and left out; validate.py --check-ids checks it.",
        "anyOf": [{"enum": WEAPON_IDS}, {"$ref": "#/$defs/namespaced_id"}],
    },
    "needs": NEEDS,
}
REMOVE = {"description": "Takes the link away; a later pack stating it again brings it back with only what that pack says. A link to remove can't state needs (the patch is refused).", "type": "boolean"}
NO_NEEDS_WHEN_REMOVED = {"if": {"properties": {"remove": {"const": True}}, "required": ["remove"]}, "then": {"not": {"required": ["needs"]}, "errorMessage": "a link to remove can't state needs (item::ParsePatch refuses the whole patch)"}}
add(gameplay(
    "weapon_buildup_patch", "Noktus build-up patch",
    "gameplay/items/buildup.patch.json: adds, changes and removes build-up links (item::LoadBuildUp, port/src/item/buildup.cpp; docs/ITEM_FRAMEWORK.md \"Build-up\"). "
    "Each active pack's patch applies over vanilla's links and the custom weapons' own, the lowest priority's first. A link is known by its two weapons: "
    "a new one is added, one that exists changes only the needs given. A patch that can't be read (a link listed twice, a need out of range, a removed "
    "link with needs) is refused whole; a link naming an unknown weapon, another character's weapon, a weapon into itself, a broken weapon building up, a "
    "broken or starting target, or one that would close a loop is reported and left out.",
    {"links": {"type": "array", "items": {
        "type": "object",
        "properties": {
            "from": {"$ref": "#/$defs/weapon_id", "description": "The weapon built up from."},
            "into": {"$ref": "#/$defs/weapon_id", "description": "The weapon it becomes."},
            "needs": {"$ref": "#/$defs/needs"},
            "remove": REMOVE,
        },
        "required": ["from", "into"],
        "additionalProperties": False,
        "allOf": [NO_NEEDS_WHEN_REMOVED],
    }}},
    ["links"], BUILDUP_DEFS,
))

CUSTOM_ID = {"$ref": "#/$defs/custom_id", "description": "Its ID. The file must be named for it, ':' as '.', case aside; an ID a custom item (or, for an attachment, a custom weapon) already has is left out (item::LoadCustom)."}
ABILITY_LIST = {
    "description": "Abilities by name, in place of the base's ([] for none). An opposed pair (money_up and money_down, quench and thirst, fragile and durable, drain and heal) refuses the document (item::ParseAbilities); validate.py checks it.",
    "type": "array",
    "items": {"enum": ABILITIES},
}
link = {
    "type": "object",
    "properties": {"weapon": {"$ref": "#/$defs/weapon_id", "description": "The weapon at the link's other end."}, "needs": {"$ref": "#/$defs/needs"}, "remove": REMOVE},
    "required": ["weapon"],
    "additionalProperties": False,
    "allOf": [NO_NEEDS_WHEN_REMOVED],
}
add(gameplay(
    "weapon", "Noktus custom weapon",
    "gameplay/items/weapons/<namespace>.<name>.json: a weapon of a pack's own (item::ParseCustomWeapon, docs/ITEM_FRAMEWORK.md \"Custom weapons\"). "
    "It is its base in all it doesn't state: owner, model and motions, icon and price, traits, and every stat left out. A document that cannot be read is "
    "left out; a field this version doesn't read is reported.",
    {
        "id": CUSTOM_ID,
        "base": {"description": "A vanilla weapon, not a broken one (item::VanillaWeaponNumber, WeaponModelIndex).", "enum": WEAPON_BASES},
        "stats": named_values(["attack", "endurance", "speed", "magic", "durability"], 0, 999, "Its stats, 0 to 999; one left out is the base's."),
        "max": named_values(["attack", "magic"], 0, 999, "Its attack and magic ceilings, 0 to 999."),
        "holes": {"description": "Each hole's kind in order, 1 or 2, up to six; the base's holes when left out.", "type": "array", "maxItems": 6, "items": {"enum": [1, 2]}},
        "elements": named_values(ELEMENTS, 0, 127, "Element values by name, 0 to 127."),
        "families": named_values(FAMILIES, 0, 127, "Monster family values by name, 0 to 127."),
        "exp": named_values(["base", "per_level"], 0, 32767, "Experience: base and per_level, 0 to 32767."),
        "abilities": ABILITY_LIST,
        "builds_from": {"description": "Links into this weapon from others, taken after vanilla's and before the patches, which may change or remove them. A link that is not an object leaves out all the weapon's links.", "type": "array", "items": link},
        "builds_into": {"description": "Links from this weapon into others.", "type": "array", "items": link},
        **{key: {**{k: v for k, v in value.items() if k != "default"}, "description": value["description"].replace("1 if left out", "its base's if left out")}
           for key, value in WEAPON_SCALES.items()},
        "traits": {
            "description": "Changes to the base's traits (item::ParseTraits, docs/ITEM_FRAMEWORK.md \"Weapon traits\"). A trait left out is the base's.",
            "type": "object",
            "properties": {
                "gun": {"description": "How it fires and its shot effect (Osmond's guns).", "type": "object", "properties": {
                    "fire": {"description": "held (auto-fire), charged (a full gauge, emptied) or alternate (the other action).", "enum": ["held", "charged", "alternate"]},
                    "effect": {"description": "Which of six shot effects, 0 to 5.", "type": "integer", "minimum": 0, "maximum": 5},
                }, "additionalProperties": False},
                "needs_element": {"description": "Always has an element: the menus refuse none.", "type": "boolean"},
                "talks": {"description": "Now and then says something while locked on to a named monster.", "type": "boolean"},
                "unique": {"description": "A chest gives instead in its place when one is already owned; null for none.", "anyOf": [
                    {"type": "null"},
                    {"type": "object", "properties": {"instead": {"description": "A vanilla weapon of the same character's, not a broken one; validate.py checks the character.", "enum": WEAPON_BASES}}, "required": ["instead"], "additionalProperties": False},
                ]},
                "last_stand": {"description": "Attack, magic and their ceilings 1.5 times at a fifth of its durability or less.", "type": "boolean"},
                "sealed_until_flag": {"description": "Until this game flag (0 to 8191) is set: no wear, no kill experience, and it can't be levelled, scrapped, thrown away, charged or sold; null for none.", "anyOf": [{"type": "null"}, {"type": "integer", "minimum": 0, "maximum": 8191}]},
                "clears_mardan_count": {"description": "Building up from it resets the Mardan Garayan caught.", "type": "boolean"},
                "last_form": {"description": "Building up into it plays the final fanfare.", "type": "boolean"},
            },
            "additionalProperties": False,
        },
        "icon": {"$ref": "#/$defs/icon_picture", "description": "A picture of its own in place of its base's icon (a number is not taken here)."},
        "model": {
            "description": "A model of its own: one glTF for every place, or one a place; a place left out keeps its base's model. Export the base's model, keep its node names, and change the mesh.",
            "anyOf": [{"$ref": "#/$defs/model_file"}, {"type": "object", "properties": {
                "held": {"$ref": "#/$defs/model_file", "description": "In hand."},
                "menu": {"$ref": "#/$defs/model_file", "description": "In the weapon menus."},
                "pickup": {"$ref": "#/$defs/model_file", "description": "In a chest. For 37 of the 107 weapons the chest model has other frames than the one in hand, so one file can't fit both."},
            }, "additionalProperties": False}],
        },
        "text": ITEM_TEXT,
    },
    ["id", "base", "text"], BUILDUP_DEFS,
))
add(gameplay(
    "attachment", "Noktus custom attachment",
    "gameplay/items/attachments/<namespace>.<name>.json: an attachment of a pack's own (item::ParseCustomAttachment, docs/ITEM_FRAMEWORK.md \"Custom attachments\"). "
    "It is its base in all it doesn't state: sort kind, icon, price, pickup model, and every value left out. A document that cannot be read is left out; a "
    "field this version doesn't read is reported.",
    {
        "id": CUSTOM_ID,
        "base": {"description": "A vanilla attachment, not the synthesis sphere (item::VanillaAttachmentNumber).", "enum": V["attachments"]},
        "stats": named_values(["attack", "endurance", "speed", "magic"], 0, 999, "Stats it adds, 0 to 999. The stat it rolls into can't have a value here but 0; validate.py checks it."),
        "elements": named_values(ELEMENTS, 0, 99, "Element values by name, 0 to 99."),
        "families": named_values(FAMILIES, 0, 99, "Monster family values by name, 0 to 99."),
        "roll": {
            "description": "The stat a value of 1 to 3 is rolled into when it is obtained, or null for none. Left out, a stat attachment's base rolls into its own stat and others roll none.",
            "anyOf": [{"enum": ["attack", "endurance", "speed", "magic"]}, {"type": "null"}],
        },
        "abilities": {**ABILITY_LIST, "description": "Abilities by name: they count while it is attached and stay with the weapon at its level-up. An opposed pair refuses the document; validate.py checks it."},
        "icon": {"$ref": "#/$defs/icon_picture", "description": "A picture of its own in place of its base's icon (a number is not taken here)."},
        "model": {
            "description": "A model of its own in a chest (an attachment is seen only there): a glTF, or {\"pickup\": ...}.",
            "anyOf": [{"$ref": "#/$defs/model_file"}, {"type": "object", "properties": {"pickup": {"$ref": "#/$defs/model_file"}}, "additionalProperties": False}],
        },
        "text": ITEM_TEXT,
    },
    ["id", "base", "text"],
))

# ---- dungeon_keys (port/src/item/dungeon_keys.cpp) ----

add(gameplay(
    "dungeon_keys", "Noktus dungeon keys",
    "gameplay/items/dungeon_keys.json: the items each dungeon's floors take, as DungeonKey traits (item::LoadDungeonKeys). Each dungeon once; each item once in the whole document; an ID no loaded item has is reported and left out.",
    {"dungeons": {"type": "array", "items": {
        "type": "object",
        "properties": {
            "dungeon": {"$ref": "#/$defs/dungeon"},
            "locked_door": {"description": "Keys to the floors' locked room doors. Empty if left out.", "type": "array", "items": {"$ref": "#/$defs/item_id"}},
            "floor_exit": {"description": "Items that open the floors' exits. Empty if left out.", "type": "array", "items": {"$ref": "#/$defs/item_id"}},
            "back_floor": {"description": "Items that open the back floor's entrance. Empty if left out.", "type": "array", "items": {"$ref": "#/$defs/item_id"}},
        },
        "required": ["dungeon"],
        "additionalProperties": False,
    }}},
    ["dungeons"],
))

# ---- dungeon_rules, qol_features (port/src/dungeon/rules.cpp, port/src/qol/features.cpp) ----

add(gameplay(
    "dungeon_rules", "Noktus dungeon rules",
    "gameplay/dungeon/rules.json: switches for the dungeon's own changes (dungeon::LoadRules). The highest-priority usable document wins whole; a switch left out is off.",
    {
        "key_item_filter": {"description": "A dungeon event's item window lists only the items it takes. Off if left out.", "type": "boolean", "default": False},
        "auto_open_locked_doors": {"description": "Cross at a locked room door opens it when the bag holds its key. Off if left out.", "type": "boolean", "default": False},
    }, [],
))
add(gameplay(
    "qol_features", "Noktus quality-of-life switches",
    "gameplay/qol/features.json: the Quality of Life pack's switches (qol::Load). The highest-priority usable document wins whole; a switch left out is off.",
    {
        "party_pool_restoration": {"description": "Healing water and heal zones refill every party member's HP and water. Off if left out.", "type": "boolean", "default": False},
        "inventory_auto_repair": {"description": "An Auto Repair Powder in the bag saves a breaking weapon. Off if left out.", "type": "boolean", "default": False},
        "steady_favourite_food": {"description": "A favourite food's defense is its least for a ranged fighter, its most for melee. Off if left out.", "type": "boolean", "default": False},
    }, [],
))

# ---- combat_actions (port/src/combat/actions.cpp) ----

FRAME = {"type": "number"}
KNOCKBACK = {"description": "How hard the hit throws what it hits back, from where the character stands; none if left out.", "type": "object",
             "properties": {"speed": {"type": "number", "minimum": 0, "maximum": 100}, "decay": {"type": "number", "minimum": 0, "maximum": 100}},
             "required": ["speed", "decay"], "additionalProperties": False}
SHOT_DAMAGE = {"description": "The shot's damage as a share of the weapon's (1 if left out).", "type": "number", "minimum": 0, "maximum": 100}
SHOT_POINT = {"description": "The held weapon's frame it leaves from (\"eff30\", \"dcol0\").", "type": "string", "minLength": 1}
# What an attack's or a shot's hits are (combat/hits.hpp, docs/COMBAT_FRAMEWORK.md "Hits").
HIT_VALUES = {
    "move": {"description": "What its hits are, where it isn't retail's for the action (Toan's 36 to 39 combo, 40 finisher, 3 and 24 charged; Goro's 36 combo, 14 charged; Ungaga's 37 and 38 combo, 39 finisher, 14 charged; Xiao's and Ruby's shots, Ruby's 16 charged).",
             "enum": ["combo", "finisher", "charged", "special", "shot"]},
    "step": {"description": "Its combo step or charge level, from 1 (retail's for its action, or none where move is given).", "type": "integer", "minimum": 1, "maximum": 99},
    "poise": {"description": "Poise damage each of its hits deals (0 if left out).", "type": "number", "minimum": 0, "maximum": 1000},
    "stamina": {"description": "Stamina damage each of its hits deals to a guard (0 if left out).", "type": "number", "minimum": 0, "maximum": 1000},
}
# Each shot: its fields and those it needs.
SHOTS = {
    "pebble": ({"point": SHOT_POINT, "speed": {"description": "Its speed (retail's 5, or 3.5 aimed).", "type": "number", "minimum": 0, "maximum": 100},
                "damage": SHOT_DAMAGE, **HIT_VALUES}, ["point", "speed"]),
    "shockwave": ({"point": SHOT_POINT, "damage": SHOT_DAMAGE, "knockback": {**KNOCKBACK, "description": "Set on the last hit record, from where the character stands."}, **HIT_VALUES}, ["point"]),
    "spell": ({"damage": SHOT_DAMAGE, "twin": {"description": "Its echo fired after it, along its path.", "type": "boolean"}, **HIT_VALUES}, []),
}
COMBAT_KINDS = {
    "attack": ({
        "points": {"description": "Its spheres: the held weapon's frames they sit at, one sphere each, in turn (\"dcol1\").", "type": "array", "items": {"type": "string", "minLength": 1}},
        "capsules": {"description": "Its capsules, after its spheres: each two of the held weapon's frames, its ends ([\"dcol0\", \"dcol1\"], hilt to tip); a weapon with one of them hits with a sphere there.", "type": "array",
                     "items": {"type": "array", "minItems": 2, "maxItems": 2, "items": {"type": "string", "minLength": 1}}},
        "radius": {"description": "Its spheres' and capsules' radius.", "type": "number", "exclusiveMinimum": 0, "maximum": 1000},
        "damage": {"description": "What the attack's damage is multiplied by, from this event on in the tick (1 if left out).", "type": "number", "minimum": 0, "maximum": 100},
        "attack": {"description": "The hit's attack number: 0 a swing, 1 a charge's run, 2 a charge, 3 a special (0 if left out).", "type": "integer", "minimum": 0, "maximum": 9},
        "knockback": KNOCKBACK,
        **HIT_VALUES,
    }, ["radius"]),
    "sound": ({"sound": {"description": "The game's sound effect of that number.", "type": "integer", "minimum": 0, "maximum": 65535}}, ["sound"]),
    "trail": ({
        "hold": {"description": "Ticks the held weapon's trail is laid at full strength.", "type": "integer", "minimum": 0, "maximum": 3600},
        "fade": {"description": "How fast it fades while held (retail's 16 to 32).", "type": "number", "minimum": 1, "maximum": 1000},
        "fade_out": {"description": "How fast it fades once the hold is over.", "type": "number", "minimum": 1, "maximum": 1000},
    }, ["hold", "fade", "fade_out"]),
    "move": ({
        "power": {"description": "How hard the action pushes the character along, forward (retail's 0.17 to 0.25; 0 stops it).", "type": "number", "minimum": -100, "maximum": 100},
        "decay": {"description": "What a tick takes from the push.", "type": "number", "minimum": 0, "maximum": 100},
    }, ["power", "decay"]),
    "shake": ({
        "height": {"description": "The camera shake's height.", "type": "number", "minimum": 0, "maximum": 100},
        "decay": {"description": "What a tick takes from it.", "type": "number", "minimum": 0, "maximum": 100},
        "frames": {"description": "Its ticks.", "type": "integer", "minimum": 0, "maximum": 3600},
    }, ["height", "decay", "frames"]),
    "leap": ({
        "gravity": {"description": "The pull a tick (Toan's 0.1).", "type": "number", "minimum": 0.001, "maximum": 10},
        "frames": {"description": "Ticks until the character lands (Toan's 40).", "type": "number", "minimum": 1, "maximum": 3600},
    }, ["gravity", "frames"]),
    "wear": ({"amount": {"description": "Wear on the held weapon (its durability's loss, as a swing's).", "type": "number", "minimum": 0, "maximum": 100}}, ["amount"]),
    "shot": ({}, ["shot"]),
    "end_charge_glow": ({}, []),
    "armor": ({"armor": {"description": "The character's armour while it's live: what hits on it come to vanilla:combat.player_damage with (armor, stance armored), which may take them without a reaction (docs/COMBAT_FRAMEWORK.md, \"Armour\").", "type": "number", "exclusiveMinimum": 0, "maximum": 1000}}, ["armor"]),
    "invincible": ({}, []),
}
WINDOW = {
    "from": {**FRAME, "description": "Its first frame, from the action's first (before it where negative), included."},
    "after": {**FRAME, "description": "The frame it starts just after, in place of from."},
    "to": {**FRAME, "description": "Its last frame, included."},
    "until": {**FRAME, "description": "The frame it ends short of, in place of to."},
    "in_action": {"description": "Plays only while the character's logic is in this action (its number), not just while its frames play; retail's trails, moves, leap and shots were so.", "type": "boolean"},
}
CHARGE = {"charge": {"description": "Plays on a spell charged its whole 60 ticks (full) or let go sooner (short) alone.", "enum": ["full", "short"]}}


def combat_event(ruby):
    """An event of a track: Ruby's may hold a charge, a spell and end_charge_glow, which are hers alone (combat::Event)."""
    kinds = {kind: value for kind, value in COMBAT_KINDS.items() if ruby or kind != "end_charge_glow"}
    shots = {shot: value for shot, value in SHOTS.items() if ruby or shot != "spell"}
    common = {**WINDOW, **(CHARGE if ruby else {})}
    branches = []
    for kind, (fields, needed) in kinds.items():
        allowed = {key: True for key in ["type", *common, *fields]}
        if kind == "shot":
            branches.append({"if": {"properties": {"type": {"const": "shot"}}, "required": ["type"]}, "then": {"required": ["shot"]}})
        if kind != "shot":
            branches.append({"if": {"properties": {"type": {"const": kind}}, "required": ["type"]},
                             "then": {"properties": {**allowed, **fields}, "required": needed, "additionalProperties": False,
                                      # An attack hits with spheres, capsules or both.
                                      **({"anyOf": [{"required": ["points"], "properties": {"points": {"minItems": 1}}},
                                                    {"required": ["capsules"], "properties": {"capsules": {"minItems": 1}}}]} if kind == "attack" else {})}})
            continue
        for shot, (shot_fields, shot_needed) in shots.items():
            branches.append({"if": {"properties": {"type": {"const": "shot"}, "shot": {"const": shot}}, "required": ["type", "shot"]},
                             "then": {"properties": {**allowed, "shot": True, **{key: True for key in shot_fields}, **shot_fields},
                                      "required": shot_needed, "additionalProperties": False}})
    return {
        "description": "One event of an action's track: its frames are the action's own, from its first in the character's key table (combat::Event).",
        "type": "object",
        "properties": {
            "type": {"description": "attack (spheres at the held weapon's points), sound, trail (the held weapon's), move (a push along), shake (the camera), leap (straight up), wear (on the held weapon), shot, armor (hits taken with armour while it's live), invincible (no hit lands while it's live)" + (", or end_charge_glow (puts out the glow her charge lit)." if ruby else "."), "enum": list(kinds)},
            "shot": {"description": "pebble (Xiao's: from point, forward, at the locked target or along the aimed view, at speed)" + (", spell (hers: from her own weapon frame; twin fires its echo after it)" if ruby else "") + " or shockwave (Goro's: from point, up, its knockback on the last hit record).", "enum": list(shots)},
            **common,
        },
        "required": ["type"],
        "allOf": [
            {"oneOf": [{"required": ["from"]}, {"required": ["after"]}]},
            {"oneOf": [{"required": ["to"]}, {"required": ["until"]}]},
            *branches,
        ],
    }


def combat_actions(ruby):
    return {"type": "array", "items": {
        "type": "object",
        "properties": {
            "action": {"description": "The action's number in the key table (its configuration's KEY lines, from 0).", "type": "integer", "minimum": 0, "maximum": 255},
            "name": {"description": "The action's name in the key table, for the reader.", "type": "string"},
            "events": {"type": "array", "items": {"$ref": "#/$defs/combat_event_ruby" if ruby else "#/$defs/combat_event"}},
        },
        "required": ["action", "events"],
        "additionalProperties": False,
    }}
add(gameplay(
    "combat_actions", "Noktus combat actions",
    "gameplay/combat/actions.json: each character's actions' event tracks: attacks, shots, sounds, trails, moves, leaps, shakes and wear (combat::LoadActions). The highest-priority usable document wins whole; with none in a pack or the data, the copy shipped beside the game.",
    {
        "characters": {
            "description": "Each character's actions, by name.",
            "type": "object",
            "propertyNames": {"enum": ["toan", "xiao", "goro", "ruby", "ungaga", "osmond"]},
            "properties": {
                name: {
                    "type": "object",
                    "properties": {
                        "actions": {**combat_actions(name == "ruby"), "description": "Its actions, numbered by its model's key table."},
                        **({"aimed_actions": {**combat_actions(name == "ruby"), "description": "The aimed view's, numbered by its hands' key table (hand_up)."}} if aims else {}),
                        "body": {"description": "Its body as a target (docs/COMBAT_ACTIONS.md, Bodies): an upright cylinder from its feet that monsters' spheres are tested against, its top their shots'; the height also places the aimed view's camera and hands, the marker over it and its damage numbers. Retail's heights and line if left out.",
                                 "type": "object",
                                 "properties": {"height": {"description": "How tall it stands (retail's 14 to 18).", "type": "number", "exclusiveMinimum": 0, "maximum": 100},
                                                "radius": {"description": "How far around its upright axis it's reached, for spheres and shots (0, retail's line, if left out).", "type": "number", "minimum": 0, "maximum": 100},
                                                "pivot": {"description": "Where its upper body tilts, while locked on, toward a target standing higher or lower (docs/COMBAT_ACTIONS.md, Pivot); none if left out.",
                                                          "type": "object",
                                                          "properties": {"point": {"description": "The joint, by its frame's name (\"jnt2_1\"): it and all under it tilt.", "type": "string", "minLength": 1},
                                                                         "most": {"description": "The most it tilts, in degrees (30 if left out).", "type": "number", "minimum": 0, "maximum": 60},
                                                                         "level": {"description": "How high over its feet a target needs no tilt (8, retail's lock-on point over a monster, if left out).", "type": "number", "minimum": -100, "maximum": 100}},
                                                          "required": ["point"], "additionalProperties": False}},
                                 "required": ["height"], "additionalProperties": False},
                    },
                    "additionalProperties": False,
                }
                for name, aims in (("toan", False), ("xiao", True), ("goro", False), ("ruby", True), ("ungaga", False), ("osmond", True))
            },
        },
    }, ["characters"], defs={"combat_event": combat_event(False), "combat_event_ruby": combat_event(True)},
))

# ---- combat_monsters (port/src/combat/monsters.cpp) ----

MONSTER_FRAME = {"type": "number", "minimum": -100000, "maximum": 100000}
# A monster species' ID: a retail one (listed), or a custom species' (enemies/custom.hpp), whose being loaded validate.py --check-ids checks.
MONSTER_ID = {"description": "A monster species' ID: a retail one (enemies/species.cpp), such as vanilla:cave_bat, or a custom species' (gameplay/enemies/custom/, docs/ENEMIES.md \"Custom species\"); validate.py --check-ids checks a custom one is loaded.",
              "anyOf": [{"type": "string", "enum": V["monsters"]}, {"type": "string", "pattern": "^(?!vanilla:)[a-z0-9_]+:[a-z0-9_]+$"}]}
MONSTER_POINT = {"description": "The model's frame the sphere follows (\"dcol0\", \"bcol0\", \"mcol0\"); a frame it hasn't makes no sphere.", "type": "string", "minLength": 1}
MONSTER_RADIUS = {"description": "The sphere's (or capsule's) radius.", "type": "number", "exclusiveMinimum": 0, "maximum": 1000}
MONSTER_CAPSULE = {"description": "In place of point, a capsule: the model's two frames that are its ends ([\"bcol0\", \"bcol1\"]); a model with one of them makes a sphere there.",
                   "type": "array", "minItems": 2, "maxItems": 2, "items": {"type": "string", "minLength": 1}}
# A shape: a sphere at point or a capsule, one of them.
MONSTER_SHAPE = {"oneOf": [{"required": ["point"]}, {"required": ["capsule"]}]}
MONSTER_ACTION = {"description": "The action its frames count from: its number in the model's key table (its info.cfg's KEY lines, from 0).", "type": "integer", "minimum": 0, "maximum": 255}
MONSTER_NAME = {"description": "The action's name in the key table, for the reader.", "type": "string"}
MONSTER_DEFS = {
    "species_id": MONSTER_ID,
    "monster_spheres": {
        "description": "A species' spheres; each list given replaces what its script sets for it (its AI's too), one left out keeps the script's.",
        "type": "object",
        "properties": {
            "attacks": {"description": "Spheres (or capsules) it hits with, at most 16.", "type": "array", "maxItems": 16, "items": {
                "type": "object",
                "properties": {
                    "action": MONSTER_ACTION, "name": MONSTER_NAME,
                    "after": {**MONSTER_FRAME, "description": "It's live just after this frame of the action..."},
                    "until": {**MONSTER_FRAME, "description": "...and short of this one."},
                    "point": MONSTER_POINT, "capsule": MONSTER_CAPSULE, "radius": MONSTER_RADIUS,
                    "damage": {"description": "Its damage (twice as much while the monster is angry).", "type": "integer", "minimum": 0, "maximum": 1000000},
                    "flags": {"description": "What its hit does besides damage, the game's bits (0 if left out).", "type": "integer", "minimum": 0, "maximum": 2147483647},
                    "kind": {"description": "The game's kind of hit (0 if left out); 3 throws the player.", "type": "integer", "minimum": 0, "maximum": 255},
                    "angle": {"description": "Kind 3's throw, in degrees from the monster's facing; 0 (if left out) away from it.", "type": "number", "minimum": -360, "maximum": 360},
                    "poise": {"description": "Poise damage each of its hits deals (0 if left out; combat/hits.hpp).", "type": "number", "minimum": 0, "maximum": 1000},
                    "stamina": {"description": "Stamina damage each of its hits deals to a guard (0 if left out).", "type": "number", "minimum": 0, "maximum": 1000},
                },
                "required": ["action", "after", "until", "radius", "damage"],
                **MONSTER_SHAPE,
                "additionalProperties": False,
            }},
            "body": {"description": "Spheres (or capsules) it's hit on, at most 16.", "type": "array", "maxItems": 16, "items": {
                "type": "object",
                "properties": {
                    "point": MONSTER_POINT, "capsule": MONSTER_CAPSULE, "radius": MONSTER_RADIUS, "action": MONSTER_ACTION, "name": MONSTER_NAME,
                    "after": {**MONSTER_FRAME, "description": "With action: it's hit on just after this frame of the action..."},
                    "to": {**MONSTER_FRAME, "description": "...to this one, included. Without them it's always hit on."},
                    "damage_taken": {"description": "Percent of each character's damage it takes (100 if left out).", "type": "object",
                                     "propertyNames": {"enum": ["toan", "xiao", "goro", "ruby", "ungaga", "osmond"]},
                                     "additionalProperties": {"type": "integer", "minimum": 0, "maximum": 100000}},
                },
                "required": ["radius"],
                **MONSTER_SHAPE,
                "dependentRequired": {"action": ["after", "to"], "after": ["action", "to"], "to": ["action", "after"]},
                "additionalProperties": False,
            }},
            "guard": {"description": "Frames it blocks on, at most 3.", "type": "array", "maxItems": 3, "items": {
                "type": "object",
                "properties": {
                    "action": MONSTER_ACTION, "name": MONSTER_NAME,
                    "from": {"description": "Its first frame of the action, included (whole frames).", "type": "integer", "minimum": -100000, "maximum": 100000},
                    "to": {"description": "Its last, included.", "type": "integer", "minimum": -100000, "maximum": 100000},
                },
                "required": ["action", "from", "to"],
                "additionalProperties": False,
            }},
            "move": {"description": "Spheres that keep the player out, at most 12 (spheres only).", "type": "array", "maxItems": 12, "items": {
                "type": "object", "properties": {"point": MONSTER_POINT, "radius": MONSTER_RADIUS}, "required": ["point", "radius"], "additionalProperties": False,
            }},
        },
        "additionalProperties": False,
    },
}
add(gameplay(
    "combat_monsters", "Noktus monsters' combat spheres",
    "gameplay/combat/monsters.json: the spheres species hit with, are hit on, block with and keep the player out with, in place of their scripts' (combat::monsters::LoadMonsters). Every pack's is read, the lowest priority's first, a species a later pack gives otherwise replacing it, said as a conflict. darkcloud --export-monster-combat FILE writes the game's own from the disc's scripts.",
    {"monsters": {"description": "Species by their IDs.", "type": "object", "propertyNames": {"$ref": "#/$defs/species_id"},
                  "additionalProperties": {"$ref": "#/$defs/monster_spheres"}}},
    ["monsters"], defs=MONSTER_DEFS,
))

def obj(properties, required, description=""):
    schema = {"type": "object", "properties": properties, "required": required, "additionalProperties": False}
    if description:
        schema["description"] = description
    return schema


CONDITIONS = {
    "at_stage": {"$ref": "#/$defs/stage_name", "description": "The quest is at this stage."},
    "at_stages": {"description": "The quest is at one of these stages.", "type": "array", "items": {"$ref": "#/$defs/stage_name"}},
    "has_item": {"description": "The player carries the item (count, 1 if left out).", "anyOf": [{"$ref": "#/$defs/item_id"}, obj({"item": {"$ref": "#/$defs/item_id"}, "count": INT32}, ["item"])]},
    "has_item_with": {"description": "Items with the trait between them (count, 1 if left out).", "anyOf": [{"$ref": "#/$defs/trait"}, obj({"trait": {"$ref": "#/$defs/trait"}, "count": INT32}, ["trait"])]},
    "has_money": {**INT32, "description": "The player has this much money."},
    "floor_reached": {**obj({"dungeon": {"$ref": "#/$defs/dungeon"}, "floor": {**INT32, "description": "0 if left out."}}, ["dungeon"]), "description": "The floor has been reached."},
    "dungeon_started": {"$ref": "#/$defs/dungeon", "description": "The dungeon has been entered."},
    "game_flag": {**INT32, "description": "The game flag is set."},
    "game_number_at_least": obj({"slot": INT32, "value": INT32}, ["slot", "value"]),
    "map_flag": obj({"map": INT32, "flag": INT32}, ["map", "flag"]),
    "part_placed": obj({"town": {"$ref": "#/$defs/town"}, "part": INT32}, ["town", "part"]),
    "part_complete": obj({"town": {"$ref": "#/$defs/town"}, "part": INT32}, ["town", "part"]),
    "event_done": obj({"town": {"$ref": "#/$defs/town"}, "part": INT32}, ["town", "part"]),
    "request_met": obj({"town": {"$ref": "#/$defs/town"}, "request": INT32}, ["town", "request"]),
    "villager_home": obj({"town": {"$ref": "#/$defs/town"}, "villager": INT32}, ["town", "villager"]),
    "party_member": {"description": "The character is in the party: a name or 0 to 5.", "anyOf": [{"enum": CHARACTERS}, {"type": "integer", "minimum": 0, "maximum": 5}]},
    "var_at_least": obj({"var": {"type": "string"}, "value": INT32}, ["var", "value"]),
    "caught_a_fish": {"description": "The player has caught a fish in this save. Must be true.", "const": True},
    "pack_loaded": {"description": "A pack is loaded, by its manifest's id (else its folder's name); known as the documents are read.", "type": "string", "minLength": 1},
    "party_size_at_least": {"description": "At least this many have joined the party, 1 to 6.", "type": "integer", "minimum": 1, "maximum": 6},
    "in_dungeon": {"description": "The dungeon being played is this one, or one of these.", "anyOf": [{"$ref": "#/$defs/dungeon"}, {"type": "array", "items": {"$ref": "#/$defs/dungeon"}, "minItems": 1}]},
    "floor_between": {**obj({"from": {"type": "integer", "minimum": 1}, "to": {"type": "integer", "minimum": 1}}, ["from", "to"]), "description": "A floor from `from` to `to`, counted from 1 as the floor select counts them, is being played."},
    "all": {"description": "Every condition holds.", "type": "array", "items": {"$ref": "#/$defs/condition"}},
    "any": {"description": "One condition holds.", "type": "array", "items": {"$ref": "#/$defs/condition"}},
    "not": {"$ref": "#/$defs/condition", "description": "The condition does not hold."},
}

# A quest's own conditions, which another kind's document can't name (quest::ParseWorldCondition).
QUEST_ONLY = ("at_stage", "at_stages", "var_at_least")
# The quests' conditions for another kind's document (docs/DOCUMENTS.md, "Conditions"), checked as the game reads it.
WORLD_DEFS = {
    "trait": {"description": "An item trait (Parser::ParseCondition), or a tag of items (#namespace:name), its items counted together.",
              "anyOf": [{"enum": ["fish", "bait", "rod", "key_item", "quest_item", "dungeon_key"]}, {"$ref": "#/$defs/tag_ref"}]},
    "world_condition": {
        "description": "A condition in the quests' vocabulary but a quest's own (at_stage, at_stages, var_at_least): an object with one member (quest::ParseWorldCondition).",
        "type": "object", "minProperties": 1, "maxProperties": 1, "additionalProperties": False,
        "properties": {name: ({**value, "items": {"$ref": "#/$defs/world_condition"}} if name in ("all", "any") else
                              {"$ref": "#/$defs/world_condition", "description": value["description"]} if name == "not" else value)
                       for name, value in CONDITIONS.items() if name not in QUEST_ONLY},
    },
}


# ---- dungeon_loot (port/src/dungeon/loot.cpp) ----

ITEM_LIST = {"type": "array", "items": {"$ref": "#/$defs/item_or_tag"}}
LOOT_DEFS = {
    **WORLD_DEFS,
    "chest_entry": {"description": "An item's ID or a tag of items; or {\"item\": ..., \"when\": ...}, drawn only while its condition holds, checked as the box draws (docs/DUNGEON.md, \"Loot\"; dungeon::Holds).",
                    "anyOf": [{"$ref": "#/$defs/item_or_tag"},
                              {"type": "object", "properties": {"item": {"$ref": "#/$defs/item_or_tag"}, "when": {"$ref": "#/$defs/world_condition"}},
                               "required": ["item", "when"], "additionalProperties": False}]},
    "chests": {
        "description": "The lists a treasure box draws from, at most 4 (Reader::Chests). A floor's own list wins over its half's.",
        "type": "array",
        "maxItems": 4,
        "items": {
            "type": "object",
            "properties": {
                "floor": {"description": "\"lower\" (before floorNum's midpoint), \"upper\" (from it on), or a floor counted from 1, below 255.", "anyOf": [{"enum": ["lower", "upper"]}, {"type": "integer", "minimum": 1, "maximum": 254}]},
                "items": {"type": "array", "items": {"$ref": "#/$defs/chest_entry"}, "description": "Item IDs, at most 128. An ID no loaded item has is reported and left out.", "maxItems": 128},
            },
            "required": ["floor", "items"],
            "additionalProperties": False,
        },
    },
    "offers": {
        "description": "The clown's two offers, each a list of 1 to 64 item IDs (Reader::Clown); IDs no item has are dropped before the count.",
        "type": "array",
        "minItems": 2,
        "maxItems": 2,
        "items": {**ITEM_LIST, "minItems": 1, "maxItems": 64},
    },
    "clown": {
        "description": "The clown's offers for each half of the dungeon.",
        "type": "object",
        "properties": {"lower": {"$ref": "#/$defs/offers"}, "upper": {"$ref": "#/$defs/offers"}},
        "required": ["lower", "upper"],
        "additionalProperties": False,
    },
    "patch_chests": {
        "description": "A patch's box lists: a list of them replaces them all (as a full document's); an object keyed \"lower\", \"upper\" or a floor's number changes only the lists it names, each replaced or added to and taken from. A floor without its own list draws from its half's, so one added to or taken from starts as a copy of its half's (the halves changed first); at most 4 lists, 128 items each (Reader::PatchChests).",
        "anyOf": [
            {"$ref": "#/$defs/chests"},
            {"type": "object", "propertyNames": {"description": "\"lower\", \"upper\" or a floor from 1 to 254 (Reader::ChestFloor).", "pattern": "^(lower|upper|[1-9][0-9]?|1[0-9]{2}|2[0-4][0-9]|25[0-4])$"},
             "additionalProperties": list_edit({"$ref": "#/$defs/chest_entry"}, "The floor's list, at most 128 items.", 128, remove={"$ref": "#/$defs/item_or_tag"})},
        ],
    },
    "patch_clown": {
        "description": "A patch's clown offers: only the halves it names, each its two offers, each replaced or added to and taken from, ending with 1 to 64 items (Reader::PatchClown).",
        "type": "object",
        "properties": {half: {"type": "array", "minItems": 2, "maxItems": 2, "items": list_edit({"$ref": "#/$defs/item_or_tag"}, "An offer's list.", 64, 1)} for half in ("lower", "upper")},
        "additionalProperties": False,
    },
    "turned_down": {
        "description": "Each item's chance out of 100 of being drawn and put back; an item left out is never turned down (Reader::TurnedDown). A full document replaces the dungeon's; a patch adds to and changes them.",
        "type": "object",
        "propertyNames": {"$ref": "#/$defs/item_id"},
        "additionalProperties": {"type": "integer", "minimum": 0, "maximum": 100},
    },
}
for patch in (False, True):
    chests = "#/$defs/patch_chests" if patch else "#/$defs/chests"
    clown = "#/$defs/patch_clown" if patch else "#/$defs/clown"
    fields = {
        "dungeon": {"$ref": "#/$defs/dungeon"},
        "turned_down": {"$ref": "#/$defs/turned_down"},
        "chests": {"$ref": chests},
        "back_floor_chests": {"$ref": chests},
        "clown": {"$ref": clown},
        "back_floor_clown": {"$ref": clown},
    }
    row = {"type": "object", "properties": fields, "required": ["dungeon"] if patch else list(fields), "additionalProperties": False}
    name = "dungeon_loot_patch" if patch else "dungeon_loot"
    if patch:
        description = "gameplay/dungeon/loot.patch.json: changes some dungeons' loot. Each pack's patch applies over loot.json, the lowest priority's first; a row names a dungeon and the fields it changes (dungeon::LoadLoot). One that cannot be used is left out whole; replacing what another pack changed is said, a conflict in the mod report."
        dungeons = {"type": "array", "items": row}
    else:
        description = "gameplay/dungeon/loot.json: what treasure boxes and the clown give in each dungeon (dungeon::LoadLoot). Every dungeon, vanilla:divine_beast_cave to vanilla:demon_shaft, once, with every field."
        dungeons = {"type": "array", "items": row, "minItems": 7, "maxItems": 7}
    add(gameplay(name, f"Noktus {name}", description, {"dungeons": dungeons}, ["dungeons"], LOOT_DEFS))

# ---- shops (port/src/shop/stock.cpp, docs/SHOPS.md) ----

# The game's shops and keepers, from the shipped stock (shop::ExportStock).
_SHOPS = json.loads((PORT / "gameplay/shops/stock.json").read_text())["shops"]
SHOP_IDS = [shop["shop"] for shop in _SHOPS]
SHOP_KEEPERS = sorted({shop["keeper"] for shop in _SHOPS})
SHOP_DEFS = {
    **WORLD_DEFS,
    "shop_entry": {"description": "An item's ID or a tag of items; or {\"item\": ..., \"when\", \"price\", \"once\"}: sold only while its condition holds, "
                                  "checked as the shop opens and after each deal; at its own buying price in this shop (every cell of that item, the first entry giving one); and, with once, only while the party doesn't carry it "
                                  "(a quest's has_item) (docs/SHOPS.md; shop::Reader::Entry).",
                   "anyOf": [{"$ref": "#/$defs/item_or_tag"},
                             {"type": "object", "properties": {"item": {"$ref": "#/$defs/item_or_tag"}, "when": {"$ref": "#/$defs/world_condition"},
                                                               "price": {"type": "integer", "minimum": 0, "maximum": 32767}, "once": {"type": "boolean"}},
                              "required": ["item"], "additionalProperties": False}]},
    "shop_items": {"description": "What the shop sells, in order, at most 60 with the packs' additions; past retail's 20 the shop board grows. Repeats are kept.",
                   "type": "array", "items": {"$ref": "#/$defs/shop_entry"}, "maxItems": 60},
}
add(gameplay("shop_stock", "Noktus shop_stock",
             "gameplay/shops/stock.json: what each of the game's eighteen item shops sells (shop::LoadStock). Every shop, shop_no 0 to 17, once; the town "
             "scripts choose a shop by its number.",
             {"shops": {"type": "array", "minItems": 18, "maxItems": 18, "items": {
                 "type": "object",
                 "properties": {"shop": {"enum": SHOP_IDS}, "shop_no": {"type": "integer", "minimum": 0, "maximum": 17}, "keeper": {"enum": SHOP_KEEPERS},
                                "items": {"$ref": "#/$defs/shop_items"}},
                 "required": ["shop_no", "items"], "additionalProperties": False,
                 # A shop's ID and keeper are its number's (Reader::Full).
                 "allOf": [{"if": {"properties": {"shop_no": {"const": shop["shop_no"]}}, "required": ["shop_no"]},
                            "then": {"properties": {"shop": {"const": shop["shop"]}, "keeper": {"const": shop["keeper"]}}}} for shop in _SHOPS]}}},
             ["shops"], SHOP_DEFS))
add(gameplay("shop_patch", "Noktus shop_patch",
             "gameplay/shops/shops.patch.json: changes what shops sell (shop::LoadStock), Jeffie's shop_patch in Noktus's rows. Each pack's patch applies "
             "over stock.json, the lowest priority's first; a row names a shop (by ID or number) or a keeper (every list of theirs), and its items: a list "
             "replaces the goods, keeping the packs' additions; add puts entries after the goods, never a conflict; remove takes every copy of the items it "
             "names, additions too. A pack's own shop ID no shop has makes that shop, given its items as a list. One that cannot be used is left out whole; "
             "replacing what another pack replaced or took from is said, a conflict in the mod report.",
             {"shops": {"type": "array", "items": {
                 "type": "object",
                 "properties": {"shop": {"description": "A shop's ID or number; or, with items as a list, a new shop's ID outside vanilla:.",
                                         "anyOf": [{"enum": SHOP_IDS}, {"type": "integer", "minimum": 0, "maximum": 17}, {"$ref": "#/$defs/custom_id"}]},
                                "keeper": {"enum": SHOP_KEEPERS},
                                "items": list_edit({"$ref": "#/$defs/shop_entry"}, "The shop's goods, at most 60 with the additions.", 60, remove={"$ref": "#/$defs/item_or_tag"})},
                 "required": ["items"],
                 "oneOf": [{"required": ["shop"]}, {"required": ["keeper"]}],
                 "additionalProperties": False}}},
             ["shops"], SHOP_DEFS))

# ---- enemies (port/src/enemies/floors.cpp, docs/ENEMIES.md) ----

ENEMY_DEFS = {
    "species_id": {**MONSTER_ID, "description": MONSTER_ID["description"] + " The game reports an ID no species has and leaves it out of its list."},
    "species_or_tag": {"description": "A species' ID, or a tag of monsters (#namespace:name) for each of its species, in its order.", "anyOf": [{"$ref": "#/$defs/species_id"}, {"$ref": "#/$defs/tag_ref"}]},
    "floor_species": {"description": "The species a floor lays out, at most nine (the kinds a floor loads), a tag's counted as its members. A story floor's script places monsters by their place in the list, so keep its length and order there.", "type": "array", "maxItems": 9, "items": {"$ref": "#/$defs/species_or_tag"}},
}
ENEMY_DUNGEON = {"$ref": "#/$defs/dungeon"}
_side = {"description": "Every floor of the dungeon, in order, each its list (Reader::Side): " + ", ".join(map(str, V["enemy_floors"])) + " floors by dungeon.", "type": "array", "items": {"$ref": "#/$defs/floor_species"}}
_row = {"type": "object", "properties": {"dungeon": ENEMY_DUNGEON, "floors": _side, "back_floors": _side}, "required": ["dungeon", "floors", "back_floors"], "additionalProperties": False}
add(gameplay("enemy_floors", "Noktus enemy_floors", "gameplay/enemies/floors.json: each dungeon's floor lists, front and back (enemies::LoadFloors). Every dungeon, vanilla:divine_beast_cave to vanilla:demon_shaft, once. docs/ENEMIES.md.",
             {"dungeons": {"type": "array", "items": _row, "minItems": 7, "maxItems": 7}}, ["dungeons"], ENEMY_DEFS))
_patch_side = {"description": "Floor numbers from 1 to the dungeon's count, each to its list, replaced, or added to and taken from (a species already there isn't added again); at most nine after (Reader::PatchSide).", "type": "object", "propertyNames": {"pattern": "^[1-9][0-9]*$"},
               "additionalProperties": list_edit({"$ref": "#/$defs/species_or_tag"}, "The floor's species.", 9)}
_patch_row = {"type": "object", "properties": {"dungeon": ENEMY_DUNGEON, "floors": _patch_side, "back_floors": _patch_side}, "required": ["dungeon"], "additionalProperties": False}
add(gameplay("enemy_floors_patch", "Noktus enemy_floors_patch", "gameplay/enemies/floors.patch.json: changes some floors' monsters. Each pack's patch applies over floors.json, the lowest priority's first, whole or not at all (enemies::LoadFloors); replacing a floor's list another pack changed is said, a conflict in the mod report. docs/ENEMIES.md.",
             {"dungeons": {"type": "array", "items": _patch_row}}, ["dungeons"], ENEMY_DEFS))

# ---- species' stats (port/src/enemies/stats.cpp, docs/ENEMIES.md "Stats") ----

_whole = lambda description, least, most: {"description": description, "type": "integer", "minimum": least, "maximum": most}
_STAT_ITEM = {"anyOf": [{"$ref": "#/$defs/item_id"}, {"type": "null"}]}
_ELEMENTS = ["fire", "ice", "thunder", "wind", "holy"]
_CHARACTERS = ["toan", "xiao", "goro", "ruby", "ungaga", "osmond"]


_POISE = {
    "description": "Its poise (combat/poise.hpp, docs/COMBAT_FRAMEWORK.md \"Poise\"), which no species has as compiled: a meter its hits' poise damage empties, "
                   "and what a hit and a break make it do. A patch sets the fields it names over what earlier packs gave; the result needs its meter.",
    "type": "object",
    "properties": {
        "meter": {"description": "The meter's size.", "type": "number", "exclusiveMinimum": 0, "maximum": 1000},
        "flinch": {"description": "Which hits run its hit handler: every (retail), heavy (poise damage of the rules' heavy_poise or more), never.", "enum": ["every", "heavy", "never"]},
        "break": {"description": "What it does as its meter breaks: down (a knockdown, a stagger for a model that can't fall; the default), stagger, none (judged as its flinch says).", "enum": ["down", "stagger", "none"]},
        "immunity": {"description": "Steps of immunity a hit gives when its handler doesn't run (8 if left out).", "type": "integer", "minimum": 0, "maximum": 600},
        "damage_bonus": {"description": "Damage taken while downed or staggered, in place of the rules'; null for the rules'.", "anyOf": [{"type": "number", "minimum": 0, "maximum": 100}, {"type": "null"}]},
        "down": {"description": "Its down's frames, to fit it to the rules' down_seconds: where damage_2 reaches the ground and lies still, where get_up is upright; null for none (played whole).",
                 "anyOf": [{"type": "object", "properties": {k: {"type": "integer", "minimum": 0, "maximum": 100000} for k in ("ground", "still", "upright")},
                            "required": ["ground", "still", "upright"], "additionalProperties": False}, {"type": "null"}]},
    },
    "additionalProperties": False,
    "minProperties": 1,
}


def _stats(whole):
    named = lambda description, names, least, most: {"description": description, "type": "object",
                                                     "properties": {name: {"type": "integer", "minimum": least, "maximum": most} for name in names},
                                                     "additionalProperties": False, **({"required": names} if whole else {"minProperties": 1})}
    fields = {
        "max_hp": _whole("Life at full health.", 1, 9999999),
        "defense": _whole("Taken off each hit's damage.", 0, 32767),
        "hardness": _whole("Wear the monster puts on the weapon that hits it.", 0, 32767),
        "exp": _whole("Experience the weapon that defeats it gains.", 0, 32767),
        "money": _whole("The least money it drops.", 0, 65535),
        "money_chance": _whole("Percentage chance it drops money.", 0, 100),
        "steal_item": {"description": "What a stealing hit takes from it: an item's ID, or null for none.", **_STAT_ITEM},
        "rare_item": {"description": "What it sometimes drops in place of a key: an item's ID, null for none, or 0, the game's empty item, which takes the drop's place and drops nothing.",
                      "anyOf": [*_STAT_ITEM["anyOf"], {"const": 0}]},
        "drops": {"description": "Whether it can drop a key, an attachment or money.", "type": "boolean"},
        "status_chance": _whole("Percentage chance a status hit on it takes hold.", 0, 100),
        "item_damage_rate": _whole("Percentage of damage it takes from hits no character owns (bombs, thrown items).", 0, 1000),
        "family": {"description": "Its family: which buster hits it harder, which slayer attachment it drops, which shots aimed at one family hurt it. Only the mimics are mimic, and they stay so (it hides them in chests).", "enum": ["dino", "undead", "sea", "stone", "plant", "beast", "sky", "metal", "mimic", "mage"]},
        "element_damage": named("Percentage of each element's damage it takes (0 or below: none, as the Ice Queen's ice); the strongest past fire is the elemental attachment it may drop.", _ELEMENTS, -1000, 1000),
        "damage_taken": named("Percentage of each character's damage it takes (a body sphere of combat/monsters.json may say otherwise).", _CHARACTERS, 0, 1000),
        "knockback": {"description": "Scale of each hit's knockback on it.", "type": "number", "minimum": 0, "maximum": 100},
    }
    required = list(fields)
    fields["poise"] = {**_POISE, "required": ["meter"]} if whole else {"anyOf": [_POISE, {"type": "null"}], "description": _POISE["description"] + " null takes it away."}
    return {"type": "object", "properties": fields, "additionalProperties": False, **({"required": required} if whole else {"minProperties": 1})}


STAT_DEFS = {**ENEMY_DEFS, "species_stats": _stats(True), "species_stats_patch": _stats(False),
             "species_id": {"type": "string", "enum": V["monsters"], "description": "A retail species' ID (enemies/species.cpp), such as vanilla:cave_bat (a custom species' stats are its own document's). An ID no species has refuses the whole document or patch."}}
add(gameplay("enemy_species", "Noktus enemy_species", "gameplay/enemies/species.json: every species' stats (enemies::LoadSpeciesStats), each with every field; a species' model, script and kind stay as compiled. docs/ENEMIES.md.",
             {"species": {"type": "object", "propertyNames": {"$ref": "#/$defs/species_id"}, "additionalProperties": {"$ref": "#/$defs/species_stats"}}}, ["species"], STAT_DEFS))
add(gameplay("enemy_species_patch", "Noktus enemy_species_patch", "gameplay/enemies/species.patch.json: changes some species' stats, the fields named. Each pack's patch applies over species.json, the lowest priority's first, whole or not at all (enemies::LoadSpeciesStats); setting a stat another pack set is said, a conflict in the mod report. docs/ENEMIES.md.",
             {"species": {"type": "object", "propertyNames": {"$ref": "#/$defs/species_id"}, "additionalProperties": {"$ref": "#/$defs/species_stats_patch"}}}, ["species"], STAT_DEFS))

add(gameplay(
    "enemy", "Noktus custom monster species",
    "gameplay/enemies/custom/<namespace>.<name>.json: a monster species of a pack's own (enemies::LoadCustomSpecies, docs/ENEMIES.md \"Custom species\"). "
    "It is its base in all it doesn't state: model, script, kind, motions, spheres and every stat left out. Custom species take entries past retail's 167 in ID order. "
    "A document that cannot be read is left out; a field this version doesn't read is reported.",
    {
        "id": {"description": "Its ID, namespace:name, not vanilla:. The file must be named for it, ':' as '.'.", "type": "string", "pattern": "^(?!vanilla:)[a-z0-9_]+:[a-z0-9_]+$"},
        "base": {"description": "The retail species whose model, script, kind, motions and spheres it plays with; not a boss nor a boss's part or effect, which need their own floor (the game refuses them, and they aren't listed).",
                 "type": "string", "enum": V["monster_bases"]},
        "stats": {**_stats(False), "minProperties": 0, "properties": {**_stats(False)["properties"], "poise": {"anyOf": [{**_POISE, "required": ["meter"]}, {"type": "null"}], "description": _POISE["description"] + " A custom species' replaces its base's whole, so it needs its meter; null for none."}},
                  "description": "Its stats over its base's (its base's as the species documents and patches leave them), the species document's fields, each optional. poise given replaces its base's whole (with its meter), null for none; left out, its base's."},
        "model": {"$ref": "#/$defs/model_file", "description": "A pack's glTF drawn as its body on its base's frames: export the base's model, keep its node names, change the mesh. Left out, its base's model."},
        "elite_of": {**MONSTER_ID, "description": "Makes it an elite of this species (docs/ENEMIES.md \"Elites\"): a floor listing that species loads it too, while there's room among its nine kinds, and each of that species' spawns there may be it instead, by chance. Not itself, nor a boss (whose floor's script places it); an ID no loaded species has leaves it an ordinary species, said. It counts toward the floor's model arena as any kind. " + MONSTER_ID["description"]},
        "chance": {"description": "With elite_of: the percentage of that species' spawns it takes the place of, 1 to 100. A species' elites roll once together, in ID order, their chances added.", "type": "integer", "minimum": 1, "maximum": 100},
        "text": {"description": "Its name by language file, at least one: shown on locking on and in the bestiary; en_gb, then en_us, then the first given where a language has none.",
                 "type": "object", "propertyNames": {"$ref": "#/$defs/language"}, "minProperties": 1,
                 "additionalProperties": {"type": "object", "properties": {"name": {"type": "string", "minLength": 1, "maxLength": 19,
                                                                                    "description": "1 to 19 characters: the lock-on window shows no name of 20 or more."}},
                                          "required": ["name"], "additionalProperties": False}},
    },
    ["id", "base", "text"], STAT_DEFS, {"dependentRequired": {"elite_of": ["chance"], "chance": ["elite_of"]}},
))

# ---- combat rules (port/src/combat/poise.cpp, docs/COMBAT_FRAMEWORK.md "Poise") ----

_rule = lambda description, least, most: {"description": description, "type": "number", "minimum": least, "maximum": most}
add(gameplay("combat_rules", "Noktus combat_rules", "gameplay/combat/rules.json: what every enemy with poise shares, and the player's perfect guard (combat::LoadRules); each field left out takes its default. "
             "Every pack's applies over the defaults, the lowest priority's first, whole or not at all; two setting a field are a conflict. docs/COMBAT_FRAMEWORK.md.",
             {"heavy_poise": _rule("A heavy hit's poise damage, at least: what flinch heavy runs the hit handler for (15).", 0, 1000),
              "regen_pause": _rule("Seconds without regen after a hit, per point of the meter's size (1/13).", 0, 60),
              "regen_rate": _rule("Poise regained a second after the pause (13).", 0, 10000),
              "down_damage": _rule("What damage is multiplied by while downed (1.5).", 0, 100),
              "stagger_damage": _rule("What damage is multiplied by while staggered (1.3).", 0, 100),
              "down_seconds": _rule("A down's length, where the species' down frames let it be fitted (2).", 0.1, 60),
              "thrown_poise": _rule("Poise damage a thrown item deals (0).", 0, 1000),
              "blast_poise": _rule("A bomb's blast's (0).", 0, 1000),
              "trap_poise": _rule("A trap's (0).", 0, 1000),
              "perfect_guard": _rule("Seconds after the player's guard begins to rise that a guarded hit is a perfect guard: vanilla:combat.player_damage's guard_timing perfect (0: none).", 0, 5)}, []))

# ---- fishing (port/src/fishing/host.cpp, stages.cpp) ----

FISH_DEFS = {
    "model_path": {
        "description": "The fish's model, a path in the data: lower-case letters, digits, _, / and ., not starting with / and without .. (fishing ValidModel).",
        "type": "string",
        "pattern": "^(?!/)(?!.*\\.\\.)[a-z0-9_/.]+$",
    },
    "affinity": {
        "description": "Baits the species likes, by item ID. A bait left out is liked at its default_affinity (0 for retail's). Each bait once; it must be an item with the Bait trait (fishing::ParseFish).",
        "type": "array",
        "items": {
            "type": "object",
            "properties": {
                "bait": {"$ref": "#/$defs/item_id"},
                "affinity": {"description": "0 to 2: a fish notices it at liking x 0.3 and takes it at x 0.5, so 2 is the most that means anything.", "type": "number", "minimum": 0, "maximum": 2},
            },
            "required": ["bait", "affinity"],
            "additionalProperties": False,
        },
    },
    "fight_settings": {
        "description": "What fight stages read about the species, or null (fishing::ParseFish).",
        "anyOf": [
            {"type": "object", "properties": {"pull": {"description": "Its pull in the tension fight, above 0 and at most 10. 1 if left out.", "type": "number", "exclusiveMinimum": 0, "maximum": 10, "default": 1}}, "additionalProperties": False},
            {"type": "null"},
        ],
    },
}
FISH_COMMON = {
    "model": {"$ref": "#/$defs/model_path"},
    "model_size": {"description": "Model scale, above 0.", "type": "number", "exclusiveMinimum": 0},
    "min_size": {"description": "The kind's usual size, above 0, the centre of the size roll.", "type": "number", "exclusiveMinimum": 0},
    "max_size": {"description": "Largest size, above min_size.", "type": "number", "exclusiveMinimum": 0},
    "min_fp": {"description": "Fish points at min_size, 0 or more.", "type": "integer", "minimum": 0, "maximum": 2147483647},
    "max_fp": {"description": "Fish points at max_size, 0 or more.", "type": "integer", "minimum": 0, "maximum": 2147483647},
    "food_affinity": {"$ref": "#/$defs/affinity"},
    "item": {"description": "The item a kept catch becomes (the keep outcome), an item's ID, or null.", "anyOf": [{"$ref": "#/$defs/item_id"}, {"type": "null"}]},
    "fight": {"$ref": "#/$defs/fight_settings"},
}
fish_row = {
    "type": "object",
    "properties": {
        "fish_kind": {"description": f"Retail's kind, 0 to {V['fish_kinds'] - 1}; each once.", "type": "integer", "minimum": 0, "maximum": V["fish_kinds"] - 1},
        "id": {"description": "Must be vanilla:fish_<fish_kind> (fishing::ParseSpecies).", "enum": V["species"]},
        "name_msg": {"description": "Message number of its name, 0 to 32767.", "type": "integer", "minimum": 0, "maximum": 32767},
        "mardan_garayan": {"description": "Counts a catch toward the Mardan Garayan (retail: kinds 5 and 17).", "type": "boolean"},
        **FISH_COMMON,
    },
    "required": ["fish_kind", "id", "name_msg", "model", "model_size", "min_size", "max_size", "min_fp", "max_fp", "food_affinity", "mardan_garayan"],
    "additionalProperties": False,
}
add(gameplay(
    "fish", "Noktus fish species",
    "gameplay/fishing/fish.json: retail's 18 fish kinds (fishing::ParseSpecies). Every kind once; the first usable document wins whole. Fields the reader does not know are reported.",
    {"fish": {"type": "array", "items": fish_row, "minItems": V["fish_kinds"], "maxItems": V["fish_kinds"]}}, ["fish"], FISH_DEFS,
))
add(gameplay(
    "fish_species", "Noktus custom fish species",
    "gameplay/fishing/species/<namespace>.<name>.json: a species of a pack's own (fishing::ParseCustomSpecies). Custom species get kinds from 256 in ID order.",
    {
        "id": {"$ref": "#/$defs/custom_id", "description": "The species' ID; the file must be named for it, ':' as '.'."},
        "mardan_garayan": {"description": "Counts toward the Mardan Garayan. False if left out.", "type": "boolean", "default": False},
        "text": {
            "description": "The name by language file, at least one; falls back to en_gb, en_us, then the first given (fishing::SpeciesName).",
            "type": "object",
            "propertyNames": {"$ref": "#/$defs/language"},
            "minProperties": 1,
            "additionalProperties": {"type": "object", "properties": {"name": {"type": "string", "minLength": 1}}, "required": ["name"], "additionalProperties": False},
        },
        **FISH_COMMON,
    },
    ["id", "model", "model_size", "min_size", "max_size", "min_fp", "max_fp", "food_affinity", "text"], FISH_DEFS,
))

WEIGHTS = {
    "description": "Fish drawn by weight, at least one (fishing/stages.cpp ParseWeights).",
    "type": "array",
    "minItems": 1,
    "items": {
        "type": "object",
        "properties": {"fish": {"$ref": "#/$defs/species_id"}, "weight": {"description": "Above 0.", "type": "number", "exclusiveMinimum": 0}},
        "required": ["fish", "weight"],
        "additionalProperties": False,
    },
}


def stage_chain(kind, stages, other):
    """A stage object: its settings by its "stage" name, as fishing/framework.cpp Make picks the factory."""
    chain = {"errorMessage": f"No {kind} stage is called that (stages: {', '.join(stages)}).", "properties": {"stage": {"enum": list(stages)}}}
    for name in reversed(list(stages)):
        chain = {"if": {"properties": {"stage": {"const": name}}, "required": ["stage"]}, "then": stages[name], "else": chain}
    return {"description": other, "type": "object", "required": ["stage"], "properties": {"stage": {"description": "The stage's name.", "enum": list(stages)}}, "allOf": [chain]}


def settings(properties, required, description):
    return {"description": description, "type": "object", "properties": {"stage": {"type": "string"}, **properties}, "required": ["stage", *required], "additionalProperties": False}


STAGE_DEFS = {
    "weights": WEIGHTS,
    "spawn": stage_chain("spawn", {
        "retail": settings({
            "fish": {"$ref": "#/$defs/weights"},
            "rare": {
                "description": "The rare table, drawn from one time in the time of day's interval (RetailSpawn).",
                "type": "object",
                "properties": {
                    "interval": {"type": "object", "properties": {t: {"type": "integer", "minimum": 1, "maximum": 1000000} for t in ("day", "evening", "night", "morning")}, "required": ["day", "evening", "night", "morning"], "additionalProperties": False},
                    "fish": {"$ref": "#/$defs/weights"},
                },
                "required": ["interval", "fish"],
                "additionalProperties": False,
            },
        }, ["fish"], "Retail's spawn: each fish by weight from fish, or from rare one time in the interval (RetailSpawn)."),
    }, "The stage that chooses the place's fish."),
    "bite": stage_chain("bite", {
        "retail": settings({
            "hook_ticks": {"$ref": "#/$defs/span", "description": "How long a fish holds the hook: the fewest and the most ticks."},
            "lose_bait_early": {"$ref": "#/$defs/chance", "description": "Chance Cross on a nibble loses the bait."},
            "lose_bait_escaped": {"$ref": "#/$defs/chance", "description": "Chance a fish that lets go takes the bait."},
        }, ["hook_ticks", "lose_bait_early", "lose_bait_escaped"], "Retail's bite (RetailBite)."),
        "brisk": settings({
            "wait": {"$ref": "#/$defs/span", "description": "Ticks the chosen fish takes to come."},
            "retry": {"$ref": "#/$defs/ticks", "description": "Ticks before another roll when nothing came."},
            "nothing": {"description": "Weight of nothing coming, 0 or more.", "type": "number", "minimum": 0},
            "nibble": {"type": "object", "properties": {k: {"$ref": "#/$defs/span"} for k in ("low", "normal", "high")}, "required": ["low", "normal", "high"], "additionalProperties": False, "description": "Nibble ticks by the fish's liking."},
            "window": {"$ref": "#/$defs/span", "description": "Ticks the fish holds the hook."},
            "lose_bait_early": {"$ref": "#/$defs/chance"},
            "lose_bait_escaped": {"$ref": "#/$defs/chance", "description": "0 if left out.", "default": 0},
        }, ["wait", "retry", "nothing", "nibble", "window", "lose_bait_early"], "Dark Cloud 2's bite (BriskBite)."),
    }, "The stage that decides when a fish bites."),
    "fight": stage_chain("fight", {
        "retail": settings({"ticks": {"$ref": "#/$defs/ticks", "description": "Ticks of rumble before the fish is landed."}}, ["ticks"], "Retail's fight (RetailFight)."),
        "tension": settings({
            "land_distance": {"description": "0.5 to 1000.", "type": "number", "minimum": 0.5, "maximum": 1000},
            "min_ticks": {"$ref": "#/$defs/ticks"},
            "reel_speed": {"description": "0.001 to 100.", "type": "number", "minimum": 0.001, "maximum": 100},
            "lose_bait_snapped": {"$ref": "#/$defs/chance"},
            "veer_ticks": {"$ref": "#/$defs/ticks", "description": "60 if left out.", "default": 60},
            "ease": {"description": "How much tension falls a tick, 0 to 1; 0.005 if left out.", "type": "number", "minimum": 0, "maximum": 1, "default": 0.005},
        }, ["land_distance", "min_ticks", "reel_speed", "lose_bait_snapped"], "Dark Cloud 2's tension fight (TensionFight)."),
    }, "The stage that fights the hooked fish."),
    "outcome": stage_chain("outcome", {
        "retail": settings({}, [], "Retail's evaluation: Mardan Garayan count, points, records, message."),
        "keep": settings({
            "points": {"description": "Give the catch's points. False if left out.", "type": "boolean", "default": False},
            "records": {"description": "Keep records and the Mardan Garayan count. False if left out.", "type": "boolean", "default": False},
        }, [], "The fish into the bag as its species' item (KeepOutcome)."),
    }, "The stage that settles the catch."),
}
place_row = {
    "type": "object",
    "properties": {
        "spot": {"description": "0 Norune, 1 and 2 Matataki, 3 Queens, 4 Muska Lacka; each once.", "type": "integer", "minimum": 0, "maximum": 4},
        "id": {"description": "Must be the spot's: " + ", ".join(f"{i} {p}" for i, p in enumerate(PLACES)) + " (fishing::ParsePlaces).", "enum": PLACES},
        "fish_count": {"description": "Fish in the water, 1 to 6.", "type": "integer", "minimum": 1, "maximum": 6},
        "draw_under_water": {"description": "False only at the sea, whose fish aren't drawn.", "type": "boolean"},
        "spawn": {"$ref": "#/$defs/spawn"},
        "bite": {"$ref": "#/$defs/bite"},
        "fight": {"$ref": "#/$defs/fight"},
        "outcome": {"$ref": "#/$defs/outcome"},
    },
    "required": ["spot", "id", "fish_count", "draw_under_water", "spawn", "bite", "fight", "outcome"],
    "additionalProperties": False,
    "allOf": [{"if": {"properties": {"spot": {"const": i}}, "required": ["spot"]}, "then": {"properties": {"id": {"const": p}}}} for i, p in enumerate(PLACES)],
}
add(gameplay(
    "fishing_places", "Noktus fishing places",
    "gameplay/fishing/places.json: the five spots the town scripts open, each with its stages (fishing::ParsePlaces). Every spot once.",
    {"places": {"type": "array", "items": place_row, "minItems": 5, "maxItems": 5}}, ["places"], STAGE_DEFS,
))
add(gameplay(
    "fish_prizes", "Noktus fishing exchange prizes",
    f"gameplay/fishing/prizes.json: the exchange's {V['prizes']} prizes in order (fishing::ParsePrizes). The screen draws a fixed list, so there must be exactly {V['prizes']}.",
    {"prizes": {"type": "array", "minItems": V["prizes"], "maxItems": V["prizes"], "items": {
        "type": "object",
        "properties": {"item": {"$ref": "#/$defs/item_id", "description": "Any item, by ID; one no item has refuses the document."}, "price": {"description": "Fish points, 0 to 32767.", "type": "integer", "minimum": 0, "maximum": 32767}},
        "required": ["item", "price"],
        "additionalProperties": False,
    }}}, ["prizes"],
))

# ---- quest (port/src/quest/documents.cpp) ----

TEXT_KEY = {"description": "The name of one of the quest's texts (Parser::TextAt).", "type": "string"}
STAGE_NAME = {"description": "One of the quest's stages (Parser::Stage).", "type": "string"}
COLOR = {"description": "The choice's colour; white if left out (Parser::Color).", "enum": ["white", "yellow", "cyan", "green", "gold", "grey", "highlight"], "default": "white"}





def chain(cases, last):
    """if/then/else in the reader's order: the first case whose key is present decides the shape."""
    schema = last
    for keys, then in reversed(cases):
        test = {"required": [keys[0]]} if len(keys) == 1 else {"anyOf": [{"required": [k]} for k in keys]}
        schema = {"if": test, "then": then, "else": schema}
    return schema


BRANCHES = {"then": {"$ref": "#/$defs/steps", "description": "Run when it does what it says."}, "else": {"$ref": "#/$defs/steps", "description": "Run when it does not."}}
ARGS = {"description": "What fills the text's %1, %2... (Parser::ParseArgs).", "type": "array", "items": {"$ref": "#/$defs/arg"}}
STEP_OBJECT = chain([
    (["say_then_close"], obj({"say_then_close": {"$ref": "#/$defs/text_key"}, "args": ARGS}, ["say_then_close"], "A page that ends the conversation once read.")),
    (["say"], obj({"say": {"$ref": "#/$defs/text_key"}, "args": ARGS}, ["say"], "A page of text.")),
    (["ask"], obj({"ask": {"$ref": "#/$defs/text_key"}, "args": ARGS, "choices": {"type": "array", "items": {"$ref": "#/$defs/choice"}}}, ["ask", "choices"], "A question.")),
    (["show_scene"], obj({"show_scene": {"description": "A ui_scene's ID (gameplay/ui/scenes/), shown in the conversation's place until it closes (Scene::ShowScene). docs/UI_FRAMEWORK.md, \"Scenes from packs\".", "type": "string"}, "then": {"$ref": "#/$defs/steps", "description": "Run once the scene closes, as a choice of the quest runs."}}, ["show_scene"], "Shows a UI scene.")),
    (["stage"], obj({"stage": {"$ref": "#/$defs/stage_name"}}, ["stage"], "Moves the quest on.")),
    (["add_var"], obj({"add_var": {"type": "string"}, "value": INT32}, ["add_var", "value"], "Adds to a quest number.")),
    (["set_var"], obj({"set_var": {"type": "string"}, "value": INT32}, ["set_var", "value"], "Sets a quest number.")),
    (["give_item"], obj({"give_item": {"$ref": "#/$defs/item_id"}, **BRANCHES}, ["give_item"], "Gives the item; else where there is no room.")),
    (["take_item"], obj({"take_item": {"$ref": "#/$defs/item_id"}, **BRANCHES}, ["take_item"], "Takes the item; else where the player has none.")),
    (["show_item_received"], obj({"show_item_received": {"$ref": "#/$defs/item_id"}, **BRANCHES}, ["show_item_received"], "Shows the item received; else where the town cannot.")),
    (["give_money"], obj({"give_money": INT32}, ["give_money"], "Gives money.")),
    (["take_money"], obj({"take_money": INT32, **BRANCHES}, ["take_money"], "Takes money; else where the player has too little.")),
    (["if"], obj({"if": {"$ref": "#/$defs/condition"}, **BRANCHES}, ["if"], "Runs then or else by a condition.")),
    (["open_shop"], obj({"open_shop": {"$ref": "#/$defs/shop"}}, ["open_shop"], "Ends the conversation and opens a shop.")),
    (["say_talk_line"], obj({"say_talk_line": {"description": "Message number in the conversation's message file, 0 to 32767; villager k's lines start at 20 + 20k (Scene::SayTalkLine).", "type": "integer", "minimum": 0, "maximum": 32767}, "or": {"$ref": "#/$defs/text_key", "description": "The text for a town whose file has no such line; left out, no page."}}, ["say_talk_line"], "A page of the NPC's own talk line, as the game shows it.")),
    (["set_game_flag"], obj({"set_game_flag": {"description": "A game flag, 0 to 8191. The story reads them: keep a quest's own state in set_var.", "type": "integer", "minimum": 0, "maximum": 8191}}, ["set_game_flag"], "Sets a game flag, as the town scripts do.")),
    (["clear_game_flag"], obj({"clear_game_flag": {"description": "A game flag, 0 to 8191.", "type": "integer", "minimum": 0, "maximum": 8191}}, ["clear_game_flag"], "Clears a game flag.")),
    (["set_game_number"], obj({"set_game_number": {"$ref": "#/$defs/game_number"}}, ["set_game_number"], "Sets one of the game's 32 numbers.")),
    (["add_game_number"], obj({"add_game_number": {"$ref": "#/$defs/game_number"}}, ["add_game_number"], "Adds to one of the game's 32 numbers; it stops at the number's limits.")),
    (["set_map_flag"], obj({"set_map_flag": {"$ref": "#/$defs/map_flag"}}, ["set_map_flag"], "Sets a map's flag.")),
    (["clear_map_flag"], obj({"clear_map_flag": {"$ref": "#/$defs/map_flag"}}, ["clear_map_flag"], "Clears a map's flag.")),
], {"not": {}, "errorMessage": "No such step: a step is \"back\", \"close\" or an object whose first known key is say, say_then_close, ask, show_scene, stage, set_var, add_var, give_item, take_item, show_item_received, give_money, take_money, if, open_shop, say_talk_line, set_game_flag, clear_game_flag, set_game_number, add_game_number, set_map_flag or clear_map_flag."})
STEP_VERBS = ["say", "say_then_close", "ask", "show_scene", "stage", "set_var", "add_var", "give_item", "take_item", "show_item_received", "give_money", "take_money", "if", "open_shop", "say_talk_line", "set_game_flag", "clear_game_flag", "set_game_number", "add_game_number", "set_map_flag", "clear_map_flag"]
BY_SPECIES = {"not": {}, "errorMessage": "fish_species counts by species alone (Parser::ParseCounter)"}
NOT_SO = {"not": {}, "errorMessage": "cannot count fish_points so: it counts every catch's points (Parser::ParseCounter)"}
KILLS_BY_SPECIES = {"not": {}, "errorMessage": "monsters_killed counts by species alone (Parser::ParseCounter)"}
PICKUPS_BY_ITEM = {"not": {}, "errorMessage": "items_picked_up counts by item alone (Parser::ParseCounter)"}
USES_BY_ITEM = {"not": {}, "errorMessage": "items_used counts by item alone (Parser::ParseCounter)"}
ONLY_ITEM_COUNTERS = {"not": {}, "errorMessage": "only items_picked_up and items_used count by item (Parser::ParseCounter)"}
QUEST_DEFS = {
    "monster_or_tag": {"description": "A monster table entry's ID (enemies/species.cpp), such as vanilla:cave_bat, or a tag of monsters (#namespace:name).",
                       "anyOf": [*MONSTER_ID["anyOf"], {"$ref": "#/$defs/tag_ref"}]},
    "game_number": obj({"slot": {"description": "0 to 31.", "type": "integer", "minimum": 0, "maximum": 31}, "value": INT32}, ["slot", "value"], "One of the game's numbers (quest/documents.cpp, checked as the document is read)."),
    "map_flag": obj({"map": {"description": "0 to 79.", "type": "integer", "minimum": 0, "maximum": 79}, "flag": {"description": "1 to 511.", "type": "integer", "minimum": 1, "maximum": 511}}, ["map", "flag"], "A map's flag; the map in play's is live."),
    "stage_name": STAGE_NAME,
    "text_key": TEXT_KEY,
    "color": COLOR,
    "trait": {"description": "An item trait (Parser::ParseCondition), or a tag of items (#namespace:name), its items counted together.",
              "anyOf": [{"enum": ["fish", "bait", "rod", "key_item", "quest_item", "dungeon_key"]}, {"$ref": "#/$defs/tag_ref"}]},
    "condition": {
        "description": "A condition: an object with one member, the condition's name (Parser::ParseCondition).",
        "type": "object",
        "minProperties": 1,
        "maxProperties": 1,
        "properties": CONDITIONS,
        "additionalProperties": False,
    },
    "arg": {
        "description": "One argument: var, var_left, system_text, item_name or item_count, checked in that order (Parser::ParseArgs).",
        "type": "object",
        "minProperties": 1,
        "allOf": [chain([
            (["var"], obj({"var": {"type": "string", "description": "A quest number."}}, ["var"])),
            (["var_left"], obj({"var_left": {"type": "string"}, "of": INT32}, ["var_left", "of"], "of less the number.")),
            (["system_text"], obj({"system_text": INT32, "or": {"type": "string", "description": "Said where the data has no such message."}}, ["system_text"], "A system message, such as a town's name.")),
            (["item_name"], obj({"item_name": {"$ref": "#/$defs/item_id"}}, ["item_name"])),
            (["item_count"], obj({"item_count": {"$ref": "#/$defs/item_id"}}, ["item_count"])),
        ], {"not": {}, "errorMessage": "No such argument: var, var_left, system_text, item_name or item_count."})],
        "properties": {k: {} for k in ("var", "var_left", "of", "system_text", "or", "item_name", "item_count")},
    },
    "step": {
        "description": "A step (Parser::ParseStep): \"back\", \"close\", or an object.",
        "anyOf": [
            {"enum": ["back", "close"]},
            {"type": "object", "minProperties": 1, "properties": {k: {} for k in STEP_VERBS + ["args", "choices", "value", "then", "else"]}, "allOf": [STEP_OBJECT]},
        ],
    },
    "steps": {"type": "array", "items": {"$ref": "#/$defs/step"}},
    "choice": obj({"label": {"$ref": "#/$defs/text_key"}, "color": {"$ref": "#/$defs/color"}, "steps": {"$ref": "#/$defs/steps"}}, ["label", "steps"], "One of a question's choices."),
    "shop": {**obj({
        "look_of_shop": {**INT32, "description": "The retail item shop the screen is laid out as."},
        "keeper": {"description": "speaker (the default) puts the villager spoken to behind the counter; retail keeps look_of_shop's.", "enum": ["speaker", "retail"], "default": "speaker"},
        "goods": {"type": "array", "items": obj({"item": {"$ref": "#/$defs/item_id"}, "price": {**INT32, "description": "Buying price; the shop clamps it to 0 to 32767 (custom_shop.cpp)."}}, ["item", "price"])},
        "stock": {"description": "A shop's ID (docs/SHOPS.md) whose stock it sells, in place of goods: a pack's own (made by its shops.patch.json), which other packs can add to, or the game's. Checked as the quest is read (Parser::ParseShop).", "$ref": "#/$defs/namespaced_id"},
        "lines": {"description": "The shopkeeper's lines, by moment, each a text (Parser::ParseShop).", "type": "object", "propertyNames": {"enum": ["greeting", "browsing", "selling", "not_enough_money", "no_room", "confirm", "thanks", "goodbye"]}, "additionalProperties": {"$ref": "#/$defs/text_key"}},
    }, ["look_of_shop"], "A custom shop (docs/QUEST_FRAMEWORK.md, \"Shops\"): goods of its own, or a shop's stock, one of them."),
             "oneOf": [{"required": ["goods"]}, {"required": ["stock"]}]},
    "counter": {
        "description": "What the quest counts from fishing's catches, the kills, or the items picked up or used (Parser::ParseCounter).",
        "type": "object",
        "properties": {
            "count": {"enum": ["fish_caught", "fish_species", "largest_fish", "fish_points", "monsters_killed", "items_picked_up", "items_used"]},
            "var": {"type": "string", "description": "The quest number it counts into."},
            "species": {"description": "A species' ID (fish_caught, largest_fish), or a list of them (fish_species); monsters_killed's a monster's ID or a tag of monsters, or a list of either, any if left out."},
            "item": {"description": "items_picked_up's and items_used's: an item's ID or a tag of items, or a list of either, any if left out."},
            "place": {"type": "string", "description": "A place's ID, such as vanilla:queens."},
            "bait": {"type": "string", "description": "A bait's item ID."},
            "min_size": {**INT32, "description": "The smallest size that counts; 0 if left out."},
            "while_at": {"type": "array", "items": {"$ref": "#/$defs/stage_name"}, "description": "Counts only at these stages."},
        },
        "required": ["count", "var"],
        "additionalProperties": False,
        "allOf": [
            {"if": {"properties": {"count": {"const": "fish_species"}}}, "then": {"required": ["species"], "properties": {"species": {"type": "array", "items": {"$ref": "#/$defs/species_id"}}, "place": BY_SPECIES, "bait": BY_SPECIES, "min_size": BY_SPECIES}}},
            {"if": {"properties": {"count": {"enum": ["fish_caught", "largest_fish"]}}}, "then": {"properties": {"species": {"$ref": "#/$defs/species_id"}}}},
            {"if": {"properties": {"count": {"const": "largest_fish"}}}, "then": {"properties": {"while_at": {"maxItems": 0, "errorMessage": "cannot count largest_fish so: it keeps the largest of the whole game, not only while_at (Parser::ParseCounter)"}}}},
            {"if": {"properties": {"count": {"const": "fish_points"}}}, "then": {"properties": {"while_at": {"maxItems": 0}, "species": NOT_SO, "place": NOT_SO, "bait": NOT_SO, "min_size": {"const": 0}}}},
            {"if": {"properties": {"count": {"const": "monsters_killed"}}}, "then": {"properties": {"species": {"anyOf": [{"$ref": "#/$defs/monster_or_tag"}, {"type": "array", "minItems": 1, "items": {"$ref": "#/$defs/monster_or_tag"}}]}, "place": KILLS_BY_SPECIES, "bait": KILLS_BY_SPECIES, "min_size": KILLS_BY_SPECIES}}},
            {"if": {"properties": {"count": {"enum": ["items_picked_up", "items_used"]}}}, "then": {"properties": {"item": {"anyOf": [{"$ref": "#/$defs/item_or_tag"}, {"type": "array", "minItems": 1, "items": {"$ref": "#/$defs/item_or_tag"}}]}}},
             "else": {"properties": {"item": ONLY_ITEM_COUNTERS}}},
            {"if": {"properties": {"count": {"const": "items_picked_up"}}}, "then": {"properties": {"species": PICKUPS_BY_ITEM, "place": PICKUPS_BY_ITEM, "bait": PICKUPS_BY_ITEM, "min_size": PICKUPS_BY_ITEM}}},
            {"if": {"properties": {"count": {"const": "items_used"}}}, "then": {"properties": {"species": USES_BY_ITEM, "place": USES_BY_ITEM, "bait": USES_BY_ITEM, "min_size": USES_BY_ITEM}}},
        ],
    },
    "npc": obj({
        "town": {"$ref": "#/$defs/town"},
        "villager": {**INT32, "description": "The villager, as the dialog framework numbers them."},
        "message_file": {"type": "string", "description": "The message file the villager talks from."},
    }, [], "Who the choice is with; each field left out matches any (Parser::ParseNpc)."),
}
add(gameplay(
    "quest", "Noktus quest",
    "gameplay/quests/<id>.json: one quest (quest::LoadDocuments, Parser). The file is named for the ID, ':' as '.'. Unknown top-level fields are reported and ignored; inside rules, choices and steps an unknown name refuses the document.",
    {
        "id": {"description": "Lower-case letters, digits, _ and : (Parser). A namespace (chronicle:...) keeps a pack's quest apart from others'; the shipped ones have none. The file is the ID with ':' as '.'.", "type": "string", "pattern": "^[a-z0-9_:]+$"},
        "stages": {"description": "The stages, at least one, each once; the first is where the quest starts.", "type": "array", "items": {"type": "string"}, "minItems": 1, "uniqueItems": True},
        "rules": {"type": "array", "items": obj({"from": {"$ref": "#/$defs/stage_name"}, "when": {"$ref": "#/$defs/condition"}, "to": {"$ref": "#/$defs/stage_name"}}, ["from", "when", "to"], "Moves the quest from one stage to another when the condition holds.")},
        "options": {"type": "array", "items": obj({
            "npc": {"$ref": "#/$defs/npc"},
            "when": {"$ref": "#/$defs/condition", "description": "Left out: always."},
            "label": {"$ref": "#/$defs/text_key"},
            "color": {"$ref": "#/$defs/color"},
            "steps": {"$ref": "#/$defs/steps"},
        }, ["npc", "label", "steps"], "A choice in an NPC's menu.")},
        "counters": {"type": "array", "items": {"$ref": "#/$defs/counter"}},
        "text": {"description": "Each text's name and its English. Its lang key is quest.<id>.<name>.", "type": "object", "propertyNames": {"minLength": 1}, "additionalProperties": {"type": "string"}},
    },
    ["id", "stages"], QUEST_DEFS,
))

# ---- georama (port/src/georama/tables.cpp) ----

GEO_INT = INT32
add(gameplay(
    "georama_parts", "Noktus Georama parts",
    "gameplay/georama/parts.json: each town's parts and element records (georama ParseParts). A town left out keeps its compiled tables; a part or element left out of a given town is empty.",
    {"towns": {"type": "array", "items": obj({
        "town": {"$ref": "#/$defs/georama_town", "description": "Each once."},
        "parts": {"type": "array", "items": obj({
            "part": {"description": "0 to 23; each once.", "type": "integer", "minimum": 0, "maximum": 23},
            "max": {"description": "Most copies the player can hold, 0 to 32767.", "type": "integer", "minimum": 0, "maximum": 32767},
            "stackable": {**GEO_INT, "description": "Above 0: each Atla gives five copies, up to max."},
            "picture": {**GEO_INT, "description": "Cell of the part-picture sheet."},
            "name_message": {**GEO_INT, "description": "Its name, counted from the georama's first part message."},
            "kind": {**GEO_INT, "description": "Retail's classification."},
            "elements": {"description": "The pieces added to it, at most 6.", "type": "array", "maxItems": 6, "items": obj({
                "id": GEO_INT,
                "requires": {"description": "Element slot that must be in place first, -1 to 5; -1 (none) if left out.", "type": "integer", "minimum": -1, "maximum": 5, "default": -1},
                "models": {"description": "Model names it shows, at most 4.", "type": "array", "maxItems": 4, "items": {"type": "string"}},
                "villager": {**GEO_INT, "description": "Villager it belongs to; -1 (none) if left out.", "default": -1},
            }, ["id"])},
        }, ["part", "max", "stackable", "picture", "name_message", "kind"])},
        "elements": {"type": "array", "items": obj({
            "element": {"description": "0 to 99.", "type": "integer", "minimum": 0, "maximum": 99},
            "picture": GEO_INT,
            "name_message": GEO_INT,
            "unk_08": {**GEO_INT, "description": "Retail's, use unknown; 0 if left out.", "default": 0},
        }, ["element", "picture", "name_message"])},
    }, ["town", "parts", "elements"])}},
    ["towns"],
))
atla_row = {
    "type": "object",
    "properties": {
        "part": {"description": "A part of the dungeon's town, 0 to 39.", "type": "integer", "minimum": 0, "maximum": 39},
        "element": {"description": "An element, 0 to 59.", "type": "integer", "minimum": 0, "maximum": 59},
        "floor": {"description": "A floor counted from one (up to the dungeon's floors), or first_half or second_half.", "anyOf": [{"enum": ["first_half", "second_half"]}, {"type": "integer", "minimum": 1, "maximum": max(ATLA_FLOORS)}]},
        "count": {"description": "How many floors a half's Atla lies on, 1 to 100; 1 if left out.", "type": "integer", "minimum": 1, "maximum": 100, "default": 1},
    },
    "required": ["floor"],
    "oneOf": [{"required": ["part"]}, {"required": ["element"]}],
    "additionalProperties": False,
}
dungeon_cases = [{
    "if": {"properties": {"dungeon": {"enum": [name, "vanilla:" + name, index]}}, "required": ["dungeon"]},
    "then": {"properties": {"atla": {"items": {"properties": {"floor": {"anyOf": [{"enum": ["first_half", "second_half"]}, {"type": "integer", "maximum": floors}]}}}}}},
} for index, (name, floors) in enumerate(zip(GEORAMA_DUNGEONS, ATLA_FLOORS))]
add(gameplay(
    "georama_atla", "Noktus Georama Atla",
    "gameplay/georama/atla.json: which Atla each dungeon hands out (georama ParseAtla). A dungeon left out keeps its compiled list.",
    {"dungeons": {"type": "array", "items": {
        "type": "object",
        "properties": {
            "dungeon": {"$ref": "#/$defs/atla_dungeon", "description": "Each once."},
            "atla": {"description": "At most 100, as the save holds.", "type": "array", "maxItems": 100, "items": atla_row},
        },
        "required": ["dungeon", "atla"],
        "additionalProperties": False,
        "allOf": dungeon_cases,
    }}},
    ["dungeons"],
))

# ---- wind (port/src/world/wind.cpp) ----

_gusts = {"description": "How gusty, 0 to 1, 1 if left out: for Enhanced cloth how deep the game's gusts go (1 from still to full, 0 steady at full); for the grass how strong Noktus's own gusts are (docs/WIND.md, \"Gusts\").", "type": "number", "minimum": 0, "maximum": 1, "default": 1}
add(gameplay(
    "wind", "Noktus wind",
    "gameplay/visuals/wind.json: each place's wind, for what moves only for show (Enhanced cloth; world::wind::Load). In a town the game's own wind (each map's, an event's) tuned; in a dungeon, where the game blows none, the wind given here. Under cover (the map over a place) it's lessened, to a tenth under a roof. A town left out blows as the game does; a dungeon left out has none. docs/WIND.md.",
    {
        "towns": {"type": "array", "items": obj({
            "town": {"$ref": "#/$defs/georama_town", "description": "Each once."},
            "strength": {"description": "Times the game's wind (the game's default speed is 0.4): 0 to 4, 1 if left out.", "type": "number", "minimum": 0, "maximum": 4, "default": 1},
            "gusts": _gusts,
        }, ["town"])},
        "dungeons": {"type": "array", "items": obj({
            "dungeon": {"$ref": "#/$defs/dungeon", "description": "Each once."},
            "speed": {"description": "The wind's speed, as a town map's (the game's default 0.4): 0 to 4; 0, none, if left out.", "type": "number", "minimum": 0, "maximum": 4, "default": 0},
            "direction": {"description": "The way it blows, x, y and z in the world, any length but none: the game's default for towns, [0.3, 0, 0.1], if left out.",
                          "type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3},
            "gusts": _gusts,
        }, ["dungeon"])},
    }, []))


# ---- ground grass (port/src/world/grass.cpp) ----

add(gameplay(
    "grass", "Noktus grass",
    "gameplay/visuals/grass.json: how tall ground grass grows in each town, dungeon and scene (a town's sub-map), in metres (world::grass::Load); it grows where the ground's colour is grass's. A town left out grows it 0.25 m tall, a dungeon or a scene left out none; 0 grows none. And the pictures that are paths' ground laid over the grass, drawn with depth and a soft edge. docs/GRASS.md.",
    {"towns": {"type": "array", "items": obj({
        "town": {"$ref": "#/$defs/georama_town", "description": "Each once."},
        "height": {"description": "Metres, 0 to 1.5; 0 none.", "type": "number", "minimum": 0, "maximum": 1.5},
    }, ["town", "height"])},
     "dungeons": {"description": "Dungeons that grow grass on their floors (a floor the game draws blended too), under a ceiling 6 m over the player's feet, so a canopy overhead isn't taken for ground. Each once.", "type": "array", "items": obj({
        "dungeon": {"$ref": "#/$defs/dungeon", "description": "Each once."},
        "height": {"description": "Metres, 0 to 1.5; 0 none.", "type": "number", "minimum": 0, "maximum": 1.5},
    }, ["dungeon", "height"])},
     "scenes": {"description": "A town's sub-maps (the tree house, the Treant's grove, the story's scenes) that grow grass, each by its folder under gedit (s01). Each once.", "type": "array", "items": obj({
        "scene": {"description": "Its folder's name: s and two digits.", "type": "string", "pattern": "^s[0-9]{2}$"},
        "height": {"description": "Metres, 0 to 1.5; 0 none.", "type": "number", "minimum": 0, "maximum": 1.5},
    }, ["scene", "height"])},
     "paths": {"description": "Pictures that are paths' ground (a dirt patch laid over the grass, its edge its alpha), by their first level's path without its extension, as packs name pictures (export-png). Each once.", "type": "array", "uniqueItems": True,
               "items": {"type": "string", "pattern": "^[^\\\\:]+$", "minLength": 1}}}, []))


# ---- foot IK's legs (port/src/world/legs.cpp) ----

LEG_FRAME = {"type": "string", "minLength": 1}
add(gameplay(
    "legs", "Noktus legs",
    "gameplay/visuals/legs.json: the legs a monster's model stands on, by its frames, for foot IK (Physics: Enhanced), where the rig's names don't say (Dran's three-bone hind legs), or none to keep its pose (world::legs::Load). Every pack's is read, the lowest priority's first, a species a later pack gives otherwise replacing it, said as a conflict. docs/MODEL_FRAMEWORK.md, \"Feet on the ground\".",
    {"monsters": {"description": "Species by their IDs, each its legs: two, or four (the hind pair first, then the front, each left then right), or none (an empty list) to keep its pose.",
                  "type": "object", "propertyNames": {"$ref": "#/$defs/species_id"},
                  "additionalProperties": {"type": "array", "maxItems": 4, "not": {"anyOf": [{"minItems": 1, "maxItems": 1}, {"minItems": 3, "maxItems": 3}]},
                                           "items": obj({
        "hip": dict(LEG_FRAME, description="The frame the thigh turns at."),
        "knee": dict(LEG_FRAME, description="The frame the shin turns at."),
        "ankle": dict(LEG_FRAME, description="The frame set on the ground: the leg's end."),
        "foot": dict(LEG_FRAME, description="The foot's frame, kept facing as the motion has it and tilted to the slope; the ankle if left out."),
        "toe": dict(LEG_FRAME, description="A toe keyed beside the foot rather than under it, carried with it; none if left out."),
        "carried": {"description": "Frames between the knee and the ankle carried with the shin as it turns, a leg of more bones held in its shape (a hock); at most three.",
                    "type": "array", "maxItems": 3, "items": LEG_FRAME},
    }, ["hip", "knee", "ankle"])}}},
    ["monsters"], defs={"species_id": MONSTER_DEFS["species_id"]},
))


# ---- the model framework's stand-in rule (port/src/data/stand_ins.cpp) ----
# The fields every document kind built on the stand-in rule has (docs/MODEL_FRAMEWORK.md, "Stand-ins"): which of the game's cards, the
# model drawn in their place, and how it's laid. A kind's own fields follow these in its rows.

STAND_IN_FIELDS = {
    "picture": {"description": "The picture the cards it stands in for show, by its first level's path without its extension, as packs name pictures (export-png). The model framework's stand-in rule (data::stand_ins::Read, docs/MODEL_FRAMEWORK.md \"Stand-ins\").", "type": "string", "pattern": "^[^\\\\:]+$", "minLength": 1},
    "region": {"description": "The region of the picture it stands in for, u0, v0, u1, v1 from 0 to 1 (v down the picture), its first corner before its second: a card whose every corner lies within it (a few texels' slack) is the rule's. One picture may hold several rules' regions; they don't overlap, within one document (refused whole) or across documents of kinds built on the stand-in rule (the kind read later has its rule left out: a conflict between two packs, a problem within one pack or against the data's own).",
               "type": "array", "minItems": 4, "maxItems": 4, "items": {"type": "number", "minimum": 0, "maximum": 1}},
    "model": {"description": "The model drawn in place of the cards, a glTF from the data's root (a pack's), +y up: its nearest level the node \"lod0\", fitted to each group of cards (its box onto theirs); \"lod1\", where it has one, farther off; laid along each card with each_card, each part with poles. A kind built on the rule may read more markers (docs/MODEL_FRAMEWORK.md, \"Stand-ins\").", "type": "string", "pattern": "^[^\\\\:]+\\.(gltf|glb)$"},
    "only_joining": {"description": "Its cards taken only where they join another rule's cards in one group, a plant (a palm's curling fronds, where the same picture also makes a ground fern); a group only of such cards is left as the game's. False if left out.", "type": "boolean", "default": False},
    "by_corners": {"description": "Its groups its cards joined by their corners, each a model fitted to it (a palm's crown, its fronds one piece meeting at its hub), not those whose boxes overlap, so palms whose fronds reach into each other stay apart, each on its own trunk; an only_joining rule's card over such plants (a curling frond under a crown) joins the one whose middle is nearest. Not with only_joining, each_card or poles, nor vegetation's trunk, rock, bark, overgrown, mat or fringe. False if left out.", "type": "boolean", "default": False},
    "each_card": {"description": "Each of its cards a model of its own, not fitted to a group: the model (its own unit up y from 0 to 1 from its origin) laid along the card, from its low v's end to its high v's, its x across the card against the way u grows and its z (x cross y) out of the face the card's picture reads from, scaled alike to the card's length (a strand: a vine, a moss garland, an ivy patch; a chain of cards reads as one strand). A model with \"rail\" and \"post\" nodes (a fence the game draws flat) makes each card poles instead, as a poles rule lays its model: each rail along the card at its translation's x of the way across from the card's low u edge, each post across it at its y of the way along, as thick as its scale of the card's width; a \"sag\" node (a rope railing drawn as a card of a hanging rope) a rope hung from the card's high v end's corners down through its translation's x of the way to its low v end's middle, as thick. All of a piece's drawn as one mesh. False if left out.", "type": "boolean", "default": False},
    "poles": {"description": "Each of its parts (its triangles joined by their corners: a board, a post, a rail) a pole: the model (a log of radius 1 round its own y, from 0 to 1 up it, its first primitive's picture round it once) laid along the part's longest way, as thick as the part is across, its first primitive's picture running on along it as far as the pole is long for its girth (a fence's rails and posts). All of a piece's drawn as one mesh. Not with each_card. False if left out.", "type": "boolean", "default": False},
}


# ---- generated vegetation (port/src/world/vegetation.cpp) ----

add(gameplay(
    "vegetation", "Noktus generated vegetation",
    "gameplay/visuals/vegetation.json: which of the game's cutout pictures are what plants, and the generated models drawn in their place (world::vegetation::Load, game::crowns). The game ships none; the High Detail Meshes pack holds one. docs/VEGETATION.md.",
    {"crowns": {"type": "array", "items": obj({
        **STAND_IN_FIELDS,
        "model": {**STAND_IN_FIELDS["model"], "description": "The generated crown, a glTF from the data's root (a pack's): its nearest level the node \"lod0\", fitted to each tree's cards (its box onto theirs, +y up); \"lod1\", where it has one, in Georama's view once the crown is narrower than an eighth of its distance; \"lod0_limbs\" and \"lod1_limbs\", its limbs where the tree's own trunk isn't found; \"lobe\" nodes (translation its middle, scale its size) for limbs grown from the trunk, in lod0_limbs' material; a \"hub\" node where a palm's crown sets on its trunk's top, and with it a \"spread\" node (scale a factor) for the crown fitted that many times as large as the cards' box; a \"round\" node, on one flat card (a billboard) fitted to the card's width across both ways. docs/VEGETATION.md.", "type": "string", "pattern": "^[^\\\\:]+\\.(gltf|glb)$"},
        "rock": {"description": "Each of its parts (its triangles joined by their corners: a rock of a pile) a finer rock standing in for it: each triangle cut into sixteen, its facets rounded towards a stone's curve and its surface made rugged by a noise of its place (a fourteenth of its size at most), its own shape, place and pile kept, in its model's first material on its own uvs (each of the game's triangles projected along the axis it faces most, a picture's side to 30 units). Not with each_card, poles or trunk. False if left out.", "type": "boolean", "default": False},
        "trunk": {"description": "Each of its parts (its triangles joined by their corners: a tree's trunk, a branch) a round tube standing in for it (a part that forks, its trunk's and each branch's tubes), as thick as the part is at each height along it and shaded as the game shaded the part, in its model's first material: its picture round it once and up it from the tube's foot as far as each place's position along the game's band of its picture (this region, the way of the picture its uvs follow up it), so the picture paints the trunk once from foot to crown. The part's triangles still count as its tree's trunk, so a crown rule's limbs grow from it. Not with each_card, poles or rock. False if left out.", "type": "boolean", "default": False},
        "bark": {"description": "Each of its parts (its triangles joined by their corners: a trunk or branch the map itself draws) kept in its shape and place, made finer: each triangle cut into sixteen and its facets rounded, in its model's first material on its own uvs, which run the ways the game's do, each laid at the bark's real size (its model's \"bark_tile\" node's scale, units a side of the picture), round the part a whole number of times where the game's picture closes round it; moss over it where moss says, in the material its model's \"moss\" node names (its translation's y), standing off the bark by its scale. Not with each_card, poles, trunk or rock. False if left out.", "type": "boolean", "default": False},
        "overgrown": {"description": "Each group of its cards (those whose boxes overlap, as a plant's, only with this rule's own) whose uvs span 0.9 of this region each way (a sign's board showing its lettering whole) kept as the game draws it and overgrown with moss from its top down: each of its triangles as far as 0.85 of its model's \"moss\" node's x (units) below the group's top, standing that node's scale off it, in the material its y names, the picture laid along the group and down it at that many units a side. Not with each_card, poles, trunk, rock or bark. False if left out.", "type": "boolean", "default": False},
        "mat": {"description": "Each of its parts (its triangles joined by their corners: a card of moss over an eave or down a wall's top) drawn as its model's moss instead of the game's picture: each of its triangles on both its faces, each standing off its own side by its model's \"moss\" node's scale, in the material its y names, the picture across it at the part's size and down it across the part's own v from whichever end lies higher, cut at 0.85 of it. Not with each_card, poles, trunk, rock, bark or overgrown. False if left out.", "type": "boolean", "default": False},
        "fringe": {"description": "Each of its parts (its triangles joined by their corners: a card of growth at a wall's or a pillar's foot) kept as the game draws it and grown from its dense edge (where the picture's v is highest): a model with a \"moss\" node its layer laid over the part from that edge, on both its faces, thick there and cut at 0.85 of the way across, as a mat rule lays its moss; else the model (a tuft about a unit tall, laid as an each_card model is) standing straight up along that edge triangle by triangle, as tall as 0.7 of the band on a part standing up and 0.35 on one lying flat, which also has a sparser row of smaller tufts 0.4 of the band out, spaced 0.6 of their size apart. Not with each_card, poles, trunk, rock, bark, overgrown or mat. False if left out.", "type": "boolean", "default": False},
        "moss": {"description": "A bark rule's: where the game's picture of its parts has moss, thickest where its uv that way (way) is thick, running out at edge on either side of it (a band from a trunk's foot up it: way v; a strip along one side of a branch: way u).",
                 "type": "object", "properties": {
                     "way": {"description": "The way of the game's picture the moss runs out along: u or v.", "enum": ["u", "v"]},
                     "thick": {"description": "Where the moss is thickest, of the game's picture that way, 0 to 1.", "type": "number", "minimum": 0, "maximum": 1},
                     "edge": {"description": "Where it has run out, 0 to 1, apart from thick.", "type": "number", "minimum": 0, "maximum": 1}},
                 "required": ["way", "thick", "edge"], "additionalProperties": False},
    }, ["picture", "region", "model"])}}, []))


# ---- UI scenes and themes (port/src/ui/node/scene_document.cpp) ----

def _numbers(count, description):
    return {"description": description, "type": "array", "items": {"type": "number"}, "minItems": count, "maxItems": count}


UI_DEFS = {
    "ui_color": {"description": "A colour: one of the game's text colours by name, or 0-255 channels [r, g, b] or [r, g, b, a]; past 255, to 510, a red, green or blue brightens a picture (ColorAt).",
                 "anyOf": [{"enum": ["white", "gold", "yellow", "blue", "green", "grey"]},
                           {"type": "array", "items": {"type": "number", "minimum": 0, "maximum": 510}, "minItems": 3, "maxItems": 4}]},
    "ui_margins": {"description": "One number for every side, or [left, top, right, bottom] (MarginsAt).",
                   "anyOf": [{"type": "number"}, {"type": "array", "items": {"type": "number"}, "minItems": 4, "maxItems": 4}]},
    "ui_picture": {
        "description": "One of retail's pictures by its name in the texture manager, retail:<name>, or a pack's PNG or KTX2 by its path in the packs, drawn at its own size in pixels (PictureAt).",
        "anyOf": [
            {"type": "string", "pattern": "^retail:.+$"},
            {"allOf": [{"$ref": "#/$defs/pack_path"}, {"pattern": "\\.([pP][nN][gG]|[kK][tT][xX]2)$"}]},
        ],
    },
    "ui_action": {"description": "One action (ActionsAt): close the scene, open another in its place, set a quest's stage, set or clear a game flag (0 to 8191), play a sound by its theme name (menu_cursor, menu_confirm, menu_refuse).",
                  "anyOf": [{"const": "close"},
                            {"type": "object", "properties": {"open_scene": {"type": "string"}}, "required": ["open_scene"], "additionalProperties": False},
                            {"type": "object", "properties": {"quest_stage": {"type": "object", "properties": {"quest": {"type": "string"}, "stage": {"type": "string"}},
                                                                            "required": ["quest", "stage"], "additionalProperties": False}},
                             "required": ["quest_stage"], "additionalProperties": False},
                            {"type": "object", "properties": {"set_flag": {"type": "integer", "minimum": 0, "maximum": 8191}}, "required": ["set_flag"], "additionalProperties": False},
                            {"type": "object", "properties": {"clear_flag": {"type": "integer", "minimum": 0, "maximum": 8191}}, "required": ["clear_flag"], "additionalProperties": False},
                            {"type": "object", "properties": {"play_sound": {"type": "string"}}, "required": ["play_sound"], "additionalProperties": False}]},
    "ui_arg": {"description": "A value a text's %1... shows, read again each tick (ArgAt): a quest's stage, one of its numbers, the money, how many of an item the party carries, one of the game's 32 numbers, a value a pack's script sets (game.ui.hud_set).",
               "anyOf": [{"type": "object", "properties": {"quest_stage": {"type": "string"}}, "required": ["quest_stage"], "additionalProperties": False},
                         {"$ref": "#/$defs/ui_number_value"}]},
    "ui_number_value": {"description": "A number read again each tick (NumberAt): the money, one of a quest's numbers, how many of an item the party carries, one of the game's 32 numbers, a value a pack's script sets (game.ui.hud_set; text that isn't a number is 0).",
                        "anyOf": [{"const": "money"},
                                  {"type": "object", "properties": {"quest_var": {"type": "object", "properties": {"quest": {"type": "string"}, "var": {"type": "string"}}, "required": ["quest", "var"], "additionalProperties": False}},
                                   "required": ["quest_var"], "additionalProperties": False},
                                  {"type": "object", "properties": {"item_count": {"type": "string"}}, "required": ["item_count"], "additionalProperties": False},
                                  {"type": "object", "properties": {"game_number": {"type": "integer", "minimum": 0, "maximum": 31}}, "required": ["game_number"], "additionalProperties": False},
                                  {"type": "object", "properties": {"script_value": {"description": "The pack's ID and the value's name, as mypack:rats.", "type": "string", "pattern": "^[^:]+:.+$"}},
                                   "required": ["script_value"], "additionalProperties": False}]},
    "ui_actions": {"description": "An action, or a list run in order.", "anyOf": [{"$ref": "#/$defs/ui_action"}, {"type": "array", "items": {"$ref": "#/$defs/ui_action"}}]},
    "ui_style": {"description": "A surface (StyleAt): a flat colour with a border, one of retail's window plates, a region of a retail picture as a nine-patch, or nothing; each with the margins its content keeps.",
                 "type": "object",
                 "properties": {
                     "flat": {"type": "object", "properties": {"background": {"$ref": "#/$defs/ui_color"}, "border_color": {"$ref": "#/$defs/ui_color"}, "border": {"$ref": "#/$defs/ui_margins"}}, "additionalProperties": False},
                     "shade": {"description": "Colours shaded over its rectangle, as a color_rect's shade: [left, right], {top, bottom}, four corners or {corners, diagonal}. A bar's fill."},
                     "card": {"description": "A card (StyleBoxCard): rounded corners, a fill shaded from top to bottom, a border of its own colour and width, and a rim, a line of another colour just inside the border.", "type": "object",
                              "properties": {"top": {"$ref": "#/$defs/ui_color"}, "bottom": {"$ref": "#/$defs/ui_color"}, "border_color": {"$ref": "#/$defs/ui_color"}, "rim": {"$ref": "#/$defs/ui_color"},
                                             "border": {"description": "The border's width in logical pixels, 0 for none (2 if left out).", "type": "integer", "minimum": 0, "maximum": 8},
                                             "radius": {"description": "The corners' rounding in logical pixels (8 if left out).", "type": "integer", "minimum": 0, "maximum": 64}},
                              "additionalProperties": False},
                     "retail_window": {"enum": ["blue_stone", "paper", "dark", "recessed"]},
                     "bevel": {"description": "A blue_stone or paper retail_window's bevelled edge's width, in logical pixels (the game's: 12).", "type": "integer", "minimum": 4, "maximum": 16},
                     "chiselled": {"description": "A blue_stone or paper retail_window cut by hand, in its own colours: its outline chipped, its bevel in two flat facets, cracks and pits in its stone.", "type": "boolean"},
                     "carved": {"description": "Carved in the stone: dark or light, a groove cut into it (TrackerWindow::DrawIndentation, dark the deeper); groove, a gauge's groove with rounded ends, its fill set two rows below its top (TrackerWindow::DrawGroove); shallow, a broad well or an icon's socket (TrackerWindow::DrawShallowWell); round, a round socket filling its rectangle, its middle clear, drawn before an icon with clear edges or after one whose background would show (TrackerWindow::DrawRoundSocket); raised, a plate standing from it (TrackerWindow::DrawRaisedPlate); band, a carved band in place of a rule, up to 1024 by 128 (TrackerWindow::DrawCarvedBand).", "enum": ["dark", "light", "groove", "shallow", "round", "raised", "band"]},
                     "picture": {"$ref": "#/$defs/ui_picture"},
                     "region": _numbers(4, "The picture's region, x, y, width, height in texels; left out, all of it."),
                     "patch": {"$ref": "#/$defs/ui_margins"},
                     "tint": {"$ref": "#/$defs/ui_color"},
                     "empty": {"description": "No surface, only margins.", "type": "boolean"},
                     "margins": {"$ref": "#/$defs/ui_margins"}},
                 "oneOf": [{"required": ["flat"]}, {"required": ["shade"]}, {"required": ["card"]}, {"required": ["retail_window"]}, {"required": ["carved"]}, {"required": ["picture"]}, {"required": ["empty"]}],
                 "dependentRequired": {"bevel": ["retail_window"], "chiselled": ["retail_window"]},
                 "additionalProperties": False},
    "ui_looks": {"description": "Looks under one theme type (ApplyLooks), each by name: colours (font_color...), constants (separation, row_height...), font sizes (font_size, a multiple of the font's own), fonts (a face of the game's), sounds (a theme sound name for an event: pressed, cursor...) and styles (panel, normal, hover, focus...).",
                 "type": "object",
                 "properties": {
                     "colors": {"type": "object", "additionalProperties": {"$ref": "#/$defs/ui_color"}},
                     "constants": {"type": "object", "additionalProperties": {"type": "number"}},
                     "font_sizes": {"type": "object", "additionalProperties": {"type": "number", "exclusiveMinimum": 0}},
                     "fonts": {"type": "object", "additionalProperties": {"enum": ["thin", "normal", "bold", "status", "title", "boss"]}},
                     "sounds": {"type": "object", "additionalProperties": {"type": "string"}},
                     "styles": {"type": "object", "additionalProperties": {"$ref": "#/$defs/ui_style"}}},
                 "additionalProperties": False},
    "ui_node": {"description": "A control (Builder::Build): its type, its place, its looks, its type's properties and its children, drawn after it in order.",
                "type": "object",
                "properties": {
                    "type": {"enum": ["control", "panel", "color_rect", "label", "texture_rect", "tile_map", "nine_patch", "button", "plate_button", "progress_bar", "item_list",
                                      "vbox", "hbox", "margin", "center", "panel_container", "grid", "scroll", "stone_banner", "caption_title", "caption_line", "divider", "menu_hand",
                                      "sprite_number", "game_draw", "scene"]},
                    "name": {"description": "Its name, for a path to it (\"board/choices/take\").", "type": "string"},
                    "children": {"type": "array", "items": {"$ref": "#/$defs/ui_node"}},
                    "preset": {"description": "Anchors from a preset; with size, it stands that big about its anchor.",
                               "enum": ["top_left", "top_right", "bottom_left", "bottom_right", "center_top", "center_bottom", "center_left", "center_right",
                                        "center", "full_rect", "top_wide", "bottom_wide", "left_wide", "right_wide"]},
                    "size": _numbers(2, "Its size, with preset or position."),
                    "offset": _numbers(2, "With preset: moves it by this much."),
                    "position": _numbers(2, "Its top left from its parent's, with size."),
                    "anchors": _numbers(4, "Its edges as shares of its parent's, left, top, right, bottom."),
                    "offsets": {"$ref": "#/$defs/ui_margins"},
                    "min_size": _numbers(2, "At least this big."),
                    "size_flags": {"type": "object", "properties": {axis: {"type": "array", "items": {"enum": ["fill", "expand", "shrink_begin", "shrink_center", "shrink_end"]}} for axis in ("h", "v")}, "additionalProperties": False},
                    "stretch_ratio": {"type": "number", "exclusiveMinimum": 0},
                    "grow": {"type": "object", "properties": {axis: {"enum": ["begin", "end", "both"]} for axis in ("h", "v")}, "additionalProperties": False},
                    "visible": {"type": "boolean"},
                    "modulate": {"$ref": "#/$defs/ui_color"},
                    "theme_type": {"description": "A theme type its looks are found under before its own (a variation).", "type": "string"},
                    "clip": {"description": "Its children clipped to it.", "type": "boolean"},
                    "filter": {"enum": ["nearest", "linear"]},
                    "mouse": {"enum": ["stop", "pass", "ignore"]},
                    "focus": {"description": "Whether it takes focus from the pad and the mouse.", "type": "boolean"},
                    "focused": {"description": "Whether it has focus as the scene opens.", "type": "boolean"},
                    "looks": {"$ref": "#/$defs/ui_looks"},
                    "text": {"description": "A text's name in the document's text.", "type": "string"},
                    "args": {"description": "The values its text's %1, %2... show, kept to them each tick.", "type": "array", "items": {"$ref": "#/$defs/ui_arg"}},
                    "align": {"description": "A label's or button's text across (left, center, right); a box's children along it (begin, center, end).", "enum": ["left", "center", "right", "begin", "end"]},
                    "valign": {"enum": ["top", "center", "bottom"]},
                    "autowrap": {"type": "boolean"},
                    "line_spacing": {"type": "number"},
                    "picture": {"$ref": "#/$defs/ui_picture"},
                    "region": _numbers(4, "The picture's region, x, y, width, height in texels."),
                    "stretch": {"description": "How a texture rect's picture fills it: stretched, at its own size (top left or in the middle), as large as fits, or tiled from the top left (a region at least 4 texels each way).",
                                "enum": ["scale", "keep", "keep_centered", "keep_aspect_centered", "tile"]},
                    "turn": {"description": "A texture rect's picture turned about a point of it, from its top left, by an angle in radians, through one of retail's turned sprites; not with a call or a shade.",
                             "type": "object",
                             "properties": {"pivot": _numbers(2, "The point, from its top left."), "angle": {"type": "number"},
                                            "call": {"description": "Which turned sprite: the menus' (as painted, opaque), the Georama editor's, or the events' pictures'.", "enum": ["menu", "georama", "event"]}},
                             "required": ["pivot"], "additionalProperties": False},
                    "sheet_columns": {"description": "How many tiles stand beside each other in a tile map's picture, from its region, the first.", "type": "integer", "minimum": 1},
                    "cell": _numbers(2, "How big a tile map's cells are drawn; left out, as big as its region."),
                    "expand": {"type": "boolean"},
                    "patch": {"$ref": "#/$defs/ui_margins"},
                    "draw_center": {"type": "boolean"},
                    "color": {"$ref": "#/$defs/ui_color"},
                    "min": {"type": "number"},
                    "max": {"description": "A progress bar's most: a number, or a value read again each tick.", "anyOf": [{"type": "number"}, {"$ref": "#/$defs/ui_number_value"}]},
                    "value": {"description": "How full a progress bar is: a number, or a value read again each tick.", "anyOf": [{"type": "number"}, {"$ref": "#/$defs/ui_number_value"}]},
                    "vertical": {"type": "boolean"},
                    "items": {"type": "array", "items": {"type": "object", "properties": {"text": {"type": "string"}, "disabled": {"type": "boolean"}, "on_activated": {"$ref": "#/$defs/ui_actions"}},
                                                         "required": ["text"], "additionalProperties": False}},
                    "select": {"type": "integer", "minimum": 0},
                    "columns": {"type": "integer", "minimum": 1, "maximum": 64},
                    "follow_focus": {"type": "boolean"},
                    "plate": {"description": "A plate button's surface.", "enum": ["terracotta", "amber_gold", "stone_green", "slate_blue"]},
                    "thin": {"description": "A plate button lettered as the menus' narrow painted plates are.", "type": "boolean"},
                    "brightness": {"description": "How bright a plate button's or a stone banner's art is drawn, 1 as painted, to 2.", "type": "number", "minimum": 0, "maximum": 2},
                    "lit": {"description": "A plate button lit from below, as a plate chosen and waiting is.", "type": "boolean"},
                    "title_color": {"description": "A stone banner's title's colour.", "enum": ["white", "gold", "yellow", "blue", "green", "grey"]},
                    "title_scale": {"description": "A stone banner's title's size.", "type": "number", "exclusiveMinimum": 0},
                    "letters": _numbers(4, "A caption title's letters' span of its painted picture, left, top, right, bottom, which its text is stretched over."),
                    "space": {"description": "A caption title's space between letters.", "type": "number"},
                    "font": {"description": "A caption line's font.", "enum": ["thin", "normal", "bold", "status", "title", "boss"]},
                    "cap": {"description": "A caption line's capitals' height, in logical pixels, from its top.", "type": "number", "exclusiveMinimum": 0},
                    "squeeze": {"description": "A caption line's width as a share of its font's own, narrowed further into its width where wider still.", "type": "number", "exclusiveMinimum": 0},
                    "shadow": {"description": "A caption line's soft drop shadow's strength, 0 (none) to 1.", "type": "number", "minimum": 0, "maximum": 1},
                    "hand_offset": _numbers(2, "Where the hand stands from the focused control's top left."),
                    "disabled": {"type": "boolean"},
                    "on_pressed": {"$ref": "#/$defs/ui_actions"},
                    "bind": {"description": "Properties kept to values the screen showing it publishes, by name (Builder::BindOne): visible, position, rect, width, fill (a share, 0 to 1, of the width the document gives it), alpha, "
                                            "modulate, draw (the game's own drawing at its place); region, picture, frame, rows, flip_h, flip_v, fade (how much shows along its top edge and its bottom one, 0 to 1), angle and pivot (of one with a turn) on a texture_rect; tiles on a tile_map (which tile stands in each cell, the screen's to say); number, picture, frame, rows "
                                            "on a sprite_number; picture on a nine_patch; value and max on a progress_bar; color on a color_rect, left and right (its sides' colours) on one with a shade; text on a label or a caption title; text and shadow on a caption line; text and brightness on a plate button or stone banner, lit on a plate button. One with no value keeps what the document gives it.",
                             "type": "object",
                             "propertyNames": {"enum": ["visible", "position", "rect", "width", "fill", "alpha", "modulate", "draw", "region", "picture", "frame", "rows", "flip_h", "flip_v", "fade", "angle", "pivot", "tiles", "number", "value", "max", "color", "left", "right", "text", "brightness", "lit", "shadow"]},
                             "additionalProperties": {"type": "string", "minLength": 1}},
                    "repeat": {"description": "Built max times, the i-th step times i from the first, its values under <over>.<i>.; as many shown as the value over says "
                                              "(Builder::Repeat).",
                               "type": "object",
                               "properties": {"over": {"type": "string", "minLength": 1}, "max": {"type": "integer", "minimum": 1, "maximum": 256},
                                              "step": _numbers(2, "How far each stands from the one before.")},
                               "required": ["over", "max"], "additionalProperties": False},
                    "scene": {"description": "With type scene: another ui_scene's ID, placed here as a part (Builder::Part).", "type": "string", "pattern": "^[a-z0-9_:]+$"},
                    "values": {"description": "With type scene: the name the part's values stand under (money: its amount as money.amount).", "type": "string", "minLength": 1},
                    "digits": _numbers(4, "A sprite number's 0 in its picture, x, y, width, height in texels, the other digits after it."),
                    "overlap": {"description": "How far a sprite number's digits stand into each other, in pixels.", "type": "integer"},
                    "rows": _numbers(2, "The screen's rows a texture rect or sprite number is drawn between, top and bottom: cut at them, drawn whole when wholly outside."),
                    "shade": {"description": "A colour at each side of a texture rect or a color rect, [left, right], {top, bottom} or its four corners' ([top left, top right, bottom left, bottom right]), times its modulate, shading between them; not with a texture rect's call or a color rect's color or box.",
                              "anyOf": [{"type": "array", "items": {"$ref": "#/$defs/ui_color"}, "minItems": 2, "maxItems": 2},
                                        {"type": "array", "items": {"$ref": "#/$defs/ui_color"}, "minItems": 4, "maxItems": 4},
                                        {"type": "object", "properties": {"top": {"$ref": "#/$defs/ui_color"}, "bottom": {"$ref": "#/$defs/ui_color"}},
                                         "required": ["top", "bottom"], "additionalProperties": False},
                                        {"description": "Four corners' colours, and which diagonal a picture's two triangles meet along: rising, from bottom left to top right, or falling.",
                                         "type": "object", "properties": {"corners": {"type": "array", "items": {"$ref": "#/$defs/ui_color"}, "minItems": 4, "maxItems": 4}, "diagonal": {"enum": ["rising", "falling"]}},
                                         "required": ["corners"], "additionalProperties": False}]},
                    "box": {"description": "A color rect filled through retail's fill box, as its menus' fades are (Canvas::DrawRectBox), at whole pixels.", "type": "boolean"},
                    "frame_step": _numbers(2, "A strip of pictures: how far, in texels, a texture rect's region, or a sprite number's 0, moves for each frame."),
                    "frame": {"description": "How many frame_steps a texture rect's region, or a sprite number's 0, is moved by.", "type": "integer"},
                    "call": {"description": "Which of retail's sprite calls a texture rect or sprite number is drawn through, as retail drew it (Canvas::DrawTextureAs).",
                             "enum": ["menu", "menu_coloured", "plain"]},
                    "flip": {"description": "A texture rect drawn mirrored: h left to right, v upside down.", "type": "array", "items": {"enum": ["h", "v"]}, "uniqueItems": True},
                    "number": {"description": "A sprite number's number.", "type": "integer"}},
                "required": ["type"], "additionalProperties": False},
}

add(gameplay(
    "ui_theme", "Noktus UI theme",
    "gameplay/ui/themes/<id>.json: looks over the retail theme, by theme type (ParseTheme). A scene names one by its ID. docs/UI_FRAMEWORK.md, \"Scenes from packs\".",
    {"id": {"description": "The theme's ID, in the pack's namespace.", "type": "string", "pattern": "^[a-z0-9_:]+$"},
     "types": {"description": "Looks by theme type (Label, Button, Panel, ItemList, PlateButton, or a variation a scene's control names).", "type": "object", "additionalProperties": {"$ref": "#/$defs/ui_looks"}}},
    ["id", "types"], defs=UI_DEFS))

add(gameplay(
    "ui_scene", "Noktus UI scene",
    "gameplay/ui/scenes/<id>.json: a tree of controls with its texts and the actions its buttons and lists run (ParseScene, BuildScene). docs/UI_FRAMEWORK.md, \"Scenes from packs\".",
    {"id": {"description": "The scene's ID, in the pack's namespace.", "type": "string", "pattern": "^[a-z0-9_:]+$"},
     "theme": {"description": "A ui_theme's ID, or retail, the game's own menus' look (retail_once: the same, each label's text laid out once for the run); left out, the port's screens' theme.", "type": "string"},
     "text": {"description": "Each text's name and its English; its key is ui.<id>.<name>, ':' as '.', or the key given, of words the game has already.", "type": "object",
              "additionalProperties": {"anyOf": [{"type": "string"}, {"type": "object", "properties": {"key": {"type": "string", "minLength": 1}, "text": {"type": "string"}}, "required": ["key", "text"], "additionalProperties": False}]}},
     "root": {"$ref": "#/$defs/ui_node"},
     "replaces": {"description": "Stands in for one of the game's own screens (scene, game:...) while the pack's live switch (setting, modpack.json \"live\": true) is on, or always; the scene's ID is its pack's (<pack>:<name>), and a screen showing it is built again as it turns on or off. It keeps the names of the game's scene's root and of what the game asks it for (cursor anchors).",
                  "type": "object", "properties": {"scene": {"type": "string", "pattern": "^game:"}, "setting": {"type": "string", "pattern": "^[a-z0-9_]+$"}},
                  "required": ["scene"], "additionalProperties": False},
     "journal": {"description": "Makes the scene a page of the journal (the battle menu's Journal), listed after the game's own pages under its label, at most four packs' pages, by ID. It runs with the pad and the mouse; Cancel that nothing on it takes, or a close action, goes back to the list. Not with hud.",
                 "type": "object", "properties": {"label": {"description": "The text the category is listed as, by its name in the document's text.", "type": "string"}},
                 "required": ["label"], "additionalProperties": False},
     "hud": {"description": "Shows the scene over play, taking no input (DrawHud): where (town, dungeon; left out, both) and when (while a quest is at one of some stages; left out, always). It keeps to the window's edge its place is nearest.",
             "type": "object",
             "properties": {"where": {"type": "array", "items": {"enum": ["town", "dungeon"]}, "minItems": 1, "uniqueItems": True},
                            "when": {"type": "object", "properties": {"quest": {"type": "string"}, "stages": {"type": "array", "items": {"type": "string"}, "minItems": 1}},
                                     "required": ["quest", "stages"], "additionalProperties": False}},
             "additionalProperties": False}},
    ["id", "root"], defs=UI_DEFS))


# ---- the packs' own files ----

FOLDER_NAME = {"description": "One folder name: no /, \\ or :, not . or .. (vfs::SafeRelative).", "type": "string", "pattern": "^(?!\\.\\.?$)[^/\\\\:]+$"}

add(document("datapacks", "Noktus datapack load order",
    "datapacks/datapacks.json beside the data folder: the active packs, later ones winning (datapacks::ReadConfig, port/src/platform/datapacks.cpp). A bad file disables every pack; a listed pack that is missing is skipped. Without one the game's own list, assets/datapacks/datapacks.json, is used. A player's list also turns on the game's defaults it hasn't been offered (defaults_seen; noktus/pack_list.hpp).",
    {
        "type": "object",
        "properties": {
            "schema_version": {"description": "Must be 1.", "const": 1},
            "load_order": {"description": "Pack folder names, lowest priority first.", "type": "array", "items": FOLDER_NAME},
            "defaults_seen": {"description": "The game's defaults (its own list's load_order) this list has been offered, which the launcher records as it saves the list: a default it names that load_order doesn't stays off. A list without it has been offered the defaults the game's own list names in defaults_seen_by_older_lists, or every default if it names none.", "type": "array", "items": FOLDER_NAME},
            "defaults_seen_by_older_lists": {"description": "The game's own list only (assets/datapacks/datapacks.json): the defaults a player's list without defaults_seen has been offered; without it, every default. A player's list is given the rest once, turned on before its own.", "type": "array", "items": FOLDER_NAME},
            "renamed": {"description": "The game's own list only: packs it has renamed, each old folder name to its new one. A player's list naming the old one, in load_order or defaults_seen, reads as naming the new one, in its place (noktus::packs::WithRenames).", "type": "object", "propertyNames": {"pattern": FOLDER_NAME["pattern"]}, "additionalProperties": FOLDER_NAME},
        },
        "required": ["schema_version", "load_order"],
        "additionalProperties": False,
    }))
PACK_PATH = {"description": "A path in the pack, relative to its folder, / between folders (vfs::SafeRelative).", "type": "string", "pattern": "^(?!/)(?!.*(^|/)\\.\\.?(/|$))[^\\\\:]+$", "minLength": 1}
add(document("copies", "Noktus datapack copies",
    "<pack>/copies.json: each file of the pack that also stands at other paths, as the same picture's copies in other areas' folders, so the pack holds it once (datapacks::AddCopies, port/src/platform/datapacks.cpp; docs/PC.md, \"Game data\"). A copy is found as the file itself, unless the pack holds a file there of its own; a higher pack's file at that path wins over it, as over a file. What can't be used is said and skipped.",
    {
        "type": "object",
        "properties": {
            "schema_version": {"description": "Must be 1.", "const": 1},
            "kind": {"description": "Must be copies.", "const": "copies"},
            "copies": {"description": "Each file of the pack, by its path, to the other paths it stands at.", "type": "object",
                       "propertyNames": {"pattern": PACK_PATH["pattern"]}, "additionalProperties": {"type": "array", "items": PACK_PATH, "uniqueItems": True}},
        },
        "required": ["schema_version", "kind", "copies"],
        "additionalProperties": False,
    }))
UNIT = {"type": "number", "minimum": 0, "maximum": 1}
add(document("controllers", "Noktus controller pictures",
    "lang/textures/controllers/controllers.json: the Options' Controller Layout screen's pads (port/src/options/controller_layout.cpp; docs/GLYPHS.md): which picture each button symbols' style shows, and where each button is on it, from 0 to 1 across and down. Written by tools/controllers/build_controllers.py with the pictures beside it.",
    {
        "type": "object",
        "properties": {
            "schema_version": {"description": "Must be 1.", "const": 1},
            "kind": {"description": "Must be controllers.", "const": "controllers"},
            "styles": {"description": "A button symbols' style (input.glyph_device's names) to the family of pad it shows.", "type": "object",
                       "additionalProperties": {"type": "string"}},
            "line": {"description": "The picture beside this file the screen draws its lines with (white).", "type": "string"},
            "families": {"description": "Each family of pad: its picture beside this file, and its buttons by the symbols' names.", "type": "object",
                         "additionalProperties": {"type": "object", "properties": {
                             "picture": {"type": "string"},
                             "buttons": {"type": "object", "additionalProperties": {"type": "array", "items": UNIT, "minItems": 2, "maxItems": 2}}},
                             "required": ["picture", "buttons"], "additionalProperties": False}},
        },
        "required": ["schema_version", "kind", "styles", "families"],
        "additionalProperties": False,
    }))
VERSION = {"description": "A semantic version, as 1.2.0 or 1.2.0-rc.1 (noktus::packs::CompareVersions).", "type": "string", "pattern": "^[0-9]+(\\.[0-9]+)*([-+][0-9A-Za-z.+-]+)?$"}
RANGE = {"description": "A version range: comparisons separated by spaces, each >=, >, <=, < or = before a version, all of which must hold; a version alone means that version or later; empty for any (noktus::packs::InRange).",
         "type": "string", "pattern": "^ *$|^ *(>=|<=|>|<|=)?[0-9][0-9A-Za-z.+-]*( +(>=|<=|>|<|=)?[0-9][0-9A-Za-z.+-]*)* *$"}
PACK_ID = {"description": "Lower-case letters, digits and underscores (noktus::packs::ValidPackId).", "type": "string", "pattern": "^[a-z0-9_]+$"}
add(document("modpack", "Noktus datapack manifest",
    "<pack>/modpack.json: who the pack is and what it needs (noktus::packs::ReadManifest, include/noktus/pack_manifest.hpp; docs/DOCUMENTS.md, \"Packs\"). The game and the launcher read it alike: a pack whose dependencies fail isn't loaded, nor one needing it; of two incompatible packs the earlier in the load order gives way; anything else wrong is said and the pack loads. Version 1 (name, version, author, description) still reads; a folder without one is a pack named after its folder.",
    {
        "type": "object",
        "properties": {
            "schema_version": {"description": "2; 1 still reads (without the fields from id on).", "enum": [1, 2]},
            "kind": {"const": "datapack"},
            "id": {**PACK_ID, "not": {"enum": ["vanilla", "game"]}, "description": "The pack's ID: lower-case letters, digits and underscores; its folder's name when left out. Its items' IDs are best in the same namespace. Not vanilla or game, the game's own namespaces: a pack of either isn't loaded (noktus::packs::ReservedPackId)."},
            "name": {"type": "string", "minLength": 1, "description": "Shown on the launcher's Mods page; the folder's name when left out."},
            "description": {"type": "string"},
            "version": VERSION,
            "author": {"type": "string"},
            "api": {"description": "The mod API it was made for; this version serves 1 (noktus::packs::kModApi). A later one is said, and the pack loads.", "type": "integer", "minimum": 1},
            "compat": {"description": "The mod API whose meanings its scripts' names have, where it isn't this game's: moonfactory routes the three events whose MoonFactory meaning differs (docs/SCRIPTING.md, \"Packs written for MoonFactory\").", "enum": ["moonfactory"]},
            "game": {**RANGE, "description": "The game versions it was made for, a range: shown, and said when the game is outside it; the pack loads."},
            "dependencies": {"description": "Packs it needs, may use (optional) or can't run with (incompatible). A required one that isn't on, isn't loaded, or is outside its range keeps the pack from loading; an unreadable required one too.",
                             "type": "array", "items": {
                "type": "object",
                "properties": {
                    "id": PACK_ID,
                    "version": RANGE,
                    "optional": {"description": "Used when it's on, and fine without it.", "type": "boolean", "default": False},
                    "incompatible": {"description": "Can't run with it: of the two, the earlier in the load order isn't loaded.", "type": "boolean", "default": False},
                },
                "required": ["id"],
                "not": {"properties": {"optional": {"const": True}, "incompatible": {"const": True}}, "required": ["optional", "incompatible"]},
                "additionalProperties": False,
            }},
            "load_after": {"description": "Packs it goes after when they're on, without needing them; one before it is said, with where to move it.", "type": "array", "items": PACK_ID},
            "holds": {"description": "Settings the pack holds while it's on, by config key (game.element_quick_select, input.controls, input.camera, packs.<pack>.<setting>): only a character's settings, each at a value it can take; shown greyed with the pack's name, never kept as the character's (docs/DOCUMENTS.md, \"Pack settings\"). Two packs holding one at different values: the later one's.", "type": "object", "propertyNames": {"pattern": "^[a-z0-9_]+(\\.[a-z0-9_]+)+$"}, "additionalProperties": {"type": ["boolean", "number", "string"]}},
            "settings": {
                "description": "What the pack lets the player choose, in the Options' Mods page (docs/DOCUMENTS.md, \"Pack settings\"; noktus::packs::ReadSetting). The player's choice, kept in config.json, is written at each of a setting's fields as its documents are read at the next start; a live setting's applies at once, read where the game asks it. A setting that can't be read is said and left out; its text is the pack's lang/ strings pack.<id>.setting.<setting>, .help and .choice.<choice>.",
                "type": "array",
                "items": {
                    "type": "object",
                    "properties": {
                        "id": {"description": "The setting's ID: lower-case letters, digits and underscores; once in the pack.", "type": "string", "pattern": "^[a-z0-9_]+$"},
                        "type": {"description": "switch (true or false), choice (one of its choices, each writing its value) or number (from least to most in steps).", "enum": ["switch", "choice", "number"]},
                        "default": {"description": "Its value until the player chooses: a switch's true or false, a choice's id, a number on its steps."},
                        "choices": {"description": "A choice's: each an id (its text pack.<pack>.setting.<setting>.choice.<id>) and the value written for it.", "type": "array", "minItems": 1,
                                    "items": {"type": "object", "properties": {"id": {"type": "string", "pattern": "^[a-z0-9_]+$"}, "value": {}}, "required": ["id", "value"], "additionalProperties": False}},
                        "least": {"description": "A number's least.", "type": "number"},
                        "most": {"description": "A number's most, not below least.", "type": "number"},
                        "step": {"description": "A number's step, above 0; 1 if left out.", "type": "number", "exclusiveMinimum": 0},
                        "sets": {"description": "Where its value is written: documents of the pack's own, by their path from its folder, and a field in each as a JSON pointer. A field the document lacks is said, and that setting left out of it.", "type": "array", "minItems": 1,
                                 "items": {"type": "object", "properties": {
                                     "document": {"type": "string", "pattern": "^gameplay/(?!.*\\.\\.)[^\\\\]+\\.json$", "description": "gameplay/....json, the pack's own."},
                                     "field": {"type": "string", "pattern": "^/", "description": "A JSON pointer: /field/0/inner."}},
                                     "required": ["document", "field"], "additionalProperties": False}},
                        "live": {"description": "true: applies at once, written into no documents, its value read where the game asks it (a pack scene's replaces.setting, docs/UI_FRAMEWORK.md); such a setting has no sets.", "type": "boolean"},
                        "character": {"description": "true: each character's own, chosen in the New Game window and kept with its saves (docs/DOCUMENTS.md, \"Pack settings\"); one that sets fields sets only gameplay/qol/features.json or the item tables' patches, which the game reads again as a character loads.", "type": "boolean"},
                    },
                    "required": ["id", "type", "default"],
                    "additionalProperties": False,
                    "allOf": [
                        {"if": {"properties": {"live": {"const": True}}, "required": ["live"]}, "then": {"not": {"required": ["sets"]}}, "else": {"required": ["sets"]}},
                        {"if": {"properties": {"type": {"const": "switch"}}}, "then": {"properties": {"default": {"type": "boolean"}}}},
                        {"if": {"properties": {"type": {"const": "choice"}}}, "then": {"required": ["choices"], "properties": {"default": {"type": "string"}}}},
                        {"if": {"properties": {"type": {"const": "number"}}}, "then": {"required": ["least", "most"], "properties": {"default": {"type": "number"}}}},
                    ],
                },
            },
        },
        "required": ["schema_version", "kind"],
        "additionalProperties": False,
    }))
add(document("mod_report", "Noktus mod report",
    "<save>/mod_report.json: what the game found in the packs as it last started (platform/mod_report.cpp; docs/DOCUMENTS.md, \"What is reported\"), written by the game for the launcher and tools. Not a pack's file.",
    {
        "type": "object",
        "properties": {
            "schema_version": {"const": 1},
            "kind": {"const": "mod_report"},
            "order": {"description": "The packs switched on and found, by folder, in datapacks.json's order (the later winning), loaded or not.", "type": "array", "items": {"type": "string"}},
            "entries": {"type": "array", "items": {
                "type": "object",
                "properties": {
                    "kind": {"description": "problem (something a pack holds that couldn't be used, or was left out), refused (a pack not loaded) or conflict (two packs set one thing, the later winning).", "enum": ["problem", "refused", "conflict"]},
                    "source": {"description": "The file or pack it is about, as the log names it; for a conflict, the winner's.", "type": "string"},
                    "message": {"type": "string"},
                    "part": {"description": "A conflict's: what both set, as \"vanilla:bread vol\" or a file's path in the packs.", "type": "string"},
                    "values": {"description": "A conflict's: each pack's, the earlier first, the winner last; value null for a file or an addition to a list.", "type": "array", "items": {
                        "type": "object", "properties": {"source": {"type": "string"}, "value": {}}, "required": ["source", "value"], "additionalProperties": False}},
                },
                "required": ["kind", "source", "message"],
                "additionalProperties": False,
            }},
        },
        "required": ["schema_version", "kind", "order", "entries"],
        "additionalProperties": False,
    }))


# ---- the game's dumps for tool makers (docs/MODDING.md, "What the dumps hold") ----

def entries(description, properties):
    """A list of objects, each with every field given (the dumps write them all)."""
    return {"description": description, "type": "array", "items": {"type": "object", "properties": properties, "required": list(properties), "additionalProperties": False}}


LUAU = "A Luau type, as the declarations (tools/datapacks/noktus.d.luau) write it"
WORD = {"type": "string", "pattern": "^[a-z][a-z0-9_]*$"}
OF = {"description": "The kind of thing its scripts are attached to (script_attach's of; species stands for monster too).", "enum": ["item", "species", "dungeon", "town", "fish", "villager"]}
ROUTED_BY = {"description": "The field naming the thing whose attached scripts hear it: item, species, dungeon or town (a villager's, their town).", **WORD}
SINCE = {"description": "The game's version it came in (1.0.0): a later version adds names and never takes one away (docs/MODDING.md, \"What stays working\").", "type": "string", "pattern": "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$"}
HOOK_ID = "^vanilla:[a-z0-9_]+\\.[a-z0-9_.]+$"
ALSO_BY = {"description": "The number field after routed_by, for a thing named by two (villager: their number in the town); \"\" for none.", "type": "string", "pattern": "^([a-z][a-z0-9_]*)?$"}
add(document("script_api", "Noktus script API dump",
    "What darkcloud --dump-script-api FILE writes (script::DumpCalls, port/src/script/api.cpp): every call scripts make, event they hear, and attached script's handler and decision, for tools. tools/datapacks/script_api.json is that file, kept the same by a test. docs/SCRIPTING.md describes each; docs/SCRIPT_API.md is its index. Not read by the game.",
    {
        "type": "object",
        "properties": {
            "schema_version": {"description": "The dump's form, 1.", "const": 1},
            "kind": {"const": "script_api"},
            "calls": entries("Every call, the runtime's first (events, hooks, waiting, session, api), then the game's, then the save's store.", {
                "name": {"description": "Its name after game.: its domain, a dot and its own name (items.give, made as game.items.give).", "type": "string", "pattern": "^[a-z][a-z0-9_]*\\.[a-z][a-z0-9_]*$"},
                "summary": {"description": "One line: what it does.", "type": "string"},
                "takes": {"description": LUAU + ": its parameter list, most a table of named fields, (request: {id: string, count: number?}); () for none.", "type": "string", "pattern": "^\\("},
                "returns": {"description": LUAU + ": what it returns when it succeeds. On a failure every call returns nil, a message and a code (docs/SCRIPTING.md, \"Failures\").", "type": "string"},
                "phase": {"description": "When it may be made (script::Phase): any, whenever a script runs; play, while a save is being played (not on the title, nor as the game starts); save, a save's store calls, from the moment it loads; free, while the player walks freely, with no menu, talk, event, fishing or game over in progress (the calls that change the save). Made at another time it returns the code phase_violation.", "enum": ["any", "play", "save", "free"]},
                "permission": {"description": "game.read leaves the game as it is (it may still subscribe, add a handler or wait); game.write changes the game or what it shows, and a hook's handler can't make it (phase_violation).", "enum": ["game.read", "game.write"]},
                "since": SINCE,
            }),
            "events": entries("Every event, in the order the game declares them.", {
                "name": {"description": "What scripts subscribe to: game.<area>.<event>, or game.<event>.", "type": "string", "pattern": "^game\\.[a-z][a-z0-9_.]*$"},
                "alias": {"description": "The name MoonFactory's API gives it where that differs, which subscribes to it too (docs/SCRIPTING.md, \"Packs written for MoonFactory\"); \"\" for none.", "type": "string"},
                "summary": {"description": "One line: when it's sent.", "type": "string"},
                "payload": {"description": LUAU + ": the payload's fields as a table type, every field always there (\"none\" where a word or an ID has none).", "type": "string", "pattern": "^\\{"},
                "since": SINCE,
            }),
            "handlers": entries("Every on_ handler an attached script may have: the event it hears for its thing (docs/SCRIPTING.md, \"Scripts attached to things\").", {
                "of": OF,
                "name": {"description": "The handler's name, on_ and a word.", "type": "string", "pattern": "^on_[a-z0-9_]+$"},
                "event": {"description": "The event it hears, as events' name.", "type": "string", "pattern": "^game\\."},
                "routed_by": ROUTED_BY,
                "also_by": ALSO_BY,
                "since": SINCE,
            }),
            "decisions": entries("Every decide_ handler an attached script may have: the hook it takes part in for its thing (docs/SCRIPTING.md, \"Scripts attached to things\").", {
                "of": OF,
                "name": {"description": "The handler's name, decide_ and the hook's own name.", "type": "string", "pattern": "^decide_[a-z0-9_]+$"},
                "hook": {"description": "The hook, as hooks.json's id (vanilla:item.pickup).", "type": "string", "pattern": HOOK_ID},
                "routed_by": ROUTED_BY,
                "also_by": ALSO_BY,
                "since": SINCE,
            }),
        },
        "required": ["schema_version", "kind", "calls", "events", "handlers", "decisions"],
        "additionalProperties": False,
    }))
HOOK_FIELDS = {"description": "Each field by name, and the kind of value it holds: number, or a word naming a kind of value (item, item_or_none, species, character, flag...); docs/HOOKS.md's row for the hook says what each holds.",
               "type": "object", "additionalProperties": WORD}
add(document("hook_points", "Noktus hooks dump",
    "What darkcloud --dump-hooks FILE writes (hooks::Dump, port/src/hooks/hooks.cpp): every hook, the game's decisions packs take part in (docs/HOOKS.md), for tools. tools/datapacks/hooks.json is that file, kept the same by a test; hook_rule's schema is built from it. Not read by the game.",
    {
        "type": "object",
        "properties": {
            "schema_version": {"description": "The dump's form: 2, the version of the game's documents (native_config::kBaseVersion), which it takes.", "const": 2},
            "kind": {"const": "hook_points"},
            "hooks": entries("Every hook, by ID.", {
                "id": {"description": "The hook's ID: vanilla: and its area and name (vanilla:combat.monster_damage).", "type": "string", "pattern": HOOK_ID},
                "kind": {"description": "value, a value the game is about to use, which handlers change; event, a happening: before handlers may change its outputs and, where cancellable, cancel it; then after handlers hear what happened, or cancelled handlers what didn't. An event with no outputs and no cancel is a notice, of something that has happened: only after handlers hear it.", "enum": ["value", "event"]},
                "phase": {"description": "The phase it's declared in, as MoonFactory's API names them: simulation for every hook now.", **WORD},
                "input": HOOK_FIELDS | {"description": "What a handler sees. " + HOOK_FIELDS["description"]},
                "output": HOOK_FIELDS | {"description": "What a handler may change. " + HOOK_FIELDS["description"]},
                "cancellable": {"description": "Whether a before handler may stop it (an event's cancelled).", "type": "boolean"},
                "rules": {"description": "Whether hook_rule documents may change it (a value hook with a number or an ID to change).", "type": "boolean"},
                "script": {"description": "What a script's handler of it sees, in order: each field's name and Luau type (number, string, boolean, or a list's table type), cancelled last where it may cancel; null for a hook scripts don't take (a notice, or a value hook a script can't see whole).",
                           "anyOf": [{"type": "null"}, {"type": "array", "items": {"type": "object", "properties": {"name": WORD, "type": {"type": "string", "minLength": 1}}, "required": ["name", "type"], "additionalProperties": False}}]},
                "since": SINCE,
                "summary": {"description": "One line: what it decides.", "type": "string"},
            }),
        },
        "required": ["schema_version", "kind", "hooks"],
        "additionalProperties": False,
    }))

S16_PATTERN = "-?0*(?:[0-9]{1,4}|[12][0-9]{4}|3[01][0-9]{3}|32[0-6][0-9]{2}|327[0-5][0-9]|3276[0-7])|-0*32768"
add(document("lang", "Noktus language file",
    "lang/<language>.json in a pack, beside the game or in the save folder: text by key (LocalizeParse, port/src/localize/localize.cpp). A key ending in a number is a message: the message file's key, a dot and an s16 id. Any other key is one of the port's own strings (options.*, quest.<id>.<name>...). A file that cannot be read is left out whole.",
    {
        "type": "object",
        "propertyNames": {
            "description": "A message key (file key, a dot, an s16 id) or a string key whose last part is not a number.",
            "pattern": f"^(?:.+\\.(?:{S16_PATTERN})|(?:.*\\.)?(?:-|(?![-0-9]+$)[^.]*))$",
        },
        "additionalProperties": {"type": "string", "description": "UTF-8 text. \\n breaks a line, {{ is a {, control codes are in braces: {page}, {cyan}...{/color}, %1 for an argument (docs/LOCALIZATION.md)."},
    }))
add(document("lang_patches", "Noktus language patches",
    "lang/patches/*.json beside the game or in the save folder (not in packs): changes to the disc's messages (LocalizeParsePatches).",
    {
        "type": "object",
        "properties": {"patches": {"type": "array", "items": {
            "type": "object",
            "properties": {
                "file": {"description": "The path the game loads (dun/script/d01/d01_3.mes) or the message file's key.", "type": "string"},
                "id": {"description": "The message id, an s16.", "type": "integer", "minimum": -32768, "maximum": 32767},
                "original": {"description": "FNV-1a 64 hash of the disc's message as 16 hex digits; the patch applies only when it matches.", "type": "string", "pattern": "^[0-9a-f]{16}$"},
                "text": {"description": "Replaces the message whole.", "type": "string"},
                "replace": {"description": "[find, with] pairs, find not empty.", "type": "array", "minItems": 1, "items": {"type": "array", "prefixItems": [{"type": "string", "minLength": 1}, {"type": "string"}], "minItems": 2, "maxItems": 2}},
            },
            "required": ["file", "id"],
            "oneOf": [{"required": ["text"]}, {"required": ["replace"]}],
            "additionalProperties": False,
        }}},
        "required": ["patches"],
        "additionalProperties": False,
    }))

# ---- config.json (port/src/platform/config.cpp Apply) ----


def any_case(value):
    return "".join(f"[{c.lower()}{c.upper()}]" if c.isalpha() else re.escape(c) for c in value)


def ci_enum(values, description, default=None):
    """A string the reader lower-cases before it compares: the enum for completion, any case accepted."""
    schema = {
        "description": (description + " Read in any case.").strip(),
        "anyOf": [{"enum": values}, {"type": "string", "pattern": "^(?:" + "|".join(any_case(v) for v in values) + ")$"}],
    }
    if default is not None:
        schema["default"] = default
    return schema


BOOL = {"type": "boolean"}


def b(description, default=None):
    schema = {"type": "boolean", "description": description}
    if default is not None:
        schema["default"] = default
    return schema


def positive(description):
    return {"type": "number", "exclusiveMinimum": 0, "description": description}


SHADOW = {"description": "Percent, rounded to a step of 5 and clamped to 0 to 100; older files' \"soft\" (50) and \"deep\" (100) are read too.", "anyOf": [{"type": "number", "minimum": 0, "maximum": 100}, {"enum": ["soft", "deep"]}]}
config_sections = {
    "game": {
        "tick_rate": positive("Ticks a second, above 0."),
        "debug_mode": b("", False),
        "qte_always_win": b("", False),
        "element_quick_select": b("", False),
        "swap_keeps_lock_on": b("", False),
        "autosave": b("", True),
        "text_wipe": b("The developer text comparison tool.", False),
        "language": ci_enum(["ask", "english", "francais", "deutsch", "italiano", "espanol"], "ask, or a language's name.", "ask"),
        "save_cursor_position": b("", True),
        "message_speed": ci_enum(["normal", "fast"], "", "normal"),
        "clock": b("", True),
        "time_speed": ci_enum(["normal", "fast"], "", "normal"),
        "map": {"description": "The dungeon map's density, 1 to 3; 0 hides it.", "type": "integer", "minimum": 0, "maximum": 3, "default": 2},
        "enemy_damage": b("", True),
        "player_damage": b("", True),
        "enemy_hp": b("", True),
        "names": b("", True),
    },
    "video": {
        "text_shadow": {**SHADOW, "default": 50},
        "glyph_shadow": {**SHADOW, "default": 25},
        "name_shadow": {**SHADOW, "default": 50},
        "floor_shadow": {**SHADOW, "default": 50},
        "boss_shadow": {**SHADOW, "default": 50},
        "present_mode": ci_enum(["fifo", "mailbox", "immediate"], ""),
        "interpolation": b("", True),
        "max_fps": {"type": "number", "minimum": 0, "description": "0 or more."},
        "width": {"type": "integer", "minimum": 0, "maximum": 2147483647},
        "height": {"type": "integer", "minimum": 0, "maximum": 2147483647},
        "fullscreen": BOOL,
        "render_height": {"type": "integer", "minimum": 0, "maximum": 100000, "default": 0},
        "aspect": ci_enum(["auto", "4:3"], "", "auto"),
        "ui_scale": {"type": "number", "minimum": 0.25, "maximum": 4, "default": 1},
        "render_scale": {"type": "number", "minimum": 0.25, "maximum": 1, "default": 1, "description": "Of the window's size."},
        "show_fps": BOOL,
        "fps_detail": ci_enum(["fps", "ticks", "all"], ""),
        "detail_distance": {"type": "number", "minimum": 0, "default": 0, "description": "0 for no limit."},
        "shadow_distance": {"type": "number", "minimum": 0, "default": 0, "description": "0 for no limit."},
        "anisotropy": {"enum": [0, 2, 4, 8, 16], "default": 16},
        "anti_aliasing": ci_enum(["off", "smaa", "taa", "smaa_t2x"], "smaa_t2x, dropped, reads as smaa.", "smaa"),
        "supersampling": {"enum": [1, 2, 4], "default": 1},
        "hdr": ci_enum(["off", "hdr10", "scrgb"], "", "off"),
        "hdr_paper_white": {"type": "integer", "minimum": 0, "maximum": 10000, "default": 0, "description": "Nits; 0 asks the system."},
        "hdr_peak": {"type": "integer", "minimum": 0, "maximum": 10000, "default": 0, "description": "Nits; 0 asks the system."},
        "soft_focus": b("", True),
        "cloth": ci_enum(["original", "enhanced"], "", "enhanced"),
        "high_detail_meshes": b("The High Detail Meshes pack's models in place of the game's own (its plants, docs/VEGETATION.md); false draws the game's own at once. Without the pack on, nothing changes.", True),
        "vegetation": {**ci_enum(["original", "enhanced", "generated"], "Older files' high_detail_meshes, read where it isn't given: enhanced (or generated, earlier still) is true, original false.", "enhanced"), "deprecated": True},
        "cloth_enhanced_once": b("Written by the game: a file without it was saved before Enhanced cloth became the default, and has cloth turned to enhanced once (ConfigParse)."),
        "pack_textures": ci_enum(["full", "game"], "Packs' textures at the detail they give (full) or at the game's own size (game).", "full"),
        "reflections": ci_enum(["screen", "planar"], "", "planar"),
        "shadow_quality": ci_enum(["low", "medium", "high", "ultra"], "", "high"),
        "surface_detail": b("The world's surfaces drawn with their normal and occlusion maps.", True),
        "grass": b("Ground grass on the towns' grass (docs/GRASS.md). A file without it takes the Quality preset its other rows match (ConfigParse).", True),
        "vegetation_distance": ci_enum(["near", "medium", "far"], "How far round the player the grass is full, and how far it reaches.", "medium"),
        "ambient_occlusion": b("", True),
        "lights": {"enum": [32, 64, 128, 256], "default": 256},
        "water": ci_enum(["original", "real"], "", "real"),
        "glow": b("", True),
        "quality_settled": b("", True),
        "text_font": {"deprecated": True, "description": "Obsolete; read and ignored."},
        "render_thread": {"deprecated": True, "description": "Of a renderer that has gone; read and ignored."},
        "renderer": {"deprecated": True, "description": "Of a renderer that has gone; read and ignored."},
        "vsync": {"deprecated": True, "type": "boolean", "description": "Older files: true is present_mode fifo, false immediate."},
    },
    "audio": {
        "master_volume": {"type": "number", "minimum": 0, "maximum": 1, "description": "Clamped to 0 to 1."},
        "sound": {"description": "stereo, mono (in any case), 5.1, 7.1, or older files' surround (5.1).", "anyOf": [{"enum": ["stereo", "mono", "5.1", "7.1", "surround"]}, {"type": "string", "pattern": "^(?:" + any_case("stereo") + "|" + any_case("mono") + ")$"}]},
        "soundtrack": ci_enum(["ps2", "custom"], ""),
        "interpolation": ci_enum(["ps2", "cubic"], "", "cubic"),
        "surround": {"deprecated": True, "type": "boolean", "description": "Older files; sound now takes 5.1."},
    },
    "input": {
        "mouse_sensitivity": positive("Above 0."),
        "stick_sensitivity": positive("Above 0."),
        "stick_invert_x": BOOL,
        "stick_invert_y": BOOL,
        "dead_zone": ci_enum(["axial", "radial"], "", "radial"),
        "dead_zone_size": {"type": "number", "minimum": 0, "maximum": 0.4, "description": "The share of a stick's travel the game doesn't read (0.15 by default; retail's was about 0.29)."},
        "camera": ci_enum(["original", "modern"], "modern: the right stick turns and tilts the third-person cameras at a speed, the stick up looking up; original: the PS2's camera.", "modern"),
        "camera_speed_x": {"type": "integer", "minimum": 1, "maximum": 10, "description": "How fast the Modern camera turns at the stick's full tilt (5 by default: 210 degrees a second)."},
        "camera_speed_y": {"type": "integer", "minimum": 1, "maximum": 10, "description": "How fast the Modern camera tilts at the stick's full tilt (5 by default: 120 degrees a second)."},
        "controls": ci_enum(["type_a", "type_b"], "The field's button layout: type_a the PS2's; type_b a modern action game's (R1 attacks, L1 guards, Cross interacts, R3 locks on or recentres, a flick of the right stick changes target, L2 first person).", "type_a"),
        "camera_auto_turn": {"type": "boolean", "description": "The Modern camera swings behind a walking character as the PS2's does (false by default)."},
        "gyro": ci_enum(["off", "always", "first_person", "held"], ""),
        "gyro_sensitivity": positive("Above 0."),
        "gyro_invert_x": BOOL,
        "gyro_invert_y": BOOL,
        "mouse_invert_y": BOOL,
        "mouse_capture": BOOL,
        "mouse_zoom": BOOL,
        "touchpad": BOOL,
        "touchpad_sensitivity": positive("Above 0."),
        "lightbar": BOOL,
        "rumble_strength": {"type": "number", "minimum": 0, "maximum": 1},
        "glyphs": {"enum": ["new", "original"], "description": "Case-sensitive."},
        "glyph_device": {"enum": ["auto", "ps3", "ps4", "ps5", "ps5color", "xbox", "switch", "steamdeck", "steamcontroller", "keyboard"], "description": "Case-sensitive."},
        "mouse_camera_return": {"type": "number", "minimum": 0, "maximum": 1, "default": 0.2, "description": "0 holds height, 1 is retail's rate."},
        "mouse_release": {"description": "A key or a list of keys.", "anyOf": [{"type": "string"}, {"type": "array", "items": {"type": "string"}}]},
        "vibration": b("", True),
        "bindings": {"description": "Action (lower-cased) to a key or a list of keys; one that is neither is ignored.", "type": "object", "additionalProperties": {"anyOf": [{"type": "string"}, {"type": "array", "items": {"type": "string"}}]}},
        "pack_bindings": {"description": "A pack's action (pack:action, docs/SCRIPTING.md input.bind) to the keys, mouse buttons or gamepad buttons the player chose for it on the Mods page; an action left out is on the pack's own keys.", "type": "object", "additionalProperties": {"anyOf": [{"type": "string"}, {"type": "array", "items": {"type": "string"}}]}},
    },
    "discord": {"rich_presence": b("", True)},
}
for section in config_sections.values():
    for key, value in section.items():
        if not value.get("description"):
            value.pop("description", None)
add(document("config", "Noktus config.json",
    "config.json in the save folder: the game's settings, section.key (ConfigParse and Apply, port/src/platform/config.cpp). Comments are allowed. A value the game cannot read is reported (\"config.json: ignoring ...\") and the default kept.",
    {
        "type": "object",
        "properties": {name: {"type": "object", "properties": keys, "additionalProperties": False} for name, keys in config_sections.items()},
        "additionalProperties": False,
    }))
add(document("soundtrack", "Noktus custom soundtrack",
    "soundtrack/soundtrack.json beside the game: recordings that play in place of sequences by name (ReadMapping, port/src/sound/soundtrack.cpp). Comments are allowed; an entry that cannot be read is reported and left out.",
    {
        "type": "object",
        "properties": {
            "version": {"const": 1},
            "overrides": {"description": "Sequence name to recording.", "type": "object", "additionalProperties": {
                "type": "object",
                "properties": {
                    "file": {"description": "The recording, relative to the soundtrack folder.", "type": "string"},
                    "gain": {"type": "number", "default": 1},
                    "loop": {"type": "boolean", "default": True},
                    "loop_start": {"type": "number", "default": 0, "description": "Seconds."},
                    "loop_end": {"type": "number", "default": 0, "description": "Seconds."},
                },
                "required": ["file"],
                "additionalProperties": False,
            }},
        },
        "required": ["version", "overrides"],
        "additionalProperties": False,
    }))
add(gameplay(
    "music", "Noktus pack music",
    "gameplay/audio/music.json: recordings a pack plays in place of the game's sequences, by their file names (sound::LoadPackMusic, port/src/sound/soundtrack.cpp; docs/SOUNDTRACK.md, \"From packs\"). Every pack's is read, the lowest priority's first; a later pack's entry for a sequence replaces an earlier one's, said as a conflict. They play whatever Audio, Soundtrack says; under Custom the player's own soundtrack.json wins where it names the same sequence. A document with an entry that can't be used is refused whole.",
    {"overrides": {"description": "Sequence file name (DC_AUDIO_TRACE=1 prints them as they play, such as e01a_a.sq) to recording.", "type": "object", "additionalProperties": obj({
        "file": {"allOf": [{"$ref": "#/$defs/pack_path"}, {"pattern": "\\.([wW][aA][vV]|[fF][lL][aA][cC]|[oO][gG][gG])$", "patternErrorMessage": "Should end in .wav, .flac or .ogg"}],
                 "description": "The recording, WAV, FLAC or Ogg Vorbis, a path in the packs (the highest-priority pack's file). A path no pack holds refuses the document."},
        "gain": {"description": "Volume multiplier, with the game's sequence volume. 1 if left out.", "type": "number", "default": 1},
        "loop": {"description": "Whether it repeats. True if left out.", "type": "boolean", "default": True},
        "loop_start": {"description": "Where the repeating section starts, in seconds. 0 if left out.", "type": "number", "default": 0},
        "loop_end": {"description": "Where it ends, in seconds; 0 or left out, the recording's end.", "type": "number", "default": 0},
    }, ["file"])}},
    ["overrides"]))

add(gameplay(
    "tag", "Noktus tag",
    "gameplay/tags/<namespace>.<name>.json: a group of items, monster species or fish species that any pack can add to, named by documents' lists as #namespace:name (tags::Load, port/src/tags/tags.cpp; docs/DOCUMENTS.md, \"Tags\"). Every pack's file of one tag is merged, the lowest priority's first. The file must be named for its ID, ':' and '/' as '.'. A pack may add to the game's own #vanilla:trait/<trait> tags, which the game's rules ask (thrown, eaten or drunk, kept), but not replace them; it gives no other vanilla: tag.",
    {"id": {"description": "The tag's ID: namespace:name, with / between a name's parts.", "type": "string", "pattern": "^[a-z0-9_]+:[a-z0-9_]+(/[a-z0-9_]+)*$"},
     "of": {"description": "What it groups: items, monster species (\"species\", or \"monster\", the same) or fish species; every pack's file of the tag must say the same.", "enum": ["item", "species", "monster", "fish"]},
     "replace": {"description": "Throws away what earlier packs gave the tag, said as a conflict. False if left out.", "type": "boolean", "default": False},
     "values": {"description": "Its members: IDs, and tags whose members it takes in their place. An ID nothing loaded has is reported and left out; a loop is reported.", "type": "array",
                "items": {"anyOf": [{"$ref": "#/$defs/namespaced_id"}, {"$ref": "#/$defs/tag_ref"}]}},
     "optional": {"description": "Members that are left out without a word where nothing loaded has them: another pack's, without depending on it.", "type": "array",
                  "items": {"anyOf": [{"$ref": "#/$defs/namespaced_id"}, {"$ref": "#/$defs/tag_ref"}]}}},
    ["id", "of"]))

# A villager as a script_attach names them: their town (its ID, or its bare name), /, and the dialog framework's number.
VILLAGER_THING = "^([a-z0-9_]+:)?[a-z0-9_]+/(1[0-5]|[0-9])$"

add(gameplay(
    "script_attach", "Noktus script_attach",
    "gameplay/scripts/<namespace>.<name>.json: attaches one of the pack's own Luau scripts to things of one kind, named by ID or tag (script::ReadAttachments, port/src/script/attach.cpp; docs/SCRIPTING.md, \"Scripts attached to things\"). Each thing gets its own instance (self): the script's on_ handlers for its kind hear the thing's events, and its decide_ handlers take part in the game's decisions about it. The file must be named for its ID, ':' as '.'. One that can't be used is reported and left out.",
    {"id": {"$ref": "#/$defs/custom_id", "description": "The attachment's ID, in the pack's namespace."},
     "of": {"description": "The kind of things: their handlers are the kind's (docs/SCRIPTING.md). Monster species are \"species\" (or \"monster\", the same, as tags may name them).", "enum": ["item", "species", "monster", "dungeon", "town", "fish", "villager"]},
     "things": {"description": "The things: IDs, or tags of items, species and fish; a villager as their town's ID, / and their number from 0 to 15 (vanilla:norune/3). One nothing loaded has refuses the document.", "type": "array", "minItems": 1,
                "items": {"anyOf": [{"$ref": "#/$defs/namespaced_id"}, {"$ref": "#/$defs/tag_ref"}, {"type": "string", "pattern": VILLAGER_THING}]}},
     "script": {"description": "The pack's script: a .luau file under its scripts/, not its main script.", "type": "string",
                "pattern": "^scripts/([A-Za-z0-9_-][A-Za-z0-9_.-]*/)*[A-Za-z0-9_-]+\\.luau$", "not": {"pattern": "^scripts/main\\.luau$"}},
     "properties": {"description": "Values of properties the script declares (its properties table), each of the type of the script's default.", "type": "object",
                    "additionalProperties": {"type": ["number", "string", "boolean"]}}},
    ["id", "of", "things", "script"], None,
    # Tags group items, species and fish: dungeons and towns are named by their IDs, villagers by their town's and their number.
    {"allOf": [{"if": {"properties": {"of": {"enum": ["item", "species", "monster", "fish"]}}, "required": ["of"]},
                "then": {"properties": {"things": {"items": {"anyOf": [{"$ref": "#/$defs/namespaced_id"}, {"$ref": "#/$defs/tag_ref"}]}}}}},
               {"if": {"properties": {"of": {"enum": ["dungeon", "town"]}}, "required": ["of"]},
                "then": {"properties": {"things": {"items": {"$ref": "#/$defs/namespaced_id"}}}}},
               {"if": {"properties": {"of": {"const": "villager"}}, "required": ["of"]},
                "then": {"properties": {"things": {"items": {"type": "string", "pattern": VILLAGER_THING,
                                                             "patternErrorMessage": "Should be a town's ID, / and the villager's number from 0 to 15 (vanilla:norune/3)."}}}}}]}))

# ---- hook rules (port/src/hooks/hooks.cpp, docs/HOOKS.md), from the hooks' declarations (darkcloud --dump-hooks) ----

HOOKS = json.loads((HERE / "hooks.json").read_text())["hooks"]
# How a rule's if names each kind of input; numbers aren't matched on, but for ID-like ones, given as whole numbers
# (hooks::FieldAccess::whole_number).
HOOK_MATCH = {
    "character": {"enum": ["toan", "xiao", "goro", "ruby", "ungaga", "osmond", "item", "none"]},
    # A party member alone, where no thrown item stands for one (item/hooks.cpp).
    "party_character": {"enum": ["toan", "xiao", "goro", "ruby", "ungaga", "osmond"]},
    "item": {"$ref": "#/$defs/item_or_tag"},
    "element": {"enum": ["fire", "ice", "thunder", "wind", "holy", "none"]},
    "species": {"anyOf": [{"$ref": "#/$defs/monster_id"}, {"$ref": "#/$defs/tag_ref"}]},
    "item_or_none": {"anyOf": [{"$ref": "#/$defs/item_or_tag"}, {"const": "none"}]},
    "drop_kind": {"enum": ["none", "key", "rare", "attachment", "money"]},
    "dungeon": {"enum": DUNGEON_IDS},
    "floor_side": {"enum": ["front", "back"]},
    "box_size": {"enum": ["small", "large"]},
    "box_source": {"enum": ["drawn", "given"]},
    # A floor's limit on the party, and whether it's the script's fixed one or the game's roll (dungeon/hooks.cpp).
    "floor_limit": {"enum": ["none", "toan", "xiao", "goro", "ruby", "ungaga", "osmond", "no_weapon_change", "thirst"]},
    "limit_source": {"enum": ["fixed", "rolled"]},
    "dungeon_floor": {"type": "integer", "minimum": 1, "maximum": 25},
    # Any dungeon floor the party can stand on, the Demon Shaft's 100 among them (dungeon/hooks.cpp, thirst_drain).
    "any_floor": {"type": "integer", "minimum": 1, "maximum": 100},
    # A Georama part by its number in its town, 0 to 23 (georama/hooks.cpp).
    "georama_part": {"type": "integer", "minimum": 0, "maximum": 23},
    "part_kind": {"enum": ["building", "road", "river", "lake"]},
    # What made a hit, its step, a monster's attack by its action and point (combat/hits.hpp, combat/hooks.cpp).
    "move": {"enum": ["none", "combo", "finisher", "charged", "special", "shot", "thrown", "blast", "trap", "attack"]},
    "move_step": {"type": "integer", "minimum": 0, "maximum": 99},
    # The player's action by its key table's number, and which of an action's stamina a hook asks (combat/hooks.cpp).
    "player_action": {"type": "integer", "minimum": 0, "maximum": 255},
    "stamina_kind": {"enum": ["needs", "cost"]},
    # The player's reaction to a hit and the gauge's refill (vanilla:combat.player_damage's outputs).
    "player_reaction": {"enum": ["retail", "none"]},
    "stance": {"enum": ["armored", "open"]},
    "stamina_refill": {"enum": ["full", "keep"]},
    "monster_action": {"type": "integer", "minimum": -1, "maximum": 255},
    "point": {"type": "string", "minLength": 1},
    # A shop by its ID (the game's or a pack's), its keeper among the game's, and a price's side (shop/hooks.cpp).
    "shop": {"anyOf": [{"enum": SHOP_IDS}, {"$ref": "#/$defs/custom_id"}]},
    "keeper": {"enum": SHOP_KEEPERS},
    "price_side": {"enum": ["buy", "sell"]},
    # What gives the party money (economy/hooks.cpp).
    "money_source": {"enum": ["pickup", "shop_sale", "shop_deal", "trap_circle", "quest"]},
    # What takes the party's money (economy/hooks.cpp).
    "money_spent": {"enum": ["shop_buy", "shop_deal", "escape_fee", "stolen", "trap_circle", "defeat", "quest"]},
    # Where an item is used from, and which of its amounts (item/hooks.cpp).
    "use_source": {"enum": ["menu", "quick_slot"]},
    "use_effect": {"enum": ["heal", "water", "max_hp", "max_water", "defense", "bag"]},
    # A hit on the player: where it came from, its kind by what the game does with it, the guard, and the formula (combat/hooks.cpp).
    "player_hit_source": {"enum": ["blow", "shot", "other"]},
    "hit_kind": {"enum": ["knockdown", "flinch", "brief"]},
    "guard": {"enum": ["open", "guarded"]},
    "guard_timing": {"enum": ["none", "held", "perfect"]},
    "damage_formula": {"enum": ["defense", "half"]},
    # A villager's talk: the town with villagers, the villager by number, the talk's choice prompt and a message by its id
    # (dialog/hooks.cpp).
    "town": {"enum": TOWN_IDS[:5]},
    "villager": {"type": "integer", "minimum": 0, "maximum": 15},
    "talk_prompt": {"enum": ["none", "choice", "shop", "event", "shops"]},
    "talk_message": {"type": "integer", "minimum": 0, "maximum": 32767},
}
# What set gives each kind of output; multiply and add take only numbers (hooks::Point::Compile).
HOOK_SET = {
    "number": {"type": "number"},
    "item_or_none": {"description": "An item's ID, or none.", "anyOf": [{"$ref": "#/$defs/item_id"}, {"const": "none"}]},
    "item": {"description": "An item's ID.", "$ref": "#/$defs/item_id"},
    "floor_limit": {"description": "A floor's limit a rule may give: none, no_weapon_change or thirst (a character's only as the game gives it).",
                    "enum": ["none", "no_weapon_change", "thirst"]},
    "talk_message": {"description": "A message of the conversation's message file, by its id: the disc's, or one a pack's lang files add.",
                     "type": "integer", "minimum": 0, "maximum": 32767},
    "player_reaction": {"description": "retail (the character reacts as the game would), or none (it takes the hit and carries on with its action; not a lethal or guarded hit).", "enum": ["retail", "none"]},
    "stamina_refill": {"description": "full (the gauge fills to 100, as retail's hit does), or keep (it stays as it was).", "enum": ["full", "keep"]},
}
HOOK_DEFS = {
    **WORLD_DEFS,
    "monster_id": MONSTER_ID,
    "change": {"description": "Each output the rule changes, and the number, or for set an ID where the output takes one (hooks::Rule).", "type": "object", "minProperties": 1},
}
# Rules adjust only the hooks the dump says take them (hooks::Hook::TakesRules): value hooks with a number or an ID to change.
# An event, or a value hook of a list (shop.stock), takes handlers from code and scripts.
VALUE_HOOKS = [hook for hook in HOOKS if hook["rules"]]
hook_cases = []
for hook in VALUE_HOOKS:
    matchable = {name: {"anyOf": [HOOK_MATCH[kind], {"type": "array", "minItems": 1, "items": HOOK_MATCH[kind]}]} for name, kind in hook["input"].items() if kind in HOOK_MATCH}
    outputs = hook["output"]
    numbers = [name for name, kind in outputs.items() if kind == "number"]
    sets = {"type": "object", "minProperties": 1, "propertyNames": {"enum": list(outputs)}, "properties": {name: HOOK_SET[kind] for name, kind in outputs.items()}}
    scales = {"type": "object", "minProperties": 1, "propertyNames": {"enum": numbers}, "additionalProperties": {"type": "number"}}
    hook_cases.append({"if": {"properties": {"hook": {"const": hook["id"]}}, "required": ["hook"]},
                       "then": {"properties": {"if": {"type": "object", "properties": matchable, "additionalProperties": False},
                                               "set": sets, "multiply": scales, "add": scales}}})
add(gameplay(
    "hook_rule", "Noktus hook_rule",
    "gameplay/hooks/<namespace>.<name>.json: a fixed adjustment to one of the game's decisions (hooks::LoadRules; docs/HOOKS.md). One rule a file, named for its ID (':' as '.'); a later pack's file of a rule replaces an earlier's. The rule matches the hook's inputs (if), may hold only under a condition (condition), and sets, multiplies and adds to its outputs in that order; rules run by priority, then load order. One that can't be used is reported and left out.",
    {"id": {"$ref": "#/$defs/custom_id", "description": "The rule's ID, in the pack's namespace."},
     "hook": {"description": "Which value hook (tools/datapacks/hooks.json, darkcloud --dump-hooks); an event, or a hook of a list, takes no rules.", "enum": [hook["id"] for hook in VALUE_HOOKS]},
     "priority": {"description": "Higher runs first; 0 if left out.", "type": "integer", "minimum": -1000, "maximum": 1000, "default": 0},
     "if": {"description": "The hook's inputs a case must have: a value, or a list of them; items and species may be tags, an item that may be none takes none, and an ID-like number (a villager, a message) is a whole number.", "type": "object"},
     "condition": {"$ref": "#/$defs/world_condition", "description": "Holds each time the hook runs (quest::ParseWorldCondition); the document's own when is packs loaded, at start-up."},
     "set": {"$ref": "#/$defs/change"},
     "multiply": {"$ref": "#/$defs/change"},
     "add": {"$ref": "#/$defs/change"}},
    ["id", "hook"], HOOK_DEFS, {"allOf": hook_cases, "anyOf": [{"required": ["set"]}, {"required": ["multiply"]}, {"required": ["add"]}]}))

# ---- published sound (port/src/sound/published.cpp) ----


def sound(kind, title, description, properties, required=()):
    body = {
        "type": "object",
        "properties": {"schema_version": {"description": "The converter writes 1; the reader does not look at it.", "const": 1}, "kind": {"const": kind, "description": f"Must be {kind}; a file of another kind is reported and the next candidate, or the disc's own, plays."}, **properties},
        "required": ["kind", *required],
        "additionalProperties": False,
    }
    return document(kind, title, description, body)


def num(default, description=""):
    schema = {"type": "integer", "default": default}
    if description:
        schema["description"] = description
    return schema


IGNORED = {"description": "Written by the converter; the reader does not read it."}
add(sound("sound_pack", "Noktus published sound pack",
    "<pack path>.sound.json (sound/set/snd0.sound.json...): a sound pack's load lists (sound::FindList). Looked for in the active packs first, then the data.",
    {"lists": {"type": "array", "items": {
        "type": "object",
        "properties": {
            "name": {"type": "string", "description": "The load list's member name, such as snd0.txt (matched case-insensitively)."},
            "config": {"description": "The list's .cfg settings, or null for none; a command the .cfg lacks reads 0.", "anyOf": [{"type": "null"}, {"type": "object", "properties": {k: num(0) for k in ("reverb_mode", "reverb_depth", "se_table", "se_table_type")}, "additionalProperties": False}]},
            "load": {"type": "array", "items": {
                "type": "object",
                "properties": {
                    "member": {"type": "string", "description": "The bank (.hd) or sequence (.sq) member, case-insensitive."},
                    "slot": IGNORED,
                    "bank": {"type": "string", "description": "Path in the data of the bank's bank.json."},
                    "sequence": {"type": "string", "description": "Path in the data of the sequence's document."},
                },
                "required": ["member"],
                "oneOf": [{"required": ["bank"]}, {"required": ["sequence"]}],
                "additionalProperties": False,
            }},
        },
        "required": ["name"],
        "additionalProperties": False,
    }}}, ["lists"]))
add(sound("bank", "Noktus published sound bank",
    "sound/banks/<member>-<hash>.sound/bank.json: one HD/BD bank (NoktusBankFromJson). A value of the wrong type makes the bank unusable and the pack's own plays; an integer field that is not an integer takes its default.",
    {
        "programs": {"type": "array", "items": {
            "type": "object",
            "properties": {
                "present": {"type": "boolean", "default": False, "description": "An absent program's other fields are not read."},
                "transpose": num(0), "detune": num(0), "volume": num(128), "pan": num(64),
                "splits": {"type": "array", "items": {"type": "object", "properties": {
                    "key_low": num(0), "key_high": num(127), "sample_set": num(-1), "transpose": num(0), "detune": num(0),
                    "volume": num(128), "pan": num(64), "bend_low": num(0), "bend_high": num(0),
                }, "additionalProperties": False}},
            },
            "additionalProperties": False,
        }},
        "sample_sets": {"type": "array", "items": {"type": "object", "properties": {
            "vel_low": num(0), "vel_high": num(127), "vel_curve": num(0),
            "samples": {"type": "array", "items": {"type": "integer"}, "description": "Sample indices; a non-integer reads -1."},
        }, "additionalProperties": False}},
        "samples": {"type": "array", "items": {"type": "object", "properties": {
            "vag": num(-1, "Index in vags."), "base_note": num(60), "detune": num(0), "volume": num(128), "pan": num(64),
            "adsr1": num(255), "adsr2": num(0), "spu_attr": num(15, "Without one, heard dry and in the reverb."), "vel_low": num(0), "vel_high": num(127),
        }, "additionalProperties": False}},
        "vags": {"type": "array", "items": {
            "type": "object",
            "properties": {
                "wav": {"description": "A 16-bit mono WAV, a path in the data: not absolute, no .. (a bad one makes the bank unusable).", "type": "string", "pattern": "^(?![/\\\\])(?![A-Za-z]:)(?!(.*[/\\\\])?\\.\\.([/\\\\]|$)).+$"},
                "attr": IGNORED,
                "loop_start": {"type": "integer", "minimum": 0, "default": 0, "description": "Sample where the loop starts, below loop_end."},
                "loop_end": {"type": "integer", "minimum": 1, "description": "Sample where the waveform ends, above 0 and within the WAV."},
                "loops": {"type": "boolean", "default": False},
            },
            "required": ["wav", "loop_end"],
            "additionalProperties": False,
        }},
    }))
add(sound("sequence", "Noktus published sequence",
    "<pack>.sound/sequences/<member>.json: an SQ sequence's songs (NoktusSequenceFromJson). A malformed event makes the sequence unusable and the pack's own plays.",
    {"songs": {"type": "array", "items": {
        "type": "object",
        "properties": {
            "division": {"description": "Ticks a quarter note, above 0; 480 if left out.", "type": "integer", "minimum": 1, "default": 480},
            "events": {"type": "array", "items": {
                "type": "object",
                "properties": {
                    "delta": {"description": "Ticks since the last event, a whole number 0 or more.", "type": "integer", "minimum": 0},
                    "kind": {"description": "channel, meta (only tempo, meta 81, is played) or end. Other kinds are skipped, their time carried over.", "enum": ["channel", "meta", "end"]},
                    "status": {"type": "integer", "description": "A channel message's status byte."},
                    "data": {"type": "array", "minItems": 1, "items": {"type": "integer"}, "description": "One data byte or two (masked to 7 bits)."},
                    "meta": {"type": "integer", "description": "The meta event's type; 81 (0x51) is tempo."},
                    "payload": {"type": "array", "items": {"type": "integer"}, "description": "A tempo's three bytes."},
                },
                "additionalProperties": False,
            }},
        },
        "additionalProperties": False,
    }}}, ["songs"]))
add(sound("sequence_volumes", "Noktus sequence volumes",
    "sound/tbl/sqtbl.json: each sequence's default volume (sound::SequenceVolumes). Rows without a string name are skipped. docs/AUDIO_FRAMEWORK.md gives the table 400 rows at most.",
    {"rows": {"type": "array", "maxItems": 400, "items": {"type": "object", "properties": {"name": {"type": "string", "description": "The sequence's member name, such as b01a_a.sq."}, "volume": num(0)}, "required": ["name"], "additionalProperties": False}}}, ["rows"]))
add(sound("effect_volumes", "Noktus sound effect volumes",
    "sound/tbl/setbl.json: each sound effect's bank, program and volume (sound::EffectVolumes). docs/AUDIO_FRAMEWORK.md gives the table 3000 rows at most.",
    {"rows": {"type": "array", "maxItems": 3000, "items": {"type": "object", "properties": {"bank": num(0), "program": num(0), "volume": num(0)}, "additionalProperties": False}}}, ["rows"]))


# Where each kind's files sit, for VS Code's json.schemas (globs against the whole path).
G = "**/gameplay/"
FILE_MATCH = {
    **{kind: [f"{G}items/{kind}.json"] for kind in ("item_common", "items", "attachments", "weapons", "bait", "prices")},
    **{f"{kind}_patch": [f"{G}items/{kind}.patch.json"] for kind in ("item_common", "items", "attachments", "weapons", "bait", "prices")},
    "item": [f"{G}items/custom/*.json"],
    "weapon": [f"{G}items/weapons/*.json"],
    "attachment": [f"{G}items/attachments/*.json"],
    "weapon_buildup_patch": [f"{G}items/buildup.patch.json"],
    "dungeon_keys": [f"{G}items/dungeon_keys.json"],
    "dungeon_rules": [f"{G}dungeon/rules.json"],
    "combat_actions": [f"{G}combat/actions.json"],
    "combat_monsters": [f"{G}combat/monsters.json"],
    "combat_rules": [f"{G}combat/rules.json"],
    "dungeon_loot": [f"{G}dungeon/loot.json"],
    "dungeon_loot_patch": [f"{G}dungeon/loot.patch.json"],
    "shop_stock": [f"{G}shops/stock.json"],
    "shop_patch": [f"{G}shops/shops.patch.json"],
    "enemy_floors": [f"{G}enemies/floors.json"],
    "enemy_floors_patch": [f"{G}enemies/floors.patch.json"],
    "enemy_species": [f"{G}enemies/species.json"],
    "enemy_species_patch": [f"{G}enemies/species.patch.json"],
    "enemy": [f"{G}enemies/custom/*.json"],
    "qol_features": [f"{G}qol/features.json"],
    "fish": [f"{G}fishing/fish.json"],
    "fish_species": [f"{G}fishing/species/*.json"],
    "fishing_places": [f"{G}fishing/places.json"],
    "fish_prizes": [f"{G}fishing/prizes.json"],
    "quest": [f"{G}quests/*.json"],
    "ui_scene": [f"{G}ui/scenes/*.json"],
    "ui_theme": [f"{G}ui/themes/*.json"],
    "georama_parts": [f"{G}georama/parts.json"],
    "georama_atla": [f"{G}georama/atla.json"],
    "wind": [f"{G}visuals/wind.json"],
    "grass": [f"{G}visuals/grass.json"],
    "legs": [f"{G}visuals/legs.json"],
    "vegetation": [f"{G}visuals/vegetation.json"],
    "music": [f"{G}audio/music.json"],
    "tag": [f"{G}tags/*.json"],
    "hook_rule": [f"{G}hooks/*.json"],
    "script_attach": [f"{G}scripts/*.json"],
    "datapacks": ["**/datapacks/datapacks.json"],
    "copies": ["**/copies.json"],
    "controllers": ["**/textures/controllers/controllers.json"],
    "modpack": ["**/modpack.json"],
    "mod_report": ["**/mod_report.json"],
    # The source's copies alone: a dump saved elsewhere is found by its kind (validate.py), and hooks.json is a common name.
    "script_api": ["**/tools/datapacks/script_api.json"],
    "hook_points": ["**/tools/datapacks/hooks.json"],
    "lang": ["**/lang/*.json"],
    "lang_patches": ["**/lang/patches/*.json"],
    "config": ["**/save/config.json"],
    "soundtrack": ["**/soundtrack/soundtrack.json"],
    "sound_pack": ["**/*.sound.json"],
    "bank": ["**/*.sound/bank.json"],
    "sequence": ["**/*.sound/sequences/*.json"],
    "sequence_volumes": ["**/sound/tbl/sqtbl.json"],
    "effect_volumes": ["**/sound/tbl/setbl.json"],
}


# docs/DOCUMENT_KINDS.md, the index of every kind: its group there, how packs' copies of it combine (a HOW key), the doc that
# describes it ("FILE.md" or "FILE.md#Section", the section a heading of that file) and a line on what it is. Written by hand;
# outputs() checks it names every kind and that each doc and section is there.
HOW = {
    "whole": "The highest-priority pack's usable document, else the game's own; it replaces the one below it whole.",
    "patch": "The data's, then every pack's, the lowest priority's first, each applied over what the documents before it left (docs/DOCUMENTS.md, \"Patches\").",
    "by entry": "The game's own, then every pack's, the lowest priority's first; an entry (a species, a sequence, a key, a field) a later one names again replaces the earlier one's.",
    "merged": "Every pack's file of one tag, the lowest priority's first, added together; `\"replace\": true` drops what came before (never on the game's `vanilla:` tags).",
    "one a file": "Each file is a thing of its own, named for its ID; a later pack's file of the same name replaces an earlier's.",
    "file": "Found as a file is: the highest-priority pack's, else the data's.",
    "pack": "Each pack's own, about that pack.",
    "outside": "Not read from packs.",
    "written": "Written by the game, for the launcher and tools; never read from a pack.",
}
KIND_GROUPS = ["A pack's own files", "Items and weapons", "Shops", "Dungeons", "Enemies", "Combat", "Fishing", "Georama", "Quests",
               "Quality of life", "Tags, hooks and scripts", "UI", "Visuals", "Sound and music", "Text", "Outside packs",
               "Written by the game"]
ITEM_DOC = "ITEM_FRAMEWORK.md#Documents"
ITEM_PATCH_DOC = "ITEM_FRAMEWORK.md#Datapacks"
KIND_INDEX = {
    "modpack": ("A pack's own files", "pack", "DOCUMENTS.md#Packs", "Who the pack is, what it needs, its settings."),
    "copies": ("A pack's own files", "pack", "PC.md#Game data", "Files of the pack that also stand at other paths."),
    "item_common": ("Items and weapons", "whole", ITEM_DOC, "Every item's kind, icon, name and model."),
    "items": ("Items and weapons", "whole", ITEM_DOC, "Bag items' properties."),
    "attachments": ("Items and weapons", "whole", ITEM_DOC, "Attachments' stats."),
    "weapons": ("Items and weapons", "whole", ITEM_DOC, "Weapons' base stats."),
    "bait": ("Items and weapons", "whole", ITEM_DOC, "Each bait's radius."),
    "prices": ("Items and weapons", "whole", ITEM_DOC, "Buy and sell prices."),
    "item_common_patch": ("Items and weapons", "patch", ITEM_PATCH_DOC, "Changes some rows of item_common."),
    "items_patch": ("Items and weapons", "patch", ITEM_PATCH_DOC, "Changes some rows of items."),
    "attachments_patch": ("Items and weapons", "patch", ITEM_PATCH_DOC, "Changes some rows of attachments."),
    "weapons_patch": ("Items and weapons", "patch", ITEM_PATCH_DOC, "Changes some rows of weapons."),
    "bait_patch": ("Items and weapons", "patch", ITEM_PATCH_DOC, "Changes some rows of bait."),
    "prices_patch": ("Items and weapons", "patch", ITEM_PATCH_DOC, "Changes some rows of prices."),
    "item": ("Items and weapons", "one a file", "ITEM_FRAMEWORK.md#Custom items", "A bag item of the pack's own."),
    "weapon": ("Items and weapons", "one a file", "ITEM_FRAMEWORK.md#Custom weapons", "A weapon of the pack's own."),
    "attachment": ("Items and weapons", "one a file", "ITEM_FRAMEWORK.md#Custom attachments", "An attachment of the pack's own."),
    "weapon_buildup_patch": ("Items and weapons", "patch", "ITEM_FRAMEWORK.md#Build-up", "Adds, changes and removes build-up links."),
    "dungeon_keys": ("Items and weapons", "whole", ITEM_DOC, "The items each dungeon's doors and floors take."),
    "shop_stock": ("Shops", "whole", "SHOPS.md#The game's shops", "What each of the game's shops sells."),
    "shop_patch": ("Shops", "patch", "SHOPS.md#Changing them", "Changes what shops sell; adds a shop of the pack's own."),
    "dungeon_loot": ("Dungeons", "whole", "DUNGEON.md#Loot", "What treasure boxes and the clown give in each dungeon."),
    "dungeon_loot_patch": ("Dungeons", "patch", "DUNGEON.md#Loot", "Changes some dungeons' loot."),
    "dungeon_rules": ("Dungeons", "whole", "DUNGEON.md#Rules document", "Switches for the dungeon's own changes."),
    "enemy_floors": ("Enemies", "whole", "ENEMIES.md#Floors", "Each dungeon's floor lists of monsters."),
    "enemy_floors_patch": ("Enemies", "patch", "ENEMIES.md#Floors", "Changes some floors' monsters."),
    "enemy_species": ("Enemies", "whole", "ENEMIES.md#Stats", "Every monster species' stats."),
    "enemy_species_patch": ("Enemies", "patch", "ENEMIES.md#Stats", "Changes some species' stats."),
    "enemy": ("Enemies", "one a file", "ENEMIES.md#Custom species", "A monster species of the pack's own."),
    "combat_actions": ("Combat", "whole", "COMBAT_ACTIONS.md#The document", "Each character's actions: attacks, shots, sounds, trails, moves."),
    "combat_monsters": ("Combat", "by entry", "COMBAT_ACTIONS.md#Monsters", "The spheres monsters hit with, are hit on and block with."),
    "combat_rules": ("Combat", "by entry", "COMBAT_FRAMEWORK.md#Poise", "What every enemy with poise shares, and the perfect guard."),
    "fish": ("Fishing", "whole", "FISHING_FRAMEWORK.md#Documents", "The game's fish kinds."),
    "fish_species": ("Fishing", "one a file", "FISHING_FRAMEWORK.md#Custom species", "A fish species of the pack's own."),
    "fishing_places": ("Fishing", "whole", "FISHING_FRAMEWORK.md#Documents", "The five fishing spots and their stages."),
    "fish_prizes": ("Fishing", "whole", "FISHING_FRAMEWORK.md#Documents", "The fish exchange's 35 prizes."),
    "georama_parts": ("Georama", "whole", "GEORAMA.md#Parts", "Each town's parts and elements."),
    "georama_atla": ("Georama", "whole", "GEORAMA.md#Atla", "Which Atla each dungeon hands out."),
    "quest": ("Quests", "one a file", "QUEST_FRAMEWORK.md#Quest documents", "One quest."),
    "tag": ("Tags, hooks and scripts", "merged", "DOCUMENTS.md#Tags", "A group of items, monster species or fish that lists can name."),
    "hook_rule": ("Tags, hooks and scripts", "one a file", "HOOKS.md#Rules", "A fixed change to one of the game's decisions."),
    "script_attach": ("Tags, hooks and scripts", "one a file", "SCRIPTING.md#Scripts attached to things", "Attaches one of the pack's scripts to things of one kind."),
    "ui_scene": ("UI", "one a file", "UI_FRAMEWORK.md#Scenes from packs", "A screen of the pack's own: its controls, texts and actions. The game's own screens (`game:` IDs, files `game.*.json`) are read from the game alone; a pack's scene may stand in for one (`replaces`)."),
    "ui_theme": ("UI", "one a file", "UI_FRAMEWORK.md#Scenes from packs", "Looks over the game's own, for scenes to name."),
    "qol_features": ("Quality of life", "whole", "QOL.md#Documents", "The Quality of Life pack's switches."),
    "wind": ("Visuals", "whole", "WIND.md#The document", "Each place's wind, for what moves only for show."),
    "grass": ("Visuals", "whole", "GRASS.md#The document", "How tall ground grass grows in each place, and the paths over it."),
    "legs": ("Visuals", "by entry", "MODEL_FRAMEWORK.md#Feet on the ground", "The legs a monster stands on, for feet on the ground."),
    "vegetation": ("Visuals", "whole", "VEGETATION.md#The document", "Which cutout pictures are plants, and the models drawn in their place."),
    "music": ("Sound and music", "by entry", "SOUNDTRACK.md#From packs", "Recordings the pack plays in place of the game's music."),
    "sound_pack": ("Sound and music", "file", "AUDIO_FRAMEWORK.md#What is published", "A disc sound archive's (`.snd`, `.pak`) load lists."),
    "bank": ("Sound and music", "file", "AUDIO_FRAMEWORK.md#What is published", "One sound bank: its programs and samples."),
    "sequence": ("Sound and music", "file", "AUDIO_FRAMEWORK.md#What is published", "One sequence's songs."),
    "sequence_volumes": ("Sound and music", "file", "AUDIO_FRAMEWORK.md#What is published", "Each sequence's default volume."),
    "effect_volumes": ("Sound and music", "file", "AUDIO_FRAMEWORK.md#What is published", "Each sound effect's bank, program and volume."),
    "lang": ("Text", "by entry", "LOCALIZATION.md#Where the files go", "Text by key in one language: the game's messages and the port's and packs' own strings. Read from `lang/` beside the game, then the packs, then the save folder's `lang/`, which wins; never from the data."),
    "datapacks": ("Outside packs", "outside", "ITEM_FRAMEWORK.md#Datapacks", "The packs switched on, in order; until the player writes one, the game's own in `assets/datapacks/`."),
    "config": ("Outside packs", "outside", "PC.md#Building and running", "The game's settings."),
    "mod_report": ("Written by the game", "written", "DOCUMENTS.md#What is reported", "What the game found in the packs, as it starts and closes; the launcher shows it."),
    "script_api": ("Written by the game", "written", "MODDING.md#What the dumps hold", "Every call, event and attached script's handler and decision (`--dump-script-api`)."),
    "hook_points": ("Written by the game", "written", "MODDING.md#What the dumps hold", "Every hook: its inputs, outputs and what scripts see (`--dump-hooks`)."),
    "soundtrack": ("Outside packs", "outside", "SOUNDTRACK.md", "The player's own soundtrack."),
    "controllers": ("Outside packs", "outside", "GLYPHS.md#Where they are drawn", "The Controller Layout screen's pads and where each button is."),
    "lang_patches": ("Outside packs", "outside", "LOCALIZATION.md#Patches", "Changes to the disc's messages."),
}
# Where an outside or written kind's files are, said in place of its FILE_MATCH glob.
OUTSIDE_PATHS = {
    "datapacks": "`datapacks/datapacks.json` beside the data folder",
    "config": "`config.json` in the save folder",
    "soundtrack": "`soundtrack/soundtrack.json` beside the save folder",
    "controllers": "`lang/textures/controllers/controllers.json` beside the game or in the save folder",
    "lang_patches": "`lang/patches/*.json` beside the game or in the save folder",
    "mod_report": "`mod_report.json` in the save folder",
    "script_api": "the file `--dump-script-api` names; `tools/datapacks/script_api.json` in the source",
    "hook_points": "the file `--dump-hooks` names; `tools/datapacks/hooks.json` in the source",
}
DOCS = HERE.parents[1] / "docs"


def heading_names(path):
    """A doc's headings as names: the #s and a leading "3. " left off; lines in ``` fences aren't headings."""
    names, fenced = set(), False
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.lstrip().startswith("```"):
            fenced = not fenced
        elif not fenced and re.match(r"#{1,4} ", line):
            names.add(re.sub(r"^\d+\.\s+", "", line.lstrip("#").strip()))
    return names


def const_of(schema, kind, field):
    """A field's fixed value or values as the index shows them: its const, or its enum joined with "or"; None when it has none."""
    node = schema.get("properties", {}).get(field)
    if node is None:
        return None
    if "$ref" in node:
        node = schema["$defs"][node["$ref"].split("/")[-1]]
    if "const" in node:
        return str(node["const"])
    assert "enum" in node, f"{kind}: {field} is neither a const nor an enum; say how the index shows it"
    return " or ".join(str(value) for value in node["enum"])


def kind_version(schema, kind):
    # soundtrack.json alone calls its version "version" (ReadMapping).
    return const_of(schema, kind, "version" if kind == "soundtrack" else "schema_version") or "none"


def kinds_index(schemas):
    """docs/DOCUMENT_KINDS.md's text."""
    differ = set(schemas) ^ set(KIND_INDEX)
    assert not differ, f"KIND_INDEX and the schemas differ: {differ}"
    headings = {}
    assert set(OUTSIDE_PATHS) == {kind for kind, row in KIND_INDEX.items() if row[1] in ("outside", "written")}, "OUTSIDE_PATHS and the outside and written kinds differ"
    assert set(KIND_GROUPS) == {row[0] for row in KIND_INDEX.values()}, "a group of KIND_GROUPS has no kind, or a kind's group isn't listed"
    for kind, (group, how, doc, what) in KIND_INDEX.items():
        assert how in HOW, f"KIND_INDEX[{kind}]: how {how!r} isn't one of HOW"
        assert "|" not in what, f"KIND_INDEX[{kind}]: no | in its text (it would break the table)"
        file, _, section = doc.partition("#")
        assert (DOCS / file).exists(), f"KIND_INDEX[{kind}]: docs/{file} isn't there"
        if section:
            names = headings.setdefault(file, heading_names(DOCS / file))
            assert section in names, f"KIND_INDEX[{kind}]: docs/{file} has no heading {section!r}"
    assert "Asset formats" in heading_names(DOCS / "ARCHITECTURE.md"), "the index's intro names docs/ARCHITECTURE.md, \"Asset formats\", which isn't there"
    lines = [
        "# Document kinds",
        "",
        "<!-- Written by tools/datapacks/build_schemas.py from its KIND_INDEX, FILE_MATCH and the schemas: change that, not this. -->",
        "",
        "Every kind of JSON document with a schema in `tools/datapacks/schema/`: those a pack holds, those the game reads outside",
        "the packs, and those it writes for the launcher and tools. Each row says where its files go, its `kind` and",
        "`schema_version` (`soundtrack.json`'s `version`), how packs' copies of it combine and the doc that describes it; the kind",
        "links to its schema. The rules every gameplay document",
        "follows (finding, versions, conditions, what is reported, patches) are docs/DOCUMENTS.md's. The converter's own documents",
        "(models, motions, pictures) are docs/ARCHITECTURE.md's, \"Asset formats\".",
        "",
        "A path in the pack sections is inside the pack (or the data), `*` any name; a `*.sound` path may stand at any depth",
        "(`sound/set/snd0.sound.json`). A kind whose files each hold one thing of the pack's own is named for its ID,",
        "`mypack:frost_blade` as `mypack.frost_blade.json`. An \"Outside packs\" or \"Written by the game\" row says where its file is.",
        "",
        "How packs' copies combine:",
        "",
    ]
    lines += [f"- **{how}**: {text}" for how, text in HOW.items()]
    for group in KIND_GROUPS:
        lines += ["", f"## {group}", "", "| Kind | Files | Version | Combines | What it is | Described in |", "|---|---|---|---|---|---|"]
        for kind, (row_group, how, doc, what) in KIND_INDEX.items():
            if row_group != group:
                continue
            schema = schemas[kind]
            kind_field = const_of(schema, kind, "kind")
            link = f"../tools/datapacks/schema/{kind}.schema.json"
            name = f"[`{kind_field}`]({link})" if kind_field else f"[{kind}]({link}), no `kind`"
            files = OUTSIDE_PATHS.get(kind) or ", ".join(f"`{pattern.removeprefix('**/')}`" for pattern in FILE_MATCH[kind])
            file, _, section = doc.partition("#")
            where = f"docs/{file}" + (f", \"{section}\"" if section else "")
            lines.append(f"| {name} | {files} | {kind_version(schema, kind)} | {how} | {what} | {where} |")
    return "\n".join(lines) + "\n"


GAMEPLAY_START = "<!-- gameplay folders: written by tools/datapacks/build_schemas.py from its FILE_MATCH -->\n"
GAMEPLAY_END = "<!-- end of gameplay folders -->\n"


def gameplay_folders(modding):
    """docs/MODDING.md with the list of gameplay/'s folders and files between its markers written again from FILE_MATCH."""
    folders = {}
    for patterns in FILE_MATCH.values():
        for pattern in patterns:
            if pattern.startswith(G):
                folder, _, name = pattern.removeprefix(G).rpartition("/")
                if not folder:
                    raise SystemExit(f"build_schemas.py: {pattern} lies in gameplay/ itself; give gameplay_folders() a row for it")
                folders.setdefault(folder, set()).add(name)
    width = max(len(folder) for folder in folders) + 2
    rows = [textwrap.fill(", ".join(sorted(names)), 120, initial_indent=f"  {(folder + '/').ljust(width)}", subsequent_indent=" " * (2 + width), break_on_hyphens=False)
            for folder, names in sorted(folders.items())]
    block = "```\ngameplay/\n" + "\n".join(rows) + "\n```\n"
    start, end = modding.find(GAMEPLAY_START), modding.find(GAMEPLAY_END)
    if not (0 <= start < end and modding.count(GAMEPLAY_START) == 1 and modding.count(GAMEPLAY_END) == 1):
        raise SystemExit("build_schemas.py: docs/MODDING.md must hold the gameplay folders' two markers, once each and in order")
    return modding[:start + len(GAMEPLAY_START)] + block + modding[end:]


def outputs():
    """Every file this writes, by path, with its text."""
    files = {}
    names = []
    for name, schema in SCHEMAS:
        files[HERE / "schema" / f"{name}.schema.json"] = json.dumps(schema, indent=2, ensure_ascii=False) + "\n"
        names.append(name)
    files[HERE / "vanilla.json"] = json.dumps(V, indent=1) + "\n"
    differ = set(names) ^ set(FILE_MATCH)
    assert not differ, f"FILE_MATCH and the schemas differ: {differ}"
    files[HERE / "vscode-settings.json"] = vscode_settings(lambda name: f"{BASE}{name}.schema.json")
    files[DOCS / "DOCUMENT_KINDS.md"] = kinds_index(dict(SCHEMAS))
    files[DOCS / "MODDING.md"] = gameplay_folders((DOCS / "MODDING.md").read_text(encoding="utf-8"))
    return files


def vscode_settings(url):
    settings = {"json.schemas": [{"fileMatch": matches, "url": url(name)} for name, matches in FILE_MATCH.items()]}
    return json.dumps(settings, indent=2) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="write nothing; fail when a file is not what this would write")
    parser.add_argument("--local", action="store_true", help="print VS Code settings pointing at schema/ on disk, and write nothing")
    args = parser.parse_args()
    if args.local:
        print(vscode_settings(lambda name: (HERE / "schema" / f"{name}.schema.json").as_uri()), end="")
        return 0
    files = outputs()
    stale = [path for path, text in files.items() if not path.exists() or path.read_text(encoding="utf-8") != text]
    extra = [path for path in (HERE / "schema").glob("*.schema.json") if path not in files] if (HERE / "schema").exists() else []
    if args.check:
        for path in stale + extra:
            print(f"build_schemas.py: {path.relative_to(HERE.parents[1]).as_posix()} is stale; run python tools/datapacks/build_schemas.py")
        return 1 if stale or extra else 0
    (HERE / "schema").mkdir(exist_ok=True)
    for path in stale:
        path.write_text(files[path], encoding="utf-8", newline="\n")
    for path in extra:
        path.unlink()
    print(f"{len(SCHEMAS)} schemas, {len(stale)} files written, {len(extra)} removed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
