#!/usr/bin/env python3
"""Plays scripted fights with the combat trace on (DC_COMBAT_TRACE=1), and compares two runs' traces line by line: how a change to the
combat code is checked to leave every hit as it was (docs/COMBAT_ACTIONS.md). Run inside sdk.sh.

    fight.py run --build <build folder> --out <folder>
    fight.py compare <folder> <folder>
"""
import argparse, os, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from capture import fixture  # noqa: E402  the same frozen saves and settings as the scenes

# Each fight: a name, the game's arguments, its frames and its input script. The others fight on the autosave's first floor of the Wise
# Owl Forest, the party made up to six (--party) and the character picked in the party menu.
PARTY = ["--jump", "autosave", "--town-dungeon", "1", "--party", "6"]
FIGHTS = [
    {"name": "toan", "args": ["--jump", "dungeon:1"], "frames": 1450, "input": "fight_toan.txt"},
    {"name": "xiao", "args": PARTY, "frames": 2500, "input": "fight_xiao.txt"},
    {"name": "goro", "args": PARTY, "frames": 2400, "input": "fight_goro.txt"},
    {"name": "ruby", "args": PARTY, "frames": 3150, "input": "fight_ruby.txt"},
    {"name": "ungaga", "args": PARTY, "frames": 2100, "input": "fight_ungaga.txt"},
    {"name": "osmond", "args": PARTY, "frames": 2000, "input": "fight_osmond.txt"},
    # The same fights with a monster brought in front of the character (--monster-near), so blows land: on the monster's body, and
    # its on the player's.
    {"name": "toan_near", "args": ["--jump", "dungeon:1", "--monster-near", "12"], "frames": 1450, "input": "fight_toan.txt"},
    {"name": "goro_near", "args": [*PARTY, "--monster-near", "12"], "frames": 2400, "input": "fight_goro.txt"},
    {"name": "ungaga_near", "args": [*PARTY, "--monster-near", "12"], "frames": 2100, "input": "fight_ungaga.txt"},
]


def run(options):
    out = options.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        seed = fixture(work)
        for fight in [f for f in FIGHTS if not options.only or f["name"] in options.only]:
            args = [str(options.build.resolve() / "darkcloud"), "--offscreen", "--fast-load", "--data", os.environ["DC_DATA"],
                    "--save", str(work / "save" / fight["name"]), "--seed-save", str(seed), "--width", "640", "--height", "480",
                    "--frames", str(fight["frames"]), "--input", str(HERE / "inputs" / fight["input"]), *fight["args"]]
            done = subprocess.run(args, capture_output=True, text=True, errors="replace", timeout=900, cwd=options.build,
                                  env={**os.environ, "DC_AUDIO": "off", "DC_COMBAT_TRACE": "1"})
            lines = [line for line in (done.stdout + done.stderr).splitlines() if line.startswith("combat: ")]
            (out / f"{fight['name']}.trace").write_text("\n".join(lines) + "\n")
            print(f"{fight['name']}: status {done.returncode}, {len(lines)} lines")


def compare(options):
    same = True
    for fight in FIGHTS:
        if not (options.first / f"{fight['name']}.trace").exists() or not (options.second / f"{fight['name']}.trace").exists():
            print(f"{fight['name']}: not in both runs, not compared")
            continue
        a = (options.first / f"{fight['name']}.trace").read_text().splitlines()
        b = (options.second / f"{fight['name']}.trace").read_text().splitlines()
        if a == b:
            print(f"{fight['name']}: the same, {len(a)} lines")
            continue
        same = False
        first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
        print(f"{fight['name']}: differs from line {first + 1} ({len(a)} lines against {len(b)})")
        for line in (a[first:first + 3], b[first:first + 3]):
            print("   " + "\n   ".join(line))
    return 0 if same else 1


def main():
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest="command", required=True)
    running = commands.add_parser("run")
    running.add_argument("--build", type=Path, required=True)
    running.add_argument("--out", type=Path, required=True)
    running.add_argument("--only", nargs="*", help="these fights alone")
    comparing = commands.add_parser("compare")
    comparing.add_argument("first", type=Path)
    comparing.add_argument("second", type=Path)
    options = parser.parse_args()
    return run(options) if options.command == "run" else compare(options)


if __name__ == "__main__":
    sys.exit(main() or 0)
