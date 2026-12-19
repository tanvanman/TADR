TA Demo Recorder, community enhancements for Total Annihilation

Forked from https://svn.riouxsvn.com/tadr with contributors:
- Rime
- Xpoy
- N72
- Fnordia, SJ and Yeha

## Agent skills

TADR skills follow the Agent Skills format (https://agentskills.io) and thus are stored under
`.agents/skills/`.

### Skills for TADR

- [tadr-cli: run and drive TADR games from a coding agent](docs/tadr-drive.md)
- [tadr-reviewer-precheck: Tries to reproduce the automated reviewer and find issues without having to wait 24h](docs/tadr-reviewer-precheck.md)

### Claude Code

Claude Code reads skills from `.claude/skills/` rather than `.agents/skills/`, so each skill also has
a short `.claude/skills/<name>/SKILL.md`, committed, that sends Claude Code to the real one. Nothing
to set up: it comes with every clone, worktree and branch, on Windows too. This is a compromise until
Claude Code adopts the `.agents/skills/` standard: symlinks in git, or junctions made by a setup
script on Windows, were worse for long-term support than this.

### What the skills need

Python 3.10 or later (on Windows with the `py` launcher); to build `tdraw.dll`, Visual Studio's
MSBuild on Windows, or msvc-wine on Linux; on Linux, Wine and Xvfb to run the game. To refresh
tadr-reviewer-precheck's rules: nothing more on Windows, the GitHub CLI (`gh`) on Linux and macOS.
