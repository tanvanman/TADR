#!/usr/bin/env python3
"""Tests the widget host without the game.

  host_test.py                       the widgets of test/widgets: each deliberate fault stops its own
                                     widget, for the reason expected, and the others run on.
                                     Also compares docs/lua-widgets.md with what host.c offers
  host_test.py FOLDER OUT.png ARG... runs the widgets of FOLDER and keeps the last picture. The
                                     arguments are host_test.c's: on=clock.lua down=20,20 key=q ...

Windows: from a prompt with the x86 compiler on its path, after 3rdparty/luajit/build.bat.
Linux: with the msvc-wine toolchain that tadr-drive's build-linux.sh uses, after a build with it.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
WIDGETS = HERE.parent
REFERENCE = WIDGETS.parent.parent / "docs" / "lua-widgets.md"
LUAJIT = WIDGETS.parent / "3rdparty" / "luajit"
RUNNING, FAILED = 2, 3

# file -> its state at the end, and words of the reason the player is shown
EXPECTED = {
    "ok.lua": (RUNNING, ""),
    "menu.lua": (RUNNING, ""),
    "unitmenu.lua": (RUNNING, ""),
    "units.lua": (RUNNING, ""),
    "info.lua": (RUNNING, ""),
    "fonts.lua": (RUNNING, ""),
    "players.lua": (RUNNING, ""),
    "sandbox.lua": (RUNNING, ""),
    "error.lua": (FAILED, "attempt to index"),
    "loop.lua": (FAILED, "ran for over a second"),
    "handler.lua": (FAILED, "ran for over a second"),            # an xpcall whose handler never ends
    "heavy.lua": (FAILED, "what it draws takes over a second"),
    "pattern.lua": (FAILED, "ran for over a second"),            # one string.find that backtracks for ever
    "sorts.lua": (FAILED, "ran for over a second"),              # one table.sort of half a million, again and again
    "reverses.lua": (FAILED, "ran for over a second"),           # megabytes of text turned round, again and again
    "bigtext.lua": (FAILED, "not enough memory"),                # one text over 8 MB
    "deep.lua": (FAILED, "too deep"),
    "threads.lua": (FAILED, "too deep"),
    "flood.lua": (FAILED, "lines written in one call"),
    "memory.lua": (FAILED, "not enough memory"),
    "meta.lua": (FAILED, "cannot change a protected metatable"),
    "order.lua": (FAILED, "pressed once for one key or click of the player"),
    "silent.lua": (FAILED, "never called Game.Widget"),
    "syntax.lua": (FAILED, "'}' expected"),
}


def build(folder):
    env, windows = dict(os.environ), os.name == "nt"
    cl = "cl"
    if not windows:
        cl = os.path.join(env.get("MSVC_BIN") or os.path.expanduser("~/.local/opt/msvc/bin/x86"), "cl")
        env["WINEPREFIX"] = env.get("MSVC_WINEPREFIX") or os.path.expanduser("~/.local/opt/msvc-wineprefix")
        env["WINEDEBUG"] = "-all"
    sources = [WIDGETS / "host.c", WIDGETS.parent / "lua" / "core.c", WIDGETS.parent / "lua" / "facts.c", WIDGETS / "draw.c", WIDGETS / "png.c", WIDGETS / "menu.c", WIDGETS / "gaf.c", HERE / "host_test.c"]
    command = [cl, "/nologo", "/W3", "/O2", "/MT", "/Gd", "/TC", "/D_WIN32_WINNT=0x0601", "/DWG_STANDALONE", "/DLC_STANDALONE",
               f"/I{LUAJIT / 'src'}", f"/I{LUAJIT / 'out'}", *map(str, sources), "/Fe:host_test.exe",
               "/link", str(LUAJIT / "out" / "lua51.lib"), "user32.lib", "gdi32.lib"]
    done = subprocess.run(command, cwd=folder, env=env, capture_output=True, text=True)
    exe = Path(folder) / "host_test.exe"
    if not exe.exists():
        sys.exit(done.stdout + done.stderr)
    return ([] if windows else ["wine"]) + [str(exe)], env


# x, y on the screen of panel.lua: R red, W white, G green, K black, B blue, - not drawn on
PANELS = {1: ("0,0 W  1,0 R  3,3 R  4,0 G  40,0 G  80,0 K  95,0 K  96,0 R  99,59 R  0,4 G  0,20 G  0,40 K  4,4 B  95,55 B  100,0 -  "
              "120,0 W  124,0 G  125,0 G  126,0 K  127,0 K  128,0 G  212,0 G  214,0 K  216,0 R  120,6 K  120,8 G  124,4 B  "
              "240,0 W  245,5 R  249,0 G  250,0 G  253,0 K  254,0 K  257,0 G  248,8 B  247,7 R  332,0 R  "
              "362,0 R  365,0 R  366,0 -  362,10 G  380,0 W  380,59 R  384,0 G  475,59 K  476,0 R  "
              "500,0 W  503,3 R  504,4 B  620,0 -  1000,590 W  1004,590 G  1023,594 B  "
              "100,300 R  80,300 R  120,300 R  79,300 -  121,300 -  100,280 R  100,320 R  100,279 -  100,321 -  114,314 R  116,316 -  "
              "200,300 -  180,300 R  183,300 R  184,300 -  216,300 -  217,300 R  220,300 R  200,283 R  200,284 -  200,316 -  200,317 R  "
              "300,300 R  301,300 -  300,299 -  512,599 -  0,300 -  700,400 B  700,397 B  700,396 -  700,401 -"),
          1.5: "5,5 R  6,6 B  143,83 B  149,89 R  150,0 -  180,0 W  185,0 R  187,1 G  190,1 K  193,1 G  150,420 R  150,450 R  150,480 R  150,418 -  150,482 -  300,421 R  300,425 R  300,450 -"}
COLORS = {"R": (255, 0, 0), "W": (255, 255, 255), "G": (0, 255, 0), "K": (0, 0, 0), "B": (0, 0, 255)}


# art.lua, with the files of make_art. The palette of host_test.c has no pure colours at fixed places, so
# the colour numbers are found at run time: A, B and C are 10, 60 and 200, and what they look like is read.
ART = ("20,20 A  21,20 A  22,20 -  23,20 B  20,21 -  21,21 B  23,21 A  20,22 C  23,22 C  "
       "40,20 B  41,20 B  42,20 -  40,21 B  40,22 -  60,20 -  61,21 C  62,21 C  63,22 A  64,22 A  60,23 -  "
       "80,20 A  80,23 A  83,23 A  84,20 -  80,24 -  86,20 B  89,23 B  86,24 -  "
       "100,20 A  101,20 B  102,20 -  100,21 -  120,20 C  139,20 C  120,39 C  "
       "198,198 A  199,199 B  197,198 -  220,220 B  221,221 B  222,222 -  219,219 -  240,240 -  "
       "300,20 R  301,20 -  302,20 R  300,21 -  301,21 R  302,21 -  303,20 R  305,20 R  304,21 R  306,20 -  "
       "400,20 A  401,20 A  402,20 -  403,20 B  400,21 -  400,22 C  420,20 B  422,20 -  440,20 -  441,21 C  443,22 A  "
       "460,20 A  464,20 A  460,28 C  500,20 A  501,21 B  501,20 -  "
       # resize.lua
       "400,100 B  401,100 B  402,100 -  403,100 -  404,100 A  405,100 A  410,100 B  412,100 -  413,100 -  415,100 A  "
       "420,100 B  422,100 B  423,100 A  425,100 A  426,100 -  430,100 B  431,100 B  432,100 A  434,100 A  "
       "440,100 B  441,100 B  442,100 -  443,100 A  444,100 A  450,100 B  452,100 B  453,100 A  455,100 A  "
       "460,100 B  462,100 B  463,100 -  470,100 B  472,100 -  475,100 A  "
       "480,100 -  482,100 -  484,100 B  486,100 B  488,100 B  489,100 A  492,100 B  493,100 -  496,100 -  "
       "500,100 -  501,100 -  502,100 B  505,100 B  506,100 A  507,100 A  520,100 B  720,100 B  919,100 B  920,100 -  "
       "400,110 B  405,112 B  406,110 A  411,112 A  420,110 B  422,110 B  423,110 A  425,112 A  426,110 B  431,110 A  "
       "440,110 A  442,112 A  443,110 -  443,113 B  445,115 B  446,115 -  442,113 -  "
       "400,130 R  401,130 -  410,130 R  411,130 R  412,130 -  413,130 -  414,130 R  415,131 R  410,132 -  412,132 R  413,133 R  414,133 -  "
       "430,130 R  431,130 R  432,130 -  433,130 R  434,130 R  435,130 -  430,131 -  432,131 R  432,132 R  432,133 -  440,130 R  441,130 -  "
       "420,130 R  421,131 R  422,130 -  424,130 R  422,132 R  423,133 R  420,133 -  "
       "320,20 R  325,20 R  322,20 -  320,23 -  340,20 -  339,20 R  337,20 R  336,20 -")


# the same with the game's copy gone: only what was resized, and our own copy, are still there
GONE = "20,20 A  300,20 R  400,20 -  403,20 -  400,22 -  420,20 B  441,21 C  460,20 A  460,28 C  500,20 A  501,21 B"


def make_art(folder):
    """A .GAF with each way of storing a frame, and a .FNT with one letter, x."""
    def frame(w, h, x, y, at, clear=9, packed=0, layers=0):
        return struct.pack("<HHhhBBBBIII", w, h, x, y, clear, packed, layers, 0, 0, at, 0)

    a, b, c, o = 10, 60, 200, 9
    data = bytearray(struct.pack("<III", 0x00010100, 5, 0) + bytes(20))

    def add(blob):
        data.extend(blob)
        return len(data) - len(blob)

    def sprite(i, name, frames):
        at = add(struct.pack("<HBBI32s", len(frames), 1, 0, 0, name) + b"".join(struct.pack("<II", f, t) for f, t in frames))
        struct.pack_into("<I", data, 12 + i * 4, at)

    plain = add(frame(4, 3, 0, 0, add(bytes([a, a, o, b, o, b, b, a, c, c, c, c]))))
    rows = [bytes([1 << 2 | 2, b, 2 << 1 | 1]), bytes([0 << 2, b]), b""]        # repeat 2, skip 2; copy 1; nothing
    packed = add(frame(4, 3, 0, 0, add(b"".join(struct.pack("<H", len(r)) + r for r in rows)), packed=1))
    low = add(frame(2, 1, -1, -1, add(bytes([c, c]))))
    high = add(frame(4, 1, -3, -2, add(bytes([a, a, a, a])), clear=8))           # two of them past the frame's side
    layered = add(frame(5, 4, 0, 0, add(struct.pack("<II", low, high)), layers=2))
    move1 = add(frame(2, 2, 2, 2, add(bytes([a, o, o, b]))))
    move2 = add(frame(2, 2, 0, 0, add(bytes([b, o, o, b]))))
    sprite(0, b"PLAIN", [(plain, 1), (packed, 1), (layered, 1)])
    sprite(1, b"MOVE", [(move1, 15), (move2, 30)])
    sprite(2, b"plain", [(move1, 1)])                                           # the first of a name counts
    sprite(3, b"BROKEN", [(add(frame(9, 9, 0, 0, 1 << 30)), 1)])
    struct.pack_into("<I", data, 12 + 16, 1 << 30)                              # one that is not there
    (folder / "art.gaf").write_bytes(data)
    (folder / "lent.gaf").write_bytes(data)
    (folder / "cut.gaf").write_bytes(data[:30])
    font = bytearray(struct.pack("<BBBB", 2, 0, 1, 0) + bytes(512))
    struct.pack_into("<H", font, 4 + ord("x") * 2, len(font))
    (folder / "art.fnt").write_bytes(font + bytes([3, 0b10101000]))
    (folder / "bad.fnt").write_bytes(font)


def wrong_art(ppm, expected=ART):
    data = Path(ppm).read_bytes().split(b"255\n", 1)[1]

    def at(place):
        x, y = map(int, place.split(","))
        return tuple(data[(y * 1024 + x) * 3:][:3])

    words = expected.split()
    known = {"A": at("2,2"), "B": at("6,2"), "C": at("10,2"), "R": (255, 0, 0)}
    bad = [] if len(set(known.values())) == 4 else [f"art: the colours are the same: {known}"]
    for place, wanted in zip(words[::2], words[1::2]):
        got = next((k for k, v in known.items() if v == at(place)), "-")
        if got != wanted:
            bad.append(f"art: {place} is {got}, not {wanted}")
    return bad


def wrong_pixels(ppm, scale):
    data = Path(ppm).read_bytes().split(b"255\n", 1)[1]
    words = PANELS[scale].split()
    bad = []
    for place, wanted in zip(words[::2], words[1::2]):
        x, y = map(int, place.split(","))
        got = tuple(data[(y * 1024 + x) * 3:][:3])
        if got != COLORS.get(wanted, got) or wanted == "-" and got in COLORS.values():
            bad.append(f"panels at scale {scale}: {place} is {got}, not {wanted}")
    return bad


# host.c's lists of functions, and what the reference calls them on
CALLED = {"LIBRARY": "Game.", "WIDGET": "self:", "UNIT": "unit:", "BUTTON": "button:", "IMAGE": "image:"}


def undocumented():
    """What host.c gives a widget and docs/lua-widgets.md does not name, and the other way round."""
    code, page = (WIDGETS / "host.c").read_text(), REFERENCE.read_text(encoding="utf-8")
    facts = (WIDGETS.parent / "lua" / "facts.c").read_text()
    headings = re.findall(r"^#+ (.+)$", re.sub(r"```.*?```", "", page, flags=re.S), re.M)

    def listed(name):
        return re.search(rf"{name}\[\w*\] = {{(.*?)}};", code + facts, re.S)[1]

    functions = [on + f for name, on in CALLED.items() for f in re.findall(r'{ "(\w+)", \w+ }', listed(name))]
    callbacks = [f"widget:{c}" for c in re.findall(r'"(\w+)"', listed("FUNCTIONS"))]
    fields = re.findall(r'(?:Number|Text|Name|Bool)\(L, "(\w+)"', code + facts) + re.findall(r"(?:FIELD|FLAG)\((\w+)(?:, K_|\);)", facts)
    fields += [f for name in ("GAME_FIELDS", "SCREEN_FIELDS", "MOUSE_FIELDS", "PLAYER_FIELDS", "UNIT_FIELDS") for text in re.findall(rf"{name}\[\w*\] = {{(.*?)}};", code + facts, re.S)
               for f in re.findall(r'"(\w+)"', text)]
    entries = functions + callbacks
    bad = [f"no entry for {e}" for e in entries if e not in headings]
    bad += [f"{h} is not in host.c" for h in headings if re.match(r"(Game\.|\w+:)[A-Z]\w*$", h) and h not in entries]
    bad += [f"`{f}` is not in the list of every function" for f in functions if f"| [`{f}`](#{re.sub('[.:]', '', f).lower()}) |" not in page]
    bad += [f"the field {f} is not named" for f in sorted(set(fields)) if f"`{f}`" not in page and not re.search(rf"\b{f} = [,}}]", page)]       # `count`, or `{ count = , }`
    anchors = {re.sub(r"[^\w\- ]", "", h.lower()).replace(" ", "-") for h in headings}
    bad += [f"a link to #{a}, which is not there" for a in sorted(set(re.findall(r"\]\(#([^)]+)\)", page)) - anchors)]
    bad += [f"a link to {f}, which is not there" for f in sorted(set(re.findall(r"\]\(([^)#]+)\)", page))) if not (REFERENCE.parent / f).exists()]
    return [f"{REFERENCE.name}: {b}" for b in bad]


def untold(ran, name):
    """What was drawn without word of it before (WgSurface.touch), and whether holes were told as drawn on."""
    told = re.search(r"touched (\d+) changed (\d+) untold (\d+) late (\d+)", ran)
    touched, changed, never, late = map(int, told.groups()) if told else (0, 0, 1, 1)
    return [f"{name}: {told and told.group()}"] if never or late or not changed or touched > changed * 1.25 else []


def main():
    with tempfile.TemporaryDirectory() as work:
        run, env = build(work)
        check = len(sys.argv) == 1
        folder = HERE / "widgets" if check else Path(sys.argv[1]).resolve()
        args = [f"on={f}" for f in EXPECTED] + ["key=x", "down=20,20", "key=F9", "down=710,510", "key=F8", "down=720,420", "down=645,212", "down=500,100"] if check else sys.argv[3:]
        done = subprocess.run([*run, str(folder), "60", "out.ppm", *args], cwd=work, env=env,
                              capture_output=True, text=True, timeout=120)
        if not check:
            print(done.stdout, end="")
            from PIL import Image
            Image.open(Path(work) / "out.ppm").save(sys.argv[2])
            return done.returncode
        scaled = subprocess.run([*run, str(HERE / "scale"), "60", "out.ppm", "scale=1.5", "down=300,201"], cwd=work, env=env,
                                capture_output=True, text=True, timeout=120).stdout
        bad = undocumented()
        for scale in PANELS:
            ran = subprocess.run([*run, str(HERE / "panel"), "10", "out.ppm", f"scale={scale}"], cwd=work, env=env,
                                 capture_output=True, text=True, timeout=120).stdout
            if "widget widgets/panel.lua state 2 " not in ran:
                bad.append(f"the panels did not run:\n{ran}")
            if "widget widgets/again.lua state 2 " not in ran:
                bad.append(f"drawing while the options are read:\n{ran}")
            bad += wrong_pixels(Path(work) / "out.ppm", scale) + untold(ran, f"panels at {scale}")

        art = Path(work) / "art"
        shutil.copytree(HERE / "art", art)
        make_art(art)
        ran = subprocess.run([*run, str(art), "10", "out.ppm"], cwd=work, env=env, capture_output=True, text=True, timeout=120).stdout
        bad += wrong_art(Path(work) / "out.ppm") + untold(ran, "art")
        gone = subprocess.run([*run, str(art), "6", "out.ppm"], cwd=work, env=env, capture_output=True, text=True, timeout=120).stdout
        bad += [f"{b} (without the game's copy)" for b in wrong_art(Path(work) / "out.ppm", GONE)]
        if "lent.lua state 2 " not in gone:
            bad.append(f"art: the widget did not outlive the game's copy:\n{gone}")
        for wanted in ("art.lua state 2 ", "lent.lua state 2 ", "resize.lua state 2 ", "noname.lua state 3 ", "say which of its sprites", "nosprite.lua state 3 ",
                       "no sprite of that name, but PLAIN, MOVE, plain, BROKEN", "broken.lua state 3 ", "cut.lua state 3 ", "badfont.lua state 3 "):
            if wanted not in ran:
                bad.append(f"art: no {wanted!r} in\n{ran}")

    bad += untold(done.stdout, "widgets")
    # two boxes that touch still do, and every other size is checked by the widget itself
    for wanted in ("widget widgets/scale.lua state 2 ", "down 300,201: taken", "area 0 17,17 49x30 ", "area 0 66,17 50x30 "):
        if wanted not in scaled:
            bad.append(f"at one and a half times: no {wanted!r} in\n{scaled}")
    if done.returncode:
        bad.append(f"the host ended with {done.returncode}")
    if "fpu 007f" not in done.stdout:
        bad.append("the x87 control word was not put back to TA's")
    for wanted in ("down 645,212: taken", "down 500,100: passed on"):        # a cover on the minimap, and the minimap
        if wanted not in done.stdout:
            bad.append(f"no {wanted!r}")
    pressed = [line for line in done.stdout.splitlines() if line.startswith("pressed ")]
    if pressed != ["pressed menu 3", "pressed menu 4"]:     # the key and the click that asked for it
        bad.append(f"pressed without the player, or not at all: {pressed}")
    told = [line for line in done.stdout.splitlines() if line.startswith("sent to ")]
    if [t.split() for t in told] != [["sent", "to", "7", "aa", "2", "7.5"], ["sent", "to", "7", "nobody", "1", "0"], ["sent", "to", "7", "flames", "3", "0", "both"]]:
        bad.append(f"sent to a unit: {told}")
    bad += [line for line in done.stdout.splitlines() if line.startswith("asked ")]
    if "orders kept 1" not in done.stdout:
        bad.append("TA's panel was not kept on its orders")
    seen = {}
    for line in done.stdout.splitlines():
        if line.startswith("widget widgets/"):
            name, rest = line[len("widget widgets/"):].split(" state ", 1)
            seen[name] = (int(rest.split()[0]), rest.split(" why ", 1)[-1] if " why " in rest else "")
    for name, (state, why) in EXPECTED.items():
        got = seen.get(name)
        good = got is not None and got[0] == state and why in got[1]
        print("ok  " if good else "FAIL", name, "" if good else f"expected {state} {why!r}, got {got}")
        if not good:
            bad.append(name)
    for b in bad:
        print("FAILED:", b)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
