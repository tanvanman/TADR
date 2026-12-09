"""Windows: the game runs natively from the instance's folder, and the broker opens the game's
named pipe itself. Each instance has a registry of its own: a hive file, hkcu.dat in the
instance's folder, which the pipe build of TADR makes the game's HKEY_CURRENT_USER when
TADR_REGISTRY_HIVE names it (PipeIsolation.cpp). The player's registry is only ever read: once, to
fill an instance's hive at its first launch. The kernel objects the game's folder names -- TA's
single-instance semaphore, TADR's shared memory blocks -- carry the instance's suffix
(TADR_NAME_SUFFIX), so instances run beside each other and beside the player's own game. Linux
needs no suffix: each instance's prefix has a wineserver of its own, and names are per server."""
import ctypes
import ctypes.wintypes as wt
import hashlib
import os
import shutil
import struct
import subprocess
import time
import winreg
from contextlib import contextmanager
from pathlib import Path

from .core import LOCAL_CONFIG, Inst, die, find_entry, local_config, set_ini_keys, warn

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
SEM_NOGPFAULTERRORBOX = 0x0002
adv = ctypes.WinDLL("advapi32", use_last_error=True)
adv.RegLoadAppKeyW.argtypes = [wt.LPCWSTR, ctypes.POINTER(wt.HKEY), wt.DWORD, wt.DWORD, wt.DWORD]
adv.RegLoadAppKeyW.restype = wt.LONG
adv.RegCloseKey.argtypes = [wt.HKEY]

PROCESS_TERMINATE = 0x0001
PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
SYNCHRONIZE = 0x00100000
WAIT_OBJECT_0 = 0
WAIT_TIMEOUT = 0x102
STOP_WAIT_S = 30
STILL_ACTIVE = 259
TH32CS_SNAPPROCESS = 0x2
INVALID_HANDLE = wt.HANDLE(-1).value

k32.OpenSemaphoreW.restype = wt.HANDLE
k32.OpenSemaphoreW.argtypes = [wt.DWORD, wt.BOOL, wt.LPCWSTR]
k32.OpenProcess.restype = wt.HANDLE
k32.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
k32.CloseHandle.argtypes = [wt.HANDLE]
k32.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
k32.WaitForSingleObject.restype = wt.DWORD
k32.TerminateProcess.argtypes = [wt.HANDLE, wt.UINT]
k32.GetExitCodeProcess.argtypes = [wt.HANDLE, ctypes.POINTER(wt.DWORD)]
k32.GetProcessTimes.argtypes = [wt.HANDLE] + [ctypes.POINTER(wt.FILETIME)] * 4
k32.QueryFullProcessImageNameW.argtypes = [wt.HANDLE, wt.DWORD, wt.LPWSTR, ctypes.POINTER(wt.DWORD)]
k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.CreateToolhelp32Snapshot.argtypes = [wt.DWORD, wt.DWORD]


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("th32DefaultHeapID", ctypes.c_size_t), ("th32ModuleID", wt.DWORD),
                ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
                ("pcPriClassBase", ctypes.c_long), ("dwFlags", wt.DWORD), ("szExeFile", wt.WCHAR * 260)]


k32.Process32FirstW.argtypes = [wt.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
k32.Process32NextW.argtypes = [wt.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]


# ------------------------------------------------------------------------------------ processes

def processes():
    """(pid, exe file name) of every process."""
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    if snap == INVALID_HANDLE:
        die(f"process list: error {ctypes.get_last_error()}")
    try:
        e = PROCESSENTRY32W()
        e.dwSize = ctypes.sizeof(e)
        ok = k32.Process32FirstW(snap, ctypes.byref(e))
        while ok:
            yield e.th32ProcessID, e.szExeFile
            ok = k32.Process32NextW(snap, ctypes.byref(e))
    finally:
        k32.CloseHandle(snap)


def image_path(pid) -> "str | None":
    """The running process's exe, or None once it has exited (a handle keeps an exited process's
    record, so the exit code is what says it still runs)."""
    if not isinstance(pid, int):
        return None
    h = k32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not h:
        return None
    try:
        code = wt.DWORD()
        if not k32.GetExitCodeProcess(h, ctypes.byref(code)) or code.value != STILL_ACTIVE:
            return None
        buf = ctypes.create_unicode_buffer(32768)
        n = wt.DWORD(len(buf))
        return buf.value if k32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)) else None
    finally:
        k32.CloseHandle(h)


def started(pid) -> "int | None":
    """When the running process `pid` started (its creation time), or None: a pid and its start
    are one process, where a pid alone may since be another's."""
    if not isinstance(pid, int):
        return None
    h = k32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not h:
        return None
    try:
        code, times = wt.DWORD(), [wt.FILETIME() for _ in range(4)]
        if not k32.GetExitCodeProcess(h, ctypes.byref(code)) or code.value != STILL_ACTIVE:
            return None
        if not k32.GetProcessTimes(h, *(ctypes.byref(t) for t in times)):
            return None
        return times[0].dwHighDateTime << 32 | times[0].dwLowDateTime
    finally:
        k32.CloseHandle(h)


def same_file(a, b) -> bool:
    """The same path once junctions, symbolic links, subst drives and 8.3 names are resolved.
    Paths, not file identity: a file hard-linked into several instances is each one's own."""
    return os.path.normcase(os.path.realpath(a)) == os.path.normcase(os.path.realpath(b))


def game_pids(inst: Inst) -> list:
    """TotalA.exe processes started from this instance's folder."""
    exe = inst.gamedir / "TotalA.exe"
    return [pid for pid, name in processes() if name.lower() == "totala.exe"
            and (path := image_path(pid)) and same_file(path, exe)]


def same_process(pid, start) -> bool:
    """`pid` is still the process that started at `start` (recorded when it was spawned)."""
    return start is not None and started(pid) == start


def stop(inst: Inst, must: bool = False):
    """End the game and its broker, and wait for them: TerminateProcess only starts an ending, and
    a file a process still holds (the exe, broker.log) cannot be deleted. One that outlives the
    wait is fatal when `must` (rm deletes the folder next) and a warning otherwise."""
    # one pid once: without a venv the broker launch spawned is the broker that names itself
    pids = set(game_pids(inst)) | {pid for pid, start in inst.broker_ids() if same_process(pid, start)}
    handles = [h for h in (k32.OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, False, pid) for pid in pids) if h]
    try:
        for h in handles:
            k32.TerminateProcess(h, 1)
        deadline = time.monotonic() + STOP_WAIT_S
        waits = [k32.WaitForSingleObject(h, max(0, int((deadline - time.monotonic()) * 1000))) for h in handles]
        if any(w != WAIT_OBJECT_0 for w in waits):   # a timeout or a failed wait: not every one ended
            (die if must else warn)(f"{inst.name}: the game or its broker has not ended {STOP_WAIT_S} s "
                                    f"after it was killed")
    finally:
        for h in handles:
            k32.CloseHandle(h)
    inst.broker_path.unlink(missing_ok=True)


CREATE_NEW_PROCESS_GROUP = 0x00000200
CREATE_NO_WINDOW = 0x08000000
CREATE_BREAKAWAY_FROM_JOB = 0x01000000


_JOB_WARNED = False


def spawn(argv, **kw):
    """A process that outlives the command that started it, with no console window. An agent's
    shell may run its commands in a job object that ends every process in it when the command
    returns; breaking away keeps the game and broker running, where the job allows it."""
    global _JOB_WARNED
    try:
        return subprocess.Popen(argv, **kw, creationflags=CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW
                                | CREATE_BREAKAWAY_FROM_JOB)
    except PermissionError:
        # the job refuses breakaway: the processes then end with the agent's command
        if not _JOB_WARNED:
            warn("this shell's job object does not let the game outlive the command that starts it")
            _JOB_WARNED = True
        return subprocess.Popen(argv, **kw, creationflags=CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW)


# ------------------------------------------------------------------------------------ registry

HIVE = "hkcu.dat"


def hive_path(inst: Inst) -> Path:
    return inst.dir / HIVE


def copy_tree(src, dst):
    """Every value and subkey of src into dst (two open keys)."""
    i = 0
    while True:
        try:
            name, data, kind = winreg.EnumValue(src, i)
        except OSError:
            break
        winreg.SetValueEx(dst, name, 0, kind, data)
        i += 1
    i = 0
    while True:
        try:
            sub = winreg.EnumKey(src, i)
        except OSError:
            break
        with winreg.OpenKey(src, sub) as s, winreg.CreateKeyEx(dst, sub, 0, winreg.KEY_ALL_ACCESS) as d:
            copy_tree(s, d)
        i += 1


@contextmanager
def loaded(path: Path):
    """A hive file's root key, the file created when absent; unloaded on leaving."""
    h = wt.HKEY()
    rc = adv.RegLoadAppKeyW(str(path), ctypes.byref(h), winreg.KEY_ALL_ACCESS, 0, 0)
    if rc:
        die(f"{path}: RegLoadAppKey failed ({ctypes.FormatError(rc)}); is the instance's game running?")
    try:
        yield h.value
    finally:
        adv.RegCloseKey(h)


@contextmanager
def hive(inst: Inst):
    """The instance's registry, open. At its first use it is filled from the player's own key of
    the mod's company (TA's, the Patch Loader's and TADR's settings all live under it), read only."""
    path = hive_path(inst)
    if not path.exists():
        company = inst.meta()["regkey"].rsplit("\\", 1)[0]
        seed = path.with_name(HIVE + ".new")
        for f in path.parent.glob(HIVE + ".new*"):
            f.unlink()
        with loaded(seed) as h:
            try:
                with winreg.OpenKey(winreg.HKEY_CURRENT_USER, company) as src, \
                        winreg.CreateKeyEx(h, company, 0, winreg.KEY_ALL_ACCESS) as dst:
                    copy_tree(src, dst)
            except FileNotFoundError:
                pass                       # the player has never run this mod: an empty registry
        os.replace(seed, path)
        for f in path.parent.glob(HIVE + ".new*"):
            f.unlink()
    with loaded(path) as h:
        yield h


def reg_set(inst: Inst, values: dict):
    """{key under HKEY_CURRENT_USER: {name: int (DWORD) or str}} into the instance's registry."""
    with hive(inst) as h:
        for key, vals in values.items():
            with winreg.CreateKeyEx(h, key, 0, winreg.KEY_SET_VALUE) as k:
                for name, v in vals.items():
                    if isinstance(v, int):
                        winreg.SetValueEx(k, name, 0, winreg.REG_DWORD, v & 0xFFFFFFFF)
                    else:
                        winreg.SetValueEx(k, name, 0, winreg.REG_SZ, v)


# ------------------------------------------------------------------------------------- the folder

def link_file(src: Path, dst: Path):
    """A read-only file of the source folder in the instance's: a hard link where both are on one
    volume (no privilege needed, unlike a symbolic link), else a copy."""
    try:
        os.link(src, dst)
    except OSError:
        shutil.copy2(src, dst)


def prepare(inst: Inst):
    pass


# ------------------------------------------------------------------------------------- the game

def display_for(inst: Inst, headless: bool) -> "tuple[dict, str]":
    if headless:
        die("--headless is Linux's (a private X display); on Windows the game opens on the desktop")
    return {}, "desktop"


# TA's single-instance test (WinMain, 0x49E877..0x49E8AB): OpenSemaphoreA on the name the pointer
# at 0x50971C gives ("Total Annihilation" in the 3.1 exe), and WinMain returns -1 with no message
# when it opens. The pipe build suffixes the name with the instance's, so the semaphore an
# instance's game holds is that instance's, and its being held means the instance already runs.
SEMAPHORE_NAME_PTR = 0x50971C


def name_suffix(inst: Inst) -> str:
    """What the pipe build appends to every kernel object name the game's folder uses."""
    return f"-tadr-{inst.name}"


ERROR_ACCESS_DENIED = 5


def pe_read(data: bytes, va: int, n: int) -> bytes:
    """n bytes at a virtual address of a PE image's file, by its section table."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    count, opt = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    rva = va - struct.unpack_from("<I", data, pe + 24 + 28)[0]
    for i in range(count):
        vsize, vaddr, rsize, raw = struct.unpack_from("<IIII", data, pe + 24 + opt + 40 * i + 8)
        if vaddr <= rva < vaddr + max(vsize, rsize):
            return data[raw + rva - vaddr: raw + rva - vaddr + n]
    return b""


def single_instance_name(exe: Path) -> "str | None":
    data = exe.read_bytes()
    ptr = pe_read(data, SEMAPHORE_NAME_PTR, 4)
    name = pe_read(data, struct.unpack("<I", ptr)[0], 260).split(b"\0", 1)[0] if len(ptr) == 4 else b""
    return name.decode("latin-1") or None


def before_launch(inst: Inst, w: int, h: int):
    """A folder with cnc-ddraw (the ddraw.dll ProTA, Total Mayhem and Twilight ship, set by
    ddraw.ini) runs in a window of the game's size; TADR alone takes the whole screen, and the
    shield still keeps the hand's input out."""
    exe = find_entry(inst.gamedir, "TotalA.exe") or die(f"no TotalA.exe in {inst.gamedir}")
    name = single_instance_name(exe)
    if name:
        name += name_suffix(inst)
        h = k32.OpenSemaphoreW(SYNCHRONIZE, False, name)
        held = bool(h) or ctypes.get_last_error() == ERROR_ACCESS_DENIED
        if h:
            k32.CloseHandle(h)
        if held:
            die(f"{inst.name} already runs: its game holds TA's single-instance semaphore {name!r}. "
                f"Stop it first (tadr-cli stop {inst.name})")
    ini = find_entry(inst.gamedir, "ddraw.ini")
    if ini and find_entry(inst.gamedir, "ddraw.dll"):
        set_ini_keys(ini, "ddraw", {"windowed": "true", "fullscreen": "false", "border": "true",
                                    "width": "0", "height": "0", "maintas": "false", "boxing": "false"})


def host_path(inst: Inst, path: str) -> Path:
    """A path the game names: the game runs natively, so it is the path."""
    return Path(path)


def start_game(inst: Inst, args, display: str, sound: bool) -> dict:
    exe = find_entry(inst.gamedir, "TotalA.exe") or die(f"no TotalA.exe in {inst.gamedir}")
    with hive(inst):
        pass                               # made, if no launch value was written into it
    e = dict(os.environ, **inst.game_env(), TADR_REGISTRY_HIVE=str(hive_path(inst)),
             TADR_NAME_SUFFIX=name_suffix(inst))
    # A fault TA's handler never sees (one on a thread outside its own) would otherwise leave the
    # game alive behind Windows Error Reporting's box, and every wait on it would run out its time:
    # with no box, the process ends, which the waits see. The game inherits this error mode.
    k32.SetErrorMode(k32.GetErrorMode() | SEM_NOGPFAULTERRORBOX)
    game = spawn([str(exe), *args], cwd=inst.gamedir, env=e, stdin=subprocess.DEVNULL,
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return {"game": game.pid, "display": display}


ERROR_PIPE_BUSY = 231
CONNECT_S = 120


class Backend:
    """The broker's side of the game's pipe, opened directly: tdraw serves one instance of it
    (CreateNamedPipe, max instances 1, byte mode), so this is its one client for the game's life."""

    def __init__(self, inst: Inst):
        name = rf"\\.\pipe\tadr-{inst.name}"
        k32.WaitNamedPipeW.argtypes = [wt.LPCWSTR, wt.DWORD]
        deadline = time.monotonic() + CONNECT_S
        while True:
            try:
                self.f = open(name, "r+b", buffering=0)
                break
            except OSError as ex:
                if time.monotonic() > deadline:
                    raise ConnectionError(f"no pipe {name} after {CONNECT_S} s: {ex}")
                if getattr(ex, "winerror", None) == ERROR_PIPE_BUSY:
                    k32.WaitNamedPipeW(name, 1000)
                else:
                    time.sleep(0.25)
        self.pending = b""
        self.open = True
        # The pipe is up, so the game runs. A handle to its process is signalled when it ends (a
        # pipe nobody writes to would not say so), and it keeps the pid from being reused.
        self.game = [h for h in (k32.OpenProcess(SYNCHRONIZE, False, pid) for pid in game_pids(inst)) if h]
        if not self.game:
            self.close()
            raise ConnectionError(f"the pipe is up but no game process of {inst.name} could be opened")

    def alive(self) -> bool:
        return self.open and any(k32.WaitForSingleObject(h, 0) != WAIT_OBJECT_0 for h in self.game)

    def ask(self, line: str) -> "str | None":
        try:
            self.f.write((line + "\n").encode())
            while b"\n" not in self.pending:
                data = self.f.read(4096)
                if not data:
                    self.open = False
                    return None
                self.pending += data
        except OSError:
            self.open = False
            return None
        reply, self.pending = self.pending.split(b"\n", 1)
        return reply.decode(errors="replace").rstrip("\r")

    def close(self):
        self.open = False
        for h in self.game:
            k32.CloseHandle(h)
        try:
            self.f.close()
        except OSError:
            pass




# ------------------------------------------------------------------------------- network games
#
# Windows' own DirectPlay: one name server, dplaysvr.exe on 47624, serves the whole machine, and
# every game hosted on it is listed to every joiner on it; each game is named after its host's
# instance and joined by that name, so games run side by side on the one port.

DIRECTPLAY_FILES = ("dplayx.dll", "dpwsockx.dll", "dplaysvr.exe")


def held(fds) -> dict:
    return {}


class NetSetup:
    def __init__(self, peers):
        system = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "SysWOW64"
        if not (system / "dplayx.dll").is_file():
            system = system.parent / "System32"
        missing = [f for f in DIRECTPLAY_FILES if not (system / f).is_file()]
        if missing:
            die(f"Windows' DirectPlay is not installed (no {', '.join(missing)} in {system}): turn on "
                f"the DirectPlay feature (Control Panel, Programs, Turn Windows features on or off, "
                f"Legacy Components, DirectPlay; or as administrator: "
                f"dism /online /enable-feature /featurename:DirectPlay /all)")
        firewall_for(peers)
        self.port = 47624

    def fds(self):
        return ()

    def close(self):
        pass


# ----------------------------------------------------------------------------- Windows Firewall
#
# A network game listens for connections, and Windows Firewall asks about each program that does
# and has no rule: once per instance, since each is a path of its own, in a box that stays up until
# someone answers. Our rule answers instead. It blocks connections from other machines: the peers
# of `mp start` connect over 127.0.0.1, which the firewall does not filter. A rule is the
# machine's, not the user's, so its name carries its path's digest: another user's instance of
# the same name, or one under another TADR_DRIVE_HOME, has a rule of its own. Adding or removing a
# rule needs administrator rights; reading one does not.

def _exe(inst: Inst) -> str:
    return str((inst.gamedir / "TotalA.exe").resolve())


def firewall_rule_name(inst: Inst) -> str:
    """The folder's own name, not the name as typed: Windows folds case, and every spelling of
    one instance must find the one rule."""
    return (f"tadr-cli {Path(os.path.realpath(inst.dir)).name} "
            f"{hashlib.sha1(_exe(inst).lower().encode()).hexdigest()[:8]}")


def is_admin() -> bool:
    return bool(ctypes.windll.shell32.IsUserAnAdmin())


def _netsh(*args) -> bool:
    """netsh's exit status: 0 when it did it, 1 when nothing matched or it was refused (no rights,
    or the firewall service is off)."""
    return subprocess.run(["netsh", "advfirewall", "firewall", *args], capture_output=True).returncode == 0


def has_firewall_rule(inst: Inst) -> bool:
    return _netsh("show", "rule", f"name={firewall_rule_name(inst)}")


ADMIN_PROMPT = "from a prompt opened with Run as administrator (cmd or PowerShell)"
NETSH_REFUSED = "netsh could not add a firewall rule (is the Windows Firewall service off?)"


def _add_args(inst: Inst) -> list:
    return ["add", "rule", f"name={firewall_rule_name(inst)}", f"program={_exe(inst)}", "dir=in",
            "action=block", "enable=yes", "profile=any"]


def _delete_args(inst: Inst) -> list:
    return ["delete", "rule", f"name={firewall_rule_name(inst)}"]


def add_firewall_rule(inst: Inst) -> bool:
    """Whether netsh added the instance's rule."""
    return _netsh(*_add_args(inst))


def remove_firewall_rule(inst: Inst) -> bool:
    """Whether netsh removed the instance's rule: false when there was none, or netsh refused."""
    return _netsh(*_delete_args(inst))


def firewall_commands(insts, remove: bool = False) -> str:
    """The netsh commands that add or remove instances' rules, for the user to run as
    administrator: they name the rule and the exe outright, so they work from any prompt and any
    account, in cmd or PowerShell unless the note under them names one."""
    def quoted(arg):        # in double quotes, ' & ( ) ; , and spaces are text in cmd and PowerShell
        key, eq, value = arg.partition("=")
        return f'{key}="{value}"' if eq else arg

    def line(args):
        return "netsh advfirewall firewall " + " ".join(map(quoted, args))
    lines = [line(_delete_args(inst) if remove else _add_args(inst)) for inst in insts]
    # inside double quotes PowerShell still reads $ and ` and its typographic quotes, and cmd
    # %...%: name the shell that leaves the path alone
    text = "".join(lines)
    ps_reads, cmd_reads = any(c in text for c in "$`\u201c\u201d\u201e"), "%" in text
    note = ("\n  (the path holds characters both cmd and PowerShell expand: check it in each line)"
            if ps_reads and cmd_reads else "\n  (in cmd: the path holds characters PowerShell reads)"
            if ps_reads else "\n  (in PowerShell: the path holds %)" if cmd_reads else "")
    return f"{ADMIN_PROMPT}:\n" + "\n".join("  " + entry for entry in lines) + note


def firewall_for(peers):
    """local.json's `firewall`, the user's answer, applied to a network game's peers before they
    launch: true gives each peer without a rule one, false leaves Windows to ask. Unset, the game
    does not start, so the user is asked before the first one. A rule that cannot be added does not
    stop the game: Windows then asks, or, with its firewall off, has nothing to ask."""
    cfg = local_config()
    want = cfg.get("firewall")
    if "firewall" in cfg and not isinstance(want, bool):
        die(f"\"firewall\" in {LOCAL_CONFIG} is {want!r}: it is true or false (JSON, no quotes)")
    if want is None:
        die(f"Windows Firewall asks once about each new instance that plays a network game. Ask the "
            f"user whether to add a rule per instance instead, and set \"firewall\" in {LOCAL_CONFIG}: "
            f"true adds one (it needs administrator rights), false lets Windows ask "
            f"(references/multiplayer.md)")
    bare = [inst for inst in peers if not has_firewall_rule(inst)] if want else []
    if bare and not is_admin():
        warn(f"no firewall rule for {' '.join(inst.name for inst in bare)}, and adding one needs "
             f"administrator rights: Windows will ask once for each. These add them, run "
             f"{firewall_commands(bare)}")
        return
    for inst in bare:
        if add_firewall_rule(inst):
            print(f"== {inst.name}: firewall rule \"{firewall_rule_name(inst)}\" added", flush=True)
        else:
            warn(f"{inst.name}: {NETSH_REFUSED}: if Windows Firewall is on, it asks")


def forget(inst: Inst):
    """What Windows keeps for an instance outside its folder, removed before the folder is: its
    firewall rule. One that stays is named: without administrator rights, with the command that
    removes it."""
    if is_admin():
        if not remove_firewall_rule(inst) and has_firewall_rule(inst):
            warn(f"{inst.name}'s firewall rule \"{firewall_rule_name(inst)}\" stays: netsh refused to "
                 f"remove it (a group policy?)")
        return
    if not has_firewall_rule(inst):
        return
    warn(f"{inst.name}'s firewall rule stays: removing it needs administrator rights. This removes it, run "
         f"{firewall_commands([inst], remove=True)}")
