# Unit scripts tested in a running game

`abtest.py` starts one game with `tadr-cli` ([tadr-drive](../../../../.agents/skills/tadr-drive/SKILL.md)),
runs every test in it at once at the game's top speed, and prints one line a test. It then saves
that game and loads it in a second, and with `--join` plays a third on two machines. A full run
takes about 50 seconds, 90 with the network game.

```
python3 src/units/test/ingame/abtest.py --game <an OTA game folder>   # the first time: makes the instance unit-ab
python3 src/units/test/ingame/abtest.py                               # builds the DLL, runs everything
python3 src/units/test/ingame/abtest.py --only gun,sleep --no-build   # some tests, the DLL as last built
python3 src/units/test/ingame/abtest.py --join <a second instance>    # the network game too
python3 src/units/test/ingame/abtest.py --list                        # names them
```

It exits with 0 when everything passed, 1 when a test failed, 2 when the run itself broke. The trace,
the scripts it made, the scenario and the report are left in `abtest/` in the instance's folder
(`--out` to change it).

The DLL is built from a copy of this checkout's `src/` that the run keeps beside the instances
(`abtest-src/`), with the debug pipe. Unit scripts are off in every mod's config, and a switch is
turned on in its config file only, so the run sets `LUA_UNIT_SCRIPTS_ENABLE` to 1 in the copy's
`config_<mod>.h` and nowhere else. A file is copied only when it changed, so a second run compiles
what you edited and no more. Nothing the run makes goes into the repository: the unit types are
written into the instance's game folder and replaced at the next run.

Run on Linux under Wine. The Windows build line is written and has not been run.

## What it tests

**Cases: COB against Lua (`cases.py`).** A case is a small unit script written once, as data.
`program.py` turns it into a `.cob` and into Lua text. Two unit types are made from a stock unit's
`.fbi` under new names: one with the `.cob`, one with the same `.cob` and the Lua file. One unit of
each is placed the same way on flat ground, with the same target or attacker if the case has one.
The DLL writes what each script is asked and what it does at every game tick, and the two units'
lines must be the same from their first tick on.

**Checks: the Lua functions themselves (`checks/*.lua`).** Each is a Lua unit script that tests in
the game what has no COB twin: timed moves, threads and tags, errors, the sandbox, a weapon's calls.
It logs `CHECK <name> ok` or `CHECK <name> FAILED: <why>`. `checks/lib.lua` says how to write one.

**Reload steps (`steps.py`).** One unit type whose Lua file is rewritten while the game runs, with
`+units reload` typed in the chat after each change: a file that does not compile at the start
(the unit runs its COB script), the file corrected (the unit passes to Lua), `script:Reload` keeping
`self`, an error in a thread, a reload that does not compile (nothing changes).

**The saved game (`saved`).** At the end the game is saved from its own menu, with every unit of
the tests in it, and ended. The save is loaded in a game started afresh, which must reach play and
run, with every test's unit in it, every Lua file loaded again and none failing.
`checks/saved.lua`'s unit must then pass its checks a second time: a loaded game starts a unit's
script again at `Create`, with an empty `self`, and its threads run. The engine puts a loaded
unit's pieces back as the save had them after `Create` has started, so that file checks pieces
only after a sleep.

**The network game (`network`, with `--join NAME`).** `NAME` is a second instance of the same
game (`tadr-cli create`); a network game needs DirectPlay, as
[tadr-drive's multiplayer page](../../../../.agents/skills/tadr-drive/references/multiplayer.md) says.
The two play one game, this instance its host, both on the DLL with unit scripts switched on. A
network game runs every unit's COB program, so no Lua file may be read on either machine, a Lua
type's unit must leave the same lines as its COB twin, and the two machines must agree on every
unit (`tadr-cli mp check`).

**Ports (`--port FILE.lua`).** A stock unit's script ported to Lua by hand, compared with the unit's
own `.cob` the way a case is. The file's first lines name the unit and what to do to it:

```lua
-- carrier: ARMSTUMP
-- stimulus: attack
-- seconds: 20
```

This is the one test that also runs in a mod (`--game <folder> --mod mayhem` when the instance is
made). The cases, checks, reload steps, saved game and network game are made from OTA's units and laid out by their weapons'
ranges, so they run in OTA only. A port of a game's script is game content: keep it out of the
repository.

## The trace

`tadr-cli pipe NAME script_trace start FILE` and `script_trace stop` (debug-pipe builds only;
`src/DDraw/ScriptTrace.h`). A line is `tick unit what`:

| line | meaning |
|---|---|
| `U name` | the unit's type, before its first line |
| `C name now a0 a1 a2 a3` | the engine starts a script; `-` is one the `.cob` lacks |
| `Q name a0 a1 a2 a3` | the engine asks one for its words |
| `R result [a0..a3]` | what that call gave back |
| `D where value` | a started script's answer; `where` tells one weapon's aim from another's |
| `E piece type`, `X piece flags` | a particle emitter, a piece thrown off |
| `P piece x z y xturn zturn yturn flags` | a piece that changed in this tick |
| `Z` | the unit is gone |

A failure prints the first line that differs, the four before it, and whether the engine itself asked
the two units different things there. If it did, look at the test's set-up before the script.

## What two units can be compared on

The engine is exactly repeatable: two units of one type, placed the same way, give the same lines.
A test must keep it so. What `abtest.py` and `cases.py` do for that, each found by a run that failed:

- **Flat, dry, bare ground**, read from the map's own file, with every unit on the same 32-pixel
  grid. A unit's way over the ground depends on where in the map's squares it starts.
- **Still targets, facing the same way.** A solar collector that opens is aimed at differently.
- **Full stores.** A weapon that costs energy does not fire when another unit's shot took it.
- **No planner on the enemy's seat.**
- **Fire held.** A unit shoots the target it is ordered to and nothing after. A case that needs fire
  at will (the three-weapon building: its second and third weapons shoot no other way) gives its
  range as `reach`, which keeps the other tests out of it, and ends before its target is gone.
- **No damaged unit fires, and no script draws a random number.** The engine spreads a damaged
  unit's shots at random, and the random numbers are one stream for the whole game.

## Differences on record

A case with `differs=` shows something Lua does not do as COB does, on purpose. It passes while the
difference is there and fails when it is gone.

- `call-order`: a function called from Lua runs inside its caller, at once. COB runs a called script
  as a script of its own, and its caller goes on at the tick after it ends. `program.py` writes
  `TA.Sleep(0)` after a call so the other cases compare tick for tick; a port by hand does the same
  where the tick matters.
- `signal-self`: `self:Signal` never ends the thread that calls it. COB's `signal` ends its own
  script when its mask matches.

## Adding a test

- **A case:** an `add(...)` in `cases.py`. Statements and values are listed at the top of
  `program.py`, which refuses what phase 1's Lua has no word for.
- **A check:** a file in `checks/`. Expected errors are declared with `-- expect: <pattern>`; any
  other line the unit logs fails the file.
- **A step:** an entry in `steps.py`'s `STEPS`: the new Lua text, the lines the log must and must not
  hold after the reload.

The suite was tried against wrong scripts once: with every sleep one tick longer, or the first turn
one angle unit further in a script that has no sleep, 42 of the 51 cases fail. In the other nine the
changed line never runs or never shows (a turn at speed 0, a script the engine never starts).
