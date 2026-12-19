"""Network games: `tadr-cli mp start` puts instances into one game through TA's own lobby, and
`tadr-cli mp check` pauses it and judges whether the peers agree on every unit.

START. Every peer is launched, then walked through the menus the way a player would, each step a
`tadr-cli ui` verb, which waits for its gadget: MULTI, the TCP/IP provider (found by the protocol in
its name, which every language's DirectPlay keeps, at whatever row it lists it), the address
127.0.0.1, then the host creates the game, named after its instance, and each joiner picks it by
that name from the games on the address and joins it, in the order given: Windows has one DirectPlay
name server for the whole machine, so every game played on it is listed. A text field is clicked
before it is filled (typed into an unfocused field, the first character is a screen's hotkey), and
read back after: TA remembers the address and the nickname between runs. START ungreys only once
every player is ready, the host included; each screen lists its own player on row 0.

CHECK. The host presses Pause, which pauses every peer (the engine's IsGamePaused, main+0x38A51,
reads 1 on each); each peer's roster is read twice, and the two reads must be equal, which shows the
game was paused while it was read. The judge (`judge`) then matches units by engine slot
(`engine_index`), the same slot on every peer, and holds:

- each unit is its own on exactly one peer (`owner` is each peer's own numbering, 0 itself);
- a peer's owner numbers map one to one onto every other peer's;
- a unit has the same type on every peer that has it;
- every copy of a unit stands within `tol` world units of its owner's copy: a remote copy is where
  its owner's last report put it, so a moving unit trails by its speed times that report's age;
- a unit alive on its owner is alive on every peer. The reverse, gone on its owner and alive
  elsewhere, is a death whose message the other peer had not received when the pause landed (the
  owner alone decides a death, and the pauses land a few ticks apart): counted, and allowed up to
  `deaths`.

Hit points and kill counts are not judged.
"""
import contextlib
import io
import json
import math
import os
import time
from contextlib import redirect_stderr, redirect_stdout

from . import plat
from .core import IN_GAME, Inst, Pipe, die, main_read, out, roster, send_input, warn, write_json

# The provider's name is the system's language's ("Connexion Internet TCP/IP pour DirectPlay"), and
# every one names the protocol; Microsoft's DirectPlay lists it at another row than Wine's
PROVIDER = "TCP/IP"
ADDRESS = "127.0.0.1"
NICK_MAX = 10                       # SELGAME's NICKNAME field holds ten characters
OFF_PAUSED = 0x38A51                # TAdynmemStruct.IsGamePaused (src/DDraw/tamem.h)
OFF_GAMETIME = 0x38A47              # TAdynmemStruct.GameTime, ticks at 30 a second
FIELD_FILLS = 4
LISTED_WAIT = 30                    # seconds for the host's game to reach a joiner's list


class Step(Exception):
    pass


def tadr_cli(*argv) -> str:
    """One tadr-cli verb, run in this process: what it printed, or Step with what it said."""
    from .cli import run_verb
    so, se = io.StringIO(), io.StringIO()
    try:
        with redirect_stdout(so), redirect_stderr(se):
            run_verb(*argv)
    except SystemExit as e:
        if e.code:
            raise Step(f"tadr-cli {' '.join(map(str, argv))}: "
                       f"{(se.getvalue() or so.getvalue()).strip()}") from None
    return so.getvalue()


def say(msg: str):
    print(msg, flush=True)


def shown(name: str, selector: str) -> dict:
    """One gadget of the instance's screen, as `tadr-cli ui NAME show SELECTOR --json` gives it."""
    return json.loads(tadr_cli("ui", name, "show", selector, "--json"))["gadget"]


def field(name: str, gadget: str, want: str):
    """Fill a text field until it reads `want`; a field that already does is left alone."""
    for fills in range(FIELD_FILLS + 1):
        cur = shown(name, gadget).get("text")
        if cur == want:
            return
        if fills < FIELD_FILLS:
            tadr_cli("ui", name, "fill", gadget, want)    # fill focuses the field itself
    raise Step(f"{name}: {gadget} reads {cur!r} after {FIELD_FILLS} fills of {want!r}")


def to_lobby(name: str):
    """From the main menu to SELGAME, the screen that lists the games on the address."""
    tadr_cli("ui", name, "click", "MULTI", "--timeout", 60)
    tadr_cli("ui", name, "wait", "DPLAY", "--timeout", 30)
    items = shown(name, "DPLAY").get("items") or []
    tcp = [i for i, t in enumerate(items) if PROVIDER in t]
    if len(tcp) != 1:
        raise Step(f"{name}: {len(tcp)} DirectPlay providers name {PROVIDER} ({items})")
    tadr_cli("ui", name, "select", "DPLAY", f"#{tcp[0]}")
    tadr_cli("ui", name, "click", "SELECT", "--timeout", 25)
    field(name, "ADDRESS", ADDRESS)
    tadr_cli("ui", name, "click", "OK", "--timeout", 30)
    tadr_cli("ui", name, "wait", "--gui", "SELGAME", "--timeout", 30)


def pick_game(name: str, game: str):
    """On SELGAME, select the game named `game` in the games list (the listbox GAMENAME), pressing
    Update until it is listed."""
    deadline = time.monotonic() + LISTED_WAIT
    while True:
        items = shown(name, "listbox:GAMENAME").get("items") or []
        if game in (t.strip() for t in items):
            break
        if time.monotonic() > deadline:
            raise Step(f"{name}: no game {game} listed on {ADDRESS} after {LISTED_WAIT}s "
                       f"(listed: {[t.strip() for t in items]})")
        tadr_cli("ui", name, "click", "UPDATE", "--timeout", 10)
        time.sleep(2)
    tadr_cli("ui", name, "select", "listbox:GAMENAME", game)


def cmd_mp_start(a):
    from .cli import run_verb
    peers = [a.host, *a.join]
    if len({os.path.normcase(n) for n in peers}) != len(peers):
        die("a peer is named twice")
    insts = [Inst(n) for n in peers]
    for inst in insts:
        inst.meta()
        plat.require_stopped(inst)
        if len(inst.name) > NICK_MAX:
            die(f"{inst.name}: a player's nickname is its instance's name, and the lobby's holds "
                f"{NICK_MAX} characters")
    setup = plat.NetSetup(insts)
    launched = []
    try:
        for inst in insts:
            argv = ["launch", inst.name] + ["--headless"] * a.headless
            for opt, value in (("--speed", a.speed), ("--unit-limit", a.unit_limit)):
                if value is not None:
                    argv += [opt, value]
            say(f"== {inst.name}: launching")
            try:
                run_verb(*argv, hold_fds=setup.fds())
            finally:
                launched.append(inst)
            st = inst.run_state()
            st["net"] = {"host": a.host, "peers": peers, "port": setup.port}
            write_json(inst.run_path, st)
        walk(a, peers)
    except BaseException as e:           # a failed walk, a die, a Ctrl-C: no peer is left running
        failed = []
        for inst in launched:
            try:
                plat.stop(inst)
            except (Exception, SystemExit) as ex:     # the next peer is stopped all the same
                failed.append(inst.name)
                warn(f"{inst.name}: not stopped ({ex})")
        if isinstance(e, Step):
            die(f"{e} ({'every peer stopped' if not failed else 'not stopped: ' + ', '.join(failed)})")
        raise
    finally:
        setup.close()
    out({"host": a.host, "peers": peers, "port": setup.port}, a.json,
        human=f"{a.host} hosts {', '.join(a.join)} in one game (DirectPlay port {setup.port})")


def walk(a, peers):
    host, joins = peers[0], peers[1:]
    game = host.upper()
    say(f"== {host}: hosting")
    to_lobby(host)
    field(host, "NICKNAME", host.upper())
    tadr_cli("ui", host, "click", "STARTNEW", "--timeout", 30)
    field(host, "GAMENAME", game)
    field(host, "NICKNAME", host.upper())
    tadr_cli("ui", host, "click", "OK", "--timeout", 30)
    tadr_cli("ui", host, "wait", "--gui", "LOUNGE2", "--timeout", 30)
    if a.map:
        say(f"== {host}: map {a.map}")
        tadr_cli("ui", host, "click", "MAP", "--timeout", 25)
        tadr_cli("ui", host, "select", "MAPNAMES", a.map, "--timeout", 120)
        tadr_cli("ui", host, "click", "LOAD", "--timeout", 25)
    for j in joins:
        say(f"== {j}: joining")
        to_lobby(j)
        field(j, "NICKNAME", j.upper())
        pick_game(j, game)
        tadr_cli("ui", j, "click", "JOINGAME", "--timeout", 30)
        tadr_cli("ui", j, "wait", "--gui", "LOUNGE2", "--timeout", 30)
    if a.allies:
        # each player allies with every other row, both ways: the battle room refuses to start
        # with every player on one team
        for n in peers:
            for row in range(1, len(peers)):
                tadr_cli("ui", n, "click", f"ALLY{row}", "--timeout", 20)
    for j in joins:
        tadr_cli("ui", j, "click", "READY0", "--timeout", 20)
    tadr_cli("ui", host, "click", "READY0", "--timeout", 20)
    tadr_cli("ui", host, "click", "START", "--timeout", 30)
    say("== starting")
    # In one game once every peer sees a unit of every player: a remote commander comes alive on a
    # peer a few seconds after its own, and a unit created before that can land in its slot
    deadline = time.monotonic() + a.timeout
    for n in peers:
        p = Pipe(Inst(n))
        while p.progress() != IN_GAME or len({u["owner"] for u in roster(p)["units"]}) < len(peers):
            if time.monotonic() > deadline:
                raise Step(f"{n}: not every player's units alive {a.timeout:g}s after START")
            time.sleep(1)


# ----------------------------------------------------------------------------------- the check

def judge(rosters: dict, tol: float, deaths: int) -> dict:
    """The verdict on each peer's units (peer name -> roster units): {"problems": [...], ...}."""
    problems = []
    by_slot = {n: {u["engine_index"]: u for u in units} for n, units in rosters.items()}
    peers = list(rosters)
    slots = sorted(set().union(*by_slot.values()))
    maps = {(x, y): {} for x in peers for y in peers if x != y}
    in_flight, compared, identical, offs = 0, 0, 0, []
    for s in slots:
        here = {n: by_slot[n][s] for n in peers if s in by_slot[n]}
        own = [n for n, u in here.items() if u["owner"] == 0]
        if len(own) > 1:
            problems.append(f"slot {s} ({here[own[0]]['type']}) is its own peer's on {', '.join(own)}")
            continue
        types = {u["type"] for u in here.values()}
        if len(types) > 1:
            problems.append(f"slot {s}: " + ", ".join(f"{u['type']} on {n}" for n, u in here.items()))
        for x in here:
            for y in here:
                if x != y:
                    m = maps[(x, y)]
                    if m.setdefault(here[x]["owner"], here[y]["owner"]) != here[y]["owner"]:
                        problems.append(f"slot {s}: owner {here[x]['owner']} on {x} is {here[y]['owner']} "
                                        f"on {y} here and {m[here[x]['owner']]} elsewhere")
        if not own:
            if len(here) < len(peers):
                in_flight += 1          # gone on its owner, alive here: its death not yet received
            else:
                problems.append(f"slot {s} ({here[peers[0]]['type']}) is alive on every peer and "
                                f"its own on none")
            continue
        owner = own[0]
        gone = [n for n in peers if n not in here]
        if gone:
            problems.append(f"slot {s} ({here[owner]['type']}, {owner}'s) is alive on {owner} and "
                            f"gone on {', '.join(gone)}")
        for n, u in here.items():
            if n == owner:
                continue
            off = math.dist(u["world"], here[owner]["world"])
            offs.append(off)
            compared += 1
            identical += off == 0
            if off > tol:
                problems.append(f"slot {s} ({u['type']}, {owner}'s): {off:.0f} world units apart "
                                f"({here[owner]['world']} on {owner}, {u['world']} on {n})")
    for (x, y), m in maps.items():
        if len(set(m.values())) != len(m):
            problems.append(f"the owners of {x} do not map one to one onto {y}'s: {m}")
    if in_flight > deaths:
        problems.append(f"{in_flight} units gone on their owner and alive elsewhere, more than "
                        f"{deaths} deaths in flight")
    if not compared and not problems:
        problems.append("no unit is on two peers: nothing was compared")
    offs.sort()
    return {"problems": problems, "alive": {n: len(v) for n, v in by_slot.items()},
            "own": {n: sum(u["owner"] == 0 for u in v.values()) for n, v in by_slot.items()},
            "compared": compared, "identical": identical, "deaths_in_flight": in_flight,
            "off_max": offs[-1] if offs else 0, "off_p99": offs[int(len(offs) * 0.99)] if offs else 0}


def peers_of(a) -> list:
    if a.join:
        return [a.host, *a.join]
    net = Inst(a.host).run_state().get("net")
    if not net or net.get("host") != a.host:
        die(f"{a.host} hosts no game tadr-cli mp start made: name its peers (tadr-cli mp check HOST JOIN...)")
    return net["peers"]


def set_paused(pipes: dict, host: str, want: int, timeout: float = 60):
    send_input(pipes[host], ["pause"])
    deadline = time.monotonic() + timeout
    while any(main_read(p, OFF_PAUSED, 1) != want for p in pipes.values()):
        if time.monotonic() > deadline:
            states = {n: main_read(p, OFF_PAUSED, 1) for n, p in pipes.items()}
            die(f"the host's Pause did not {'pause' if want else 'resume'} every peer in "
                f"{timeout:g}s (IsGamePaused: {states})")
        time.sleep(0.2)


def cmd_mp_check(a):
    peers = peers_of(a)
    pipes = {n: Pipe(Inst(n)) for n in peers}
    for n, p in pipes.items():
        if p.progress() != IN_GAME:
            die(f"{n} is not in a game (TAProgress {p.progress()}): tadr-cli shot {n} shows where it is")
    host = peers[0]
    paused_here = not main_read(pipes[host], OFF_PAUSED, 1)

    def resume():
        # Pause is a toggle: it is pressed again only while the host reads paused, so it can only
        # undo the pause this check made, even when that pause did not reach every peer.
        if paused_here and main_read(pipes[host], OFF_PAUSED, 1):
            set_paused(pipes, host, 0)

    try:
        if paused_here:
            set_paused(pipes, host, 1)
        for _ in range(3):
            first = {n: roster(p)["units"] for n, p in pipes.items()}
            time.sleep(1)
            second = {n: roster(p)["units"] for n, p in pipes.items()}
            if first == second:
                break
        else:
            die("a peer's units moved between two reads while the game was paused")
        ticks = {n: main_read(p, OFF_GAMETIME, 4) for n, p in pipes.items()}
    except BaseException:
        with contextlib.suppress(Exception, SystemExit):   # the first failure is the one raised
            resume()
        raise
    resume()                             # the game as it was found
    v = judge(second, a.tol, a.deaths)
    v.update(peers=peers, gametime=ticks)
    if a.json:
        out(v, True)
    else:
        say(f"paused at GameTime {', '.join(f'{n} {t}' for n, t in ticks.items())}; alive "
            f"{', '.join(f'{n} {k}' for n, k in v['alive'].items())}; {v['compared']} remote copies "
            f"compared, {v['identical']} exactly where their owner has them, farthest {v['off_max']:.0f} world "
            f"units (99th percentile {v['off_p99']:.0f}); {v['deaths_in_flight']} deaths in flight")
        for line in v["problems"][:40]:
            say("  " + line)
        if len(v["problems"]) > 40:
            say(f"  ... and {len(v['problems']) - 40} more")
        say("AGREE" if not v["problems"] else f"DISAGREE: {len(v['problems'])} problems")
    raise SystemExit(0 if not v["problems"] else 1)
