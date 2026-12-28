#!/usr/bin/env python3
"""Do stock units move the same with Lua unit scripts built in as without?

The Lua units' limits and steering are hooks in the engine's mover, which every unit passes
through. This builds tdraw.dll twice from this checkout, with the switches off and with them on,
plays the same short game under each, and compares what the game's stock units did: the script
trace of each, tick for tick (when the engine called StartMoving and StopMoving, and every piece
the walk scripts moved), and where each unit stood and how it faced at the end.

    python3 src/units/test/ingame/movecmp.py --instance NAME [--jobs 16] [--no-build]

Ten units, each with two moves that need a turn: a scout, a kbot, two tanks, a construction vehicle
and a hovercraft on land, a fighter and an air transport over it, two ships at sea. None of them has
a Lua script, so every difference is the hooks' own. An eleventh that stands still has one, which sets
a speed limit: the hooks go in with the first of those. About two minutes with the builds done; the first build of the copy without the switches takes as long as a whole build.

Exit status 0 when nothing differs. On a difference the game is played a third time, with the
switches on again, which tells a difference between the builds from one between two games.
"""
import argparse
import collections
import hashlib
import json
import sys
import time
from pathlib import Path

import abtest
from abtest import cli, core, die

LAND = ("ARMFAV", "ARMPW", "ARMSTUMP", "ARMBULL", "ARMCV", "ARMSH", "ARMFIG", "ARMATLAS")
SEA = ("ARMPT", "ARMROY")
MOVES = ((60, -200), (-40, -60))        # from where the unit is made: up the map and to the right, then back down and left
LIMITED, LIMITS = "ARMROCK", 'local script = Game.UnitScript{}\nfunction script:Create() self:SetSpeedLimit(1) end\n'
MOVER, HOOKED, STOCK = "0x43CCD3:1", 0xE9, 0x39       # the first of the mover's hooks: a jmp, or the engine's cmp
TICKS = 1500
TRACE = "movetrace.txt"


def play(inst, name, dll, map_name, out: Path, label):
    """One game under the DLL: {unit id: (type, its trace lines from the units' first tick, its end)}."""
    trace = inst.gamedir / TRACE
    trace.unlink(missing_ok=True)
    limits = next((f for f in inst.gamedir.iterdir() if f.is_dir() and f.name.lower() == "scripts"), inst.gamedir / "scripts") / f"{LIMITED}.lua"
    limits.parent.mkdir(exist_ok=True)
    limits.write_text(LIMITS)
    try:
        abtest.start_game(name, map_name, dll)
        commanders = [tuple(u["world"]) for u in abtest.roster(name)]
        ground = abtest.Ground(abtest.archive.Vfs(inst.gamedir, archive=inst.mod["archive"]), map_name)
        spots = abtest.Layout(ground, commanders).place([("room", 0, False)] * (len(LAND) + 1) + [(None, 0, True)] * len(SEA))
        units = [{"id": f"m{i}", "type": unit, "owner": 0, "pos": [x, y], "facing": 0, "fire": "hold", "stance": "hold",
                  "orders": [{"cmd": "move", "to": [x + dx, y + dy]} for dx, dy in MOVES]}
                 for i, (unit, (x, y)) in enumerate(zip(LAND + (LIMITED,) + SEA, spots))]
        del units[len(LAND)]["orders"]
        scenario = out / "scenario.json"
        scenario.write_text(json.dumps({
            "format": "ta-scenario/1", "description": "movecmp: stock units, two moves each", "on_error": "abort",
            "setup": {"clear_existing": False, "switches": {"noshake": True},
                      "players": [{"slot": 0, "controller": "human"}, {"slot": 1, "controller": "ai", "ai": "off"}]},
            "units": units}))
        cli("pipe", name, "script_trace", "start", TRACE)
        cli("scenario", "apply", name, scenario)
        first = abtest.game_tick(name)
        deadline = time.time() + 60 + TICKS / 10
        while abtest.game_tick(name) < first + TICKS:
            if time.time() > deadline:
                die(f"the game stands at tick {abtest.game_tick(name)}: see tadr-cli crash {name}")
            time.sleep(0.5)
        cli("keys", name, "pause")
        if abtest.peek(name, MOVER)[1] != (STOCK if label == "off" else HOOKED):
            die(f"{label}: the mover's hooks are {'in' if label == 'off' else 'not in'}: the comparison says nothing of them")
        cli("pipe", name, "script_trace", "stop")
        roster = abtest.roster(name)
    finally:
        cli("quit", name, check=False)
        limits.unlink(missing_ok=True)
    (out / f"{label}-trace.txt").write_bytes(trace.read_bytes())
    (out / f"{label}-roster.json").write_text(json.dumps(roster))
    mine = {u["engine_index"]: u for u in roster if u["owner"] == 0 and u["type"].upper() in LAND + SEA}
    if len(mine) != len(LAND + SEA):
        die(f"{label}: {len(mine)} of the {len(LAND + SEA)} units are in the game at its end")
    lines, start = collections.defaultdict(list), None
    for tick, unit, what in abtest.trace.lines(trace):
        if unit in mine and tick <= (start or tick) + TICKS - 60:       # the last ticks: the games do not stop on the same one
            start = start or tick
            lines[unit].append(f"{tick - start} {what}")
    return {i: (u["type"].upper(), lines[i], (u["world"], u.get("height"), u.get("heading"), u.get("health"))) for i, u in mine.items()}


def same(x, y) -> bool:
    """Two trace lines. A script the unit's .cob has not is named `-` by a build without Lua units
    and by the engine's name for it by one with them (CobInterpreter.cpp, Asked): the same call."""
    if x == y:
        return True
    p, q = x.split(), y.split()
    return len(p) == len(q) and p[1] in "QC" and "-" in (p[2], q[2]) and p[:2] + p[3:] == q[:2] + q[3:]


def differences(a, b) -> list:
    found = []
    for i in sorted(a):
        name, lines, end = a[i]
        _, other, other_end = b.get(i, (None, None, None))
        other = other or []
        if len(lines) != len(other) or not all(map(same, lines, other)):
            at = next((n for n, (x, y) in enumerate(zip(lines, other)) if not same(x, y)), min(len(lines), len(other)))
            found.append(f"{name}: line {at + 1} of {len(lines)} and {len(other or [])}: "
                         f"{lines[at] if at < len(lines) else '(none)'} | {other[at] if other and at < len(other) else '(none)'}")
        elif end != other_end:
            found.append(f"{name}: the same trace, but it ends at {end} and at {other_end}")
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--instance", required=True, help="an OTA instance of tadr-cli, not running")
    ap.add_argument("--map", help=f"default: the first of {', '.join(abtest.MAPS)} the game has")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--no-build", action="store_true", help="use the two DLLs as they were last built")
    a = ap.parse_args()
    inst = core.Inst(a.instance)
    if not inst.exists or inst.meta()["mod"] != "ota":
        die(f"{a.instance} is not an OTA instance: make one with tadr-cli create")
    if json.loads(cli("status", a.instance))["running"]:
        die(f"{a.instance} is running: quit it first (tadr-cli quit {a.instance})")
    key = hashlib.sha1(str(abtest.TADR).encode()).hexdigest()[:10]
    copies = {"on": (Path(inst.dir).parent.parent / "abtest-src" / key, (abtest.SWITCH, abtest.MORE_WEAPONS)),
              "off": (Path(inst.dir).parent.parent / "abtest-src-off" / key, ())}
    for label, (copy, switches) in copies.items():
        if not a.no_build:
            abtest.build(copy, "ota", a.jobs, switches)
        if not abtest.dll_of(copy, "ota").is_file():
            die(f"no {abtest.dll_of(copy, 'ota')}: run without --no-build")
    vfs = abtest.archive.Vfs(inst.gamedir, archive=inst.mod["archive"])
    map_name = a.map or next((m for m in abtest.MAPS if vfs.open(f"maps/{m}.tnt")), None)
    if not map_name or map_name != abtest.MAPS[0] and not a.map:
        die(f"the game has no {abtest.MAPS[0]}: give --map with land and deep water")
    out = inst.dir / "movecmp"
    out.mkdir(exist_ok=True)
    began = time.time()
    games = {label: play(inst, a.instance, abtest.dll_of(copy, "ota"), map_name, out, label) for label, (copy, _) in copies.items()}
    found = differences(games["on"], games["off"])
    for name, lines, end in games["on"].values():
        print(f"  {name:9} {len(lines):5} lines, ends at {end[0]}")
    if found:
        again = play(inst, a.instance, abtest.dll_of(copies["on"][0], "ota"), map_name, out, "on-again")
        twice = differences(games["on"], again)
        print("\n".join(f"DIFFERS {line}" for line in found))
        print("movecmp: " + ("two games with the switches on differ too: the game is not the same twice, and this tells nothing of the hooks"
                             if twice else "two games with the switches on are the same: the difference is the builds'"))
    print(f"movecmp: {len(games['on'])} stock units, {TICKS} ticks: {len(found)} differ between the switches off and on, "
          f"in {time.time() - began:.0f} s; the traces are in {out}")
    sys.exit(1 if found else 0)


if __name__ == "__main__":
    main()
