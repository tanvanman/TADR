"""The verbs that read the game or set one of its live states: `roster`, `peek`, `eye`, `shield`,
`switches`, `shot`, `wait`, `crash` and `log`."""
import os
import re
import time
from pathlib import Path

from . import core, plat
from .core import (FIRST_CHANCE, CrashWatch, Inst, Pipe, crash_summary, die, error_log, log_path, out,
                   pattern, ta_report)
from .pcx import read_pcx
from .png import write_png
from .scenario import SCN_SWITCHES


# ------------------------------------------------------------------------------------- roster

def cmd_roster(args):
    """The live units, walked at the next in-play frame, with the eye they were projected from."""
    r = core.roster(Pipe(Inst(args.name)))
    units, eye = r["units"], r["eye"]
    out({"name": args.name, "eye": eye, "units": units}, args.json,
        human="\n".join(f"u{u['id']:<4} {u['type']:<10} own={u['owner']} idx={u['engine_index']:<4} "
                        f"world={u['world']} screen={u['screen']}" for u in units)
        or "no units")


# --------------------------------------------------------------------------------------- peek

PEEK_RX = re.compile(r"^peek: (?P<spec>\S+) (?:@0x(?P<addr>[0-9A-Fa-f]{8}) )?= (?P<value>.*)$")


def _peek(inst: Inst, specs) -> list:
    """One row a spec, in the order asked; the rows end at the first answer that does not parse
    (a spec with whitespace in it)."""
    plat.require_running(inst)
    p = Pipe(inst)
    rows = []
    for s in specs:
        m = PEEK_RX.match(core.peek(p, s))
        if not m:
            break
        rows.append({"spec": m.group("spec"),
                     "addr": int(m.group("addr"), 16) if m.group("addr") else None,
                     "value": m.group("value")})
    return rows


def cmd_peek(args):
    rows = _peek(Inst(args.name), args.specs)
    if not rows:
        die("no peek lines — is the game past its first frame?")
    out({"name": args.name, "peeks": rows}, args.json,
        human="\n".join(f"{r['spec']:<24} "
                        f"{'0x%08X' % r['addr'] if r['addr'] is not None else '':<12} "
                        f"{r['value']}" for r in rows))


# ------------------------------------------------------------------------------ eye and shield

def cmd_eye(args):
    core.eye(Pipe(Inst(args.name)), *(() if args.release else (args.x, args.y)))
    out({"name": args.name, "eye": None if args.release else [args.x, args.y]}, args.json,
        human="camera hold released" if args.release else f"camera held at {args.x},{args.y}")


def cmd_shield(args):
    """Arm or disarm the input firewall live, or report it; the setting is kept in the instance's
    metadata."""
    inst = Inst(args.name)
    meta = inst.meta()
    on = core.shield(Pipe(inst), None if args.state is None else args.state == "on")
    meta["shield"] = on
    inst.save_meta(meta)
    out({"name": args.name, "shield": on}, args.json,
        human=(f"{args.name}: hardware input BLOCKED (only tadr-cli drives it)" if on else
               f"{args.name}: hardware input allowed — the human's keyboard and mouse "
               f"reach the game"))


# ----------------------------------------------------------------------------------- switches
#
# SoftwareDebugMode, a u16 at TAdynmemStruct+0x37F2F (tamem.h), name-keyed to its bits: a live
# verb on any game, because A/B-ing a switch on one running game is how a switch's effect is
# measured.

SW_STATES = {"on": True, "off": False, "1": True, "0": False,
             "true": True, "false": False, "yes": True, "no": False}


def cmd_switches(args):
    inst = Inst(args.name)
    plat.require_running(inst)
    wants = []
    for spec in args.flags or []:
        name, _, state = spec.partition("=")
        name = name.lower()
        if name not in SCN_SWITCHES:
            die(f"no engine switch named {name!r} — "
                f"one of {', '.join(sorted(SCN_SWITCHES))}")
        if not _:
            die(f"{spec!r}: say {name}=on or {name}=off")
        if state.lower() not in SW_STATES:
            die(f"{spec!r}: {state!r} is not on/off")
        wants.append(f"{name}={int(SW_STATES[state.lower()])}")
    res = core.switches(Pipe(inst), wants)
    res["name"] = args.name
    bits = res.get("bits") or {}
    changed = [k for k, v in bits.items()
               if bool(res.get("before", 0) & SCN_SWITCHES[k]) != v]
    res["changed"] = changed
    human = (f"SoftwareDebugMode 0x{res.get('after', 0):04X} "
             f"(was 0x{res.get('before', 0):04X})\n"
             + "  ".join(f"{k}={'on' if v else 'off'}" for k, v in sorted(bits.items())))
    if changed:
        human += f"\nchanged: {', '.join(sorted(changed))}"
    out(res, args.json, human=human)
    if not res.get("ok"):
        raise SystemExit(1)


# --------------------------------------------------------------------------------------- shot

# TADR's window procedure writes the engine's back buffer, with TA's palette, as a PCX into
# <root>\screenshots\ when Ctrl+F9 or Print Screen comes up (iddrawsurface.cpp,
# IDDrawSurface::ScreenShot and CreateFileName), on TA's thread while it handles the key. `input`
# returns once that message has been handled, so the file is complete when it does. The picture is
# the engine's own, whatever presents it: a renderer, a covered, minimised or fullscreen window, a
# private display. <root> is the engine's string at main+0x38A53, the game's folder and the
# player's folder in it (CreateFileName reads the same string). The engine sets it once, early in
# its start: until then it is empty and the file would go to the drive's root, so `shot` presses
# the key only once the string names a folder inside the instance.
SHOT_KEY = "ctrl+f9"
OFF_ROOT_DIR = 0x38A53
ROOT_DIR_MAX = 260
ROOT_DIR_WAIT_S = 60


def shot_dir(inst: Inst, p: Pipe) -> Path:
    deadline = time.monotonic() + ROOT_DIR_WAIT_S
    while True:
        try:
            at = core.read_u32(p, core.MAIN_PTR) + OFF_ROOT_DIR
            raw = b"".join(core.read_bytes(p, at + o, 64) for o in range(0, ROOT_DIR_MAX, 64)).split(b"\0", 1)[0]
        except core.Unreadable:   # the main struct is not allocated yet
            raw = b""
        if raw:
            break
        if time.monotonic() > deadline:
            die(f"{inst.name}: the engine has not set its root folder (main+0x{OFF_ROOT_DIR:X}) "
                f"in {ROOT_DIR_WAIT_S}s")
        time.sleep(0.25)
    root = plat.host_path(inst, raw.decode("mbcs" if core.WINDOWS else "latin-1"))
    if not root.resolve().is_relative_to(inst.gamedir.resolve()):
        die(f"{inst.name}: the engine's root folder {root} is outside the instance")
    return root / "screenshots"


def pcx_files(folder: Path) -> set:
    return {e for e in folder.iterdir() if e.suffix.lower() == ".pcx"} if folder.is_dir() else set()


def cmd_shot(args):
    """The game's screen as the engine drew it, a PNG of the game's own size."""
    inst = Inst(args.name)
    dest = Path(args.output).expanduser() if args.output else (
        inst.gamedir / "Screenshots" / time.strftime("tadr-%Y%m%d-%H%M%S.png"))
    p = Pipe(inst)
    folder = shot_dir(inst, p)
    before = pcx_files(folder)
    core.send_input(p, [SHOT_KEY])
    new = pcx_files(folder) - before
    if len(new) != 1:
        die(f"{inst.name}: TADR wrote {len(new)} screenshots into {folder} for {SHOT_KEY}, not one "
            "(its key handler is off while TADR's features are off: DataShare->ehaOff)")
    pcx = new.pop()
    try:
        w, h, rgb = read_pcx(pcx)
    except ValueError as e:
        die(str(e))
    dest.parent.mkdir(parents=True, exist_ok=True)
    write_png(dest, w, h, rgb)
    pcx.unlink()
    out({"name": args.name, "path": str(dest), "size": [w, h]}, args.json, human=str(dest))


# ------------------------------------------------------------------------------ crash and wait
#
# TA's own handler writes its report into ErrorLog.txt beside the exe when the game faults, and then
# holds the process in its message box. TADR's CrashTrace adds first-chance reports to the same
# file, which are not crashes (core.TA_CRASH). Each instance has its own game folder and `launch`
# removes the last run's file, so a report there is this instance's, and this run's.

def cmd_crash(args):
    """Report the last crash TA recorded for this instance."""
    inst = Inst(args.name)
    inst.meta()
    path = error_log(inst)
    try:
        text = path.read_text(errors="replace")
    except FileNotFoundError:
        text = None
    except OSError as e:
        die(f"{inst.name}: {path} cannot be read ({e})")
    report = text and ta_report(text)
    first = text.count(FIRST_CHANCE) if text else 0
    if report:
        summary = crash_summary(inst, report)
        out({"name": inst.name, "crashed": True, "report": summary, "first_chance": first, "log": str(path)},
            args.json, human=summary)
        return
    why = (f"no {path.name}" if text is None else
           f"{path.name} holds {first} first-chance report(s) of TADR's CrashTrace, not a crash" if first else
           f"{path.name} holds no crash report")
    out({"name": inst.name, "crashed": False, "first_chance": first}, args.json,
        human=f"no crash recorded for {inst.name} ({why})")


def cmd_wait(args):
    """Block until a regex appears in a new line of tdrawlog.txt."""
    inst = Inst(args.name)
    inst.meta()
    rx = pattern(args.pattern)
    path = log_path(inst)
    try:
        with open(path, "rb") as f:        # fstat, as below: the identity is taken one way only
            st = os.fstat(f.fileno())
        log_id, pos = (st.st_dev, st.st_ino), st.st_size
    except FileNotFoundError:
        log_id, pos = None, 0
    rest = b""
    watch = CrashWatch(inst)
    deadline = time.monotonic() + args.timeout
    while time.monotonic() < deadline:
        try:
            with open(path, "rb") as f:
                st = os.fstat(f.fileno())  # the file read, not whatever the name holds a moment later
                if (st.st_dev, st.st_ino) != log_id or st.st_size < pos:   # a new log (a relaunch)
                    pos, rest, log_id = 0, b"", (st.st_dev, st.st_ino)
                f.seek(pos)
                chunk = f.read()
        except FileNotFoundError:          # not written yet, or a relaunch removed it a moment ago
            chunk = b""
        pos += len(chunk)
        *lines, rest = (rest + chunk).split(b"\n")
        for line in lines:
            line = line.decode("utf-8", "replace").rstrip("\r")
            if rx.search(line):
                out({"name": args.name, "matched": line}, args.json, human=line)
                return
        watch.die_if_crashed(f"/{args.pattern}/")
        time.sleep(0.25)
    die(f"timeout waiting for /{args.pattern}/")


# ---------------------------------------------------------------------------------------- log

def cmd_log(args):
    """tdrawlog.txt: its last `--tail` lines, of those matching `--grep` when given."""
    log = log_path(Inst(args.name))
    if not log.exists():
        die("no tdrawlog.txt yet")
    pat = pattern(args.grep) if args.grep else None
    lines = [line.rstrip() for line in log.read_text(errors="replace").splitlines()]
    lines = [line for line in lines if not pat or pat.search(line)]
    lines = lines[-args.tail:] if args.tail else lines
    out({"name": args.name, "lines": lines}, args.json, human="\n".join(lines))
