"""An instance's life: create, launch, into a skirmish, a scenario from the start, quit, stop, and
the build of what it runs."""
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from . import plat
from .core import (CONFIGS, G_STAGE, HERE, IN_GAME, INSTANCES, LOCAL_CONFIG, MAIN_PTR, MODS, WINDOWS,
                   CrashWatch, Inst, Pipe, build_paths, detect_mod, die, error_log, find_entry, find_gadget,
                   gui, ini_name, local_config, log_path, out, read_u32, replace_file, replace_with_copy, roster,
                   send_input, set_ini_keys, write_json)
from .core import checkout as checkout_at

ENTRY = HERE.parent / "tadr-cli.py"
# Read-only content of a game folder: linked into an instance, never copied. Everything else (the
# exe, DLLs, ini files, the mod's own small files) is copied, so nothing the game writes reaches
# the folder the user plays from.
LINKED = {".hpi", ".ufo", ".ccx", ".gp3", ".gp4", ".gpf", ".zrb", ".mp3", ".ogg", ".wav", ".flac",
          ".avi", ".smk", ".bik", ".pdf", ".doc"}
# The engine plays its intro movies, the Cavedog logo among them, whenever their files exist,
# whatever the registry's PlayMovie says; a movie waits for the window's focus, so a game on a
# private display holds at its first frame. Their presence in the instance is the switch.
INTRO_MOVIES = ("1.zrb", "2.zrb")
PLAYER_KEYS = ("Controller", "Side", "Color", "Metal", "Energy", "AllyGroup")
# The SKIRMISH screen's toggles decide the game, not the registry's Skirmish* values, and the screen
# comes up as the last game left it. A click advances a toggle one stage; its stage is read live.
TOGGLES = {"location":   ("StartLocation", ("fixed", "random")),
           "commander":  ("CommanderDeath", ("ends", "continues")),
           "mapping":    ("Mapping",     ("unmapped", "mapped")),
           "los":        ("LineOfSight", ("permanent", "true", "circular")),
           "difficulty": ("Difficulty",  ("easy", "medium", "hard"))}
OFF_LOSTYPE = 0x14281      # u16 main+: bit 0 unmapped (exploration fog), bit 1 LOS restricts, bit 2 true (ray fan)
OFF_DIFFICULTY = 0x37EEE   # u32 main+: 0 easy, 1 medium, 2 hard
LOSTYPE_BITS = {"permanent": 0x4, "true": 0x6, "circular": 0x0}


def place(folder: Path, name: str, src: Path):
    """`src` copied to `name` in `folder`. Whatever is there is removed first, by name and without
    case: an entry may be a link into the user's game folder, and a copy onto it would write
    through it."""
    if not src.is_file():
        die(f"missing {src}")
    old = find_entry(folder, name)
    if old is not None and old.name != name:
        old.unlink()
    replace_with_copy(folder / name, src)


def mirror(src: Path, dst: Path):
    """The game folder `src` as a folder of the instance's own: real folders, read-only content
    linked (plat.link_file), every other file copied."""
    dst.mkdir(parents=True, exist_ok=True)
    for e in src.iterdir():
        target = dst / e.name
        if e.is_dir():
            mirror(e, target)
        elif e.suffix.lower() in LINKED:
            plat.link_file(e.resolve(), target)
        else:
            shutil.copy2(e, target)


def deploy(inst: Inst):
    """The DLL (and, under Wine, the relay) copied in fresh at every launch, so a rebuild is picked
    up and never changes a game already running."""
    meta = inst.meta()
    place(inst.gamedir, inst.mod["dll"], Path(meta["dll"]))
    if meta.get("relay"):
        place(inst.gamedir, "tadrpipe.exe", Path(meta["relay"]))


def intro_movies(inst: Inst, on: bool):
    """The intro movies linked into the instance's Data from the source folder, or taken out."""
    data = find_entry(inst.gamedir, "Data")
    src = find_entry(Path(inst.meta()["game"]), "Data")
    if data is None or src is None:
        return
    for name in INTRO_MOVIES:
        have, theirs = find_entry(data, name), find_entry(src, name)
        if have is not None and not on:
            have.unlink()
        elif have is None and on and theirs is not None:
            plat.link_file(theirs.resolve(), data / theirs.name)


def res_type(text: str):
    m = re.fullmatch(r"(\d{3,4})x(\d{3,4})", text)
    if not m:
        raise ValueError("resolution must look like 1024x768")
    return [int(m.group(1)), int(m.group(2))]


# ------------------------------------------------------------------------------------------ create

def configured_game(mod: "str | None") -> str:
    """The game folder local.json's "games" names for `mod`, or its only one when no mod is named."""
    games = local_config().get("games") or {}
    if mod and mod in games:
        return games[mod]
    if not mod and len(games) == 1:
        return next(iter(games.values()))
    known = ", ".join(sorted(games)) or "none"
    die(f"--game names the folder you play TADR from, or set it in {LOCAL_CONFIG} as "
        f'"games": {{"<mod>": "<folder>"}} (it names: {known}; create the file if it does not '
        f"exist: a JSON object, gitignored; references/local-config.md)")


def cmd_create(a):
    inst = Inst(a.name)
    if inst.exists:
        if not a.force:
            die(f"{a.name} exists (--force to make it again; its Wine prefix is kept)")
        plat.require_stopped(inst)
    game = Path(a.game or configured_game(a.mod)).expanduser().resolve()
    if not find_entry(game, "TotalA.exe"):
        die(f"{game} has no TotalA.exe: name the folder you play TADR from")
    mod_name = a.mod or detect_mod(game)
    mod = MODS[mod_name]
    checkout = checkout_at(a.tadr)
    config = a.config or mod["config"]
    paths = build_paths(checkout, config, mod)
    for k in ("dll", "recorder", "relay"):
        if getattr(a, k):
            paths[k] = Path(getattr(a, k)).expanduser().resolve()
    if not paths["dll"].is_file():
        die(f"no {paths['dll']}: build it (tadr-cli build --config {config}) or name one with --dll")
    if not WINDOWS and not paths["relay"].is_file():
        die(f"no {paths['relay']}: build it (tadr-cli build) or name one with --relay")
    INSTANCES.mkdir(parents=True, exist_ok=True)
    if inst.gamedir.exists():
        shutil.rmtree(inst.gamedir)
    print(f"copying {game} (archives and media linked)", file=sys.stderr)
    mirror(game, inst.gamedir)
    plat.prepare(inst)
    place(inst.gamedir, mod["recorder"], paths["recorder"])
    if mod["ota_ini"] and paths["ini"].is_file():
        place(inst.gamedir, ini_name(inst.gamedir, mod), paths["ini"])
    res = a.res or (None if WINDOWS else [1024, 768])
    meta = {"name": a.name, "game": str(game), "mod": mod_name, "config": config, "regkey": mod["regkey"],
            "checkout": str(checkout), "dll": str(paths["dll"]),
            "relay": None if WINDOWS else str(paths["relay"]), "res": res, "shield": True}
    inst.save_meta(meta)
    deploy(inst)
    out(meta, a.json, human=f"created {a.name}: {mod_name} from {game}, {paths['dll']}")


# ------------------------------------------------------------------------------------------ launch

def player_values(specs) -> dict:
    vals = {}
    for spec in specs:
        parts = spec.split(":")
        if not (2 <= len(parts) <= len(PLAYER_KEYS) + 1 and all(p == "" or p.isdigit() for p in parts)):
            die(f"--player {spec!r}: say N:controller[:side[:color[:metal[:energy[:allygroup]]]]], numbers only")
        for i, v in enumerate(parts[1:]):
            if v != "":
                vals[f"Player{parts[0]}{PLAYER_KEYS[i]}"] = int(v)
    return vals


def cmd_launch(a):
    inst = Inst(a.name)
    meta = inst.meta()
    plat.require_stopped(inst)
    if a.dll:
        meta["dll"] = str(Path(a.dll).expanduser().resolve())
    meta["shield"] = a.shield
    if a.res:
        meta["res"] = a.res
    inst.save_meta(meta)
    plat.prepare(inst)
    w, h = meta.get("res") or (1024, 768)
    plat.before_launch(inst, w, h)
    deploy(inst)
    intro_movies(inst, a.intro)
    key = meta["regkey"]
    vals = {"PlayMovie": int(a.intro)}
    if meta.get("res"):
        vals.update(DisplaymodeWidth=w, DisplaymodeHeight=h)
    if a.map:
        vals["SkirmishMap"] = a.map
    if a.speed is not None:
        vals["gamespeed"] = a.speed + 10
    regs = {key: vals}
    if a.player:
        regs[key + "\\Skirmish"] = player_values(a.player)
    plat.reg_set(inst, regs)
    if a.unit_limit is not None:
        set_ini_keys(inst.gamedir / ini_name(inst.gamedir, inst.mod), "Preferences", {"UnitLimit": a.unit_limit},
                     line="{k} = {v};")
    for f in (log_path(inst), error_log(inst), inst.broker_path, inst.broker_id_path):
        f.unlink(missing_ok=True)
    extra, display = plat.display_for(inst, a.headless)
    state = {"started": time.strftime("%Y-%m-%d %H:%M:%S"), **extra}
    write_json(inst.run_path, state)          # stop finds an Xvfb even if the start below fails
    try:                                # from here a failure, or Ctrl-C, stops what was started
        state.update(plat.start_game(inst, a.arg, display, a.sound))
        # hold_fds: what the game must keep open for its life, which its broker shares (netgame.py's
        # DirectPlay port lease); the broker never reads them
        # The base interpreter, not a venv's python.exe launcher (Windows), so the pid recorded is the
        # broker's own; the broker needs nothing beyond the standard library.
        python = getattr(sys, "_base_executable", None) or sys.executable
        broker = plat.spawn([python, str(ENTRY), "_broker", a.name], stdin=subprocess.DEVNULL,
                            stdout=open(inst.dir / "broker.log", "w"), stderr=subprocess.STDOUT,
                            **plat.held(getattr(a, "hold_fds", ())))
        state.update(broker=broker.pid, broker_started=plat.started(broker.pid))
        write_json(inst.run_path, state)
        deadline = time.monotonic() + a.timeout
        watch = CrashWatch(inst, had_pid=True)
        while not inst.broker_path.exists():
            watch.die_if_crashed("its pipe")     # TA's report, or a game gone at start-up
            if broker.poll() is not None or time.monotonic() > deadline:
                log = (inst.dir / "broker.log").read_text(errors="replace").strip()
                die(f"{a.name}: the debug pipe did not come up ({log or 'no broker output'}); "
                    f"is {meta['dll']} a TADR_DEBUG_PIPE build?")
            time.sleep(0.25)
    except BaseException:
        plat.stop(inst)
        raise
    out(state, a.json, human=f"launched {a.name} on {display}; pipe ready")


def cmd_broker(a):
    from .broker import serve
    return serve(a.name)


# ---------------------------------------------------------------------------------------- skirmish

def set_toggle(p: Pipe, name: str, stages, want: str):
    rec, x, y = find_gadget(p, name) or die(f"no {name} gadget on this screen")
    for _ in range(len(stages)):
        if stages[read_u32(p, rec + G_STAGE, 1)] == want:
            return
        send_input(p, [f"click:{x},{y}"])
    die(f"{name} would not go to {want}")


MSGBOX = "MSGBOX.GUI"     # the engine's message box: one text and its OK


def cmd_skirmish(a):
    """From the main menu into the skirmish: S (Single Player), S (Skirmish), the toggles asked for
    clicked on the SKIRMISH screen, S (Start), each through the pipe's `input`, which returns once the
    engine has consumed the event. Each key of the walk is chosen from the screen in front of the
    game, and the next waits until that screen has gone: the engine's message box over a menu
    (Escalation's welcome, which some starts show and others do not) is closed with Enter, its OK,
    when one is up, and no key lands
    on a screen it was not meant for. Once in game the engine's own values are read back, and a
    toggle that did not land fails the command by name."""
    inst = Inst(a.name)
    p = Pipe(inst)
    if p.progress() == IN_GAME:
        die(f"{a.name} is already in a game")
    want = {k: getattr(a, k) for k in TOGGLES if getattr(a, k)}
    deadline = time.monotonic() + a.timeout
    while not (snap := gui(p, soft=True)) or not snap.get("gui"):
        if time.monotonic() > deadline:      # the menu is up once a screen has gadgets
            die(f"{a.name}: the game's menu did not come up in {a.timeout}s")
        time.sleep(1)
    while not find_gadget(p, "Start"):        # the SKIRMISH screen's
        here = (snap.get("gui"), snap.get("under"))
        send_input(p, ["return" if snap.get("gui", "").upper() == MSGBOX else "s"])
        while not (snap := gui(p, soft=True)) or (snap.get("gui"), snap.get("under")) == here:
            if time.monotonic() > deadline:
                die(f"{a.name}: the menu did not leave {here[0]} on the way to the SKIRMISH screen")
            time.sleep(0.25)
    for k, v in want.items():
        set_toggle(p, TOGGLES[k][0], TOGGLES[k][1], v)
    send_input(p, ["s"])
    while p.progress() != IN_GAME:
        snap = gui(p, soft=True)
        if snap and snap.get("gui", "").upper() == MSGBOX:      # the engine refuses the seats or the map
            says = " ".join((g.get("text") or "").strip() for g in snap.get("gadgets") or []
                            if g["type"] == "label").strip()
            die(f"{a.name}: the skirmish did not start: {says}")
        if time.monotonic() > deadline:
            die(f"{a.name}: not in a game after {a.timeout}s")
        time.sleep(1)
    main = read_u32(p, MAIN_PTR)
    los = read_u32(p, main + OFF_LOSTYPE, 2)
    diff = read_u32(p, main + OFF_DIFFICULTY)
    got = {"mapping": TOGGLES["mapping"][1][1 - (los & 1)],   # bit 0 set: exploration fog, "Unmapped"
           "los": next((n for n, b in LOSTYPE_BITS.items() if b == los & 6), f"bits {los & 6:#x}"),
           "difficulty": TOGGLES["difficulty"][1][diff] if diff < 3 else str(diff)}
    wrong = [f"{k} is {got[k]}, not {v}" for k, v in want.items() if k in got and got[k] != v]
    if wrong:
        die(f"{a.name}: in game, but " + "; ".join(wrong))
    print("in game: " + ", ".join(f"{k} {v}" for k, v in got.items()))


# ---------------------------------------------------------------------------------- scenario play

SCENARIO_MAP = "TADR Scenario"   # the one map variant an instance holds; each play replaces it


def schema_bodies(ota: str):
    """(start, end) of each [Schema N] block's body, braces matched: end is its closing brace."""
    for m in re.finditer(r"(?i)\[schema\s+\d+\]\s*\{", ota):
        depth, i = 1, m.end()
        while depth:
            j = min((k for k in (ota.find("{", i), ota.find("}", i)) if k >= 0), default=-1)
            if j < 0:
                die("the map's .ota has an unclosed [Schema] block")
            depth += 1 if ota[j] == "{" else -1
            i = j + 1
        yield m.end(), i - 1


FBI_UNITNAME = re.compile(r"(?im)^\s*UnitName\s*=\s*([^;\r\n]*?)\s*;")


def unit_names(vfs, folder: str, types) -> dict:
    """{type upper-cased: the name as the game spells it}: TADR's map spawn matches a [units] entry
    to the unit table by exact name, case and all (DoSpawnUnit), and a mod may spell its units in
    mixed case (TA Zero's CoreCommander). The name is the FBI's UnitName, from the file of the
    type's name or else from any file of the unit folder; a type the folder has none of is fatal."""
    def declared(path):
        data = vfs.open(path)
        m = data and FBI_UNITNAME.search(data[0].decode("latin-1"))
        return m.group(1) if m else None
    want = {t.upper() for t in types}
    found = {}
    for t in want:
        n = declared(f"{folder}\\{t}.fbi")
        if n and n.upper() == t:
            found[t] = n
    if want - found.keys():
        for path in sorted(vfs.names(folder)):
            n = path.endswith(".fbi") and declared(path)
            if n and n.upper() in want:
                found.setdefault(n.upper(), n)
    missing = sorted(want - found.keys())
    if missing:
        die(f"no unit {', '.join(missing)} in this game's {folder} folder")
    return found


def units_section(units, name="units") -> str:
    """TADR's map-spawn [units] (tdraw.txt): Player is the start position, 1..10, so with fixed
    starts a scenario's seat N is Player N+1. XPos/ZPos are world units; TADR takes the height
    from the map."""
    rows = "".join(f"\t\t\t[unit{i}]\n\t\t\t\t{{\n\t\t\t\tUnitname={u['type']};\n\t\t\t\tIdent=;\n"
                   f"\t\t\t\tXPos={u['pos'][0]};\n\t\t\t\tYPos=0;\n\t\t\t\tZPos={u['pos'][1]};\n"
                   f"\t\t\t\tPlayer={u['owner'] + 1};\n\t\t\t\tHealthPercentage=100;\n\t\t\t\t}}\n"
                   for i, u in enumerate(units))
    return f"\t\t[{name}]\n\t\t\t{{\n{rows}\t\t\t}}\n"


def not_carried(exp) -> list:
    """What the scenario says that TADR's [units] cannot: said aloud, never dropped silently."""
    units = exp["units"]
    out_ = [f"{n} {what}" for what, n in (
        ("nanoframes (spawned complete)", sum(u["nanoframe"] is not None for u in units)),
        ("facings", sum(u["facing"] is not None for u in units)),
        ("healths", sum(u["health"] is not None for u in units)),
        ("kill counts", sum(bool(u["kills"]) for u in units)),
        ("stances or fire orders", sum(u["stance"] is not None or u["fire"] is not None for u in units)),
        ("stockpiles", sum(u["stock"] is not None for u in units)),
        ("cloaks", sum(bool(u["cloaked"]) for u in units)),
        ("order lists", sum(bool(u["orders"]) for u in units)),
        ("features", len(exp["features"]))) if n]
    s = exp["setup"]
    out_ += [k for k in ("objective", "res") if s.get(k)]
    if s.get("clear_features"):
        out_.append("clear_features")
    if s.get("switches"):
        out_.append("switches (" + ", ".join(sorted(s["switches"])) + ")")
    for p in s["players"]:
        kept = [k for k in ("storage", "share_metal", "share_energy", "ai") if p.get(k) is not None]
        if kept:
            out_.append(f"seat {p['slot']}'s " + ", ".join(kept))
    return out_ + (["camera"] if exp["camera"] else [])


def seat_counts(inst: Inst) -> dict:
    """{seat: live units} once in game, from the engine's own unit array (the pipe's roster): the
    map spawn's result whatever the DLL logs about it."""
    counts = {}
    for u in roster(Pipe(inst))["units"]:
        counts[u["owner"]] = counts.get(u["owner"], 0) + 1
    return counts


def cmd_scenario_play(a):
    """A scenario file played from the start under TADR: its units become the [units] of a copy
    of its map, spawned by TADR's map-spawn feature for each seat at the level start, in place of
    the commander the game would start with. Seats, their count and the unit limit are written as
    the file says; the skirmish starts with fixed positions, which is what makes seat N the [units]
    Player N+1; and the units each seat got are checked against the file."""
    from . import hpipack, scenario
    from .archive import Vfs
    inst = Inst(a.name)
    mod = inst.mod
    plat.require_stopped(inst)
    exp = scenario.compile_file(a.scenario, launching=True)
    s = exp["setup"]
    if not s["map"] or not s["players"]:
        die(f"{exp['name']}: a scenario for TADR names its map and its players")
    if s["starts"] == "random":
        die(f"{exp['name']}: starts random -- TADR's [units] are per start position, so seats start fixed")
    g = inst.gamedir
    if a.map_archive:
        place(g, Path(a.map_archive).name, Path(a.map_archive).expanduser().resolve())
    name = mod.get("units_section", "units")
    with Vfs(g, archive=mod["archive"]) as vfs:
        ota, tnt = (vfs.open(f"maps\\{s['map']}.{ext}") for ext in ("ota", "tnt"))
        spelled = unit_names(vfs, name, {u["type"] for u in exp["units"]})
    if not ota or not tnt:
        die(f"no map {s['map']!r} in {a.name} (--map-archive names the archive it is in)")
    ota = ota[0].decode("latin-1")
    seats = max(p["slot"] for p in s["players"]) + 1
    starts = len(set(re.findall(r"(?i)StartPos(\d+)", ota)))
    if starts < seats:
        die(f"{s['map']} has {starts} start positions; the scenario seats {seats}")
    units = [dict(u, type=spelled[u["type"].upper()]) for u in exp["units"]]
    section = units_section(units, name).replace("\n", "\r\n")      # the map file is CRLF
    bodies = list(schema_bodies(ota))
    own = re.compile(rf"(?i)\[(units|{re.escape(name)})\]")
    if not bodies or any(own.search(ota[b:e]) for b, e in bodies):
        die(f"{s['map']}: no [Schema] block, or one with [units] of its own already")
    for b, e in reversed(bodies):
        ota = ota[:e] + section + ota[e:]
    maps = find_entry(g, "maps") or g / "maps"
    maps.mkdir(exist_ok=True)
    files = {"ota": ota.encode("latin-1"), "tnt": tnt[0]}
    for ext, data in files.items():
        replace_file(maps / f"{SCENARIO_MAP}.{ext}", data)
    if mod.get("packed_maps"):
        tree = {}
        for ext, data in files.items():
            hpipack.insert(tree, f"maps/{SCENARIO_MAP}.{ext}", data)
        replace_file(g / "tadr-scenario.ufo", hpipack.build(tree))
    plat.reg_set(inst, {inst.meta()["regkey"]: {"NumSkirmishPlayers": seats}})
    from .cli import run_verb
    launch = ["launch", a.name, "--map", SCENARIO_MAP,
              "--shield" if inst.meta().get("shield", True) else "--no-shield"]
    launch += [f"--player={p}" for p in scenario.player_flags(s)]
    launch += ["--headless"] * a.headless + ["--sound"] * a.sound
    for opt, value in (("--speed", a.speed), ("--unit-limit", s["unit_limit"])):
        if value is not None:
            launch += [opt, value]
    run_verb(*launch)
    skirmish = ["skirmish", a.name, "--timeout", a.timeout, "--location", "fixed",
                "--mapping", "unmapped" if s["mapping"] is False else "mapped"]
    for key, value in (("los", s["los"]), ("difficulty", s["difficulty"]),
                       ("commander", {True: "ends", False: "continues"}.get(s["commander_death"]))):
        if value is not None:
            skirmish += [f"--{key}", value]
    run_verb(*skirmish)
    want = {p["slot"]: sum(u["owner"] == p["slot"] for u in exp["units"]) for p in s["players"]}
    got = seat_counts(inst)
    rows = [(seat, n, got.get(seat, 0)) for seat, n in sorted(want.items()) if n]
    print(f"{exp['name']}: {exp['counts']['units']} units on {s['map']}")
    for seat, n, alive in rows:
        print(f"  seat {seat}: {alive} of {n} in game")
    skipped = not_carried(exp)
    if skipped:
        print("not carried by TADR's [units]: " + ", ".join(skipped))
    off = [r for r in rows if r[2] != r[1]]      # fewer is a failed spawn, more a start the file did not ask for
    if off:
        die(f"{len(off)} seat(s) did not get exactly the units the scenario gives them")


# ------------------------------------------------------------------------------------ the end

def cmd_quit(a):
    """End the game the way quitting does (the pipe's exit_game), so every module's Shutdown()
    writes its last lines, then clean up what launch started. No reply comes: the pipe closes."""
    inst = Inst(a.name)
    p = Pipe(inst)
    p.send("exit_game")
    deadline = time.monotonic() + a.timeout
    while plat.game_pids(inst) and time.monotonic() < deadline:
        time.sleep(0.5)
    ended = not plat.game_pids(inst)
    plat.stop(inst)
    if not ended:
        die(f"{a.name}: the game did not exit within {a.timeout}s; stopped it")
    print(f"quit {a.name}")


def cmd_stop(a):
    inst = Inst(a.name)
    inst.meta()
    plat.stop(inst)
    print(f"stopped {a.name}")


def cmd_status(a):
    inst = Inst(a.name)
    meta = inst.meta()
    res = {"name": a.name, "mod": meta["mod"], "running": bool(plat.game_pids(inst)),
           "pipe": inst.broker_path.exists(), **inst.run_state()}
    if res["pipe"] and res["running"]:
        res["progress"] = Pipe(inst).progress()
    out(res, True)


def cmd_ls(a):
    rows = []
    for d in sorted(INSTANCES.iterdir()) if INSTANCES.exists() else ():
        if (d / "instance.json").exists():
            inst = Inst(d.name)
            m = inst.meta()
            rows.append({"name": d.name, "mod": m["mod"], "running": bool(plat.game_pids(inst)),
                         "dll": m["dll"]})
    out(rows, a.json, human="\n".join(f"{r['name']:<24} {r['mod']:<11} {'running' if r['running'] else '-':<8} {r['dll']}"
                                      for r in rows) or "no instances")


def cmd_rm(a):
    inst = Inst(a.name)
    inst.meta()
    if not a.force and (plat.game_pids(inst) or inst.broker_path.exists()):
        die(f"{a.name} is running (tadr-cli stop {a.name}, or --force)")
    plat.stop(inst, must=True)   # a stopped instance too: under Wine its prefix's server may outlive the game
    plat.forget(inst)
    shutil.rmtree(inst.dir)
    print(f"removed {a.name}")


def cmd_firewall(a):
    """Windows Firewall rules for instances' TotalA.exe, so a network game does not make Windows ask."""
    if not WINDOWS:
        die("Windows Firewall is Windows': under Wine a network game asks nothing")
    names = {os.path.normcase(n): n for n in a.names}
    insts = [Inst(n) for n in names.values()]
    for inst in insts:
        inst.meta()
    admin = plat.is_admin()
    todo, refused = [], []
    for inst in insts:                      # reading a rule needs no rights: only what needs doing
        if plat.has_firewall_rule(inst) != a.remove:
            print(f"{inst.name}: " + ("no rule to remove" if a.remove else
                                      f"has its rule \"{plat.firewall_rule_name(inst)}\" already"))
        elif not admin:
            todo.append(inst)
        elif a.remove and plat.remove_firewall_rule(inst):
            print(f"{inst.name}: rule removed; Windows Firewall will ask at its next network game")
        elif not a.remove and plat.add_firewall_rule(inst):
            print(f"{inst.name}: rule \"{plat.firewall_rule_name(inst)}\" added; connections from other "
                  f"machines are blocked and Windows Firewall will not ask")
        else:
            refused.append(inst.name)
            print(f"{inst.name}: " + ("netsh refused to remove its rule" if a.remove else plat.NETSH_REFUSED))
    sys.stdout.flush()                  # the lines above come before an error below, piped or not
    if todo:
        die(f"a firewall rule needs administrator rights: run {plat.firewall_commands(todo, a.remove)}")
    if refused:
        die(f"netsh refused for {' '.join(refused)}")


def cmd_pipe(a):
    p = Pipe(Inst(a.name))
    reply = p.ask(" ".join(a.command))
    print(reply)
    return 0 if reply.startswith("OK") else 1


# ------------------------------------------------------------------------------------------- build

def vswhere_msbuild() -> str:
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / \
        "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.is_file():
        r = subprocess.run([str(vswhere), "-latest", "-products", "*", "-requires", "Microsoft.Component.MSBuild",
                            "-find", r"MSBuild\**\Bin\MSBuild.exe"], capture_output=True, text=True)
        hit = r.stdout.strip().splitlines()
        if hit:
            return hit[0]
    return shutil.which("msbuild") or die("no MSBuild: install Visual Studio (or its Build Tools) with C++")


def cmd_build(a):
    """The pipe build of tdraw.dll for one config, beside the plain one: Windows with Visual Studio's
    MSBuild, Linux with msvc-wine (scripts/build-linux.sh). Under Wine the relay is built too."""
    checkout = checkout_at(a.tadr)
    configs = CONFIGS if a.config == "all" else [a.config]
    for config in configs:
        sub = f"{config}-tadr_debug_pipe"
        if WINDOWS:
            dd = checkout / "src" / "DDraw"
            # MSBuild splits /p values at ';', so the second define travels escaped (%3B)
            argv = [vswhere_msbuild(), str(dd / "ddraw.vcxproj"), "/m", "/nologo", "/v:minimal",
                    "/p:Configuration=ReleasePublic", "/p:Platform=x86",
                    f"/p:TDRAW_CONFIG=TDRAW_CONFIG_{config.upper()}%3BTADR_DEBUG_PIPE",
                    f"/p:OutDir=Public\\{sub}\\", f"/p:IntDir=Release\\{sub}\\"]
        else:
            argv = ["bash", str(HERE.parent / "build-linux.sh"), str(checkout), config, "-DTADR_DEBUG_PIPE"]
        if subprocess.run(argv).returncode:
            die(f"the {config} build failed")
    if not WINDOWS and subprocess.run(["bash", str(HERE.parent / "build-linux.sh"), str(checkout),
                                       "--relay"]).returncode:
        die("the relay build failed")
    print("built " + ", ".join(str(build_paths(checkout, c, next(m for m in MODS.values() if m["config"] == c))["dll"])
                               for c in configs))
