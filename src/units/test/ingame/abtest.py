#!/usr/bin/env python3
"""abtest.py -- unit scripts tested in a running game, with tadr-cli (.agents/skills/tadr-drive).

    python3 src/units/test/ingame/abtest.py --game <an OTA game folder>     the first time: makes the instance
    python3 src/units/test/ingame/abtest.py                                 every case and every check
    python3 src/units/test/ingame/abtest.py --only gun,sleep --keep         some of them; the game left running

One game, every test in it at once:

A/B. cases.py describes small unit scripts. For each, two unit types are made on the fly from a
     stock unit (its .fbi under a new name): one with the script compiled to a .cob, one with the
     same .cob and the Lua text written from the same description (program.py). One unit of each is
     placed the same way, with the same target or attacker if the case has one, and the DLL writes
     what every script is asked and does at each game tick (src/DDraw/ScriptTrace.h). The two units'
     lines must be the same, from the first tick to the last.

Checks. checks/*.lua are Lua unit scripts that test the Lua functions themselves in the game and
     log `CHECK name ok` or `CHECK name FAILED ...` (checks/lib.lua). Each runs on a unit of a type
     made the same way, with the stock unit's own .cob.

Reload. steps.py is one unit type whose Lua file is rewritten while the game runs, with
     `+units reload` typed in the chat after each change: a file that does not compile, the unit
     passing from COB to Lua, script:Reload, an error in a thread. Named `reload` for --only.

Network. With --join NAME, a second instance: a game of two machines after the first, in which no
     Lua file may be read and a Lua type's unit must do as its COB twin, line for line. Named
     `network` for --only.

Saved. At the end the game is saved from its own menu, ended, and the save loaded in a game started
     afresh: it must reach play with every Lua file loaded again and no error logged, and
     checks/saved.lua's unit must start again at Create. Named `saved` for --only.

The DLL is built here from a copy of this checkout's src/, kept beside the instances, in which
the mod's config has LUA_UNIT_SCRIPTS_ENABLE 1 (it is 0 in every mod's config, and a switch is
turned on in its config file only), with the debug pipe. Nothing the run makes is kept in the
repository: the unit types go into the instance's game folder, the results into --out.

Exit status: 0 when every case and check passed, 1 when one failed, 2 when the run itself broke.
"""
import argparse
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
DRIVE = TADR / ".agents" / "skills" / "tadr-drive" / "scripts"
sys.path.insert(0, str(DRIVE))
sys.path.insert(0, str(HERE))

from tadrdrive import archive, core      # noqa: E402
import cases as cases_module             # noqa: E402
import cobfile                           # noqa: E402
import program                           # noqa: E402
import steps as steps_module             # noqa: E402
import trace                             # noqa: E402

SWITCH = "LUA_UNIT_SCRIPTS_ENABLE"
GAME_TICK = "*0x511DE8+0x38A47:4"        # TAdynmemStruct::GameTime
TRACE_FILE = "abtrace.txt"
SAVE = "abtest"                          # the saved game's name
MADE = r"z[aknr]\d\d[cl]?\.(fbi|cob|lua)|zchecklib\.lua"      # the files this test writes into a game folder
NET_COB, NET_LUA, NET_TRACE = "ZN00C", "ZN00L", "abtrace-net.txt"
PAUSED = "*0x511DE8+0x38A51:1"           # IsGamePaused
LOG_TAG = "[Units] "

# Where things stand: on flat ground, so a COB unit and its Lua twin are asked the same things.
ENEMY = (160, -96)          # a unit's target or attacker, from the unit
TOWER_REACH = 300           # the laser tower's range: it shoots at will once its own target is gone
ROOM = 352                  # two tests are this far apart at least: a unit, its enemy and where it is sent stay clear of the next
MARGIN = 16
CLEAR = 512                 # and every unit this far from where a commander stands, out of its laser
STORE = 1000000             # each seat's metal and energy
# The enemies. A target whose model moves (a solar collector opening) is aimed at a little differently
# from one unit to the next, so the targets are buildings that stand still.
STURDY, WEAK, TOWER = "CORFUS", "CORESTOR", "CORLLT"


def die(text):
    print(f"abtest: {text}", file=sys.stderr)
    sys.exit(2)


def cli(*args, timeout=600, check=True):
    run = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), *map(str, args)], capture_output=True, text=True, timeout=timeout)
    if check and run.returncode:
        die(f"tadr-cli {' '.join(map(str, args))}: {(run.stderr or run.stdout).strip()[-400:]}")
    return run.stdout


def dll_of(copy: Path, mod) -> Path:
    return copy / "src" / "DDraw" / "Public" / f"{mod}-tadr_debug_pipe" / "tdraw.dll"


def mirror(copy: Path, mod):
    """Makes copy/src this checkout's src/, but for the mod's config, where unit scripts are on.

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
    off, on = f"#define {SWITCH} 0".encode(), f"#define {SWITCH} 1".encode()
    if text.count(off) != 1:
        die(f"{config} does not have one '#define {SWITCH} 0': the test turns that line on in its copy")
    text = text.replace(off, on)
    if not (target / config).is_file() or (target / config).read_bytes() != text:
        (target / config).write_bytes(text)         # its time is now: what includes it is compiled again


def build(copy: Path, mod, jobs):
    """tdraw.dll for the mod from the copy of the sources, with the debug pipe."""
    mirror(copy, mod)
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

    def __init__(self, game: Path, mod_archive):
        self.game = game
        self.vfs = archive.Vfs(game, archive=mod_archive)      # the mod's own archive first, as the game mounts it
        self.units = self._folder("units")
        self.scripts = self._folder("scripts")
        self.made = []
        for folder in (self.units, self.scripts):           # what an earlier run made
            for old in folder.iterdir():
                if re.fullmatch(MADE, old.name.lower()):
                    old.unlink()

    def _folder(self, name) -> Path:
        for entry in self.game.iterdir():       # in whatever case the folder is spelled
            if entry.is_dir() and entry.name.lower() == name:
                return entry
        (self.game / name).mkdir()
        return self.game / name

    def stock(self, path) -> bytes:
        hit = self.vfs.open(path)
        if not hit:
            die(f"the game has no {path}")
        return hit[0]

    def has(self, unit) -> bool:
        return self.vfs.open(f"units/{unit}.fbi") is not None

    def pieces(self, base):
        """The stock unit's piece names, in its .cob's order; None when the game has no such unit."""
        if not self.has(base):
            return None
        return cobfile.parse(self.stock(f"scripts/{base}.cob"))["pieces"]

    def make(self, name, base, cob: bytes, lua: str = None, label=""):
        fbi = self.stock(f"units/{base}.fbi").decode("latin-1")
        number = 30000 + len(self.made)
        for key, value in (("UnitName", name), ("Name", (label or name)[:30]), ("UnitNumber", str(number))):
            fbi, n = re.subn(rf"(?im)^(\s*{key}\s*=)[^;]*;", lambda m: m.group(1) + value + ";", fbi)
            if n != 1:
                die(f"units/{base}.fbi: {n} lines set {key}")
        (self.units / f"{name}.fbi").write_bytes(fbi.encode("latin-1"))
        (self.scripts / f"{name}.cob").write_bytes(cob)
        if lua is not None:
            (self.scripts / f"{name}.lua").write_text(lua, encoding="latin-1", newline="\n")
        self.made.append(name)


def script_of(case, pieces) -> program.Script:
    s = program.Script(pieces, statics=case.statics, general=case.general)
    for f in case.functions:
        s.function(f[0], f[1], f[2], f[3] if len(f) > 3 else ())
    return s


# ---- the game -------------------------------------------------------------------------------------

def placed(unit_id, unit_type, x, y, stimulus, fire="hold"):
    """The scenario's entries for one unit and what its stimulus puts beside it."""
    unit = {"id": unit_id, "type": unit_type, "owner": 0, "pos": [x, y], "facing": 0, "fire": "hold", "stance": "hold"}
    out = [unit]
    foe = {"attack": STURDY, "weak": WEAK, "hit": TOWER, "die": TOWER}.get(stimulus)
    if foe:
        if foe != TOWER:
            unit["fire"] = fire
            unit["orders"] = [{"cmd": "attack", "target": "t" + unit_id}]
        enemy = {"id": "t" + unit_id, "type": foe, "owner": 1, "pos": [x + ENEMY[0], y + ENEMY[1]], "facing": 0}
        if stimulus == "weak":
            enemy["health"] = 3
        if foe == TOWER:                        # ordered, so every tower opens fire at the same tick
            enemy["orders"] = [{"cmd": "attack", "target": unit_id}]
        out.append(enemy)
    if stimulus == "die":
        unit["health"] = 5
    if stimulus == "hurt":
        unit["health"] = 60
    if stimulus == "move":
        unit["orders"] = [{"cmd": "move", "to": [x + 160, y + 64]}]
    return out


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
        feature_low, feature_high = tnt[cells + 1:cells + 4 * self.w * self.h:4], tnt[cells + 2:cells + 4 * self.w * self.h:4]
        level = max(range(min(sea + 1, 255), 256), key=heights.count)       # the commonest height of the land
        good = bytes(height == level and a == 0xFF and b == 0xFF for height, a, b in zip(heights, feature_low, feature_high))
        self.rows = [good[y * self.w:(y + 1) * self.w] for y in range(self.h)]

    def flat(self, x0, y0, x1, y1) -> bool:
        """Whether every cell the box touches is on the map, away from its edge, at the land's commonest height and bare."""
        cx0, cy0, cx1, cy1 = x0 // 16, y0 // 16, x1 // 16, y1 // 16
        if cx0 < 8 or cy0 < 8 or cx1 >= self.w - 8 or cy1 >= self.h - 8:
            return False
        return all(0 not in self.rows[cy][cx0:cx1 + 1] for cy in range(cy0, cy1 + 1))


class Layout:
    """Spots on flat ground: the units that stand alone in rows from the map's top, the ones with an
    enemy or an order from its bottom. No weapon that shoots at will reaches a unit of another
    test: two tests are as far apart as the longer of their reaches, and the length between a unit
    and its enemy. A reach of 0 is a test where nothing shoots but at the target it was ordered to."""

    def __init__(self, ground, commanders):
        self.ground, self.commanders, self.busy_spots = ground, commanders, []
        self.quiet = self._quiet()
        self.lowest_quiet = 0

    @staticmethod
    def apart(reach):
        return max(ROOM, reach and reach + int((ENEMY[0] ** 2 + ENEMY[1] ** 2) ** 0.5) + MARGIN)

    def _clear(self, x, y, by):
        return all((x - cx) ** 2 + (y - cy) ** 2 >= by ** 2 for cx, cy in self.commanders)

    def _quiet(self):
        for y in range(160, self.ground.h * 16, 96):
            for x in range(160, self.ground.w * 16, 96):
                if self.ground.flat(x - 40, y - 40, x + 40, y + 40) and self._clear(x, y, CLEAR):
                    yield x, y

    def _busy(self, reach):
        mine = self.apart(reach)
        # Every 32: a unit's way over the ground depends on where in the map's squares it starts.
        for y in range(self.ground.h * 16 // 32 * 32 - 160, self.lowest_quiet + mine, -32):
            for x in range(160, self.ground.w * 16, 32):
                if (self.ground.flat(x - 64, y + ENEMY[1] - 64, x + ENEMY[0] + 80, y + 96) and self._clear(x, y, max(CLEAR, mine))
                        and all(abs(x - bx) >= max(mine, theirs) or abs(y - by) >= max(mine, theirs)
                                for bx, by, theirs in self.busy_spots)):
                    return x, y
        return None

    def place(self, wanted) -> list:
        """A spot for each (stimulus, reach) of the list, in its order: [(x, y)]. The units that
        stand alone are placed first and the long reaches before the short, which packs best."""
        spots = [None] * len(wanted)
        for i, (stimulus, _) in enumerate(wanted):
            if stimulus in (None, "hurt"):
                spots[i] = next(self.quiet, None)
                if not spots[i]:
                    die("the map has no more flat ground for the units that stand alone")
                self.lowest_quiet = max(self.lowest_quiet, spots[i][1])
        for i in sorted((i for i in range(len(wanted)) if not spots[i]), key=lambda i: -wanted[i][1]):
            spots[i] = self._busy(wanted[i][1])
            if not spots[i]:
                die(f"the map has flat ground for {len(self.busy_spots)} of the "
                    f"{sum(1 for stimulus, _ in wanted if stimulus not in (None, 'hurt'))} units with an enemy or an order")
            self.busy_spots.append((*spots[i], self.apart(wanted[i][1])))
        return spots


def game_tick(name) -> int:
    return int(json.loads(cli("peek", name, "--json", GAME_TICK))["peeks"][0]["value"].split()[0])


def chat(name, text):
    """Types a chat line in the game, key by key."""
    cli("keys", name, "return", *("space" if c == " " else f"char:{c}" for c in text), "return", timeout=60)


def reload_steps(a, inst, types, traced_cob) -> list:
    """Runs steps.py's steps in the running game. [(name, passed, [why])]."""
    results = []
    lua_path = types.scripts / f"{steps_module.TYPE}.lua"
    for step in steps_module.STEPS:
        why = []
        if step.get("at_start"):
            new = log_lines(inst)
            if step.get("cob_ran") and not traced_cob:
                why.append("the trace does not show the .cob's Create on the unit")
        else:
            before = len(log_lines(inst))
            lua_path.write_text(step["lua"], encoding="latin-1", newline="\n")
            chat(a.instance, f"+units reload {steps_module.TYPE}")
            deadline = time.time() + 20
            while True:
                new = log_lines(inst)[before:]
                if all(any(re.search(e, line) for line in new) for e in step["expect"]) or time.time() > deadline:
                    break
                time.sleep(0.3)
            if step.get("settle"):                  # time for what must not happen to happen
                time.sleep(step["settle"])
                new = log_lines(inst)[before:]
        why += [f"never logged: {e}" for e in step["expect"] if not any(re.search(e, line) for line in new)]
        why += [f"logged: {line}" for line in new for f in step.get("forbid", ()) if re.search(f, line)]
        if step.get("beats_after_error") and not why:   # the old threads, still running after the failed reload
            failed_at = next(i for i, line in enumerate(new) if re.search(step["expect"][0], line))
            if not any(re.search(step["beats_after_error"], line) for line in new[failed_at + 1:]):
                why.append("the unit's threads stopped at the failed reload")
        results.append((step["name"], not why, why))
    return results


def saved_step(a, inst, dll, lua_types, check_type) -> list:
    """Saves the running game from its menu, ends it, loads the save in a game started afresh.
    lua_types: the types whose Lua file must load again; check_type: checks/saved.lua's.
    [(name, passed, [why])]."""
    name, results = a.instance, []
    save = inst.gamedir / "SAVEGAME" / (SAVE + ".SAV")
    alive = {u["type"].upper() for u in json.loads(cli("roster", name, "--json"))["units"]}
    cli("keys", name, "tab")
    time.sleep(0.5)
    if "SAVEGAME" not in cli("ui", name):       # a mod's Tab menu with the options one step further (Escalation's)
        cli("ui", name, "click", "OPTIONS")
        time.sleep(0.5)
    for step in (("click", "SAVEGAME"), ("fill", "GAMENAME", SAVE), ("click", "LOAD")):    # the save screen is the load screen's, its button too
        cli("ui", name, *step)
        time.sleep(0.5)
    results.append(("a game with Lua units in it is saved", save.is_file(), [] if save.is_file() else [f"no {save}"]))
    if not save.is_file():
        return results
    cli("quit", name, timeout=120)
    try:
        cli("launch", name, "--headless", "--res", "1024x768", "--dll", dll)
        if "MSGBOX.GUI" in cli("ui", name):     # a mod's message at the start
            cli("keys", name, "return")
            time.sleep(0.5)
        for step in (("click", "SINGLE"), ("click", "LoadGame"), ("select", "GAMES", SAVE)):
            cli("ui", name, *step)
            time.sleep(0.5)
        cli("ui", name, "click", "LOAD", check=False)       # the load can outlast the click's look at the screen after it
        deadline = time.time() + 90
        while json.loads(cli("status", name)).get("progress") != 3 and time.time() < deadline:
            time.sleep(1)
        playing = json.loads(cli("status", name)).get("progress") == 3
        if playing and "1 (0x01)" in cli("peek", name, PAUSED):     # a loaded game starts paused
            cli("keys", name, "pause")
        wanted = [rf"{check_type}: CHECKS DONE"] if check_type and check_type in alive else []
        deadline = time.time() + 30
        while playing and time.time() < deadline and not all(any(re.match(w, line) for line in log_lines(inst)) for w in wanted):
            time.sleep(0.5)
        first = game_tick(name) if playing else 0
        time.sleep(1)
        crash = cli("crash", name, check=False).strip()
        why = [] if playing else ["the load did not reach play"]
        why += [] if "no crash" in crash else crash.splitlines()[:3]
        why += [] if not playing or game_tick(name) > first else [f"the game stands at tick {first}"]
        results.append(("the save loads in a game started afresh, and the game runs", not why, why))
        if not playing:
            return results
        logged = log_lines(inst)                # the new game's: the log starts over with each launch
        back = {u["type"].upper() for u in json.loads(cli("roster", name, "--json"))["units"]}
        why = [f"{t} is not in the loaded game" for t in sorted(alive - back) if t.startswith("Z")]
        results.append(("every unit of the tests is in the loaded game", not why, why))
        mine = [t for t in lua_types if t in back]
        why = [f"the log does not say scripts\\{t}.lua was loaded" for t in mine if not any(line.startswith(f"scripts\\{t}.lua loaded") for line in logged)]
        why += [line for line in logged if any(line.startswith(f"scripts\\{t}.lua failed") for t in mine)]
        results.append((f"the Lua file of each of the {len(mine)} Lua types alive is loaded again", bool(mine) and not why, why))
        if check_type:
            said = [line[len(check_type) + 2:] for line in logged if line.startswith(check_type + ":")]
            passed = [line for line in said if line.startswith("CHECK ") and line.endswith(" ok")]
            why = [line for line in said if not line.endswith(" ok") and line != "CHECKS DONE"]
            if "CHECKS DONE" not in said:
                why.append("its Create did not run to its end in the loaded game" if check_type in back else "its unit was not alive at the save")
            results.append((f"a loaded game starts a unit's script again at Create, with an empty self, and its threads run ({len(passed)} checks)",
                            not why, why))
    finally:
        save.unlink(missing_ok=True)
    return results


def network_step(a, dll, types, ground, case, out) -> list:
    """A game of two machines, a.instance its host: the pair NET_COB and NET_LUA is the host's.
    A network game runs every unit's COB program, so the two units' lines must be the same and
    no Lua file read. [(name, passed, [why])]."""
    host, join = core.Inst(a.instance), core.Inst(a.join)
    theirs = Types(join.gamedir, join.mod["archive"])       # takes an earlier run's types away there
    theirs.vfs.close()
    for folder, there in ((types.units, theirs.units), (types.scripts, theirs.scripts)):
        for made in folder.iterdir():
            if made.name.upper().startswith((NET_COB, NET_LUA)):
                shutil.copy(made, there / made.name)
    before = join.meta().get("dll")
    join.save_meta(dict(join.meta(), dll=str(dll)))
    trace_path = host.gamedir / NET_TRACE
    trace_path.unlink(missing_ok=True)
    results = []
    try:
        started = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "start", a.instance, a.join, "--map", a.map,
                                  "--headless", "--speed", "10"], capture_output=True, text=True, timeout=900)
        why = [] if started.returncode == 0 else (started.stderr or started.stdout).strip().splitlines()[-3:]
        results.append(("a network game starts with unit scripts switched on on both machines", not why, why))
        if why:
            return results
        commanders = [tuple(u["world"]) for u in json.loads(cli("roster", a.instance, "--json"))["units"]]
        spots = Layout(ground, commanders).place([(None, 0), (None, 0)])
        # No facing, fire state or health: a network game refuses what the other machine would not see.
        units = [{"id": unit_id, "type": unit_type, "owner": 0, "pos": [x, y]}
                 for unit_id, unit_type, (x, y) in zip(("nc", "nl"), (NET_COB, NET_LUA), spots)]
        (out / "network.json").write_text(json.dumps({
            "format": "ta-scenario/1", "description": "abtest: a COB unit and its Lua twin in a network game",
            "on_error": "abort", "units": units, "setup": {"clear_existing": False, "switches": {"noshake": True}}}, indent=1))
        cli("pipe", a.instance, "script_trace", "start", NET_TRACE)
        cli("scenario", "apply", a.instance, out / "network.json")
        first, deadline = game_tick(a.instance), time.time() + 60 + case.ticks / 10
        while game_tick(a.instance) < first + case.ticks and time.time() < deadline:
            time.sleep(1)
        cli("pipe", a.instance, "script_trace", "stop")
        shutil.copy(trace_path, out / "trace-net.txt")
        traced = trace.read(out / "trace-net.txt")
        read = [line for line in log_lines(host) + log_lines(join) if re.match(r"scripts.\S+\.lua (loaded|failed)", line)]
        results.append(("no Lua file is read in a network game", not read, read[:4]))
        if NET_COB in traced and NET_LUA in traced:
            got = trace.compare(traced[NET_COB], traced[NET_LUA], case.ticks)
            why = [] if got["same"] and got["lines"][0] else ["the units left no line" if got["same"] else
                                                             f"line {got['first'][0] + 1}: COB {trace.describe(got['first'][1])}, Lua type {trace.describe(got['first'][2])}"]
            lines = got["lines"][0]
        else:
            why, lines = ["a unit of the pair left no line in the trace"], 0
        results.append((f"there a Lua type's unit runs its COB program: {lines} lines the same as its COB twin's", not why, why))
        agree = subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), "mp", "check", a.instance], capture_output=True, text=True, timeout=300)
        results.append(("the two machines agree on every unit", agree.returncode == 0,
                        [] if agree.returncode == 0 else (agree.stdout + agree.stderr).strip().splitlines()[-3:]))
    finally:
        for name in (a.instance, a.join):
            cli("stop", name, check=False, timeout=120)
        if before:
            join.save_meta(dict(join.meta(), dll=before))
        for there in (theirs.units, theirs.scripts):
            for made in there.iterdir():
                if re.fullmatch(MADE, made.name.lower()):
                    made.unlink()
    return results


def log_lines(inst) -> list:
    path = core.log_path(inst)
    if not path.exists():
        return []
    return [line.split(LOG_TAG, 1)[1].rstrip() for line in path.read_text(encoding="latin-1", errors="replace").splitlines()
            if LOG_TAG in line]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--instance", default="unit-ab", help="the tadr-cli instance to run in (default unit-ab; made when missing)")
    ap.add_argument("--game", help="a game folder, to make the instance from")
    ap.add_argument("--mod", default="ota", help="the mod of that folder, as tadr-cli create takes it (default ota)")
    ap.add_argument("--port", action="append", default=[], metavar="FILE.lua",
                    help="a stock unit's script ported to Lua by hand, to compare with the unit's own .cob; its first "
                         "lines name the unit and what to do to it, as a check's do (-- carrier: ARMSTUMP, -- stimulus: attack)")
    ap.add_argument("--map", default="Moon Quartet", help="a map with much flat, bare land (default Moon Quartet)")
    ap.add_argument("--only", default="", help="names, or parts of names, of the cases and checks to run, comma-separated")
    ap.add_argument("--out", help="where the trace, the made scripts and the report go (default: abtest/ in the instance)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 8, help="compile jobs (default: every core)")
    ap.add_argument("--no-build", action="store_true", help="run the DLL as it was last built")
    ap.add_argument("--keep", action="store_true", help="leave the game running at the end")
    ap.add_argument("--join", metavar="NAME", help="a second instance of the same game: with it a network game is played after the first, this one joining")
    ap.add_argument("--list", action="store_true", help="name the cases and checks, and stop")
    a = ap.parse_args()
    wanted = [w for w in a.only.split(",") if w]

    def chosen(name):
        return not wanted or any(w in name for w in wanted)

    inst = core.Inst(a.instance)
    if not inst.exists and not a.game:
        die(f"no instance {a.instance} yet: give --game <a game folder>, and --mod if it is not OTA, to make it")
    mod = inst.meta()["mod"] if inst.exists else a.mod
    # one copy of the sources for each checkout that runs the test, beside the instances
    copy = Path(inst.dir).parent.parent / "abtest-src" / hashlib.sha1(str(TADR).encode()).hexdigest()[:10]
    dll = dll_of(copy, mod)
    if not a.list and not a.no_build:
        build(copy, mod, a.jobs)
    if not inst.exists:
        cli("create", a.instance, "--game", a.game, "--mod", mod, "--dll", dll)
    for name in filter(None, (a.instance, a.join)):
        if name == a.join and (not core.Inst(name).exists or core.Inst(name).meta()["mod"] != mod):
            die(f"{name} is not an instance of {mod}: make it with tadr-cli create")
        if not a.list and json.loads(cli("status", name))["running"]:
            die(f"{name} is running: quit it first (tadr-cli quit {name})")

    types = Types(inst.gamedir, inst.mod["archive"])
    # The cases, the checks and the reload steps are made from OTA's units, and laid out by their
    # weapons' ranges; in a mod the same names are other units. A --port is compared in any mod.
    own = mod == "ota"
    if not own and not a.port:
        die(f"{a.instance} is a {mod} instance: the cases and checks are made for OTA; in a mod, give --port files to compare")
    all_cases = [c for c in cases_module.cases(types.pieces) if chosen(c.name)] if own else []
    for path in map(Path, a.port):
        text = path.read_text(encoding="latin-1")
        head = dict(re.findall(r"(?m)^-- (carrier|stimulus|seconds): *(\S+)", text))
        if "carrier" not in head or not types.has(head["carrier"]):
            die(f"{path}: its first lines must name the stock unit it ports, as `-- carrier: ARMSTUMP`")
        port = cases_module.Case(path.stem, [], base=head["carrier"].upper(), stimulus=head.get("stimulus"),
                                 ticks=int(float(head.get("seconds", 20)) * 30))
        port.port = text
        all_cases.append(port)
    checks = []
    for path in sorted((HERE / "checks").glob("*.lua")):
        if not own or path.name == "lib.lua" or not chosen(path.stem):
            continue
        text = path.read_text(encoding="utf-8")
        head = dict(re.findall(r"(?m)^-- (carrier|stimulus|seconds): *(\S+)", text))
        checks.append({"name": path.stem, "text": text, "carrier": head.get("carrier", "ARMSTUMP"),
                       "stimulus": head.get("stimulus"), "ticks": int(float(head.get("seconds", 10)) * 30),
                       "expect": re.findall(r"(?m)^-- expect: *(.+?) *$", text)})
    reloads = own and chosen("reload")
    saves = own and chosen("saved")
    nets = own and bool(a.join) and chosen("network")
    if wanted and "network" in wanted and not a.join:
        die("the network step needs --join <a second instance>")
    if a.list:
        if reloads:
            print(f"steps  {'reload':18} on {steps_module.BASE}, {len(steps_module.STEPS)} steps")
        if saves:
            print(f"steps  {'saved':18} the game saved, and loaded in a game started afresh")
        if nets:
            print(f"steps  {'network':18} a game of two machines with {a.join}")
        for c in all_cases:
            print(f"case   {c.name:18} on {c.base}{', ' + c.stimulus if c.stimulus else ''}")
        for c in checks:
            print(f"check  {c['name']:18} on {c['carrier']}{', ' + c['stimulus'] if c['stimulus'] else ''}")
        return 0
    if not all_cases and not checks and not reloads and not nets:
        die("nothing to run")
    for unit in (STURDY, WEAK, TOWER):
        if not types.has(unit):
            die(f"the game has no {unit}, which the tests shoot at")

    out = Path(a.out) if a.out else inst.dir / "abtest"
    mark = out / ".abtest"                      # of a folder the user names, only one this test made is emptied
    if a.out and out.exists() and any(out.iterdir()) and not mark.is_file():
        die(f"{out} holds files that are not this test's: give --out a new or an empty folder")
    shutil.rmtree(out, ignore_errors=True)
    (out / "scripts").mkdir(parents=True)
    mark.write_text("made by src/units/test/ingame/abtest.py, which empties this folder at each run\n")

    pairs, singles = [], []
    for i, case in enumerate(all_cases):
        if hasattr(case, "port"):                   # a script ported by hand, against the unit's own .cob
            cob, lua = types.stock(f"scripts/{case.base}.cob"), case.port
        else:
            try:
                script = script_of(case, types.pieces(case.base))
                cob, lua = script.cob(), script.lua()
            except program.Refused as e:
                die(f"case {case.name}: {e}")
        on_cob, on_lua = f"ZA{i:02d}C", f"ZA{i:02d}L"
        types.make(on_cob, case.base, cob, label=f"{case.name} COB")
        types.make(on_lua, case.base, cob, lua, label=f"{case.name} Lua")
        (out / "scripts" / f"{case.name}.lua").write_text(lua)
        (out / "scripts" / f"{case.name}.cob").write_bytes(cob)
        pairs.append((case, on_cob, on_lua))
    if checks:
        (types.scripts / "zchecklib.lua").write_text((HERE / "checks" / "lib.lua").read_text(encoding="utf-8"), encoding="latin-1", newline="\n")
    for i, check in enumerate(checks):
        name = f"ZK{i:02d}"
        types.make(name, check["carrier"], types.stock(f"scripts/{check['carrier']}.cob"), check["text"], label=check["name"])
        singles.append((check, name))
    if reloads:
        pieces = types.pieces(steps_module.BASE)
        marked = program.Script(pieces)
        marked.function("Create", [], [("turn", pieces[2], "y", steps_module.COB_MARK, None)])
        types.make(steps_module.TYPE, steps_module.BASE, marked.cob(), steps_module.BROKEN_AT_START, label="reload")
    net_case = None
    if nets:                                    # the first case, under names of the step's own
        net_case = cases_module.cases(types.pieces)[0]
        script = script_of(net_case, types.pieces(net_case.base))
        types.make(NET_COB, net_case.base, script.cob(), label="network COB")
        types.make(NET_LUA, net_case.base, script.cob(), script.lua(), label="network Lua")
    ground = Ground(types.vfs, a.map)
    types.vfs.close()
    ticks = max([c.ticks for c, _, _ in pairs] + [c["ticks"] for c, _ in singles] + [60])
    print(f"abtest: {len(pairs)} cases, {len(singles)} checks{' and the reload steps' if reloads else ''}: "
          f"{len(types.made)} unit types made, {ticks} game ticks")

    def scenario(commanders):
        """Every unit's place, once the game says where the commanders stand."""
        wanted = []                                 # (unit id, type, stimulus, fire, reach)
        for i, (case, on_cob, on_lua) in enumerate(pairs):
            wanted += [(f"c{i}", on_cob, case.stimulus, case.fire, case.reach), (f"l{i}", on_lua, case.stimulus, case.fire, case.reach)]
        wanted += [(f"k{i}", name, check["stimulus"], "hold", 0) for i, (check, name) in enumerate(singles)]
        if reloads:
            wanted.append(("r0", steps_module.TYPE, None, "hold", 0))
        # A unit that walks is kept as clear of the others as a tower's target: units give way to each other.
        spots = Layout(ground, commanders).place([(stimulus, max(reach, TOWER_REACH if stimulus in ("hit", "die", "move") else 0))
                                                  for _, _, stimulus, _, reach in wanted])
        units = [entry for (unit_id, unit_type, stimulus, fire, _), (x, y) in zip(wanted, spots)
                 for entry in placed(unit_id, unit_type, x, y, stimulus, fire)]
        (out / "scenario.json").write_text(json.dumps({
            "format": "ta-scenario/1", "description": "abtest: every case's COB unit and Lua twin, and the checks' units",
            "on_error": "abort", "units": units,
            # Full stores, so that no unit waits for the energy its twin's shot took; and no planner
            # on the enemy's seat, whose own doings would draw on the game's random numbers.
            "setup": {"clear_existing": False, "switches": {"noshake": True}, "players": [
                {"slot": 0, "controller": "human", "metal": STORE, "energy": STORE, "storage": {"metal": STORE, "energy": STORE}},
                {"slot": 1, "controller": "ai", "ai": "off", "metal": STORE, "energy": STORE, "storage": {"metal": STORE, "energy": STORE}}]},
        }, indent=1))
        return out / "scenario.json"

    started = time.time()
    trace_path = inst.gamedir / TRACE_FILE
    trace_path.unlink(missing_ok=True)
    solo = bool(pairs or singles or reloads or saves)       # the first game: everything but the network step
    refused, traced, heights, stepped, logged = [], {}, {}, [], []
    if solo:
        try:
            cli("launch", a.instance, "--headless", "--res", "1024x768", "--map", a.map, "--speed", "10", "--dll", dll,
                "--player", "0:1:0:0", "--player", "1:2:1:1")
            cli("skirmish", a.instance, "--mapping", "mapped", "--los", "permanent")
            refused = [line for line in log_lines(inst) if re.match(r"scripts.Z[AK]\d\d\w?\.lua failed", line)]
            commanders = [tuple(u["world"]) for u in json.loads(cli("roster", a.instance, "--json"))["units"]]
            cli("pipe", a.instance, "script_trace", "start", TRACE_FILE)
            applied = cli("scenario", "apply", a.instance, scenario(commanders))
            print("abtest: " + applied.strip().splitlines()[0])
            first = game_tick(a.instance)
            deadline = time.time() + 60 + ticks / 10
            while game_tick(a.instance) < first + ticks:
                if time.time() > deadline:
                    die(f"the game stands at tick {game_tick(a.instance)}, short of {first + ticks}: see tadr-cli crash {a.instance}")
                time.sleep(1)
            cli("pipe", a.instance, "script_trace", "stop")
            heights = {u["type"]: u["height"] for u in json.loads(cli("roster", a.instance, "--json"))["units"]}
            shutil.copy(trace_path, out / "trace.txt")
            traced = trace.read(out / "trace.txt")
            stepped = []
            if reloads:
                mark = f" 0 0 0 0 {steps_module.COB_MARK} 0 "
                stepped = reload_steps(a, inst, types, any(text.startswith("P 2") and mark in text
                                                           for _, text in traced.get(steps_module.TYPE, [])))
                alive = game_tick(a.instance)
                time.sleep(1)
                if game_tick(a.instance) == alive:
                    stepped.append(("the game still runs after the reloads", False, [f"it stands at tick {alive}"]))
            logged = log_lines(inst)                # before the saved step's new game starts the log over
            if saves:
                stepped += saved_step(a, inst, dll, [on_lua for _, _, on_lua in pairs] + [name for _, name in singles],
                                      next((name for check, name in singles if check["name"] == "saved"), None))
        finally:
            if not a.keep:
                cli("quit", a.instance, check=False, timeout=120)
    (out / "log.txt").write_text("\n".join(logged) + "\n")
    if nets and a.keep and solo:
        stepped.append(("the network game", False, ["not played: --keep left the first game running in the instance"]))
    elif nets:
        stepped += network_step(a, dll, types, ground, net_case, out)

    failed, report = 0, []
    for case, on_cob, on_lua in pairs:
        said = [line for line in logged if line.startswith(on_lua + ":") or line.startswith(f"scripts\\{on_lua}.lua failed")]
        if on_cob not in traced or on_lua not in traced:
            verdict, why = "FAIL", ["a unit of the pair left no line in the trace"]
        else:
            got = trace.compare(traced[on_cob], traced[on_lua], case.ticks)
            why = []
            if got["same"]:
                verdict = "ok"
                why = [f"{got['lines'][0]} lines the same"]
                if case.differs:
                    verdict, why = "FAIL", [f"the same, where a difference is on record ({case.differs}): take the note off the case"]
            elif case.differs and not got["asked"]:
                i, x, y = got["first"]
                verdict, why = "ok", [f"differs as on record, from line {i + 1}: {case.differs}"]
            else:
                i, x, y = got["first"]
                verdict = "FAIL"
                why = [f"line {i + 1} of {got['lines'][0]} (COB) and {got['lines'][1]} (Lua)"
                       + (": the engine asked the two units different things" if got["asked"] else ""),
                       *[f"    both  {trace.describe(e)}" for e in got["before"]],
                       f"    COB   {trace.describe(x)}", f"    Lua   {trace.describe(y)}"]
                if heights.get(on_cob) != heights.get(on_lua) and on_cob in heights and on_lua in heights:
                    why.append(f"    the ground differs under them: {heights[on_cob]} and {heights[on_lua]}")
        if said:
            verdict = "FAIL"
            why += [f"    the Lua unit logged: {line}" for line in said[:4]]
        elif not any(line.startswith(f"scripts\\{on_lua}.lua loaded") for line in logged):
            verdict = "FAIL"                        # or both units ran the .cob, and agree for nothing
            why.append("    the log does not say the Lua file was loaded")
        failed += verdict != "ok"
        report.append(f"{verdict:4} case  {case.name:18} {why[0]}")
        report += why[1:]
    for check, name in singles:
        said = [line[len(name) + 2:] for line in logged if line.startswith(name + ":")]
        results = [line for line in said if line.startswith("CHECK ")]
        bad = [line for line in results if " FAILED" in line]
        errors = [line for line in said if not line.startswith("CHECK") and not any(re.search(e, line) for e in check["expect"])]
        missing = [e for e in check["expect"] if not any(re.search(e, line) for line in said)]
        load = [line for line in logged if line.startswith(f"scripts\\{name}.lua failed")]
        done = any(line.startswith("CHECKS DONE") for line in said)
        loaded = any(line.startswith(f"scripts\\{name}.lua loaded") for line in logged)
        ok = done and loaded and not bad and not errors and not missing and not load
        failed += not ok
        report.append(f"{'ok' if ok else 'FAIL':4} check {check['name']:18} {len(results) - len(bad)} of {len(results)} passed"
                      + ("" if done else ", and it never finished"))
        report += [f"    {line}" for line in bad + errors + load] + [f"    never logged: {e}" for e in missing]
    for name, passed, why in stepped:
        failed += not passed
        report.append(f"{'ok' if passed else 'FAIL':4} step  {name}")
        report += [f"    {line}" for line in why]
    for line in refused:
        if not re.match(rf"scripts.{steps_module.TYPE}\.lua failed", line):
            report.append(f"     at the start: {line}")
    report.append(f"abtest: {len(pairs) + len(singles) + len(stepped) - failed} passed, {failed} failed, in {time.time() - started:.0f} s; "
                  f"the trace and the scripts are in {out}")
    (out / "report.txt").write_text("\n".join(report) + "\n")
    print("\n".join(report))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
