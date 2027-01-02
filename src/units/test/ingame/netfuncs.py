"""The netfuncs step of abtest.py: every Lua function, field and callback, used on one machine and
checked on the other.

Each file of net/funcs/ is a probe: a unit script that uses some functions where its unit is owned
and, by a message to itself, has both machines write down what they then see. Each machine owns one
unit of every probe, so every function is tried from the host to the joiner and back. A probe's
first comment lines say what the two are to have written:

  -- carrier: ARMSTUMP          the stock unit it is made from (the default)
  -- set: Builder=1             lines of its unit file to change or add
  -- builds: @BIRD@ ARMFAV      its build list
  -- menus: ARMSY               the stock unit whose build menu it has
  -- part: BIRD ARMBRAWL gun.lua BuildTime=300
                                another type, with net/funcs/parts/gun.lua (`-`: its stock .cob alone; `none`: no
                                script file, for a form of the unit)
  -- whole: no                  its unit is made by the scenario and not by self:Become. The other machine
                                has such a unit as a frame for up to a minute, on which nothing can stand
  -- room: sky                  the room abtest.py's Layout gives it, as a case's stimulus (`attack`)
  -- reach: 300                 as a case's
  -- beside: other TOWER 160 -96 shoots @GUN@
                                a unit of this machine's (`mine`) or the other one's: a type of
                                netcases.py or a stock one, where from the unit, its health in per
                                cent (`health=20`), and whom it is told to shoot once that is finished
  -- then: queue ARMPT          a second order given on its owner's machine (abtest.py's second_act)
  -- bar KEY: off @GUN@ -> names
                                once the copy has written KEY, the other machine's screen shows a whole
                                health bar under that type, or none (`off`): the game draws the bars of the
                                player it watches, so the test has it watch the unit's for that moment
  -- remake KEY: @BIRD@         once the copy has written KEY, the other machine's engine destroys its copy of
                                the unit of that type and makes it again, as it does by itself now and then:
                                the test gives the copy another type's number, which the owner's next 0x2C
                                about it puts right that way (0x48B443..0x48B497)
  -- lose KEY: KEY2 09          from when the copy has written KEY until it has written KEY2, the other machine
                                loses every message 0x09 (a unit is made; 0A: one is taken aboard or let go):
                                the game takes one only while bit 2 of its flags is set (0x454775). Of every
                                probe's units: so late, when no other one has any, and each at its own time
  -- seconds: 20                how long it takes at most
  -- refused: self:GoTo self:Halt
                                the copy calls these, and is told that another machine decides
  -- see KEY: TEXT -> names     both machines write TEXT under KEY
  -- see KEY: same 5 -> names   both write the same, a number within 5 of the other's (0 if not given)
  -- see KEY: own TEXT | copy TEXT -> names
                                each its own; `-` for nothing at all, `*` for anything

The names after the arrow are what the line proves of the Lua interface: `self:Turn`, `unit:GoTo`,
`weapon:CanHit`, `Game.Units`, `.health` (a unit's field), `player.name`, `weapon.target`, `script:Aim`,
`filter.near`, `hardpoint.fights`.

gate() then holds them against the lists in src/units/host.c and the guide. What the game passes
from one machine to the other is listed there, so a function that is added and not probed fails the
run, and so does one that the owner decides and no probe has seen refused on a copy.
"""
import json
import re
import shutil
import time

import netcases
import network
import trace

HERE = network.HERE
ROOT = HERE.parents[3]              # the repository
LIBRARY = "znprobe.lua"
REASON = "another machine decides for this unit"
KINDS = {"STURDY": netcases.STURDY, "WEAK": netcases.WEAK, "TOWER": netcases.TOWER, "STUNNER": netcases.STUNNER}
TYPE = 0xA6                         # UnitStruct::UnitID, a short
FLAGS = 0x512BC0                    # when the game takes each message, a dword for each first byte; bit 2: in play
UNIT_LIMIT = 300                    # a machine sends one of its units whole each tick, by turns: ten seconds for all of them
OPTIONS = "*0x511DE8+0x37F06:1"     # GameOptionMask: bit 0 draws the units' health bars
SIGHT = "*0x511DE8+0x14281:1"       # LosType: 0 shows the units that are out of sight too, and their bars
WATCHED = "*0x511DE8+0x2A43:1"      # LOS_Sight_PlayerID: whose units' labels the screen shows
LINE = re.compile(r"(ZN3\d\d)[CPQRS]?: NET (\S+) (own|copy) ?(.*)$")

# Decided where the unit is owned: each must be seen to work on the other machine, and be refused on a copy.
DECIDED = {"self:" + n for n in ("Send SetShared Become Build Attach Detach Remove SetSpeedLimit SetTurnLimit SetAltitude "
                                 "GoTo Attack Guard Patrol Halt Land TakeOff").split()} | {
    "unit:" + n for n in "SetBuildSpeed SetTargetable SetHealthBar GoTo Attack Guard Patrol Halt Dock Repair Reclaim".split()} | {
    "weapon:SetTarget", "weapon:ClearTarget"}
# Called on the owner's machine alone: a probe must see that, and that the copy's is never called.
HOME = {"script:" + n for n in "OrderChanged UnitIdle UnitRepaired ChooseTarget CanFire ChooseHardpoint CanCallIn".split()}
# What no network game comes to.
ELSEWHERE = {"script:Loaded": "a network game is neither saved nor loaded",
             "script:Reloaded": "a network game's scripts are not read again: they come from the archives",
             "hardpoint.commands": "it can be written down and not changed"}
# The callbacks the engine starts on the owner's machine alone, a .cob's functions of the kind as well.
OWNERS = {"script:Pickup", "script:Drop", "script:StopTransport", "script:TargetLost"}


class Probe:
    def __init__(self, index, path):
        self.name, self.type = path.stem, f"ZN3{index:02d}"
        text = path.read_text(encoding="utf-8")
        parts = re.findall(r"(?m)^-- part: *(\w+) +(\w+) +(\S+)((?: +\w+=\S+)*) *$", text)
        names = {word: f"{self.type}{'PQRS'[n]}" for n, (word, _, _, _) in enumerate(parts)}
        names.update(KINDS, SELF=self.type)
        self.named = lambda t: re.sub(r"@(\w+)@", lambda m: names.get(m.group(1), m.group(0)), t)
        self.text = text = self.named(text)
        head = dict(re.findall(r"(?m)^-- (carrier|whole|room|reach|seconds|sea): *(\S+)", text))
        lists = {key: words.split() for key, words in re.findall(r"(?m)^-- (set|builds|refused|menus): *(.+?) *$", text)}
        self.carrier, self.whole = head.get("carrier", "ARMSTUMP"), head.get("whole") != "no"
        self.room, self.reach, self.sea = head.get("room", "attack"), int(head.get("reach", 0)), head.get("sea") == "yes"
        self.seconds = int(head.get("seconds", 20))
        self.settings = dict(word.split("=", 1) for word in lists.get("set", ()))
        self.builds, self.refused, self.menus = lists.get("builds", ()), lists.get("refused", ()), lists.get("menus", [None])[0]
        self.parts = [(names[word], base, file, dict(pair.split("=", 1) for pair in more.split())) for word, base, file, more in parts]
        self.beside = []
        for whose, kind, x, y, more in re.findall(r"(?m)^-- beside: *(mine|other) +(\w+) +(-?\d+) +(-?\d+)(.*)$", text):
            health, shoots = re.search(r"health=(\d+)", more), re.search(r"shoots +(\w+)", more)
            self.beside.append((whose, KINDS.get(kind, kind), int(x), int(y), health and int(health.group(1)), shoots and shoots.group(1)))
        self.waits = 'self, "ready")' in text          # then what shoots at it or clicks on it does so once it has written that
        then = re.search(r"(?m)^-- then: *(\w+) +(\w+) *$", text)
        self.then = then and then.groups()
        self.bars = [(key, on, kind, proves.split()) for key, on, kind, proves in re.findall(r"(?m)^-- bar (\S+): *(on|off) +(\w+) *(?:-> *(.*?) *)?$", text)]
        self.remakes = re.findall(r"(?m)^-- remake (\S+): *(\w+) *$", text)
        self.losses = re.findall(r"(?m)^-- lose (\S+): *(\S+) +(0[9A]) *$", text)
        self.sees = []              # (key, what the owner writes, what the copy writes, the names it proves)
        for key, want, proves in re.findall(r"(?m)^-- see (\S+): *(.*?) *(?:-> *(.*?) *)?$", text):
            both = re.fullmatch(r"own (.*?) *\| *copy (.*)", want)
            self.sees.append((key, *(both.groups() if both else (want, want)), proves.split()))

    def spot(self):
        return self.room, self.reach, self.sea


def probes(only=()):
    made = [Probe(i, path) for i, path in enumerate(sorted((HERE / "net" / "funcs").glob("*.lua"))) if path.name != "probe.lua"]
    return [probe for probe in made if any(word in probe.name for word in only)] or made


SEED = '''local script = Game.UnitScript{}
function script:Create()
	self:Sleep(1)
	if self.mine then self:Become("%s") end
end
return script
'''


def make(t, types, out, only=()):
    """Writes the step's types into out/netfuncs. Returns the probes. only: words of their names, for some of them."""
    made = probes(only)
    with network.into(types, out, "netfuncs"):
        netcases.beside_types(t, types)
        for probe in made:
            own = {"StandingFireOrder": "0", "StandingMoveOrder": "0", "BuildAngle": "0", **probe.settings}
            cob = types.stock(f"scripts/{probe.carrier}.cob")
            types.make(probe.type, probe.carrier, cob, probe.text, label=f"probe {probe.name}", settings=own, builds=probe.builds, menus=probe.menus)
            if probe.whole:
                types.make(probe.type + "C", probe.carrier, cob, SEED % probe.type, label=f"seed {probe.name}", settings=own)
            for name, base, file, more in probe.parts:
                lua = probe.named((HERE / "net" / "funcs" / "parts" / file).read_text(encoding="utf-8")) if file not in ("-", "none") else None
                types.make(name, base, types.stock(f"scripts/{base}.cob") if file != "none" else None, lua, label=f"part {probe.name}", settings=more)
        (types.scripts / LIBRARY).write_text((HERE / "net" / "funcs" / "probe.lua").read_text(encoding="utf-8"), encoding="latin-1", newline="\n")
    return made


def _same(a, b, within) -> bool:
    x, y = a.split(), b.split()
    if len(x) != len(y):
        return False
    for one, other in zip(x, y):
        if one != other:
            try:
                if abs(float(one) - float(other)) > within:
                    return False
            except ValueError:
                return False
    return True


def judge(probe, own, copy) -> tuple:
    """([what is wrong], {what is proven}) of one unit: {key: [what was written]} on its owner's machine and on the other."""
    wrong, proven = [], set()
    for key, mine, theirs, names in probe.sees:
        a, b = own.get(key, [])[-1:], copy.get(key, [])[-1:]
        if mine.startswith("same") and mine == theirs:
            good = a and b and _same(a[0], b[0], float(mine[4:] or 0))
        else:
            fits = lambda want, got: not got if want == "-" else bool(got) and (want == "*" or got[0] == want)
            good = fits(mine, a) and fits(theirs, b)
        if good:
            proven |= set(names)
        else:
            wrong.append(f"{key}: the owner's machine has {a[0] if a else 'nothing'}, the other one {b[0] if b else 'nothing'}, and it is to be {mine if mine == theirs else f'{mine} and {theirs}'}")
    for name in probe.refused:
        got = copy.get("no." + name, [])[-1:]
        if got == ["false " + REASON]:
            proven.add(name + " refused")
        else:
            wrong.append(f"{name} on the copy gives {got[0] if got else 'nothing'}, and is to be refused")
    return wrong, proven


def _bar(t, out, names, other, probe, spot, key, on, kind) -> list:
    """Whether the screen of a machine shows a bar under the type on the other one's unit. What is wrong, if anything.
    The unit's own bar is to be there each time: without it the picture shows nothing of the other."""
    from tadrdrive import core
    network.paused(names, True)
    address, was = t.peek(names[other], WATCHED)
    options, drawn = t.peek(names[other], OPTIONS)
    sight, limited = t.peek(names[other], SIGHT)
    try:
        t.cli("pipe", names[other], "write_bytes", options, f"{drawn | 1:02x}")
        t.cli("pipe", names[other], "write_bytes", address, "01")       # a machine's own player is its first, and the other machine's its second
        t.cli("pipe", names[other], "write_bytes", sight, "00")         # last: it has the sight grid built again, for that player
        wrong = t.second_act(names[other], [(probe.type, probe.type, ("bar", "some", probe.type)), (probe.type, probe.type, ("bar", on, kind))], {probe.type: spot}, paused=True)
        shutil.copy(core.Inst(names[other]).dir / "bar.png", out / f"bar-{other}-{key}.png")
        return wrong
    finally:
        t.cli("pipe", names[other], "write_bytes", address, f"{was:02x}")
        t.cli("pipe", names[other], "write_bytes", sight, f"{limited & ~0x08:02x}")
        network.paused(names, False)


def _remake(t, name, kind, spot):
    """Gives a machine's copy of the unit of a type nearest to a spot the type's number of the unit next to it."""
    from tadrdrive import core
    first, units = t.peek(name, t.UNITS)[1], t.roster(name)
    index = netcases.index_of(t, units, kind, spot)
    if index is None:
        raise network.Stuck(f"{name} has no {kind} to make again")
    number = lambda of: first + t.UNIT_SIZE * of + TYPE
    other = next(u["engine_index"] for u in units if u["type"].upper() != kind)
    wrong = t.peek(name, f"0x{number(other):X}:2")[1]
    core.Pipe(core.Inst(name)).ask(f"write_bytes {number(index):08x} {wrong.to_bytes(2, 'little').hex()}")


def _lose(t, name, message, on):
    """A machine loses each message of a kind (its first byte, in hex), or takes them again."""
    from tadrdrive import core
    at = FLAGS + 4 * int(message, 16)
    flags = t.peek(name, f"0x{at:X}:1")[1]
    core.Pipe(core.Inst(name)).ask(f"write_bytes {at:08x} {flags & ~4 if on else flags | 4:02x}")


def _told(lines) -> dict:
    """{type: {"own" or "copy": {key: [what was written]}}} of one machine's log."""
    told = {}
    for line in lines:
        m = LINE.search(line)
        if m:
            told.setdefault(m.group(1), {"own": {}, "copy": {}})[m.group(3)].setdefault(m.group(2), []).append(m.group(4))
    return told


def step(t, a, dll, types, ground, made, out) -> list:
    """[(name, passed, [why])]. Writes netfuncs.json: what each probe proves."""
    from tadrdrive import core
    results = []
    with network.two_machines(t, a, dll, types, out, "netfuncs", results, "--unit-limit", UNIT_LIMIT) as started:
        if not started:
            return results
        names = {"host": a.instance, "joiner": a.join}
        sides = ("host", "joiner")
        commanders = [tuple(u["world"]) for u in t.roster(a.instance)]
        spots = t.Layout(ground, commanders).place([probe.spot() for probe in made for _ in sides] + [(None, 0, False)] * 2)
        units = [(probe, spots[2 * i + n], who, sides[1 - n]) for i, probe in enumerate(made) for n, who in enumerate(sides)]

        # ---- what stands beside them
        wires, beside = {who: netcases.Wire() for who in sides}, []
        for who, spot in zip(sides, spots[-2:]):
            wires[who].unit("bank", netcases.BANK, *spot)
        for probe, (x, y), who, other in units:
            for n, (whose, kind, dx, dy, health, shoots) in enumerate(probe.beside):
                owner = who if whose == "mine" else other
                wires[owner].unit(f"{probe.type}{who}{n}", kind, x + dx, y + dy)
                beside.append((owner, kind, (x + dx, y + dy), health, shoots, (x, y), probe, who))
        errors = [f"{who}: {e}" for who in sides for e in wires[who].apply(names[who])]
        kinds = {kind for _, kind, *_ in beside} | {netcases.BANK}
        deadline = time.time() + 60
        while time.time() < deadline:
            seen = {who: t.roster(names[who]) for who in sides}
            # A unit a scenario makes is a frame on the other machine until the owner's messages have gone
            # round all its units once: a minute of play at most.
            if all(sum(u["type"].upper() in kinds and not u["nano"] for u in seen[who]) >= len(beside) + 2 for who in sides):
                break
            time.sleep(0.5)
        for who in sides:
            netcases._wound(t, names[who], [(netcases.index_of(t, seen[who], kind, spot), health) for owner, kind, spot, health, *_ in beside if owner == who and health])

        # ---- the probes, and what is to shoot at them or click on them
        first = t.game_tick(a.instance)
        for who in sides:
            wire = netcases.Wire()
            wire.rich = True
            for probe, spot, owner, _ in units:
                if owner == who:
                    wire.unit(probe.type, probe.type + ("C" if probe.whole else ""), *spot)
            errors += [f"{who}: {e}" for e in wire.apply(names[who])]
        results.append((f"each machine makes its {len(made)} probes and what stands beside them", not errors, errors[:8]))
        shots = [(owner, kind, spot, target, at, probe, who) for owner, kind, spot, _, target, at, probe, who in beside if target]
        clicks = {who: [(probe.type, probe.type, probe.then) for probe, _, owner, _ in units if probe.then and owner == who] for who in sides}
        bars = [(probe, spot, who, other, *bar) for probe, spot, who, other in units for bar in probe.bars]
        remakes = [(probe, spot, who, other, *what) for probe, spot, who, other in units for what in probe.remakes]
        losses = [(probe, other, key, message, on) for probe, _, _, other in units for first, then, message in probe.losses for key, on in ((first, True), (then, False))]
        drawn = {}                  # (probe, owner) -> ([what is wrong], {the names proven})
        logs = lambda: {who: t.log_lines(core.Inst(names[who])) for who in sides}
        last = first + 30 * max(probe.seconds for probe in made) + 120
        deadline = time.time() + 240
        while t.game_tick(a.instance) < last and time.time() < deadline:
            said = {who: _told(lines) for who, lines in logs().items()}
            if all("done" in said[who].get(probe.type, {}).get(whose, {}) for probe in made for who in sides for whose in ("own", "copy")) and not shots:
                break
            for shot in list(shots):
                owner, kind, spot, target, at, probe, whose = shot
                if probe.waits and "ready" not in said[whose].get(probe.type, {}).get("own", {}):
                    continue
                seen = t.roster(names[owner])
                found = [u for u in seen if u["type"].upper() == target and not u["nano"] and (u["world"][0] - at[0]) ** 2 + (u["world"][1] - at[1]) ** 2 < 200 ** 2]
                if found:
                    done = t.run_cli("order", names[owner], "--unit", netcases.index_of(t, seen, kind, spot), "--expect", kind, "attack", "unit", found[0]["engine_index"])
                    if done.returncode == 0:
                        shots.remove(shot)
            for remake in list(remakes):
                probe, spot, who, other, key, kind = remake
                if key in said[other].get(probe.type, {}).get("copy", {}):
                    remakes.remove(remake)
                    _remake(t, names[other], kind, spot)
            for loss in list(losses):
                probe, other, key, message, on = loss
                if key in said[other].get(probe.type, {}).get("copy", {}):
                    losses.remove(loss)
                    _lose(t, names[other], message, on)
            for bar in list(bars):
                probe, spot, who, other, key, on, kind, proves = bar
                if key in said[other].get(probe.type, {}).get("copy", {}):
                    bars.remove(bar)
                    wrong = _bar(t, out, names, other, probe, spot, key, on, kind)
                    bad, good = drawn.setdefault((probe.name, who), ([], set()))
                    bad += [f"{key}: {why}" for why in wrong]
                    good |= set(() if wrong else proves)
            for who in sides:
                ready = [act for act in clicks[who] if all("ready" in said[w].get(act[0], {}).get("own", {}) for w in sides)]
                if ready:
                    clicks[who] = [act for act in clicks[who] if act not in ready]
                    where = {probe.type: spot for probe, spot, owner, _ in units if owner == who}
                    network.paused(names, True)
                    wrong = t.second_act(names[who], ready, where, paused=True)
                    network.paused(names, False)
                    if wrong:
                        results.append((f"the {who}'s clicks are taken", False, wrong[:4]))
            time.sleep(0.5)
        lines = logs()
        for who in sides:
            (out / f"log-netfuncs-{who}.txt").write_text("\n".join(lines[who]) + "\n")
        said = {who: _told(lines[who]) for who in sides}

        # ---- each probe from both sides: a thing is proven when both directions show it
        proven, report = {}, []
        for i, probe in enumerate(made):
            halves = []
            for who, other in (sides, sides[::-1]):
                own, copy = (said[w].get(probe.type, {}).get(whose, {}) for w, whose in ((who, "own"), (other, "copy")))
                wrong, good = judge(probe, own, copy)
                wrong += drawn.get((probe.name, who), ([], set()))[0] + [f"{bar[4]}: the screen was not looked at" for bar in bars if bar[0] is probe and bar[2] == who]
                good |= drawn.get((probe.name, who), ([], set()))[1]
                if "done" not in own or "done" not in copy:
                    wrong.append("it does not come to its end on " + ("its owner's machine" if "done" not in own else "the other machine"))
                halves.append(good)
                report += [f"FAIL {probe.name} of the {who}: {why}" for why in wrong]
                results.append((f"what {probe.name}.lua does on the {who} shows on the {other}: {len(probe.sees) + len(probe.bars)} things seen, {len(probe.refused)} refused there", not wrong, wrong[:12]))
            proven[probe.name] = sorted(halves[0] & halves[1])
        faults = [f"the {who}: {line}" for who in sides for line in lines[who] if ": NET " not in line and re.search(network.FAULT, line)]
        results.append(("no probe's script fails on either machine", not faults, faults[:8]))
        (out / "netfuncs.txt").write_text("\n".join(report) + "\n")
        (out / "netfuncs.json").write_text(json.dumps(proven, indent=1))
    return results


def refusing() -> set:
    """The functions that host.c refuses where another machine decides: those that say NOT_MINE, or return what one that does gives."""
    text = (ROOT / "src" / "units" / "host.c").read_text(encoding="utf-8")
    bodies = {name: body for name, body in re.findall(r"(?ms)^static int (\w+)\(lua_State \*L(.*?)(?=^static |\Z)", text)}
    found = {name for name, body in bodies.items() if "NOT_MINE" in body}
    while True:
        more = {name for name, body in bodies.items() if set(re.findall(r"(\w+)\(L\b", body)) & found} - found
        if not more:
            break
        found |= more
    tables = (("METHODS", "self:"), ("UNIT", "unit:"), ("WEAPON", "weapon:"))
    return {prefix + word for table, prefix in tables
            for word, function in re.findall(r'\{ "(\w+)", (\w+) \}', re.search(rf"luaL_Reg {table}\[\] = \{{(.*?)\}};", text, re.S).group(1)) if function in found}


def interface() -> set:
    """Every name of the Lua interface: the functions and fields from host.c's own tables, the callbacks from the guide's list."""
    text = (ROOT / "src" / "units" / "host.c").read_text(encoding="utf-8")
    def table(name, prefix):
        body = re.search(rf"\b{name}\[[A-Z_]*\] = \{{(.*?)\}};", text, re.S).group(1)
        return {prefix + word for word in re.findall(r'"(\w+)"', body) if word != "__index"}
    fields = {"." + m for m in re.findall(r'\{ "(\w+)", (?:0|"\w+") \}', re.search(r"FIELDS\[FD_COUNT\] = \{(.*?)\};", text, re.S).group(1))}
    found = table("METHODS", "self:") | table("UNIT", "unit:") | table("WEAPON", "weapon:") | table("LIBRARY", "Game.") | table("GAME_FIELDS", "Game.") | \
        table("WEAPON_FIELDS", "weapon.") | fields
    guide = (ROOT / "docs" / "lua-unit-scripts.md").read_text(encoding="utf-8")
    callbacks = guide.split("### Every callback", 1)[1].split("\n#", 1)[0]
    found |= {"script:" + name for row in callbacks.splitlines() if row.startswith("| [") for name in re.findall(r"`(\w+)`", row.split("|")[2])}
    functions = guide.split("### Every function of self", 1)[1].split("\n#", 1)[0]
    found |= {"self:" + name for row in functions.splitlines() if row.startswith("| ") for name in re.findall(r"`(\w+)`", row.split("|")[2])}
    weapon = guide.split("\n### What a weapon offers", 1)[1].split("\n#", 1)[0]
    found |= {"weapon." + name for name in re.findall(r"(?m)^\| `weapon\.(\w+)` \|", weapon)}
    players = guide.split("\n### Players", 1)[1].split("\n#", 1)[0]
    found |= {"player." + name for row in players.splitlines() if row.startswith("| `") for name in re.findall(r"`(\w+)`", row.split("|")[1])}
    filters = guide.split("| Filter field |", 1)[1].split("\n\n", 1)[0]
    found |= {"filter." + name for row in filters.splitlines()[2:] for name in re.findall(r"`\[?(\w+)`", row.split("|")[1])}
    found |= {"hardpoint." + name for name in re.search(r"has the settings ([\w, ]+) and orphans", text).group(1).replace(",", " ").split()} | {"hardpoint.orphans"}
    return found


# The .cob names the engine starts and asks by, and the callback each is for a Lua script (host.c's STARTED and QUERIED).
def _callbacks() -> dict:
    text = (ROOT / "src" / "units" / "host.c").read_text(encoding="utf-8")
    return dict(re.findall(r'\{ "(\w+)", "(\w+)", [SQ]_\w+, -?\d+ \}', text))


def by_cases(out, pairs, lua) -> dict:
    """{name: the case that shows it} for what the netcases step proved: the functions a passing case's Lua
    file calls, and the callbacks its copy was started or asked by."""
    record = out / "netcases.json"
    if not record.is_file():
        return {}
    passed = set(json.loads(record.read_text())["passed"])
    called, shown = _callbacks(), {}
    traced = {who: trace.read(out / f"trace-netcases-{who}.txt") for who in ("host", "joiner")}
    for i, (case, on_cob, on_lua) in enumerate(pairs):
        if case.name not in passed:
            continue
        for name in set(re.findall(r"\bself:([A-Z]\w+)\(", lua[case.name])):
            shown.setdefault("self:" + name, case.name)
        owner, other = (("host", "joiner"), ("joiner", "host"))[i % 2]
        asked = {(who, twin): set(trace.asked(traced[who].get(twin, []))) for who in traced for twin in (on_cob, on_lua)}
        for name in asked[owner, on_cob] & asked[owner, on_lua] - asked[other, on_cob] - asked[other, on_lua]:
            if "script:" + called.get(name, "") in OWNERS:
                shown.setdefault("script:" + called[name], case.name + ", on the owner's machine alone, as of its .cob twin")
        for name in asked[other, on_lua]:
            if name == "SetSpeed" and "SetDirection" not in asked[other, on_lua]:      # an extractor's, which has no wind
                shown.setdefault("script:MetalChanged", case.name)
                continue
            name = re.sub(r"^(AimFrom|Aim|Fire|Query)Weapon\d+$", r"\1Primary", name)
            if name in called:
                shown.setdefault("script:" + called[name], case.name)
    return shown


def gate(out, pairs, lua) -> tuple:
    """(name, passed, [why]): every name of the interface is shown on the other machine by a case or a probe."""
    proven = json.loads((out / "netfuncs.json").read_text()) if (out / "netfuncs.json").is_file() else {}
    shown = {}
    for name, good in proven.items():
        for what in good:
            shown.setdefault(what, name + ".lua")
    for what, case in by_cases(out, pairs, lua).items():
        if what not in DECIDED | HOME:          # what the owner decides is for a probe to show
            shown.setdefault(what, "the case " + case)
    names = interface()
    missing = []
    for name in sorted(OWNERS):
        if "alone" not in shown.get(name, "alone"):
            missing.append(f"{name}: {shown[name]} shows it on the other machine, where the engine was not known to start it")
    unknown = sorted({what.removesuffix(" refused") for good in proven.values() for what in good} - names)
    missing += [f"{name}: nothing shows it on the other machine" for name in sorted(names - set(shown) - set(ELSEWHERE))]
    missing += [f"{name}: no probe has seen a copy refused it" for name in sorted(DECIDED) if name + " refused" not in shown]
    missing += [f"{name}: host.c refuses it on a copy, and netfuncs.py's DECIDED does not list it" for name in sorted(refusing() - DECIDED)]
    missing += [f"{name}: netfuncs.py's DECIDED lists it, and host.c does not refuse it on a copy" for name in sorted(DECIDED - refusing())]
    missing += [f"{name}: a probe names it, and the interface has no such thing" for name in unknown]
    missing += [f"{name}: netfuncs.py lists it, and the interface has no such thing" for name in sorted((DECIDED | HOME | set(ELSEWHERE)) - names)]
    rows = [f"{name:24} {shown.get(name) or 'not tested: ' + ELSEWHERE.get(name, '')}{'; refused on a copy: ' + shown[name + ' refused'] if name + ' refused' in shown else ''}" for name in sorted(names)]
    (out / "netcoverage.txt").write_text("\n".join(rows) + "\n")
    return (f"each of the Lua interface's {len(names)} functions, fields, callbacks, filters and hardpoint settings is seen to work on the other machine, and the {len(DECIDED)} the owner decides to be refused there",
            not missing, missing[:60])
