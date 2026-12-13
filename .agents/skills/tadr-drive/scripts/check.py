#!/usr/bin/env python3
"""The skill's *Maintaining this skill* rules, executable:

    python .agents/skills/tadr-drive/scripts/check.py

Exit 0 when clean. Reports every `tadr-cli <verb>` the skill names that the tool has no parser for;
every pipe command in references/pipe.md's tables that the checkout's DebugPipeServer.cpp and
PipeDriving.cpp do not answer; every scripts/, references/, scenarios/ and src/ path the skill
names that does not exist; a `.claude/skills/<name>/SKILL.md` for Claude Code whose name and
description are not SKILL.md's; dates and history markers, which the skill must not carry; and SKILL.md
at 500 lines or more.
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tadrdrive.cli import build_parser  # noqa: E402
from tadrdrive.core import REPO, SKILL  # noqa: E402

FILES = [SKILL / "SKILL.md", *sorted((SKILL / "references").glob("*.md"))]
HISTORY = re.compile(r"20\d\d-\d\d-\d\d|\[(CORRECTED|HISTORY|SUPERSEDED|MEASURED)|\bused to\b|\bsince 20\d\d")


def verbs() -> set:
    """Every verb, and every `group sub` pair, the tool's parser has."""
    names = set()
    for action in build_parser()._actions:
        if isinstance(action, argparse._SubParsersAction):
            for verb, sub in action.choices.items():
                names.add(verb)
                for a in sub._actions:
                    if isinstance(a, argparse._SubParsersAction):
                        names.update(f"{verb} {s}" for s in a.choices)
    return names


def main() -> int:
    findings = []
    text = {f: f.read_text(encoding="utf-8") for f in FILES}
    known = verbs()
    for f, t in text.items():
        for m in re.finditer(r"\btadr-cli ([a-z_]+)(?: ([a-z_]+))?", t):
            verb, sub = m.group(1), m.group(2)
            if verb not in known:
                findings.append(f"NO SUCH VERB: tadr-cli {verb} ({f.name})")
            elif sub and f"{verb} {sub}" not in known and any(k.startswith(verb + " ") for k in known):
                findings.append(f"NO SUCH VERB: tadr-cli {verb} {sub} ({f.name})")
    claude = REPO / ".claude" / "skills" / SKILL.name / "SKILL.md"
    front = lambda t: t[:t.index("\n---", 4)] if t.startswith("---\n") else None
    if not claude.exists():
        findings.append(f"NO CLAUDE CODE ENTRY: {claude.relative_to(REPO)}")
    elif front(claude.read_text(encoding="utf-8")) != front(text[SKILL / "SKILL.md"]):
        findings.append(f"CLAUDE CODE ENTRY DIFFERS: {claude.relative_to(REPO)}'s name and description "
                        f"are not SKILL.md's")
    dd = REPO / "src" / "DDraw"
    if (dd / "PipeDriving.cpp").exists():
        src = (dd / "DebugPipeServer.cpp").read_text(errors="replace") + (dd / "PipeDriving.cpp").read_text(errors="replace")
        answered = set(re.findall(r'cmd == "([a-z_]+)"', src)) | set(re.findall(r'\{ "([a-z_]+)", PipeWhere', src))
        for c in sorted(set(re.findall(r"(?m)^\| `([a-z_]+)", text[SKILL / "references" / "pipe.md"]))):
            if c not in answered:
                findings.append(f"NO HANDLER in the checkout: {c}")
    else:
        print("skipped the pipe commands: this checkout has no src/DDraw/PipeDriving.cpp")
    for f, t in text.items():
        for p in set(re.findall(r"\b((?:scripts|references|scenarios)/[A-Za-z0-9_./-]+)", t)):
            p = p.rstrip(".,:;)")
            if not (SKILL / p).exists():
                findings.append(f"ABSENT: {p} ({f.name})")
        for p in set(re.findall(r"\b(src/[A-Za-z0-9_./-]+\.(?:cpp|h|vcxproj|sln|txt|ini))", t)):
            if not (REPO / p).exists():
                findings.append(f"ABSENT: {p} ({f.name})")
        body = t.split("## Maintaining this skill")[0]
        for i, line in enumerate(body.splitlines(), 1):
            if HISTORY.search(line):
                findings.append(f"HISTORY: {f.name}:{i}: {line.strip()[:80]}")
    n = len(text[SKILL / "SKILL.md"].splitlines())
    if n >= 500:
        findings.append(f"SKILL.md is {n} lines (under 500)")
    for line in findings:
        print("  " + line)
    print("clean" if not findings else f"{len(findings)} finding(s)")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
