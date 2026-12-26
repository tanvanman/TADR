#!/usr/bin/env python3
"""Tests the unit-script host without the game.

  host_test.py      a made-up game asks of the scripts of test/units what the engine asks: a turret
                    that aims and fires, timed moves, a reload, and every deliberate fault, each of
                    which must end as an error of its own script and leave the rest running.

Windows: from a prompt with the x86 compiler on its path, after 3rdparty/luajit/build.bat.
Linux: with the msvc-wine toolchain that tadr-drive's build-linux.sh uses, after a build with it.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
UNITS = HERE.parent
LUAJIT = UNITS.parent / "3rdparty" / "luajit"
REFERENCE = UNITS.parent.parent / "docs" / "lua-unit-scripts.md"


def build(folder):
    env, windows = dict(os.environ), os.name == "nt"
    cl = "cl"
    if not windows:
        cl = os.path.join(env.get("MSVC_BIN") or os.path.expanduser("~/.local/opt/msvc/bin/x86"), "cl")
        env["WINEPREFIX"] = env.get("MSVC_WINEPREFIX") or os.path.expanduser("~/.local/opt/msvc-wineprefix")
        env["WINEDEBUG"] = "-all"
    sources = [UNITS / "host.c", UNITS.parent / "lua" / "core.c", UNITS.parent / "lua" / "facts.c", HERE / "host_test.c"]
    command = [cl, "/nologo", "/W3", "/O2", "/MT", "/Gd", "/TC", "/D_WIN32_WINNT=0x0601", "/DUG_STANDALONE", "/DLC_STANDALONE",
               f"/I{LUAJIT / 'src'}", f"/I{LUAJIT / 'out'}", *map(str, sources), "/Fe:host_test.exe",
               "/link", str(LUAJIT / "out" / "lua51.lib")]
    done = subprocess.run(command, cwd=folder, env=env, capture_output=True, text=True)
    exe = Path(folder) / "host_test.exe"
    warnings = [line for line in (done.stdout + done.stderr).splitlines() if "warning" in line or "error" in line]
    if not exe.exists():
        sys.exit(done.stdout + done.stderr)
    return ([] if windows else ["wine"]) + [str(exe)], env, warnings


def main():
    quiet = "-q" in sys.argv
    with tempfile.TemporaryDirectory() as work:
        run, env, warnings = build(work)
        scripts = Path(work) / "scripts"
        shutil.copytree(HERE / "units", scripts)     # not "scripts" here: src/.gitignore keeps folders of that name out
        # the reference's first script is run too, so that the page cannot show one that fails
        example = re.search(r"^## A first script\n.*?^```lua\n(.*?)^```", REFERENCE.read_text(encoding="utf-8"), re.S | re.M)
        (scripts / "docexample.lua").write_text(example.group(1) if example else "error('the reference has no first script')", encoding="utf-8")
        done = subprocess.run([*run, str(scripts)], cwd=work, env=env, capture_output=True, text=True, errors="replace", timeout=120)
    lines = done.stdout.splitlines()
    for line in warnings:
        print("compiler:", line)
    for line in lines:
        if not quiet or line.startswith("FAIL"):
            print(line)
    if not any("checks, 0 failed" in line for line in lines):
        print(f"FAILED: the host ended with {done.returncode}" + ("" if lines else f"\n{done.stderr}"))
        return 1
    if quiet:
        print(lines[-1])
    return 1 if warnings else 0


if __name__ == "__main__":
    sys.exit(main())
