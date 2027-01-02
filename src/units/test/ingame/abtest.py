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
     passing from COB to Lua, script:Reloaded, an error in a thread. Named `reload` for --only.

Network. With --join NAME, a second instance: a game of two machines after the first, with Lua
     scripts on both (network.py, net/*.lua). Each machine owns 18 COB and Lua pairs, three units
     that send messages and share values, and an armed unit with no .cob; both machines trace all
     of it, and the unit types come from an archive whose Lua files differ in chosen places, for
     the engine's unit check. Named `network` for --only. A second short game, `library`, differs
     in a file the scripts include. `replay` plays the first game's recording, where a replayer
     reads it.

     Two more such games: `netcases` plays every case between two machines (netcases.py), and
     `netfuncs` uses every Lua function, field and callback on one machine and checks it on the
     other (netfuncs.py, net/funcs/*.lua). With both, a name of the interface that nothing has
     shown on the other machine fails the run.

Saved. At the end the game is saved from its own menu, ended, and the save loaded in a game started
     afresh: it must reach play with every Lua file loaded again and no error logged,
     checks/saved.lua's unit must start again at Create, and checks/kept.lua's must find its table
     and its player's shared values as they were. Named `saved` for --only.

The DLL is built here from a copy of this checkout's src/, kept beside the instances, in which
the mod's config has LUA_ENABLE 1 (it is 0 for every mod for now, and a switch is
turned on in its config file only), with the debug pipe. Nothing the run makes is kept in the
repository: the unit types go into the instance's game folder, the results into --out.

Exit status: 0 when every case and check passed, 1 when one failed, 2 when the run itself broke.
"""
import argparse
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
TADR = HERE.parents[3]
DRIVE = TADR / ".agents" / "skills" / "tadr-drive" / "scripts"
sys.path.insert(0, str(DRIVE))
sys.path.insert(0, str(HERE))

from tadrdrive import archive, core      # noqa: E402
import cases as cases_module             # noqa: E402
import cobfile                           # noqa: E402
import decompile                         # noqa: E402
import netcases                          # noqa: E402
import netfuncs                          # noqa: E402
import network                           # noqa: E402
import program                           # noqa: E402
import steps as steps_module             # noqa: E402
import trace                             # noqa: E402

SWITCH = "LUA_ENABLE"
MORE_WEAPONS = "EXTRA_WEAPONS_ENABLE"       # on beside it, but with --three: a unit's weapons past the third
GAME_TICK = "*0x511DE8+0x38A47:4"        # TAdynmemStruct::GameTime
TRACE_FILE = "abtrace.txt"
SAVE = "abtest"                          # the saved game's name
MADE = r"armcom\.lua|z[aknr]\d\d+[clp-s]?(\.(fbi|cob|lua|tdf)|\d\.(gui|gaf))|zchecklib\.lua|zn(include|probe)\.lua"      # the files this test writes into a game folder
PAUSED = "*0x511DE8+0x38A51:1"           # IsGamePaused
EYE = "*0x511DE8+0x1431F:4", "*0x511DE8+0x14323:4"     # the map point at the screen's corner: x, y
INTERFACE = "*0x511DE8+0x37EFA:1"        # the Interface Type; at 1 the right button gives the order under the pointer
UNITS = "*0x511DE8+0x14357:4"            # the units, one after the other: BeginUnitsArray_p, and in each its
UNIT_SIZE, UNIT_CARRIER, UNIT_STATE, UNIT_SELECTED = 0x118, 0x86, 0x110, 0x10     # TransporterUnit_p, and UnitSelected's bit
MAPS = ("Red River", "Moon Quartet")     # land and sea; land alone (both The Core Contingency's)
NEAR_PLANT = 400                         # map pixels: a plant's unit is first seen within this of it
SHORE = 352                              # map pixels from the water where the unit that crosses a shore starts to dry land (checks/formshore.lua)
OPEN = 800                               # how far east of the unit that patrols at sea the water goes on (checks/forms.lua)
SECOND_ACT = 300                         # game ticks after the units are made: the second orders, all in one pause
LAST_ACT = 600                           # and the last ones, in another
ORDER_BUTTONS, ATTACK_LIT = "*0x511DE8+0x37EC1:1", 2     # which order buttons the selection lights (docs/engine-map/ui.md)
VIEW = (128, 32, 1024, 736)              # the map's part of a 1024x768 screen
LOG_TAG = "[Units] "
BAR, BAR_DOWN = ((83, 223, 79), (128, 128, 128)), 10     # a whole unit's health bar: its colour, also on ground out of sight, and how far under the unit's middle it is

# Where things stand: on flat ground, so a COB unit and its Lua twin are asked the same things.
ENEMY = (160, -96)          # a unit's target or attacker, from the unit
FOES = ((48, -112), (160, 16), ENEMY)   # three of them, nearest first: 122, 161 and 187 map pixels away
TOWER_REACH = 300           # the laser tower's range: it shoots at will once its own target is gone
DEEP = 24                   # a ship's water: this far under the sea's level at least (the deepest MinWaterDepth of the stock ships is 15)
PLAIN = (-420, -540, 620, 420)   # from a unit that flies in its room: the land an aircraft's altitude goes by ("sky")
ROOM = 352                  # two tests are this far apart at least: a unit, its enemy and where it is sent stay clear of the next
MARGIN = 16
CLEAR = 512                 # and every unit this far from where a commander stands, out of its laser
STORE = 1000000             # each seat's metal and energy
# The enemies. A target whose model moves (a solar collector opening) is aimed at a little differently
# from one unit to the next, so the targets are buildings that stand still.
STURDY, WEAK, TOWER = "CORFUS", "CORESTOR", "CORLLT"
STUNNER = "ARMSPID"         # its weapon paralyses
# A unit's own side's: what a builder works on, what a transport loads, what lands on a pad.
FRAME, PASSENGER, FLYER, HELPER, AIR_HELPER = "ARMRAD", "ARMPW", "ARMFIG", "ARMCV", "ARMCA"
FERRY = "ARMTHOVR"          # a hover transport that comes to load the unit ("ride")
FRIEND = (112, 0)           # where that one stands, from the unit
HELPER_AT = (0, 64)         # and a builder that guards the unit: just down the map from it, where the game sends one that helps
                            # a build (its path is sought to a point due south of the frame), and facing it
                            # [MEASURED 2026-12-22, checks/guard.lua]

# What a shot at an extension hurts: a check for each host with each weapon, made from the files of
# matrix/. (the host's stock unit, its header lines, in the air?, the pieces of its five hardpoints,
# how far from its middle a shell falls beside it)
MATRIX_HOSTS = {
    "ground": ("ARMTHOVR", "", False, ("turret1", "turret2", "link", "base2", "boom1"), 46),
    "ship": ("ARMROY", "-- sea: yes\n", False, ("turret", "base", "flare3", "barrel1", "barrel2"), 46),
    "air": ("ARMATLAS", "", True, ("link", "arm1", "arm2", "arm3", "base"), 38),
    "building": ("ARMSOLAR", "", False, ("base", "dish1", "dish2", "dish3", "dish4"), 54),
}
MATRIX_WEAPONS = {"laser": "CORE_LIGHTLASER", "shell": "ARM_MEDIUMCANNON", "beside": "CORTOAST_GUN", "missile": "CORRL_MISSILE", "paralyser": "ARM_PARALYZER"}


def bars() -> list:
    """[(name, text, its words)] of the checks of a turret's health bar: said by the table or the call, shown or hidden."""
    text = (HERE / "matrix" / "bar.lua").read_text(encoding="utf-8")
    return [(f"bar-{by}-{'on' if shown else 'off'}", text,
             {"SHOWN": "on" if shown else "off", "TABLE": str(shown if by == "table" else not shown).lower(), "CALL": str(shown).lower() if by == "call" else "nil"})
            for by in ("table", "call") for shown in (True, False)]


def matrix() -> list:
    """[(name, text, its words)] of the matrix's checks."""
    text = (HERE / "matrix" / "hull.lua").read_text(encoding="utf-8")
    made = []
    for host, (carrier, lines, air, pieces, off) in MATRIX_HOSTS.items():
        for what, weapon in MATRIX_WEAPONS.items():
            flies = air and what not in ("shell", "beside")         # a shell is not for what flies: that host is on the ground
            head = (f"-- carrier: {carrier}\n-- stimulus: foe:@FOE@\n-- set: Builder=1 WorkerTime=30000 MaxDamage=30000\n-- builds: @GUN@\n{lines}"
                    f"-- part: GUN ARMSTUMP ../../matrix/gun.lua MaxDamage=5000\n-- part: FOE ARMANAC ../../matrix/foe.lua Weapon1={weapon}\n-- seconds: 260\n")
            words = {"WHAT": what, "AIR": str(flies).lower(), "PLAIN": pieces[4], "PIECES": ", ".join(f'"{piece}"' for piece in pieces[:4]), "OFF": str(off)}
            made.append((f"matrix-{host}-{what}", head + text, words))
    return made


def die(text):
    print(f"abtest: {text}", file=sys.stderr)
    sys.exit(2)


def run_cli(*args, timeout=600):
    """One tadr-cli call, whatever it answers: its output and its exit code."""
    return subprocess.run([sys.executable, str(DRIVE / "tadr-cli.py"), *map(str, args)], capture_output=True, text=True, timeout=timeout)


def cli(*args, timeout=600, check=True):
    run = run_cli(*args, timeout=timeout)
    if check and run.returncode:
        die(f"tadr-cli {' '.join(map(str, args))}: {(run.stderr or run.stdout).strip()[-400:]}")
    return run.stdout


def roster(name) -> list:
    """The units of the running game, as `tadr-cli roster` tells them."""
    return json.loads(cli("roster", name, "--json"))["units"]


def start_game(name, map_name, dll, mapping="mapped", los="permanent"):
    """The skirmish these tests are played in, its toggles set, with the DLL."""
    cli("launch", name, "--headless", "--res", "1024x768", "--map", map_name, "--speed", "10", "--dll", dll,
        "--player", "0:1:0:0", "--player", "1:2:1:1")
    # The computer's commander walks where it likes, now and then into a test, and dies there.
    cli("skirmish", name, "--mapping", mapping, "--los", los, "--commander", "continues")


def dll_of(copy: Path, mod) -> Path:
    return copy / "src" / "DDraw" / "Public" / f"{mod}-tadr_debug_pipe" / "tdraw.dll"


def mirror(copy: Path, mod, switches=(SWITCH,)):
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
    for switch in switches:
        off, on = f"#define {switch} 0".encode(), f"#define {switch} 1".encode()
        if text.count(off) + text.count(on) != 1:
            die(f"{config} does not have one '#define {switch}' of 0 or 1: the test needs it on in its copy")
        text = text.replace(off, on)            # a mod that ships with it on has it already
    if not (target / config).is_file() or (target / config).read_bytes() != text:
        (target / config).write_bytes(text)         # its time is now: what includes it is compiled again


def build(copy: Path, mod, jobs, switches=(SWITCH,)):
    """tdraw.dll for the mod from the copy of the sources, with the debug pipe."""
    mirror(copy, mod, switches)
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
        self.guis = self._folder("guis")
        self.download = self._folder("download")
        self.anims = self._folder("anims")
        self.made = []
        for folder in (self.units, self.scripts, self.guis, self.download, self.anims):    # what an earlier run made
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

    def make(self, name, base, cob: bytes, lua: str = None, label="", settings=None, menus=None, builds=(), buttons=None):
        """settings: lines of the .fbi to change, {key: value}; the stock unit must have each.
        menus: the stock unit whose build menu it gets (its own by default).
        builds: the types on its build list, which the game reads from a file of download/.
        buttons: {a type a menu page has a button for: the type that button is to build}."""
        fbi = self.stock(f"units/{base}.fbi").decode("latin-1")
        number = 30000 + len(self.made)
        if builds:                              # an entry with no MENU is on the list and on no page
            (self.download / f"{name}.tdf").write_text("".join(
                f"[MENUENTRY{n}]\r\n\t{{\r\n\tUNITMENU={name};\r\n\tUNITNAME={built};\r\n\t}}\r\n" for n, built in enumerate(builds, 1)),
                encoding="latin-1", newline="")
        for page in range(1, 10):               # a builder's menus go by its name: guis/<name><page>.gui
            menu = self.vfs.open(f"guis/{menus or base}{page}.gui")
            if not menu:
                break
            text = menu[0]
            for old, new in (buttons or {}).items():    # a button builds the type it is named after
                text, n = re.subn(rb"(?i)(\bname\s*=\s*)" + re.escape(old.encode()) + rb"(\s*;)", lambda m: m.group(1) + new.encode() + m.group(2), text)
            (self.guis / f"{name}{page}.gui").write_bytes(text)
            pictures = self.vfs.open(f"anims/{menus or base}{page}.gaf")    # a menu page's pictures are in the file of its name
            if pictures:
                (self.anims / f"{name}{page}.gaf").write_bytes(pictures[0])
        for key, value in (("UnitName", name), ("Name", (label or name)[:30]), ("UnitNumber", str(number)),
                           *((k, str(v)) for k, v in (settings or {}).items())):
            if value.startswith("="):           # the stock unit's own value for another key
                found = re.findall(rf"(?im)^\s*{value[1:]}\s*=\s*([^;]*?)\s*;", fbi)
                if len(found) != 1:
                    die(f"units/{base}.fbi: {len(found)} lines set {value[1:]}")
                value = found[0]
            fbi, n = re.subn(rf"(?im)^(\s*{key}\s*=)[^;]*;", lambda m: m.group(1) + value + ";", fbi)
            if n == 0 and key in (settings or {}):      # a line the stock unit has not: after its name's
                fbi, n = re.subn(r"(?im)^(\s*UnitName\s*=[^;]*;)", lambda m: m.group(1) + f"\r\n\t{key}={value};", fbi)
            if n != 1:
                die(f"units/{base}.fbi: {n} lines set {key}")
        (self.units / f"{name}.fbi").write_bytes(fbi.encode("latin-1"))
        if cob is not None:                     # None: a type with a Lua script alone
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
    if stimulus == "foes":                      # no order: every weapon's target is the game's own pick, or the script's
        unit["fire"] = fire
        out += [{"id": f"t{unit_id}_{n}", "type": STURDY, "owner": 1, "pos": [x + dx, y + dy], "facing": 0}
                for n, (dx, dy) in enumerate(FOES)]
    foe = {"attack": STURDY, "weak": WEAK, "hit": TOWER, "die": TOWER, "stun": STUNNER}.get(stimulus)
    if foe:
        if foe != TOWER:
            unit["fire"] = fire
        if foe not in (TOWER, STUNNER):
            unit["orders"] = [{"cmd": "attack", "target": "t" + unit_id}]
        enemy = {"id": "t" + unit_id, "type": foe, "owner": 1, "pos": [x + ENEMY[0], y + ENEMY[1]], "facing": 0}
        if stimulus == "weak":
            enemy["health"] = 3
        if foe in (TOWER, STUNNER):             # ordered, so every one opens fire at the same tick
            enemy["orders"] = [{"cmd": "attack", "target": unit_id}]
        out.append(enemy)
    if stimulus and stimulus.startswith("foe:"):    # an enemy that holds its fire, until `-- then: shoot` tells it at what
        foe, _, helper = stimulus[4:].partition("+")        # and `+ARMCV` a unit of its own side beside it, with no order
        if helper:
            out.append({"id": "f" + unit_id, "type": helper, "owner": 0, "pos": [x + HELPER_AT[0], y + HELPER_AT[1] + 32], "facing": 0, "fire": "hold", "stance": "hold"})
        out.append({"id": "t" + unit_id, "type": foe, "owner": 1, "pos": [x + ENEMY[0], y + ENEMY[1]], "facing": 0, "fire": "hold", "stance": "hold"})
    if stimulus == "die":
        unit["health"] = 5
    if stimulus == "hurt":
        unit["health"] = 60
    if stimulus == "move":
        unit["orders"] = [{"cmd": "move", "to": [x + 160, y + 64]}]
    # A unit of its own side beside it: something half built to work on, a passenger, a hurt aircraft.
    friend = {"repair": (FRAME, {"nanoframe": 50}), "load": (PASSENGER, {}), "pad": (FLYER, {"health": 20}),
              "ride": (FERRY, {"orders": [{"cmd": "load", "target": unit_id}]}),
              "guard": (HELPER, {"facing": 180, "orders": [{"cmd": "guard", "target": unit_id}]}),      # facing up the map
              "airguard": (AIR_HELPER, {"orders": [{"cmd": "guard", "target": unit_id}]})}.get(stimulus)
    if friend:
        dx, dy = HELPER_AT if stimulus in ("guard", "airguard") else FRIEND
        out.append({"id": "f" + unit_id, "type": friend[0], "owner": 0, "pos": [x + dx, y + dy], "facing": 0,
                    "fire": "hold", "stance": "hold", **friend[1]})
        if stimulus not in ("pad", "guard", "airguard", "ride"):
            unit["orders"] = [{"cmd": stimulus, "target": "f" + unit_id}]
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
        deep = bytes(height <= sea - DEEP and a == 0xFF and b == 0xFF for height, a, b in zip(heights, feature_low, feature_high))
        self.sea_rows = [deep[y * self.w:(y + 1) * self.w] for y in range(self.h)]
        self.heights, self.level, self.bumps, self.sea = heights, level, None, sea
        self.bare = bytes(a == 0xFF and b == 0xFF for a, b in zip(feature_low, feature_high))

    def plain(self, x, y) -> bool:
        """Whether the land around the spot is all of one height, as far as an aircraft that flies from it
        looks: it cruises over the highest ground of the map's 128-pixel squares around it."""
        x0, y0, x1, y1 = (x + PLAIN[0]) // 16, (y + PLAIN[1]) // 16, (x + PLAIN[2]) // 16, (y + PLAIN[3]) // 16
        if x0 < 0 or y0 < 0 or x1 >= self.w or y1 >= self.h:
            return False
        if self.bumps is None:                  # how many cells above and left of each are not at the land's height
            self.bumps, above = [[0] * (self.w + 1)], [0] * (self.w + 1)
            for cy in range(self.h):
                row, count, line = self.heights[cy * self.w:(cy + 1) * self.w], 0, [0]
                for cx in range(self.w):
                    count += row[cx] != self.level
                    line.append(above[cx + 1] + count)
                self.bumps.append(line)
                above = line
        b = self.bumps
        return b[y1 + 1][x1 + 1] - b[y0][x1 + 1] - b[y1 + 1][x0] + b[y0][x0] == 0

    def plains(self):
        return ((x, y) for y in range(160, self.h * 16, 96) for x in range(160, self.w * 16, 96) if self.plain(x, y))

    def deep(self, x0, y0, x1, y1) -> bool:
        """Whether every cell the box touches is on the map, away from its edge, and bare water deep enough for any ship."""
        cx0, cy0, cx1, cy1 = x0 // 16, y0 // 16, x1 // 16, y1 // 16
        if cx0 < 8 or cy0 < 8 or cx1 >= self.w - 8 or cy1 >= self.h - 8:
            return False
        return all(0 not in self.sea_rows[cy][cx0:cx1 + 1] for cy in range(cy0, cy1 + 1))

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
        self.sea = self._sea()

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

    def _sea(self, east=256):
        """Spots in deep water with room to sail to where "move" sends a unit, each clear of the next."""
        for y in range(160, self.ground.h * 16, ROOM):
            for x in range(160, self.ground.w * 16, ROOM):
                if self.ground.deep(x - 96, y - 96, x + east, y + 160) and self._clear(x, y, CLEAR):
                    yield x, y

    def _shore(self):
        """A spot in deep water with a bare, gentle way to dry land straight beside it, SHORE away."""
        g, sea = self.ground, self.ground.sea
        height = lambda x, y: g.heights[y * g.w + x] if 8 <= x < g.w - 8 and 8 <= y < g.h - 8 and g.bare[y * g.w + x] else None
        for y in range(16, g.h - 16, 4):
            for x in range(16, g.w - 16, 4):
                if not g.deep(x * 16 - 64, y * 16 - 64, x * 16 + 64, y * 16 + 64) or not self._clear(x * 16, y * 16, CLEAR):
                    continue
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    lanes = [[height(x + dx * n + dy * side, y + dy * n + dx * side) for n in range(SHORE // 16 + 4)] for side in range(-3, 4)]
                    if all(None not in lane and all(-2 <= b - a <= 9 for a, b in zip(lane, lane[1:])) and min(lane[-7:]) > sea + 1 for lane in lanes):
                        return x * 16, y * 16
        return None

    def _busy(self, reach, plain=False):
        mine = self.apart(reach)
        # Every 64: a unit's way over the ground depends on where in the map's squares it starts. Two
        # hovercraft 32 apart in that set off on different headings [MEASURED 2026-12-22, water-state].
        for y in range(self.ground.h * 16 // 64 * 64 - 160, self.lowest_quiet + mine, -64):
            for x in range(160, self.ground.w * 16, 64):
                if (self.ground.flat(x - 112, y + ENEMY[1] - 64, x + ENEMY[0] + 80, y + 96) and self._clear(x, y, max(CLEAR, mine))
                        and all(abs(x - bx) >= max(mine, theirs) or abs(y - by) >= max(mine, theirs)
                                for bx, by, theirs in self.busy_spots)
                        and (not plain or self.ground.plain(x, y))):
                    return x, y
        return None

    def place(self, wanted) -> list:
        """A spot for each (stimulus, reach, sea) of the list, in its order: [(x, y)]. The units that
        stand alone are placed first and the long reaches before the short, which packs best."""
        spots = [None] * len(wanted)
        shore = self._shore() if any(stimulus == "shore" for stimulus, _, _ in wanted) else None
        open_sea = next((spot for spot in self._sea(OPEN) if not shore or math.dist(spot, shore) > 3 * ROOM), None) if ("room", True) in [(w[0], w[2]) for w in wanted] else None
        apart = lambda x, y: ((not shore or math.dist((x, y), shore) > 2 * ROOM) and
                              (not open_sea or not (-ROOM < x - open_sea[0] < OPEN + ROOM and abs(y - open_sea[1]) < ROOM)))
        for i, (stimulus, _, sea) in enumerate(wanted):
            if stimulus == "room" and sea:
                spots[i] = open_sea
                if not open_sea:
                    die("the map has no wide water for the unit that patrols at sea")
            elif stimulus == "shore":
                spots[i] = shore
                if not shore:
                    die("the map has no gentle shore for the unit that crosses one")
            elif sea:
                spots[i] = next((spot for spot in self.sea if apart(*spot)), None)
                if not spots[i]:
                    die("the map has no more deep water for the units of the sea")
            elif stimulus in (None, "hurt"):
                spots[i] = next(self.quiet, None)
                if not spots[i]:
                    die("the map has no more flat ground for the units that stand alone")
                self.lowest_quiet = max(self.lowest_quiet, spots[i][1])
        for i in sorted((i for i in range(len(wanted)) if not spots[i]), key=lambda i: (wanted[i][0] != "sky", -wanted[i][1])):
            spots[i] = self._busy(wanted[i][1], wanted[i][0] == "sky")
            if not spots[i]:
                die(f"the map has flat ground for {len(self.busy_spots)} of the "
                    f"{sum(1 for stimulus, _, sea in wanted if stimulus not in (None, 'hurt') and not sea)} units with an enemy or an order")
            self.busy_spots.append((*spots[i], self.apart(wanted[i][1])))
        return spots


def picture(path):
    """The colour at (x, y) of a picture of tadr-cli's, whose rows are all stored as they are (tadrdrive/png.py)."""
    data, at, packed, wide = Path(path).read_bytes(), 8, b"", 0
    while at < len(data):
        size, kind = int.from_bytes(data[at:at + 4], "big"), data[at + 4:at + 8]
        if kind == b"IHDR":
            wide = int.from_bytes(data[at + 8:at + 12], "big")
        if kind == b"IDAT":
            packed += data[at + 8:at + 8 + size]
        at += 12 + size
    rows = zlib.decompress(packed)
    return lambda x, y: tuple(rows[y * (3 * wide + 1) + 1 + 3 * x:][:3])


def game_tick(name) -> int:
    return int(json.loads(cli("peek", name, "--json", GAME_TICK))["peeks"][0]["value"].split()[0])


def peek(name, what):
    """(the address as the pipe takes it, the value) of one tadr-cli peek."""
    words = cli("peek", name, what).split()
    return words[1][2:], int(words[2])


def go_see(name, x, y):
    """Has the camera over a point of the map. It glides there, so across a large map it takes a while."""
    cli("eye", name, max(0, x - 500), max(0, y - 400))
    was, still = None, 0
    while still < 4:                            # it stands at the map's edge, or has come; it may not have set out yet
        time.sleep(0.15)
        now = [peek(name, where)[1] for where in EYE]
        if now == [max(0, x - 500), max(0, y - 400)]:
            break
        still = still + 1 if now == was else 0
        was = now
    time.sleep(0.15)                            # and a frame is drawn there


def nearest(units, unit_type, x, y):
    """The unit of the type nearest to a point: each player of a network game may have one."""
    return min((u for u in units if u["type"].upper() == unit_type), key=lambda u: (u["world"][0] - x) ** 2 + (u["world"][1] - y) ** 2)


def second_act(name, acts, where, paused=False) -> list:
    """Gives each unit of `acts` [(unit id, type, then)] its second order while the game is paused,
    so every one has it at the same tick; `where` is where each was made. What went wrong, if anything.
    paused: the caller has paused the game and resumes it (netcases.py: one pause for two machines)."""
    wrong = []
    if not paused:
        cli("keys", name, "pause")
    if peek(name, PAUSED)[1] != 1:
        cli("keys", name, "pause")              # it was paused, and this resumes it
        return ["the game did not pause for the second orders"]
    address, was = peek(name, INTERFACE)
    try:
        cli("pipe", name, "write_bytes", address, "01")
        here = roster(name)
        units = {t: nearest(here, t, *where[unit_id]) for unit_id, t in
                 ((unit_id, then[2] if then[0] == "box" and len(then) > 2 else t) for unit_id, t, then in acts)
                 if any(u["type"].upper() == t for u in here)}
        for unit_id, unit_type, then in acts:
            x, y = where[unit_id]
            if then[0] == "box" and len(then) > 2:      # the type the unit has become
                unit_type = then[2]
            if unit_type not in units:
                wrong.append(f"{unit_type} is not in the game for its second order")
            elif then[0] in ("build", "queue"): # the plant is selected with a click, and its menu's button for the unit clicked
                go_see(name, x, y)
                me = nearest(roster(name), unit_type, x, y)
                if not (VIEW[0] < me["screen"][0] < VIEW[2] and VIEW[1] < me["screen"][1] < VIEW[3]):
                    wrong.append(f"{unit_type} is not in view at {me['screen']}")
                    continue
                cli("keys", name, f"pclick:{me['screen'][0]},{me['screen'][1]}")
                time.sleep(0.3)
                clicked = run_cli("ui", name, "click", then[1], timeout=60)
                if clicked.returncode:
                    wrong.append(f"{unit_type}: its menu has no button {then[1]} to click: {(clicked.stderr or clicked.stdout).strip()[-160:]}")
            elif then[0] in ("unload", "move"):
                cli("order", name, "--unit", units[unit_type]["engine_index"], "--expect", unit_type, then[0], "pos",
                    x + then[1], y + then[2])
            elif then[0] == "box":              # a selection box dragged over the unit: it is taken, and so many of the units on it
                go_see(name, x, y)
                me = nearest(roster(name), unit_type, x, y)
                sx, sy = me["screen"]
                corners = (sx - 70, sy - 70, sx + 70, sy + 70)
                if not (VIEW[0] < corners[0] and VIEW[1] < corners[1] and corners[2] < VIEW[2] and corners[3] < VIEW[3]):
                    wrong.append(f"{unit_type} is not in view at {me['screen']}")
                    continue
                cli("keys", name, "ddown:%d,%d" % corners[:2], "dmove:%d,%d" % corners[2:], "dup:%d,%d" % corners[2:])
                first = peek(name, UNITS)[1]
                at = lambda u: first + UNIT_SIZE * u["engine_index"]
                aboard = [u for u in roster(name) if peek(name, f"0x{at(u) + UNIT_CARRIER:X}:4")[1] == at(me)]
                taken = lambda u: bool(peek(name, f"0x{at(u) + UNIT_STATE:X}:1")[1] & UNIT_SELECTED)
                if not taken(me):
                    wrong.append(f"{unit_type}: a box over it does not select it")
                if not aboard:
                    wrong.append(f"{unit_type} carries nothing: the box shows nothing")
                also = [u["type"] for u in aboard if taken(u)]
                if len(also) != then[1]:
                    wrong.append(f"{unit_type}: a box over it takes {len(also)} of the {len(aboard)} units on it, not {then[1]}: {also}")
            elif then[0] in ("unarmed", "armed"):   # selected with a click: is Attack lit, and does the unit take the order?
                go_see(name, x, y)
                me = nearest(roster(name), unit_type, x, y)
                state = f"0x{peek(name, UNITS)[1] + UNIT_SIZE * me['engine_index'] + UNIT_STATE:X}:1"
                if then[0] == "armed" and peek(name, state)[1] & UNIT_SELECTED and not peek(name, ORDER_BUTTONS)[1] & ATTACK_LIT:
                    wrong.append(f"{unit_type}: selected since before it had a gun, its Attack button is still grey")
                cli("keys", name, f"pclick:{me['screen'][0]},{me['screen'][1]}")
                time.sleep(0.3)
                if not peek(name, state)[1] & UNIT_SELECTED:
                    wrong.append(f"{unit_type}: a click at {me['screen']} does not select it")
                    continue
                lit = bool(peek(name, ORDER_BUTTONS)[1] & ATTACK_LIT)
                if lit != (then[0] == "armed"):
                    wrong.append(f"{unit_type}: its Attack button is {'lit' if lit else 'grey'} while it is {then[0]}")
                cli("order", name, "--unit", me["engine_index"], "--expect", unit_type, "attack", "pos", x + 200, y, check=False)
            elif then[0] == "untouched":        # the mouse takes no unit of the type, on the unit or beside it
                go_see(name, x, y)
                first = peek(name, UNITS)[1]
                seen = [u for u in roster(name) if u["type"].upper() == then[1]]
                me = nearest(roster(name), unit_type, x, y)
                taken = lambda u: bool(peek(name, f"0x{first + UNIT_SIZE * u['engine_index'] + UNIT_STATE:X}:1")[1] & UNIT_SELECTED)
                sx, sy = me["screen"]
                ways = [(f"a click on it at {u['screen']}", (f"pclick:{u['screen'][0]},{u['screen'][1]}",)) for u in seen]
                ways.append(("a box", (f"ddown:{sx - 200},{sy - 150}", f"dmove:{sx + 200},{sy + 150}", f"dup:{sx + 200},{sy + 150}")))
                ways.append(("select-all", ("ctrl+a",)))
                if len(seen) != 2:
                    wrong.append(f"{unit_type}: there are {len(seen)} {then[1]}, not two")
                for what, keys in ways:
                    cli("keys", name, *keys)
                    time.sleep(0.3)
                    wrong += [f"{unit_type}: {what} selects {then[1]}" for u in seen if taken(u)]
                    if not what.startswith("a click") and not taken(me):
                        wrong.append(f"{unit_type}: {what} does not select the unit itself, and shows nothing")
                cli("keys", name, f"pclick:{sx},{sy}")      # and nothing but this unit stays selected
            elif then[0] == "shoot":            # the enemy beside the unit is ordered to attack a type, such as what is on it
                near = lambda of, px, py: min(of, key=lambda u: (u["world"][0] - px) ** 2 + (u["world"][1] - py) ** 2, default=None)
                seen = roster(name)
                foe = near([u for u in seen if u["owner"] == 1], x + ENEMY[0], y + ENEMY[1])
                target = near([u for u in seen if u["type"].upper() == then[1]], x, y)
                if not foe or not target:
                    wrong.append(f"{unit_type}: there is no {'enemy to shoot' if not foe else then[1] + ' to shoot at'}")
                    continue
                cli("order", name, "--unit", foe["engine_index"], "--expect", foe["type"], "attack", "unit", target["engine_index"])
            elif then[0] == "mend":             # the builder beside the unit is selected with a click, and what is on the unit right-clicked
                go_see(name, x, y)
                seen = roster(name)
                near = lambda kind: min((u for u in seen if u["type"].upper() == kind and u["owner"] == 0),
                                        key=lambda u: (u["world"][0] - x) ** 2 + (u["world"][1] - y) ** 2, default=None)
                builder, target = near(then[1]), near(then[2])
                if not builder or not target:
                    wrong.append(f"{unit_type}: there is no {then[1] if not builder else then[2]} beside it")
                    continue
                cli("keys", name, "pclick:%d,%d" % tuple(builder["screen"]))
                time.sleep(0.3)
                cli("keys", name, "prclick:%d,%d" % tuple(target["screen"]))
            elif then[0] == "bar":              # is a health bar drawn under what stands on the unit?
                go_see(name, x - 200, y)        # not behind the word PAUSED in the middle of the screen
                target = nearest(roster(name), then[2], x, y)
                sx, sy = target["screen"]
                shot = Path(cli("shot", name, "--output", core.Inst(name).dir / "bar.png").strip().splitlines()[-1])
                pixels = picture(shot)
                green = sum(1 for dx in range(-16, 17) if pixels(sx + dx, sy + BAR_DOWN) in BAR)
                if then[1] == "some":           # what stands on the unit hides a part of its bar
                    if green < 10:
                        wrong.append(f"{unit_type}: no health bar is in the picture, not even under {then[2]}")
                elif not (green > 24 if then[1] == "on" else green < 5):         # some dot of the ground may have its colour
                    wrong.append(f"{unit_type}: {green} of 33 pixels of a health bar are under {then[2]}, which is to have {'one' if then[1] == 'on' else 'none'}")
            elif then[0] == "leave":            # the aircraft on the unit is sent away
                me = units[unit_type]
                flyers = [u for u in roster(name) if u["type"].upper() == FLYER]
                plane = min(flyers, key=lambda u: (u["world"][0] - me["world"][0]) ** 2 + (u["world"][1] - me["world"][1]) ** 2)
                cli("order", name, "--unit", plane["engine_index"], "--expect", FLYER, "move", "pos", x + 400, y)
            elif then[0] == "land":             # the aircraft is selected with a click, and the unit right-clicked
                go_see(name, x, y)
                seen = roster(name)
                me = nearest(seen, unit_type, x, y)
                flyers = [u for u in seen if u["type"].upper() == FLYER]
                friend = min(flyers, key=lambda u: (u["world"][0] - x - FRIEND[0]) ** 2 + (u["world"][1] - y - FRIEND[1]) ** 2)
                points = [friend["screen"], me["screen"]]
                if any(not (VIEW[0] < px < VIEW[2] and VIEW[1] < py < VIEW[3]) for px, py in points):
                    wrong.append(f"{unit_type} and its aircraft are not both in view at {points}")
                else:
                    cli("keys", name, f"pclick:{points[0][0]},{points[0][1]}", f"prclick:{points[1][0]},{points[1][1]}")
    finally:
        cli("pipe", name, "write_bytes", address, f"{was:02x}")
        cli("eye", name, "--release", check=False)
        if not paused:
            cli("keys", name, "pause")
    return wrong


def chat(name, text):
    """Types a chat line in the game, key by key."""
    cli("keys", name, "return", *("space" if c == " " else f"char:{c}" for c in text), "return", timeout=60)
    for _ in range(3):                          # under load the last key can be lost, and the line stays open over all that follows
        if "TALK.GUI" not in cli("ui", name):
            break
        cli("keys", name, "return")
        time.sleep(0.5)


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
        # The reload is typed into the game, which plays on meanwhile: what the file before it logs
        # until the new one is in is not this step's.
        begun = next((i for i, line in enumerate(new) if re.search(step["new_from"], line)), len(new)) if step.get("new_from") else 0
        why += [f"logged: {line}" for line in new[begun:] for f in step.get("forbid", ()) if re.search(f, line)]
        if step.get("beats_after_error") and not why:   # the old threads, still running after the failed reload
            failed_at = next(i for i, line in enumerate(new) if re.search(step["expect"][0], line))
            deadline = time.time() + 5
            while not any(re.search(step["beats_after_error"], line) for line in new[failed_at + 1:]) and time.time() < deadline:
                time.sleep(0.3)
                new = log_lines(inst)[before:]
            if not any(re.search(step["beats_after_error"], line) for line in new[failed_at + 1:]):
                why.append("the unit's threads stopped at the failed reload")
        results.append((step["name"], not why, why))
    return results


def saved_step(a, inst, dll, lua_types, loaded, checks) -> list:
    """Saves the running game from its menu, ends it, loads the save in a game started afresh.
    lua_types: the types whose Lua file must load again; loaded: [(check, type)], the check files
    that make their checks a second time in the loaded game (their header's `-- loaded: N`).
    checks: every [(check, type)] of the game.
    [(name, passed, [why])]."""
    name, results = a.instance, []
    save = inst.gamedir / "SAVEGAME" / (SAVE + ".SAV")
    form_of = {part[0]: check_type for check, check_type in checks for part in check["parts"] if part[2] == "none"}
    there = lambda: {form_of.get(t, t) for t in (u["type"].upper() for u in roster(name))}      # a unit in another form is its script's
    alive = there()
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
        wanted = [rf"{check_type}: CHECKS DONE" for _, check_type in loaded if check_type in alive]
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
        back = there()
        why = [f"{t} is not in the loaded game" for t in sorted(alive - back) if t.startswith("Z")]
        results.append(("every unit of the tests is in the loaded game", not why, why))
        mine = [t for t in lua_types if t in back]
        why = [f"the log does not say scripts\\{t}.lua was loaded" for t in mine if not any(line.startswith(f"scripts\\{t}.lua loaded") for line in logged)]
        why += [line for line in logged if any(line.startswith(f"scripts\\{t}.lua failed") for t in mine)]
        results.append((f"the Lua file of each of the {len(mine)} Lua types alive is loaded again", bool(mine) and not why, why))
        for check, check_type in loaded:
            said = [line[len(check_type) + 2:] for line in logged if line.startswith(check_type + ":")]
            passed = [line for line in said if line.startswith("CHECK ") and line.endswith(" ok")]
            why = [line for line in said if not line.endswith(" ok") and line != "CHECKS DONE"]
            if "CHECKS DONE" not in said:
                why.append("its Create did not run to its end in the loaded game" if check_type in back else "its unit was not alive at the save")
            elif len(passed) != check["loaded"]:
                why.append(f"{len(passed)} checks passed in the loaded game, where {check['loaded']} are made")
            results.append((f"in the loaded game, checks/{check['name']}.lua: {check['title']} ({len(passed)} checks)", not why, why))
    finally:
        save.unlink(missing_ok=True)
    return results


# The sight game's two scripts: a unit whose forms see 200 and 500 map pixels far, and a commander.
SIGHT_TYPE, SIGHT_FORM, COMMANDER = "ZR02", "ZR03", "ARMCOM"
SIGHT_LUA = f'''local script = Game.UnitScript{{}}
script.forms = {{ near = {{ unit = "{SIGHT_TYPE}", seconds = 0 }}, far = {{ unit = "{SIGHT_FORM}", seconds = 0 }} }}
function script:Create()
	self:Sleep(5)
	Game.Log("SIGHT first")
	self:Sleep(20)
	self:Become("far")
	self:Sleep(5)
	Game.Log("SIGHT far")
	self:Sleep(20)
	for _ = 1, 5 do
		self:Become("near")
		self:Sleep(1)
		self:Become("far")
		self:Sleep(1)
	end
	self:Become("near")
	self:Sleep(5)
	Game.Log("SIGHT last")
end
return script
'''
COMMANDER_LUA = f'''local script = Game.UnitScript{{}}
script.forms = {{ other = {{ unit = "{SIGHT_TYPE}" }} }}
function script:Create()
	self:Sleep(2)
	local made, why = self:Become("other")
	Game.Log("COMMANDER form " .. tostring(made) .. " " .. tostring(why))
	made, why = self:Become("{SIGHT_TYPE}")
	Game.Log("COMMANDER unit " .. tostring(made) .. " " .. tostring(why))
end
return script
'''


def sight_step(a, inst, dll, ground) -> list:
    """A short game of its own, for what needs true line of sight and a real commander.
    [(name, passed, [why])]."""
    name, results = a.instance, []
    lua = inst.gamedir / "scripts" / f"{COMMANDER}.lua"
    lua.write_text(COMMANDER_LUA, encoding="latin-1", newline="\n")
    said = lambda what: [line for line in log_lines(inst) if what in line]

    def grid():
        """The player's sight, a byte for each 32 map pixels: 20 of them each way round the unit (PlayerStruct +0x7C)."""
        first, wide = peek(name, "*0x511DE8+0x1BDF:4")[1], ground.w // 2
        left, top = max(0, x // 32 - 20), max(0, y // 32 - 20)
        rows = cli("peek", name, *(f"0x{first + wide * row + left:X}:x40" for row in range(top, top + 40))).splitlines()
        return [re.sub(r"^\S+\s+\S+\s+", "", row) for row in rows]

    def when(what):
        deadline = time.time() + 90
        while not said("SIGHT " + what) and time.time() < deadline:
            time.sleep(0.1)
        return grid()

    try:
        start_game(name, a.map, dll, "unmapped", "true")
        stand = [tuple(u["world"]) for u in roster(name)]
        x, y = Layout(ground, stand).place([(None, 600, False)])[0]
        scenario = inst.dir / "abtest" / "sight.json"
        scenario.write_text(json.dumps({"format": "ta-scenario/1", "description": "abtest: sight", "on_error": "abort",
                                        "units": placed("s0", SIGHT_TYPE, x, y, None), "setup": {"clear_existing": False}}))
        cli("scenario", "apply", name, scenario)
        first, far, last = when("first"), when("far"), when("last")
        lit = lambda rows: sum(word != "00" for row in rows for word in re.findall("..", re.sub(r"\W", "", row)))
        why = [] if said("SIGHT last") else ["the unit's script did not run to its end"]
        why += [] if lit(first) and lit(far) > lit(first) + 30 else [f"the other form does not see further: {lit(first)} and {lit(far)} squares"]
        why += [] if first == last else [f"{sum(p != q for p, q in zip(first, last))} rows of the sight are not as before: {lit(first)} squares lit, then {lit(last)}"]
        results.append(("a unit that changed its form ten times lights no more of the map than before", not why, why))
        why = [f"never logged: {want}" for want in ("script.forms: other cannot be " + SIGHT_TYPE + ": the game knows a commander by its type", "COMMANDER form false", "COMMANDER unit false the unit is its player's commander")
               if not said(want)]
        why += [] if any(u["type"].upper() == COMMANDER for u in roster(name)) else ["the commander is gone"]
        results.append(("a commander changes to no form and to no other unit", not why, why))
    finally:
        cli("quit", name, check=False, timeout=120)
        lua.unlink(missing_ok=True)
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
    ap.add_argument("--cob-twins", action="store_true",
                    help="both units of every pair run the .cob: what differs then, the game does differently for two units "
                         "of one type, and no script can be held to it")
    ap.add_argument("--stock", action="append", default=[], metavar="UNIT",
                    help="a unit of the game's, standing alone: its own .cob compared with that script read back and written "
                         "in Lua (decompile.py); in any mod; may be given more than once")
    ap.add_argument("--stock-ticks", type=int, default=300, help="how many game ticks a --stock unit is compared for (default 300)")
    ap.add_argument("--port", action="append", default=[], metavar="FILE.lua",
                    help="a stock unit's script ported to Lua by hand, to compare with the unit's own .cob; its first "
                         "lines name the unit and what to do to it, as a check's do (-- carrier: ARMSTUMP, -- stimulus: attack)")
    ap.add_argument("--map", help=f"a map with much flat, bare land, and deep water for the cases of the sea "
                                  f"(default: the first of {', '.join(MAPS)} the game has)")
    ap.add_argument("--only", default="", help="names, or parts of names, of the cases and checks to run, comma-separated")
    ap.add_argument("--out", help="where the trace, the made scripts and the report go (default: abtest/ in the instance)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 8, help="compile jobs (default: every core)")
    ap.add_argument("--no-build", action="store_true", help="run the DLL as it was last built")
    ap.add_argument("--keep", action="store_true", help="leave the game running at the end")
    ap.add_argument("--three", action="store_true", help=f"build with {SWITCH} alone, {MORE_WEAPONS} off: the tests of a unit's weapons past the third are left out")
    ap.add_argument("--join", metavar="NAME", help="a second instance of the same game: with it a network game is played after the first, this one joining")
    ap.add_argument("--replayer", metavar="FOLDER", help="the folder of TA Forever's replayer.exe, which plays the network game's recording "
                                                         "(default: ~/.local/opt/ta-forever/natives/bin; without one the recording is not played)")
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
    # and one for each set of switches, so that a run with --three after one without compiles little
    copy = Path(inst.dir).parent.parent / ("abtest-src-three" if a.three else "abtest-src") / hashlib.sha1(str(TADR).encode()).hexdigest()[:10]
    dll = dll_of(copy, mod)
    if not a.list and not a.no_build:
        build(copy, mod, a.jobs, (SWITCH,) if a.three else (SWITCH, MORE_WEAPONS))
    if not inst.exists:
        cli("create", a.instance, "--game", a.game, "--mod", mod, "--dll", dll)
    for name in filter(None, (a.instance, a.join)):
        if name == a.join and (not core.Inst(name).exists or core.Inst(name).meta()["mod"] != mod):
            die(f"{name} is not an instance of {mod}: make it with tadr-cli create")
        if not a.list and json.loads(cli("status", name))["running"]:
            die(f"{name} is running: quit it first (tadr-cli quit {name})")

    types = Types(inst.gamedir, inst.mod["archive"])
    # tadr-cli keeps the unit types a game had when `tadr-cli units` last asked, and checks a
    # scenario's names against that: this run's types are new ones.
    (inst.dir / "catalogue.json").unlink(missing_ok=True)
    if not a.map:
        a.map = next((m for m in MAPS if types.vfs.open(f"maps/{m}.tnt")), MAPS[-1])
    # The cases, the checks and the reload steps are made from OTA's units, and laid out by their
    # weapons' ranges; in a mod the same names are other units. A --port is compared in any mod.
    own = mod == "ota"
    if not own and not a.port and not a.stock:
        die(f"{a.instance} is a {mod} instance: the cases and checks are made for OTA; in a mod, give --stock units or --port files to compare")
    all_cases = [c for c in cases_module.cases(types.pieces) + cases_module.stock(types.has) + cases_module.bays(types.has) if chosen(c.name)] if own else []
    if a.three and any(c.more_weapons for c in all_cases):
        print("abtest: left out, with more than three weapons: " + ", ".join(c.name for c in all_cases if c.more_weapons))
        all_cases = [c for c in all_cases if not c.more_weapons]
    for unit in a.stock:                        # a stock unit of the mod's, standing: its own .cob and that script in Lua
        if not types.has(unit):
            die(f"--stock {unit}: the game has no such unit")
        all_cases.append(cases_module.Case(f"stock-{unit.lower()}", [], base=unit.upper(), ticks=a.stock_ticks, stock=True))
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
    sources = [(path.stem, path.read_text(encoding="utf-8"), {}) for path in sorted((HERE / "checks").glob("*.lua")) if path.name != "lib.lua"]
    for stem, text, words in sources + bars() + (matrix() if wanted else []):        # the matrix is a game of its own: too many types with the rest
        if not own or not chosen(stem):
            continue
        # Other types a check needs, such as what its unit builds on itself: `-- part: GUN ARMSTUMP gun.lua`
        # makes one from that stock unit with checks/parts/gun.lua (`-` for the stock .cob alone, `none` for
        # no script file at all, `cob:NAME` for that script of cases.parts and no Lua), and
        # @GUN@ stands for its name in the check's text and in the parts'; @SELF@ for the check's own.
        parts = [(word, base, file, dict(pair.split("=", 1) for pair in more.split()))
                 for word, base, file, more in re.findall(r"(?m)^-- part: *(\w+) +(\w+) +(\S+)((?: +\w+=\S+)*) *$", text)]
        if len(parts) > 4:
            die(f"checks/{stem}.lua: four parts at most")
        names = {word: f"ZK{len(checks):02d}{'PQRS'[n]}" for n, (word, _, _, _) in enumerate(parts)}
        names.update({"WHAT": "laser", "OFF": "0", **words}, SELF=f"ZK{len(checks):02d}")
        named = lambda t: re.sub(r"@(\w+)@", lambda m: names.get(m.group(1), m.group(0)), t)
        text = named(text)
        head = dict(re.findall(r"(?m)^-- (carrier|stimulus|seconds|cob|inert|loaded|fire|reach|weapons|sea|menus): *(\S+)", text))
        lists = {key: words.split() for key, words in re.findall(r"(?m)^-- (set|builds|buttons): *(.+?) *$", text)}
        if int(head.get("weapons", 1)) > 3 and a.three:
            print(f"abtest: check {stem} left out: its unit has {head['weapons']} weapons, and this build stops at three")
            continue
        title = re.search(r"(?m)^-- loaded: *\d+ +(.+)$", text)
        then = re.search(r"(?m)^-- then: *(\w+)((?: +-?\w+)*) *$", text)     # numbers, or the type whose button is clicked
        last = re.search(r"(?m)^-- last: *(\w+)((?: +\w+)*) *$", text)
        checks.append({"name": stem, "type": names["SELF"], "text": text, "carrier": head.get("carrier", "ARMSTUMP"),
                       "alone": head.get("cob") == "none", "inert": head.get("inert") == "yes",
                       "loaded": int(head.get("loaded", 0)), "title": title.group(1) if title else "",
                       "then": then and (then.group(1), *(int(word) if word.lstrip("-").isdigit() else word for word in then.group(2).split())),
                       "last": (last.group(1), *last.group(2).split()) if last else None,
                       "fire": head.get("fire", "hold"), "reach": int(head.get("reach", 0)),
                       "settings": {**{f"Weapon{n}": "=Weapon1" for n in range(2, int(head.get("weapons", 1)) + 1)},
                                    **dict(word.split("=", 1) for word in lists.get("set", ()))},
                       "sea": head.get("sea") == "yes", "menus": head.get("menus"), "builds": lists.get("builds", ()),
                       "buttons": dict(word.split("=", 1) for word in lists.get("buttons", ())),
                       "parts": [(names[word], base, None if file == "-" else file if file == "none" or file.startswith("cob:") else named((HERE / "checks" / "parts" / file).read_text(encoding="utf-8")),
                                  {key: named(value) for key, value in more.items()})
                                 for word, base, file, more in parts],
                       "stimulus": head.get("stimulus"), "ticks": int(float(head.get("seconds", 10)) * 30),
                       "expect": re.findall(r"(?m)^-- expect: *(.+?) *$", text)})
    reloads = own and chosen("reload")
    saves = own and chosen("saved")
    sight = own and chosen("sight")
    nets = own and bool(a.join) and any(map(chosen, ("network", "library", "replay")))      # the last two go by the network game's files
    far = own and bool(a.join) and chosen("netcases")
    funcs = own and bool(a.join) and chosen("netfuncs")
    if wanted and any(step in wanted for step in ("network", "library", "replay", "netcases", "netfuncs")) and not a.join:
        die("the network step needs --join <a second instance>")
    if a.list:
        if reloads:
            print(f"steps  {'reload':18} on {steps_module.BASE}, {len(steps_module.STEPS)} steps")
        if saves:
            print(f"steps  {'saved':18} the game saved, and loaded in a game started afresh")
        if sight:
            print(f"steps  {'sight':18} a short game with true line of sight and a commander that has a script")
        if nets:
            print(f"steps  {'network':18} a game of two machines with {a.join}")
        if far:
            print(f"steps  {'netcases':18} the cases in a game of two machines, each pair compared on the other one")
        if funcs:
            print(f"steps  {'netfuncs':18} every Lua function, field and callback, used on one machine and seen on the other")
        for c in all_cases:
            print(f"case   {c.name:18} on {c.base}{', ' + c.stimulus if c.stimulus else ''}")
        for c in checks:
            print(f"check  {c['name']:18} on {c['carrier']}{', ' + c['stimulus'] if c['stimulus'] else ''}")
        return 0
    if not all_cases and not checks and not reloads and not sight and not nets and not far and not funcs:
        die("nothing to run")
    for unit in (STURDY, WEAK, TOWER, FRAME, PASSENGER, FLYER):
        if not types.has(unit):
            die(f"the game has no {unit}, which the tests put beside their units")

    out = Path(a.out) if a.out else inst.dir / "abtest"
    mark = out / ".abtest"                      # of a folder the user names, only one this test made is emptied
    if a.out and out.exists() and any(out.iterdir()) and not mark.is_file():
        die(f"{out} holds files that are not this test's: give --out a new or an empty folder")
    shutil.rmtree(out, ignore_errors=True)
    (out / "scripts").mkdir(parents=True)
    mark.write_text("made by src/units/test/ingame/abtest.py, which empties this folder at each run\n")

    def ported(case):
        """A case's .cob and the same script in Lua."""
        if hasattr(case, "port"):                   # a script ported by hand, against the unit's own .cob
            return types.stock(f"scripts/{case.base}.cob"), case.port
        if case.stock:                              # the unit's own .cob, and that script read back and written in Lua
            cob = types.stock(f"scripts/{case.base}.cob")
            try:
                return cob, decompile.read(cob).lua() + case.lua_more
            except program.Refused as e:
                die(f"case {case.name}: scripts/{case.base}.cob is not read back: {e}")
        try:
            script = script_of(case, types.pieces(case.base))
            return script.cob(), script.lua() + case.lua_more
        except program.Refused as e:
            die(f"case {case.name}: {e}")

    pairs, singles = [], []
    for i, case in enumerate(all_cases):
        cob, lua = ported(case)
        on_cob, on_lua = f"ZA{i:02d}C", f"ZA{i:02d}L"
        types.make(on_cob, case.base, cob, label=f"{case.name} COB", settings=case.settings)
        types.make(on_lua, case.base, cob, None if a.cob_twins else lua, label=f"{case.name} Lua", settings=case.settings)
        (out / "scripts" / f"{case.name}.lua").write_text(lua)
        (out / "scripts" / f"{case.name}.cob").write_bytes(cob)
        pairs.append((case, on_cob, on_lua))
    if checks:
        (types.scripts / "zchecklib.lua").write_text((HERE / "checks" / "lib.lua").read_text(encoding="utf-8"), encoding="latin-1", newline="\n")
    for i, check in enumerate(checks):
        name = f"ZK{i:02d}"
        if check["type"] != name:
            die(f"checks/{check['name']}.lua was read as {check['type']} and is made as {name}")
        types.make(name, check["carrier"], None if check["alone"] else types.stock(f"scripts/{check['carrier']}.cob"), check["text"],
                   label=check["name"], settings=check["settings"], menus=check["menus"], builds=check["builds"], buttons=check["buttons"])
        for part, base, lua, more in check["parts"]:
            cob = types.stock(f"scripts/{base}.cob")
            if lua == "none":                   # a form of the check's unit (script.forms)
                cob = lua = None
            if lua and lua.startswith("cob:"):
                functions = cases_module.parts(lua[4:], types.pieces(base))
                cob, lua = script_of(cases_module.Case(lua, functions, statics=("jam",)), types.pieces(base)).cob(), None
            types.make(part, base, cob, lua, label=f"{check['name']} {part[-1]}", settings=more,
                       builds=check["builds"])         # a part builds what the check's own unit builds
        singles.append((check, name))
    if reloads:
        pieces = types.pieces(steps_module.BASE)
        marked = program.Script(pieces)
        marked.function("Create", [], [("turn", pieces[2], "y", steps_module.COB_MARK, None)])
        types.make(steps_module.TYPE, steps_module.BASE, marked.cob(), steps_module.BROKEN_AT_START, label="reload")
        types.make(steps_module.FORM, steps_module.BASE, None, label="reload form")
    if sight:
        types.make(SIGHT_TYPE, "ARMSTUMP", types.stock("scripts/ARMSTUMP.cob"), SIGHT_LUA, label="sight", settings={"SightDistance": "200"})
        types.make(SIGHT_FORM, "ARMSTUMP", None, label="sight form", settings={"SightDistance": "500"})
    net_pairs = []
    if nets:                                    # its own types, which it packs into an archive for both machines
        every = {c.name: c for c in cases_module.cases(types.pieces) + cases_module.stock(types.has) + cases_module.bays(types.has)}
        net_pairs = network.make(sys.modules[__name__], types, every, ported, out)
    far_pairs = []
    if far:
        every = [c for c in cases_module.cases(types.pieces) + cases_module.stock(types.has) + cases_module.bays(types.has) if not (a.three and c.more_weapons)]
        some = [c for c in every if any(w in c.name for w in wanted if w != "netcases")]
        far_pairs = netcases.make(sys.modules[__name__], types, some or every, ported, out, a.cob_twins)
    far_lua = {case.name: ported(case)[1] for case, *_ in far_pairs}        # now: the archives are closed below
    made_probes = netfuncs.make(sys.modules[__name__], types, out, [w for w in wanted if w != "netfuncs"]) if funcs else []
    ground = Ground(types.vfs, a.map)
    types.vfs.close()
    wet = any(1 in row for row in ground.sea_rows)
    dry = [case.name for case, _, _ in pairs if case.sea and not wet] + [check["name"] for check, _ in singles if check["sea"] and not wet]
    if dry:                                     # before the units are placed: the map has no water for them
        print(f"abtest: {a.map} has no deep water: left out, {', '.join(dry)}")
        pairs = [pair for pair in pairs if not pair[0].sea]
        singles = [single for single in singles if not single[0]["sea"]]
    hilly = [check["name"] for check, _ in singles if check["stimulus"] == "sky"]
    if hilly and not next(ground.plains(), None):
        print(f"abtest: {a.map} has no wide level land: left out, {', '.join(hilly)}")
        singles = [single for single in singles if single[0]["stimulus"] != "sky"]
    ticks = max([c.ticks for c, _, _ in pairs] + [c["ticks"] for c, _ in singles] + [60])
    print(f"abtest: {len(pairs)} cases, {len(singles)} checks{' and the reload steps' if reloads else ''}: "
          f"{len(types.made)} unit types made, {ticks} game ticks")

    where, acts, last_acts = {}, [], []             # each unit's spot; (unit id, type, then) for the second orders, and the last

    def scenario(commanders):
        """Every unit's place, once the game says where the commanders stand."""
        wanted = []                                 # (unit id, type, stimulus, fire, reach, sea)
        for i, (case, on_cob, on_lua) in enumerate(pairs):
            wanted += [(f"c{i}", on_cob, case.stimulus, case.fire, case.reach, case.sea),
                       (f"l{i}", on_lua, case.stimulus, case.fire, case.reach, case.sea)]
            if case.then:
                acts.extend([(f"c{i}", on_cob, case.then), (f"l{i}", on_lua, case.then)])
        wanted += [(f"k{i}", name, check["stimulus"], check["fire"], check["reach"], check["sea"]) for i, (check, name) in enumerate(singles)]
        acts.extend((f"k{i}", name, check["then"]) for i, (check, name) in enumerate(singles) if check["then"])
        last_acts.extend((f"k{i}", name, check["last"]) for i, (check, name) in enumerate(singles) if check["last"])
        if reloads:
            wanted.append(("r0", steps_module.TYPE, None, "hold", 0, False))
        # A unit that walks is kept as clear of the others as a tower's target: units give way to each other.
        spots = Layout(ground, commanders).place([(stimulus, max(reach, TOWER_REACH if stimulus in ("hit", "die", "stun", "move", "room", "sky") or (stimulus or "").startswith("foe:") else 0), sea)
                                                  for _, _, stimulus, _, reach, sea in wanted])
        units = [entry for (unit_id, unit_type, stimulus, fire, _, _), (x, y) in zip(wanted, spots)
                 for entry in placed(unit_id, unit_type, x, y, stimulus, fire)]
        where.update({unit_id: spot for (unit_id, *_), spot in zip(wanted, spots)})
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
    refused, traced, heights, stepped, logged, act_wrong, before_acts, plants, made = [], {}, {}, [], [], [], set(), [], {}

    def built():
        """Counts what the plants were told to build: each unit of such a type the game has since the click, for the
        plant nearest to it when it is first seen (an aircraft flies off, and may be shot down)."""
        for u in roster(a.instance):
            key = (u["engine_index"], u["type"].upper())
            far = lambda p: (where[p[0]][0] - u["world"][0]) ** 2 + (where[p[0]][1] - u["world"][1]) ** 2
            makers = [p for p in plants if p[2] == key[1] and far(p) < NEAR_PLANT ** 2]    # not what a check's own unit builds elsewhere
            if makers and key not in before_acts and key not in made:
                made[key] = min(makers, key=far)[0]

    if solo:
        try:
            start_game(a.instance, a.map, dll)
            refused = [line for line in log_lines(inst) if re.match(r"scripts.Z[AK]\d\d\w?\.lua failed", line)]
            (out / "roster-start.json").write_text(cli("roster", a.instance, "--json"))
            commanders = [tuple(u["world"]) for u in json.loads((out / "roster-start.json").read_text())["units"]]
            cli("pipe", a.instance, "script_trace", "start", TRACE_FILE)
            applied = cli("scenario", "apply", a.instance, scenario(commanders))
            print("abtest: " + applied.strip().splitlines()[0])
            first = game_tick(a.instance)
            deadline = time.time() + 60 + ticks / 10
            acted = not acts
            while game_tick(a.instance) < first + ticks:
                if time.time() > deadline:
                    die(f"the game stands at tick {game_tick(a.instance)}, short of {first + ticks}: see tadr-cli crash {a.instance}")
                if not acted and game_tick(a.instance) >= first + SECOND_ACT:
                    acted, deadline = True, deadline + 60
                    plants = [(unit_id, unit_type, then[1]) for unit_id, unit_type, then in acts if then[0] == "build"]
                    if plants:
                        before_acts = {(u["engine_index"], u["type"].upper()) for u in roster(a.instance)}
                    act_wrong = second_act(a.instance, acts, where)
                    continue
                if acted and last_acts and game_tick(a.instance) >= first + LAST_ACT:
                    act_wrong += second_act(a.instance, last_acts, where)
                    last_acts.clear()
                    continue
                if acted and plants:
                    built()
                time.sleep(0.2 if not acted or last_acts or plants else 1)
            cli("pipe", a.instance, "script_trace", "stop")
            (out / "roster-end.json").write_text(cli("roster", a.instance, "--json"))     # where everything stood, for a look afterwards
            heights = {u["type"]: u["height"] for u in json.loads((out / "roster-end.json").read_text())["units"]}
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
            if plants:
                built()
                got = {unit_id: list(made.values()).count(unit_id) for unit_id, _, _ in plants}
                none = [f"{unit_type} built {got[unit_id]} {what}" for unit_id, unit_type, what in plants if got[unit_id] != 1]
                stepped.append((f"each of the {len(plants)} plants built the unit its menu was clicked for", not none, none))
            logged = log_lines(inst)                # before the saved step's new game starts the log over
            if saves:
                stepped += saved_step(a, inst, dll, [on_lua for _, _, on_lua in pairs] + [name for _, name in singles],
                                      [(check, name) for check, name in singles if check["loaded"]], singles)
        finally:
            if not a.keep:
                cli("quit", a.instance, check=False, timeout=120)
    (out / "log.txt").write_text("\n".join(logged) + "\n")
    if sight and not (a.keep and solo):
        stepped += sight_step(a, inst, dll, ground)
    if nets and a.keep and solo:
        stepped.append(("the network game", False, ["not played: --keep left the first game running in the instance"]))
    elif nets:
        try:
            live = {}
            stepped += network.step(sys.modules[__name__], a, dll, types, ground, net_pairs, out, live)
            if chosen("library"):
                stepped += network.library(sys.modules[__name__], a, dll, out, live)
            if not chosen("replay"):
                pass
            elif network.replayer_of(a):
                stepped += network.replay(sys.modules[__name__], a, dll, net_pairs, out, live)
            elif wanted and "replay" in wanted:
                die("the replay step needs TA Forever's replayer.exe: name its folder with --replayer")
            else:
                print("abtest: the recording is not played: no replayer.exe of TA Forever's here (--replayer FOLDER)")
        finally:
            network.clean(sys.modules[__name__], a)
    if far and not (a.keep and solo):
        try:
            stepped += netcases.step(sys.modules[__name__], a, dll, types, ground, far_pairs, out)
        finally:
            network.clean(sys.modules[__name__], a)
    if funcs and not (a.keep and solo):
        try:
            stepped += netfuncs.step(sys.modules[__name__], a, dll, types, ground, made_probes, out)
        finally:
            network.clean(sys.modules[__name__], a)
        if far and not wanted or set(wanted) == {"netcases", "netfuncs"}:       # all of both: nothing of the interface may be left out
            stepped.append(netfuncs.gate(out, far_pairs, far_lua))

    failed, report = 0, []
    for case, on_cob, on_lua in pairs:
        said = [line for line in logged if line.startswith(on_lua + ":") or line.startswith(f"scripts\\{on_lua}.lua failed")]
        if on_cob not in traced or on_lua not in traced:
            verdict, why = "FAIL", ["a unit of the pair left no line in the trace"]
        else:
            got = trace.compare(traced[on_cob], traced[on_lua], case.ticks, case.by_start, case.loose, scanned=case.fire == "at_will",
                                without=case.without, any_order=case.any_order)
            never = [n for n in case.expect if any(n not in trace.asked(trace.relative(traced[t], case.ticks)) for t in (on_cob, on_lua))]
            why = []
            if never:               # the two agree about nothing
                verdict, why = "FAIL", [f"the engine never started or asked {', '.join(never)}: the case shows nothing"]
            elif got["same"]:
                verdict = "ok"
                why = [f"{got['lines'][0]} lines the same" + (f", each within {trace.LOOSE} ticks (the pieces are not compared)" if case.loose else
                                                             f", each within {trace.SCAN} ticks (the engine's weapon scan)" if case.fire == "at_will" else "")]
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
        elif not a.cob_twins and not any(line.startswith(f"scripts\\{on_lua}.lua loaded") for line in logged):
            verdict = "FAIL"                        # or both units ran the .cob, and agree for nothing
            why.append("    the log does not say the Lua file was loaded")
        failed += verdict != "ok"
        report.append(f"{verdict:4} case  {case.name:18} {why[0]}")
        report += why[1:]
    for check, name in singles:
        said = [line.split(": ", 1)[1] for line in logged if re.match(rf"{name}[P-S]?: ", line)]     # its parts' lines with its own
        results = [line for line in said if line.startswith("CHECK ")]
        bad = [line for line in results if " FAILED" in line]
        errors = [line for line in said if not line.startswith("CHECK") and not any(re.search(e, line) for e in check["expect"])]
        missing = [e for e in check["expect"] if not any(re.search(e, line) for line in said)]
        load = [line for line in logged if line.startswith(f"scripts\\{name}.lua failed")]
        done = any(line.startswith("CHECKS DONE") for line in said)
        loaded = any(line.startswith(f"scripts\\{name}.lua loaded") for line in logged)
        ok = done and loaded and not bad and not errors and not missing and not load
        if check["inert"]:      # a file that does not load, on a type with no .cob: its unit takes fire and dies, and the game goes on
            ok = bool(load) and not results
            report.append(f"{'ok' if ok else 'FAIL':4} check {check['name']:18} "
                          + ("its Lua file failed to load, as it must" if ok else "its Lua file did not fail to load"))
            failed += not ok
            continue
        failed += not ok
        report.append(f"{'ok' if ok else 'FAIL':4} check {check['name']:18} {len(results) - len(bad)} of {len(results)} passed"
                      + ("" if done else ", and it never finished"))
        report += [f"    {line}" for line in bad + errors + load] + [f"    never logged: {e}" for e in missing]
    if act_wrong:
        stepped.insert(0, ("the second orders are given in one pause", False, act_wrong))
    skipped = sum(passed is None for _, passed, _ in stepped)
    for name, passed, why in stepped:
        failed += passed is False
        report.append(f"{'skip' if passed is None else 'ok' if passed else 'FAIL':4} step  {name}")
        report += [f"    {line}" for line in why]
    for line in refused:
        if not re.match(rf"scripts.{steps_module.TYPE}\.lua failed", line):
            report.append(f"     at the start: {line}")
    report.append(f"abtest: {len(pairs) + len(singles) + len(stepped) - failed - skipped} passed, {failed} failed{f', {skipped} not run' if skipped else ''}, in {time.time() - started:.0f} s; "
                  f"the trace and the scripts are in {out}")
    (out / "report.txt").write_text("\n".join(report) + "\n")
    print("\n".join(report))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
