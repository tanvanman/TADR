#!/usr/bin/env python3
"""offsets.py [--base REF] [--out FILE]: every raw structure offset a branch adds, and the tamem.h fields it may be.

Run from the worktree. It reads the lines `git diff BASE...HEAD` adds under src/ (src/3rdparty left out), finds each
read or write at a constant offset from a pointer in the forms it knows (`p + 0x10` in a cast or a file word,
`(T*)(p + 16)`, `reinterpret_cast<BYTE*>(p) + 0x10`, `reinterpret_cast<BYTE*>(p)[0x22]`, `Get<T>(p, OFF)`,
`Put<T>(p, OFF, v)`, `[reg + 0x1C]` and `[reg + 1Ch]` in assembly), resolves a named offset through the file's own
constants, and
lists, for each, the `tamem.h` structures that have a member at that offset, best first: by how many of the
offsets the same pointer is read at they all name, then by the words the structure's name shares with the code
around the line. Moved code counts as added: the diff is read without rename detection, and the reviewer does not
tell either. It also lists the structures the branch declares outside tamem.h, each a possible second copy of a type
tamem.h has (checklist 2.6), in the files that include tamem.h. A form it does not know is missed: the list is where the structures reviewer starts.

The layouts are the compiler's own, from MSVC's /d1reportAllClassLayout, so a field no static_assert covers is
found too: msvc-wine's cl on Linux (MSVC_BIN, MSVC_WINEPREFIX, as build-linux.sh), `cl` on the PATH on Windows
(a Visual Studio developer prompt). Without a compiler, or when it fails on tamem.h, it falls back to tamem.h's
static_asserts, and says so.

It changes nothing in the repository: it runs git, and the compiler on a file in a temporary folder it removes,
and writes only --out. It decides nothing: a hit is a question for the reviewer, which names the field or cites the
search of tamem.h that shows the object has no type (brief-offsets.md). Prints the number of hits; exits 2 when git
cannot give the range, rather than report none.
"""
import argparse, collections, os, re, shutil, subprocess, sys, tempfile

SOURCES = (".c", ".cc", ".cpp", ".h", ".hpp", ".inl")
MAX_OFFSET = 0x40000            # an engine structure's field; above it, an address in the exe (rule 4's matter)
NUM = r"0[xX][0-9A-Fa-f]+|\d+"
ASMNUM = r"0[xX][0-9A-Fa-f]+|[0-9][0-9A-Fa-f]*[hH]\b|\d+"     # MASM writes hex as 0B6h
NAME = r"[A-Za-z_]\w*"
BASE = r"[A-Za-z_]\w*(?:(?:->|\.)\w+|\[[^\]]*\])*"
ACCESS = re.compile(r"cast\s*<|\*\s*\(|\(\s*(?:const\s+)?(?:unsigned\s+)?(?:char|BYTE|WORD|DWORD|int|short|void|float|"
                    r"double|u?int\d+_t|UINT|USHORT|ULONG|LONG)\b[^)]*\*\s*\)|Word\s*\(|\bGet\s*<|\bPut\s*<|memcpy|memcmp")
SUFFIX = r"(?:[uU][lL]{0,2}|[lL]{1,2}[uU]?)?"    # 0x44u, 16UL: the number is the same
PLUS = re.compile(r"(?<![\w>.])(" + BASE + r")\s*\+\s*(" + NUM + r"|[A-Z][A-Z0-9_]{2,}|k[A-Z]\w*)" + SUFFIX + r"\b")
GETPUT = re.compile(r"\b(?:Get|Put)\s*<[^;]*?>\s*\(\s*([^,()]+?)\s*,\s*(" + NUM + r"|" + NAME + r")\s*[,)]")
OFF = r"(" + NUM + r"|[A-Z][A-Z0-9_]{2,}|k[A-Z]\w*)" + SUFFIX + r"\b"
TYPE = r"(?:const\s+)?[\w:]+(?:\s+const)?\s*\*+\s*(?:const\s*)?"
# A cast's result plus an offset or with a subscript: reinterpret_cast<const BYTE*>(p) + 0x10, ((BYTE*)p) + 0x10,
# reinterpret_cast<const BYTE*>(p)[0x22]; and an offset inside a C cast's parentheses, (int*)(p + 16), any number.
CASTPLUS = re.compile(r"(?:cast\s*<\s*" + TYPE + r">\s*\(\s*(" + BASE + r")\s*\)|\(\s*\(\s*" + TYPE + r"\)\s*("
                      + BASE + r")\s*\))\s*(?:\+\s*" + OFF + r"|\[\s*" + OFF + r"\s*\])")
CCAST = re.compile(r"\(\s*" + TYPE + r"\)\s*\(\s*(" + BASE + r")\s*\+\s*" + OFF + r"\s*\)")
ASM = re.compile(r"\[\s*(e[abcd]x|e[sd]i|ebp|esp)\s*\+\s*(" + ASMNUM + r")\s*\]", re.I)
MNEMONIC = re.compile(r"\s*(?:__asm\s+)?(?:mov|movzx|movsx|lea|cmp|test|add|sub|and|or|xor|push|pop|inc|dec|imul|shl|"
                      r"shr|sar|xchg|fld|fild|fst|fstp|fistp|fcomp|fadd|fmul|call|jmp)\b", re.I)
# A declaration: `static`, `const`, `typedef` or a template before it, `alignas(4)` or `__declspec(...)` in it, a name
# that may be qualified (LuaUnits::Unit) or none, `final`, a base list; its brace on the line (LOCALSTRUCT) or, as most
# of the tree writes it, on a line after it with nothing else on this one (LOCALSTRUCT_HEAD).
DECL = (r"^\s*(?:(?:static|const|constexpr|typedef|inline)\s+|template\s*<[^>]*>\s*)*(?:struct|union)\b\s*"
        r"(?:(?:alignas|__declspec)\s*\([^)]*\)\s*)*(" + NAME + r"(?:::" + NAME + r")*)?\s*(?:final\s*)?(?::(?!:)[^{;]*)?")
LOCALSTRUCT = re.compile(DECL + r"\{")
LOCALSTRUCT_HEAD = re.compile(DECL + r"$")
CONST = re.compile(r"\b(" + NAME + r")\s*=\s*(0[xX][0-9A-Fa-f]+|\d+)" + SUFFIX + r"\b")
STACK = re.compile(r"(?:^|->|\.)(?:esp|ebp)$", re.I)   # a frame's slot: the call's own layout, not a structure
def num(text):
    """A number as C or MASM writes it; None for one that is neither (010 is decimal 10 here, as most code means)."""
    try:
        if text[-1] in "hH":
            return int(text[:-1], 16)
        return int(text, 16) if text[:2].lower() == "0x" else int(text, 10)
    except ValueError:
        return None


STOP = {"the", "and", "struct", "class", "info", "data", "type", "ptr", "p", "s", "of", "to", "a"}


def run(args, **kw):
    return subprocess.run(args, capture_output=True, text=True, errors="replace", **kw)


def words(text):
    """The lower-case words of identifiers: CamelCase, snake_case and digits split; `3do` kept whole."""
    out = set()
    for ident in re.findall(r"[A-Za-z_][A-Za-z0-9_]*", text):
        for part in re.findall(r"3[dD][oO]|[A-Z]+(?![a-z])|[A-Z]?[a-z]+|[0-9]+", ident.replace("_", " ")):
            w = part.lower()
            if len(w) > 2 and w not in STOP:
                out.add(w)
    return out


def find_cl():
    if os.name == "nt":
        cl = shutil.which("cl")
        return ([cl], None) if cl else (None, None)
    msvc = os.environ.get("MSVC_BIN", os.path.expanduser("~/.local/opt/msvc/bin/x86"))
    cl = os.path.join(msvc, "cl")
    if not os.access(cl, os.X_OK):
        return None, None
    env = dict(os.environ, WINEDEBUG="-all",
               WINEPREFIX=os.environ.get("MSVC_WINEPREFIX", os.path.expanduser("~/.local/opt/msvc-wineprefix")))
    return [cl], env


def layouts(tamem):
    """{struct: (size, [(offset, member, type)])} for every structure tamem.h defines, and where it came from."""
    text = open(tamem, encoding="utf-8", errors="replace").read()
    ours = set(re.findall(r"\b(?:struct|class|union)\s+(" + NAME + r")\s*(?::[^{;]*)?\{", text))
    ours |= set(re.findall(r"\}\s*(" + NAME + r")\s*;", text))
    cl, env = find_cl()
    failed = "no compiler found, so "
    if cl:
        # A copy of the file, compiled alone in a folder of its own: no /I, since /I src/DDraw would have tamem.h's
        # <ddraw.h> open the project's own ddraw.h, which does not compile by itself. All its includes are <...>.
        tmp = tempfile.mkdtemp()
        dump, rc = "", None
        try:
            shutil.copyfile(tamem, os.path.join(tmp, "tamem.h"))
            unit = os.path.join(tmp, "t.cpp")
            with open(unit, "w") as f:
                f.write('#include <windows.h>\n#include "tamem.h"\n')
            r = run(cl + ["/nologo", "/c", "/EHsc", "/std:c++17", "/d1reportAllClassLayout",
                          "/Fo" + os.path.join(tmp, "t.obj"), unit], env=env, cwd=tmp)
            rc = r.returncode
            dump = r.stdout if rc == 0 else ""     # a failed compile may have printed some layouts: none is taken
        except OSError as e:
            failed = "the compiler could not be run (%s), so " % e.strerror
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        if rc in (126, 127):
            failed = "the compiler could not be run (%d: no wine or no shell?), so " % rc
        elif rc:
            failed = "the compiler failed on tamem.h (%d), so " % rc
        elif rc == 0:
            failed = "the compiler gave no layout of tamem.h's structures, so "
        found, cur = {}, None
        for line in dump.splitlines():
            m = re.match(r"^class (\S+)\tsize\((\d+)\):", line)
            if m:
                cur = m.group(1) if m.group(1) in ours else None
                if cur:
                    found[cur] = (int(m.group(2)), [])
                continue
            m = cur and re.match(r"^\s*(\d+)\.?\s*\|\s*(.*?)\s*$", line)
            if m and not m.group(2).startswith("<alignment"):
                field = re.sub(r"\s*\(bitstart=.*", "", m.group(2))
                parts = field.rsplit(" ", 1)
                found[cur][1].append((int(m.group(1)), parts[-1], parts[0] if len(parts) == 2 else ""))
        if found:
            return found, "the compiler's layouts (/d1reportAllClassLayout)"
    found = collections.defaultdict(lambda: (0, []))
    for s, f, v in re.findall(r"offsetof\(\s*(\w+)\s*,\s*([\w.\[\]]+)\s*\)\s*==\s*(" + NUM + r")", text):
        found[s][1].append((num(v), f, ""))
    for s in found:
        members = sorted(set(found[s][1]))
        found[s] = (max(o for o, _, _ in members) + 1, members)
    return dict(found), "tamem.h's static_asserts only (%sa field without an assert is missed)" % failed


def asserted(tamem):
    text = open(tamem, encoding="utf-8", errors="replace").read()
    return {(s, f) for s, f in re.findall(r"offsetof\(\s*(\w+)\s*,\s*([\w.]+)\s*\)", text)}


def added_lines(base):
    if base.startswith("-") or run(["git", "rev-parse", "--verify", "--quiet", base + "^{commit}"]).returncode:
        print("offsets.py: %r is not a commit here: nothing was checked" % base, file=sys.stderr)
        sys.exit(2)
    r = run(["git", "diff", "-U0", "--no-color", "--no-ext-diff", "--no-renames", "--src-prefix=a/", "--dst-prefix=b/",
             base + "...HEAD", "--", "src",
             ":(exclude)src/3rdparty"])
    if r.returncode:
        print("offsets.py: git diff failed, nothing was checked: " + r.stderr.strip(), file=sys.stderr)
        sys.exit(2)
    diff = r.stdout
    path, line, out = None, 0, []
    for d in diff.splitlines():
        if d.startswith("+++ "):
            path = d[6:] if d.startswith("+++ b/") else None
        elif d.startswith("@@"):
            line = int(re.search(r"\+(\d+)", d).group(1))
        elif path and path.endswith(SOURCES):
            if d.startswith("+"):
                out.append((path, line, d[1:]))
                line += 1
            elif not d.startswith(("-", "\\")):         # "\ No newline at end of file" is no line
                line += 1
    return out


def code(line):
    """The line without its // comment and string literals, so text about an offset is not an access."""
    line = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
    line = re.sub(r"/\*.*?\*/", " ", line)
    return line.split("//", 1)[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--base", default="upstream/master")
    ap.add_argument("--out", default="-")
    ap.add_argument("--tamem", default="src/DDraw/tamem.h")
    a = ap.parse_args()
    structs, source = layouts(a.tamem)
    has_assert = asserted(a.tamem)
    files, consts = {}, {}

    def lines_of(path):
        if path not in files:
            try:
                files[path] = open(path, encoding="utf-8", errors="replace").read().splitlines()
            except OSError:
                files[path] = []
            consts[path] = {n: num(v) for l in files[path] for n, v in CONST.findall(code(l)) if num(v) is not None}
        return files[path]

    hits = []                   # (path, line, text, base, offset, how, named)
    declared = []               # (path, line, name, text): a structure declared outside tamem.h
    skipped = collections.Counter()
    for path, n, text in added_lines(a.base):
        lines_of(path)
        c = code(text)
        found = []
        m = LOCALSTRUCT.match(c)
        if not m and LOCALSTRUCT_HEAD.match(c):
            after = [l for l in files[path][n:n + 8] if code(l).strip()]     # blank and comment lines skipped
            m = LOCALSTRUCT_HEAD.match(c) if after and after[0].lstrip().startswith("{") else None
        if m and os.path.basename(path) != os.path.basename(a.tamem) and \
                any(re.match(r'\s*#\s*include\s*"tamem\.h"', l) for l in files[path]):
            declared.append((path, n, m.group(1) or "(no name)", text.strip()))
        for cast_base, plain_base, off_plus, off_index in CASTPLUS.findall(c):
            found.append((cast_base or plain_base, off_plus or off_index, "cast"))
        for base, off in CCAST.findall(c):
            found.append((base, off, "cast"))
        for base, off in GETPUT.findall(c):
            found.append((base.strip(), off, "Get/Put"))
        if ACCESS.search(c):
            for base, off in PLUS.findall(c):
                if any(base == b and off == o for b, o, _ in found):
                    continue
                if not re.fullmatch(NUM, off) or off.lower().startswith("0x") or "cast" in c:
                    found.append((base, off, "pointer + offset"))
        if MNEMONIC.match(c):
            for reg, off in ASM.findall(c):
                found.append((reg, off, "assembly"))
        for base, off, how in found:
            if re.fullmatch(ASMNUM, off):
                value, named = num(off), None
            elif off in consts[path]:
                value, named = consts[path][off], off
            else:
                continue
            if value is None or value >= MAX_OFFSET or (how == "pointer + offset" and value == 0):
                continue
            if STACK.search(base) or (how != "assembly" and re.fullmatch(r"[A-Z][A-Z0-9_]*", base)):
                skipped["a stack slot or an address, not a structure"] += 1
            elif how == "pointer + offset" and not named and not off.lower().startswith("0x") and value < 4:
                skipped["a step of 1 to 3 bytes or values, not a field"] += 1
            else:
                hits.append((path, n, text.strip(), base, value, how, named))

    # The offsets each pointer is read at, near one another in one file: a structure that names all of them is
    # far more likely than one that names one.
    groups = collections.defaultdict(set)
    for path, n, _, base, value, how, _ in hits:
        groups[(path, base, n // 80)].add(value)

    def candidates(path, n, base, value):
        src = lines_of(path)
        near = " ".join(src[max(0, n - 13):n + 12])
        hint, here = words(base), words(near)
        group = groups[(path, base, n // 80)]
        out = []
        for s, (size, members) in structs.items():
            if value >= size:
                continue
            at = [m for m in members if m[0] == value]
            offs = {m[0] for m in members}
            covers = len(group & offs)
            sw = words(s)
            score = 4 * len(sw & hint) + len(sw & here) + (3 * covers if len(group) > 1 else 0)
            if at:
                score += 2 * len({w for m in at for w in words(m[1])} & (hint | here))
            if score <= 0:
                continue
            if at:
                names = ", ".join(m[1] + ("" if (s, m[1]) in has_assert else " (no static_assert)") for m in at)
                what = "%s::%s" % (s, names)
            else:
                inside = max((m for m in members if m[0] < value), key=lambda m: m[0], default=None)
                if not inside:
                    continue
                what = "%s, inside %s (+0x%X)%s" % (s, inside[1], value - inside[0],
                                                     ": a generic member, split it (2.2)"
                                                     if re.match(r"(data|unk|pad|field_|_)", inside[1], re.I) else "")
            if len(group) > 1:
                what += "; names %d of the %d offsets this pointer is read at here" % (covers, len(group))
            out.append((score + (2 if at else 0), what))
        out.sort(key=lambda x: -x[0])
        return [w for _, w in out[:4]]

    if a.out == "-" and hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")     # a Windows console is cp1252
    out = open(a.out, "w", encoding="utf-8") if a.out != "-" else sys.stdout
    print("# Raw offsets this branch adds\n", file=out)
    print("From `git diff %s...HEAD`, src/ without src/3rdparty; layouts from %s; %d structures.\n"
          % (a.base, source, len(structs)), file=out)
    print("Each needs a verdict (brief-offsets.md): the field it is, or the search of tamem.h that shows the object has no "
          "type. A pointer read from a typed field is that field, even when what it points to has no type. "
          "`p + N` is read as N bytes: where p points at something wider than a byte (`char** argv`), the offset "
          "is N times that, and the members listed for it are not the ones.\n",
          file=out)
    for i, (path, n, text, base, value, how, named) in enumerate(hits, 1):
        print("%d. `%s:%d` (%s) `%s`: `%s` + 0x%X%s" % (i, path, n, how, text[:160], base, value,
                                                         " (`%s`)" % named if named else ""), file=out)
        cand = candidates(path, n, base, value)
        for c in cand:
            print("   - %s" % c, file=out)
        if not cand:
            print("   - no tamem.h structure matches by name: find what `%s` points to and search tamem.h for it"
                  % base, file=out)
    if not hits:
        print("None.", file=out)
    print("\n## Structures declared outside tamem.h\n", file=out)
    print("Each needs a verdict too: the engine object or file format it is, and the tamem.h type (2.6) or the "
          "file's named offsets (HpiFile.h, ModelFile.h) it copies; or the search of tamem.h that shows it has none, "
          "or that it is TADR's own.\n", file=out)
    for path, n, name, text in declared:
        print("- `%s:%d` %s: `%s`" % (path, n, name, text[:160]), file=out)
    if not declared:
        print("None.", file=out)
    for why, k in sorted(skipped.items()):
        print("\nNot listed: %d, %s." % (k, why), file=out)
    print("%d raw offset(s)" % len(hits), file=sys.stderr)


if __name__ == "__main__":
    main()
