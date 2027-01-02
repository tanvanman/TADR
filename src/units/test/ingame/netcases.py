"""The netcases step of abtest.py: every A/B case once more, in a game of two machines.

A case's COB unit and its Lua twin belong to one machine, the cases by turns to the host and to the
joiner; what stands against them belongs to the other machine, as in a real game. Both machines
trace both units. On the owner's the pair must agree as in the first game. On the other one, where
both are copies that its engine drives by what the owner's sends, the Lua copy must do what the COB
copy does.

What a network game's scenario cannot say is said another way: where a unit faces and its fire state
by its .fbi (BuildAngle, which the create draws the heading's part of chance from, 0x485BD6, and
StandingFireOrder), its health by its .fbi or by a write on its owner's machine, which sends it on
as it does any health, and the units and orders of each machine by that machine, every order of a
pair in one tick for both twins.

abtest.py passes itself as `t`, for its helpers.
"""
import json
import re
import shutil
import time

import network
import trace

ARCHIVE = network.ARCHIVE
TRACE = "abtrace-netcases.txt"
HEALTH = 0x108                      # UnitStruct::Health, a short
# What stands beside the units, as types of their own: they hold their fire until they are told.
STURDY, WEAK, TOWER, STUNNER, BANK = "ZN901", "ZN902", "ZN903", "ZN904", "ZN905"
NEAR = (56, 0)                      # what is repaired stands in reach: a builder that drives up to it stops where it happens to
LATE = ("hit", "die", "stun")       # the enemy is told to shoot once it sees the unit


def beside_types(t, types):
    """The types that stand beside a step's units."""
    stock = lambda name, base, **settings: types.make(name, base, types.stock(f"scripts/{base}.cob"), label=f"net {base}", settings=dict(settings, BuildAngle="0"))
    # ShootMe: a weapon picks a target by itself among these only, the `shootall` switch being one machine's.
    stock(STURDY, t.STURDY, ShootMe="1")
    stock(WEAK, t.WEAK, ShootMe="1", MaxDamage="32")        # 3 % of its health, which the first game gives it
    stock(TOWER, t.TOWER, StandingFireOrder="0")
    stock(STUNNER, t.STUNNER, StandingFireOrder="0", StandingMoveOrder="0")
    stock(BANK, t.STURDY, EnergyStorage=str(t.STORE), MetalStorage=str(t.STORE), EnergyMake="30000", MetalMake="1000")


def make(t, types, cases, ported, out, cob_twins=False):
    """Writes the step's types into out/netcases. Returns [(case, COB type, Lua type)]."""
    folders = types.units, types.scripts, types.guis, types.download
    types.units, types.scripts, types.guis, types.download = (out / "netcases" / name for name in network.FOLDERS)
    for folder in (types.units, types.scripts, types.guis, types.download):
        folder.mkdir(parents=True)
    pairs = []
    try:
        for i, case in enumerate(cases):
            cob, lua = ported(case)
            on_cob, on_lua = f"ZN{100 + i}C", f"ZN{100 + i}L"
            held = {"StandingFireOrder": "2" if case.fire == "at_will" else "0", "StandingMoveOrder": "0", "BuildAngle": "0"}
            settings = {**held, **(case.settings or {})}
            types.make(on_cob, case.base, cob, label=f"{case.name} COB", settings=settings)
            types.make(on_lua, case.base, cob, None if cob_twins else lua, label=f"{case.name} Lua", settings=settings)
            pairs.append((case, on_cob, on_lua))
        beside_types(t, types)
    finally:
        types.units, types.scripts, types.guis, types.download = folders
    return pairs


class Wire:
    """A scenario for one machine, as the DLL reads it: units, and orders all given in the tick they are made."""

    def __init__(self):
        self.units, self.orders, self.ids, self.rich = [], [], {}, False

    def unit(self, unit_id, unit_type, x, y):
        self.ids[unit_id] = len(self.units)
        self.units.append(f"unit {len(self.units)} {unit_type} 0 {x} {y} - - - - - - - -")

    def order(self, who, what, target):
        self.orders.append(f"order {who} {what} {target}")

    def apply(self, name):
        from tadrdrive import core, scenario
        store = ["player 0 metal=1000000 energy=1000000"] if self.rich else []
        lines = ["# scenario wire v1", f"v1 seed=0 clear=0 onerror=skip units={len(self.units)} feats=0", "sw noshake=1", *store, *self.units, *self.orders, "end"]
        got = scenario._scn_apply(core.Inst(name), "\n".join(lines) + "\n")
        return [str(e) for e in got.get("errors") or []]


def _index(roster, unit_type, spot):
    """The engine's number of the unit of a type nearest to a spot: the same on both machines."""
    found = [u for u in roster if u["type"].upper() == unit_type]
    return min(found, key=lambda u: (u["world"][0] - spot[0]) ** 2 + (u["world"][1] - spot[1]) ** 2)["engine_index"] if found else None


def _wound(t, name, wounds):
    """Writes units' health on their owner's machine: [(engine number, per cent of the type's)]."""
    from tadrdrive import core
    first, pipe = t.peek(name, t.UNITS)[1], core.Pipe(core.Inst(name))
    for index, part in wounds:
        at = first + t.UNIT_SIZE * index + HEALTH
        full = t.peek(name, f"0x{at:X}:2")[1]
        pipe.ask(f"write_bytes {at:08x} {max(1, full * part // 100).to_bytes(2, 'little').hex()}")


def _paused(t, names, on):
    """The host pauses or resumes the game, and each machine has it so."""
    t.cli("keys", names["host"], "pause")
    for _ in range(50):
        if all(t.peek(name, t.PAUSED)[1] == int(on) for name in names.values()):
            return True
        time.sleep(0.1)
    return False


def _in_order(cob, lua, ticks, homes):
    """Two copies, each line by what it says and not by when: the script's own lines and the engine's
    starts must come as often and in the same order, each kind by itself, and each piece must go
    through the same positions in the same order. The engine brings two copies their owner's news
    at ticks of their own, so what one does in a tick the other may do over two.
    homes: the two units' lines on their owner's machine. What the engine tells of the one unit alone,
    such as the health it died with, need only be what each one's owner was told."""
    def sorts(events):
        kinds = {}
        for _, text in trace.relative(events, ticks):
            if text[0] in "QR":             # asked as often as the copy's own clock has it
                continue
            key = " ".join(text.split()[:2])
            kinds.setdefault(key, []).append(text)
        return kinds

    a, b = sorts(cob), sorts(lua)
    told = [{text for _, text in home} for home in homes]
    questions = [{text.split()[1] for _, text in trace.relative(events, ticks) if text[0] == "Q"} for events in (cob, lua)]
    if questions[0] ^ questions[1]:
        return f"asked of one copy alone: {', '.join(sorted(questions[0] ^ questions[1]))}"
    for key in sorted(set(a) | set(b)):
        x, y = a.get(key, []), b.get(key, [])
        n = min(len(x), len(y))
        slack = 2 if key[0] == "C" else 4                       # the compared time ends a little apart for each
        if key[0] == "C" and x[:n] != y[:n] and all(line in told[0] for line in x) and all(line in told[1] for line in y):
            x, y = [key] * len(x), [key] * len(y)
        if x[:n] != y[:n] or abs(len(x) - len(y)) > slack or not n:
            i = next((i for i in range(n) if x[i] != y[i]), n)
            return f"{key}: {len(x)} and {len(y)} lines; line {i + 1}: COB {x[i] if i < len(x) else 'nothing more'}, Lua {y[i] if i < len(y) else 'nothing more'}"
    return None


REST = 3            # ticks: a piece that stays for as long is where the script left it, not passing by
ENDS = 30           # ticks: the compared time ends as much as this apart for two copies


def _places(events, ticks):
    """({(piece, axis): the values it had, in order}, the same of those it came to rest at). An angle the
    engine gave with a start (the heading to build at, another for a builder that stopped a step
    further) is "given". What is not over ENDS before the compared time is no rest yet."""
    given, had, rested, since = set(), {}, {}, {}
    lines = trace.relative(events, ticks)
    end = (lines[-1][0] if ticks is None else min(ticks, lines[-1][0])) - ENDS

    def left(axis, at):
        if min(at, end) - since[axis] >= REST:
            rested.setdefault(axis, []).append(had[axis][-1])

    for at, text in lines:
        words = text.split()
        if words[0] == "C":
            given |= {word for word in words[3:] if word != "0"}
        elif words[0] == "P":
            for i, value in enumerate(words[2:]):
                axis, value = (words[1], i), "given" if 3 <= i < 6 and value in given else value
                if had.get(axis, [None])[-1] != value:
                    if axis in since:
                        left(axis, at)
                    had.setdefault(axis, []).append(value)
                    since[axis] = at
    for axis in since:
        left(axis, end)
    return had, rested


def _missed(rests, places) -> list:
    """The places one copy rested at that the other did not come through, taken in order."""
    at, out = 0, []
    for value in rests:
        if value in places[at:]:
            at = places.index(value, at)
        else:
            out.append(value)
    return out


def _same_rests(cob, lua, ticks):
    """Two copies whose engine told them their news at ticks of their own, or not at all when it was
    over in two: wherever a piece of one comes to rest, the other's comes through too, axis by axis and
    in the same order. A start that only one of them had may leave one place more. What differs, or nothing."""
    def starts(events):
        out = {}
        for _, text in trace.relative(events, ticks):
            if text[0] == "C":
                out[text.split()[1]] = out.get(text.split()[1], 0) + 1
        return out

    a, b = starts(cob), starts(lua)
    extra = sum(abs(a.get(name, 0) - b.get(name, 0)) for name in set(a) | set(b) if name in MOVES)
    for name in sorted(set(a) | set(b)):
        if name not in MOVES and (abs(a.get(name, 0) - b.get(name, 0)) > 2 or not a.get(name) or not b.get(name)):
            return f"C {name}: {a.get(name, 0)} and {b.get(name, 0)} lines"
    (had_cob, at_cob), (had_lua, at_lua) = _places(cob, ticks), _places(lua, ticks)
    for axis in sorted(set(had_cob) | set(had_lua)):
        for who, rests, other, places in (("COB", at_cob, "Lua", had_lua), ("Lua", at_lua, "COB", had_cob)):
            missed = _missed(rests.get(axis, []), places.get(axis, []))
            if len(missed) > extra:
                return f"piece {axis[0]}, {'x y z rx ry rz flags'.split()[axis[1]]}: {who} rests at {' '.join(missed[:6])}, where {other} does not come"
    return None


# What the engine tells a copy of its movement, as its own clock finds it between two messages.
MOVES = ("StartMoving", "StopMoving", "MoveRate1", "MoveRate2", "MoveRate3", "setSFXoccupy")


def from_afar(case, cob, lua, homes):
    """(how the two copies agree, None) or (None, why not)."""
    options = dict(without=case.without, any_order=case.any_order)
    got = trace.compare(cob, lua, case.ticks, case.by_start, case.loose, scanned=case.fire == "at_will", **options)
    if got["same"] and got["lines"][0]:
        return "tick for tick", None
    if not case.loose and trace.compare(cob, lua, case.ticks, by_start=True, **options)["same"] or network._copies_agree(cob, lua, case.ticks):
        return "counted from the engine's starts", None
    why = _in_order(cob, lua, case.ticks, homes)
    if not why:
        return "in the same order", None
    rests = _same_rests(cob, lua, case.ticks)
    return (None, f"{why}; {rests}") if rests else ("through the same places", None)


def step(t, a, dll, types, ground, pairs, out) -> list:
    """[(name, passed, [why])]."""
    from tadrdrive import core
    host, join = core.Inst(a.instance), core.Inst(a.join)
    theirs = t.Types(join.gamedir, join.mod["archive"])     # takes an earlier run's types away there
    theirs.vfs.close()
    files = network._pack(t, types, out, "netcases")
    for inst in (host, join):
        (inst.gamedir / ARCHIVE).write_bytes(network._archive(t, files))
        (inst.gamedir / TRACE).unlink(missing_ok=True)
        (inst.dir / "catalogue.json").unlink(missing_ok=True)
    restore = network._lend(host, dll), network._lend(join, dll)
    results = []
    try:
        if not network._start(t, a, out, results):
            return results
        results.clear()
        names = {"host": a.instance, "joiner": a.join}
        sides = ("host", "joiner")
        commanders = [tuple(u["world"]) for u in t.roster(a.instance)]
        wanted = [(case.stimulus, max(case.reach, t.TOWER_REACH if case.stimulus in (*LATE, "move", "room", "sky") else 0), case.sea)
                  for case, _, _ in pairs for _ in range(2)]
        spots = t.Layout(ground, commanders).place(wanted + [(None, 0, False)] * 2)
        units = []                  # (case, type, spot, whose, the other's)
        for i, (case, on_cob, on_lua) in enumerate(pairs):
            owner, other = sides[i % 2], sides[1 - i % 2]
            units += [(case, on_cob, spots[2 * i], owner, other), (case, on_lua, spots[2 * i + 1], owner, other)]

        # ---- first what stands beside the units, each on its own machine
        beside = {who: Wire() for who in sides}
        for who, spot in zip(sides, spots[-2:]):
            beside[who].unit("bank", BANK, *spot)
        friends = {"repair": t.FRAME, "load": t.PASSENGER, "pad": t.FLYER, "ride": t.FERRY}
        foes = {"attack": STURDY, "weak": WEAK, "hit": TOWER, "die": TOWER, "stun": STUNNER}
        next_to = {}                # unit type -> (the type beside it, its spot)
        for case, unit_type, (x, y), owner, other in units:
            if case.stimulus in friends:
                away = NEAR if case.stimulus == "repair" else t.FRIEND
                kind, spot, whose = friends[case.stimulus], (x + away[0], y + away[1]), owner
            elif case.stimulus in foes:
                kind, spot, whose = foes[case.stimulus], (x + t.ENEMY[0], y + t.ENEMY[1]), other
            else:
                continue
            beside[whose].unit(unit_type, kind, *spot)
            next_to[unit_type] = kind, spot
        errors = [f"{who}: {e}" for who in sides for e in beside[who].apply(names[who])]
        expected = sum(len(beside[who].units) for who in sides)
        kinds = {kind for kind, _ in next_to.values()} | {BANK}
        deadline = time.time() + 60
        while time.time() < deadline:               # until each machine has the other's too
            seen = {who: t.roster(names[who]) for who in sides}
            if all(sum(u["type"].upper() in kinds for u in seen[who]) >= expected for who in sides):
                break
            time.sleep(0.5)
        number = {unit_type: _index(seen["host"], kind, spot) for unit_type, (kind, spot) in next_to.items()}
        for who in sides:
            _wound(t, names[who], [(number[unit_type], 50 if case.stimulus == "repair" else 20) for case, unit_type, _, owner, _ in units
                                   if owner == who and case.stimulus in ("repair", "pad") and number[unit_type] is not None])

        # ---- then the units, with their orders in the same tick
        for who in sides:
            t.cli("pipe", names[who], "script_trace", "start", TRACE)
        first = t.game_tick(a.instance)
        for who in sides:
            wire = Wire()
            wire.rich = True
            for case, unit_type, (x, y), owner, _ in units:
                if owner != who:
                    continue
                wire.unit(unit_type, unit_type, x, y)
                me = wire.ids[unit_type]
                if case.stimulus == "move":
                    wire.order(me, "move", f"pos {x + 160} {y + 64}")
                elif case.stimulus in ("attack", "weak", "repair", "load") and number[unit_type] is not None:
                    wire.order(me, "attack" if case.stimulus == "weak" else case.stimulus, f"unit @{number[unit_type]}:{next_to[unit_type][0]}")
                elif case.stimulus == "ride" and number[unit_type] is not None:
                    wire.order(f"@{number[unit_type]}:{t.FERRY}", "load", f"unit {me}")
            errors += [f"{who}: {e}" for e in wire.apply(names[who])]
        mine = {unit_type for _, unit_type, _, _, _ in units}
        deadline = time.time() + 60
        while time.time() < deadline:
            seen = {who: {u["type"].upper(): u["engine_index"] for u in t.roster(names[who]) if u["type"].upper() in mine} for who in sides}
            if all(len(seen[who]) == len(mine) for who in sides):
                break
            time.sleep(0.5)
        short = [f"the {who} has {len(seen[who])} of the {len(mine)} units: not {', '.join(sorted(mine - set(seen[who]))[:6])}" for who in sides if len(seen[who]) < len(mine)]
        results.append((f"both machines have the {len(mine)} units of the {len(pairs)} cases, and every order is taken", not short and not errors, short + errors[:8]))
        # Hurt, and shot at, each pair in one tick.
        if not _paused(t, names, True):
            results.append(("the network game pauses on both machines", False, []))
        for who in sides:
            _wound(t, names[who], [(seen[who][unit_type], 5 if case.stimulus == "die" else 60) for case, unit_type, _, owner, _ in units
                                   if owner == who and case.stimulus in ("die", "hurt") and unit_type in seen[who]])
            wire = Wire()
            for case, unit_type, _, _, other in units:
                if other == who and case.stimulus in LATE and unit_type in seen[who] and number[unit_type] is not None:
                    wire.order(f"@{number[unit_type]}:{next_to[unit_type][0]}", "attack", f"unit @{seen[who][unit_type]}:{unit_type}")
            if wire.orders:
                why = wire.apply(names[who])
                results += [(f"the {who}'s towers take their orders", False, why[:4])] if why else []
        _paused(t, names, False)
        where = {unit_type: spot for _, unit_type, spot, _, _ in units}
        acts = {who: [(unit_type, unit_type, case.then) for case, unit_type, _, owner, _ in units if case.then and owner == who] for who in sides}
        last = first + max([case.ticks for case, _, _ in pairs] + [60]) + 240
        deadline = time.time() + 240
        acted = not any(acts.values())
        while t.game_tick(a.instance) < last or not acted:
            if time.time() > deadline:
                results.append(("the network game goes on to the end", False, [f"it stands at tick {t.game_tick(a.instance)}, short of {last}"]))
                break
            if not acted and t.game_tick(a.instance) >= first + t.SECOND_ACT:
                acted = True
                wrong = [] if _paused(t, names, True) else ["the game did not pause for the second orders"]
                for who in sides:
                    wrong += [f"{who}: {e}" for e in (t.second_act(names[who], acts[who], where, paused=True) if acts[who] else [])]
                _paused(t, names, False)
                results.append(("the second orders are given, each on its unit's machine", not wrong, wrong[:8]))
            time.sleep(0.5)
        traced, logs = {}, {}
        for who in sides:
            inst = core.Inst(names[who])
            t.cli("pipe", names[who], "script_trace", "stop")
            shutil.copy(inst.gamedir / TRACE, out / f"trace-netcases-{who}.txt")
            logs[who] = t.log_lines(inst)
            (out / f"log-netcases-{who}.txt").write_text("\n".join(logs[who]) + "\n")
            traced[who] = trace.read(out / f"trace-netcases-{who}.txt")

        # ---- each pair where it is owned, and from the other machine
        report, covered = [], {"ab": set()}
        bad = {"own": [], "afar": []}
        hows = {}
        for i, (case, on_cob, on_lua) in enumerate(pairs):
            owner, other = sides[i % 2], sides[1 - i % 2]
            line = f"{case.name:20} of the {owner:6}"
            unit = {(who, kind): traced[who].get(kind, []) for who in sides for kind in (on_cob, on_lua)}
            if not all(unit.values()):
                why = "a unit left no line in the trace of the " + " and the ".join(sorted({who for (who, _), lines in unit.items() if not lines}))
                bad["afar"].append(f"{case.name}: {why}")
                report.append(f"FAIL {line}: {why}")
                continue
            got = trace.compare(unit[owner, on_cob], unit[owner, on_lua], case.ticks, case.by_start, case.loose, scanned=case.fire == "at_will",
                                without=case.without, any_order=case.any_order)
            homes = unit[owner, on_cob], unit[owner, on_lua]
            at_home = None if got["same"] or case.differs else from_afar(case, *homes, homes)[1]
            if at_home:
                bad["own"].append(f"{case.name}: {at_home}")
            how, why = from_afar(case, unit[other, on_cob], unit[other, on_lua], homes)
            if case.differs:
                how, why = "differs, as on record", None
            never = [n for n in case.expect if any(n in trace.asked(unit[owner, kind]) and n not in trace.asked(unit[other, kind]) for kind in (on_cob, on_lua))]
            unseen = [n for n in case.expect if any(n not in trace.asked(unit[owner, kind]) for kind in (on_cob, on_lua))]
            if unseen:
                bad["own"].append(f"{case.name}: the engine never started or asked {', '.join(unseen)}")
            if why:
                bad["afar"].append(f"{case.name}, a unit of the {owner}'s: {why}")
            else:
                hows[how] = hows.get(how, 0) + 1
                covered["ab"].add(case.name)
            report.append(f"{'FAIL' if why or at_home or unseen else 'ok':4} {line}: {how or why}"
                          + (f"; at home: {at_home}" if at_home else "") + (f"; never at home: {', '.join(unseen)}" if unseen else "")
                          + (f"; never on the copies: {', '.join(never)}" if never else ""))
        (out / "netcases.txt").write_text("\n".join(report) + "\n")
        results.append((f"on the machine that owns them {len(pairs)} Lua units do as their COB twins, with the other player's units against them", not bad["own"], bad["own"][:12]))
        results.append((f"on the other machine the {len(pairs)} Lua copies do as the COB copies: " + ", ".join(f"{n} {how}" for how, n in sorted(hows.items(), key=lambda kv: -kv[1])),
                        not bad["afar"], bad["afar"][:40]))
        faults = [f"the {who}: {line}" for who in sides for line in logs[who] if re.search(r"\.lua failed|\.lua:\d+:|stopped|error", line)]
        results.append(("no case's script fails on either machine", not faults, faults[:6]))
        agree = t.run_cli("mp", "check", a.instance, timeout=300)
        results.append(("the two machines agree on every unit of the cases", agree.returncode == 0,
                        [] if agree.returncode == 0 else (agree.stdout + agree.stderr).strip().splitlines()[-3:]))
        (out / "netcases.json").write_text(json.dumps({"passed": sorted(covered["ab"])}))
    finally:
        for name in (a.instance, a.join):
            t.cli("stop", name, check=False, timeout=120)
        for back in restore:
            back()
    return results
