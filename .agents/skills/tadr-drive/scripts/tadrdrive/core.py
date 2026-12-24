"""What every part of tadr-drive shares: where instances live, the mods it knows, an instance's
record, and the client of an instance's pipe broker with the driving helpers built on it.

A TADR instance is a folder of its own: a copy of a game folder the user plays TADR from (its
archives and media linked, everything else copied), with a tdraw.dll built with TADR_DEBUG_PIPE
put in. The game serves TADR's debug pipe, `\\\\.\\pipe\\tadr-<name>` (src/DDraw/DebugPipeServer.cpp,
PipeDriving.cpp): one line a command, one line a reply. The pipe takes one client for the game's
life, so `launch` starts a broker (broker.py) that is that client and serves the pipe to any
number of tadr-drive commands on a loopback TCP port; this module is their side of it.
"""
import json
import os
import re
import shutil
import socket
import sys
import time
from pathlib import Path

WINDOWS = os.name == "nt"

HERE = Path(__file__).resolve().parent
# .agents/skills/tadr-drive/scripts/tadrdrive/core.py: the repository holding the skill
REPO = HERE.parents[4]
SKILL = HERE.parents[1]
# The developer's own settings, beside SKILL.md and never committed (.gitignore): what differs from
# one machine to the next, such as where Microsoft's DirectPlay files and the game folders are.
LOCAL_CONFIG = SKILL / "local.json"


def data_home() -> Path:
    if os.environ.get("TADR_DRIVE_HOME"):
        return Path(os.environ["TADR_DRIVE_HOME"]).expanduser().absolute()
    if WINDOWS:
        return Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData" / "Local")) / "tadr-drive"
    return Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local" / "share")) / "tadr-drive"


HOME = data_home()
INSTANCES = HOME / "instances"


def local_config() -> dict:
    """local.json's settings, {} when there is no file (references/local-config.md)."""
    try:
        data = json.loads(LOCAL_CONFIG.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}
    except ValueError as e:
        die(f"{LOCAL_CONFIG} is not JSON: {e}")
    if not isinstance(data, dict):
        die(f"{LOCAL_CONFIG} holds {type(data).__name__}, not an object")
    return data


def die(msg: str):
    print(f"tadr-cli: {msg}", file=sys.stderr)
    raise SystemExit(2)


def warn(msg: str):
    print(f"tadr-cli: {msg}", file=sys.stderr)


def out(data, as_json: bool, human=None):
    if as_json:
        print(json.dumps(data, indent=2, default=str))
    elif human is not None:
        print(human)
    elif isinstance(data, str):
        print(data)
    else:
        print(json.dumps(data, indent=2, default=str))


def is_checkout(path: Path) -> bool:
    return (path / "src" / "DDraw" / "DebugPipeServer.cpp").is_file()


def checkout(arg) -> Path:
    """The TADR checkout `--tadr` names, or the one holding this skill."""
    path = Path(arg).expanduser().resolve() if arg else REPO
    if not is_checkout(path):
        die(f"{path}: --tadr names a TADR checkout")
    return path


# ------------------------------------------------------------------------------------------- mods

TA_KEY = r"Software\Cavedog Entertainment\Total Annihilation"
# What each game folder holds and how its exe finds TADR (src/DDraw/config_*.h names the configs):
# `config` the build the DLL is made with; `regkey` where its game keeps its settings, under
# HKEY_CURRENT_USER; `ota_ini` whether the checkout's totala.ini goes in beside the DLL built
# from it, under the name the exe reads (ini_name); `options` the file whose [Preferences]
# UnitLimit the game reads; `archive` the archive a mod's Patch Loader mounts ahead of the exe's
# own patterns; `dll` and `recorder` the names the exe imports TADR's two DLLs by, `recorder_src`
# the recorder's name in the checkout's src/Recorder/dist/<config>/ where it differs;
# `packed_maps` a game that lists only the maps in its archives, so a scenario's map goes into an
# archive of its own; `units_section` the map section its parser (0x436C30) reads
# a map's units from, which is its unit folder's name; `marker` a file whose presence names the mod.
#   ProTA 4.8 and Total Mayhem: the stock exe, whose Patch Loader dplayx.dll mounts the mod's
#   archive and moves the registry. Escalation: its exe imports TADR as TAESC.dll and the recorder
#   as eplayx.dll. TA Zero: ZDRAW.dll and ZPLAYX.dll, tazero.ini, unit folder ZUnits. Twilight: the
#   3.9.02-shaped exe reading ta.ini. BTA: TADR's bta build on the base game, its recorder
#   bplayx.dll loaded as tplayx.dll.
MODS = {
    "ota":        {"config": "ota", "regkey": TA_KEY, "ota_ini": True, "options": "totala.ini",
                   "archive": None, "dll": "tdraw.dll", "recorder": "tplayx.dll", "marker": None},
    "bta":        {"config": "bta", "regkey": TA_KEY, "ota_ini": True, "options": "totala.ini",
                   "archive": None, "dll": "tdraw.dll", "recorder": "tplayx.dll",
                   "recorder_src": "bplayx.dll", "marker": None},
    "prota":      {"config": "prota", "regkey": r"Software\ProTA\Total Annihilation", "ota_ini": False,
                   "options": "ProTA.ini", "archive": "ProTA.gp3", "dll": "tdraw.dll",
                   "recorder": "tplayx.dll", "marker": "ProTA.gp3"},
    "mayhem":     {"config": "mayhem", "regkey": r"Software\TotalM\Total Annihilation", "ota_ini": False,
                   "options": "mayhem.ini", "archive": "mayhem.gp3", "dll": "tdraw.dll",
                   "recorder": "tplayx.dll", "marker": "mayhem.gp3"},
    "escalation": {"config": "escalation", "regkey": r"Software\TA Esc\Total Annihilation",
                   "ota_ini": False, "options": "TAESC.ini", "archive": "TAESC.gp3", "dll": "TAESC.dll",
                   "recorder": "eplayx.dll", "packed_maps": True,
                   "units_section": "unitsE", "marker": "TAESC.gp3"},
    "tazero":     {"config": "tazero", "regkey": r"Software\TA Zero\Total Annihilation", "ota_ini": False,
                   "options": "TAZero.ini", "archive": None, "dll": "zdraw.dll", "recorder": "zplayx.dll",
                   "units_section": "ZUnits", "marker": "zdraw.dll"},
    "twilight":   {"config": "twilight", "regkey": TA_KEY, "ota_ini": False, "options": "TA.ini",
                   "archive": None, "dll": "tdraw.dll", "recorder": "tplayx.dll", "marker": None},
}


CONFIGS = sorted({m["config"] for m in MODS.values()})   # the tdraw.dll builds, one per mod family


def find_entry(folder: Path, name: str) -> "Path | None":
    """`name` in `folder`, matched without case as Windows matches it."""
    want = name.lower()
    try:
        return next((e for e in folder.iterdir() if e.name.lower() == want), None)
    except FileNotFoundError:
        return None


def detect_mod(game: Path) -> str:
    """The mod a game folder holds, from a file only that mod ships; OTA when none is there.
    Twilight and BTA ship none of their own and are named with --mod."""
    hits = [m for m, d in MODS.items() if d["marker"] and find_entry(game, d["marker"])]
    if len(hits) > 1:
        die(f"{game} holds the files of several mods ({', '.join(hits)}); name one with --mod")
    return hits[0] if hits else "ota"


def ini_name(folder: Path, mod: dict) -> str:
    """The options file the game in `folder` reads. A mod's has one name; an OTA or BTA folder's exe
    has its own, `totala.ini` or `ta.ini` by its release, at 0x5098A3 (TADR's TAIniStr)."""
    exe = find_entry(folder, "TotalA.exe")
    if not mod["ota_ini"] or exe is None:
        return mod["options"]
    from .archive import VfsError, exe_cstr
    try:
        name = exe_cstr(exe.read_bytes(), 0x5098A3, 32)
    except VfsError:
        return mod["options"]
    return name if re.fullmatch(r"[\w-]+\.ini", name) else mod["options"]


def build_paths(checkout: Path, config: str, mod: dict) -> dict:
    """Where a checkout's build puts what an instance runs (references/building.md)."""
    dd = checkout / "src" / "DDraw"
    return {"dll": dd / "Public" / f"{config}-tadr_debug_pipe" / "tdraw.dll",
            "relay": dd / "Release" / "tadrpipe" / "tadrpipe.exe",
            "recorder": checkout / "src" / "Recorder" / "dist" / config / mod.get("recorder_src", mod["recorder"]),
            "ini": dd / "totala.ini"}


# --------------------------------------------------------------------------------------- instances

NAME_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,39}")


class Inst:
    def __init__(self, name: str):
        if not NAME_RE.fullmatch(name):
            die(f"{name!r}: an instance name is letters, digits, '_', '.' and '-', at most 40")
        self.name = name
        self.dir = INSTANCES / name
        self.gamedir = self.dir / "game"
        self.prefix = self.dir / "prefix"          # Linux: the instance's own Wine prefix
        self.meta_path = self.dir / "instance.json"
        self.run_path = self.dir / "run.json"      # what `launch` started, for stop
        self.broker_path = self.dir / "broker.json"  # the broker's port and token, once it accepts
        self.broker_id_path = self.dir / "broker-id.json"  # its own pid and start, from its first moment

    @property
    def exists(self) -> bool:
        return self.meta_path.exists()

    def meta(self) -> dict:
        try:
            return json.loads(self.meta_path.read_text())
        except FileNotFoundError:
            die(f"no such instance {self.name!r} (tadr-cli ls)")

    def save_meta(self, meta: dict):
        write_json(self.meta_path, meta)

    @property
    def mod(self) -> dict:
        return MODS[self.meta()["mod"]]

    def run_state(self) -> dict:
        return read_json(self.run_path)

    def broker(self) -> dict:
        return read_json(self.broker_path)

    def broker_ids(self) -> list:
        """(pid, start) of the broker as `launch` spawned it and as it names itself: on Windows a
        venv's python.exe is a launcher whose child is the broker, so the two can differ."""
        st, me = self.run_state(), read_json(self.broker_id_path)
        return [(st.get("broker"), st.get("broker_started")), (me.get("pid"), me.get("started"))]

    def game_env(self) -> dict:
        """The variables the pipe build of TADR reads on both platforms: the instance's pipe, its
        shield and the name its window title starts with (PipeIsolation.cpp)."""
        return {"TADR_PIPE_NAME": f"tadr-{self.name}",
                "TADR_PIPE_SHIELD": "1" if self.meta().get("shield", True) else "0",
                "TADR_INSTANCE": self.name}


def read_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text())
    except (FileNotFoundError, ValueError):
        return {}


def _replace(path: Path, write):
    """`write(tmp)` under a temporary name beside `path`, then renamed over it: a reader never sees
    half of it, a link already there is replaced, never written through, and a failed write
    leaves no temporary file behind."""
    tmp = path.with_name(f".{path.name}.{os.getpid()}.tmp")
    try:
        write(tmp)
        os.replace(tmp, path)
    except BaseException:
        tmp.unlink(missing_ok=True)
        raise


def replace_file(path: Path, data: bytes):
    _replace(path, lambda tmp: tmp.write_bytes(data))


def replace_with_copy(path: Path, src: Path):
    """replace_file with `src`'s bytes, times and mode, streamed rather than read whole."""
    _replace(path, lambda tmp: shutil.copy2(src, tmp))


def write_json(path: Path, data: dict):
    replace_file(path, json.dumps(data, indent=2).encode())


def set_ini_keys(path: Path, section: str, keys: dict, line: str = "{k}={v}"):
    """`keys` set in `section` of an ini file, each replaced where it is, added at the section's
    top where not, written as `line`; the file's bytes and line endings are kept, and a file that
    does not exist is made with the one section. Text after a value's `;` (a comment) stays."""
    text = path.read_bytes().decode("latin-1") if path.exists() else f"[{section}]\r\n"
    m = re.search(rf"(?im)^\[{re.escape(section)}\][^\r\n]*(\r?\n|\Z)", text)
    if not m:
        die(f"{path.name} has no [{section}] section")
    eol = m.group(1) or ("\n" if "\n" in text and "\r\n" not in text else "\r\n")
    start = m.end()
    if not m.group(1):                   # the header is the file's last line
        text += eol
        start += len(eol)
    end = re.search(r"(?m)^\[", text[start:])
    body_end = start + end.start() if end else len(text)
    body = text[start:body_end]
    for k, v in keys.items():
        new = line.format(k=k, v=v)
        value = r"[^\r\n;]*;?" if new.endswith(";") else r"[^\r\n;]*"
        body, n = re.subn(rf"(?im)^[ \t]*{re.escape(k)}[ \t]*={value}", lambda _: new, body)
        if not n:
            body = new + eol + body
    replace_file(path, (text[:start] + body + text[body_end:]).encode("latin-1"))


def log_path(inst: Inst) -> Path:
    return inst.gamedir / "tdrawlog.txt"


def error_log(inst: Inst) -> Path:
    """TA's ErrorLog.txt, in the case it was made in: TADR's CrashTrace makes it as Errorlog.txt,
    and under Wine TA then writes into that file."""
    return find_entry(inst.gamedir, "ErrorLog.txt") or inst.gamedir / "ErrorLog.txt"


# The line TA's own handler writes into ErrorLog.txt when a fault ends the game. TADR's CrashTrace
# writes into the same file first-chance reports of faults the game may survive (one inside Windows'
# compatibility layer that the layer handles itself, a guarded probe of a module scan), each marked
# FIRST_CHANCE, so the file existing is not a crash: TA's report in it is.
TA_CRASH = "Exception handler called in"
FIRST_CHANCE = "(first-chance report"
TA_STACK_END = "Stack dump:"            # follows TA's "Call stack:" lines


def pattern(text: str) -> "re.Pattern":
    """A regex the user gave, or a refusal that says what is wrong with it."""
    try:
        return re.compile(text)
    except (re.error, OverflowError, RecursionError) as e:
        die(f"/{text}/: {e}")


def ta_report(text: str) -> "str | None":
    """TA's own crash report within ErrorLog.txt's text, or None: from its "<exe> caused an ..."
    line, two above TA_CRASH, to the next CrashTrace block (CrashTrace writes its block for the
    same fault first, and its exit line after). The first, if the run faulted twice."""
    i = text.find(TA_CRASH)
    if i < 0:
        return None
    head = text.rfind(" caused an ", 0, i)
    start = text.rfind("\n", 0, head) + 1 if head >= 0 else i
    end = text.find("\n=====", i)
    return text[start:end + 1] if end >= 0 else text[start:]


class CrashLog:
    """TA's crash report in an instance's ErrorLog.txt, read again only when the file changes: a
    wait polls it several times a second, and CrashTrace's reports can grow the file while the
    game plays on. A report there is this run's: `launch` removes the last run's file."""

    def __init__(self, inst: Inst):
        self.inst = inst
        self.path = None
        self.seen = None
        self.found = None

    def report(self) -> "str | None":
        try:
            if self.path is None:   # its name's case is the first writer's: look again until it is there
                self.path = find_entry(self.inst.gamedir, "ErrorLog.txt")
                if self.path is None:
                    return None
            st = self.path.stat()
            stamp = st.st_mtime_ns, st.st_size
            if stamp != self.seen:
                self.found = ta_report(self.path.read_text(errors="replace"))
                self.seen = stamp
        except FileNotFoundError:
            self.path = self.seen = self.found = None
        except OSError:
            pass            # held open by a writer for the moment: the next poll reads it
        return self.found


def crash_summary(inst: Inst, report: str) -> str:
    """One line of TA's crash report: where, what, and the top of the stack."""
    m = re.search(r"module (\S+?) at [0-9a-fA-F]+:([0-9a-fA-F]+)", report)
    where = f"{m.group(1)} at 0x{int(m.group(2), 16):06X}" if m else "unknown address"
    code = re.search(r"ExceptionCode = (\S+ - .+)", report)
    detail = re.search(r"(Access violation: .+)", report)
    # the whole lines of addresses under "Call stack:", eight to a line
    frames = re.search(r"^Call stack:\n((?:[0-9A-Fa-f]{8}(?:[ \t]+[0-9A-Fa-f]{8})*[ \t]*\n)+)", report, re.M)
    stack = frames.group(1).split()[:4] if frames else []
    msg = [f"{inst.name} CRASHED in {where}"]
    if code:
        msg.append(code.group(1).strip())
    if detail:
        msg.append(detail.group(1).strip())
    if stack:
        msg.append("stack: " + " <- ".join(f"0x{int(a, 16):06X}" for a in stack))
    return " | ".join(msg) + f" (full report: {error_log(inst)})"


class CrashWatch:
    """"The game died", polled beside whatever a wait waits for: TA's report in ErrorLog.txt (fast,
    and says where), and the process going away (a kill, or a fault TA's handler never saw).
    `had_pid`: the game was running when the wait began (by default, looked up)."""

    def __init__(self, inst: Inst, had_pid: "bool | None" = None):
        from . import plat
        self.inst = inst
        self.log = CrashLog(inst)
        self.had_pid = bool(plat.game_pids(inst)) if had_pid is None else had_pid
        self.next_poll = time.monotonic() + 0.5

    def die_if_reported(self, when: str, writing: bool = True):
        """TA's report alone (one stat once the file is there; a listing of the folder until then).
        `when`: how the report stands to what the caller waits for, which the message says.
        `writing`: the game may still be writing it, so a report without its stack yet gets up to
        2 s to finish; false when the process is known to be gone."""
        report = self.log.report()
        if report:
            settle = time.monotonic() + (2 if writing else 0)
            while TA_STACK_END not in report and time.monotonic() < settle:
                time.sleep(0.1)
                report = self.log.report() or report
            die(f"{crash_summary(self.inst, report)}, {when}")

    def die_if_crashed(self, what: str):
        """The report, and at most twice a second the process list. `what`: what is waited for."""
        from . import plat
        self.die_if_reported(f"while waiting for {what}")
        now = time.monotonic()
        if self.had_pid and now >= self.next_poll:
            self.next_poll = now + 0.5
            if not plat.game_pids(self.inst):
                self.die_if_reported(f"while waiting for {what}", writing=False)
                die(f"{self.inst.name} exited while waiting for {what} "
                    f"(no crash report from TA: killed, or a fault TA could not report)")


# ------------------------------------------------------------------------------------------ the pipe

# tadrpipe.exe (the Wine relay) reads its input with fgets into 4096 bytes, and the DLL's line
# buffer is 4096: a longer line would reach the game as two commands with two replies, and every
# later reply would answer the wrong request. The broker refuses one, on both platforms.
PIPE_LINE = 4095
# The longest any command waits on the game before the DLL itself answers ERR timeout
# (scenario_apply's 600 s, PipeDriving.cpp's command table), and a margin for the queue.
REPLY_BOUND_S = 660


class Pipe:
    def __init__(self, inst: Inst, timeout: "float | None" = None):
        """`timeout`: seconds a reply may take; by default REPLY_BOUND_S, past which the DLL would
        have answered with an error of its own, so a longer silence is a game that stopped"""
        self.inst = inst
        self.watch = CrashWatch(inst, had_pid=True)    # a broker serves it: it was launched
        # the broker writes broker.json, then marks itself serving: read in the other order, so a
        # broker seen serving was seen listed unless it has since ended
        serving = read_json(inst.broker_id_path).get("serving")
        b = inst.broker()
        if not b:
            self._no_pipe(listed=False, serving=serving)
        self.bound = REPLY_BOUND_S if timeout is None else timeout
        try:
            self.s = socket.create_connection(("127.0.0.1", b["port"]), timeout=5)
            self.s.sendall((b["token"] + "\n").encode())
        except OSError:                 # also a connection queued as the broker closes
            self._no_pipe(listed=True, serving=serving)
        self.s.settimeout(1.0)
        self.buf = b""

    def _no_pipe(self, listed: bool, serving: bool):
        """Why there is no pipe, and what to do. `listed`: broker.json named the broker, which
        writes it once the game's pipe accepts and removes it as it ends, and the broker did not
        answer. Without it, `launch` may still be starting the game (it records the broker after
        the game, and the broker waits for the game's pipe)."""
        from . import plat
        name = self.inst.name
        # launch records the broker in run.json after starting the game, and the broker marks
        # itself serving once broker.json is out: until then, launch is still at work. run.json
        # is read before the broker's own files, so a broker recorded since counts as alive.
        recorded = "broker" in self.inst.run_state()
        broker_alive = any(plat.same_process(pid, start) for pid, start in self.inst.broker_ids())
        running = bool(plat.game_pids(self.inst))
        launching = not listed and running and not serving and (broker_alive or not recorded)
        relaunch = f"tadr-cli stop {name}, then launch"
        if launching:
            when = "while its launch waits for the game's pipe"
        elif running:
            when = f"and TA's box holds the game ({relaunch})"
        else:
            when = f"in its last run; it is not running now (tadr-cli launch {name})"
        self.watch.die_if_reported(when, writing=running)
        if launching:
            die(f"{name}: no pipe yet (its launch has not finished; if no launch is running, {relaunch})")
        if broker_alive and listed:
            die(f"{name}: no pipe (its broker does not answer: busy with a long command, or ending; try "
                f"again, and if it never answers, {relaunch})")
        if running and broker_alive:
            die(f"{name}: no pipe (its broker is ending: the game is closing, or its pipe broke; if the "
                f"game stays, {relaunch})")
        if running:
            die(f"{name}: no pipe (its broker is gone while the game runs: {relaunch})")
        die(f"{name}: no pipe (not launched, or the game has ended)")

    def send(self, line: str):
        """A pipe that has closed is not an error here: ask's wait for the reply names it, and
        quit's exit_game closes it on purpose."""
        try:
            self.s.sendall((line + "\n").encode())
        except ConnectionError:
            pass
        except OSError as e:
            die(f"{self.inst.name}: could not send `{line[:40]}`: {e}")

    def ask(self, line: str) -> str:
        """The reply line. A game that crashed (TA's report in ErrorLog.txt: `launch` removes the
        last run's, and TA's handler writes one and then holds the process in its message box, so
        the pipe never closes) or that is gone ends the wait by name, as does a silence past the
        bound."""
        what = f"a reply to `{line[:40]}`"
        self.watch.die_if_reported(f"before `{line[:40]}` was sent")
        self.send(line)
        start = time.monotonic()
        while b"\n" not in self.buf:
            try:
                data = self.s.recv(65536)
            except socket.timeout:
                self.watch.die_if_crashed(what)
                if time.monotonic() - start > self.bound:
                    die(f"{self.inst.name}: no reply to `{line[:40]}` in {self.bound:g}s")
                continue
            except OSError:
                data = b""
            if not data:
                self.watch.die_if_reported(f"while waiting for {what}")
                die(f"{self.inst.name}: the pipe closed")
            self.buf += data
        reply, self.buf = self.buf.split(b"\n", 1)
        return reply.decode(errors="replace").rstrip("\r")

    def progress(self) -> int:
        reply = self.ask("get_progress")
        m = re.fullmatch(r"OK (-?\d+)", reply)
        if not m:
            die(f"get_progress: {reply}")
        return int(m.group(1))


# ----------------------------------------------------------------------------------------- driving
#
# The pipe's driving commands (src/DDraw/PipeDriving.cpp) as the verbs use them.

MAIN_PTR = 0x511DE8                  # the engine's main struct pointer (TAmainStruct_PtrPtr)
IN_GAME = 3                          # TADR's TAProcessEnum: TALobby 1, TALoading 2, TAInGame 3, TAExiting 4
INPUT_EVENTS = 1024                  # events a line, by token_events: under the DLL's 4096 a batch


def token_events(tok: str) -> int:
    """At most how many events the DLL makes of a token (PipeDriving.cpp, ParseToken): a wheel's
    notches plus its move, four modifiers around a key and its release, a click and its parking."""
    if not re.match(r"d?wheel:", tok):
        return 10
    m = re.fullmatch(r"d?wheel:(?:[+-]?\d+,[+-]?\d+,)?([+-]?\d+)", tok)
    if not m:
        die(f"{tok!r}: a wheel token is wheel:N or wheel:x,y,N")
    return abs(int(m[1])) + 1


def send_input(p: Pipe, tokens) -> int:
    """Send tokens and return once the engine has consumed every event they make (PipeDriving.cpp,
    THE INVARIANT): the events sent. A batch the game refused or abandoned is fatal."""
    tokens, events = list(tokens), 0
    while tokens:
        line, n, budget = "input", 0, 0
        while (tokens and budget + token_events(tokens[0]) <= INPUT_EVENTS
               and len(line) + 1 + len(tokens[0]) < PIPE_LINE - 1):
            budget += token_events(tokens[0])
            line += " " + tokens.pop(0)
            n += 1
        if not n:
            die(f"a token longer than the pipe's line: {tokens[0][:40]}...")
        reply = p.ask(line)
        m = re.fullmatch(r"OK done (\d+) events", reply)
        if not m:
            die(f"input: {reply}")
        events += int(m.group(1))
    return events


def json_reply(reply: str, what: str) -> dict:
    if not reply.startswith("OK {"):
        die(f"{what}: {reply}")
    return json.loads(reply[3:])


def gui(p: Pipe, soft: bool = False):
    """The gadget tree, or None with `soft` while there is no screen: before TA's window exists,
    and during a level load (PipeDriving.h, THE LOADER), `gui` waits out its bound."""
    reply = p.ask("gui")
    if soft and reply.startswith("ERR timeout"):
        return None
    snap = json_reply(reply, "gui")
    if snap.get("ok"):
        return snap
    if soft:
        return None
    die(f"no UI to read: {snap.get('error', 'unknown')}")


def catalogue(p: Pipe, kind: str) -> dict:
    """`units` or `features`: the types this install has, from the engine's own tables."""
    return json_reply(p.ask(kind), kind)


def roster(p: Pipe) -> dict:
    """The live units, with the eye they were projected from."""
    return json_reply(p.ask("roster"), "roster")


def eye(p: Pipe, x=None, y=None) -> str:
    """Pin the camera at (x, y) at every in-play frame, or release it (x None)."""
    reply = p.ask("eye release" if x is None else f"eye {x} {y}")
    if not reply.startswith("OK"):
        die(f"eye: {reply}")
    return reply[3:]


def shield(p: Pipe, on=None) -> bool:
    reply = p.ask("shield" if on is None else f"shield {'on' if on else 'off'}")
    if reply not in ("OK on", "OK off"):
        die(f"shield: {reply}")
    return reply == "OK on"


def switches(p: Pipe, wants) -> dict:
    """SoftwareDebugMode's named bits set as `name=0|1` asks, on TA's thread."""
    return json_reply(p.ask(" ".join(["switches", *wants])), "switches")


class Unreadable(Exception):
    """The game's memory at that address is not mapped (yet): a screen still being built."""


def read_bytes(p: Pipe, addr: int, n: int) -> bytes:
    reply = p.ask(f"dump_bytes 0x{addr:X} {n}")
    if reply == "ERR unreadable":
        raise Unreadable(f"0x{addr:X}")
    if not reply.startswith("OK "):
        die(f"dump_bytes 0x{addr:X}: {reply}")
    return bytes.fromhex("".join(reply.split()[1:]))


def read_u32(p: Pipe, addr: int, n: int = 4) -> int:
    return int.from_bytes(read_bytes(p, addr, n), "little")


def main_read(p: Pipe, off: int, n: int = 4) -> int:
    """A field of the engine's main struct: main+`off`, `n` bytes."""
    return read_u32(p, read_u32(p, MAIN_PTR) + off, n)


PEEK_MAX = 256


def _hex(spec: str, i: int):
    """An optional 0x, then hex digits: (value, end), or (None, i)."""
    j = i + 2 if spec[i:i + 2].lower() == "0x" else i
    k = j
    while k < len(spec) and spec[k] in "0123456789abcdefABCDEF":
        k += 1
    return (int(spec[j:k], 16) & 0xFFFFFFFF, k) if k > j else (None, i)


def peek(p: Pipe, spec: str) -> str:
    """One read, `[*]addr[+off...][:1|2|4|sN|xN]`, answered with the line `peek` prints: what
    follows the size is ignored."""
    i = len(spec) - len(spec.lstrip(" \t"))
    deref = spec[i:i + 1] == "*"
    addr, i = _hex(spec, i + deref)
    if addr is None:
        return f"peek: {spec} = <bad spec>"
    if deref:
        try:
            addr = read_u32(p, addr)
        except Unreadable:
            return f"peek: {spec} @0x{addr:08X} = <unreadable pointer>"
    while spec[i:i + 1] == "+":
        off, i = _hex(spec, i + 1)
        if off is None:
            return f"peek: {spec} = <bad offset>"
        addr = (addr + off) & 0xFFFFFFFF
    kind, n = "u", 4
    if spec[i:i + 1] == ":":
        i += 1
        if spec[i:i + 1] in ("s", "x"):
            kind = spec[i]
            v = _hex(spec, i + 1)[0]
            n = 16 if v is None else v
        else:
            v = _hex(spec, i)[0]
            n = 4 if v is None else v
    if kind == "u" and n not in (1, 2, 4):
        kind = "x"
    n = max(1, min(n, PEEK_MAX))
    try:
        data = b"".join(read_bytes(p, addr + o, min(64, n - o)) for o in range(0, n, 64))
    except Unreadable:
        return f"peek: {spec} @0x{addr:08X} = <unreadable>"
    if kind == "u":
        v = int.from_bytes(data, "little")
        val = f"{v} (0x{v:0{n * 2}X})"
    elif kind == "s":
        text = data.split(b"\0")[0]
        val = '"' + "".join(chr(b) if 0x20 <= b < 0x7F else "." for b in text) + '"'
    else:
        val = " ".join(f"{b:02X}" for b in data)
    return f"peek: {spec} @0x{addr:08X} = {val}"


# The active screen's gadgets: main+0x519 GUIInfo, +0x18 the active GUI, +0x04 its records,
# pack(1) and 0x15B apart; record 0 is the panel, its +0xB6 the gadget count.
OFF_ACTIVE_GUI = 0x519 + 0x18
GADGET_STRIDE = 0x15B
G_NAME, G_X, G_Y, G_W, G_H, G_STAGE, G_COUNT = 0x02, 0x13, 0x15, 0x17, 0x19, 0x137, 0xB6


def find_gadget(p: Pipe, name: str):
    """The active screen's gadget called `name`: (record address, centre x, centre y), or None --
    also while the screen is still being built and its records are not readable yet."""
    try:
        return _find_gadget(p, name)
    except Unreadable:
        return None


def _find_gadget(p: Pipe, name: str):
    active = main_read(p, OFF_ACTIVE_GUI)
    if not active:
        return None
    recs = read_u32(p, active + 4)
    count = read_u32(p, recs + G_COUNT, 2)
    for i in range(1, min(count, 256) + 1):
        rec = recs + i * GADGET_STRIDE
        if read_bytes(p, rec + G_NAME, 16).split(b"\0")[0].decode("latin-1").lower() == name.lower():
            x, y, w, h = (int.from_bytes(read_bytes(p, rec + o, 2), "little", signed=True)
                          for o in (G_X, G_Y, G_W, G_H))
            return rec, x + w // 2, y + h // 2
    return None
