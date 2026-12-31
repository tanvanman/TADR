#!/usr/bin/env python3
"""The HUD with the hardware renderer (HARDWARE_RENDERER_ENABLE: ProTA, TA Zero, Escalation), in a running game.

    python3 src/widgets/test/ingame/renderer_test.py --mod prota --game <a ProTA game folder>

The renderer draws the units after TA's picture, so what a widget draws over one has to be reported to it, and
with the Minimalistic Left Sidebar its units have to move with the picture. Four games, Vulkan and OpenGL each with
both layouts: a widget (plates.lua) draws a solid plate and a half see-through one, three buildings are put on the
map, two of them behind the plates, and the screen itself is read:

  solid    nothing of the building behind the solid plate shows
  through  the building behind the other one shows, and all of it is darker
  free     the third one is where it belongs, so TA's picture and the renderer's agree on the place
  live     the picture follows the camera
  pointer  over a widget there is one pointer: Windows' own with Vulkan, so none in the picture, and TA's with OpenGL

On Linux it runs on tadr-cli's private display and needs ffmpeg. On Windows the games open on the desktop, which has
to be left alone meanwhile, be awake and larger than 1280x960; of it only the game's own window is read. The DLL is
built from a copy of the sources with LUA_ENABLE 1, as abtest.py does. --keep DIR writes each picture there. Exit
status: 0 all right, 1 a check failed, 2 it could not be run.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
sys.path[:0] = [str(ROOT / "src/DDraw/test"), str(ROOT / "src/units/test/ingame")]
import abtest                                                                       # noqa: E402
from game_instances import HEADLESS, CannotRun, Games, add_arguments, names          # noqa: E402

W, H, DISPLAY_H = 1280, 960, 1024                   # the private display is higher: the picture is in its middle
SIDE = 160
SOLID, THROUGH, FREE = (400, 300), (700, 300), (1000, 600)      # each plate's left top corner; there is none at the last
RAISED = 48                                         # the ground is that much above 0 there, and a building higher than its place
MODS = {"prota": ("ProTA.ini", "ARMFUS"), "tazero": ("TAZero.ini", "ArmT1AF"), "escalation": ("TAESC.ini", "ARMFUS")}      # a large building
PLATE = (32, 96, 160)                               # the solid plate's colour, or the nearest the palette has


def rows(raw):
    """The picture as rows of (r, g, b)."""
    return [raw[y * W * 3:(y + 1) * W * 3] for y in range(H)]


def x_screen(state):
    return rows(subprocess.run(["ffmpeg", "-v", "error", "-f", "x11grab", "-draw_mouse", "0", "-video_size", f"{W}x{H}",
                                "-i", f"{state['display']}+0,{(DISPLAY_H - H) // 2}", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"],
                               capture_output=True, check=True).stdout)


def windows_screen(state):
    """The middle of the game's window, off the screen: a Vulkan window has no picture of its own to ask for."""
    import ctypes
    from ctypes import wintypes
    user, gdi = ctypes.WinDLL("user32"), ctypes.WinDLL("gdi32")
    for f in (user.GetDC, gdi.CreateCompatibleDC, gdi.CreateDIBSection, gdi.SelectObject):
        f.restype = ctypes.c_void_p
    user.SetProcessDPIAware()
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(window, _):
        pid = wintypes.DWORD()
        user.GetWindowThreadProcessId(window, ctypes.byref(pid))
        if pid.value == state["game"] and user.IsWindowVisible(window):
            found.append(window)
        return True
    user.EnumWindows(each, 0)
    front = user.GetForegroundWindow()
    if front not in found:
        raise CannotRun("the game's window is not in front: leave the desktop alone while this runs")
    box, at = wintypes.RECT(), wintypes.POINT()
    user.GetClientRect(front, ctypes.byref(box))
    user.ClientToScreen(front, ctypes.byref(at))
    if box.right < W or box.bottom < H:
        raise CannotRun(f"the game's window is {box.right}x{box.bottom}, not {W}x{H} or more")
    x, y = at.x + (box.right - W) // 2, at.y + (box.bottom - H) // 2
    header = (ctypes.c_uint32 * 10)(40, W, 2 ** 32 - H, 1 | 32 << 16)       # BITMAPINFOHEADER, the top row first
    bits, desk = ctypes.c_void_p(), user.GetDC(None)
    dc = gdi.CreateCompatibleDC(ctypes.c_void_p(desk))
    bitmap = gdi.CreateDIBSection(ctypes.c_void_p(desk), header, 0, ctypes.byref(bits), None, 0)
    gdi.SelectObject(ctypes.c_void_p(dc), ctypes.c_void_p(bitmap))
    gdi.BitBlt(ctypes.c_void_p(dc), 0, 0, W, H, ctypes.c_void_p(desk), x, y, 0x00CC0020)
    gdi.GdiFlush()
    bgrx = ctypes.string_at(bits, W * H * 4)
    gdi.DeleteDC(ctypes.c_void_p(dc))
    gdi.DeleteObject(ctypes.c_void_p(bitmap))
    user.ReleaseDC(None, ctypes.c_void_p(desk))
    raw = bytearray(W * H * 3)
    raw[0::3], raw[1::3], raw[2::3] = bgrx[2::4], bgrx[1::4], bgrx[0::4]
    return rows(bytes(raw))


screen = windows_screen if os.name == "nt" else x_screen


def area(picture, at, inset=4):
    x, y = at
    return [row[(x + inset) * 3 + 3 * i:(x + inset) * 3 + 3 * i + 3]
            for row in picture[y + inset:y + SIDE - inset] for i in range(SIDE - 2 * inset)]


def changed(a, b):
    """How much of two areas differs by more than noise, 0 to 1."""
    return sum(max(abs(p - q) for p, q in zip(m, n)) > 24 for m, n in zip(a, b)) / len(a)


def configure(folder, ini, backend, sidebar):
    file = folder / ini
    text = re.sub(r"(?ms)^\[TDrawDisplay\].*?(?=^\[|\Z)", "", file.read_text(encoding="latin-1")).rstrip()
    # A window of the game's size on Windows: over the whole screen a Vulkan driver may take the screen for itself
    # (AMD's does), past the desktop, and the desktop is all that can be read. The picture there is black then.
    values = dict(Version=1, Mode=3 if os.name == "nt" else 1, Scaling=1, Width=0, Height=0, VSync=0, WindowBorder=0, ShaderMode=1, GraphicsBackend=backend,
                  LockCursor=0, AdjustMouse=0)
    file.write_text(text + "\n\n[TDrawDisplay]\n" + "".join(f"{k}={v}\n" for k, v in values.items()), encoding="latin-1", newline="\r\n")
    (folder / "hud.ini").write_text(f'[Layout]\nMinimalisticLeftSidebar="{sidebar}"\n[widgets/plates.lua]\nenabled="1"\n', newline="\r\n")
    (folder / "widgets").mkdir(exist_ok=True)
    shutil.copy2(HERE / "plates.lua", folder / "widgets")


def play(games, name, ini, building, backend, sidebar, work, keep):
    configure(games.folder(name), ini, backend, sidebar)
    seats = ["0:1:0:0:1000:1000:5", "1:2:1:1:1000:1000:5", *(f"{n}:0" for n in range(2, 10))]     # no more of them, and nobody allied
    games.cli("launch", name, *HEADLESS, "--res", f"{W}x{H}", "--speed", 0, *(a for seat in seats for a in ("--player", seat)))
    games.cli("skirmish", name, "--mapping", "mapped", "--los", "permanent")
    state = json.loads(games.cli("status", name))

    def scene(units, setup=None):
        file = Path(work) / "scene.json"
        file.write_text(json.dumps({"format": "ta-scenario/1", "setup": setup or {}, "units": units}))
        said = games.cli("scenario", "apply", name, file)
        if f"applied {len(units)} of {len(units)}" not in said:
            raise CannotRun(said)
        time.sleep(2)
        return screen(state)

    corner = (0, 0) if sidebar else (128, 32)       # where the map begins on the screen, and with what pixel of it:
    eye = (172 + corner[0], 1168 + corner[1])       # the plates are over the same land in both layouts
    games.cli("eye", name, *eye)
    empty = scene([{"type": building, "owner": owner, "pos": [2600, 2600 + 400 * owner]} for owner in (0, 1)], {
        "clear_existing": True, "players": [{"slot": 0, "controller": "human"}, {"slot": 1, "controller": "ai", "ai": "off"}]})
    full = scene([{"type": building, "owner": 0, "pos": [x + SIDE // 2 - corner[0] + eye[0], y + SIDE // 2 + RAISED - corner[1] + eye[1]]}
                        for x, y in (SOLID, THROUGH, FREE)])
    if keep:
        (keep / f"{name}-{backend}{sidebar}.ppm").write_bytes(b"P6 %d %d 255\n" % (W, H) + b"".join(full))
    solid = area(full, SOLID)
    yield "solid", len(set(solid)) == 1 and max(abs(p - q) for p, q in zip(solid[0], PLATE)) < 48, f"{len(set(solid))} colours"
    seen, light = changed(area(empty, THROUGH), area(full, THROUGH)), max(max(p) for p in area(full, THROUGH))
    yield "through", seen > 0.1 and light < 160, f"{seen:.0%} changed, the brightest {light}"
    x, y = max(tuple(map(int, at)) for at in re.findall(r"screen=\[(-?\d+), (-?\d+)\]", games.cli("roster", name)) if int(at[1]) < H)
    place = (x - 128 + corner[0] - SIDE // 2, y - 32 + corner[1] - SIDE // 2)      # the roster says it on TA's own frame
    middle = changed(area(empty, place, SIDE * 3 // 8), area(full, place, SIDE * 3 // 8))
    yield "free", middle > 0.6, f"{middle:.0%} of what is at {place} changed"
    games.cli("keys", name, f"dmove:{SOLID[0] + SIDE // 2},{SOLID[1] + SIDE // 2}")
    time.sleep(1)
    colours = len(set(area(screen(state), SOLID)))
    yield "pointer", colours == 1 if backend else colours > 1, f"{colours} colours on the solid plate"
    games.cli("eye", name, eye[0] + 400, eye[1] + 300)
    time.sleep(1)
    moved = changed(area(full, THROUGH), area(screen(state), THROUGH))
    yield "live", moved > 0.1, f"{moved:.0%} changed"
    if games.crashed(name):
        yield "no crash", False, games.errors(name)[-300:]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    add_arguments(ap)
    ap.add_argument("--mod", default="prota", choices=MODS)
    ap.add_argument("--no-build", action="store_true", help="run the DLL as it was last built")
    ap.add_argument("--dll", type=Path, help="run this one: built with LUA_ENABLE 1 and TADR_DEBUG_PIPE")
    ap.add_argument("--keep", type=Path, metavar="DIR", help="write each game's picture there")
    a = ap.parse_args()
    if os.name != "nt" and not shutil.which("ffmpeg"):
        raise CannotRun("it reads the display with ffmpeg")
    ini, building = MODS[a.mod]
    games = Games(a.cli, a.game, a.mod)
    if a.dll:
        games.dll = a.dll.resolve()
    else:
        copy = games.core.HOME / "hud-renderer-src"
        if not a.no_build:
            print("building", flush=True)
            abtest.build(copy, a.mod, os.cpu_count() or 8)
        games.dll = abtest.dll_of(copy, a.mod)
    name = names(1)[0] + {"prota": "h", "tazero": "z", "escalation": "e"}[a.mod]
    games.ready([name])
    failed = 0
    with tempfile.TemporaryDirectory() as work:
        for backend, called in ((1, "Vulkan"), (0, "OpenGL")):
            for sidebar in (0, 1):
                try:
                    for check, good, what in play(games, name, ini, building, backend, sidebar, work, a.keep):
                        failed += not good
                        print(f"{'ok  ' if good else 'FAIL'} {called}, {'the sidebar' if sidebar else 'classic'}: {check} ({what})", flush=True)
                finally:
                    games.stop([name])
    return 1 if failed else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except CannotRun as e:
        print(f"could not run: {e}")
        sys.exit(2)
