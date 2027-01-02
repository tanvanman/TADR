"""The network step of abtest.py: one game of two machines, in which Lua unit scripts run.

Every unit type of the step is in an archive both machines have, because a network game reads Lua
files from archives alone. Each machine owns the same set of units, far from the other's:

  pairs     a unit on a COB program and its twin on the Lua port, for each case of PAIRS. Both
            machines trace both sets, so a pair is compared four times: the host's on the host
            and on the joiner, and the joiner's on both.
  talkers   three units a machine (net/talk.lua): messages to itself, to a unit, to a list and
            through every kind of filter, a message in four packets, ten sends a second, shared
            values. Every copy logs what it hears, and the two machines' logs must hold the same
            lines, which are the ones the units' numbers and places call for.
  aim       an armed unit with no .cob (net/aim.lua) and an enemy building of the other machine
            in its reach: the copy on the other machine must aim too.
  shot      a hull with a turret (net/shot.lua) and a laser tower of the other machine, told to
            shoot the turret: the hull is hurt, then, once its script has said so, the turret.
  mother    a mothership (net/mother.lua) and her drone: built, sent out, docked and taken apart, and
            after each step the other machine has the drone where hers has it.
  held      a unit its script stops with SetSpeedLimit(0) on a long move (net/held.lua): the copy
            on the other machine, which its engine moves too, must stop with it.
  files     net/plain.lua under three names. SAME is the same file on both machines. DIFFERS has
            a byte more on the joiner: the game leaves that type out on both. LOOSE is the same
            in both archives, and another file, loose, on the host: both run the archive's.

library() is a second game, short: there the file the armed unit's script includes has a byte more
on the joiner, and the game must leave every type with a Lua script out on both machines, and keep
the types with a .cob alone.

The host's recorder keeps the first game (its `autorec`), and replay() plays the recording on the
second instance through TA Forever's replayer.exe, which hosts a recording as a network game:
every unit there is another machine's, and the Lua units must do as they did, and hear what they
heard. A recording in the recorder's sealed format (its first bytes TAFDEMO) is not played: that
replayer reads the plain one alone.

abtest.py passes itself as `t`, for its helpers.
"""
import contextlib
import json
import math
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

import trace

HERE = Path(__file__).resolve().parent
ARCHIVE = "zzabtest.ufo"
RECORDER = r"Software\TA Patch\TA Demo\Options"       # src/Recorder/idplay.pas: autorec, defdir
TRACE = "abtrace-net.txt"
TALK, AIM, YARD, HULL, HEIR, SHOT, SHOTAT, SAME, DIFFERS, LOOSE = "ZN80", "ZN81", "ZN82", "ZN83", "ZN84", "ZN85", "ZN86", "ZN90", "ZN91", "ZN92"
MOTHER, DRONE, MOTHERSHIP = "ZN87", "ZN88", "ZN89"
SHIFT, SHIFT_SLOW, SHIFT_AIR = "ZN93", "ZN94", "ZN95"    # one unit and its other two forms, which have no script file
HELD = "ZN96"                           # the unit its script stops on a move (net/held.lua)
TURRET = "ARMSTUMP"                     # what stands on the hull that is shot at (net/shot.lua)
BUILT = "ARMFAV"                        # what the unit that builds on a piece builds (net/yard.lua)
INCLUDE = "zninclude.lua"
TALKERS = 3
APART = 1500            # the two machines' units are this far apart at least: nothing shoots across
# The cases a network game can run: nothing beside the unit, or the order to move. The others'
# stimuli set a unit's health or fire state, which a network game's scenario cannot.
PAIRS = ("turn-now", "move-now", "spin-turn", "sleep", "signal", "call-order", "statics", "emit", "activate", "moving", "walk",
         "fixture-walker-walk", "stock-armpw", "stock-corak", "stock-armspid", "stock-armsolar", "stock-armrad", "stock-armmex")
SENDS = 16              # what net/talk.lua's speaker sends, a line each in its machine's log
SHARED = ("heard ", "shared ", "reads ")        # the lines both machines must log alike


FOLDERS = "units", "scripts", "guis", "download"     # of the game, where the step's files go
FAULT = r"\.lua failed|\.lua:\d+:|stopped|error"       # in a log line: a script failed


@contextlib.contextmanager
def into(types, out, step):
    """Unit types made meanwhile go to a folder of the results, out/<step>, and not into the game's."""
    game = [getattr(types, name) for name in FOLDERS]
    for name in FOLDERS:
        (out / step / name).mkdir(parents=True)
        setattr(types, name, out / step / name)
    try:
        yield
    finally:
        for name, folder in zip(FOLDERS, game):
            setattr(types, name, folder)


def make(t, types, cases, lua_of, out):
    """Writes the step's types into a folder of the results, not the game's: the first game is not
    to load them (the engine holds 512 unit types), and step() packs them into the archive.
    cases: the suite's, by name; lua_of(case) --> (cob bytes, lua text).
    Returns the pairs: [(case, COB type, Lua type)]."""
    pairs = []
    with into(types, out, "network"):
        _make(types, cases, lua_of, pairs)
    return pairs


def _make(types, cases, lua_of, pairs):
    for i, name in enumerate(n for n in PAIRS if n in cases and types.has(cases[n].base)):
        case = cases[name]
        cob, lua = lua_of(case)
        on_cob, on_lua = f"ZN{i:02d}C", f"ZN{i:02d}L"
        types.make(on_cob, case.base, cob, label=f"net {case.name} COB", settings=case.settings)
        types.make(on_lua, case.base, cob, lua, label=f"net {case.name} Lua", settings=case.settings)
        pairs.append((case, on_cob, on_lua))
    stump = types.stock("scripts/ARMSTUMP.cob")
    read = lambda name: (HERE / "net" / name).read_text(encoding="utf-8")
    types.make(TALK, "ARMSTUMP", stump, read("talk.lua"), label="net talker")
    types.make(AIM, "ARMSTUMP", None, read("aim.lua"), label="net aim")
    types.make(YARD, "ARMSTUMP", stump, read("yard.lua"), label="net yard", builds=(BUILT,),
               settings={"Builder": "1", "WorkerTime": "600", "BuildDistance": "120"})
    for name in (HULL, HEIR):                   # one script: the first becomes the second
        types.make(name, "ARMSTUMP", stump, read("hull.lua"), label="net hull", builds=(BUILT,), settings={"Builder": "1", "WorkerTime": "600"})
    for name in (SHOT, SHOTAT):                 # the first becomes the second
        types.make(name, "ARMTHOVR", types.stock("scripts/ARMTHOVR.cob"), read("shot.lua"), label="net shot", builds=(TURRET,),
                   settings={"Builder": "1", "WorkerTime": "30000", "MaxDamage": "20000"})
    for name in (MOTHER, MOTHERSHIP):           # the first becomes the second
        types.make(name, "ARMTHOVR", types.stock("scripts/ARMTHOVR.cob"), read("mother.lua"), label="net mother", builds=(DRONE,),
                   settings={"Builder": "1", "WorkerTime": "3000"})
    types.make(DRONE, "ARMBRAWL", types.stock("scripts/ARMBRAWL.cob"), None, label="net drone",
               settings={"BuildTime": "3000", "BuildCostEnergy": "100"})
    shape = {"Objectname": "ARMSH", "FootprintX": "3", "FootprintZ": "3"}
    types.make(SHIFT, "ARMSH", types.stock("scripts/ARMSH.cob"), read("shift.lua"), label="net shift", settings=dict(shape, MaxVelocity="2"))
    types.make(SHIFT_SLOW, "ARMFAV", None, label="net shift slow", settings=dict(shape, MaxVelocity="1"))
    types.make(SHIFT_AIR, "ARMATLAS", None, label="net shift air", settings=dict(shape, cruisealt="80", MaxVelocity="4", Acceleration="0.1"))
    types.make(HELD, "ARMFAV", types.stock("scripts/ARMFAV.cob"), read("held.lua"), label="net held", settings={"MaxVelocity": "2"})
    for name in (SAME, DIFFERS, LOOSE):
        types.make(name, "ARMSTUMP", stump, read("plain.lua"), label="net file")
    (types.scripts / INCLUDE).write_text('return { mark = "the included file" }\n', encoding="latin-1", newline="\n")


def _pack(t, types, out, step="network") -> dict:
    """The step's files as the archive has them: {archive path: bytes}. The first game's loose
    types are taken out of the host's folder: with the archive's they are more than the engine holds."""
    for folder in (types.units, types.scripts, types.guis, types.download):
        for old in folder.iterdir():
            if re.fullmatch(t.MADE, old.name.lower()):
                old.unlink()
    return {f"{name}\\{made.name}": made.read_bytes() for name in FOLDERS for made in sorted((out / step / name).iterdir())}


def _archive(t, files: dict) -> bytes:
    from tadrdrive import hpipack
    tree = {}
    for path, data in files.items():
        hpipack.insert(tree, path, data)
    return hpipack.build(tree)


def _spots(t, ground, commanders, host_count, join_count):
    """Flat ground for both machines' units: the host's from the map's top, the joiner's from its
    bottom, and one spot for each machine's armed unit and its hull under fire, away from everything."""
    grid = [(x, y) for y in range(192, ground.h * 16 - 192, t.ROOM) for x in range(192, ground.w * 16 - 192, t.ROOM)
            if ground.flat(x - 64, y - 160, x + 256, y + 160)
            and all((x - cx) ** 2 + (y - cy) ** 2 >= (t.CLEAR + 200) ** 2 for cx, cy in commanders)]
    far = lambda a, b, by: (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 >= by ** 2
    if len(grid) < host_count + join_count + 2:
        t.die(f"the map has flat ground for {len(grid)} of the network game's {host_count + join_count + 2} units")
    host, join = grid[:host_count], grid[len(grid) - join_count:]
    aims = []
    for spot in sorted(grid[host_count:len(grid) - join_count], key=lambda s: abs(s[1] - ground.h * 8)):
        if all(far(spot, other, 800) for other in host + join + aims):
            aims.append(spot)
            if len(aims) == 4:
                break
    if len(aims) < 4 or not all(far(a, b, APART) for a in host for b in join):
        t.die("the map is too small to keep the two machines' units out of each other's reach: name a larger one with --map")
    return host, join, aims


def _half(t, pairs, spots, aim, target, order, hull, tower) -> dict:
    """One machine's scenario: its pairs, its talkers, its file units, its armed unit, and the
    building the other machine's armed unit shoots at."""
    units, at = [], iter(spots)
    for case, on_cob, on_lua in pairs:
        for unit_type in (on_cob, on_lua):
            x, y = next(at)
            unit = {"id": f"{order}{unit_type}", "type": unit_type, "owner": 0, "pos": [x, y]}
            if case.stimulus == "move":
                unit["orders"] = [{"cmd": "move", "to": [x + 160, y + 64]}]
            units.append(unit)
    for i in range(TALKERS):
        units.append({"id": f"{order}talk{i}", "type": TALK, "owner": 0, "pos": list(next(at))})
    for unit_type in (SAME, LOOSE, YARD, HULL, MOTHER, SHIFT, HELD):
        units.append({"id": f"{order}{unit_type}", "type": unit_type, "owner": 0, "pos": list(next(at))})
    units.append({"id": f"{order}aim", "type": AIM, "owner": 0, "pos": list(aim)})
    units.append({"id": f"{order}target", "type": t.STURDY, "owner": 0, "pos": [target[0] + t.ENEMY[0], target[1] + t.ENEMY[1]]})
    units.append({"id": f"{order}shot", "type": SHOT, "owner": 0, "pos": list(hull)})
    units.append({"id": f"{order}tower", "type": t.TOWER, "owner": 0, "pos": [tower[0] + t.ENEMY[0], tower[1] + t.ENEMY[1]]})
    return {"format": "ta-scenario/1", "description": f"abtest: the network game, the {order}'s half", "on_error": "abort",
            "units": units, "setup": {"clear_existing": False, "switches": {"noshake": True}}}


def unit_count(pairs) -> int:
    return 2 * len(pairs) + TALKERS + 7


def _units(path) -> dict:
    """{unit number: (type, [(tick, text)])} of a trace: every unit, not the first of each type."""
    names, lines = {}, {}
    for tick, unit, text in trace.lines(path):
        if text.startswith("U "):
            names[unit], lines[unit] = text[2:], []
        elif unit in lines:
            lines[unit].append((tick, text))
    return {unit: (names[unit], lines[unit]) for unit in names}


def _copies_agree(cob, lua, ticks) -> bool:
    """For two units seen on the machine that does not own them. There the game starts their
    scripts as the owner's messages come, at ticks of their own for each unit, so a pair is
    compared twice: with each line counted from the engine's last start (trace.compare's by_start:
    right for a script that answers the engine), and here, with the engine's starts and the
    script's own lines apart: the script's from the unit's first tick, the engine's by what they
    ask alone (right for a script that goes by the clock)."""
    a, b = trace.relative(cob, ticks), trace.relative(lua, ticks)
    engine = trace.INPUTS + "R"         # what it asks, and the answer at once
    own = [[line for line in lines if line[1][0] not in engine] for lines in (a, b)]
    asked = [[line[1] for line in lines if line[1][0] in engine] for lines in (a, b)]
    n = min(map(len, asked))
    return own[0] == own[1] and abs(len(asked[0]) - len(asked[1])) <= 2 and asked[0][:n] == asked[1][:n]


def _twins(pairs, mine, trace_path, who, where, copies):
    """One machine's pairs as one trace has them: (name, passed, [why]). copies: the trace is of a
    machine that does not own the units."""
    traced = _units(trace_path)
    why, lines = [], 0
    for case, on_cob, on_lua in pairs:
        cob, lua = traced.get(mine[on_cob]), traced.get(mine[on_lua])
        if not cob or not lua or cob[0] != on_cob or lua[0] != on_lua:
            why.append(f"{case.name}: a unit of the pair left no line in the trace")
            continue
        got = trace.compare(cob[1], lua[1], case.ticks, by_start=case.by_start or copies, loose=case.loose)
        lines += got["lines"][0]
        if not got["lines"][0]:
            why.append(f"{case.name}: the units left no line")
        elif not got["same"] and not (copies and _copies_agree(cob[1], lua[1], case.ticks)):
            i, x, y = got["first"]
            why.append(f"{case.name}: line {i + 1}: COB {trace.describe(x)}, Lua {trace.describe(y)}")
    return f"the {who}'s {len(pairs)} Lua units do as their COB twins, seen {where}: {lines} lines the same", not why, why[:6]


def _lend(inst, dll):
    """The instance starts with this DLL until the function this gives back is called."""
    before = inst.meta().get("dll")
    inst.save_meta(dict(inst.meta(), dll=str(dll)))
    return lambda: before and inst.save_meta(dict(inst.meta(), dll=before))


def _lend_both(host, join, dll):
    """The host too: with --only no game before this one may have given it the DLL."""
    lent = _lend(host, dll), _lend(join, dll)
    return lambda: [back() for back in lent]


def _keep_options(inst):
    """What puts the instance's options file back, where a start with --unit-limit leaves that limit for every game after it."""
    from tadrdrive import instance
    path = inst.gamedir / instance.ini_name(inst.gamedir, inst.mod)
    before = path.read_bytes() if path.is_file() else None
    return lambda: path.write_bytes(before) if before is not None else path.unlink(missing_ok=True)


class Stuck(Exception):
    """The game of two machines cannot go on: the test ends there."""


@contextlib.contextmanager
def two_machines(t, a, dll, types, out, step, results, *options):
    """A game of the two machines with the step's types (into), ended after: whether it started. What is
    wrong with it goes into results, a Stuck raised in it as well."""
    from tadrdrive import core
    host, join = core.Inst(a.instance), core.Inst(a.join)
    theirs = t.Types(join.gamedir, join.mod["archive"])     # takes an earlier run's types away there
    theirs.vfs.close()
    files = _pack(t, types, out, step)
    for inst in (host, join):
        (inst.gamedir / ARCHIVE).write_bytes(_archive(t, files))
        (inst.dir / "catalogue.json").unlink(missing_ok=True)
    restore = _lend_both(host, join, dll), _keep_options(host), _keep_options(join)
    try:
        started = _start(t, a, out, results, *options)
        if started:
            results.clear()
        yield started
    except Stuck as why:
        results.append(("the network game goes on", False, [str(why)]))
    finally:
        for name in (a.instance, a.join):
            t.cli("stop", name, check=False, timeout=120)
        for back in restore:
            back()


def paused(names, on):
    """The host pauses or resumes the game, and each machine has it so. names: {"host": its instance, ...}."""
    from tadrdrive import core, netgame
    try:
        netgame.set_paused({name: core.Pipe(core.Inst(name)) for name in names.values()}, names["host"], int(on))
    except SystemExit as why:
        raise Stuck(why) from None


def agree(t, a, what) -> tuple:
    """(name, passed, [why]) of `tadr-cli mp check`."""
    done = t.run_cli("mp", "check", a.instance, timeout=300)
    return f"the two machines agree on every unit{what}", done.returncode == 0, [] if done.returncode == 0 else (done.stdout + done.stderr).strip().splitlines()[-3:]


def _start(t, a, out, results, *options) -> bool:
    started = t.run_cli("mp", "start", a.instance, a.join, "--map", a.map, "--headless", "--speed", "10", *options, timeout=900)
    why = [] if started.returncode == 0 else (started.stderr or started.stdout).strip().splitlines()[-3:]
    results.append(("a network game starts with unit scripts switched on on both machines", not why, why))
    return not why


def _types(t, name) -> dict:
    """{type name: its value in the engine's unit check} of a running game. From the pipe, not
    `tadr-cli units`: that keeps what it reads, and a scenario is checked against what is kept."""
    from tadrdrive import core
    return {row["name"].upper(): row.get("crc_all") for row in core.catalogue(core.Pipe(core.Inst(name)), "units")["units"]}


def _owned(t, name, kinds) -> dict:
    """{type: [(engine index, (x, y))]} of the units a machine has of some types."""
    found = {}
    for unit in t.roster(name):
        if unit["type"].upper() in kinds:
            found.setdefault(unit["type"].upper(), []).append((unit["engine_index"], tuple(unit["world"])))
    return found


def _nearest(units, spot):
    return min(units, key=lambda u: (u[1][0] - spot[0]) ** 2 + (u[1][1] - spot[1]) ** 2)[0]


def _expected(talkers, places, name, category) -> list:
    """What one machine's three talkers hear, on any machine: net/talk.lua's speak(), line by line."""
    s, lines = talkers[0], []
    heard = lambda what, at, words="": lines.append(f"heard {what} at {at} from {s}: {words}".rstrip())      # as the log keeps a line
    heard("hello", s, f"1 2.5 three true false nil turret unit{s}")
    for at in talkers:
        heard("all", at)
        heard("named", at, name)
        heard("tanks", at)
        if (places[at][0] - places[s][0]) ** 2 + (places[at][1] - places[s][1]) ** 2 <= 400 ** 2:
            heard("near", at)
        heard("list", at, str(len(talkers)))
        heard("long", at, " ".join(["x" * 24] * 7))
        for shared, value in (("level", "3"), ("word", "a text"), ("gone", "1"), ("gone", "nil")):
            lines.append(f"shared {shared} at {at} = {value}, reads {value}")
        lines.append(f"reads at {at}: 3 a text nil nil")
    heard("one", talkers[-1], f"unit{talkers[-1]} unit{s}")
    for i in range(1, 11):
        heard("fast", s, str(i))
    return lines


def _shoot(t, machines, spots, deadline) -> list:
    """Each machine's laser tower is told to shoot the turret of the other's hull, as soon as that is
    built. The two hulls' numbers: the host's, the joiner's."""
    hulls = []
    for (name, _, _), spot in zip(reversed(machines), spots):       # the host's hull is the joiner's target
        while True:
            seen = t.roster(name)
            near = lambda kind: min((u for u in seen if u["type"].upper() == kind and (u["world"][0] - spot[0]) ** 2 + (u["world"][1] - spot[1]) ** 2 < 300 ** 2),
                                    key=lambda u: (u["world"][0] - spot[0]) ** 2 + (u["world"][1] - spot[1]) ** 2, default=None)
            hull, turret, tower = near(SHOTAT), near(TURRET), near(t.TOWER)
            if hull and turret and tower and not turret["nano"]:
                t.cli("order", name, "--unit", tower["engine_index"], "--expect", t.TOWER, "attack", "unit", turret["engine_index"])
                break
            if time.time() > deadline:
                break
            time.sleep(0.2)
        hulls.append(hull and hull["engine_index"])
    return hulls


def step(t, a, dll, types, ground, pairs, out, live) -> list:
    """[(name, passed, [why])]. live: filled with what replay() needs of the game that was played."""
    from tadrdrive import core, plat
    host, join = core.Inst(a.instance), core.Inst(a.join)
    theirs = t.Types(join.gamedir, join.mod["archive"])     # takes an earlier run's types away there
    theirs.vfs.close()
    files = live["files"] = _pack(t, types, out)
    changed = dict(files)
    changed[f"scripts\\{DIFFERS}.lua"] += b"-- a byte more on this machine\n"
    (host.gamedir / ARCHIVE).write_bytes(_archive(t, files))
    (join.gamedir / ARCHIVE).write_bytes(_archive(t, changed))
    loose = types.scripts / f"{LOOSE}.lua"
    loose.write_text((HERE / "net" / "plain.lua").read_text(encoding="utf-8").replace("the archive's", "a loose"), encoding="latin-1", newline="\n")
    restore = _lend_both(host, join, dll)
    # The host's recorder keeps the game: the recording is what the replay step plays.
    plat.reg_set(host, {RECORDER: {"autorec": 1, "defdir": "Z:" + str(out).replace("/", "\\")}})
    for inst in (host, join):
        (inst.gamedir / TRACE).unlink(missing_ok=True)
    results = []
    try:
        if not _start(t, a, out, results):
            return results
        machines = ((a.instance, host, "host"), (a.join, join, "joiner"))
        # ---- the unit check: what each machine has of the step's types
        known = {name: _types(t, name) for name, _, _ in machines}
        wanted = {path.split("\\")[1].split(".")[0].upper() for path in files if path.startswith("units\\")} - {DIFFERS}
        why = [f"the {who} lacks {', '.join(sorted(wanted - set(known[name])))}" for name, _, who in machines if wanted - set(known[name])]
        why += [f"{kind}: the host counts {known[a.instance][kind]}, the joiner {known[a.join][kind]}" for kind in sorted(wanted)
                if kind in known[a.instance] and kind in known[a.join] and known[a.instance][kind] != known[a.join][kind]]
        results.append((f"both machines have the archive's {len(wanted)} types, each with the same value in the game's unit check", not why, why[:4]))
        why = [f"the {who} has it" for name, _, who in machines if DIFFERS in known[name]]
        results.append(("a type whose Lua script differs on one machine is left out of the game on both", not why, why))

        commanders = [tuple(u["world"]) for u in t.roster(a.instance)]
        spots = _spots(t, ground, commanders, unit_count(pairs), unit_count(pairs))
        halves = {"host": _half(t, pairs, spots[0], spots[2][0], spots[2][1], "host", spots[2][2], spots[2][3]),
                  "joiner": _half(t, pairs, spots[1], spots[2][1], spots[2][0], "joiner", spots[2][3], spots[2][2])}
        for name, inst, who in machines:
            (out / f"network-{who}.json").write_text(json.dumps(halves[who], indent=1))
            t.cli("pipe", name, "script_trace", "start", TRACE)
        first = t.game_tick(a.instance)
        for name, inst, who in machines:
            t.cli("scenario", "apply", name, out / f"network-{who}.json")
        t.chat(a.instance, "+units reload")
        ticks = max([case.ticks for case, _, _ in pairs] + [900])
        deadline = time.time() + 90 + ticks / 10
        gone = re.compile(rf"{MOTHERSHIP}: gone at ")        # the last word of a mothership, on each machine
        done = lambda: all(sum(line.endswith("TALK DONE") for line in lines) >= 2 * TALKERS and sum(bool(gone.match(line)) for line in lines) >= 2
                           for lines in [t.log_lines(inst) for _, inst, _ in machines])
        aimed = _shoot(t, machines, spots[2][2:], deadline)
        while (t.game_tick(a.instance) < first + ticks + 60 or not done()) and time.time() < deadline:
            time.sleep(1)
        logs = {}
        for name, inst, who in machines:
            t.cli("pipe", name, "script_trace", "stop")
            shutil.copy(inst.gamedir / TRACE, out / f"trace-net-{who}.txt")
            logs[who] = t.log_lines(inst)
            (out / f"log-net-{who}.txt").write_text("\n".join(logs[who]) + "\n")
        kinds = {kind for _, on_cob, on_lua in pairs for kind in (on_cob, on_lua)} | {TALK, AIM, YARD, HEIR, SAME, LOOSE}       # HEIR: the hulls are that by now
        roster = _owned(t, a.instance, kinds)
        scouts = {who: dict(_owned(t, name, {BUILT}).get(BUILT, ())) for name, _, who in machines}      # {unit number: (x, y)} on each machine
        if any(len(roster.get(kind, ())) != (2 * TALKERS if kind == TALK else 2) for kind in kinds):
            short = sorted(kind for kind in kinds if len(roster.get(kind, ())) != (2 * TALKERS if kind == TALK else 2))
            results.append(("each machine's units are in the game", False, [f"the host sees {len(roster.get(k, ()))} of {k}" for k in short[:4]]))
            return results

        # ---- the pairs: each machine's, on each machine
        live["units"] = {}
        for owner, (who, owned) in enumerate((("host", spots[0]), ("joiner", spots[1]))):
            at = iter(owned)
            mine = live["units"][who] = {kind: _nearest(roster[kind], next(at)) for _, on_cob, on_lua in pairs for kind in (on_cob, on_lua)}
            for _, _, where in machines:
                results.append(_twins(pairs, mine, out / f"trace-net-{where}.txt", who, f"on the {where}", where != who))
        for _, _, who in machines:
            loaded = {m.group(1).upper() for line in logs[who] for m in [re.match(r"scripts.(\S+)\.lua loaded", line)] if m}
            missing = sorted(({on_lua for _, _, on_lua in pairs} | {TALK, AIM, YARD, HULL, HEIR, SHOT, SHOTAT, MOTHER, MOTHERSHIP, SHIFT, HELD, SAME, LOOSE}) - loaded)
            results.append((f"the {who} reads the units' Lua files", not missing, [f"not loaded: {', '.join(missing[:8])}"] if missing else []))

        # ---- the talkers
        said = {who: sorted(line.split(": ", 1)[1] for line in logs[who] if line.startswith(TALK + ": ")) for _, _, who in machines}
        both = {who: [line for line in said[who] if line.startswith(SHARED)] for who in said}
        places = {index: place for index, place in roster[TALK]}
        category = "TANK"
        want = []
        for owned in (spots[0], spots[1]):
            talkers = sorted(_nearest(roster[TALK], spot) for spot in owned[2 * len(pairs):2 * len(pairs) + TALKERS])
            want += _expected(talkers, places, TALK, category)
        want.sort()
        why = []
        if both["host"] != both["joiner"]:
            only = sorted(set(both["host"]) ^ set(both["joiner"]))
            why = [f"{len(both['host'])} lines on the host, {len(both['joiner'])} on the joiner; on one alone:"] + [f"    {line}" for line in only[:6]]
        results.append((f"the two machines' units hear the same: {len(both['host'])} lines of messages and shared values", not why, why))
        live["heard"] = both["host"]
        why = []
        if both["host"] != want:
            got, expected = set(both["host"]), set(want)
            why = [f"{len(both['host'])} lines, {len(want)} expected"]
            why += [f"    not heard: {line}" for line in sorted(expected - got)[:5]] + [f"    heard: {line}" for line in sorted(got - expected)[:5]]
        results.append(("and what they hear is what was sent: to itself, a unit, a list, each filter, in four packets, ten a second", not why, why))
        for _, _, who in machines:
            sent = [line for line in said[who] if line.startswith("sent ")]
            copies = [line for line in said[who] if line.startswith("copy ")]
            why = []
            if len(sent) != SENDS:
                why.append(f"{len(sent)} sends logged, {SENDS} expected")
            why += [f"    {line}" for line in sent if not re.search(r": (true nil|10 nil)$", line) and not line.startswith("sent too long")]
            if not any(line.startswith("sent too long") and "false it is too long" in line for line in sent):
                why.append("a message over 200 bytes was not refused")
            if len(copies) != 2 * TALKERS or not all(line.endswith("false another machine decides for this unit") for line in copies):
                why += [f"the other machine's {TALKERS} units did not refuse to send and to share:"] + [f"    {line}" for line in copies[:4]]
            results.append((f"on the {who} its own speaker's sends pass, and the other machine's units can send nothing", not why, why[:8]))

        # ---- the armed unit with no .cob, and the files
        live["aims"] = []
        for owner, (who, other) in enumerate((("host", "joiner"), ("joiner", "host"))):
            unit = _nearest(roster[AIM], spots[2][owner])
            live["aims"].append((who, unit))
            why = [f"the {where} never logged it" for where, mine in ((who, "true"), (other, "false"))
                   if not any(re.match(rf"{AIM}: aims at {unit}, weapon 1, mine {mine}, with the included file", line) for line in logs[where])]
            results.append((f"the {who}'s armed unit with no .cob aims on both machines, with a file it includes from the archive", not why, why))
            # its weapon is steered where the game decides for it, the owner's machine, and nowhere else
            asked = {where: [line for line in logs[where] if re.match(rf"{AIM}: (chooses|may fire|steers|clears) at {unit}\b", line)]
                     for where in (who, other)}
            why = [f"the {who} logged no `{word} at {unit} .. mine true`" for word in ("chooses", "may fire")
                   if not any(re.match(rf"{AIM}: {word} at {unit}, weapon 1.* mine true$", line) for line in asked[who])]
            why += [f"the {other} asked its copy: {line}" for line in asked[other] if re.match(rf"{AIM}: (chooses|may fire) ", line)]
            for where, mine, said in ((who, "true", "true"), (other, "false", "false another machine decides for this unit")):
                for word in ("steers", "clears"):
                    if f"{AIM}: {word} at {unit}, mine {mine}: {said}" not in asked[where]:
                        why.append(f"the {where} did not log `{word} at {unit}, mine {mine}: {said}`")
            results.append((f"ChooseTarget and CanFire are asked for the {who}'s armed unit on the {who} alone, and SetTarget and ClearTarget "
                            f"do nothing on the {other}'s copy", not why, why and why[:8] + [f"    {line}" for line in asked[who] + asked[other]][:8]))
        # ---- the hull and its turret under fire
        for owner, (who, other) in enumerate((("host", "joiner"), ("joiner", "host"))):
            unit, why = aimed[owner], []
            left = {}                           # {(machine, when): (turret, of, hull, of)}
            for where in (who, other):
                for line in logs[where]:
                    m = re.match(rf"{SHOTAT}: (\w+) at {unit}, mine \w+: turret (\d+) of (\d+), hull (\d+) of (\d+)$", line)
                    if m:
                        left[where, m.group(1)] = tuple(map(int, m.groups()[1:]))
            if f"{SHOTAT}: copy at {unit}: another machine decides for this unit" not in logs[other]:
                why.append(f"the {other}'s copy did not refuse SetTargetable")
            for where in (who, other):
                part, was, on = (left.get((where, when)) for when in ("part", "set", "targetable"))
                if not (part and was and on):
                    why.append(f"the {where} logged {sorted(when for at, when in left if at == where)} of the three reports")
                    continue
                # A copy of a unit built this fast has no health yet: the game makes it with none, and the
                # message that finishes it says nothing of it. The turret's is read where it is known.
                mine = where == who
                if (mine and part[0] != part[1]) or part[2] >= part[3]:
                    why.append(f"on the {where}, before SetTargetable, the turret has {part[0]} of {part[1]} and the hull {part[2]} of {part[3]}")
                if (mine and on[0] >= was[0]) or on[2] < was[2]:
                    why.append(f"on the {where}, after it, the turret went from {was[0]} to {on[0]} and the hull from {was[2]} to {on[2]}")
            results.append((f"the {other}'s tower shoots the turret of the {who}'s hull: the hull is hurt, and once SetTargetable says so the turret "
                            f"alone, and the hull is as whole on both machines", not why, why))
        # ---- the unit that changes its form
        for who, other in (("host", "joiner"), ("joiner", "host")):
            why, seen = [], {}
            for where in (who, other):
                for line in logs[where]:
                    m = re.match(rf"{SHIFT}: shift (\d+) mine (\w+) t(\d+) (\w+) x(-?\d+) z(-?\d+) y(-?\d+) (\w+)$", line)
                    if m and (m.group(2) == "true") == (where == who):
                        seen.setdefault((where, m.group(1)), []).append((int(m.group(3)), m.group(4), *map(int, m.groups()[4:7]), m.group(8)))
            units = sorted({unit for where, unit in seen if where == who})
            if len(units) != 1:
                why.append(f"the {who} logged {len(units)} units of its own that change")
            for unit in units:
                own, copy = seen[who, unit], seen.get((other, unit), [])
                turns = {where: [row[1] for i, row in enumerate(rows) if not i or rows[i - 1][1] != row[1]] for where, rows in ((who, own), (other, copy))}
                if turns[who] != [SHIFT, SHIFT_SLOW, SHIFT_AIR, SHIFT_SLOW, SHIFT, SHIFT_AIR, SHIFT]:
                    why.append(f"on the {who} it was {turns[who]}")
                for where in (who, other):
                    made = logs[where].count(f"{SHIFT}: shift {unit} made")
                    if made != 1:
                        why.append(f"the {where} made the unit {made} times")
                if turns[who] != turns[other]:
                    why.append(f"on the {other} it was {turns[other]}")
                for row in own if copy else ():
                    near = min(copy, key=lambda c: abs(c[0] - row[0]))
                    if abs(near[0] - row[0]) <= 8 and near[1] == row[1]:
                        apart, higher = math.dist(near[2:4], row[2:4]), abs(near[4] - row[4])
                        if apart > 60 or higher > 50:       # it comes down some 5 a tick
                            why.append(f"at tick {row[0]} the {other}'s copy is {apart:.0f} away and {higher} higher or lower")
                if f"{SHIFT}: shift {unit} copy: another machine decides for this unit" not in logs[other]:
                    why.append(f"the {other}'s copy did not refuse Become")
            results.append((f"the {who}'s unit changes its form six times on one patrol, and the {other}'s copy with it, in place", not why, why[:8]))
        # ---- the unit its script stops on a move
        for who, other in (("host", "joiner"), ("joiner", "host")):
            why, seen, marks = [], {}, {}
            for where in (who, other):
                for line in logs[where]:
                    m = re.match(rf"{HELD}: held (\d+) mine (\w+) t(\d+) x(-?\d+) z(-?\d+)$", line)
                    if m and (m.group(2) == "true") == (where == who):
                        seen.setdefault(where, []).append((int(m.group(3)), int(m.group(4)), int(m.group(5))))
                    m = re.match(rf"{HELD}: held (\d+) (stops|goes) t(\d+): (\w+)$", line)
                    if m and where == who:
                        marks[m.group(2)] = (int(m.group(3)), m.group(4))
            stop, go = marks.get("stops"), marks.get("goes")
            if not stop or not go or stop[1] != "true" or go[1] != "true":
                why.append(f"the {who}'s script logged {marks}")
            else:
                for where in (who, other):
                    rows = seen.get(where, [])
                    before = [r for r in rows if stop[0] - 45 <= r[0] <= stop[0]]
                    held = [r for r in rows if stop[0] + 60 <= r[0] <= go[0] - 15]
                    if len(before) < 2 or len(held) < 4:
                        why.append(f"the {where} logged {len(before)} places before the stop and {len(held)} while it is held")
                        continue
                    came = math.dist(before[0][1:], before[-1][1:])
                    went = max(math.dist(held[0][1:], r[1:]) for r in held)
                    if where == who and came < 40:
                        why.append(f"on the {who} the unit came {came:.0f} in the second and a half before the stop: it did not move")
                    if went > 24:
                        why.append(f"on the {where} the unit went {went:.0f} while its speed limit is 0")
            results.append((f"the {who}'s unit stopped by SetSpeedLimit(0) on a move stands on the {other} too", not why, why[:8]))
        # ---- the mothership and her drone
        for who, other in (("host", "joiner"), ("joiner", "host")):
            why, at = [], {}
            seen = {where: [m.groups() for m in (re.match(rf"{MOTHERSHIP}: (\w+) at (\d+), mine (\w+): (.*)$", line) for line in logs[where]) if m]
                    for where in (who, other)}
            mine = [unit for what, unit, own, said in seen[who] if what == "builds" and own == "true" and said == "true"]
            if len(mine) != 1:
                why.append(f"the {who} logged {len(mine)} motherships that begin a drone")
            for where in (who, other) if mine else ():
                said = {what: text for what, unit, own, text in seen[where] if unit == mine[0]}
                for when, nearest, farthest, carried in (("built", 0, 40, 1), ("out", 160, 240, 0), ("docked", 0, 40, 1)):
                    m = re.match(r"drone \d+ is (\d+) away, carried (\d+)$", said.get(when, ""))
                    if not m or not (nearest <= int(m[1]) <= farthest and int(m[2]) == carried):
                        why.append(f"on the {where}, {when}: {said.get(when, 'nothing')}")
                if said.get("gone") != "no drone":
                    why.append(f"on the {where}, taken apart: {said.get('gone', 'nothing')}")
                if where == other and said.get("copy") != "another machine decides for this unit":
                    why.append(f"the {other}'s copy gave the drone an order: {said.get('copy', 'nothing')}")
            results.append((f"the {who}'s mothership builds a drone, sends it out, docks it and takes it apart, and the {other} has it in the same places", not why, why))
        # ---- the unit that builds on a piece
        refusal = "another machine decides for this unit"
        for owner, (who, other) in enumerate((("host", "joiner"), ("joiner", "host"))):
            unit = _nearest(roster[YARD], spots[owner][2 * len(pairs) + TALKERS + 2])
            told = {where: [line.split(": ", 1)[1] for line in logs[where] if re.match(rf"{YARD}: [a-z ]+ at {unit}, ", line)] for where in (who, other)}
            begun = [m.group(1) for line in told[who] for m in [re.match(rf"started at {unit}, mine true: unit (\d+) {BUILT}$", line)] if m]
            built = begun[0] if begun else "?"
            want = {who: [f"builds at {unit}, mine true: true", f"starts building at {unit}, mine true", f"started at {unit}, mine true: unit {built} {BUILT}",
                          f"done at {unit}, mine true: unit {built}, built 1", f"stops building at {unit}, mine true", f"release at {unit}, mine true: true"],
                    other: [f"builds at {unit}, mine false: false", f"starts building at {unit}, mine false", f"started at {unit}, mine false: unit {built} {BUILT}",
                            f"copy at {unit}, mine false: false {refusal} | false {refusal} | false {refusal}",
                            f"done at {unit}, mine false: unit {built}, built 1", f"stops building at {unit}, mine false",
                            f"release at {unit}, mine false: false {refusal}"]}
            why = [f"the {where} did not log `{line}`" for where in (who, other) for line in want[where] if line not in told[where]]
            results.append((f"the {who}'s unit builds on its piece and sets the unit down; the {other} is told each step, and its copy can do none of them",
                            not why, why and why[:6] + [f"    {where}: {line}" for where in (who, other) for line in told[where]][:14]))
            places = {where: scouts[where].get(int(built)) if built != "?" else None for where in (who, other)}
            apart = {where: [line for line in told[where] if line.startswith(f"released at {unit},")] for where in (who, other)}
            why = [f"the {where} has no unit {built}" for where in places if not places[where]]
            if not why and max(abs(places[who][0] - places[other][0]), abs(places[who][1] - places[other][1])) > 24:
                why.append(f"unit {built} stands at {places[who]} on the {who} and at {places[other]} on the {other}")
            why += [f"the {where}: {line}" for where in apart for line in apart[where] if not line.endswith("carried 0")]
            why += [f"the {where} did not log where the unit went" for where in apart if not apart[where]]
            results.append((f"what the {who}'s unit set down stands in the same place on both machines, on neither's unit", not why, why))
        # ---- the unit with a hardpoint
        for owner, (who, other) in enumerate((("host", "joiner"), ("joiner", "host"))):
            heir = _nearest(roster[HEIR], spots[owner][2 * len(pairs) + TALKERS + 3])
            became = [m.group(1) for line in logs[who] for m in [re.match(rf"{HEIR}: became at {heir}, mine true: old (\d+),", line)] if m]
            unit = became[0] if became else "?"
            told = {where: [line.split(": ", 1)[1] for line in logs[where] if re.match(rf"{HULL}: [a-z ]+ at {unit}, ", line)] for where in (who, other)}
            begun = [m.group(1) for line in told[who] for m in [re.match(rf"built at {unit}, mine true: turret unit (\d+) ", line)] if m]
            built = begun[0] if begun else "?"
            for where in (who, other):              # what the unit that took its place says, under its own number
                told[where] += [line.split(": ", 1)[1] for line in logs[where] if re.match(rf"{HEIR}: [a-z ]+ at {heir}, ", line)]
            want = {who: [f"told at {unit}, mine true: made {unit} by {unit}", f"builds at {unit}, mine true: true", f"built at {unit}, mine true: turret unit {built} {BUILT} extension, carried 1",
                          f"built at {heir}, mine true: turret unit {built} {BUILT} extension, carried 1",
                          f"became at {heir}, mine true: old {unit}, turret unit {built}, carried 1, whole true",
                          f"remove at {heir}, mine true: true", f"lost at {heir}, mine true: turret {BUILT}, carried 0"],
                    other: [f"told at {unit}, mine false: made {unit} by {unit}", f"builds at {unit}, mine false: false", f"built at {unit}, mine false: turret unit {built} {BUILT} extension, carried 1",
                            f"built at {heir}, mine false: turret unit {built} {BUILT} extension, carried 1",
                            f"became at {heir}, mine false: old {unit}, turret unit {built}, carried 1, whole true",
                            f"remove at {heir}, mine false: false {refusal}", f"lost at {heir}, mine false: turret {BUILT}, carried 0"]}
            why = [f"the {where} did not log `{line}`" for where in (who, other) for line in want[where] if line not in told[where]]
            why += [f"the {where} was told the unit that became another lost its turret" for where in (who, other)
                    if any(line.startswith(f"lost at {unit},") for line in told[where])]
            why += [f"the {where} still has unit {built}" for where in (who, other) if built != "?" and int(built) in scouts[where]]
            results.append((f"the {who}'s unit builds an extension on its hardpoint, becomes another type with it and takes it off; the {other} is told of each, and its copy can do none",
                            not why, why and why[:6] + [f"    {where}: {line}" for where in (who, other) for line in told[where]][:10]))
        for _, _, who in machines:
            stood = [line for line in logs[who] if re.match(rf"({SAME}|{LOOSE}): stands at ", line)]
            why = [f"    {line}" for line in stood if not line.endswith("on the archive's script")]
            if len(stood) != 4:
                why.insert(0, f"{len(stood)} of the 4 units said which file they run")
            results.append((f"the {who} runs the archive's script where a loose file has the same name", not why, why))
        refused = any(line == "no reload in a network game" for line in logs["host"])
        results.append(("`+units reload` is refused in a network game", refused, [] if refused else ["the host's log does not say so"]))
        errors = [f"the {who}: {line}" for _, _, who in machines for line in logs[who]
                  if re.search(FAULT, line) and "TALK" not in line]
        results.append(("no script fails on either machine", not errors, errors[:6]))
        results.append(agree(t, a, ""))
    finally:
        t.cli("quit", a.instance, check=False, timeout=120)     # the host first and cleanly: its recorder closes the recording
        for name in (a.instance, a.join):
            t.cli("stop", name, check=False, timeout=120)
        plat.reg_set(host, {RECORDER: {"autorec": 0}})
        restore()
        loose.unlink(missing_ok=True)
    return results


def library(t, a, dll, out, live) -> list:
    """A game of the two machines whose shared Lua file differs. [(name, passed, [why])]."""
    from tadrdrive import core
    host, join = core.Inst(a.instance), core.Inst(a.join)
    files = live.get("files")
    if not files:
        return [("a game where an included Lua file differs", False, ["the network game's files were not made"])]
    changed = dict(files)
    changed[f"scripts\\{INCLUDE}"] += b"-- a byte more on this machine\n"
    (host.gamedir / ARCHIVE).write_bytes(_archive(t, files))
    (join.gamedir / ARCHIVE).write_bytes(_archive(t, changed))
    restore = _lend_both(host, join, dll)
    results = []
    try:
        if not _start(t, a, out, results):
            return results
        results.clear()
        with_lua = {path.split("\\")[1].split(".")[0].upper() for path in files if path.startswith("scripts\\") and path.endswith(".lua")} - {INCLUDE.split(".")[0].upper()}
        cob_alone = {path.split("\\")[1].split(".")[0].upper() for path in files if path.startswith("units\\")} - with_lua
        why = []
        for name, who in ((a.instance, "host"), (a.join, "joiner")):
            known = set(_types(t, name))
            if known & with_lua:
                why.append(f"the {who} has {', '.join(sorted(known & with_lua)[:6])}")
            if cob_alone - known:
                why.append(f"the {who} lacks {', '.join(sorted(cob_alone - known)[:6])}, which have no Lua script")
        results.append((f"where a Lua file the scripts include differs on one machine, the game leaves all {len(with_lua)} types with a Lua script out on both, "
                        f"and keeps the {len(cob_alone)} with a .cob alone", not why, why))
    finally:
        for name in (a.instance, a.join):
            t.cli("stop", name, check=False, timeout=120)
        restore()
    return results


def clean(t, a):
    """Takes the step's archive out of both game folders."""
    from tadrdrive import core
    for name in (a.instance, a.join):
        (core.Inst(name).gamedir / ARCHIVE).unlink(missing_ok=True)


def replayer_of(a):
    """The folder of TA Forever's replayer.exe: the one named, or where its Linux client keeps it."""
    folder = Path(a.replayer).expanduser() if a.replayer else Path.home() / ".local/opt/ta-forever/natives/bin"
    return folder if (folder / "replayer.exe").is_file() else None


def replay(t, a, dll, pairs, out, live) -> list:
    """Plays the host's recording of step()'s game on the second instance. [(name, passed, [why])]."""
    from tadrdrive import core, netgame, plat
    from tadrdrive.cli import run_verb
    recording = next(iter(sorted(out.glob("*.tad"))), None)
    if not recording or not live.get("heard"):
        return [("the network game's recording is played", False, ["the host's recorder left no recording" if not recording else "the network game did not get as far as its messages"])]
    if recording.read_bytes()[:7] == b"TAFDEMO":
        return [("the network game's recording is played", None, [f"not played: {recording.name} is in the recorder's sealed format, which TA Forever's replayer.exe does not read"])]
    viewer = core.Inst(a.join)
    work = out / "replayer"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    for file in replayer_of(a).iterdir():
        if file.suffix.lower() in (".exe", ".dll") and file.is_file():
            shutil.copy(file, work / file.name)
    shutil.copy(recording, work / "game.tad")
    restore = _lend(viewer, dll)
    (viewer.gamedir / TRACE).unlink(missing_ok=True)
    results, served, setup = [], None, None
    try:
        setup = plat.NetSetup([viewer])
        run_verb("launch", a.join, "--headless", "--speed", "10", hold_fds=setup.fds())
        env = plat.env(viewer, viewer.run_state().get("display")) if hasattr(plat, "env") else None
        with open(work / "out.log", "w") as log:
            served = subprocess.Popen(([] if sys.platform == "win32" else ["wine"]) + ["replayer.exe", "--demourl", "file://" + (work / "game.tad").as_posix(),
                                      "--logfile", "replayer.log", "--loglevel", "5"], cwd=work, env=env, stdout=log, stderr=log, start_new_session=True)
        try:
            deadline = time.time() + 90         # it opens its game anew until it likes the players' numbers
            while "] LOBBY" not in ((work / "replayer.log").read_text(errors="replace") if (work / "replayer.log").exists() else "").rsplit("BEGIN LOG", 1)[-1]:
                if time.time() > deadline or served.poll() is not None:
                    raise netgame.Step("the replayer never opened its game: " + str(work / "replayer.log"))
                time.sleep(1)
            netgame.to_lobby(a.join)
            netgame.field(a.join, "NICKNAME", "WATCHER")
            # The replayer says it is version 3 of the game, and TA lets a player join its own version alone.
            at = int(re.search(r"0x([0-9A-Fa-f]{8})", t.cli("peek", a.join, "*0x511DE8+0x1:1")).group(1), 16)
            t.cli("pipe", a.join, "write_bytes", f"{at:08x}", "03")
            t.cli("ui", a.join, "click", "UPDATE", "--timeout", 10)
            deadline = time.time() + 40
            while not (netgame.shown(a.join, "listbox:GAMENAME").get("items") or []):
                if time.time() > deadline:
                    raise netgame.Step("the replayer's game is not listed")
                t.cli("ui", a.join, "click", "UPDATE", "--timeout", 10)
                time.sleep(2)
            t.cli("ui", a.join, "select", "listbox:GAMENAME", "#0")
            t.cli("ui", a.join, "click", "JOINGAME", "--timeout", 30)
            t.cli("ui", a.join, "wait", "--gui", "LOUNGE2", "--timeout", 30)
            time.sleep(3)
            t.cli("ui", a.join, "click", "SIDE0", "--timeout", 10)
            t.cli("ui", a.join, "click", "READY0", "--timeout", 10)
            deadline = time.time() + 120
            while json.loads(t.cli("status", a.join)).get("progress") != 3:
                if time.time() > deadline:
                    raise netgame.Step("the recording never started")
                time.sleep(1)
        except (netgame.Step, SystemExit) as e:
            return [("the network game's recording is played", False, [str(e)[-300:]])]
        t.cli("pipe", a.join, "script_trace", "start", TRACE)
        deadline = time.time() + 240
        while sum(line.endswith("TALK DONE") for line in t.log_lines(viewer)) < 2 * TALKERS and time.time() < deadline:
            time.sleep(1)
        time.sleep(2)
        t.cli("pipe", a.join, "script_trace", "stop")
        shutil.copy(viewer.gamedir / TRACE, out / "trace-replay.txt")
        logged = t.log_lines(viewer)
        (out / "log-replay.txt").write_text("\n".join(logged) + "\n")
        results.append(("the host's recording of the network game is played, with unit scripts switched on", True, []))
        for who in ("host", "joiner"):
            results.append(_twins(pairs, live["units"][who], out / "trace-replay.txt", who, "in the recording", True))
        heard = sorted(line.split(": ", 1)[1] for line in logged if line.startswith(TALK + ": ") and line.split(": ", 1)[1].startswith(SHARED))
        why = []
        if heard != live["heard"]:
            got, expected = set(heard), set(live["heard"])
            why = [f"{len(heard)} lines, {len(live['heard'])} in the game"]
            why += [f"    not heard: {line}" for line in sorted(expected - got)[:5]] + [f"    heard: {line}" for line in sorted(got - expected)[:5]]
        results.append((f"in the recording the units hear what they heard in the game: {len(heard)} lines of messages and shared values", not why, why))
        why = [f"the {who}'s never aimed" for who, unit in live["aims"]
               if not any(re.match(rf"{AIM}: aims at {unit}, weapon 1, mine false, with the included file", line) for line in logged)]
        results.append(("in the recording both armed units with no .cob aim", not why, why))
        errors = [line for line in logged if re.search(FAULT, line) and "TALK" not in line]
        results.append(("no script fails in the recording", not errors, errors[:6]))
    finally:
        t.cli("stop", a.join, check=False, timeout=120)
        if served and served.poll() is None:
            served.terminate()
        if setup:
            setup.close()
        restore()
    return results
