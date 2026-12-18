#!/usr/bin/env python3
"""Keep the engine map (docs/engine-map) in step with TADR's source.

  engine_map.py check          the commits since the one the map covers, the engine addresses
                               in TADR's source that the map doesn't explain, broken links,
                               and whether what `build` writes is up to date
  engine_map.py find 0x43AFC0  every place the map, and TADR's source, names an address
  engine_map.py build          rewrite the contents lists, address-index.md and index/,
                               and label the links to the Impure Patch
  engine_map.py stamp [REF]    build, check, then record REF (default HEAD) as covered

Exit status: 0 fine, 1 something is missing, broken or out of date, 2 could not run.
Needs Python 3.8+ and git, nothing else.
"""
import argparse
import bisect
import collections
import functools
import re
import subprocess
import sys
from pathlib import Path

MAP = Path(__file__).resolve().parent
ROOT = MAP.parent.parent
README = MAP / "README.md"
INDEX = MAP / "address-index.md"   # with index/*.md, one page per 64 KB of the exe
COVERED = MAP / "covered"         # an empty file per commit the map covers: <date>-<hash>
NAMES = MAP / "names.tsv"          # where each function starts, and what it is called
MAP_PATH = MAP.relative_to(ROOT).as_posix()

SOURCE = re.compile(r"\.(cpp|h|c|pas|inc|dpr|asm|txt|md|py|json|bat|cfg|ini)$", re.I)
SKIP = re.compile(r"(^|/)3rdparty/|SynCommons|FastMM|^AGENTS\.md$|^" + re.escape(MAP_PATH) + "/", re.I)
LOW, HIGH = 0x401000, 0x52B65C      # .text up to the end of .data, zero-filled part included
CODE_END = 0x4FB92A                 # from here on: data, not functions
IMPURE_LABEL = "[Impure GitHub]"
LINK = r"\[((?:[^\[\]]|\[[^\[\]]*\])*)\]"      # a link's text, which may hold one [label]
IMPURE_LINK = re.compile(LINK + r"\((https://github\.com/Code-Herder/ta-impure-patch[^)\s]*)\)")
PAGE_LINK = re.compile(r"\]\(([\w-]+\.md)?(?:#([^)\s]+))?\)")
# In source an address is written 0x43AFC0, 0x0043AFC0, $43AFC0, sub_43AFC0, FUN_0043AFC0 (or any
# other name before _00), 0043AFC0, 43AFC0h
# or, if it has a letter in it, 43AFC0.
IN_SOURCE = re.compile(
    r"(?<![0-9A-Za-z_])(?:(?:0x|\$|[A-Za-z]\w*_(?=00)|(?:sub|loc|locret|off|dword|byte|word|unk|flt|dbl)_)0*"
    r"|00|0?(?=[0-9A-F]{6}h)|(?<![.#-])(?=[0-9]{1,5}[A-F]))"
    r"([45][0-9A-F]{5})(?:u|l|ul|h)?(?![0-9A-Za-z])", re.I)
# The map's pages write 0x43AFC0, sub_43AFC0, 0043AFC0 or, in tables, 43AFC0; a listing's lines start with
# the bare address; and `…FC8` after a full address shares its first digits.
IN_MAP = re.compile(r"(?<![0-9A-Za-z])(?:(?:0x|sub_|loc_)0*|00)([45][0-9A-F]{5})(?![0-9A-Za-z])", re.I)
BARE = re.compile(r"(?<![0-9A-Za-z_.#$/+-])(?=[0-9]{1,5}[A-F])([45][0-9A-F]{5})(?![0-9A-Za-z])")
LISTING = re.compile(r"(?:^\s*| / )([45][0-9A-Fa-f]{5})(?![0-9A-Za-z])")
TAIL = re.compile(r"`…([0-9A-F]{3})`")
RANGE = re.compile(r"0x([45][0-9A-F]{5})`?\s*(?:\.\.|–)\s*`?(?:0x)?([0-9A-F]{6}|[0-9A-F]{2,4})"
                   r"(?![0-9A-Za-z])", re.I)
LONGEST_RANGE = 0x400   # a longer range is an area, not a description of its addresses
CONTENTS = re.compile(r"<!-- contents -->.*?<!-- /contents -->", re.S)
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")


def git(*args, check=True):
    r = subprocess.run(["git", "-C", str(ROOT), *args], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    if r.returncode and check:
        print(f"git {args[0]}: {r.stderr.decode('utf-8', 'replace').strip()}", file=sys.stderr)
        raise SystemExit(2)
    return r.stdout.decode("utf-8", "replace") if not r.returncode else None


def in_history(ref):
    """The full hash of a commit, or None if it isn't in this branch's history."""
    full = (git("rev-parse", "--verify", "--quiet", ref + "^{commit}", check=False) or "").strip()
    if full and git("merge-base", "--is-ancestor", full, "HEAD", check=False) is not None:
        return full
    return None


def pages():
    """The hand-written pages, README first."""
    rest = sorted(p for p in MAP.glob("*.md") if p not in (README, INDEX))
    return [README, *rest]


def read(path):
    return path.read_text(encoding="utf-8")


def headings(text):
    """(line number, level, heading text, GitHub anchor) for each heading outside code."""
    seen, out, fence = collections.Counter(), [], None
    for n, line in enumerate(text.split("\n"), 1):
        f = re.match(r"\s*(```+|~~~+)", line)
        if f:
            fence = None if fence and f[1].startswith(fence) else fence or f[1]
            continue
        h = None if fence else HEADING.match(line)
        if h:
            slug = re.sub(r"[^\w\- ]", "", link_text(h[2]).lower()).strip().replace(" ", "-")
            anchor = f"{slug}-{seen[slug]}" if seen[slug] else slug
            seen[slug] += 1
            out.append((n, len(h[1]), h[2], anchor))
    return out


def lines_of(text, heads):
    """(line number, line, the heading it is under), with the contents list blanked."""
    starts = [h[0] for h in heads]
    text = CONTENTS.sub(lambda m: "\n" * m[0].count("\n"), text)
    for n, line in enumerate(text.split("\n"), 1):
        yield n, line, heads[max(0, bisect.bisect_right(starts, n) - 1)]


def named_in(line):
    """{address: position} of what a line of the map names, in order."""
    found = [(m.start(1), int(m[1], 16)) for r in (IN_MAP, BARE, LISTING) for m in r.finditer(line)]
    for m in TAIL.finditer(line):
        before = [x for x in found if x[0] < m.start()]
        if before:
            found.append((m.start(), max(before)[1] & ~0xFFF | int(m[1], 16)))
    out = {}
    for at, v in sorted(found):
        if LOW <= v < HIGH:
            out.setdefault(v, at)
    return out


def short_ranges(text):
    """(position, first, last) of each range short enough to describe its addresses."""
    for m in RANGE.finditer(text):
        a, b = int(m[1], 16), int(m[1][:-len(m[2])] + m[2], 16)     # the end may be short
        if 0 < b - a <= LONGEST_RANGE:
            yield m.start(), a, b


def names():
    """The sorted function starts, and {address: name} for functions and variables."""
    starts, called = [], {}
    for line in read(NAMES).split("\n"):
        if line.startswith("0x"):
            address, kind, name = (line.split("\t") + ["", ""])[:3]
            called[int(address, 16)] = name.strip()
            if kind == "function":
                starts.append(int(address, 16))
    return sorted(starts), called


def function_of(address, starts):
    """The start of the function an address is in; the address itself if it is in none."""
    i = bisect.bisect_right(starts, address) - 1
    return starts[i] if i >= 0 and address < CODE_END else address


def covered():
    """The commits that the map covers, each with everything before it. Several, when branches
    that were stamped apart have been merged."""
    history = set(git("rev-list", "HEAD").split())
    stamps = [p.name[-40:] for p in COVERED.glob("*-*")]
    found = [c for c in stamps if c in history]
    if len(found) < len(stamps) or not found:
        # A squash or a rebase dropped a stamped commit: the stamps it replaced stand in.
        old = git("log", "--full-history", "--no-renames", "--diff-filter=A", "--name-only",
                  "--format=", "--", f"{MAP_PATH}/covered").split()
        found += [c for c in (name[-40:] for name in old) if c in history][:200]
    if not found:
        print(f"No commit in {MAP_PATH}/covered is in this branch's history. In a shallow clone, "
              "run `git fetch --unshallow`. Otherwise run `stamp` with the last commit you know "
              "the map covers.", file=sys.stderr)
        raise SystemExit(2)
    return git("merge-base", "--independent", *dict.fromkeys(found)).split()


def is_source(path):
    return bool(SOURCE.search(path)) and not SKIP.search(path)


def uses():
    """{address: [(path, line number, line)]} for the engine addresses in TADR's source,
    files git doesn't track yet included."""
    out = collections.defaultdict(list)
    for path in git("ls-files", "-z", "--cached", "--others", "--exclude-standard").split("\0"):
        if is_source(path) and (ROOT / path).is_file():
            text = (ROOT / path).read_bytes().decode("latin-1")
            for n, line in enumerate(text.split("\n"), 1):
                for v in {int(h, 16) for h in IN_SOURCE.findall(line)}:
                    if LOW <= v < HIGH:
                        out[v].append((path, n, line.strip()))
    return out


def new_since(commits, used):
    """The addresses on lines added since all of the commits, uncommitted work included."""
    new = []
    for commit in commits:
        diff = git("diff", "--no-color", "--no-ext-diff", "-U0", commit, "--", ".",
                   f":(exclude){MAP_PATH}").split("\n")
        lines = {sign: "\n".join(x[1:] for x in diff if x.startswith(sign)) for sign in "+-"}
        added, removed = ({int(h, 16) for h in IN_SOURCE.findall(lines[sign])} for sign in "+-")
        new.append(added - removed)
    untracked = set(git("ls-files", "-z", "--others", "--exclude-standard").split("\0"))
    return set.intersection(*new) | {v for v, at in used.items()
                                     if any(a[0] in untracked for a in at)}


def unexplained(used):
    """(the addresses whose function the map doesn't name either, the ones where it does)
    among the addresses in TADR's source that the map doesn't name."""
    named, ranges = set(), []
    for p in pages():
        text = read(p)
        for line in text.split("\n"):
            named.update(named_in(line))
        ranges += [(a, b) for _, a, b in short_ranges(text)]
    starts, _ = names()
    unnamed = {v for v in used.keys() - named if not any(a <= v <= b for a, b in ranges)}
    inside = {v for v in unnamed if function_of(v, starts) in named}
    return unnamed - inside, inside


def broken_links():
    """(page, line number, target) of each link between the map's pages that leads nowhere."""
    heads = {p.name: headings(read(p)) for p in [*pages(), INDEX]}
    anchors = {name: {h[3] for h in hs} for name, hs in heads.items()}
    for p in pages():
        for n, line, _ in lines_of(read(p), heads[p.name]):
            for page, anchor in PAGE_LINK.findall(line):
                page = page or p.name
                if page not in anchors or anchor and anchor not in anchors[page]:
                    yield p.name, n, f"{page}#{anchor}"


def check():
    since = covered()
    new = ("HEAD", "--not", *since)
    commits = git("log", "--reverse", "--no-merges", "--format=%h %s", *new)
    # Only a commit that added a stamp has been read for the map.
    updated = git("log", "--full-history", "--no-merges", "--no-renames", "--diff-filter=A",
                  "--format=%h", *new, "--", f"{MAP_PATH}/covered").split()
    print(f"The map covers TADR up to {' and '.join(c[:12] for c in since)}; "
          f"{len(commits.splitlines())} commit(s) since.")
    for c in commits.splitlines():
        print("  " + c + ("  (updated the map)" if c.split()[0] in updated else ""))
    # A merge's combined diff is empty unless somebody edited the result.
    merges = git("log", "--merges", "--reverse", "--full-history", "--cc", "--no-color",
                 "--format=%x00%h %s", *new, "--", ".", f":(exclude){MAP_PATH}")
    edited = [m.split("\n", 1)[0] for m in merges.split("\0") if "\n@@@" in m]
    if edited:
        print("Merges with edits of their own; read `git show --cc` of these too:")
        for m in edited:
            print("  " + m)
    used = uses()
    missing, inside = unexplained(used)

    def show(v, label):
        path, n, line = used[v][0]
        more = f"  (+{len(used[v]) - 1} more)" if len(used[v]) > 1 else ""
        print(f"{label} 0x{v:06X}  {path}:{n}{more}\n          {line[:110]}")

    places = sorted(inside & new_since(since, used))
    if places:
        print("New places in functions the map knows; add what they teach, if anything:")
    for v in places:
        show(v, "  new  ")
    for v in sorted(missing):
        show(v, "MISSING")
    broken = list(broken_links())
    for page, n, target in broken:
        print(f"BROKEN LINK  {MAP_PATH}/{page}:{n}  {target}")
    stale = out_of_date(generated())
    if stale:
        print("OUT OF DATE, run `build` or `stamp`: " + ", ".join(
            p.relative_to(MAP).as_posix() for p in stale))
    print(f"{len(missing)} address(es) the map doesn't explain, {len(broken)} broken link(s), "
          f"{len(stale)} generated file(s) out of date.")
    return 1 if missing or broken or stale else 0


def find(addresses):
    wanted = []
    for a in addresses:
        try:
            wanted.append(int(re.sub(r"^(0x|\$|sub_|loc_)", "", a, flags=re.I), 16))
        except ValueError:
            print(f"not an address: {a}", file=sys.stderr)
            return 2
    in_map = collections.defaultdict(list)   # address: (place, section, excerpt)
    for p in pages():
        text = read(p)
        for n, line, head in lines_of(text, headings(text)):
            at = named_in(line)
            ranges = list(short_ranges(line))
            for v in wanted:
                i = at.get(v, next((i for i, a, b in ranges if a <= v <= b), None))
                if i is not None:
                    in_map[v].append((f"{MAP_PATH}/{p.name}:{n}", head[2][:70],
                                      line[max(0, i - 60):i + 180].strip()))
    starts, called = names()
    in_source = uses()
    for v in wanted:
        f = function_of(v, starts)
        print(f"0x{v:06X}" + (f", in the function 0x{f:06X}" if f != v else "")
              + (f" ({called[f]})" if called.get(f) else "") + ", in the map:")
        for place, section, excerpt in in_map[v]:
            print(f"  {place}  [{section}]\n      {excerpt}")
        if not in_map[v]:
            print("  nothing" + (f"; try find 0x{f:06X}" if f != v else ""))
        print("in TADR's source:")
        by_file = collections.defaultdict(list)
        for path, n, line in in_source.get(v, ()):
            by_file[path].append((n, line))
        for path, lines in by_file.items():
            for n, line in lines[:3]:
                print(f"  {path}:{n}  {line[:110]}")
            if len(lines) > 3:
                print("    also at " + ", ".join(str(n) for n, _ in lines[3:]))
        if not by_file:
            print("  nothing")
        near = [u for u in sorted(in_source) if u != v and function_of(u, starts) == f]
        if near and f < CODE_END:
            print(f"TADR's other uses in the function 0x{f:06X}:")
        for u in near if f < CODE_END else ():
            files = sorted({path.rsplit("/", 1)[-1] for path, _, _ in in_source[u]})
            print(f"  0x{u:06X}  {', '.join(files)}")
    return 0 if all(in_map[v] for v in wanted) else 1


def label_links(text):
    """Say so in the text of each link that leads to the Impure Patch's repository."""
    return IMPURE_LINK.sub(lambda m: m[0] if m[1].startswith(IMPURE_LABEL)
                           else f"[{IMPURE_LABEL} {m[1]}]({m[2]})", text)


def link_text(heading):
    return re.sub(LINK + r"\([^)]*\)", r"\1", heading)


def cell(text):
    """Text for a table cell."""
    return text.replace("|", "\\|")


def write(path, text):
    if not path.exists() or read(path) != text:
        path.write_bytes(text.encode("utf-8"))
        print(f"wrote {path.relative_to(ROOT).as_posix()}")


@functools.lru_cache(maxsize=None)      # `stamp` needs it twice: to write it, then in check
def generated():
    """{path: text} of what `build` writes: the pages with their contents lists, the index."""
    out = {}
    own = collections.defaultdict(list)      # address: the sections with it in the heading
    where = collections.defaultdict(dict)    # address: the sections that name it, in order
    sections = {}                            # (page, anchor): heading, in the map's order
    for p in pages()[1:]:                    # the README has no entries
        text = label_links(read(p))
        if "<!-- contents -->" in text:
            # A contents list never changes a heading, so the anchors hold after the rewrite.
            inner = [h for h in headings(text) if 2 <= h[1] <= 3]
            top = min((h[1] for h in inner), default=2)
            body = "\n".join(f"{'  ' * (h[1] - top)}- [{link_text(h[2])}](#{h[3]})"
                             for h in inner)
            block = (f"<!-- contents -->\n<details>\n<summary><b>Contents</b></summary>\n\n"
                     f"{body}\n\n</details>\n<!-- /contents -->")
            text = CONTENTS.sub(lambda _: block, text, count=1)
        out[p] = text
        heads = headings(text)
        for h in heads:
            sections[p.name, h[3]] = h[2]
            for v in named_in(h[2]):
                own[v].append((p.name, h[3]))
        for _, line, h in lines_of(text, heads):
            for v in named_in(line):
                where[v][p.name, h[3]] = True
    out.update(index(own, where, sections))
    return out


def out_of_date(new):
    """The generated files that differ from `new`, and the index pages it no longer has."""
    return ([p for p, text in new.items() if not p.exists() or read(p) != text]
            + sorted(set((MAP / "index").glob("*.md")) - new.keys()))


def build():
    new = generated()
    files = set(git("ls-files", "-z", "--cached").split("\0"))
    for p in pages():
        if p.relative_to(ROOT).as_posix() not in files:
            print(f"NOT TRACKED: {p.relative_to(ROOT).as_posix()}, but the index leads to it. "
                  "`git add` it, or move it out of the map and run this again.")
    (MAP / "index").mkdir(exist_ok=True)
    for p in out_of_date(new):
        if p in new:
            write(p, new[p])
        else:
            p.unlink()


def short(heading, limit=70):
    """A heading for a table cell: no tags, no Markdown, not too long."""
    t = re.sub(r"\s*\[(?:[A-Z]+-)?(?:DISASSEMBLED|MEASURED|SOURCE|VERIFIED|INFERRED)[^\]]*\]", "",
               link_text(heading).replace("`", "").replace("*", ""))
    t = t if len(t) <= limit else t[:limit].rsplit(" ", 1)[0].rstrip(" ,;:—-") + "…"
    return cell(re.sub(r"([\[\]<>])", r"\\\1", t))


def index(own, where, sections):
    """{path: text} of the address index. It holds nothing that a change of TADR's code alters,
    and no totals: branches would conflict over it. `find` shows TADR's uses."""
    pages_out = {}
    starts, called = names()
    order = {key: i for i, key in enumerate(sections)}
    groups = collections.defaultdict(list)   # a function's start, or a variable: addresses
    for v in sorted(where):
        groups[function_of(v, starts)].append(v)
    blocks = collections.defaultdict(list)
    for g in sorted(groups):
        blocks[g >> 16].append(g)

    def link(key, text, up=""):
        return f"[{text}]({up}{key[0]}#{key[1]})"

    def explained(g):
        """Each section about this function, with the function's addresses it names."""
        by = collections.defaultdict(list)
        for v in groups[g]:
            for key in where.get(v, ()):
                by[key].append(v)
        ranked = sorted(by, key=lambda k: (k not in own.get(g, ()), g not in by[k],
                                           -len(by[k]), order[k]))
        out = []
        for key in ranked:
            inside = ", ".join(f"`0x{v:06X}`" for v in by[key] if v != g)
            out.append(link(key, f"{key[0][:-3]}: {short(sections[key])}", "../")
                       + (f" — {inside}" if inside else ""))
        return "<br>".join(out)

    summary = []
    for b in sorted(blocks):
        code = [g for g in blocks[b] if g < CODE_END]
        data = [g for g in blocks[b] if g >= CODE_END]
        page = MAP / "index" / f"{b:02X}.md"
        out = [f"# Addresses from 0x{b:02X}0000", "",
               "*Part of the [address index](../address-index.md), generated by "
               "`engine_map.py build`; don't edit it by hand.*"]
        for title, rows, first in (("Functions", code, "Function"),
                                   ("Variables, strings and tables", data, "Address")):
            if not rows:
                continue
            out += ["", f"## {title}", "",
                    f"| {first} | Explained in" + (", and the addresses inside the function"
                                                   if rows is code else "") + " |",
                    "|---|---|"]
            for g in rows:
                name = f"<br>**{called[g].replace('_', chr(92) + '_')}**" if called.get(g) else ""
                out.append(f"| `0x{g:06X}`{name} | {explained(g)} |")
        pages_out[page] = "\n".join(out) + "\n"
        about = collections.Counter(k[0] for g in blocks[b] for v in groups[g]
                                    for k in where.get(v, ()) if not k[0].startswith("tadr-"))
        topics = ", ".join(f"[{n[:-3]}]({n})" for n, _ in about.most_common(3))
        summary.append(f"| [`0x{b:02X}0000`](index/{page.name}) | {topics} |")

    out = ["# Address index", "",
           "**Every address that the [engine map](README.md) names**, in address order, with the "
           "sections that explain it. Open the page of the range "
           "your address is in, or ask `python3 docs/engine-map/engine_map.py find 0x…`, which "
           "also shows where TADR uses it.", "",
           "*Generated by `engine_map.py build`; don't edit it by hand. The function names come "
           "from [names.tsv](names.tsv).*", "",
           "## By range", "", "| Addresses from | Mostly about |",
           "|---|---|", *summary, "",
           "## Addresses with a section of their own", "",
           "The best explained ones: these are named in a heading.", "",
           "| Address | Section |", "|---|---|"]
    for v in sorted(own):
        out.append(f"| `0x{v:06X}` | "
                   + "<br>".join(link(k, cell(link_text(sections[k]))) for k in own[v]) + " |")
    pages_out[INDEX] = "\n".join(out) + "\n"
    return pages_out


def stamp(ref):
    commit = in_history(ref)
    if not commit:
        print(f"{ref} is not in this branch's history", file=sys.stderr)
        return 2
    build()                                  # first: it can change an anchor
    if check():
        print("\nNot stamped: fix these in the map first.")
        return 1
    COVERED.mkdir(exist_ok=True)
    newer = set(git("rev-list", "HEAD", "--not", commit).split())
    for p in COVERED.glob("*-*"):            # what this stamp includes, or a squash dropped
        if p.name[-40:] not in newer:
            p.unlink()
    (COVERED / git("show", "-s", "--format=%cs-%H", commit).strip()).touch()
    print(f"The map now covers TADR up to {commit[:12]}.")
    return 0


def main():
    for s in (sys.stdout, sys.stderr):
        if hasattr(s, "reconfigure"):
            s.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("check")
    sub.add_parser("find").add_argument("address", nargs="+")
    sub.add_parser("build")
    sub.add_parser("stamp").add_argument("ref", nargs="?", default="HEAD")
    a = ap.parse_args()
    if a.cmd == "check":
        return check()
    if a.cmd == "find":
        return find(a.address)
    if a.cmd == "build":
        return build()
    return stamp(a.ref)


if __name__ == "__main__":
    sys.exit(main())
