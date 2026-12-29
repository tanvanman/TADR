TA Demo Recorder, community enhancements for Total Annihilation

Forked from https://svn.riouxsvn.com/tadr with contributors:
- Rime
- Xpoy
- N72
- Fnordia, SJ and Yeha

## The engine map

[docs/engine-map](docs/engine-map/README.md) describes `TotalA.exe`: what is at which address, what it does, and how
that is known. Start there before you hook or patch something. Every commit keeps it up to date; [AGENTS.md](AGENTS.md)
tells coding agents how.

Nearly all of it was copied from the [Impure Patch](https://github.com/Code-Herder/ta-impure-patch), another mod of the same
exe. Its [engine pages](https://github.com/Code-Herder/ta-impure-patch/tree/main/research/notes/engine) are a
parallel map that is updated often, so they may explain addresses this one doesn't. Check what they say against the exe,
which has the last word.

## Lua widgets

HUD widgets are small Lua files that draw on the screen or stand in for parts of TA's HUD. They are off
in every mod for now; a mod switches them on with `LUA_ENABLE` in its `config_*.h`.

- [How to use and write them](src/widgets/examples/README.md)
- [Reference: every function, by topic](docs/lua-widgets.md)

## Guides for mod authors

- [Lua unit scripts](docs/lua-unit-scripts.md): a unit's script written in Lua in place of COB, with what COB cannot do.
  Off in every mod until its `config_<mod>.h` sets `LUA_ENABLE` to 1.
- [More than three weapons a unit](docs/extra-weapons.md): up to sixteen, in the unit's FBI and script. Off in every mod
  until its `config_<mod>.h` sets `EXTRA_WEAPONS_ENABLE` to 1.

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
