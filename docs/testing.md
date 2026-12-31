# Testing TADR

Every test, what it is for and how to run it. One script lists and runs them all:

```
python3 src/DDraw/test/tests.py list             every test
python3 src/DDraw/test/tests.py changed          the ones for what your branch changes
python3 src/DDraw/test/tests.py run offline      all that need no game: about a minute
python3 src/DDraw/test/tests.py run vote net-play --game "<the folder you play from>"
```

(`py` instead of `python3` on Windows.)

**None of these run in CI.** CI builds the seven configurations and nothing more: most of what TADR does can
only be seen in the game, which CI does not have. So they are run by hand. Before you commit a change to
`src/DDraw`, run what `tests.py changed` names, and say in the pull request what you ran, what failed and what you
could not run.

## The tests

The table is written from the list in `tests.py`. Paths are under `src/DDraw`. *Needs* is what has to be there:

- **g++**: a C++ compiler, g++ or MSVC. No game.
- **MSVC**: the 32-bit Windows compiler; on Linux [msvc-wine](https://github.com/mstorsjo/msvc-wine), as for
  building TADR there. No game.
- **Windows**: MSVC on Windows itself.
- **TotalA.exe**: a stock one, read and never started: `--exe FILE`, or `--game`'s.
- **games**: copies of the game that the test starts and stops itself, through `tadr-cli`.

<!-- tests.py map: begin -->
| Test | Run it when you change | Needs | About | What it checks |
|---|---|---|---|---|
| `net-frame` | `NetFrame.h` | g++ | 5 s | Unpacking a network frame: what the engine unpacks, and never out of its buffers |
| `net-transport` | `NetTransportGuard.*`, `NetFrame.h`, `StockCode.h`, `FunctionPatch.*` | MSVC, TotalA.exe | 15 s | The transport checks against the exe's own receive code |
| `player-info` | `PlayerInfo*.*` | g++ | 5 s | Names, colours, sides, limits and unit lists other players send |
| `player-info-exe` | `PlayerInfo*.*`, `StockCode.h` | MSVC, TotalA.exe | 15 s | The unit types of a battle room, against the exe's own receive code |
| `unit-message` | `UnitMessage*.*` | g++ | 5 s | Which messages about units are refused, and that no honest one is |
| `unit-state` | `UnitState*.*` | g++ | 15 s | The unit state stream (0x2C) |
| `peer-message` | `PeerMessageChecks.h`, `whiteboard.*` | g++ | 5 s | tdraw's own messages: whiteboard, votes, .take, file checks |
| `net-play` | `StockCode.h`, `Net*.cpp`, `Net*.h`, `PlayerInfo*.*`, `UnitMessage*.*`, `UnitState*.*`, `PeerMessageChecks.h`, `TakeClaim.*`, `VoteReject.*`, `ChallengeResponse.*` | 2 and 3 games | 7 min | Real network games: a fight, transports, .take, a watcher and a vote; the peers agree and nothing honest is dropped. By name also a TA Forever recording |
| `net-fuzz` | `StockCode.h`, `Net*.cpp`, `Net*.h`, `PlayerInfo*.*`, `UnitMessage*.*`, `UnitState*.*`, `PeerMessageChecks.h`, `CobVm.*`, `CobInterpreter.cpp`, `WeaponFiredExt.*` | 2 games | 90 s | A running game is given altered messages: no crash, no freeze, no damaged heap |
| `extra-weapons` | `ExtraWeapons.*`, `WeaponFiredExt.*`, `TargetCandidates.*`, `TerrainFireGate.*`, `VeterancyHack.*`, `CobInterpreter.*` | 1 game | 4 min | Units of up to sixteen weapons: aiming, targets, script threads, saved games. With `-- --join INSTANCE` six network games too |
| `vote` | `VoteReject.*` | 1 game | 60 s | Who counts in a vote to reject a player, and when it carries |
| `vote-self` | `VoteReject.*` | a game by hand |  | A timeout vote never rejects the local player (Windows, a two-player game you started) |
| `lua-units` | `src/lua/*`, `src/units/host.*`, `src/3rdparty/luajit/*` | MSVC | 20 s | Lua unit scripts without the game: every function and every deliberate fault of a script |
| `lua-units-game` | `src/lua/*`, `src/units/host.*`, `LuaUnits.*`, `LuaDrones.*`, `LuaExtensions.*`, `LuaFacts.*`, `LuaCommands.*`, `CobInterpreter.*`, `ExtraWeapons.*`, `UnitMessageGuard.cpp` | 1 game | 5 min | Lua unit scripts in the game: beside the same COB scripts, turrets, drones, forms, reloads, saved games. With `-- --join INSTANCE` network games too |
| `lua-widgets` | `src/lua/*`, `src/widgets/*.c`, `src/widgets/*.h`, `src/3rdparty/luajit/*` | MSVC | 20 s | HUD widgets in Lua without the game: every function, every deliberate fault of a widget, and the reference against the code |
| `lua-widgets-game` | `src/widgets/draw.*`, `FloatingHud.*`, `HudWidgets.*`, `HudSettings.*`, `HardwareFrameBridge.*`, `iddrawsurface.*` | 1 game | 4 min | The HUD over the hardware renderer, in the game: widgets lie over the units, and with the Minimalistic Left Sidebar the units are where the map is, and there is one pointer. ProTA or, with `-- --mod tazero` or `escalation`, another |
| `cobvm` | `CobVm.*`, `CobInterpreter.cpp` | MSVC | 15 s | The unit script interpreter, with a faulting page after every block |
| `tnt-file` | `TntFile.h`, `LeBytes.h` | g++ | 5 s | What the map file check passes, the engine can load |
| `tdf-parse` | `TdfParse.h`, `OtaFile.h` | g++ | 10 s | The parser of text files (.ota, .fbi, .tdf, .gui): fixed cases and random text, no stray access |
| `tdf-parse-exe` | `TdfParse.h`, `OtaFile.h` | MSVC, TotalA.exe | 15 s | The same texts through the exe's own parser: the same trees, or both refuse |
| `word-wrap` | `WordWrap.h` | g++ | 5 s | The word wrap of briefings and message boxes, against the engine's own steps |
| `hpi-file` | `HpiFile.h`, `ArchiveGuard.*`, `LeBytes.h`, `EngineFiles.h` | g++ | 10 s | Archives (.hpi, .ufo, .ccx, .gp3): what is left of a damaged one, the engine can follow and unpack |
| `gaf-file` | `GafFile.h`, `SpriteGuard.*`, `ByteClaims.h`, `LeBytes.h` | g++ | 10 s | Pictures (.gaf): what the check passes, the engine can load and draw |
| `model-file` | `ModelFile.h`, `ModelGuard.*`, `ByteClaims.h`, `LeBytes.h` | g++ | 10 s | Models (.3do): what is left of a damaged one, the engine can load and draw |
| `pcx-file` | `PcxFile.h`, `PictureGuard.*`, `pcxread.*`, `PCX.CPP`, `PCX.H`, `LeBytes.h` | g++ | 5 s | Pictures (.pcx): read no further than the file, and a whole one as the engine reads it |
| `wav-file` | `WavFile.h`, `SoundGuard.*` | g++ | 5 s | Sounds (.wav): the search for a sound's chunks always ends, and finds what the engine finds |
| `fnt-file` | `FntFile.h`, `FontGuard.*`, `LeBytes.h` | g++ | 5 s | Fonts (.fnt): every letter of a mended one can be drawn, and a whole one draws as it did |
| `list-file` | `ListFile.h`, `ListGuard.*` | g++ | 5 s | Lists of unit limits (.lst): read no further than the file, and a whole one gives its limits |
| `palette-file` | `PaletteFile.h`, `PaletteGuard.*` | g++ | 5 s | Palettes and colour tables: never more copied than the file has |
| `megamap-features` | `MegamapFeatureFilter.h`, `UnitMinimap.cpp`, `MappedMAP.cpp`, `mappedmap.h`, `fullscreenminimap.cpp` | g++ | 5 s | Which map features are baked onto the megamap, excluding battle smudges |
| `drawn-move` | `DrawnMove*.*`, `Widgets/VirtualKeyField.cpp`, `dialog.cpp`, `MegamapControl.cpp`, `tahook.cpp`, `config*.h` | g++ | 50 s | Drawn move formations: the geometry and the input, against a fake engine |
| `path-shape` | `PathSearch.*`, `PathWeight.h`, `PathCrowd.h`, `config*.h` | g++ | 10 s | The paths a group is given, on 43 kinds of ground and goal: at the weights the rule picks they weave and wander no more than at the engine's, and none made straight is longer or worse. With crowd costs a group of 200 spreads out, two that change places keep apart, and every booking is given back |
| `path-weave` | `PathSearch.*`, `PathWeight.h`, `PathCrowd.h`, `Pathfinder.*`, `config*.h` | 1 game | 45 min | Groups of 8 to 100, and armies of 1100, sent over many kinds of ground, made as maps: they weave no more than with the engine's scheduler, as many arrive, and no path stays booked once the units stand |
| `build-rectangle` | `BuildRectangle*.*` | g++ | 5 s | The order buildings of a dragged rectangle are laid in |
| `chat-font` | `ChatFont.*`, `ddraw.rc`, `resource.h` | Windows |  | The chat font: every size, drawn as GDI draws it |
| `prequeue` | `FactoryPrequeue.*` | g++ | 5 s | Selecting an unfinished factory: eligibility, the gates, rollback |
| `prequeue-selection` | `FactoryPrequeue.*`, `ExternQuickKey.*`, `HardCodeFunctions.cpp`, `MegamapControl.cpp` | g++ | 5 s | Which selections take a factory |
| `prequeue-native` | `FactoryPrequeue.*`, `hook/*` | Windows |  | Selection and card code: the exe's bytes through the real hooks |
| `mex` | `MexUpgrade*.*`, `TABugFix.cpp`, `tahook.cpp`, `ConstructionKickout.cpp`, `Megamap*.cpp` | g++ | 15 s | Extractor upgrades: placement, footprint, clearance, cancelling |
| `mex-config` | `config*.h` | g++ | 5 s | Which mods have extractor upgrades, and what the switch requires |
| `mex-menu` | `MexUpgrade*.*` | g++ | 5 s | Finding the build menus |
| `mex-queue` | `MexUpgrade*.*` | g++ | 5 s | Clearing the old extractor, with the engine's queue rules |
| `mex-row` | `MexUpgrade*.*`, `TABugFix.cpp`, `tahook.cpp` | g++ | 5 s | Rows of extractors: which slot asks for what |
| `mex-abi` | `TABugFix.cpp` | Windows |  | The prepared click inside a native caller |
| `factory-exit-depth` | `FactoryExitDepth*.*` | MSVC | 5 s | Pass-A factory-exit depth grouping, shadows, submarine compositing, and restore |
<!-- tests.py map: end -->

A result is `passed`, `FAILED` or `not run`. A test that is not run says why, and says nothing about your change.

## Tests in a running game

They drive the game with [`tadr-cli`](tadr-drive.md), the tool to use for any check of your own as well: it makes
**instances**, game folders of their own, so the game you play is never touched. The
[tadr-drive skill](../.agents/skills/tadr-drive/SKILL.md) is its manual.

The first run makes this checkout's instances from the folder you play from (`--game`, or `games` in tadr-cli's
`local.json`); later runs need no `--game`. Each checkout has its own, so a test never runs another checkout's
build. `tadr-cli ls` lists them and `tadr-cli rm NAME` removes one. `TADR_CLI` or `--cli` names another copy of the
tool.

The network tests need a DirectPlay that can host, which Wine's own cannot:
[multiplayer.md](../.agents/skills/tadr-drive/references/multiplayer.md) says what to get and where to name it.

These tests run one after another, on purpose. Do not run them beside a build or beside each other: a game short of
processor time drops out of a network game, and that looks like a bug.

### Building for the game tests

They test the DLL you built last, not your sources, and tell you when a source is newer.

| Test | Linux | Windows |
|---|---|---|
| `vote`, `net-play`, `path-weave` | `tadr-cli build --config ota` | the same |
| `extra-weapons` | builds its own, with the feature on | the same, not tried |
| `lua-units-game` | builds its own, with the feature on | the same, not tried |
| `lua-widgets-game` | builds its own, with the feature on | the same, not tried; `-- --dll FILE` runs one built elsewhere |
| `net-fuzz` | `.agents/skills/tadr-drive/scripts/build-linux.sh . ota -DTADR_DEBUG_PIPE -DTADR_NET_FUZZ` | the `msbuild` line in [building.md](../.agents/skills/tadr-drive/references/building.md), with `%3BTADR_NET_FUZZ` added to `TDRAW_CONFIG` and `-tadr_net_fuzz` to both folders |

## Testing a change to the network code

Three layers, cheapest first:

1. The **offline tests** (`net-frame`, `net-transport`, `player-info`, `player-info-exe`, `unit-message`, `unit-state`,
   `peer-message`) give each check good and damaged messages. Most of them compare it with the engine's own
   handling, written a second time from the disassembly. `net-transport` and `player-info-exe` run the exe's own code.
2. **`net-play`** plays ordinary games. The peers must agree on every unit, and no check may act: one that drops an
   honest message fails here. `--only fight,transport` picks from its games.
3. **`net-fuzz`** alters the messages a running game receives. By default it alters the messages about units;
   `--codes` picks others and `--lobby` alters those of the battle room. A failure prints its seed, and
   `--seed N` runs it again. **`--guards 0`** is the control: the same seed without the checks, which should fail.
   Try several seeds; one that passes proves little. `--codes 533` alters the message of a shot of weapon 4 or
   later. Only a build with `EXTRA_WEAPONS_ENABLE 1` in `config_ota.h` reads it: make that change in a copy of the
   checkout. No unit of this game has a fourth weapon, so each must be refused; `extra-weapons` sends good ones too.

```
python3 src/DDraw/test/tests.py run net-play -- --only take
python3 src/DDraw/test/tests.py run net-fuzz -- --codes 0A,0D,2C --seed 7
python3 src/DDraw/test/tests.py run net-play -- --only replay --mod prota --tad game.tad --replayer DIR --game DIR
```

What they do not cover: the recorder (`src/Recorder`), fuzzing any mod but OTA, a computer player on another
machine in a live vote, and capturing a unit in a network game.

## The other suites

- **Lua unit scripts** (`lua-units`, `lua-units-game`), in `src/units/test`: [the in-game half's
  README](../src/units/test/ingame/README.md) says what each check is for and how to add one. Two options it has:
  `-- --join INSTANCE` for the games of two machines, and `-- --three` for a build with three weapons a unit.
- **HUD widgets in Lua** (`lua-widgets`): [its README](../src/widgets/test/README.md) says what its folders of widgets
  check: `src/widgets/test/widgets`, `src/widgets/test/panel` (pictures in `src/widgets/test/panel/images`),
  `src/widgets/test/scale` and `src/widgets/test/art`. **In the game** (`lua-widgets-game`), in
  `src/widgets/test/ingame`: it reads the screen itself, so `--game` has to be ProTA's folder, or TA Zero's with
  `-- --mod tazero`, or Escalation's with `-- --mod escalation`; the other mods have no hardware renderer. `renderer_test.py --help` says what each check is.
- **More than three weapons a unit** (`extra-weapons`): [its README](../src/DDraw/test/extra_weapons/README.md) says what
  each of its twelve games checks and how to play its scenarios by hand.
- **Drawn move formations**: [DRAWN_MOVE_TESTING.md](../src/DDraw/test/DRAWN_MOVE_TESTING.md), with a checklist to
  play through.
- **The chat font**: [CHAT_FONT_TESTING.md](../src/DDraw/test/CHAT_FONT_TESTING.md).
- **The script interpreter**: `run_cobvm_tests.py --help` for fuzzing it (Windows).
- **A DLL you built**: `verify_drawn_move_build.py` and `verify_mex_upgrade.py` check that it has, or has not, a
  feature compiled in.
- **`vote-self`**: `vote_self_test.py --help`. It needs a two-player game you started yourself, on Windows.
- **The tools**: `.agents/skills/tadr-drive/scripts/check.py` checks the tadr-drive skill against the tool, and
  `docs/engine-map/engine_map.py check` the engine map against the source.

## Adding a test

1. Prefer the cheapest kind that can fail for the bug: code that can be compiled without the engine is tested
   offline, and only what depends on the game needs one.
2. Put it in `src/DDraw/test`, as a script or a C++ file that is a program of its own.
3. Exit with **0** for passed, **1** for failed and **2** for could not run. Print the reason as the last line.
4. A test that needs a game uses `game_instances.py`, plays headless and stops every game it started.
5. Never commit game files, recordings or anything made from them. Ask for a path.
6. See it fail once: run it on the code without your change.
7. Add it to the list in `tests.py`, then run `tests.py map` to write the table here and `tests.py check`, which
   fails while a test file is not on the map.

A suite that lives elsewhere in the repository has a README of its own beside it and a line under
*The other suites*; `tests.py check` asks for that too.
