#!/usr/bin/env python3
"""Offline tests for the chat font (ChatFont.cpp + the bundled CHATFONT_TTF resource).

ChatFont draws Haettenschweiler when it is installed, else the bundled ESCFONT.
This compiles the real ChatFont.cpp with MSVC (32-bit, like tdraw.dll)
into a test executable that links a TTF as RCDATA, then runs it against real
GDI. In every working variant: every size 1..128 builds; drawn glyphs equal
GDI's own rendering pixel for pixel; leading spaces advance and Measure ends
where the pen ends (the backdrop box); crisp placement; no write outside the
surface; no GDI handle leak; log capped.

  installed   Haettenschweiler installed here is used, the bundled font never
              registered (SKIPPED on a machine without it)
  preferred   the same rule with Verdana as the preferred face: any machine
  bundled     preferred face installed nowhere: the bundled ESCFONT is used
  renamed     the bundled TTF renamed to a family installed nowhere: proves
              resource -> AddFontMemResourceEx -> CreateFont on any machine
  substitute  bundled face name the resource does not provide: refuse
  missing     no resource linked: refuse
  corrupt     a resource that is not a font: refuse

Static checks: resource.h / ddraw.rc / the TTF / ChatFont.cpp agree on the id,
file, face name and weight; the TTF is OFL-licensed, its licence file is next
to it, and it allows embedding. --dll PATH: the built tdraw.dll carries the TTF
unchanged. --mutants: source mutations of ChatFont.cpp the suite must catch.

Blind to: TotalA.exe, the chat draw hooks, the 8-bit palette, cnc-ddraw, and
what a player sees. Those need a live run.
"""
import argparse
import ctypes
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
DDRAW = HERE.parent
sys.path.insert(0, str(HERE))
import drawn_move_toolchain as toolchain  # noqa: E402

TTF = DDRAW / 'resources' / 'default' / 'fonts' / 'ESCFONT.ttf'
LICENCE = TTF.with_name('ESCFONT-OFL.txt')
FACE = 'ESCFONT'                      # the bundled TTF's family (weight 400)
FACE_WEIGHT = 400
INSTALLED = 'Haettenschweiler'        # used instead when installed
NOWHERE = 'TADRTestNoSuchFace'        # a preferred face installed nowhere
RENAMED = 'TADRTst'                   # same length as FACE: in-place rename
assert len(RENAMED) == len(FACE)
RESOURCE_ID = 20


# --------------------------------------------------------------------------- TTF helpers
def _tables(data):
    num = struct.unpack_from('>H', data, 4)[0]
    out = {}
    for i in range(num):
        tag, chk, off, length = struct.unpack_from('>4sIII', data, 12 + 16 * i)
        out[tag.decode('latin1')] = (12 + 16 * i, off, length)
    return out


def _checksum(b):
    b = b + b'\0' * (-len(b) % 4)
    return sum(struct.unpack('>%dI' % (len(b) // 4), b)) & 0xFFFFFFFF


def ttf_names(data):
    """{nameID: set(str)} from the name table."""
    _, off, _ = _tables(data)['name']
    fmt, count, so = struct.unpack_from('>HHH', data, off)
    names = {}
    for i in range(count):
        pid, eid, lid, nid, ln, o = struct.unpack_from('>HHHHHH', data, off + 6 + 12 * i)
        raw = data[off + so + o: off + so + o + ln]
        s = raw.decode('utf-16-be', 'replace') if pid in (0, 3) else raw.decode('latin1')
        names.setdefault(nid, set()).add(s)
    return names


def renamed_ttf(data, old, new):
    """Same-length rename inside the name table only, checksums fixed."""
    data = bytearray(data)
    t = _tables(data)
    rec, off, length = t['name']
    name = bytes(data[off:off + length])
    n2 = name.replace(old.encode('latin1'), new.encode('latin1'))
    n2 = n2.replace(old.encode('utf-16-be'), new.encode('utf-16-be'))
    assert n2 != name and len(n2) == len(name)
    data[off:off + length] = n2
    struct.pack_into('>I', data, rec + 4, _checksum(n2))
    hrec, hoff, hlen = t['head']
    struct.pack_into('>I', data, hoff + 8, 0)
    struct.pack_into('>I', data, hrec + 4, _checksum(bytes(data[hoff:hoff + hlen])))
    struct.pack_into('>I', data, hoff + 8, (0xB1B0AFBA - _checksum(bytes(data))) & 0xFFFFFFFF)
    return bytes(data)


# --------------------------------------------------------------------------- static checks
CODEPAGES = ('cp1250', 'cp1251', 'cp1252', 'cp1253', 'cp1254', 'cp1257')


def ttf_cmap(data):
    """Unicode code points mapped to a glyph by the format-4 (3,1) / (0,3) cmap."""
    _, off, _ = _tables(data)['cmap']
    n = struct.unpack_from('>H', data, off + 2)[0]
    for i in range(n):
        pid, eid, so = struct.unpack_from('>HHI', data, off + 4 + 8 * i)
        if (pid, eid) not in ((3, 1), (0, 3)):
            continue
        t = off + so
        if struct.unpack_from('>H', data, t)[0] != 4:
            continue
        segx2 = struct.unpack_from('>H', data, t + 6)[0]
        seg = segx2 // 2
        ends = struct.unpack_from('>%dH' % seg, data, t + 14)
        starts = struct.unpack_from('>%dH' % seg, data, t + 16 + segx2)
        deltas = struct.unpack_from('>%dh' % seg, data, t + 16 + 2 * segx2)
        ro_off = t + 16 + 3 * segx2
        ros = struct.unpack_from('>%dH' % seg, data, ro_off)
        cps = set()
        for k in range(seg):
            for c in range(starts[k], ends[k] + 1):
                if c == 0xFFFF:
                    continue
                if ros[k] == 0:
                    g = (c + deltas[k]) & 0xFFFF
                else:
                    g = struct.unpack_from('>H', data, ro_off + 2 * k + ros[k] + 2 * (c - starts[k]))[0]
                    g = (g + deltas[k]) & 0xFFFF if g else 0
                if g:
                    cps.add(c)
        return cps
    raise ValueError('no format-4 Unicode cmap')


def coverage_errors(data):
    """Every defined cp1252 byte 0x20..0xFF (but DEL) needs a glyph; other code pages are reported.

    TotalA.exe's text input takes only 0x20..0x7E, so typed chat never holds
    another byte; player names and other text can."""
    cps = ttf_cmap(data)
    out = []
    for cp in CODEPAGES:
        miss, total = [], 0
        for b in range(0x20, 0x100):
            if b == 0x7F:
                continue
            try:
                ch = bytes([b]).decode(cp)
            except UnicodeDecodeError:
                continue      # byte undefined in this code page
            total += 1
            if ord(ch) not in cps:
                miss.append(f'{b:#04x}')
        if cp == 'cp1252' and miss:
            out.append(f'TTF lacks glyphs for {cp} bytes {" ".join(miss)}')
        print(f'  {"PASS" if not miss else "info"} {cp}: {total - len(miss)}/{total} defined bytes have a glyph')
    return out


def os2(data):
    _, off, _ = _tables(data)['OS/2']
    weight, fs_type = struct.unpack_from('>H', data, off + 4)[0], struct.unpack_from('>H', data, off + 8)[0]
    return weight, fs_type


def static_checks():
    errors = []
    res_h = (DDRAW / 'resource.h').read_bytes().decode('latin1')
    m = re.findall(r'#define\s+CHATFONT_TTF\s+(\d+)', res_h)
    if m != [str(RESOURCE_ID)]:
        errors.append(f'resource.h: CHATFONT_TTF defined {m}, expected once as {RESOURCE_ID}')
    ids = re.findall(r'#define\s+(\w+)\s+(\d+)\s*$', res_h, re.M)
    clash = [n for n, v in ids if v == str(RESOURCE_ID) and n != 'CHATFONT_TTF' and not n.startswith('IDC_')]
    if clash:
        errors.append(f'resource.h: id {RESOURCE_ID} also used by {clash}')
    rc = (DDRAW / 'ddraw.rc').read_bytes().decode('latin1')
    lines = [l for l in rc.splitlines() if re.match(r'\s*CHATFONT_TTF\s+RCDATA', l)]
    if len(lines) != 1:
        errors.append(f'ddraw.rc: {len(lines)} CHATFONT_TTF RCDATA lines, expected 1 (outside the config #if)')
    else:
        f = re.search(r'"([^"]+)"', lines[0]).group(1)
        if (DDRAW / f).resolve() != TTF.resolve():
            errors.append(f'ddraw.rc points at {f}, not {TTF.relative_to(DDRAW)}')
        # the line must not sit inside the per-config #if block
        before = rc[:rc.index(lines[0])]
        depth = len(re.findall(r'^\s*#if', before, re.M)) - len(re.findall(r'^\s*#endif', before, re.M))
        if depth != 1:   # 1 = the outer language #ifndef/#if block the whole RCDATA section is in
            errors.append(f'ddraw.rc: CHATFONT_TTF line is at #if depth {depth}, expected 1')
    if not TTF.exists():
        errors.append(f'{TTF} missing')
    else:
        data = TTF.read_bytes()
        names = ttf_names(data)
        if FACE not in names.get(1, set()):
            errors.append(f'TTF family names {names.get(1)} lack {FACE}')
        weight, fs_type = os2(data)
        if weight != FACE_WEIGHT:
            errors.append(f'TTF weight {weight}, ChatFont draws it as {FACE_WEIGHT}: GDI would synthesise or lighten it')
        if fs_type & 0x000E and not fs_type & 0x0008:
            errors.append(f'TTF fsType {fs_type:#06x} restricts embedding')
        if not any('SIL Open Font License' in s for s in names.get(13, set())):
            errors.append(f'TTF licence name (13) is not the SIL Open Font License: {names.get(13)}')
        if not LICENCE.exists() or 'SIL OPEN FONT LICENSE Version 1.1' not in LICENCE.read_text(encoding='latin1'):
            errors.append(f'{LICENCE.name} missing or not the OFL 1.1 text')
        errors += coverage_errors(data)
    errors += source_errors((DDRAW / 'ChatFont.cpp').read_text(encoding='latin1'))
    return errors


def source_errors(src):
    """Checks on ChatFont.cpp's text. The variants override both face defines on the
    command line, so only these checks see the defaults a production build compiles."""
    errors = []
    if f'#define CHATFONT_FACE "{INSTALLED}"' not in src:
        errors.append(f'ChatFont.cpp preferred face is not "{INSTALLED}"')
    if f'#define CHATFONT_BUNDLED_FACE "{FACE}"' not in src:
        errors.append(f'ChatFont.cpp bundled face is not "{FACE}"')
    if '{ CHATFONT_BUNDLED_FACE, FW_NORMAL,' not in src or FACE_WEIGHT != 400:
        errors.append('ChatFont.cpp does not draw the bundled face at FW_NORMAL (400)')
    return errors


# --------------------------------------------------------------------------- DLL check
def dll_check(dll):
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.LoadLibraryExW.restype = ctypes.c_void_p
    k32.LoadLibraryExW.argtypes = [ctypes.c_wchar_p, ctypes.c_void_p, ctypes.c_uint32]
    k32.FindResourceW.restype = ctypes.c_void_p
    k32.FindResourceW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
    k32.SizeofResource.restype = ctypes.c_uint32
    k32.SizeofResource.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    k32.LoadResource.restype = ctypes.c_void_p
    k32.LoadResource.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    k32.LockResource.restype = ctypes.c_void_p
    k32.LockResource.argtypes = [ctypes.c_void_p]
    k32.FreeLibrary.argtypes = [ctypes.c_void_p]
    LOAD_LIBRARY_AS_DATAFILE, LOAD_LIBRARY_AS_IMAGE_RESOURCE = 0x2, 0x20
    h = k32.LoadLibraryExW(str(dll), None, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)
    if not h:
        return [f'cannot open {dll} as a resource file (error {ctypes.get_last_error()})']
    try:
        r = k32.FindResourceW(h, ctypes.c_void_p(RESOURCE_ID), ctypes.c_void_p(10))  # RT_RCDATA
        if not r:
            return [f'{dll}: no RCDATA {RESOURCE_ID}']
        size = k32.SizeofResource(h, r)
        p = k32.LockResource(k32.LoadResource(h, r))
        got = ctypes.string_at(p, size)
    finally:
        k32.FreeLibrary(h)
    want = TTF.read_bytes()
    if got != want:
        return [f'{dll}: RCDATA {RESOURCE_ID} is {len(got)} B sha256 {hashlib.sha256(got).hexdigest()[:16]}, '
                f'TTF is {len(want)} B sha256 {hashlib.sha256(want).hexdigest()[:16]}']
    print(f'  {dll}: RCDATA {RESOURCE_ID} = {len(got)} B, identical to {TTF.name}')
    return []


# --------------------------------------------------------------------------- build + run
VARIANTS = {
    # name: (mode, preferred face, bundled face, resource: 'real' | 'renamed' | 'corrupt' | None,
    #        face it must draw, origin word in its log line)
    'installed': (0, INSTALLED, FACE, 'real', INSTALLED, 'installed'),
    'preferred': (5, 'Verdana', FACE, 'real', 'Verdana', 'installed'),
    'bundled': (1, NOWHERE, FACE, 'real', FACE, 'bundled'),
    'renamed': (6, NOWHERE, RENAMED, 'renamed', RENAMED, 'bundled'),
    'substitute': (2, NOWHERE, RENAMED, 'real', None, None),
    'missing': (3, NOWHERE, FACE, None, None, None),
    'corrupt': (4, NOWHERE, FACE, 'corrupt', None, None),
}


def build_and_run(work, name, chatfont_src, verbose=True):
    mode, preferred, bundled, res, expect, origin = VARIANTS[name]
    d = work / name
    d.mkdir(parents=True, exist_ok=True)
    env = toolchain.msvc_env()
    objs = []
    if res:
        if res == 'real':
            data = TTF.read_bytes()
        elif res == 'renamed':
            data = renamed_ttf(TTF.read_bytes(), FACE, RENAMED)
        else:   # a resource that is there but is not a font
            data = b'not a font ' * 400
        (d / 'font.ttf').write_bytes(data)
        (d / 'test.rc').write_text(f'{RESOURCE_ID} RCDATA "font.ttf"\n', encoding='ascii')
        rc = shutil.which('rc', path=env.get('PATH') or env.get('Path'))
        subprocess.run([rc, '/nologo', '/fo', 'test.res', 'test.rc'], cwd=d, env=env, check=True,
                       capture_output=True)
        objs.append(str(d / 'test.res'))
    # The project's own defines (ddraw.vcxproj); no /I: quoted includes resolve
    # next to each source, angle includes (<ddraw.h>) reach the SDK, as in the DLL.
    defines = ['WIN32', '_WINDOWS', '_CRT_SECURE_NO_WARNINGS', '_CRT_NONSTDC_NO_WARNINGS',
               '_WIN32_WINNT=0x0601', 'WINVER=0x0601', 'TDRAW_CONFIG_ESCALATION',
               f'CHAT_FONT_TEST_MODE={mode}']
    defines += [f'CHATFONT_FACE="{preferred}"', f'CHATFONT_BUNDLED_FACE="{bundled}"',
                f'CHATFONT_BUNDLED_FACE_FOR_TEST="{FACE}"']
    if expect:
        defines += [f'CHAT_FONT_TEST_EXPECT="{expect}"', f'CHAT_FONT_TEST_ORIGIN="{origin}"']
    cmd = [toolchain.cl(), '/nologo', '/std:c++17', '/EHsc', '/W3', '/WX', '/utf-8', '/Od', '/MT', '/Zi',
           ] + ['/D' + x for x in defines] + \
          [str(HERE / 'chat_font_test.cpp'), str(chatfont_src)] + objs + \
          ['/Fe' + str(d / 'chat_font_test.exe'), '/Fo' + str(d) + '\\', '/Fd' + str(d / 'test.pdb'),
           '/link', 'gdi32.lib', 'user32.lib']
    r = subprocess.run(cmd, cwd=d, env=env, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout[-4000:], r.stderr[-2000:])
        return False, 'compile failed'
    r = subprocess.run([str(d / 'chat_font_test.exe')], cwd=d, capture_output=True, text=True, timeout=900)
    if verbose:
        print(r.stdout.rstrip())
    return r.returncode == 0, r.stdout


MUTANTS = [
    # (name, [(old, new), ...], variants that must fail). Each old must occur once.
    # which face, in which order, registered when
    ('installed face not checked', [('return _stricmp(gotFace, f.name) == 0;', 'return true;')], ['bundled']),
    ('installed face ignored', [('if (FaceAvailable(kInstalledFace, got))\n\t\t\treturn g_face = &kInstalledFace;\n', '')],
     ['preferred']),
    ('bundled font registered even when not needed',
     [('\t\tg_faceDecided = true;\n', '\t\tg_faceDecided = true;\n\t\tRegisterBundledFont();\n')], ['preferred']),
    ('skip registration', [('if (!RegisterBundledFont())\n\t\t\treturn NULL;', '')], ['renamed']),
    # the variants override both face defines, so the static checks catch these two
    ('bundled face Verdana', [('#define CHATFONT_BUNDLED_FACE "ESCFONT"', '#define CHATFONT_BUNDLED_FACE "Verdana"')], ['static']),
    ('bundled face synthetic bold', [('{ CHATFONT_BUNDLED_FACE, FW_NORMAL,', '{ CHATFONT_BUNDLED_FACE, FW_BOLD,')], ['static']),
    ('preferred face Verdana', [('#define CHATFONT_FACE "Haettenschweiler"', '#define CHATFONT_FACE "Verdana"')], ['static']),
    ('installed face synthetic bold', [('{ CHATFONT_FACE, FW_NORMAL,', '{ CHATFONT_FACE, FW_BOLD,')], ['preferred']),
    ('no log', [('ChatFont::Log(g_status);', '')], ['preferred']),
    ('log uncapped', [('s_logged < 16', 's_logged < 1000')], ['preferred']),
    ('registration result ignored', [('if (!h || count == 0)', 'if (false)')], ['corrupt']),
    ('leak HFONT', [('DeleteObject(font);\n\tDeleteDC(hdc);\n\treturn ok;', 'DeleteDC(hdc);\n\treturn ok;')], ['preferred']),
    ('wrong resource id', [('MAKEINTRESOURCEA(CHATFONT_TTF)', 'MAKEINTRESOURCEA(CHATFONT_TTF + 1)')], ['bundled']),
    # the rasteriser: overhanging ink kept, placed, anchored, clipped
    ('capture at pen 0 (old clipping)', [('ExtTextOutA(hdc, padX, padY,', 'ExtTextOutA(hdc, 0, 0,')], ['bundled']),
    ('ignore ink box left', [('const int px = cx + g.left + gx;', 'const int px = cx + gx;')], ['bundled']),
    ('ignore ink box top', [('const int py = y + g.top - g_inkTop + gy;', 'const int py = y + gy - g_inkTop;')], ['bundled']),
    ('no row clamp', [('if (width > pitch)', 'if (false)')], ['bundled']),
    ('no column clip', [('if ((unsigned)px < (unsigned)width)', 'if (true)')], ['bundled']),
    ('no row clip', [('if ((unsigned)py >= (unsigned)height)', 'if (false)')], ['bundled']),
    # the backdrop box and the anchor (the maintainer's nit), crisp placement
    # ESCFONT's glyphs all start at the pen (no left overhang), so only a face with one (Verdana's j) shows these two
    ('Measure ignores the first bearing', [('return w - FirstInkLeft((const unsigned char*)str);', 'return w;')], ['preferred']),
    ('DrawString ignores the first bearing', [('int cx = x - FirstInkLeft((const unsigned char*)str);', 'int cx = x;')], ['preferred']),
    ('leading spaces skipped (old)', [
        ('static int FirstInkLeft(const unsigned char* str)\n{\n', 'static int FirstInkLeft(const unsigned char* str)\n{\n\tint lead = 0;\n'),
        ('\t\t\treturn g_glyphs[*p].left;\n', '\t\t\treturn lead + g_glyphs[*p].left;\n\t\tlead += g_glyphs[*p].advance;\n')],
     ['bundled']),
    ('ASCII ink offset not measured', [('g_asciiInk = asciiTop == INT_MAX ? 0 : asciiTop - g_inkTop;', 'g_asciiInk = 0;')], ['bundled']),
]


def run_mutants(work):
    src = (DDRAW / 'ChatFont.cpp').read_text(encoding='utf-8').replace('\r\n', '\n')
    survived = []
    for name, edits, must_fail in MUTANTS:
        stale = [old for old, new in edits if src.count(old) != 1]
        if stale:
            print(f'  MUTANT {name}: pattern found {[src.count(o) for o in stale]} times - mutant is stale')
            survived.append(name)
            continue
        md = work / ('mutant_' + re.sub(r'\W+', '_', name))
        md.mkdir(parents=True, exist_ok=True)
        f = md / 'ChatFont.cpp'
        mutated = src
        for old, new in edits:
            mutated = mutated.replace(old, new)
        # the copy lives elsewhere: point its quoted includes back at src/DDraw
        mutated = re.sub(r'#include "([^"]+)"',
                         lambda m: '#include "' + (DDRAW / m.group(1)).as_posix() + '"', mutated)
        f.write_text(mutated, encoding='utf-8')
        killed_by = ['static'] if source_errors(mutated) else []
        for v in VARIANTS:
            ok, _ = build_and_run(md, v, f, verbose=False)
            if not ok:
                killed_by.append(v)
        killed = bool(killed_by)
        print(f'  MUTANT {name}: {"killed by " + ",".join(killed_by) if killed else "SURVIVED"}'
              f'{"" if set(must_fail) <= set(killed_by) or not killed else "  (expected also " + ",".join(sorted(set(must_fail) - set(killed_by))) + ")"}')
        if not killed:
            survived.append(name)
    return survived


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dll', type=Path, action='append', default=[], help='built tdraw.dll to check')
    ap.add_argument('--mutants', action='store_true')
    ap.add_argument('--keep', type=Path, help='work folder to keep (default: temporary)')
    a = ap.parse_args()

    failures = []
    print('== static checks')
    errs = static_checks()
    for e in errs:
        print('  FAIL', e)
    failures += errs
    if not errs:
        print('  PASS resource.h, ddraw.rc, TTF and ChatFont.cpp agree')

    work = a.keep or Path(tempfile.mkdtemp(prefix='chat_font_test_'))
    work.mkdir(parents=True, exist_ok=True)
    skipped = []
    for v in VARIANTS:
        print(f'== variant {v}')
        ok, out = build_and_run(work, v, DDRAW / 'ChatFont.cpp')
        if not ok:
            failures.append(f'variant {v}')
        elif 'SKIP:' in out:
            skipped.append(v)

    for dll in a.dll:
        print(f'== built DLL {dll}')
        errs = dll_check(dll)
        for e in errs:
            print('  FAIL', e)
        failures += errs

    if a.mutants:
        print('== mutants')
        survived = run_mutants(work)
        failures += [f'mutant survived: {s}' for s in survived]

    if not a.keep:
        shutil.rmtree(work, ignore_errors=True)
    print('== RESULT:', ('PASS' + (f' ({", ".join(skipped)} skipped)' if skipped else ''))
          if not failures else 'FAIL (' + '; '.join(failures) + ')')
    return 0 if not failures else 1


if __name__ == '__main__':
    sys.exit(main())
