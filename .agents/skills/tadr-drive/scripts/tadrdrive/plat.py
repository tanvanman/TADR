"""The platform's half of tadr-drive: Wine on Linux (plat_linux), the game itself on Windows
(plat_windows). Both give the same functions; see either module for what each does."""
from .core import WINDOWS, Inst, die

if WINDOWS:
    from .plat_windows import *  # noqa: F401,F403
else:
    from .plat_linux import *  # noqa: F401,F403


def require_running(inst: Inst):
    if not game_pids(inst):  # noqa: F405
        die(f"{inst.name} is not running (tadr-cli launch {inst.name})")


def require_stopped(inst: Inst):
    """Neither the game nor a broker of the instance runs: a launch rewrites the records a live
    broker is found by."""
    if game_pids(inst) or any(same_process(pid, start) for pid, start in inst.broker_ids()):  # noqa: F405
        die(f"{inst.name} is running (tadr-cli stop {inst.name})")
