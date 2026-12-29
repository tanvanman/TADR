"""Cross-check the recorder's cheat-detection probes against a mod's TotalA.exe patch file.

TCheckMemoryCheats.Execute (TAMem/TAMemManipulations.pas) is a raw byte compare against
hardcoded virtual addresses in TotalA.exe.  Every TAF mod ships its own binary-patched
exe, so a mod whose patch set overwrites one of those addresses trips the corresponding
cheat bit for 100% of its players, permanently -- a hardcoded-address collision, not
cheating.

Patches reach TotalA.exe two ways, and TestByte reads live process MEMORY so it sees
both: a hex-edited exe on disk, or runtime patching applied by the mod's own dplayx.dll
(the patch loader our tplayx.dll wraps -- NOT our recorder) from a patch script stored in
its RCDATA resource, type 10 / id 1000.  Mods have switched between the two in both
directions, so a stock-looking exe on disk proves nothing.  This tool accepts either a
patch .txt or a dplayx.dll and pulls the script out itself.

Usage:
    python check_cheat_probe_collisions.py <Mod-patches.txt | dplayx.dll> [TotalA.exe ...]
    python check_cheat_probe_collisions.py --tdraw <path-to-tadr-ddraw-source>

--tdraw sweeps our OWN runtime patcher (tdraw.dll) the same way.  It is
mechanism-independent by design: rather than parse 170+ SingleHook /
InlineSingleHook / WriteProcessMemory sites - where one regex miss would produce a
false clean - it collects EVERY TA-range hex literal in the tree and flags any that
lands within SAFETY bytes of a probe.  Since every patch address originates from a
literal (possibly plus a small offset) and the longest patch tdraw applies anywhere
is 25 bytes, a clean result with SAFETY=128 is conclusive.

Any exes given are used to sanity-check the VA -> file-offset mapping via their PE
section tables.  Only an exe from the same lineage as the mod's baseline will agree;
D:\\CAVEDOG\\TOTALA and D:\\games\\TA-Base are NOT the TAF baseline and will disagree at
every probe for unrelated reasons.
"""

import collections
import io
import os
import re
import struct
import sys

# TCheckMemoryCheats.Execute probes: (VA, expected_stock_byte, cheat_name).
# The bit is set when the byte DIFFERS -- except ResourcesFreeze, marked [inv],
# which is set when the bytes MATCH.
PROBES = [
    (0x489CF5, 0x04, "Invulnerability"),

    (0x401805, 0x67, "Invisible"),
    (0x4017E7, 0x0F, "Invisible"),
    (0x401808, 0x76, "Invisible"),
    (0x40181E, 0xD9, "Invisible"),

    (0x402AD9, 0x01, "FastBuild"),
    (0x403EFF, 0x01, "FastBuild"),
    (0x4041F5, 0x01, "FastBuild"),
    (0x4142D2, 0x01, "FastBuild"),
    (0x4146F3, 0x01, "FastBuild"),

    # these two are tested twice, for FastBuild and for InfiniteResources
    (0x4018BD, 0xD8, "FastBuild+InfiniteResources"),
    (0x4018D9, 0xD8, "FastBuild+InfiniteResources"),

    (0x484470, 0x7D, "LosRadar"),
    (0x4844A9, 0x0F, "LosRadar"),
    (0x466CCB, 0x0F, "LosRadar"),
    (0x466C38, 0x0F, "LosRadar"),
    (0x466D16, 0x75, "LosRadar"),
    (0x466E31, 0x08, "LosRadar"),
    (0x48BC5E, 0x1E, "LosRadar"),

    (0x457ACF, 0x74, "ControlMenu"),
    (0x47D4C0, 0x0F, "BuildAnywhere"),
    (0x404298, 0x8A, "InstantCapture"),
    (0x43CF98, 0x91, "SpecialMove"),

    (0x46704A, 0x31, "JamAll"),
    (0x467041, 0x88, "JamAll"),

    (0x499DE7, 0xC1, "ExtraDamage"),

    (0x41BACD, 0xDB, "InstantBuild"),
    (0x41BACE, 0x81, "InstantBuild"),
    (0x41BB37, 0x81, "InstantBuild"),
    (0x41BB38, 0x86, "InstantBuild"),

    (0x401AC1, 0x90, "ResourcesFreeze[inv]"),
    (0x401AC2, 0x90, "ResourcesFreeze[inv]"),
    (0x401AC3, 0x90, "ResourcesFreeze[inv]"),
    (0x401AC4, 0x90, "ResourcesFreeze[inv]"),
    (0x401AC5, 0x90, "ResourcesFreeze[inv]"),
    (0x401AC6, 0x90, "ResourcesFreeze[inv]"),
    (0x401AFE, 0x90, "ResourcesFreeze[inv]"),
    (0x401AFF, 0x90, "ResourcesFreeze[inv]"),
    (0x401B00, 0x90, "ResourcesFreeze[inv]"),
    (0x401B01, 0x90, "ResourcesFreeze[inv]"),
    (0x401B02, 0x90, "ResourcesFreeze[inv]"),
    (0x401B03, 0x90, "ResourcesFreeze[inv]"),
]

# image base 0x400000, .text VA 0x1000 at raw 0x400 -- holds for every TA exe seen so far,
# but confirm with --exe rather than assuming it.
DELTA = 0x400C00

# --tdraw: 5x the longest patch tdraw applies anywhere (measured at 25 bytes -
# max byte-array payload is 16, max explicit hook length is 25).
TDRAW_SAFETY = 128


def extract_patch_script(path):
    """Return the patch script text.  Accepts a .txt, or a dplayx.dll carrying it in
    RCDATA (resource type 10).  Raises if a DLL has no such resource."""
    with open(path, "rb") as fh:
        head = fh.read(2)
    if head != b"MZ":
        with open(path, encoding="latin-1") as fh:
            return fh.read()
    with open(path, "rb") as fh:
        data = fh.read()
    for name, off, size in pe_resources(data):
        if name.startswith("10/"):
            return data[off:off + size].decode("latin-1")
    raise ValueError("%s has no RCDATA (type 10) patch script" % path)


def parse_patches(path):
    """Yield (file_offset, patch_bytes, [comment lines]) for each patch= block."""
    out = []
    comment = []
    off = None
    for line in extract_patch_script(path).splitlines():
        s = line.strip()
        if s.startswith(";"):
            c = s.lstrip("; ").rstrip()
            if c and not c.startswith("row "):
                comment.append(c)
            continue
        m = re.match(r"^\[([0-9A-Fa-f]{8})\]$", s)
        if m:
            off = int(m.group(1), 16)
            continue
        m = re.match(r"^patch=([0-9A-Fa-f ]+)$", s)
        if m and off is not None:
            data = bytes(int(x, 16) for x in m.group(1).split())
            out.append((off, data, comment))
            off = None
            comment = []
    return out


def pe_resources(data):
    """Yield (name_path, file_offset, size) for every resource in a PE."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    rsrc_rva = struct.unpack_from("<I", data, pe + 24 + 96 + 2 * 8)[0]
    if not rsrc_rva:
        return []
    root = va_to_off(data, rsrc_rva + struct.unpack_from("<I", data, pe + 24 + 28)[0])
    if root is None:
        return []
    out = []

    def walk(off, path):
        nnamed, nid = struct.unpack_from("<HH", data, off + 12)
        for i in range(nnamed + nid):
            nameoff, dataoff = struct.unpack_from("<II", data, off + 16 + i * 8)
            if nameoff & 0x80000000:
                p = root + (nameoff & 0x7FFFFFFF)
                ln = struct.unpack_from("<H", data, p)[0]
                nm = data[p + 2:p + 2 + ln * 2].decode("utf-16-le", "replace")
            else:
                nm = str(nameoff)
            if dataoff & 0x80000000:
                walk(root + (dataoff & 0x7FFFFFFF), path + [nm])
            else:
                rva, size = struct.unpack_from("<II", data, root + dataoff)
                base = struct.unpack_from("<I", data, pe + 24 + 28)[0]
                out.append(("/".join(path + [nm]), va_to_off(data, rva + base), size))

    walk(root, [])
    return out


def pe_sections(data):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    optsz = struct.unpack_from("<H", data, pe + 20)[0]
    base = struct.unpack_from("<I", data, pe + 24 + 28)[0]
    tbl = pe + 24 + optsz
    secs = []
    for i in range(nsec):
        e = tbl + i * 40
        name = data[e:e + 8].rstrip(b"\0").decode("latin-1")
        vsz, va, rsz, roff = struct.unpack_from("<IIII", data, e + 8)
        secs.append((name, va, vsz, roff, rsz))
    return base, secs


def va_to_off(data, va):
    base, secs = pe_sections(data)
    rva = va - base
    for _name, sva, vsz, roff, rsz in secs:
        if sva <= rva < sva + max(vsz, rsz):
            return roff + (rva - sva)
    return None


def sweep_tdraw(root, safety=TDRAW_SAFETY):
    """Flag any TA-range literal in a source tree that lands near a probe."""
    import collections
    skip = {".git", ".vs", "Debug", "Release", "cmake-build-debug"}
    ext = (".cpp", ".h", ".hpp", ".c", ".inc", ".asm", ".cc")
    hexre = re.compile(r"0[xX]([0-9a-fA-F]{5,8})\b")
    lits = collections.defaultdict(list)
    nfiles = 0
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in skip]
        for fn in filenames:
            if not fn.endswith(ext):
                continue
            p = os.path.join(dirpath, fn)
            try:
                txt = io.open(p, encoding="utf-8", errors="replace").read()
            except Exception:
                continue
            nfiles += 1
            rel = os.path.relpath(p, root)
            inblock = False
            for ln, line in enumerate(txt.split("\n"), 1):
                st = line.strip()
                if inblock:
                    if "*/" in st:
                        inblock = False
                    continue
                if st.startswith("/*"):
                    if "*/" not in st:
                        inblock = True
                    continue
                if st.startswith("//") or st.startswith("*"):
                    continue          # commented-out code is not applied
                for m in hexre.finditer(line.split("//")[0]):
                    v = int(m.group(1), 16)
                    if 0x400000 <= v <= 0x600000:
                        lits[v].append((rel, ln, st[:100]))

    print("files scanned             : %d" % nfiles)
    print("distinct TA-range literals: %d" % len(lits))
    print("safety radius             : %d bytes" % safety)
    print()
    hits = [(pa, name, v) for va, exp, name in PROBES
            for pa in (va,) for v in lits if pa - safety <= v <= pa + safety]
    if not hits:
        print("CLEAN: no literal lands within %d bytes of any cheat probe." % safety)
        return 0
    print("candidates within the safety radius - TRIAGE EACH "
          "(a call target or a commented-out hook is not a patch):")
    for pa, name, v in sorted(set(hits)):
        print("  probe %06X %-20s literal %06X (%+d)" % (pa, name, v, v - pa))
        for rel, ln, src in lits[v][:2]:
            print("        %s:%d  %s" % (rel, ln, src))
    return 0


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    if argv[1] == "--tdraw":
        if len(argv) < 3:
            print("--tdraw needs a source directory")
            return 2
        return sweep_tdraw(argv[2])
    patch_file = argv[1]
    patches = parse_patches(patch_file)
    print("patch file : %s" % patch_file)
    print("blocks     : %d" % len(patches))
    print("mapping    : file_offset = VA - 0x%06X" % DELTA)
    print()

    hits = collections.defaultdict(list)
    for va, exp, name in PROBES:
        off = va - DELTA
        for poff, data, com in patches:
            if poff <= off < poff + len(data):
                hits[name].append((va, off, exp, data[off - poff], com, poff))

    if not hits:
        print("NO COLLISION: no probe address is touched by any patch block.")
        print("(That is a necessary condition for enabling ModAnnounceCheats, not a")
        print(" sufficient one -- the mod may patch at runtime rather than on disk.)")
    for name in sorted(hits):
        inverted = name.endswith("[inv]")
        print("=== Cheat_%s" % name)
        for va, off, exp, newb, com, poff in hits[name]:
            same = (newb == exp)
            trips = same if inverted else not same
            print("  VA %06X (file %05X)  stock %02X -> mod %02X   %s"
                  % (va, off, exp, newb, "TRIPS" if trips else "ok"))
            print("      block [%08X]: %s" % (poff, " | ".join(com[-3:]) if com else "(no comment)"))
        print()

    for exe in argv[2:]:
        with open(exe, "rb") as fh:
            data = fh.read()
        base, secs = pe_sections(data)
        print("--- %s (base %08X)" % (exe, base))
        for va, exp, name in PROBES:
            if name != "Invisible":
                continue
            o = va_to_off(data, va)
            got = data[o] if o is not None else None
            print("    VA %06X -> raw %05X = %02X   stock expects %02X  %s"
                  % (va, o or 0, got, exp, "match" if got == exp else "differs"))
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
