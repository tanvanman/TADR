# The recorder, 3.9.2.416 feature set

This directory builds the TA Demo Recorder that the TAF mods use: `tplayx.dll`, `eplayx.dll` for
Escalation, `zplayx.dll` for TA Zero and `bplayx.dll` for BTA.

## Two builds: with and without encryption

The DLLs built here don't encrypt anything. [`prebuilt/recorder`](../../prebuilt/recorder/README.md) has
builds of the same recorder with encryption that makes cheating harder; that part of the source is private.
Release zips hold both, and the mod's maintainer chooses one. That page says how they differ and how to
tell them apart.

Both must have the same version in a release, and the same fixes. A fix made here has to go into the
private source too, and the other way round.

## How it relates to `src/Recorder`

The mods never moved past recorder 3.9.2.416, and that build's exact source was never committed.
This tree starts from the nearest commit, `5e08c76` (3.9.2.437, May 2014), without the features that
arrived in it, plus the fixes made since. `src/Recorder` is the later upstream line, up to 4.0.0.538.
Its extra features (GUI enhancements, map missions, more COB extensions, expanded weapon IDs and so on)
are not here. Port from it one change at a time, by hand: copying a whole file brings the rest along.

The tree is self-contained. It has its own copies of the units `src/Recorder` shares with the rest of
`src` (`ListsU`, `logging`, `packet_old`, `textdata`, `uDebug`, `TextFileU`, `FreeListU`) and of
`gphugef.pas`, because the shared ones have changed since.

`-DFeatureSet416` leaves out the features that are newer than 3.9.2.416. The build script always sets it.

## Building

You need Delphi 7 on Windows. Double-click `build_recorder.cmd`, or:

```powershell
.\build_recorder.ps1                     # all seven, version = today
.\build_recorder.ps1 2026.12.26          # a given version; a fourth part is optional
.\build_recorder.ps1 -Only prota         # one configuration
.\build_recorder.ps1 -Delphi 'E:\Delphi7\Bin'
```

- The DLLs go to `dist\<config>\`, with `dist\VERSION` and `dist\manifest.csv`. Commit these: the CI
  runners have no Delphi 7, so releases package the committed files.
- The symbol maps go to `output\<config>\`, which git ignores. Keep them if you want to turn a crash
  address into a source line.
- The same source and version always give the same bytes, so anyone can check a committed DLL.
- `dcc32.exe` crashes when the path to the source is long. Check out somewhere short.
- `dcc32.exe` rewrites `Dplayx.drc` on every build. Don't commit that.

Every player in a game needs the same recorder build, or VerCheck reports a difference.

## Per-mod settings

The mod's `TotalA.exe` decides which DLL name it loads. The registry key and recording extension are
in `TADemoConsts.pas`, chosen with `-DMod<Name>`.

| config | DLL | registry key | extension |
|---|---|---|---|
| `ota` | `tplayx.dll` | `Software\TA Patch\TA Demo` | `.tad` |
| `prota` | `tplayx.dll` | `Software\ProTA\TA Demo` | `.pro` |
| `escalation` | `eplayx.dll` | `Software\TA Esc\TA Demo` | `.ted` |
| `twilight` | `tplayx.dll` | `Software\TATwi\TA Demo` | `.tad` |
| `mayhem` | `tplayx.dll` | `Software\TotalM\TA Demo` | `.tmd` |
| `tazero` | `zplayx.dll` | `Software\TA Zero\TAZ Demo` | `.tzd` |
| `bta` | `bplayx.dll` | `Software\BTA\TA Demo` | `.bta` |

`TAZ Demo` is not a typo. BTA's three values were chosen, not read from a BTA install: its own package
ships the recorder as `tplayx.dll` with ProTA's key and extension.

## Tests

Console programs in `tests`; the exit code is the number of failures. `.\build_recorder.ps1 -Test`
builds and runs them.

- `taketest`: the health `.take` hands units over at, and the structure offsets it reads.
- `cheatmsgtest`: what is said when another player's recorder reports cheats.

`tools/check_cheat_probe_collisions.py` checks a mod's patches against the bytes the cheat detection
reads in `TotalA.exe`. Run it for a new mod: a patch on one of those bytes makes every player of that
mod look like a cheat.
