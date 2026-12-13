# `tadr-cli`: run and drive TADR games from a coding agent

`tadr-cli` is made to be driven by coding agents. It ships as an agent skill,
`.agents/skills/tadr-drive/SKILL.md`, so an agent working on TADR can build `tdraw.dll`, start a
game, put it where its change matters, look at it, read its state and judge the result itself, with
no one at the keyboard. People can run every command too, from a terminal or a script.

It starts Total Annihilation with this repository's `tdraw.dll`, on Windows natively or on Linux
under Wine, and talks to the game through TADR's debug pipe, a build of `tdraw.dll` made with
`TADR_DEBUG_PIPE`: one line a command, one line a reply. So every action is something the game
itself acknowledges, not a guess made from the pixels on the screen.

![Two TADR instances on one machine join one network game and fight](https://github.com/user-attachments/assets/7b8e2d73-84f3-455e-8b52-dc011cfa410f)

*Two instances on one machine, each in its own 800x600 window, played at twice the speed.
`tadr-cli mp start` walks both through TA's multiplayer lobby: the host creates a game, the guest joins
it, both ready up and the game starts. Then `tadr-cli scenario apply` puts 30 kbots on each side and
sends them at each other. Afterwards `tadr-cli mp check` paused the game and found both machines agree
on every unit's owner, type and position.*

## With an agent

Agents that read `.agents/skills/` find the skill there. Claude Code reads `.claude/skills/` instead,
where a short committed `SKILL.md` sends it to the real one, so there is nothing to set up, in any
clone, worktree or branch.

Then ask for the result in plain words, and the agent picks the commands:

> Build the ProTA config, start a skirmish on Two Continents and show me the chat after my change.

> Start a two-player network game, put 30 kbots on each side and check that both machines agree.

The skill also gives the agent its rules: every key and click goes through `tadr-cli`, never your
own mouse or keyboard, and every game it starts is stopped and cleaned up afterwards.

The rest of this page is the commands themselves, which is what the agent runs.

## What it is for

- **Reproducing a bug.** Write the situation down once (the map, the units, where they stand,
  what they were told to do) as a JSON scenario, then put any running game into it with one
  command, as many times as you need.
- **Checking a change to TADR.** Build, launch, put the game where the change matters, look
  (`shot`), read (`roster`, `peek`, `log`), compare with the previous build.
- **Testing multiplayer.** Put two or more instances into one network game on one machine,
  through the real lobby, and check that every machine sees the same units in the same places.
- **Running several games at once.** Each instance is a game folder of its own (on Windows with
  its own registry, on Linux with its own Wine prefix), so instances run beside each other, and
  beside the game you play yourself, without touching it.
- **Scripting.** Every verb returns once the game has done what it was asked, and most take
  `--json`, so a shell or Python script can chain them without sleeping and hoping.

## Getting it

The tool is `.agents/skills/tadr-drive/scripts/tadr-cli` (Python 3.10 or later, standard library
only). Call it as `scripts/tadr-cli` in a POSIX shell, `scripts\tadr-cli.cmd` in cmd or PowerShell, or
`python scripts/tadr-cli.py` from that folder. `tadr-cli --help` and `tadr-cli <verb> --help` list every
option.

It needs:

- **Windows:** Visual Studio's MSBuild to build `tdraw.dll`.
- **Linux:** Wine, Xvfb and msvc-wine.
- **Network games:** DirectPlay that can host a game. Wine's own cannot, so on Linux you supply
  Microsoft's DirectPlay files yourself (`.agents/skills/tadr-drive/references/multiplayer.md`
  says which files and where to name them). On Windows, turn on Windows' DirectPlay feature
  (Control Panel, Turn Windows features on or off, Legacy Components).

Settings that differ from one developer's machine to the next, such as where you play each mod
from and where your DirectPlay files are, go in `.agents/skills/tadr-drive/local.json`. That file
is not committed (`.agents/skills/tadr-drive/references/local-config.md`).

## A first game

```bash
cd .agents/skills/tadr-drive
scripts/tadr-cli build --config prota                      # the pipe build of tdraw.dll
scripts/tadr-cli create p1 --game "<the folder you play ProTA from>"
scripts/tadr-cli launch p1 --map "Two Continents" --player 0:1:0:0 --player 1:2:1:1
scripts/tadr-cli skirmish p1 --los permanent               # menu to in-game, settings read back
scripts/tadr-cli scenario apply p1 one-unit                # put units on the map
scripts/tadr-cli shot p1 -o p1.png                         # what the game shows
scripts/tadr-cli quit p1
```

`create` copies the folder you play from into an instance. It links the large archives rather than
copying them, and puts the pipe build in. Nothing is ever written to your own folder. `launch`
starts the game and returns once the pipe answers.

While a game runs:

```bash
tadr-cli ui p1                      # the screen's buttons, lists and fields, by name
tadr-cli ui p1 click SINGLE         # press one by name
tadr-cli keys p1 s ctrl+a           # keys, one event at a time, each one handled before the next
tadr-cli click p1 320 240           # a click at a game pixel
tadr-cli order p1 move pos 2000 1500 --sel      # an order without the mouse, in world units
tadr-cli roster p1 --json           # every live unit: type, owner, position
tadr-cli eye p1 1200 900            # hold the camera there
tadr-cli peek p1 '*0x511DE8+0x2C74:2'  # read the game's memory
tadr-cli log p1                     # TADR's log
```

The input shield is on by default: the game ignores your real keyboard and mouse, so you can keep
working while it plays, and only `tadr-cli` moves it.

## Scenarios

A scenario is a JSON file naming a map, units (alone or in groups laid out on a grid or a ring),
features, orders and the camera. `tadr-cli scenario apply` puts a running game into it, between two
simulation steps. `tadr-cli scenario play` starts a skirmish from it, the way TADR's own map spawns
units. `tadr-cli scenario validate` and `expand` check a file and list every unit it makes, without a
game.

The examples in `.agents/skills/tadr-drive/scenarios/` include `one-unit` (a commander on a known
spot), `air-war` (200 aircraft over two bases), `200v200` and `mp-host` / `mp-join` (the two halves
of the network fight in the picture above). The format is described in
`.agents/skills/tadr-drive/references/scenarios.md`.

## A network game

```bash
tadr-cli create host && tadr-cli create guest
tadr-cli mp start host guest --map "Two Continents"  # launch both, host creates, guest joins, START
tadr-cli scenario apply host mp-host              # each side applies its own half
tadr-cli scenario apply guest mp-join
tadr-cli mp check host                            # pause, compare every unit, resume
tadr-cli stop host; tadr-cli stop guest
```

`mp start` walks every instance through the menus as a player would: Multiplayer, the TCP/IP
connection, the address 127.0.0.1. The host creates a game named after itself, each joiner picks
that game by name and joins, everyone readies, and the host starts. It returns once every instance
sees every player's units.

`mp check` pauses the game, reads every instance's units, and checks:

- each unit belongs to exactly one player;
- it has the same type on every machine;
- it stands within 256 world units of where its owner has it;
- it is alive everywhere it is alive on its owner.

It exits 0 with `AGREE`, or 1 with `DISAGREE` and the units that differ.

Several network games can run at once: on Linux each one takes a DirectPlay port of its own, and on
Windows they share the system's one DirectPlay server, which lists every game to every joiner.
Details are in `.agents/skills/tadr-drive/references/multiplayer.md`.

On Windows, a network game makes Windows Firewall ask about each new instance once. So before
the first one, `mp start` wants your answer in `local.json`: `"firewall": true` gives each instance
a rule that blocks other machines and stops the question (`tadr-cli firewall`, which needs a prompt
opened with Run as administrator), and `false` leaves Windows to ask. Games on one machine work
either way. Windows' own DirectPlay Helper can ask once more, once for the machine.

## Every verb

| verb | what it does |
|---|---|
| `build` | build the pipe build of `tdraw.dll` (and, on Linux, the pipe relay) |
| `create` / `rm` / `ls` | make, remove and list instances |
| `firewall` | on Windows, a firewall rule per instance, so a network game does not make Windows ask |
| `launch` | start the game and its pipe broker (`--headless` on Linux: a private display) |
| `skirmish` | from the main menu into a skirmish, its settings set and read back |
| `status` | running, pipe up, where the game is (menu, loading, in game) |
| `quit` / `stop` | end the game cleanly, or kill it |
| `ui` | list the screen's gadgets, and click, fill, select or press them by name |
| `keys` / `click` / `wheel` | keyboard and mouse, each event handled before the next |
| `order` | give units an order in world coordinates, without the mouse |
| `eye` | hold the camera at a world position |
| `shield` | block or allow the real keyboard and mouse |
| `roster` | the live units and the camera |
| `units` / `features` / `maps` | the mod's unit and feature catalogues, and its maps |
| `switches` | the engine's switches (`shootall`, `noshake`, cheats) |
| `scenario` | validate, expand, apply or play a scenario file |
| `mp` | start a network game, and check whether its machines agree |
| `shot` | the game's screen, as a PNG |
| `peek` | read the game's memory |
| `log` / `wait` | TADR's log, and waiting for a line in it |
| `crash` | the last crash the game recorded |
| `pipe` | send one raw debug-pipe command |

## Mods

`create` reads which game a folder holds from its files: OTA, BTA, ProTA, TA Zero, Twilight, Total
Mayhem or Escalation, each with the `tdraw.dll` configuration TADR builds for it.
`.agents/skills/tadr-drive/references/mods.md` lists each mod's registry key and quirks.
