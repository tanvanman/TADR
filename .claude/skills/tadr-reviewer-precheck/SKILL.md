---
name: tadr-reviewer-precheck
description: The final pass on a TADR pull request before it is opened or pushed -- two fresh, read-only reviewers apply the rules tanvanman/TADR's automated reviewer enforces, reconstructed from its own past reviews, to the branch's diff, and predicts what it would block on or nit. Use before opening or pushing a TADR pull request, or when asked what the TADR reviewer would say about a change.
---

# tadr-reviewer-precheck, for Claude Code

The skill is `.agents/skills/tadr-reviewer-precheck/SKILL.md`, at the repository's root, where every
agent finds it. Read that file and follow it. Its paths (`scripts/`, `references/`) are relative to
`.agents/skills/tadr-reviewer-precheck/`, not to this folder.

This file is here because Claude Code reads skills from `.claude/skills/` only. Committed, it comes
with every clone, worktree and branch, so nothing has to be set up. Its `name` and `description` are
the real skill's.
