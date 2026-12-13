---
name: tadr-drive
description: Launch and drive a TADR game (Total Annihilation with this repository's tdraw.dll) from the command line with `tadr-cli`, on Windows natively or on Linux under Wine -- isolated instances copied from the folder you play from, for OTA and the mods TADR builds for (BTA, ProTA, TA Zero, Twilight, Total Mayhem, Escalation), scripted keyboard and mouse the engine acknowledges, the gadget tree, unit catalogues, the live roster, memory reads, the camera, screenshots and scenarios, all through TADR's debug pipe. Use when asked to run, start, test or drive TADR or a TADR-based mod, to reproduce a TADR bug, or to check a TADR change in a running game.
---

# tadr-drive, for Claude Code

The skill is `.agents/skills/tadr-drive/SKILL.md`, at the repository's root, where every agent finds
it. Read that file and follow it. Its paths (`scripts/`, `references/`, `scenarios/`) are relative
to `.agents/skills/tadr-drive/`, not to this folder.

This file is here because Claude Code reads skills from `.claude/skills/` only. Committed, it comes
with every clone, worktree and branch, so nothing has to be set up. Its `name` and `description` are
the real skill's, and `.agents/skills/tadr-drive/scripts/check.py` fails when they differ.
