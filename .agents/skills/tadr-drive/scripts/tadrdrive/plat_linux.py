"""Linux: the game runs under Wine, each instance in a Wine prefix of its own, inside a Wine virtual
desktop on the desktop's display or on a private Xvfb (--headless). Linux cannot open a Windows
named pipe, so the broker reaches it through tadrpipe.exe (src/DebugPipeClient/tadrpipe.cpp), a
line relay run inside the game's prefix."""
import fcntl
import hashlib
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from .core import HERE, HOME, LOCAL_CONFIG, Inst, die, local_config, replace_file, warn

TEMPLATE = HOME / "wine-template"
HIVES = ("user.reg", "system.reg", "userdef.reg")
# the mod's own ddraw (a wrapper some mods ship) and DirectPlay DLLs (a Patch Loader is its
# dplayx.dll) ahead of Wine's own
DLL_OVERRIDES = "ddraw=n,b;dplayx,dpmodemx,dpnet,dpwsockx,dplaysvr.exe,dpnsvr.exe=n,b;dpnhpast,dpnhupnp=d"
GAME_DRIVE = "t:"   # no device behind it (no "t::"), so Wine reads its label and serial from the folder
WINESERVER_HANG_S = 120
GAME_START_S = 120


def need(tool: str, package: str):
    if not shutil.which(tool):
        die(f"`{tool}` is not installed (the {package} package)")


# ------------------------------------------------------------------------------------------ prefix

def wine_env(prefix: Path, display=None) -> dict:
    """Without a display Wine gets none, not the caller's: in an instance's prefix any Wine program,
    regedit too, opens the virtual desktop (before_launch), which would cover the user's screen and
    take the keyboard from what they type in."""
    e = dict(os.environ, WINEPREFIX=str(prefix), WINEDEBUG="-all")
    e.pop("DISPLAY", None)
    if display:
        e["DISPLAY"] = display
    else:
        e.pop("WAYLAND_DISPLAY", None)
    return e


def env(inst: Inst, display=None, sound=False) -> dict:
    """The game's environment. Without sound, Wine is off PulseAudio and ALSA on the null plugin:
    a working device that plays nothing (a game with no sound device at all fails differently
    in each mod). The TADR_* variables are the instance's (Inst.game_env)."""
    e = wine_env(inst.prefix, display)
    overrides = [DLL_OVERRIDES]
    if not sound:
        overrides.append("winepulse.drv=d")
        e["ALSA_CONFIG_PATH"] = str(HERE / "asound-null.conf")
    e["WINEDLLOVERRIDES"] = ";".join(overrides)
    e.update(inst.game_env())
    return e


def ensure_template():
    """One prefix made by `wineboot -i` and never run again, from which every instance's prefix is
    cloned. Made under a lock, in a folder of its own renamed into place, so a second tadr-cli waiting
    on the lock finds a whole template or none."""
    HOME.mkdir(parents=True, exist_ok=True)
    with open(HOME / ".template.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (TEMPLATE / "system.reg").exists():
            return
        need("wine", "wine")
        need("Xvfb", "Xvfb (xvfb)")
        tmp = HOME / f".wine-template.{os.getpid()}"
        shutil.rmtree(tmp, ignore_errors=True)
        print("making the Wine prefix every instance is cloned from (once, about a minute)", file=sys.stderr)
        xvfb, display = start_xvfb(1280, 1024)
        try:
            e = wine_env(tmp, display)
            # no Mono or Gecko install prompt: TA needs neither
            e["WINEDLLOVERRIDES"] = "mscoree,mshtml="
            subprocess.run(["wineboot", "-i"], env=e, check=True, capture_output=True, timeout=900)
            # No XRandR: Wine re-probing the outputs blanks every physical monitor for seconds at
            # each launch on a multi-monitor desktop.
            reg_import_env(e, tmp, ["[HKEY_CURRENT_USER\\Software\\Wine\\X11 Driver]", '"UseXRandR"="N"'])
            subprocess.run(["wineserver", "-w"], env=e, timeout=WINESERVER_HANG_S, capture_output=True)
        finally:
            stop_pid(xvfb)
        os.replace(tmp, TEMPLATE)


def clone_prefix(inst: Inst):
    """A hardlink clone of the template's files, and copies of its registry hives, which are never
    linked: a wineserver saves a hive with one link by writing a new file and renaming it over the
    old, and one with several links by rewriting it in place, which every other link would see."""
    ensure_template()
    inst.prefix.mkdir(parents=True)
    rest = [str(p) for p in TEMPLATE.iterdir() if p.name not in HIVES]
    r = subprocess.run(["cp", "-al", *rest, str(inst.prefix)], capture_output=True, text=True)
    if r.returncode:
        die(f"prefix clone failed: {r.stderr.strip()}")
    for hive in HIVES:
        if (TEMPLATE / hive).exists():               # the prefix is new: a copy is a file of its own
            shutil.copy2(TEMPLATE / hive, inst.prefix / hive)


def wineserver(inst: Inst, flag: str) -> bool:
    """`wineserver -k` ends the prefix's server, `-w` waits for its end. False: it hangs."""
    try:
        subprocess.run(["wineserver", flag], env=wine_env(inst.prefix), timeout=WINESERVER_HANG_S,
                       capture_output=True)
        return True
    except subprocess.TimeoutExpired:
        return False


def end_server(inst: Inst) -> bool:
    """End the prefix's wineserver and everything attached to it. Once `wineserver -w` returns no
    server of the prefix lives, so the next Wine call starts one whose mount manager sees the
    prefix's drives as they are now, and whose desktop opens on the display that call names. The
    timeouts bound a hang: a server that does not end is killed by its pid with the game. False
    when even that leaves it running."""
    if wineserver(inst, "-k") and wineserver(inst, "-w"):
        return True
    for pid in prefix_pids(inst, b"wineserver") + game_pids(inst):    # a server that ignores -k
        stop_pid(pid, signal.SIGKILL)
    return wineserver(inst, "-w")


def map_game_drive(inst: Inst):
    """The game folder as drive T:, with a volume label and serial. Started from Z:\\ (Wine's /), a
    volume query fails ("Read access denied for device Z:\\"), and TADR's recorder throws on that
    failure (Delphi exception 0EEDFADE in tplayx.dll) and its handler's attempt to log it throws
    again, which kills the game.

    The link alone is not the drive: Wine's mount manager makes its drive devices when the prefix's
    wineserver starts, so a server already running when the link appears answers a volume query on
    T: with "cannot open device", and the recorder dies the same way. So the link is made only
    after end_server, before the launch's first Wine call."""
    dev = inst.prefix / "dosdevices"
    if (dev / (GAME_DRIVE + ":")).exists():
        die(f"{GAME_DRIVE} is a device in {inst.name}'s prefix; pick another GAME_DRIVE")
    link = dev / GAME_DRIVE
    if link.is_symlink() or link.exists():
        link.unlink()
    link.symlink_to(inst.gamedir)
    (inst.gamedir / ".windows-serial").write_text("7ad40001\n")
    (inst.gamedir / ".windows-label").write_text("TADR\n")


def reg_import_env(e: dict, where: Path, lines):
    with tempfile.NamedTemporaryFile("w", suffix=".reg", dir=where, delete=False, newline="\r\n") as f:
        f.write("REGEDIT4\n\n" + "\n".join(lines) + "\n")
        path = f.name
    try:
        subprocess.run(["wine", "regedit", "/S", path], env=e, check=True, capture_output=True,
                       timeout=WINESERVER_HANG_S)
    finally:
        os.unlink(path)


def reg_set(inst: Inst, values: dict):
    """{key under HKEY_CURRENT_USER: {name: int (DWORD) or str}} into the prefix's registry, in one
    Wine call."""
    lines = []
    for key, vals in values.items():
        lines.append(f"[HKEY_CURRENT_USER\\{key}]")
        for name, v in vals.items():
            if isinstance(v, int):
                lines.append(f'"{name}"=dword:{v & 0xFFFFFFFF:08x}')
            else:
                lines.append(f'"{name}"="' + v.replace("\\", "\\\\").replace('"', '\\"') + '"')
    reg_import_env(wine_env(inst.prefix), inst.dir, lines)


# ------------------------------------------------------------------------------------- the folder

def link_file(src: Path, dst: Path):
    """A read-only file of the source folder in the instance's. Archives and media are only ever
    read, so a link costs nothing; everything else is copied (place())."""
    os.symlink(src, dst)


def prepare(inst: Inst):
    """What an instance needs beyond its folder: its prefix."""
    need("wine", "wine")
    if not inst.prefix.exists():
        clone_prefix(inst)


# ------------------------------------------------------------------------------------- the game

def start_xvfb(w: int, h: int):
    """A private display of w x h, owned only once Xvfb's readiness pipe confirms the number it bound:
    an existing socket is not an acknowledgement, it may belong to another server. -noreset: a
    server that regenerates when its last client leaves drops the clients connecting meanwhile,
    and a game whose Wine loses its display ends before it has a window."""
    need("Xvfb", "Xvfb (xvfb)")
    read_fd, write_fd = os.pipe()
    errors = tempfile.TemporaryFile()
    try:
        p = subprocess.Popen(["Xvfb", "-displayfd", str(write_fd), "-screen", "0", f"{w}x{h}x24",
                              "-nolisten", "tcp", "-noreset"], pass_fds=(write_fd,),
                             stdout=subprocess.DEVNULL, stderr=errors, start_new_session=True)
        os.close(write_fd)
        write_fd = None
        answer, deadline = b"", time.monotonic() + 10
        while len(answer) < 32 and b"\n" not in answer:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([read_fd], [], [], left)[0]:
                break
            chunk = os.read(read_fd, 32 - len(answer))
            if not chunk:
                break
            answer += chunk
        if not re.fullmatch(rb"\d+\n", answer) or p.poll() is not None:
            errors.seek(0)
            p.kill()
            die(f"Xvfb did not start: {errors.read(4096).decode(errors='replace').strip()}")
        return p.pid, f":{int(answer)}"
    finally:
        errors.close()
        os.close(read_fd)
        if write_fd is not None:
            os.close(write_fd)


def display_for(inst: Inst, headless: bool) -> "tuple[dict, str]":
    if headless:
        # Wine offers no mode larger than the screen: a game asked for one without a wrapper like
        # cnc-ddraw gets no surface and crashes as it enters a level
        pid, display = start_xvfb(*desktop_size(*(inst.meta().get("res") or (1024, 768))))
        return {"xvfb": pid, "xvfb_started": started(pid)}, display
    display = os.environ.get("DISPLAY")
    if not display:
        die("no DISPLAY: run on a desktop, or with --headless")
    return {}, display


def desktop_size(w: int, h: int) -> "tuple[int, int]":
    return max(w, 1280), max(h, 1024)


def before_launch(inst: Inst, w: int, h: int):
    """The prefix's old server gone and its drive in place before this launch's first Wine call,
    and a virtual desktop named after the instance: it keeps every display-mode change inside one
    window (its title, "<name> - Wine desktop", is how `shot` finds it), at least as big as the
    game's mode."""
    if not end_server(inst):
        die(f"{inst.name}: the prefix's wineserver has not ended, even killed")
    map_game_drive(inst)
    dw, dh = desktop_size(w, h)
    # No crash dialog: a fault TA's handler never sees (one on a thread outside its own) would leave
    # the game alive behind winedbg's box, and every wait on it would run out its time. Without
    # the box the process ends, which the waits see.
    reg_set(inst, {r"Software\Wine\Explorer": {"Desktop": inst.name},
                   r"Software\Wine\Explorer\Desktops": {inst.name: f"{dw}x{dh}"},
                   r"Software\Wine\WineDbg": {"ShowCrashDialog": 0}})


def host_path(inst: Inst, path: str) -> Path:
    """A path the game names, on its drive, as the folder it is in the instance."""
    if path[:2].lower() != GAME_DRIVE:
        die(f"{inst.name}: the game names {path!r}, which is not on its drive {GAME_DRIVE.upper()}")
    return inst.gamedir.joinpath(*[part for part in path[2:].split("\\") if part])


def start_game(inst: Inst, args, display: str, sound: bool) -> dict:
    """The game, started: returns once TotalA.exe itself runs. Until then there are moments with no
    process that names it (Wine's launcher has handed over, the game is not created yet), longer
    the busier the machine, and a caller that polls for the game would take one for its end. The
    launcher lives as long as the game, so its end before the game was seen is a failed start.

    The server of the registry writes before it has no display, and neither has its desktop, so it
    ends first: the game must not join it."""
    if not wineserver(inst, "-w"):
        die(f"{inst.name}: the wineserver of the launch's registry writes has not ended")
    drive = GAME_DRIVE.upper() + "\\"
    game = subprocess.Popen(["wine", "start", "/d", drive, "/b", "/wait", drive + "TotalA.exe", *args],
                            cwd=inst.gamedir, env=env(inst, display, sound),
                            stdin=subprocess.DEVNULL, stdout=open(inst.dir / "wine.log", "w"),
                            stderr=subprocess.STDOUT, start_new_session=True)
    deadline = time.monotonic() + GAME_START_S
    while not game_started(inst):
        if game.poll() is not None:
            if game_started(inst):
                break
            die(f"{inst.name}: Wine ended (exit {game.returncode}) before TotalA.exe ran")
        if time.monotonic() > deadline:
            die(f"{inst.name}: TotalA.exe did not start in {GAME_START_S} s")
        time.sleep(0.05)
    return {"wine": game.pid, "display": display}


def spawn(argv, **kw):
    """A process in a session of its own, so it outlives the command that started it."""
    return subprocess.Popen(argv, start_new_session=True, **kw)


class Backend:
    """The broker's side of the game's pipe: tadrpipe.exe in the game's prefix, one line in, one
    reply line out."""

    def __init__(self, inst: Inst):
        st = inst.run_state()
        self.relay = subprocess.Popen(["wine", "tadrpipe.exe", "120"], cwd=inst.gamedir,
                                      env=env(inst, st.get("display")), text=True,
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      stderr=subprocess.STDOUT)
        self.game = []
        try:
            first = self.relay.stdout.readline().strip()
            if first != "OK connected":
                raise ConnectionError(f"relay: {first or self.relay.stdout.read().strip()}")
            self._watch(inst)
            if not self.game:
                raise ConnectionError(f"the pipe is up but no game process of {inst.name} was found")
        except BaseException:
            self.close()
            raise

    def _watch(self, inst: Inst):
        # The pipe is up, so the game runs: a pidfd turns readable when its process ends, and a
        # relay waiting for a line would not notice. Taken once, it outlives any reuse of the pid.
        for pid in game_pids(inst):
            try:
                self.game.append(os.pidfd_open(pid))
            except ProcessLookupError:              # ended since the scan: nothing to watch
                pass

    def alive(self) -> bool:
        if self.relay.poll() is not None:
            return False
        return len(select.select(self.game, [], [], 0)[0]) < len(self.game)

    def ask(self, line: str) -> "str | None":
        self.relay.stdin.write(line + "\n")
        self.relay.stdin.flush()
        reply = self.relay.stdout.readline()
        return reply.rstrip("\r\n") if reply else None

    def close(self):
        if self.relay.poll() is None:
            self.relay.kill()
        for fd in self.game:
            os.close(fd)


# ------------------------------------------------------------------------------------ processes

def started(pid) -> "int | None":
    """When the running process `pid` started (clock ticks since boot, /proc/PID/stat's 22nd
    field), or None: a pid and its start are one process, where a pid alone may since be another's.
    A zombie (state Z: exited, not yet reaped by its parent) is not running."""
    try:
        fields = Path(f"/proc/{int(pid)}/stat").read_text().rsplit(")", 1)[1].split()
        return None if fields[0] == "Z" else int(fields[19])
    except (OSError, TypeError, ValueError, IndexError):
        return None


def prefix_pids(inst: Inst, program: bytes) -> list:
    """Processes of this instance's prefix whose command line names `program`."""
    pids, want = [], f"WINEPREFIX={inst.prefix}".encode()
    for p in Path("/proc").iterdir():
        if not p.name.isdigit():
            continue
        try:
            if want in (p / "environ").read_bytes().split(b"\0") and program in (p / "cmdline").read_bytes():
                pids.append(int(p.name))
        except OSError:
            continue
    return pids


def game_pids(inst: Inst) -> list:
    """TotalA.exe processes of this instance's prefix."""
    return prefix_pids(inst, b"TotalA.exe")


def game_started(inst: Inst) -> bool:
    """TotalA.exe itself runs in this instance's prefix, not just a launcher that names it."""
    for pid in game_pids(inst):
        try:
            program = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")[0].strip()
        except OSError:
            continue
        if program.lower().endswith(b"totala.exe"):
            return True
    return False


def stop_pid(pid, sig=signal.SIGTERM):
    try:
        os.kill(pid, sig)
    except (ProcessLookupError, TypeError):
        pass


def same_process(pid, start) -> bool:
    """`pid` is still the process that started at `start` (recorded when it was spawned)."""
    return start is not None and started(pid) == start


def stop(inst: Inst, must: bool = False):
    """End the game (its prefix's server and all), then its broker, which holds the DirectPlay
    port's lease until the name server is gone, then its display. A server that does not end is
    fatal when `must` (rm deletes the prefix next) and a warning otherwise, and the broker and
    display are then left as they are."""
    st = inst.run_state()
    if not end_server(inst):
        # the broker keeps the port's lease while a name server may still hold the port
        (die if must else warn)(f"{inst.name}: the prefix's wineserver has not ended, even killed; its "
                                f"broker and display are left running until it does (tadr-cli stop again)")
        return
    for pid, start in inst.broker_ids() + [(st.get("xvfb"), st.get("xvfb_started"))]:
        if same_process(pid, start):
            stop_pid(pid)
    inst.broker_path.unlink(missing_ok=True)


def forget(inst: Inst):
    """What the system keeps for an instance outside its folder: nothing under Wine (the prefix is
    in the folder)."""


# ------------------------------------------------------------------------------- network games
#
# Wine's own DirectPlay can join a session but not create one (its dpwsockx has no session
# creation), so no Wine process can host. A network game runs on Microsoft's DirectPlay, put into
# each peer's prefix from a folder the developer supplies: local.json's "directplay". The files
# are Microsoft's redistributables; this repository neither ships nor fetches them.
#
# Microsoft's name server, dplaysvr.exe, listens on one port, 47624, for the whole machine, and
# outlives the game in its prefix. Each network game is moved onto a port of its own, LEASED:
# flock on /tmp/tacli-dplay-<port>.lock, the file Impure's tools lease the same ports through,
# held by every peer's broker for the game's life (one open file, inherited by each), so two
# games on one machine never share a port whichever tool started them.

DIRECTPLAY_FILES = ("dplayx.dll", "dpwsockx.dll", "dpmodemx.dll", "dpnet.dll", "dpnhpast.dll",
                    "dpnhupnp.dll", "dplaysvr.exe", "dpnsvr.exe")
STOCK_PORT = 47624
LEASE_PORTS = range(61000, 61200)          # above the kernel's default ephemeral range
LEASE_FILE = "/tmp/tacli-dplay-{}.lock"
# The port's two bytes in the DirectPlay build these offsets were found in (DirectX 9's), and the
# md5 of each file with those bytes zeroed: another build is used on the stock port, unmoved.
PORT_SITES = {
    "dplaysvr.exe": ((0x16FD, 0x17E2, 0x21E8), "757fff243f8741ebe0c5f115c8caa29d"),
    "dpwsockx.dll": ((0x7700, 0x818C, 0x85C5, 0x861D), "7c0932d9aab3ef77393c9b3e70a9ad41"),
}


def held(fds) -> dict:
    return {"pass_fds": tuple(fds)} if fds else {}


def directplay_source() -> Path:
    """The developer's DirectPlay folder, every file present, or the refusal that says what to do."""
    folder = local_config().get("directplay")
    why = (f"A network game under Wine needs Microsoft's DirectPlay: Wine's own cannot host one. "
           f"The files ({', '.join(DIRECTPLAY_FILES)}) are Microsoft's redistributables, which "
           f"tadr-drive does not ship: finding them is yours. Put them in one folder and name it in "
           f'{LOCAL_CONFIG} as "directplay" (create the file if it does not exist: a JSON '
           f"object, gitignored; references/local-config.md).")
    if not folder:
        die(why)
    src = Path(folder).expanduser()
    missing = [f for f in DIRECTPLAY_FILES if not (src / f).is_file()]
    if missing:
        die(f"{src} has no {', '.join(missing)}. " + why)
    return src


def _put(dst: Path, data: bytes):
    """`dst` as a new file: never written through a link (clone_prefix's hardlinks)."""
    if dst.is_file() and dst.read_bytes() == data:
        return
    replace_file(dst, data)


def _known_build(data: bytes, name: str) -> bool:
    """The file is the build whose port sites this knows: its hash with those sites zeroed."""
    offsets, want = PORT_SITES[name]
    if max(offsets) + 2 > len(data):
        return False
    b = bytearray(data)
    for o in offsets:
        b[o:o + 2] = b"\0\0"
    return hashlib.md5(b).hexdigest() == want


def _with_port(data: bytes, name: str, port: int) -> bytes:
    """`data` on `port`. The stock port is every build's own; another is written only into a
    known build (movable_port)."""
    if port == STOCK_PORT or name not in PORT_SITES:
        return data
    if not _known_build(data, name):
        die(f"{name}: not the DirectPlay build whose port this knows; it plays on {STOCK_PORT} only")
    b = bytearray(data)
    for o in PORT_SITES[name][0]:
        b[o:o + 2] = port.to_bytes(2, "big")       # network byte order, as the code reads it
    return bytes(b)


def movable_port(src: Path) -> bool:
    return all(_known_build((src / n).read_bytes(), n) for n in PORT_SITES)


def install_directplay(inst: Inst, src: Path, port: int):
    """Microsoft's DirectPlay in the instance's prefix, on `port`: the 32-bit files where a 32-bit
    process loads them (syswow64 on a 64-bit prefix), and on a 64-bit prefix the two servers also
    in system32, where dplayx starts them from; Wine's own stub there would leave Open() waiting."""
    win = inst.prefix / "drive_c" / "windows"
    dest = win / "syswow64" if (win / "syswow64").is_dir() else win / "system32"
    places = [(n, dest / n) for n in DIRECTPLAY_FILES]
    if dest.name == "syswow64":
        places += [(n, win / "system32" / n) for n in ("dplaysvr.exe", "dpnsvr.exe")]
    for name, dst in places:
        _put(dst, _with_port((src / name).read_bytes(), name, port))


def _listened() -> set:
    r = subprocess.run(["ss", "-tulnH"], capture_output=True, text=True)
    return {int(m) for m in re.findall(r":(\d+)\s", r.stdout)}


def _ephemeral() -> range:
    try:
        lo, hi = map(int, Path("/proc/sys/net/ipv4/ip_local_port_range").read_text().split())
    except (OSError, ValueError):
        lo, hi = 32768, 60999
    return range(lo, hi + 1)


def lease_port(movable: bool):
    """(port, open lock file) for one network game: the first port of LEASE_PORTS no lease holds,
    none in the kernel's ephemeral range and none a process listens on (a name server a finished
    game left behind), or the stock port when the build's port cannot be moved."""
    if movable:
        busy, local = _listened(), _ephemeral()
        candidates = [p for p in LEASE_PORTS if p not in local and p not in busy]
    else:
        candidates = [STOCK_PORT]
    for port in candidates:
        f = open(LEASE_FILE.format(port), "a+")
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            f.close()
            continue
        return port, f
    if not movable:
        die(f"another network game holds DirectPlay's port {STOCK_PORT}, and this DirectPlay "
            f"build's port cannot be moved: one game at a time (tadr-cli ls, then tadr-cli stop)")
    die(f"no free DirectPlay port in {LEASE_PORTS.start}..{LEASE_PORTS.stop - 1}")


class NetSetup:
    """What `tadr-cli mp start` holds while it launches the peers: the port and its lease."""

    def __init__(self, peers):
        src = directplay_source()
        self.port, self.lease = lease_port(movable_port(src))
        for inst in peers:
            install_directplay(inst, src, self.port)

    def fds(self):
        return (self.lease.fileno(),)

    def close(self):
        self.lease.close()
