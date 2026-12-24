#!/usr/bin/env python3
"""The performance baseline (ROADMAP E3): start-up, an area load and the scenes' GPU frame times, measured on one machine with a release build,
and compared with the last release's before each release. See README.md, "Baseline".

  sdk.sh "python3 tools/harness/baseline.py run --build port/build/sdk-release --out <file.json>"
  python3 tools/harness/baseline.py compare <before.json> <after.json>

A baseline holds only timings, the GPU's name and the commit: nothing of the disc. Each figure is the median of its runs (--repeats for
the scenes, --load-repeats for the loads). Compare
only baselines made on the same machine: the GPU's names are checked."""
import argparse, json, os, re, statistics, subprocess, sys, tempfile, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True  # no __pycache__ beside the harness
from capture import fixture  # noqa: E402  the same frozen saves and settings as the scenes

# The loads timed, each run with its own save folder, so the renderer's pipeline cache starts empty, as on a first start (the driver's own
# shader cache keeps from run to run): the start, from just after the command line is read to the first mode's first tick (the attract
# movie's, with the saves' seeding and the 60 warm-up ticks among it); and a town from the saves' autosave, the first
# mode the game loads, from where its mode began to the walk revealed (DC_PERF_TRANSITIONS). A dungeon's floor loads within its mode,
# after the floor select, where no trace reaches; its frames are timed below (dungeon_wof and the others).
LOADS = {
    "start": [],
    "town": ["--jump", "autosave"],
}
# The scenes whose frames are timed: scenes.json's, as the harness captures them, each played on long enough for the renderer's reports
# every 300 ticks to cover play rather than the load.
SCENES = ["e02_day", "norune_evening", "interior_i01h01_day", "town_matataki", "town_queens", "town_muska", "mayor_morning", "dungeon_wof",
          "dungeon_shipwreck", "dungeon_sun_moon", "dungeon_moon_sea", "dungeon_gallery", "dungeon_shaft", "effect_swing", "norune_day"]
SCENE_FRAMES = 960

# How much slower counts as slower: a share and a least amount, both passed (a figure that small moves by noise alone).
LIMITS = {"load": (0.15, 50.0), "gpu_mean": (0.10, 0.10), "gpu_worst": (0.25, 0.50)}

STAGE = re.compile(r"^perf transition stage id (\d+) kind (\w+) map (-?\d+) stage (\w+) frame \d+ clock_tick \d+ elapsed_wall_ms ([\d.]+)")
GPU = re.compile(r"^noktus gpu: (\d+) frames, mean ([\d.]+) ms, worst ([\d.]+) ms")


def run_game(build, seed, work, name, args, frames, size):
    save = work / "save" / name
    command = [str(build / "darkcloud"), "--offscreen", "--data", os.environ["DC_DATA"], "--save", str(save), "--seed-save", str(seed),
               "--width", str(size[0]), "--height", str(size[1]), "--frames", str(frames)] + args
    started = time.monotonic()
    run = subprocess.run(command, capture_output=True, text=True, timeout=900, cwd=build,
                         env={**os.environ, "DC_AUDIO": "off", "DC_PERF_TRANSITIONS": "1"})
    log = run.stdout + run.stderr
    if run.returncode != 0:
        sys.exit(f"baseline: {name} exited {run.returncode}:\n{log[-1500:]}")
    return log, (time.monotonic() - started) * 1000.0


def device_of(log):
    named = [line.split("drawing on ", 1)[1].split(", window:", 1)[0] for line in log.splitlines() if line.startswith("noktus: drawing on ")]
    return named[0] if named else "unknown"


def load_ms(log, area):
    """The first load trace's time at its end (first_mode_tick), or for an area from where its mode began to the walk revealed (the start's
    own trace runs on through the first area the game jumps to)."""
    ends = {}
    for line in log.splitlines():
        found = STAGE.match(line)
        if found:
            ends.setdefault(int(found.group(1)), (found.group(2), {}))[1][found.group(4)] = float(found.group(5))
    if not ends:
        sys.exit("baseline: no load trace in the log (DC_PERF_TRANSITIONS)")
    kind, stages = ends[min(ends)]
    last = "revealed_walk" if area else "first_mode_tick"
    if last not in stages or (area and "mode_begin" not in stages):
        sys.exit(f"baseline: the load didn't finish (no {last}; reached {', '.join(stages)})")
    return (stages[last] - stages["mode_begin"] if area else stages[last]), kind, stages


def gpu_ms(log):
    """The renderer's reports during play: each 300 ticks', less the first (the load) and the last (at exit, a part)."""
    reports = [(int(m.group(1)), float(m.group(2)), float(m.group(3))) for m in (GPU.match(line) for line in log.splitlines()) if m]
    playing = reports[1:-1] if len(reports) > 2 else reports[-1:]
    if not playing:
        sys.exit("baseline: no GPU report in the log (a GPU that can't time its work?)")
    return statistics.median(r[1] for r in playing), max(r[2] for r in playing)


def build_type(build):
    if not (build / "CMakeCache.txt").exists():
        return ""
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        if line.startswith("CMAKE_BUILD_TYPE:"):
            return line.split("=", 1)[1]
    return ""


def command_run(options):
    build = options.build.resolve()
    if build_type(build) not in ("Release", "RelWithDebInfo"):
        sys.exit(f"baseline: {build} is a {build_type(build) or 'untyped'} build; a baseline needs a release build")
    size = tuple(int(n) for n in options.size.split("x"))
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], capture_output=True, text=True, cwd=HERE).stdout.strip()
    manifest = {scene["name"]: scene for scene in json.loads((HERE / "scenes.json").read_text())["scenes"]}
    result = {"commit": commit, "build": str(build), "size": options.size, "repeats": options.repeats, "load_repeats": options.load_repeats, "made": time.strftime("%Y-%m-%d %H:%M"),
              "device": None, "loads": {}, "scenes": {}}
    with tempfile.TemporaryDirectory(prefix="baseline") as temp:
        work = Path(temp)
        seed = fixture(work)

        def check_device(log):
            device = device_of(log)
            if "llvmpipe" in device or "lavapipe" in device or device == "unknown":
                sys.exit(f"baseline: not a real GPU ({device}); a baseline means nothing on a software driver")
            if result["device"] not in (None, device):
                sys.exit(f"baseline: the GPU changed during the run ({result['device']}, then {device})")
            result["device"] = device

        for name, args in LOADS.items():
            if options.only and name not in options.only:
                continue
            times, stages = [], None
            for i in range(options.load_repeats):
                # A load trace ends within a few seconds of play: 600 ticks is past the end of every one.
                log, _ = run_game(build, seed, work, f"load_{name}_{i}", ["--fast-load"] + args, 600, size)
                check_device(log)
                ms, kind, stages = load_ms(log, area=bool(args))
                times.append(ms)
                print(f"baseline: load {name} ({kind}) {ms:.0f} ms", flush=True)
            result["loads"][name] = {"ms": round(statistics.median(times), 1), "runs": [round(t, 1) for t in times],
                                     "stages": {k: round(v, 1) for k, v in stages.items()}}
        for name in SCENES:
            if options.only and name not in options.only:
                continue
            scene = manifest[name]
            means, worsts = [], []
            for i in range(options.repeats):
                args = ["--fast-load"] + scene.get("args", [])
                if "input" in scene:
                    args += ["--input", str(HERE / "inputs" / scene["input"])]
                log, _ = run_game(build, seed, work, f"scene_{name}_{i}", args, max(SCENE_FRAMES, scene["frames"]), size)
                check_device(log)
                mean, worst = gpu_ms(log)
                means.append(mean)
                worsts.append(worst)
                print(f"baseline: scene {name} mean {mean:.3f} ms, worst {worst:.3f} ms", flush=True)
            result["scenes"][name] = {"mean_ms": round(statistics.median(means), 3), "worst_ms": round(statistics.median(worsts), 3),
                                      "runs": [round(m, 3) for m in means]}
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(result, indent=1) + "\n")
    print(f"baseline: written {options.out}")


def slower(before, after, limit):
    share, least = limit
    return after - before > least and after > before * (1.0 + share)


def command_compare(options):
    before = json.loads(options.before.read_text())
    after = json.loads(options.after.read_text())
    if before["device"] != after["device"] and not options.any_device:
        sys.exit(f"baseline: made on different GPUs ({before['device']}, {after['device']}); --any-device to compare anyway")
    if before["size"] != after["size"]:
        sys.exit(f"baseline: made at different sizes ({before['size']}, {after['size']})")
    print(f"before {before['commit']} ({before['made']}), after {after['commit']} ({after['made']}), on {after['device']} at {after['size']}")
    flagged, missing = [], []

    def row(label, old, new, limit, unit, digits):
        if old is None or new is None:
            print(f"  {label:34s} {'-' if old is None else f'{old:.{digits}f}':>9} {'-' if new is None else f'{new:.{digits}f}':>9} {unit}  (in one only)")
            if new is None:
                missing.append(label)  # the new baseline must cover what the last did
            return
        change = (new - old) / old * 100.0 if old > 0 else 0.0
        mark = "  SLOWER" if slower(old, new, limit) else ""
        print(f"  {label:34s} {old:9.{digits}f} {new:9.{digits}f} {unit} {change:+6.1f}%{mark}")
        if mark:
            flagged.append(label)

    print("loads")
    for name in sorted(set(before["loads"]) | set(after["loads"])):
        row(name, before["loads"].get(name, {}).get("ms"), after["loads"].get(name, {}).get("ms"), LIMITS["load"], "ms", 0)
    print("GPU frame times, mean and worst")
    for name in sorted(set(before["scenes"]) | set(after["scenes"])):
        old, new = before["scenes"].get(name, {}), after["scenes"].get(name, {})
        row(f"{name} mean", old.get("mean_ms"), new.get("mean_ms"), LIMITS["gpu_mean"], "ms", 3)
        row(f"{name} worst", old.get("worst_ms"), new.get("worst_ms"), LIMITS["gpu_worst"], "ms", 3)
    if missing:
        print(f"not measured this time: {', '.join(missing)}")
    if flagged:
        print(f"slower: {', '.join(flagged)}")
    if flagged or missing:
        return 1
    print("nothing slower")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    run = commands.add_parser("run", help="measure one build")
    run.add_argument("--build", required=True, type=Path, help="a release build (port/build/sdk-release): a debug build's times mean little")
    run.add_argument("--out", required=True, type=Path)
    run.add_argument("--repeats", type=int, default=3, help="runs of each scene")
    # A load is over in seconds, so a moment's other work on the machine moves it far more than a scene's hundreds of frames.
    run.add_argument("--load-repeats", type=int, default=5, help="runs of each load")
    run.add_argument("--size", default="1920x1080")
    run.add_argument("--only", nargs="*", help="only these loads and scenes, by name")
    compare = commands.add_parser("compare", help="compare two baselines")
    compare.add_argument("before", type=Path)
    compare.add_argument("after", type=Path)
    compare.add_argument("--any-device", action="store_true")
    options = parser.parse_args()
    if options.command == "run":
        command_run(options)
        return 0
    return command_compare(options)


if __name__ == "__main__":
    sys.exit(main())
