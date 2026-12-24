#!/usr/bin/env python3
"""ingame.py -- more than three weapons a unit (ExtraWeapons.h), tested in a running game with
tadr-cli (.agents/skills/tadr-drive). README.md beside this file says what each game checks.

    python3 src/DDraw/test/extra_weapons/ingame.py --game <an OTA game folder>    the first time: makes the instance
    python3 src/DDraw/test/extra_weapons/ingame.py                                the six skirmish games, every check
    python3 src/DDraw/test/extra_weapons/ingame.py --join <a second instance>     and the four network games
    python3 src/DDraw/test/extra_weapons/ingame.py --only extended --keep         one of them; the game left running

The games, one after the other:

stock     No unit type with a fourth weapon is loaded. Stock units fight, and the module's counters
          must show that none of its own code ran for them: the engine's did.

extended  Four unit types are made on the fly from stock ones (their .fbi with more weapons, their
          .cob with the first weapon's scripts copied for each: cobclone.py) and written loose
          into the instance's game folder:
            ZXT8    a light laser tower with eight lasers, Weapon1 to Weapon8
            ZXK4    a Peewee whose second gun is Weapon4, the gun on the arm of a unit that walks
            ZXK4B   that Peewee with a w4_badTargetCategory
            ZXT8H   the tower whose script starts sixteen threads that sleep
          and placed beside stock ones with the same targets. What each does is read from the debug
          pipe's `weapons` command (every slot of every unit, the counters) and from what its
          target has left. At its end the game is saved, ended, and the save loaded in a game
          started afresh.

patched   Another DLL patches the aim loop after the module installed: the units keep three weapons.

threads   Units of sixteen weapons fire at their full rate, and a script that keeps its threads busy
          starves none of its weapons.

scenes    The scenario files of scenarios/, one over the other in one game: towers, peewees, bad-target,
          return-fire, surrounded, mixed, guard, hold-fire, paralysis. README.md has a line for each.

battle    A skirmish as it is played, with the computer's player: scenarios/battle.json.

network   With --join: two machines, both with the module. The eight lasers are the host's, their
          target the joiner's.

versus    With --join: both players have such units and fight each other: scenarios/mp-host.json and
          mp-join.json.

forged    With --join: the host's game sends shots with wrong numbers, in the battle room and in play.

mismatch  With --join: the host with the module, the joiner without. The type with eight weapons
          must be in neither machine's game, and the game played without it.

The DLL is built here from a copy of this checkout's src/, kept beside the instances, in which the
mod's config has EXTRA_WEAPONS_ENABLE 1 (it is 0 in every mod's config, and a switch is turned on
in its config file only), with the debug pipe. Nothing the run makes is kept in the repository.

Exit status: 0 when every check passed, 1 when one failed or a game broke off, 2 when it could not be run.
"""
import argparse
import contextlib
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TADR = HERE.parents[3]
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
from game_instances import add_arguments # noqa: E402

SHARED = argparse.ArgumentParser(add_help=False)      # --game and --cli, as the other tests in a game have them
add_arguments(SHARED)
DRIVE = Path(SHARED.parse_known_args()[0].cli).resolve().parent      # the tool's folder: its modules are used here too
sys.path.insert(0, str(DRIVE))

from tadrdrive import archive, core      # noqa: E402
import cobclone                          # noqa: E402

SWITCH = "EXTRA_WEAPONS_ENABLE"
LOG_TAG = "[ExtraWeapons] "
MADE = r"zx[tka]\d\w{0,2}\.(fbi|cob)"        # the files this test writes into the game folder
ENEMY = (160, -96)                       # a unit's target, from the unit
APART = 800                              # two groups are this far apart at least: no weapon here reaches 400
CLEAR = 640                              # and every group this far from a commander
STORE = 1000000
HOGS = 34                                # threads a script keeps busy for good, of the 36 of sixteen weapons
STURDY = "CORFUS"                        # a target that outlasts the test and stands still
SCENARIOS = HERE / "scenarios"
SCENE_MAP = "Two Continents"             # the scenario files' map
OWN_C_PATHS = ("start", "aim", "names", "retaliate", "scan", "helpers", "splice", "ground")


NETWORK_GAMES = ("network", "versus", "forged", "mismatch")
GAMES = ("stock", "extended", "patched", "threads", "scenes", "battle", *NETWORK_GAMES)
SAVE = "xw8"            # the saved game's name


playing = False         # once the first game is about to start, what ends the run is a failure


def die(text):
    print(f"ingame: {text}", file=sys.stderr)
    sys.exit(1 if playing else 2)


def cli(*args, timeout=600, check=True):
    run = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), *map(str, args)], capture_output=True, text=True, timeout=timeout)
    if check and run.returncode:
        die(f"tadr-cli {' '.join(map(str, args))}: {(run.stderr or run.stdout).strip()[-400:]}")
    return run.stdout


def dll_of(copy: Path, mod) -> Path:
    return copy / "src" / "DDraw" / "Public" / f"{mod}-tadr_debug_pipe" / "tdraw.dll"


def mirror(copy: Path, mod, on=True):
    """Makes copy/src this checkout's src/, but for the mod's config, where the switch is on
    (or, with on=False, as the checkout has it: off).

    A file is copied when its size or time differs and keeps its time, so the build in the copy
    compiles what changed here and no more. The copy's own build folders are left alone."""
    source, target = TADR / "src", copy / "src"
    built = {("DDraw", "Release"), ("DDraw", "Public")}
    config = Path("DDraw") / f"config_{mod}.h"
    seen = set()
    for folder, folders, files in os.walk(source):
        rel = Path(folder).relative_to(source)
        folders[:] = [f for f in folders if (*rel.parts, f) not in built and f != "__pycache__"]
        (target / rel).mkdir(parents=True, exist_ok=True)
        for name in files:
            seen.add(rel / name)
            if rel / name == config:
                continue
            a, b = Path(folder) / name, target / rel / name
            sa = a.stat()
            if not b.is_file() or b.stat().st_size != sa.st_size or b.stat().st_mtime_ns != sa.st_mtime_ns:
                shutil.copy2(a, b)
    for folder, folders, files in os.walk(target):
        rel = Path(folder).relative_to(target)
        folders[:] = [f for f in folders if (*rel.parts, f) not in built]
        for name in files:
            if rel / name not in seen:
                (Path(folder) / name).unlink()
    text = (source / config).read_bytes()
    off, set_on = f"#define {SWITCH} 0".encode(), f"#define {SWITCH} 1".encode()
    if text.count(off) != 1:
        die(f"{config} does not have one '#define {SWITCH} 0': the test turns that line on in its copy")
    if on:
        text = text.replace(off, set_on)
    if not (target / config).is_file() or (target / config).read_bytes() != text:
        (target / config).write_bytes(text)         # its time is now: what includes it is compiled again


def build(copy: Path, mod, jobs, on=True):
    """tdraw.dll for the mod from the copy of the sources, with the debug pipe."""
    mirror(copy, mod, on)
    folder = dll_of(copy, mod).parent.name
    if core.WINDOWS:
        from tadrdrive import instance
        dd = copy / "src" / "DDraw"
        argv = [instance.vswhere_msbuild(), str(dd / "ddraw.vcxproj"), "/m", "/nologo", "/v:minimal",
                "/p:Configuration=ReleasePublic", "/p:Platform=x86", f"/p:TDRAW_CONFIG=TDRAW_CONFIG_{mod.upper()}%3BTADR_DEBUG_PIPE",
                f"/p:OutDir=Public\\{folder}\\", f"/p:IntDir=Release\\{folder}\\"]
        env = None
    else:
        argv = ["bash", str(DRIVE / "build-linux.sh"), str(copy), mod, "-DTADR_DEBUG_PIPE"]
        env = dict(os.environ, JOBS=str(jobs))
    run = subprocess.run(argv, capture_output=True, text=True, env=env)
    if run.returncode:
        die("the build failed:\n" + (run.stdout + run.stderr)[-3000:])
    if not dll_of(copy, mod).is_file():
        die(f"the build left no {dll_of(copy, mod)}")


# ---- the unit types -------------------------------------------------------------------------------

class Types:
    """Unit types made from stock ones, written loose into the game folder."""

    def __init__(self, game: Path, mod):
        self.vfs = archive.Vfs(game, archive=mod["archive"])   # the mod's own archive first, as the game mounts it
        self.folder = mod.get("units_section", "units")        # Escalation and TA Zero rename the unit folder
        self.units, self.scripts = self._folder(game, self.folder), self._folder(game, "scripts")
        self.made = 0
        for folder in (self.units, self.scripts):           # what an earlier run made
            for old in folder.iterdir():
                if re.fullmatch(MADE, old.name.lower()):
                    old.unlink()

    @staticmethod
    def _folder(game, name) -> Path:
        for entry in game.iterdir():            # in whatever case the folder is spelled
            if entry.is_dir() and entry.name.lower() == name.lower():
                return entry
        (game / name).mkdir()
        return game / name

    def stock(self, path) -> bytes:
        hit = self.vfs.open(path)
        if not hit:
            die(f"the game has no {path}")
        return hit[0]

    def category(self, base) -> set:
        """The words of a stock unit's Category line."""
        found = re.findall(r"(?im)^\s*Category\s*=([^;]*);", self.stock(f"{self.folder}/{base}.fbi").decode("latin-1"))
        return set(found[0].upper().split()) if found else set()

    def make(self, name, base, label, numbers, more="", script=None, **keys) -> str:
        """`base` under a new name, its first weapon also in each slot of `numbers`: the Weapon1
        line of its .fbi followed by a line for each number and by `more`. As a dict, `numbers`
        names each slot's own weapon. `keys` are lines of the .fbi to change,
        `script` changes the .cob once it has the weapons. Returns the first weapon's name."""
        fbi = self.stock(f"{self.folder}/{base}.fbi").decode("latin-1")
        for key, value in (("UnitName", name), ("Name", label), ("UnitNumber", str(31000 + self.made)), *keys.items()):
            fbi, n = re.subn(rf"(?im)^(\s*{key}\s*=)[^;]*;", lambda m: m.group(1) + value + ";", fbi)
            if n != 1:
                die(f"{self.folder}/{base}.fbi: {n} lines set {key}")
        first = re.findall(r"(?im)^\s*Weapon1\s*=\s*([^;\s]+)\s*;", fbi)
        if len(first) != 1:
            die(f"{self.folder}/{base}.fbi: {len(first)} lines set Weapon1")
        given = numbers if isinstance(numbers, dict) else dict.fromkeys(numbers, first[0])
        lines = "".join(f"\r\n\tWeapon{n}={weapon};" for n, weapon in given.items()) + more
        fbi = re.sub(r"(?im)^(\s*Weapon1\s*=[^;]*;)", lambda m: m.group(1) + lines, fbi)
        try:
            cob = cobclone.with_weapons(self.stock(f"scripts/{base}.cob"), list(numbers))
            cob = script(cob) if script else cob
        except cobclone.CobError as e:
            die(f"scripts/{base}.cob: {e}")
        (self.units / f"{name}.fbi").write_bytes(fbi.encode("latin-1"))
        (self.scripts / f"{name}.cob").write_bytes(cob)
        self.made += 1
        return first[0]


class Ground:
    """Where the map is flat, dry and bare, a 16-pixel cell each (the .tnt's cells: TntFile.h)."""

    def __init__(self, vfs, map_name):
        want = f"maps/{map_name}.tnt".lower()
        path = next((n for n in vfs.names("maps") if n == want), None)
        if not path:
            die(f"the game has no map {map_name!r}")
        tnt = vfs.open(path)[0]
        word = lambda at: int.from_bytes(tnt[at:at + 4], "little")
        self.w, self.h, cells, sea = word(4), word(8), word(16), word(0x24)
        heights = tnt[cells:cells + 4 * self.w * self.h:4]
        low, high = tnt[cells + 1:cells + 4 * self.w * self.h:4], tnt[cells + 2:cells + 4 * self.w * self.h:4]
        level = max(range(min(sea + 1, 255), 256), key=heights.count)       # the commonest height of the land
        good = bytes(height == level and a == 0xFF and b == 0xFF for height, a, b in zip(heights, low, high))
        self.rows = [good[y * self.w:(y + 1) * self.w] for y in range(self.h)]

    def flat(self, x0, y0, x1, y1) -> bool:
        cx0, cy0, cx1, cy1 = x0 // 16, y0 // 16, x1 // 16, y1 // 16
        if cx0 < 8 or cy0 < 8 or cx1 >= self.w - 8 or cy1 >= self.h - 8:
            return False
        return all(0 not in self.rows[cy][cx0:cx1 + 1] for cy in range(cy0, cy1 + 1))

    def spots(self, count, commanders) -> list:
        """`count` places with flat ground around, apart from each other and from the commanders."""
        found = []
        for y in range(256, self.h * 16 - 256, 32):
            for x in range(256, self.w * 16 - 256, 32):
                if (self.flat(x - 96, y - 192, x + 256, y + 96)
                        and all((x - cx) ** 2 + (y - cy) ** 2 >= CLEAR ** 2 for cx, cy in commanders)
                        and all(abs(x - fx) >= APART or abs(y - fy) >= APART for fx, fy in found)):
                    found.append((x, y))
                    if len(found) == count:
                        return found
        die(f"the map has flat ground for {len(found)} of the {count} groups: give --map another")


def ground_of(a) -> Ground:
    inst = core.Inst(a.instance)
    vfs = archive.Vfs(inst.gamedir, archive=inst.mod["archive"])
    try:
        return Ground(vfs, a.map)
    finally:
        vfs.close()


# ---- the game -------------------------------------------------------------------------------------

def log_lines(inst) -> list:
    path = core.log_path(inst)
    if not path.exists():
        return []
    return [line.split(LOG_TAG, 1)[1].rstrip() for line in path.read_text(encoding="latin-1", errors="replace").splitlines()
            if LOG_TAG in line]


def weapons(name) -> dict:
    """The pipe's `weapons all`: the counters, and every unit by its engine index."""
    reply = cli("pipe", name, "weapons", "all", timeout=60).strip()
    if "{" not in reply:
        die(f"the pipe's weapons command answered {reply[:200]!r}")
    got = json.loads(reply[reply.index("{"):])
    got["by_index"] = {u["index"]: u for u in got["units"]}
    return got


def scenario(name, file) -> dict:
    """Applies one of the scenario files: the engine's index of each unit, by its handle."""
    done = json.loads(cli("scenario", "apply", name, SCENARIOS / f"{file}.json", "--json"))
    return {handle: u["engine_index"] for handle, u in done["units"].items()}


def watch(name, seconds, every=0.5) -> list:
    """A `weapons all` every half second: [reply]."""
    samples, end = [], time.time() + seconds
    while time.time() < end:
        samples.append(weapons(name))
        time.sleep(every)
    return samples


def on_target(sample, index) -> list:
    """The weapons of a unit, by number from 1, that have something to shoot at: a unit or a point."""
    return [s["i"] + 1 for s in sample["by_index"][index]["slots"] if s["target"] or s["spot"] != 0x8000]


def shot_slots(samples, index) -> set:
    """The weapons of a unit seen reloading, by number from 1: each of them has fired."""
    return {s["i"] + 1 for sample in samples if index in sample["by_index"] for s in sample["by_index"][index]["slots"] if s["reload"] > 0}


class Game:
    """One skirmish game: launched, a scenario applied, and its units found again by handle."""

    def __init__(self, a, dll, ground):
        self.a, self.ground, self.handles = a, ground, {}
        cli("launch", a.instance, "--headless", "--res", "1024x768", "--map", a.map, "--speed", "10", "--dll", dll,
            "--player", "0:1:0:0", "--player", "1:2:1:1")
        cli("skirmish", a.instance, "--mapping", "mapped", "--los", "permanent")
        self.commanders = [tuple(u["world"]) for u in json.loads(cli("roster", a.instance, "--json"))["units"]]

    def apply(self, out: Path, groups):
        """`groups` is a list of lists of scenario units, each unit's "pos" an offset in its group."""
        units = []
        for group, (x, y) in zip(groups, self.ground.spots(len(groups), self.commanders)):
            for unit in group:
                units.append(dict(unit, pos=[x + unit["pos"][0], y + unit["pos"][1]]))
        path = out / "scenario.json"
        path.write_text(json.dumps({
            "format": "ta-scenario/1", "description": "extra weapons: " + out.name, "on_error": "abort", "units": units,
            # Full stores, so no weapon waits for energy; and no planner on the enemy's seat.
            "setup": {"clear_existing": False, "switches": {"noshake": True}, "players": [
                {"slot": 0, "controller": "human", "metal": STORE, "energy": STORE, "storage": {"metal": STORE, "energy": STORE}},
                {"slot": 1, "controller": "ai", "ai": "off", "metal": STORE, "energy": STORE, "storage": {"metal": STORE, "energy": STORE}}]},
        }, indent=1))
        print("ingame: " + cli("scenario", "apply", self.a.instance, path).strip().splitlines()[0])
        roster = json.loads(cli("roster", self.a.instance, "--json"))["units"]
        for unit in units:
            near = min((r for r in roster if r["type"].upper() == unit["type"].upper() and r["owner"] == unit["owner"]),
                       key=lambda r: (r["world"][0] - unit["pos"][0]) ** 2 + (r["world"][1] - unit["pos"][1]) ** 2, default=None)
            if not near:
                die(f"the roster has no {unit['type']} for {unit['id']}")
            self.handles[unit["id"]] = near["engine_index"]
            unit["at"] = unit["pos"]
        self.units = {u["id"]: u for u in units}

    def watch(self, seconds, every=0.5) -> list:
        return watch(self.a.instance, seconds, every)

    def of(self, sample, handle):
        return sample["by_index"].get(self.handles[handle])


def unit(handle, kind, owner, pos, **more):
    return dict({"id": handle, "type": kind, "owner": owner, "pos": list(pos), "facing": 0}, **more)


def pair(handle, kind, order=False):
    """A unit of mine and a sturdy enemy building in its reach; shot at will, or by order."""
    mine = unit(handle, kind, 0, (0, 0), fire="at_will", stance="hold")
    if order:
        mine["orders"] = [{"cmd": "attack", "target": handle + "_foe"}]
    return [mine, unit(handle + "_foe", STURDY, 1, ENEMY)]


def lost(game, samples, handle, until=None):
    """The health `handle` lost between the first and the last sample it lived through (none
    later than tick `until`), and the ticks between."""
    seen = [(s["tick"], game.of(s, handle)["health"]) for s in samples
            if game.of(s, handle) and game.of(s, handle)["health"] > 0 and (until is None or s["tick"] <= until)]
    if len(seen) < 2:
        return 0, 0
    return seen[0][1] - seen[-1][1], seen[-1][0] - seen[0][0]


class Report:
    def __init__(self):
        self.lines, self.failed = [], 0

    def check(self, name, passed, detail=""):
        self.failed += not passed
        self.lines.append(f"{'ok' if passed else 'FAIL':4} {name}" + (f": {detail}" if detail else ""))
        print(self.lines[-1])


def counters_clean(report, last, where):
    c = last["counters"]
    report.check(f"{where}: no slot number past a unit's count, no slot at the wrong address",
                 c["violation"] == 0 and c["mismatch"] == 0, f"violation {c['violation']}, mismatch {c['mismatch']}")


def stock_game(a, dll, ground, out, report):
    """Stock units fight with no extended type loaded: none of the module's own code runs."""
    game = Game(a, dll, ground)
    try:
        said = log_lines(core.Inst(a.instance))
        report.check("stock: the module is installed", any(line.startswith("installed") for line in said),
                     "; ".join(said[:3]) or "no line in the log")
        brawl = [unit(f"a{i}", "ARMPW", 0, (0, 40 * i), fire="at_will", orders=[{"cmd": "attack", "target": f"c{i}"}]) for i in range(4)]
        brawl += [unit(f"c{i}", "CORAK", 1, (200, 40 * i), fire="at_will", orders=[{"cmd": "attack", "target": f"a{i}"}]) for i in range(4)]
        game.apply(out, [pair("tower", "ARMLLT"), pair("kbot", "ARMPW", order=True), brawl])
        samples = game.watch(a.seconds)
    finally:
        if not a.keep:
            cli("quit", a.instance, check=False, timeout=120)
    last = samples[-1]
    (out / "weapons.json").write_text(json.dumps(last, indent=1))
    report.check("stock: no type has more than three weapons", last["extended"] is False)
    ran = {name: last["counters"][name] for name in OWN_C_PATHS if last["counters"][name]}
    report.check("stock: every unit ran the engine's own code", not ran, f"the module's own paths ran: {ran}" if ran else
                 f"{last['counters']['stock_splice']} passes through the spliced sites, all for slots 1 to 3")
    report.check("stock: the spliced sites were passed", last["counters"]["stock_splice"] > 0)
    counters_clean(report, last, "stock")
    for handle in ("tower", "kbot"):
        took, ticks = lost(game, samples, handle + "_foe")
        report.check(f"stock: the {handle}'s target was shot", took > 0, f"{took} health in {ticks} ticks")
    return samples


def extended_game(a, dll, ground, types, out, report):
    laser = types.make("ZXT8", "ARMLLT", "Eight Lasers", range(2, 9))
    types.make("ZXK4", "ARMPW", "Peewee Four", [4])
    types.make("ZXT8H", "ARMLLT", "Hogged Eight", range(2, 9), script=lambda cob: cobclone.with_hogs(cob, 12, brief=4))
    # Two sturdy buildings, and a category word only one of them has: weapon 4 may not shoot that one.
    barred, free = "CORLAB", STURDY
    words = sorted(types.category(barred) - types.category(free))
    if not words:
        barred, free = free, barred
        words = sorted(types.category(barred) - types.category(free))
    if not words:
        die(f"{barred} and {free} have the same categories in this game")
    types.make("ZXK4B", "ARMPW", "Peewee Picky", [4], more=f"\r\n\tw4_badTargetCategory={words[0]};")
    game = Game(a, dll, ground)
    inst = core.Inst(a.instance)
    try:
        said = log_lines(inst)
        report.check("extended: the module is installed", any(line.startswith("installed") for line in said),
                     "; ".join(said[:3]) or "no line in the log")
        for name, count in (("ZXT8", 8), ("ZXK4", 4), ("ZXK4B", 4)):
            report.check(f"extended: {name} was read with {count} weapons", any(re.match(rf"{name}\b.* has {count} weapons", line) for line in said))
        # Ordered onto the building its fourth weapon may not shoot: the first weapon takes the
        # order's target, the fourth has to find the other.
        picky = [unit("picky", "ZXK4B", 0, (0, 0), fire="at_will", stance="hold", orders=[{"cmd": "attack", "target": "barred"}]),
                 unit("barred", barred, 1, (104, -72)), unit("free", free, 1, (104, 48))]
        ordered = [unit("ordered", "ZXT8", 0, (0, 0), fire="hold", stance="hold"), unit("ordered_foe", STURDY, 1, ENEMY)]
        game.apply(out, [pair("eight", "ZXT8"), pair("one", "ARMLLT"), pair("four", "ZXK4", order=True),
                         pair("two", "ARMPW", order=True), picky, ordered, [unit("hog", "ZXT8H", 0, (0, 0), fire="hold")]])
        samples = game.watch(a.seconds)

        # Orders, on a tower that holds its fire: every slot takes the unit, then the ground.
        me, foe = game.handles["ordered"], game.handles["ordered_foe"]
        cli("order", a.instance, "--unit", me, "--expect", "ZXT8", "attack", "unit", foe)
        time.sleep(1)
        on_unit = game.of(weapons(a.instance), "ordered")
        x, y = game.units["ordered"]["at"][0] + 120, game.units["ordered"]["at"][1] + 40
        cli("order", a.instance, "--unit", me, "--expect", "ZXT8", "attack", "pos", x, y)
        time.sleep(1)
        on_ground = game.of(weapons(a.instance), "ordered")
        last = weapons(a.instance)
        loaded, crash = saved_and_loaded(a, inst, dll, game, ("order", a.instance, "--unit", me, "--expect", "ZXT8", "attack", "pos", x + 16, y))
    finally:
        if not a.keep:
            cli("quit", a.instance, check=False, timeout=120)
        (inst.gamedir / "SAVEGAME" / (SAVE + ".SAV")).unlink(missing_ok=True)
    (out / "weapons.json").write_text(json.dumps(last, indent=1))
    (out / "samples.json").write_text(json.dumps([{k: v for k, v in s.items() if k != "by_index"} for s in samples]))
    (out / "orders.json").write_text(json.dumps({"foe": foe, "on_unit": on_unit, "on_ground": on_ground}, indent=1))

    eight = game.of(samples[0], "eight")
    report.check("extended: the tower has eight slots, a laser in each",
                 bool(eight) and eight["count"] == 8 and all(s["state"] & 2 and (s["weapon"] or "").upper() == laser.upper() for s in eight["slots"]),
                 json.dumps(eight["slots"]) if eight and eight["count"] != 8 else "")
    report.check("extended: a shot left each of the eight slots", all(n > 0 for n in last["fired"][:8]), f"shots by slot {last['fired'][:8]}")
    # Over the same ticks: the eight lasers' target does not outlast the watch.
    alive = [s["tick"] for s in samples if game.of(s, "eight_foe") and game.of(s, "eight_foe")["health"] > 0]
    many, ticks_many = lost(game, samples, "eight_foe")
    single, ticks_single = lost(game, samples, "one_foe", until=alive[-1] if alive else None)
    rate = (many / ticks_many) / (single / ticks_single) if many and single and ticks_many and ticks_single else 0
    # OTA's tower script lets each copy of its weapon fire on its own. A mod's may not: in
    # Escalation's, FirePrimary holds a flag for 800 ms that every AimPrimary waits on, and the
    # copies share it, so there the eight lasers take turns and must only outdo one tower.
    least = 6.0 if core.Inst(a.instance).meta()["mod"] == "ota" else 1.5
    report.check("extended: eight lasers do the harm of eight towers" if least == 6.0 else "extended: eight lasers do more harm than one tower",
                 least <= rate <= 9.5, f"{rate:.1f} times a stock tower's ({many} health in {ticks_many} ticks, {single} in {ticks_single})")

    reloading = any(game.of(s, "four") and game.of(s, "four")["slots"][3]["reload"] > 0 for s in samples)
    report.check("extended: the Peewee's fourth weapon, on its arm, fires", reloading, "slot 4 was seen reloading" if reloading else "slot 4 never reloaded")
    both, ticks_both = lost(game, samples, "four_foe")
    gun, ticks_gun = lost(game, samples, "two_foe")
    rate = (both / ticks_both) / (gun / ticks_gun) if both and gun and ticks_both and ticks_gun else 0
    report.check("extended: two guns do the harm of two", 1.6 <= rate <= 2.4, f"{rate:.1f} times a stock Peewee's ({both} in {ticks_both} ticks, {gun} in {ticks_gun})")

    no, yes = game.handles["barred"], game.handles["free"]
    seen = [game.of(s, "picky")["slots"] for s in samples if game.of(s, "picky")]
    split = [slots for slots in seen if slots[0]["target"] == no and slots[3]["target"] == yes]
    wrong = [slots for slots in seen if slots[3]["target"] == no]
    report.check(f"extended: w4_badTargetCategory={words[0]} keeps weapon 4 off the {barred} its unit is ordered to attack, and on the {free} beside it",
                 not wrong and len(split) * 2 >= len(seen) > 0,
                 f"in {len(split)} of {len(seen)} samples weapon 1 was on the {barred} and weapon 4 on the {free}; in {len(wrong)} weapon 4 was on the {barred}")

    # The engine's attack order names the target to the first weapon; the others take it when
    # they pick targets themselves, which a unit that holds its fire does not. Its attack-ground
    # order gives the point to the first and the second, and the third is another order's.
    held = [(s["target"], s["spot"]) for s in on_unit["slots"]] if on_unit else []
    report.check("extended: under an attack order, weapons 4 to 8 do as the second and third",
                 bool(held) and held[0] == (foe, 0x8000) and len(set(held[1:])) == 1, f"the slots hold {held}")
    held = [(s["target"], s["spot"]) for s in on_ground["slots"]] if on_ground else []
    report.check("extended: an attack-ground order reaches weapons 4 to 8 as it does the first two",
                 bool(held) and held[0][1] != 0x8000 and all(h == held[0] for h in held[:2] + held[3:]), f"the slots hold {held}")
    ran = {name: last["counters"][name] for name in ("start", "aim", "names", "scan", "helpers", "splice", "ground")}
    report.check("extended: the module's own paths ran", all(ran.values()), str(ran))
    counters_clean(report, last, "extended")

    # The saved game, loaded by a game started afresh: the engine's record of a unit has three
    # weapons, so the others start as a new unit's do, and must then pick up again.
    after = loaded[-1] if loaded else None
    report.check("saved: the game loads in a fresh process", bool(after) and "no crash" in crash, crash.strip().splitlines()[0] if crash.strip() else "it did not reach play")
    if after:
        eight = game.of(after, "ordered")
        report.check("saved: the tower has its eight slots again", bool(eight) and eight["count"] == 8 and all(s["state"] & 2 for s in eight["slots"]))
        report.check("saved: ordered again, its weapons 4 to 8 hold the point and shots leave them",
                     bool(eight) and all(x["spot"] != 0x8000 for x in eight["slots"][3:]) and all(n > 0 for n in after["fired"][3:8]),
                     f"shots by slot since the load {after['fired'][:8]}; the slots hold {[(x['target'], x['spot']) for x in eight['slots']] if eight else None}")
        # Its Create started four threads more, over by the save: a script begun anew would have them.
        begun, was, now = (game.of(s, "hog") for s in (samples[0], last, loaded[0]))
        had = [u and (u["threads"], u["busy"]) for u in (begun, was, now)]
        report.check("saved: a script with more threads busy than the engine has goes on with them where it was",
                     all(had) and had[1] == had[2] and had[1][0] == 20 and had[0][1] >= had[1][1] + 4 > 12, f"threads and busy at the start {had[0]}, at the save {had[1]}, loaded {had[2]}")
        report.check("saved: the Peewee's fourth weapon fires again",
                     any(game.of(s, "four") and game.of(s, "four")["slots"][3]["reload"] > 0 for s in loaded))
        counters_clean(report, after, "saved")
    (out / "loaded.json").write_text(json.dumps([{k: v for k, v in s.items() if k != "by_index"} for s in loaded]))
    return samples


def threads_game(a, dll, ground, out, report):
    """What a unit's script threads allow: a stock tower, sixteen lasers with a copied script each,
    sixteen guns that each turn a part of their own, and sixteen lasers whose script keeps all its
    threads but two busy. Each has an enemy of its own that outlasts the watch and holds its fire."""
    game = Game(a, dll, ground)
    kinds = {"one": "ARMLLT", "sixteen": "ZXT16", "guns": "ZXT16G", "hog": "ZXT16H"}
    try:
        game.apply(out, [[unit(h, kind, 0, (0, 0), fire="at_will", stance="hold"), unit(h + "_foe", "ZXT1", 1, ENEMY, fire="hold")] for h, kind in kinds.items()])
        samples = game.watch(min(a.seconds, 12))
        no_crash(report, "threads", a.instance)
    finally:
        if not a.keep:
            cli("quit", a.instance, check=False, timeout=120)
    (out / "samples.json").write_text(json.dumps([{k: v for k, v in s.items() if k != "by_index"} for s in samples]))
    last = samples[-1]
    of = {h: [u for u in (game.of(s, h) for s in samples) if u] for h in kinds}
    had = {h: sorted({u["threads"] for u in us}) for h, us in of.items()}
    report.check("threads: ten for a unit of one weapon, thirty-six for sixteen", had == {"one": [10], "sixteen": [36], "guns": [36], "hog": [36]}, str(had))
    aimed = [s for s in samples if s["tick"] >= samples[0]["tick"] + 90]    # the guns have turned to their target
    harm = {h: lost(game, aimed, h + "_foe") for h in kinds}                # the health lost, and the ticks it took
    times = {h: harm[h][0] / max(1, harm[h][1]) / max(1e-9, harm["one"][0] / max(1, harm["one"][1])) for h in kinds}
    busy = {h: max(u["busy"] for u in us) for h, us in of.items()}
    said = {h: f"{times[h]:.1f} times a stock tower's harm; up to {busy[h]} threads busy at once" for h in kinds}
    # A mod's tower script may make its copies take turns (extended_game()); the guns' script is the test's own.
    alone = core.Inst(a.instance).meta()["mod"] == "ota"
    report.check("threads: sixteen lasers with a copied script each do the harm of sixteen towers" if alone else "threads: sixteen lasers do more harm than one tower",
                 (14.5 if alone else 1.5) <= times["sixteen"] <= 17.5, said["sixteen"])
    report.check("threads: so do sixteen guns that each turn a part of their own, more of them at once than the engine has threads",
                 14.5 <= times["guns"] <= 17.5 and busy["guns"] >= 16, said["guns"])
    fired = {h: shot_slots(samples, game.handles[h]) for h in kinds}
    report.check("threads: with two left for sixteen lasers, each still gets its turn", fired["hog"] == set(range(1, 17)) and busy["hog"] == 36, f"fired: {sorted(fired['hog'])}")
    c = last["counters"]
    report.check("threads: and none asked its script for the muzzle while all were busy", c["no_piece"] == 0 < c["refused"], f"unanswered {c['no_piece']}; put off for a tick {c['refused']}")
    counters_clean(report, last, "threads")


def saved_and_loaded(a, inst, dll, game, order):
    """Saves the game running, ends it, loads the save in a new one and gives `order` there:
    ([sample], the crash verb's answer)."""
    name = a.instance
    cli("keys", name, "tab")
    time.sleep(0.5)
    if "SAVEGAME" not in cli("ui", name):       # Escalation's Tab menu has the options one step further
        cli("ui", name, "click", "OPTIONS")
        time.sleep(0.5)
    for step in (("click", "SAVEGAME"), ("fill", "GAMENAME", SAVE), ("click", "LOAD")):    # the save screen is the load screen's, its button too
        cli("ui", name, *step)
        time.sleep(0.5)
    if not (inst.gamedir / "SAVEGAME" / (SAVE + ".SAV")).is_file():
        die("the game wrote no save")
    cli("quit", name, timeout=120)
    cli("launch", name, "--headless", "--res", "1024x768", "--dll", dll)
    if "MSGBOX.GUI" in cli("ui", name):         # a mod's message at the start (Escalation's)
        cli("keys", name, "return")
        time.sleep(0.5)
    for step in (("click", "SINGLE"), ("click", "LoadGame"), ("select", "GAMES", SAVE)):
        cli("ui", name, *step)
        time.sleep(0.5)
    cli("ui", name, "click", "LOAD", check=False)           # the load can outlast the click's look at the screen after it
    end = time.time() + 90
    while json.loads(cli("status", name)).get("progress") != 3:
        if time.time() > end:
            return [], cli("crash", name, check=False)
        time.sleep(1)
    # The scenario's switch is the old process's: without it no weapon picks a building that is
    # no threat, and the fourth weapon has no order to go by.
    cli("switches", name, "shootall=on")
    if "1 (0x01)" in cli("peek", name, "*0x511DE8+0x38A51:1"):      # a loaded game starts paused
        cli("keys", name, "pause")
    # The save keeps three weapons a unit, so the others have lost the point they were ordered
    # to shoot, and the engine's order gives it again only when a weapon of the unit has fired:
    # none may, since a weapon the save caught aiming waits for an answer that the load threw
    # away (0x4B20F9 clears each thread's callback; stock units do the same). The order again.
    cli(*order)
    return game.watch(min(a.seconds, 8)), cli("crash", name, check=False)


def network_game(a, dll, out, report):
    """Two machines: the eight lasers are the host's, their target the joiner's."""
    ground = ground_of(a)
    with two_machines(a, (dll, dll), lambda types: types.make("ZXT8", "ARMLLT", "Eight Lasers", range(2, 9))):
        cli("mp", "start", a.instance, a.join, "--map", a.map, "--headless", "--speed", "10", timeout=900)
        commanders = [tuple(u["world"]) for u in json.loads(cli("roster", a.instance, "--json"))["units"]]
        spots = ground.spots(2, commanders)
        halves = {a.instance: [("eight", "ZXT8", (0, 0)), ("one", "ARMLLT", (0, 0))],
                  a.join: [("eight_foe", STURDY, ENEMY), ("one_foe", STURDY, ENEMY)]}
        index = {}
        for name, half in halves.items():       # each peer makes its own units
            units = [{"id": handle, "type": kind, "owner": 0, "pos": [x + dx, y + dy]}
                     for (handle, kind, (dx, dy)), (x, y) in zip(half, spots)]
            path = out / f"{name}.json"
            path.write_text(json.dumps({"format": "ta-scenario/1", "description": "extra weapons over the network: " + name,
                                        "on_error": "abort", "units": units,
                                        "setup": {"clear_existing": False, "switches": {"noshake": True}}}, indent=1))
            print("ingame: " + cli("scenario", "apply", name, path).strip().splitlines()[0])
            roster = json.loads(cli("roster", name, "--json"))["units"]
            for u in units:
                near = min((r for r in roster if r["type"].upper() == u["type"] and r["owner"] == 0),
                           key=lambda r: (r["world"][0] - u["pos"][0]) ** 2 + (r["world"][1] - u["pos"][1]) ** 2, default=None)
                if not near:
                    die(f"{name}'s roster has no {u['type']} for {u['id']}")
                index[u["id"]] = near["engine_index"]       # the same slot on every peer
        samples, end = [], time.time() + a.seconds
        while time.time() < end:
            samples.append((weapons(a.instance), weapons(a.join)))
            time.sleep(0.5)
        agree = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "check", a.instance], capture_output=True, text=True, timeout=300)
    (out / "samples.json").write_text(json.dumps([[{k: v for k, v in s.items() if k != "by_index"} for s in pair] for pair in samples]))
    here, there = samples[-1]
    seen = there["by_index"].get(index["eight"])
    report.check("network: the joiner has the host's tower with its eight slots", bool(seen) and seen["count"] == 8,
                 f"the joiner's game has {seen and seen['count']} slots for it")
    report.check("network: the two games give the type the same checksum",
                 bool(seen) and seen["checksum"] == here["by_index"][index["eight"]]["checksum"])
    report.check("network: and its script the same number of threads",
                 bool(seen) and seen["threads"] == here["by_index"][index["eight"]]["threads"] == 20, f"{seen and seen['threads']} at the joiner's")
    # Weapons 2 and 3 are the tower's alone and travel as the engine's own packet: 4 to 8, in
    # the message of their own, must keep up with them.
    shots = there["fired"][:8]
    report.check("network: the shots of weapons 4 to 8 arrived at the joiner as those of 2 and 3 did",
                 shots[1] > 0 and all(abs(n - shots[1]) <= 2 for n in shots[2:]), f"shots launched in the joiner's game, by slot: {shots}")
    sent, got = here["messages"], there["messages"]
    report.check("network: every one of them left as an ExtraWeaponFired message, none as the engine's packet",
                 sent["sent"] > 0 and sent["dropped"] == 0 and abs(sent["sent"] - got["received"]) <= 8,
                 f"the host sent {sent['sent']} and held back {sent['dropped']}; the joiner played {got['received']}")

    def health(peer, handle):
        return [(pair[peer]["tick"], pair[peer]["by_index"][index[handle]]["health"]) for pair in samples
                if index[handle] in pair[peer]["by_index"] and pair[peer]["by_index"][index[handle]]["health"] > 0]
    # In the joiner's game, whose unit the target is. Damage comes over in its own packets, so
    # the rate is loose; the shots above are the exact count.
    many, single = health(1, "eight_foe"), health(1, "one_foe")
    single = [h for h in single if many and h[0] <= many[-1][0]]
    rate = 0
    if len(many) > 1 and len(single) > 1 and single[0][1] > single[-1][1]:
        rate = ((many[0][1] - many[-1][1]) / (many[-1][0] - many[0][0])) / ((single[0][1] - single[-1][1]) / (single[-1][0] - single[0][0]))
    report.check("network: the joiner's building takes the harm of eight lasers", rate >= 5.0, f"{rate:.1f} times what a stock tower does to its own")
    report.check("network: the two games agree on every unit", agree.returncode == 0, (agree.stdout + agree.stderr).strip().splitlines()[-1][:200] if (agree.stdout + agree.stderr).strip() else "")
    counters_clean(report, here, "network, the host")
    counters_clean(report, there, "network, the joiner")


def mismatch_game(a, dll, plain, out, report):
    """Two machines, the host with the module and the joiner on the same sources without it, both
    with the eight-laser type in their folders."""
    ground = ground_of(a)
    answers, rosters, crashes = {}, {}, {}
    with two_machines(a, (dll, plain), lambda types: types.make("ZXT8", "ARMLLT", "Eight Lasers", range(2, 9))):
        started = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "start", a.instance, a.join, "--map", a.map,
                                  "--headless", "--speed", "10"], capture_output=True, text=True, timeout=900)
        report.check("mismatch: a game starts between a host with the module and a joiner without", started.returncode == 0,
                     (started.stderr or started.stdout).strip()[-300:] if started.returncode else "")
        if started.returncode:
            return
        commanders = [tuple(u["world"]) for u in json.loads(cli("roster", a.instance, "--json"))["units"]]
        (x, y), = ground.spots(1, commanders)
        for name, dx in ((a.instance, 0), (a.join, 256)):      # each machine asks for the type, and for a stock tower
            path = out / f"{name}.json"
            path.write_text(json.dumps({"format": "ta-scenario/1", "description": "extra weapons, one machine without: " + name,
                                        "on_error": "skip", "setup": {"clear_existing": False},
                                        "units": [{"id": "eight", "type": "ZXT8", "owner": 0, "pos": [x + dx, y]},
                                                  {"id": "one", "type": "ARMLLT", "owner": 0, "pos": [x + dx, y + 96]}]}, indent=1))
            run = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "scenario", "apply", name, str(path)], capture_output=True, text=True, timeout=120)
            answers[name] = (run.stdout + run.stderr).strip()
        time.sleep(3)
        for name in (a.instance, a.join):
            rosters[name] = sorted(u["type"].upper() for u in json.loads(cli("roster", name, "--json"))["units"])
            crashes[name] = cli("crash", name, check=False).strip()
        agree = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "check", a.instance], capture_output=True, text=True, timeout=300)
    (out / "answers.json").write_text(json.dumps({"apply": answers, "rosters": rosters, "crash": crashes}, indent=1))
    # The two games' checksums of the type differ, and the engine leaves such a type out of the game on both machines.
    gone = all("no unit type named 'ZXT8'" in answers[name] and "ZXT8" not in rosters[name] for name in answers)
    report.check("mismatch: the type with eight weapons is in neither machine's game", gone,
                 "" if gone else " / ".join(text.replace("\n", " | ")[:200] for text in answers.values()))
    report.check("mismatch: stock units are made on both, and the two games agree on every unit",
                 all(rosters[name].count("ARMLLT") == 2 for name in rosters) and agree.returncode == 0,
                 f"{rosters}; {(agree.stdout + agree.stderr).strip().splitlines()[-1][:120] if (agree.stdout + agree.stderr).strip() else ''}")
    report.check("mismatch: neither game crashed", all("no crash" in text for text in crashes.values()), " / ".join(t.splitlines()[0] for t in crashes.values() if t))


def scene_types(types):
    """The unit types of the scenario files (scenarios/)."""
    types.make("ZXT8", "ARMLLT", "Eight Lasers", range(2, 9))
    types.make("ZXT10", "ARMLLT", "Ten Lasers", range(4, 11))           # Weapon2 and Weapon3 left out
    types.make("ZXT16", "ARMLLT", "Sixteen Lasers", range(2, 17))
    laser = types.make("ZXT16H", "ARMLLT", "Hogged Lasers", range(2, 17), script=lambda cob: cobclone.with_hogs(cob, HOGS))
    types.make("ZXT16G", "ARMANNI", "Sixteen Guns", dict.fromkeys(range(2, 17), laser), Weapon1=laser,
               script=lambda cob: cobclone.turrets(types.stock("scripts/ARMANNI.cob"), 16, 90 * 182))
    types.make("ZXT5", "ARMLLT", "Mixed Tower", {4: "ARM_DISINTEGRATOR", 5: "EMG"})
    types.make("ZXT5B", "ARMLLT", "Burst Tower", {5: "EMG"})            # and no script for a weapon 4
    types.make("ZXK4", "ARMPW", "Peewee Four", [4])
    types.make("ZXK4G", "ARMPW", "Peewee Guard", [4], canattack="0")
    types.make("ZXA5", "ARMBRAWL", "Brawler Guard", [4], canattack="0")
    types.make("ZXT8S", "ARMLLT", "Sturdy Eight", range(2, 9), MaxDamage="30000")
    types.make("ZXT1", "CORLLT", "Sturdy Tower", [], MaxDamage="30000")
    types.make("ZXA4", "CORAK", "A.K. Four", [4])
    barred, free = types.category("CORSOLAR"), types.category("CORRAD")
    if not barred - free:
        die("CORSOLAR has no category of its own beside CORRAD's in this game")
    types.make("ZXK4B", "ARMPW", "Peewee Picky", [4], more=f"\r\n\tw4_badTargetCategory={sorted(barred - free)[0]};")


def no_crash(report, where, *names):
    said = {name: cli("crash", name, check=False).strip() for name in names}
    report.check(f"{where}: no crash", all("no crash" in text for text in said.values()), " / ".join(t.splitlines()[0] for t in said.values() if t))


def patched_game(a, dll, out, report):
    """Another DLL patches the aim loop after this one was loaded, as a recorder would: the units keep
    three weapons, and the game is played. The patch is the engine's own `add edx,eax` in its other
    encoding, so nothing but the module's check can tell."""
    cli("launch", a.instance, "--headless", "--res", "1024x768", "--map", SCENE_MAP, "--speed", "10", "--dll", dll,
        "--player", "0:1:0:0", "--player", "1:2:1:1")
    try:
        said = cli("pipe", a.instance, "fake_patch").strip()
        if "patched" not in said or "ERR" in said:
            die(f"fake_patch answered {said!r}")
        cli("skirmish", a.instance, "--mapping", "mapped", "--los", "permanent")
        at = scenario(a.instance, "hold-fire")
        seen = watch(a.instance, 3)
        log = [line for line in log_lines(core.Inst(a.instance)) if "another DLL" in line]
        no_crash(report, "patched", a.instance)
    finally:
        if not a.keep:
            cli("quit", a.instance, check=False, timeout=120)
    (out / "weapons.json").write_text(json.dumps(seen[-1], indent=1))
    report.check("patched: the log names the place", len(log) == 1 and "0x0049E4EC" in log[0], "; ".join(log))
    tower = seen[-1]["by_index"][at["tower"]]
    report.check("patched: a tower of eight lasers has three, and no type more", len(tower["slots"]) == 3 and seen[-1]["extended"] is False, f"{len(tower['slots'])} weapons")
    report.check("patched: it fires them", shot_slots(seen, at["tower"]) == {1, 2, 3}, f"fired: {sorted(shot_slots(seen, at['tower']))}")


def scenes_game(a, dll, out, report):
    """The small scenario files one after the other in one game, each over the units of the one
    before: so an array slot that had a unit with sixteen weapons gets one with four.
    The first turns the computer's planner off, which a game takes once: it would order its units about."""
    cli("launch", a.instance, "--headless", "--res", "1024x768", "--map", SCENE_MAP, "--speed", "10", "--dll", dll,
        "--player", "0:1:0:0", "--player", "1:2:1:1")
    kept = {}

    def scene(file, seconds):
        at = scenario(a.instance, file)
        kept[file] = watch(a.instance, seconds)
        return at, kept[file]
    try:
        cli("skirmish", a.instance, "--mapping", "mapped", "--los", "permanent")
        at, seen = scene("towers", a.seconds)
        ten, sixteen, frame = (shot_slots(seen, at[h]) for h in ("ten", "sixteen", "frame"))
        report.check("towers: with Weapon2 and Weapon3 left out, the other eight fire and those two never", ten == {1, *range(4, 11)}, f"fired: {sorted(ten)}")
        report.check("towers: all sixteen weapons of a unit fire", sixteen == set(range(1, 17)), f"fired: {sorted(sixteen)}")
        stood = sum(at["frame"] in x["by_index"] for x in seen)
        report.check("towers: a tower under construction fires none of its eight", stood * 2 > len(seen) and not frame, f"fired: {sorted(frame)}; it stood in {stood} of {len(seen)} samples")
        muzzle = {x["piece"] for sample in seen for x in sample["shots"]}       # one barrel, whichever the weapon
        report.check("towers: no weapon was put off for want of a thread", seen[-1]["counters"]["refused"] == 0, f"put off for a tick {seen[-1]['counters']['refused']}")
        high = [x["up"] for sample in seen for x in sample["shots"] if x["unit"] == at["sixteen"]]
        report.check("towers: every shot leaves the barrel, none the tower's foot",
                     bool(high) and min(high) * 2 > max(high), f"{len(high)} shots began {min(high, default=0)} to {max(high, default=0)} above the tower's foot")

        at, seen = scene("peewees", a.seconds)
        fired = [shot_slots(seen, i) for h, i in at.items() if h.startswith("blob#")]
        report.check("peewees: six idle Peewees pick the enemy by themselves and each fires weapons 1 and 4",
                     len(fired) == 6 and all(f == {1, 4} for f in fired), f"fired: {[sorted(f) for f in fired]}")

        at, seen = scene("bad-target", a.seconds)
        both = [x["by_index"] for x in seen if at["picky"] in x["by_index"] and at["barred"] in x["by_index"]]
        aims = {there: [x[at["picky"]]["slots"][3]["target"] for x in both if (at["free"] in x) == there] for there in (True, False)}
        report.check("bad-target: weapon 4 passes its bad target by, the nearer one, for the one behind it",
                     at["free"] in aims[True] and at["barred"] not in aims[True], f"with both alive it was on the farther in {aims[True].count(at['free'])} of {len(aims[True])} samples, on the nearer in {aims[True].count(at['barred'])}")
        report.check("bad-target: with nothing else in reach it shoots at that one too, as the engine's own weapons do", at["barred"] in aims[False])

        before = weapons(a.instance)["counters"]["retaliate"]
        at, seen = scene("return-fire", a.seconds)
        fired = shot_slots(seen, at["struck"])

        def aimed(tower, slots):
            return {s["target"] for x in seen if at[tower] in x["by_index"] for s in x["by_index"][at[tower]]["slots"][slots]} - {0}
        each = {n: aimed("struck", slice(n - 1, n)) for n in range(2, 9)}       # weapon 1's next target is the engine's order to give
        report.check("return-fire: each of weapons 2 to 8 aims at the tower that hit theirs and at nothing else", all(aims == {at["striker"]} for aims in each.values()),
                     f"by weapon: {each}, the striker is {at['striker']}")
        report.check("return-fire: the module's own answer to a hit ran", seen[-1]["counters"]["retaliate"] > before)
        # A target the weapons picked, not an order's: stopping the tower is all that takes it away.
        cli("order", a.instance, "--unit", at["striker"], "--expect", "ZXT1", "stop")
        busy = on_target(watch(a.instance, 1)[-1], at["struck"])
        cli("order", a.instance, "--unit", at["struck"], "--expect", "ZXT8S", "stop")
        after = watch(a.instance, 2)
        idle = [on_target(x, at["struck"]) for x in after[1:]]
        hits = after[0]["by_index"][at["struck"]]["health"] - after[-1]["by_index"][at["struck"]]["health"]
        report.check("return-fire: told to stop, all eight weapons let the target they picked go", set(range(4, 9)) <= set(busy) and not any(idle), f"on it before: {busy}; after: {max(idle, key=len)}; it lost {hits} health meanwhile")

        at, seen = scene("surrounded", a.seconds)
        crowd = {i for h, i in at.items() if h.startswith(("west#", "east#"))}
        picks = [{s["target"] for s in x["by_index"][at["tower"]]["slots"][3:]} - {0} for x in seen
                 if at["tower"] in x["by_index"] and x["by_index"][at["tower"]]["health"] < 30000 and len(crowd & set(x["by_index"])) >= 8]
        report.check("surrounded: hit from all sides, weapons 4 to 8 do not all turn on the same one",
                     len(picks) >= 5 and sorted(len(p) for p in picks)[len(picks) // 2] >= 4, f"targets at once, a sample each: {[len(p) for p in picks]}")

        at, seen = scene("mixed", a.seconds)
        far, near = ([x["by_index"][at[h]]["slots"] for x in seen if at[h] in x["by_index"]] for h in ("far", "near"))
        fired = shot_slots(seen[2:], at["far"])     # what is ready to fire has begun by then
        reloads = sum(slots[0]["reload"] > 0 for slots in far[len(far) // 2:])
        report.check("mixed: ordered onto ground only weapon 1 reaches, it goes on shooting there", fired == {1} and reloads >= 3 and far[-1][0]["spot"] != 0x8000,
                     f"fired: {sorted(fired)}; weapon 1 reloads in {reloads} of the last {len(far) - len(far) // 2} samples")
        close = [x["by_index"][at["close"]]["slots"] for x in seen if at["close"] in x["by_index"]]
        fired = shot_slots(seen, at["close"])
        report.check("mixed: ordered onto ground that all reach, the commandfire weapon in slot 4 stays silent", fired == {1, 5} and all(slots[3]["spot"] == 0x8000 for slots in close), f"fired: {sorted(fired)}")
        fired = shot_slots(seen, at["near"])
        report.check("mixed: at will, weapons 1 and 5 fire and the commandfire weapon does not", fired == {1, 5}, f"fired: {sorted(fired)}")
        pieces = {x["piece"] for sample in seen for x in sample["shots"] if x["unit"] == at["burst"] and x["weapon"].upper() == "EMG"}
        report.check("mixed: a burst in slot 5 goes on from its own muzzle", len(muzzle) == 1 and pieces == muzzle != {0}, f"from piece {pieces}; the tower's muzzle is {muzzle}")

        at, seen = scene("guard", a.seconds)
        # Where a guard stands is the engine's to choose, in reach or not: so what they aim at.
        for guard, raider, what in (("guard", "raider", "a Peewee"), ("flyer", "air_raider", "a Brawler")):
            aims = {n: {s["target"] for x in seen if at[guard] in x["by_index"] for s in x["by_index"][at[guard]]["slots"] if s["i"] + 1 == n} - {0} for n in (1, 4)}
            report.check(f"guard: {what} that takes no attack order turns both guns on who shoots what it guards", all(a == {at[raider]} for a in aims.values()), f"by weapon: {aims}, the raider is {at[raider]}")

        at, seen = scene("hold-fire", 3)
        busy = on_target(seen[-1], at["tower"])
        cli("keys", a.instance, "ctrl+a")
        cli("keys", a.instance, "f")                # the order button: from fire at will to hold fire
        after = watch(a.instance, 3)
        idle = [on_target(x, at["tower"]) for x in after[1:]]
        report.check("hold-fire: told to hold its fire, all eight weapons let their target go", busy == list(range(1, 9)) and not any(idle), f"on a target before: {busy}; after: {max(idle, key=len)}")
        kept["hold-fire"] = seen + after

        # The last one: a paralysing shot still in flight would hit the next scene's unit in its place.
        at, seen = scene("paralysis", a.seconds)
        held = [on_target(x, at["tower"]) for x in seen if at["tower"] in x["by_index"]]
        first = next((n for n, h in enumerate(held) if h), len(held))
        let_go = [h for h in held[first:] if 1 not in h]
        report.check("paralysis: a paralysed tower lets the ground it was ordered to shoot go, with every weapon", held[first:first + 1] == [[1, 2, *range(4, 9)]] and let_go and not any(let_go),
                     f"on it before: {held[first:first + 1]}; after: {max(let_go, key=len, default=None)}, in {len(let_go)} samples")
        counters_clean(report, seen[-1], "scenes")
        no_crash(report, "scenes", a.instance)
    finally:
        if not a.keep:
            cli("quit", a.instance, check=False, timeout=120)
        (out / "samples.json").write_text(json.dumps({f: [{k: v for k, v in x.items() if k != "by_index"} for x in seen] for f, seen in kept.items()}))


def fought(report, where, samples, waves):
    """Of each side's walking units with a fourth gun: some fired it, and some of each side died."""
    for side, members in waves.items():
        fourth = sum(4 in shot_slots(samples, i) for i in members)
        alive = sum(i in samples[-1]["by_index"] and samples[-1]["by_index"][i]["type"].startswith("ZX") for i in members)
        report.check(f"{where}: {side} kbots walk into the fight and fire their fourth gun", fourth * 4 >= len(members) > 0, f"{fourth} of {len(members)}")
        report.check(f"{where}: some of {side} died", alive < len(members), f"{alive} of {len(members)} left")


def computer_built(sample) -> list:
    """The types of the computer's units that the battle's scenario did not give it."""
    return sorted({u["type"] for u in sample["units"] if u["owner"] == 1 and u["type"] not in ("CORCOM", "CORAK") and not u["type"].startswith("ZX")})


def battle_game(a, dll, out, report):
    """A skirmish as it is played: commanders, the computer's planner, two armies."""
    cli("launch", a.instance, "--headless", "--res", "1024x768", "--map", SCENE_MAP, "--speed", "10", "--dll", dll,
        "--player", "0:1:0:0", "--player", "1:2:1:1")
    samples = []
    try:
        cli("skirmish", a.instance, "--mapping", "mapped", "--los", "true")
        at = scenario(a.instance, "battle")
        samples = watch(a.instance, max(2 * a.seconds, 16))      # the armies need ten seconds to meet
        seen, end = len(samples), time.time() + 60
        while not (built := computer_built(samples[-1])) and time.time() < end:    # its first building came at tick 206 to 1341
            samples += watch(a.instance, 2)
        no_crash(report, "battle", a.instance)
    finally:
        if not a.keep:
            cli("quit", a.instance, check=False, timeout=120)
        (out / "samples.json").write_text(json.dumps([{k: v for k, v in s.items() if k != "by_index"} for s in samples]))
    # the first 24 of each group are the ones with a fourth gun
    fought(report, "battle", samples[:seen], {side: [at[f"{group}#{n}"] for n in range(24)] for side, group in (("the player's", "arm"), ("the computer's", "core"))})
    last = samples[-1]
    report.check("battle: the game ran on", last["tick"] - samples[0]["tick"] > 15 * a.seconds, f"{last['tick'] - samples[0]['tick']} ticks")
    report.check("battle: the computer plays on: it builds", bool(built), ", ".join(built))
    counters_clean(report, last, "battle")


def forged_game(a, dll, out, report):
    """A player whose game sends shots with wrong numbers, in the battle room and in play."""
    bad_room = [(18800, 0, 0, 80), (18800, 0, 3, 80), (1, 0, 3, 80), (65535, 65535, 255, 80)]     # in the room there is no unit at all
    with two_machines(a, (dll, dll), scene_types):
        start_match(a, lambda: [forge(a.instance, *numbers) for numbers in bad_room])
        at = scenario(a.instance, "mp-host")
        time.sleep(1)
        before = weapons(a.join)
        report.check("forged: the joiner's game refused every shot sent to the battle room, and came into play", before["messages"]["refused"] == len(bad_room), f"sent {len(bad_room)}, refused {before['messages']['refused']}")
        tower = at["host_tower"]                # eight weapons: 0 to 7
        stock = next(u["index"] for u in before["units"] if u["type"] == "ARMPW")
        bad_play = [(0, 0, 3, 80), (65535, 0, 3, 80), (18800, 0, 7, 80), (tower, 65535, 3, 80), (tower, 0, 2, 80), (tower, 0, 8, 80), (tower, 0, 255, 80), (stock, 0, 3, 80), (tower, 0, 7, 81)]
        for numbers in bad_play:
            forge(a.instance, *numbers)
        forge(a.instance, tower, 0, 7, 80)      # and a right one
        time.sleep(1)
        after = weapons(a.join)
        refused, played = (after["messages"][k] - before["messages"][k] for k in ("refused", "received"))
        report.check("forged: in play it refused each with a wrong unit, target, slot or weapon", refused == len(bad_play), f"sent {len(bad_play)}, refused {refused}")
        report.check("forged: and played those with right numbers", played >= 1, f"played {played}")
        time.sleep(2)
        agree = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "check", a.instance], capture_output=True, text=True, timeout=300)
        report.check("forged: the two games agree on every unit", agree.returncode == 0, ((agree.stdout + agree.stderr).strip().splitlines() or [""])[-1][:200])
        no_crash(report, "forged", a.instance, a.join)
        counters_clean(report, after, "forged, the joiner")


def forge(name, shooter, target, slot, weapon):
    said = cli("pipe", name, "fake_shot", shooter, target, slot, weapon).strip()
    if "sent" not in said or "ERR" in said:
        die(f"fake_shot answered {said!r}")


def start_match(a, in_the_room):
    """tadr-cli mp start, with `in_the_room` called in the battle room once both are in it."""
    from tadrdrive import netgame
    from tadrdrive.cli import run_verb
    step, called = netgame.tadr_cli, []

    def with_ours(*args):
        if "READY0" in args and not called:
            called.append(1)
            in_the_room()
            time.sleep(1)
        return step(*args)
    netgame.tadr_cli = with_ours
    try:
        run_verb("mp", "start", a.instance, a.join, "--map", SCENE_MAP, "--headless", "--speed", "10")
    except SystemExit as e:
        if e.code:
            die(f"mp start: {e.code}")
    finally:
        netgame.tadr_cli = step
    if not called:
        die("the battle room was not seen: tadr-cli's lobby walk has changed")


def versus_game(a, dll, out, report):
    """Two players, each with units of more than three weapons, fighting each other."""
    peers, samples = (a.instance, a.join), []
    with two_machines(a, (dll, dll), scene_types):
        cli("mp", "start", *peers, "--map", SCENE_MAP, "--headless", "--speed", "10", timeout=900)
        at = [scenario(name, file) for name, file in zip(peers, ("mp-host", "mp-join"))]
        end = time.time() + 2 * a.seconds
        while time.time() < end:
            samples.append([weapons(name) for name in peers])
            time.sleep(0.5)
        agree = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "check", a.instance], capture_output=True, text=True, timeout=300)
        no_crash(report, "versus", *peers)
    (out / "samples.json").write_text(json.dumps([[{k: v for k, v in s.items() if k != "by_index"} for s in pair] for pair in samples]))
    here, there = samples[-1]
    for me, (side, wave) in enumerate((("the host's", "host_wave"), ("the joiner's", "join_wave"))):
        mine = [pair[me] for pair in samples]       # each player's units as its own machine has them
        fought(report, "versus", mine, {side: [at[me][f"{wave}#{n}"] for n in range(20)]})
    for sender, receiver, what in ((here, there, "the host's shots reach the joiner"), (there, here, "the joiner's shots reach the host")):
        sent, got = sender["messages"], receiver["messages"]
        report.check(f"versus: {what}", sent["sent"] > 0 and sent["dropped"] == 0 and abs(sent["sent"] - got["received"]) <= max(12, sent["sent"] // 20),
                     f"sent {sent['sent']}, held back {sent['dropped']}, played {got['received']}")
    report.check("versus: the two games agree on every unit", agree.returncode == 0, ((agree.stdout + agree.stderr).strip().splitlines() or [""])[-1][:200])
    counters_clean(report, here, "versus, the host")
    counters_clean(report, there, "versus, the joiner")


@contextlib.contextmanager
def two_machines(a, dlls, make):
    """The host and the joiner with these DLLs and `make`'s unit types, and as they were after it."""
    pair = (core.Inst(a.instance), core.Inst(a.join))
    before = [inst.meta()["dll"] for inst in pair]
    for inst, dll in zip(pair, dlls):
        inst.save_meta(dict(inst.meta(), dll=str(dll)))
        types = Types(inst.gamedir, inst.mod)
        make(types)
        types.vfs.close()
    try:
        yield
    finally:
        for inst, dll in zip(pair, before):
            if not a.keep:
                cli("stop", inst.name, check=False, timeout=120)
            inst.save_meta(dict(inst.meta(), dll=dll))


def main():
    global playing
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, parents=[SHARED])
    ap.add_argument("--instance", default="xw-ota", help="the tadr-cli instance to run in (default xw-ota; made when missing)")
    ap.add_argument("--map", default="Moon Quartet", help="a map with much flat, bare land (default Moon Quartet)")
    ap.add_argument("--only", default="", help="one of the games: " + ", ".join(GAMES))
    ap.add_argument("--join", help="a second instance of the same game: with it four more games are played, over the network, "
                                   "this one joining: both machines with the module, then this one without")
    ap.add_argument("--seconds", type=float, default=20, help="how long each game's units are watched (default 20)")
    ap.add_argument("--out", help="where the replies and the report go (default: extra_weapons/ in the instance)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 8, help="compile jobs (default: every core)")
    ap.add_argument("--no-build", action="store_true", help="run the DLL as it was last built")
    ap.add_argument("--keep", action="store_true", help="leave the last game running at the end")
    a = ap.parse_args()
    if a.only and a.only not in GAMES:
        die("--only takes one of " + ", ".join(GAMES))
    if a.only in NETWORK_GAMES and not a.join:
        die(f"--only {a.only} needs --join <a second instance of the same game>")

    inst = core.Inst(a.instance)
    if not inst.exists and not a.game:
        die(f"no instance {a.instance} yet: give --game <an OTA game folder> to make it")
    mod = inst.meta()["mod"] if inst.exists else "ota"      # any mod that keeps the stock units this test builds on
    # one copy of the sources for each checkout that runs the test, beside the instances
    copy = Path(inst.dir).parent.parent / "xw-src" / hashlib.sha1(str(TADR).encode()).hexdigest()[:10]
    dll = dll_of(copy, mod)
    plain = dll_of(copy.with_name(copy.name + "-off"), mod)     # the same sources with the switch off, for the mismatch game
    mismatch = bool(a.join) and a.only in ("", "mismatch")
    if not a.no_build:
        if a.only != "mismatch":
            build(copy, mod, a.jobs)
        if mismatch:
            build(plain.parents[4], mod, a.jobs, on=False)
    if mismatch and not plain.is_file():
        die(f"no {plain}: run once without --no-build")
    if not inst.exists:
        cli("create", a.instance, "--game", a.game, "--mod", mod, "--dll", dll)
    for name in filter(None, (a.instance, a.join)):
        if not core.Inst(name).exists or core.Inst(name).meta()["mod"] != mod:
            die(f"{name} is not an instance of {mod}")
        if json.loads(cli("status", name))["running"]:
            die(f"{name} is running: quit it first (tadr-cli quit {name})")

    out = Path(a.out) if a.out else inst.dir / "extra_weapons"
    mark = out / ".extra_weapons"               # of a folder the user names, only one this test made is emptied
    if a.out and out.exists() and any(out.iterdir()) and not mark.is_file():
        die(f"{out} holds files that are not this test's: give --out a new or an empty folder")
    shutil.rmtree(out, ignore_errors=True)
    for game in GAMES:
        (out / game).mkdir(parents=True)
    mark.write_text("made by src/DDraw/test/extra_weapons/ingame.py, which empties this folder at each run\n")

    types = Types(inst.gamedir, inst.mod)       # and takes an earlier run's unit types away
    ground = Ground(types.vfs, a.map)
    report, started = Report(), time.time()
    playing = True
    before = inst.meta().get("dll")             # a launch with --dll keeps it: the instance gets its own back
    try:
        if a.only in ("", "stock"):
            stock_game(a, dll, ground, out / "stock", report)
        if a.only in ("", "extended"):
            extended_game(a, dll, ground, types, out / "extended", report)
        if a.only in ("", "patched", "threads", "scenes", "battle"):
            scene_types(types)
        types.vfs.close()
        if a.only in ("", "patched"):
            patched_game(a, dll, out / "patched", report)
        if a.only in ("", "threads"):
            threads_game(a, dll, ground, out / "threads", report)
        if a.only in ("", "scenes"):
            scenes_game(a, dll, out / "scenes", report)
        if a.only in ("", "battle"):
            battle_game(a, dll, out / "battle", report)
        if a.join and a.only in ("", "network"):
            network_game(a, dll, out / "network", report)
        if a.join and a.only in ("", "versus"):
            versus_game(a, dll, out / "versus", report)
        if a.join and a.only in ("", "forged"):
            forged_game(a, dll, out / "forged", report)
        if mismatch:
            mismatch_game(a, dll, plain, out / "mismatch", report)
    finally:
        if before and not a.keep:
            inst.save_meta(dict(inst.meta(), dll=before))
    report.lines.append(f"ingame: {len(report.lines) - report.failed} passed, {report.failed} failed, in {time.time() - started:.0f} s; the replies are in {out}")
    print(report.lines[-1])
    (out / "report.txt").write_text("\n".join(report.lines) + "\n")
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
