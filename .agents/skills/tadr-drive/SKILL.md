---
name: tadr-drive
description: Launch and drive a TADR game (Total Annihilation with this repository's tdraw.dll) from the command line with `tadr-cli`, on Windows natively or on Linux under Wine -- isolated instances copied from the folder you play from, for OTA and the mods TADR builds for (BTA, ProTA, TA Zero, Twilight, Total Mayhem, Escalation), scripted keyboard and mouse the engine acknowledges, the gadget tree, unit catalogues, the live roster, memory reads, the camera, screenshots and scenarios, all through TADR's debug pipe. Use when asked to run, start, test or drive TADR or a TADR-based mod, to reproduce a TADR bug, or to check a TADR change in a running game.
---

# Driving a TADR game from the command line (`tadr-cli`)

An **instance** is a game folder of its own: a copy of the folder you play TADR (or a mod) from,
its archives and media linked rather than copied, with this checkout's `tdraw.dll` built with
`TADR_DEBUG_PIPE` put in. Every command reaches the game through TADR's debug pipe, one line a
command and one line a reply, through a broker that `launch` starts beside the game.

The tool is `scripts/tadr-cli.py` (stdlib Python 3.10+, no packages): `scripts/tadr-cli` in a POSIX shell,
`scripts\tadr-cli.cmd` in cmd or PowerShell, or `python scripts/tadr-cli.py`. Paths below are relative to
this skill's folder; `tadr-cli --help` and `tadr-cli <verb> --help` list every option.

This file states the **present** behaviour of the tool and the DLL. **Read a reference file when you
need it, not before:**

| file | read it when |
|---|---|
| `references/pipe.md` | you send a raw pipe command, need to know which thread a command runs on, or a reply says `ERR` |
| `references/building.md` | you change TADR's code, or `create` says the pipe DLL is missing |
| `references/mods.md` | the game is not OTA: the mod table, its registry key, its quirks |
| `references/scenarios.md` | you write or apply a scenario, or give orders with `order` |
| `references/multiplayer.md` | you start a network game (`tadr-cli mp`) or check its peers agree |
| `references/local-config.md` | you set where this machine keeps DirectPlay or the game folders (`local.json`) |

## This machine's settings: `local.json`

A fresh checkout has no `local.json`; **you create it**, beside this file, when a setting is
needed: when `create` has no `--game`, when `mp start` needs DirectPlay or (on Windows) the
user's firewall answer, or when the user tells you where those live. It is a JSON object (`references/local-config.md` has the keys and an
example); add to it rather than overwrite what is there. It is gitignored and names folders on one
machine: never commit it and never copy its paths into a tracked file. A path you cannot find,
ask the user for rather than guess.

## Rules of engagement

1. **One instance per task, named after it.** Never drive an instance you did not create: another
   agent may own it.
2. **All input goes through `tadr-cli`.** Never move the user's pointer, never activate a window, never
   send keys with a desktop tool. With the shield on (the default) the game ignores the real
   keyboard and mouse, so the user can keep working.
3. **Every unattended command runs under a timeout** where your shell has one. A pipe command
   waits for the game, and each one gives up by itself after 660 s at the latest.
4. **Clean up:** `tadr-cli quit <name>` (the game exits through TADR's own shutdown, so every module
   writes its last log lines), or `tadr-cli stop <name>` to kill it. `tadr-cli rm <name>` when the instance
   has no further use.
5. **Rebuilt the DLL? Relaunch.** `launch` copies the instance's DLL into its folder each time
   (`references/building.md`).

## Making and starting an instance

```bash
tadr-cli build --config prota                              # once per change to TADR's code
tadr-cli create p1 --game "<the folder you play ProTA from>"  # the mod is read from its files
tadr-cli launch p1 --map "Two Continents" --player 0:1:0:0 --player 1:2:1:1
tadr-cli skirmish p1 --mapping mapped --los permanent      # menu -> in game, read back
```

- **`create`** copies the game folder into the instance (`TADR_DRIVE_HOME`, by default
  `%LOCALAPPDATA%\tadr-drive` on Windows and `~/.local/share/tadr-drive` on Linux), puts in the
  checkout's pipe DLL under the name the mod's exe imports, the recorder, and for OTA and BTA the
  checkout's `totala.ini`, under the name that folder's exe reads (`ta.ini` in some releases). The
  checkout is the one holding this skill unless `--tadr` names another; `--dll` and `--recorder` name
  other builds. Nothing is ever written to the folder you play from. Without `--game` the folder is
  `local.json`'s for the mod (`references/local-config.md`).
- **`launch`** writes the registry values asked for and starts the game and its broker; it
  returns once the pipe answers. `--map`, `--player N:ctl[:side[:color[:metal[:energy[:ally]]]]]`
  (controller 0 off, 1 human, 2 AI) and `--speed` are the skirmish's registry values; `--res WxH`
  and `--unit-limit N` are kept by the instance; `--intro` plays the movie; `--arg=-SWITCH` passes a
  TotalA.exe switch. The shield is on unless `--no-shield`.
- **`skirmish`** walks Single Player → Skirmish → Start with acknowledged input, sets the SKIRMISH
  toggles you name (`--location --commander --mapping --los --difficulty`), and once in game reads
  the engine's own values back: a toggle that did not land fails by name.

### On Windows

- The game runs natively from the instance's folder, on the desktop. A folder with cnc-ddraw
  (ProTA, Total Mayhem and Twilight ship it) runs in a window of the game's size; TADR alone
  takes the whole screen. The window's title starts with the instance's name:
  `<name> - Total Annihilation`. A copy of cnc-ddraw puts a folder without one in a window
  (`references/mods.md`).
- **Each instance has a registry of its own**: `hkcu.dat` in the instance's folder, filled at its
  first launch from your own key of the mod's company (read only) and made the game's
  `HKEY_CURRENT_USER` by the pipe build of TADR. What a launch writes (map, seats, speed, a `--res`)
  stays in the instance; your registry is never written. So an instance starts with your saved
  skirmish seats until a launch writes them (`scenario play` writes all ten). A game you start yourself, with or
  without the pipe build, uses your registry as always.
- **Instances run beside each other and beside your own game.** The pipe build suffixes every
  kernel object name the game's folder uses with `-tadr-<instance>`: TA's single-instance
  semaphore (`OpenSemaphoreA` at `0x49E885` on `"Total Annihilation"`), TADR's shared memory blocks
  (`TADemo-MKChat`, `TAOverlayShare`, …) and the recorder's. `launch` refuses only an instance that
  already runs.
- `--headless` is Linux's.

### On Linux

- Each instance has a Wine prefix of its own, cloned from one template made at the first
  `create` (`wineboot -i` on a private display). The game runs in a Wine virtual desktop window
  named `<name> - Wine desktop`, and the game's window in it `<name> - Total Annihilation`, on your
  display or, with `--headless`, on a private Xvfb at least as big as the instance's `--res`.
  Instances never share a kernel object name: each prefix has a wineserver of its own.
- Sound goes to a null device unless `launch --sound`.
- Needs: `wine` and `Xvfb`.

## The loop

```bash
tadr-cli ui p1                      # the screen's gadgets, by name
tadr-cli ui p1 click SINGLE         # act on one by name
tadr-cli keys p1 s ctrl+a "down:shift" pclick:400,300 "up:shift"
tadr-cli click p1 320 240           # the game's own pixels
tadr-cli roster p1 --json           # live units, their world and screen points
tadr-cli eye p1 1200 900            # pin the camera; --release frees it
tadr-cli shot p1 -o p1.png          # the game's screen
tadr-cli quit p1
```

## Input: acknowledged, one event at a time

`keys`, `click`, `wheel` and every `ui` action send the pipe's `input` command, which returns
**once the engine has consumed every event**: the DLL posts one event onto empty rings, waits until
its message has been handled, two presents have followed (a whole frame ran with it) and both of
the engine's input rings read empty, then posts the next. So a key's handler has run and a click's
order exists when the verb returns, and a modifier is down for exactly the events sent between its
down and its up. A batch that does not advance for 60 s ends `ERR ABANDONED: event i/n <token> …`
and lets up every key it held.

- **Tokens:** names (`space return esc tab plus minus period comma up down left right backspace
  delete home end pause f1`…`f12`, letters, digits), combos (`ctrl+d`, `shift+2`, `ctrl+shift+a`),
  `char:c`, `down:<tok>`/`up:<tok>` to hold a key or `lbutton`/`rbutton`/`mbutton`, `mouse:x,y`,
  `pmove:x,y`, `click:x,y`, `rclick:x,y`, `pclick:x,y`, `prclick:x,y`, `click`, `rclick`, `wheel:n`,
  `wheel:x,y,n`. A plain token's point is the game's own, the one `ui`, `roster` and `peek` give.
  The device tokens (`dclick:`, `dmove:`, `ddown:`, `dup:`, …) take a pixel of the display, the one
  a screenshot shows. The two are the same except in a game with the Minimalistic Left Sidebar, where TA
  draws on a larger frame than the display: there, a plain point that is hidden or covered ends
  `ERR not on the screen`.
- **A click parks the pointer at the screen's centre** afterwards, and the pointer starts there
  (a pointer left on an edge scrolls the map for ever); `down:`/`up:` at a point do not park, which is how a drag is made:
  `ddown:x,y dmove:x2,y2 dup:x2,y2`.
- **Polled input works** — a held Shift, the pointer's place, focus: the DLL hooks
  `GetAsyncKeyState`, `GetKeyState`, `GetCursorPos` and `GetFocus`, and TA's own pointer poll
  (`0x4C2610`), which cnc-ddraw would otherwise answer with the real pointer. With the shield on
  they answer from the injected state alone, except the scroll poll's second read (`0x41CEE7`),
  which still goes through the import: under cnc-ddraw it gets the real pointer. With the shield
  off, injected keys add to the real ones.
- **TADR's own `post_key` and `click` pipe commands are not this input**: they post untagged
  messages, which the shield drops like a hand's.

## Driving the UI

`tadr-cli ui` reads TADR's live gadget tree (`ui p1`, `ui p1 --json`, `ui p1 show Start`,
`ui p1 click NAME`, `ui p1 set Mapping 1`, `ui p1 type NAME TEXT`). The shell screens are 640x480;
in game the screen is the game's resolution. `tadr-cli maps p1` reads the map list off SELMAP, walking
there from the main menu and back.

**Leaving a game for the main menu:** `keys p1 tab` (ARMOPT.GUI), `ui p1 click EXIT`,
`ui p1 click MAINMENU`, `keys p1 y`. Esc in game does nothing.

## What exists in this game

`tadr-cli units p1` and `tadr-cli features p1` list the unit and feature types this install has, read from
the engine's own tables; in game, `units` also names each player's commander.

## Scenarios

- **`tadr-cli scenario play p1 <scenario>`** plays a scenario from the start the way TADR itself would:
  its units become the `[units]` section of a copy of its map ("TADR Scenario"), spawned by TADR's
  map-spawn feature at the level start, and each seat's units are checked against the file. What
  the map spawn cannot carry (orders, features, health, …) is listed, not dropped silently.
- **`tadr-cli scenario apply p1 <scenario>`** and **`tadr-cli order p1 …`** apply a situation to the game
  already running, on TA's thread at the in-play frame callback. An order's `after` is refused
  (`after refused: TADR cannot tell a watched unit from one born in its slot`): TADR keeps no birth
  stamp per unit slot, so a delayed order could reach a unit created where its subject died.

The format and the example files: `references/scenarios.md`, `scenarios/`.

## Network games

```bash
tadr-cli mp start h1 j1 --map "Two Continents"  # both launched, through the lobby, into one game
tadr-cli scenario apply h1 mp-host; tadr-cli scenario apply j1 mp-join
tadr-cli mp check h1                           # pause, compare every unit by slot, resume
```

- **A network game needs DirectPlay that can host.** Wine's own cannot, so on Linux you supply
  Microsoft's DirectPlay files and name their folder in `local.json` (`"directplay"`): they are
  Microsoft's redistributables, not in this repository, and finding them is yours. On Windows,
  turn on the DirectPlay optional feature. `mp start` refuses, saying which, until it has them.
- **On Windows, two games on one desktop each need a window:** put cnc-ddraw in both instances first
  when their folder ships none (`references/multiplayer.md`).
- **Windows Firewall is no reason to skip a network test:** a rule per instance keeps it from
  asking, and `rm` removes the rule with the instance. Ask the user once, before the first network
  game, whether they want those rules, and save the answer in `local.json` as `"firewall": true` or
  `false`; `mp start` refuses until it is there. A network game listens for connections, so without
  a rule Windows Firewall asks about each new instance's `TotalA.exe` once ("Windows Security
  Alert"), in a box that stays on the user's screen until they answer it.
  - **true:** `mp start` adds the rule to each peer that has none (`tadr-cli NAME` and a digest
    of its path: connections from other machines blocked, the peers still connect over 127.0.0.1). That needs
    administrator rights: from a prompt without them `mp start` warns, names the peers and plays on,
    and Windows asks about those; give the user the `netsh` commands it prints, to run from a prompt
    opened with Run as administrator (cmd or PowerShell). `rm` removes an instance's rule when it can, and
    otherwise says how to.
  - **false:** tell the user that Windows will show that box once for every new instance's first
    network game unless they add a rule; either answer works, and `mp start` does not wait for it.
- **`mp start`** returns once every peer sees every player's units: a unit created before that
  can take a remote commander's slot. Each game is named after its host's instance and joined by
  that name, so games run side by side: on Linux each on a DirectPlay port it leases, on Windows
  all on the system's one name server.
- **`mp check`** exits 0 on `AGREE`, 1 on `DISAGREE` with each problem by slot.
- **In a network game, `scenario apply` and `order` act only on what this machine runs**: the seats
  that are its local human or AI, and their units. The engine sends unit creates, hits, deaths and
  shots only from such a seat, so anything done to another machine's seat would exist on this
  machine alone. Each peer applies its own half, `owner` 0 being itself. Refused by name, and the
  rest applied under `on_error: skip`:
  - a unit for another machine's seat, every feature, and an order to another machine's unit;
  - another seat's `metal`/`energy`, `cloaked` and share levels;
  - the keys the peers would never see: a unit's `facing`, `health`, `nanoframe`, `fire`, `stock`
    and `kills`, `at=`/`slot=`, delayed and `buildweapon` orders, `clear_features`, `objective`,
    a seat's `ai` and `storage`.
- **`clear_existing` removes only this machine's units in a network game**: those whose deaths it
  announces. The others are kept and counted as `kept_remote`. To empty the whole game, apply a
  scenario on every peer. A skirmish clears every unit.
- **`switches` and `write_bytes` change this machine only.** `doubleshot`, `halfshot` and
  `shootall` act on its own units' shots and keep the peers in step; `drop` stops it timing out a
  silent peer (`references/scenarios.md`, *Engine switches*).

All of it, and what the check has shown at 30 and at 1500 units a side: `references/multiplayer.md`.

## Observing

- **`tadr-cli roster p1`** walks the live units when asked: id, type, owner, `engine_index`, world
  point, height and the `screen=` point the engine draws it at; re-read it after moving the camera.
- **`tadr-cli shot p1 -o p1.png`** is TADR's own screenshot: Ctrl+F9, on which TADR writes the
  engine's back buffer with TA's palette as a PCX into `screenshots\` under the engine's root
  folder (the game's folder and the player's folder in it), and `shot` takes it out as a PNG of the
  game's size. It is the engine's picture whatever presents it: any renderer, a covered, minimised
  or fullscreen window, a private display. It needs TADR's features on (`DataShare->ehaOff` 0).
- **`tadr-cli peek p1 '*0x511DE8+0x1431F' …`** reads memory (`[*]addr[+off…][:1|2|4|sN|xN]`).
- **`tadr-cli switches p1 clock=on radar=on`** sets SoftwareDebugMode's named bits and reports before
  and after.
- **`tadr-cli wait p1 REGEX`** blocks until a new line of `tdrawlog.txt` matches; **`tadr-cli log p1`**
  (`--grep`, `--tail`) reads it. **`tadr-cli crash p1`** reads TA's crash report in
  `ErrorLog.txt`.
- **`tadr-cli status p1`** — running, pipe up, `progress` (3 is in game). **`tadr-cli ls`** lists instances.

## Things that will bite you

- **`drive_to_game` and `mash_s` (TADR's own pipe commands) are not the way into a game.**
  `drive_to_game` presses keys through the engine from a thread of its own, and `mash_s` holds TA's
  thread for 2 s; both bypass the shield. `tadr-cli skirmish` is the way in.
- **Engine reads wait out a level load** (`references/pipe.md`, *The loader*): `ui`, `units` and
  `features` asked during a load answer after it, or time out.
- **`wait` sees only lines written after it starts.** `tadr-cli log --grep` reads the past.
- **A crash ends every command by name**: TA's handler writes its report into `ErrorLog.txt` and
  then holds the process in its message box, so the pipe stays open; `launch` removes the last run's
  report, and a command refuses to wait on a game that has one or whose process is gone. A fault
  TA's handler never sees (one on a thread outside its own) ends the process instead: the game
  runs with no Windows Error Reporting or winedbg box to hold it, so the command says it exited.
- **Not everything in `ErrorLog.txt` is a crash.** TADR's CrashTrace writes first-chance reports
  there (`===== CRASHTRACE: … (first-chance report …)`) of faults the game may survive: on Windows
  without cnc-ddraw, several from `apphelp.dll` at the first skirmish start of each launch (CrashTrace reports each
  faulting address once a run), and the game plays on.
  `crash` counts them; only TA's own report (`Exception handler called in …`) is a crash.
- **Under Wine, TADR's recorder dies when a volume query of its own folder fails**
  (`ExceptionCode = 0EEDFADE` at `0070D1A2` in the recorder DLL, an empty `log\` folder). That is
  why the game runs from drive T:, and why `launch` ends the prefix's wineserver before its first
  Wine call: Wine's mount manager makes its drives when the server starts. A Wine program of your
  own still running in the instance's prefix is ended by the next `launch`.
- **The pipe takes one client for the game's life, the broker.** A raw client of your own on
  `\\.\pipe\tadr-<name>` gets nothing while it runs.
- **`units` outside a game** lists the types only: the commanders need the unit array, read only at
  the in-play frame callback.
- **The game speed is the registry's `gamespeed`** (`launch --speed`); `keys p1 plus`/`minus`
  change it in game and it stays.

## When the tool itself is wrong

`tadr-cli` and the debug pipe can have bugs too. When a command fails in a way the game does not
explain:

1. **Suspect the tool as well.** Repeat the command with an unmodified pipe build
   (`launch --dll PATH`) before blaming the game, the machine or your own change. If it fails there
   too, your change is not the cause.
2. **Find the cause before changing anything.** Reproduce the failure and observe what the tool
   sees at that moment. A longer wait or a retry that hides the failure is not a fix.
3. **Fix the tool, do not work around it.** Keep the fix apart from the work in progress, so that it
   can be a patch of its own.
4. **Ask the user first when the fix changes `tdraw.dll` outside `TADR_DEBUG_PIPE` code**: players run
   that code.
5. **Verify it.** Repeat the case that failed, several times if it failed only sometimes, with the
   fix alone. Correct what this skill says about the behaviour and run `scripts/check.py`.
6. **Tell the user** what was broken, what changed and what was not tested (the other platform, for
   one). Commit or push only when they ask.

## Maintaining this skill

This file is a **reference to the present**, not a journal: state the present in the present
tense, replace text rather than append to it, and keep every verb, command and path named here
real — `scripts/check.py` checks them against the tool and the checkout. Cite functions and log
lines, not line numbers. The main file stays under 500 lines; detail goes into `references/`
behind a one-line pointer that says *when* to read it.
