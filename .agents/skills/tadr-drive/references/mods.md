# The mods an instance can hold

`tadr-cli create <name> --game <folder>` copies the folder you play TADR from and puts the pipe build of
TADR's DLLs in it, built with the mod's config. The mod is read from the folder's files (the
**marker** column) or named with `--mod`. Everything below is `MODS` in `scripts/tadrdrive/core.py`,
and the comment above it gives the evidence for each row.

| `--mod` | config | marker | DLL / recorder name | registry key under HKCU\Software | options file |
|---|---|---|---|---|---|
| `ota` | `ota` | none (the default) | `tdraw.dll` / `tplayx.dll` | `Cavedog Entertainment\Total Annihilation` | the checkout's `totala.ini`, as `totala.ini` or `ta.ini`: the name the exe has |
| `bta` | `bta` | none: name it | `tdraw.dll` / `tplayx.dll` (the bta build's `bplayx.dll`) | as `ota` | the checkout's `totala.ini`, as `totala.ini` or `ta.ini`: the name the exe has |
| `prota` | `prota` | `ProTA.gp3` | `tdraw.dll` / `tplayx.dll` | `ProTA\Total Annihilation` | `ProTA.ini` |
| `mayhem` | `mayhem` | `mayhem.gp3` | `tdraw.dll` / `tplayx.dll` | `TotalM\Total Annihilation` | `mayhem.ini` |
| `escalation` | `escalation` | `TAESC.gp3` | `TAESC.dll` / `eplayx.dll` | `TA Esc\Total Annihilation` | `TAESC.ini` |
| `tazero` | `tazero` | `zdraw.dll` | `zdraw.dll` / `zplayx.dll` | `TA Zero\Total Annihilation` | `TAZero.ini` |
| `twilight` | `twilight` | none: name it | `tdraw.dll` / `tplayx.dll` | as `ota` | `TA.ini` |

OTA and BTA need the 3.9.02 `TotalA.exe`, the one that imports TADR's DLLs: the folder a TADR
install plays from has it, a retail 3.1 folder does not.

## Quirks that change how you drive the mod

- **Escalation** shows a welcome box (`MSGBOX.GUI`) over the main menu at some starts and not at
  others (under Wine at every one). `tadr-cli skirmish` closes it
  with Enter when it is up. Escalation also lists only the maps in its own archives, so `tadr-cli scenario play` puts
  the scenario's map into an archive of its own (`tadr-scenario.ufo`).
- **TA Zero and Escalation rename the unit folder** (`ZUnits`, `unitsE`). The map section the
  map-spawn parser reads is named after the folder, so `tadr-cli scenario play` writes the units under
  that name.
- **The Patch Loader mods** (ProTA, Total Mayhem) load their own `dplayx.dll` first: Windows looks
  in the game folder first, and under Wine the launch's DLL overrides put the folder's DLLs ahead
  of Wine's.
- **cnc-ddraw** (ProTA, Total Mayhem and Twilight ship it as `ddraw.dll` with `ddraw.ini`): on
  Windows, `launch` sets the instance's `ddraw.ini` to an ordinary window of the game's size.
  TADR alone draws full screen.
- **On Windows, a folder without cnc-ddraw** (OTA, BTA, TA Zero and Escalation ship none) runs full
  screen on the system's DirectDraw. The first skirmish start of each launch then leaves first-chance
  reports from
  `apphelp.dll` in `ErrorLog.txt`: Windows' compatibility layer faults under TADR's
  `DirectDrawCreate` and handles the fault itself, and the game plays on (`tadr-cli crash` counts
  them and does not call them a crash). One instance path has also been seen to stop at
  "Environment Initialization Failed!" before the menu at every start while other paths started.
  cnc-ddraw beside `TotalA.exe` (`ddraw.dll` and `ddraw.ini`) avoids both and puts the game in a
  window.
- **The unit limit** that `launch --unit-limit` and `tadr-cli scenario play` write goes into the
  options file's `[Preferences] UnitLimit`.
