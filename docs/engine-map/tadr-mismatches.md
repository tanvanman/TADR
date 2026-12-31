# Where TADR and the exe disagree

Places where TADR's source describes the engine differently from what `TotalA.exe` does, and whether that can cause a bug.

*Part of the [engine map](README.md). The addresses themselves are in [tadr-sites.md](tadr-sites.md).*

<!-- contents -->
<details>
<summary><b>Contents</b></summary>

- [Summary](#summary)
- [In `tdraw.dll`](#in-tdrawdll)
  - [1. Patrol reclaim thresholds](#1-patrol-reclaim-thresholds)
  - [2. Backspace hook with a Unicode font](#2-backspace-hook-with-a-unicode-font)
  - [3. `ta_key_down` and `ta_key_press`](#3-ta_key_down-and-ta_key_press)
  - [4. Developer kill display](#4-developer-kill-display)
  - [5. Voting No in the reject dialog](#5-voting-no-in-the-reject-dialog)
  - [6. The structure flag read as dying](#6-the-structure-flag-read-as-dying)
  - [13. A building read as an empty unit record](#13-a-building-read-as-an-empty-unit-record)
  - [15. A stone read as a unit's shot](#15-a-stone-read-as-a-units-shot)
  - [16. The pathfinder's weight, one count for every seat](#16-the-pathfinders-weight-one-count-for-every-seat)
  - [17. A unit's `.OVR` file is not guarded](#17-a-units-ovr-file-is-not-guarded)
  - [18. A Main Menu click kept without an answer](#18-a-main-menu-click-kept-without-an-answer)
- [In the recorder's source](#in-the-recorders-source)
  - [7. `FIRE_WEAPON` on a turret weapon](#7-fire_weapon-on-a-turret-weapon)
  - [8. The sine and cosine lookups](#8-the-sine-and-cosine-lookups)
  - [9. The host flag read as a sharing flag](#9-the-host-flag-read-as-a-sharing-flag)
  - [10. The player flags as a Delphi set](#10-the-player-flags-as-a-delphi-set)
  - [11. Places patched twice](#11-places-patched-twice)
- [12. Harmless](#12-harmless)

</details>
<!-- /contents -->

**How these were found** [DISASSEMBLED + SOURCE 2026-12-18, TADR `559f525`]. The addresses only TADR names were read in the disassembly. All of TADR's hooks, function declarations and quoted bytes were compared with the exe by script: 501 hooks (22 more have addresses the script couldn't work out), 452 declarations, 262 byte checks and 159 byte strings quoted in comments. The failures were then read by hand. **None of the bugs below was reproduced in a running game, except 18.** 14 was fixed since, by `UnitGuard.cpp`, and is no longer listed.

**When you fix one, or find a new one, change it here** in the same commit.

## Summary

| # | Where | What is wrong | Can it cause a bug? |
|---|---|---|---|
| [1](#1-patrol-reclaim-thresholds) | `PatrolReclaimThreshold.cpp` | expects Escalation's bytes in every mod | **Yes, for players now:** the feature turns itself off on the retail exe, so in ProTA |
| [2](#2-backspace-hook-with-a-unicode-font) | `UnicodeSupport.cpp` | the hook covers a loop's first instruction | **Yes:** a crash, if the `UnicodeSupport` font is set (off by default) |
| [3](#3-ta_key_down-and-ta_key_press) | `DebugPipeServer.cpp` | wrong calling convention; a parameter misnamed | **Yes, in developer builds:** the stack is off after the call |
| [4](#4-developer-kill-display) | `VeterancyHack.cpp` | resumes in the middle of an instruction | **Not today:** nothing in the exe calls that function |
| [5](#5-voting-no-in-the-reject-dialog) | `VoteReject.cpp` | hooks a path the No button never takes | **Yes, for players now:** a No given in the engine's reject dialog isn't counted |
| [6](#6-the-structure-flag-read-as-dying) | `MultiTransportOrders.cpp` | takes the structure flag for the dying flag | **Yes, for players now**, in ProTA and TA Zero: a factory selected together with transports can lose its order |
| [13](#13-a-building-read-as-an-empty-unit-record) | `WeaponFiredExt.cpp` | takes a building's null mover pointer for an empty unit record | **Probably, for players now**, in Escalation, Total Mayhem and Twilight: a building's weapon with an ID of 256 or more is announced to the other players as another weapon. Not run in a network game |
| [15](#15-a-stone-read-as-a-units-shot) | `WeaponFiredExt.cpp` | reads a shooter in a meteor's message, which has none | **Yes, for players now, now and then**, in Escalation, Total Mayhem and Twilight: a stone of a meteor shower doesn't reach the other players. Not with `EXTRA_WEAPONS_ENABLE`. Not seen in a game |
| [7](#7-fire_weapon-on-a-turret-weapon) | `TA_FunctionsU.pas` | wrong calling convention for `0x49D580` | **In the source only**\*: corrupt registers when a script fires a turret weapon |
| [8](#8-the-sine-and-cosine-lookups) | `TA_FunctionsU.pas` | wrong calling convention for `0x4B70EF` and `0x4B7123` | **In the source only**\*, and only with `WeaponsIDPatch` |
| [9](#9-the-host-flag-read-as-a-sharing-flag) | `WeaponsExpand.pas` | reads the host flag as a sharing flag, reversed | **In the source only**\*, and only with `WeaponsIDPatch`: players can disagree about burnt features |
| [10](#10-the-player-flags-as-a-delphi-set) | `TA_MemoryStructures.pas` | bit masks used as a Delphi set | **In the source only**\*: wrong flags read and written |
| [11](#11-places-patched-twice) | `WeaponsExpand.pas`, `GUIEnhancements.pas`, `UnitLimit.pas` | overwrite patches of `tdraw.dll` | **In the source only**\*: a crash when weapons load, or no reload bars. The shipped recorder overwrites only the unit limit, which matters only if the ini doesn't set it |
| [12](#12-harmless) | several | wrong names, unused declarations | No |
| [16](#16-the-pathfinders-weight-one-count-for-every-seat) | `Pathfinder.cpp` | one search weight from every served seat's ready units; the exe keeps one per player | **Yes, for players**, in a skirmish or on a host with computer players: a human's group is searched at its computer players' weight |
| [17](#17-a-units-ovr-file-is-not-guarded) | `ArchiveGuard.h` | leaves a unit's `.OVR` to the engine's own unpacking, as it does saved games | **Yes, with a damaged or malicious mod:** reads and writes past heap blocks at the menus' pre-scan [not run] |
| [18](#18-a-main-menu-click-kept-without-an-answer) | `TenPlayerReplay.cpp` | keeps a click on the results screen for later without answering it, so the engine closes the screen | **Yes, for players now:** after a replay, Main Menu clicked while the connection is still closing can crash the game at `0x41EC5B` |

\* **The shipped recorder DLLs don't contain this code.** `compile.yml` packages `prebuilt/recorder`, none of whose seven DLLs held these addresses [MEASURED 2026-12-18, recorder 2026.11.4], and `src/Recorder416/dist`, whose DLLs hold the same addresses as those [MEASURED 2026-12-25]. For 10, which has no address, they read the watcher flag at the right offset, `+0x9B`. The bugs would appear if the recorder were built from `src/Recorder`.

## In `tdraw.dll`

### 1. Patrol reclaim thresholds

Before it installs, `PatrolReclaimThreshold.cpp:671` checks that the air repair patrol (`0x4152F0`) loads the unit with `mov edi,[esp+0x58]` at `0x415358`. That is where Escalation's exe has it. In the retail exe the instruction is at `0x415365`, and `0x415358` holds `mov ecx,eax`.

The feature is enabled in every build except `ota`, but the check can pass only with Escalation's exe.

**Verdict: on any exe with retail's code the whole feature is off.** `+setreclaimmetal` and `+setreclaimenergy` don't exist, air constructors ignore the thresholds, and only the log says so (`[PatrolReclaimThreshold] DISABLED`). ProTA's exe is the retail one, byte for byte [MEASURED 2026-12-18]. The exes of BTA, Mayhem, TA Zero and Twilight weren't available to check; `ReclaimAssist.cpp` says that Mayhem and Twilight have retail's layout. Nothing crashes: the check does its job.

Fix: accept the instruction at either address. All the other bytes the feature checks are the same in both exes.

### 2. Backspace hook with a Unicode font

`UnicodeSupport.cpp:114` hooks `0x4AB7E8` with 5 bytes. The hook engine rounds that up to whole instructions, 8 bytes, so it also covers `0x4AB7EC`:

```text
4AB7E8  cmp eax,edx
4AB7EA  jge 0x4AB85B
4AB7EC  mov cl,[ebp+eax+1]     <- start of the loop that closes the gap
4AB7F0  mov [ebp+eax],cl
4AB7F4  inc eax
4AB7F5  cmp eax,edx
4AB7F7  jl  0x4AB7EC           <- jumps into the middle of the hook's own jump
```

**Verdict: a crash**, when a character is deleted with two or more characters after it, because only then does the loop go round. The hook is installed only if the ini sets a `UnicodeSupport` font. A fix must not cover `0x4AB7EC`: either hook earlier or do the whole loop in the hook.

### 3. `ta_key_down` and `ta_key_press`

`DebugPipeServer.cpp` declares `0x4C1D50` (lines 892, 1001 and 1043) and `0x4C1B20` (line 914) as `__cdecl`. Both remove their own arguments (`ret 8` and `ret 4`), so the caller removes them a second time.

**Verdict: the stack pointer is off by 8 or 4 bytes after the call.** The compiler may hide it by restoring the stack from `ebp` at the end of the function. Lines 1001 and 1043 call it in loops, where the error can add up. Only builds with `TADR_DEBUG_PIPE` contain this code. Fix: `__stdcall`.

The second argument of `0x4C1D50` is also misnamed. TADR calls it a repeat flag; it says whether the key came as a system key, that is, with Alt: 0 from `WM_KEYDOWN` (`0x4B5D8E`), 1 from `WM_SYSKEYDOWN` (`0x4B5DC3`). TADR passes 1, which happens to help: with 1 the engine queues letters and digits itself, with 0 it leaves them to `WM_CHAR`.

### 4. Developer kill display

`VeterancyHack.cpp:81` (`devDrawKillsProc`, the hook at `0x467CCF`) resumes at `0x467CCE`, the last byte of the instruction at `0x467CCB`. The address meant is `0x467CEE`; the two look alike, and the sibling hook `drawKillsProc` uses the right one for its function.

**Verdict: it would crash, but it can't run.** The function it patches, `0x467CB0`, has no caller, jump or pointer anywhere in the exe. Worth correcting in case someone calls it.

### 5. Voting No in the reject dialog

`VoteReject.cpp:133` hooks `0x446070` to record a No vote. Its comment says the place is reached after a click on No. It isn't: when the gadget is `CHOICE2` (No), `0x44606E` jumps over it to the epilogue `0x446076`. Only a gadget that is neither `CHOICE1` nor `CHOICE2` gets there.

**Verdict: a player who answers No in the engine's "reject this player?" dialog during a vote isn't counted.** The vote can stay open longer than it should. The No button of TADR's own vote window isn't affected; it calls `CastLocalNoVote`. And if any other gadget of that dialog is ever reported to the handler, it counts as a No.

Fix: hook `0x44606C` with 5 bytes (`test eax,eax`, `jne 0x446076`, `push esi`) and record the vote only when `eax` isn't 0.

### 6. The structure flag read as dying

`MultiTransportOrders.cpp:65` calls `0x20000000` in `unit+0x110` `kUnitStateDying`. In the exe that bit marks a structure (`0x43F367`, `0x47CD5A`); a pending death is `0x4000`, set at `0x489EE2`. `FactoryControl.cpp:42` and `TransportAnimations.cpp:37` have them right.

`CollectSelectedLocalUnits` (line 444) therefore skips a selected structure without counting it in `nonTransportCount`, and the Move order takes the selection for transports only. Units about to die pass all three checks (lines 236, 245 and 444).

**Verdict: with two or more transports and a factory selected, a Move order on a friendly unit that can be loaded sends one transport to fetch it, and the factory never gets its own order**, the rally point `QMOVE` (`0x43F85A`). Only in the ProTA and TA Zero builds, which set `MULTI_TRANSPORT_ORDERS_ENABLE` [SOURCE + DISASSEMBLED 2026-12-18; not run]. Fix: `0x4000`.

### 13. A building read as an empty unit record

`WeaponFiredExt.cpp`'s `WeaponFromPacket0D` finds the weapon a fired-weapon packet (`0x0D`) names, and gives up when `shooter->IsUnit == 0`. `IsUnit` is unit `+0x00`, which `tamem.h` also names `Mover`: the unit's mover object, and a building has none. In a skirmish the dword was 0 for a light laser tower and a pointer for the commander and a Peewee [MEASURED 2026-12-22, `tadr-cli peek`].

So for a building's shot the function returns no weapon, the send hook (`BroadcastEntryHook`) lets the engine's own packet go, and that packet carries the weapon's ID as one byte.

**Verdict: in a mod built with `TDRAW_EXTENDED_WEAPON_IDS` (Escalation, Total Mayhem, Twilight), a building whose weapon has an ID of 256 or more would announce its shots to the other players under the ID's low byte, another weapon** [SOURCE + MEASURED 2026-12-22; no network game with such a building was run]. `EXTRA_WEAPONS_ENABLE`'s own path in that function asks `ExtraWeapons::Slot` before the test, so it is not affected. Fix: test bit 28 of `+0x110` (alive) or the type word `+0xA6` in place of `+0x00`.

### 15. A stone read as a unit's shot

`WeaponFiredExt.cpp`'s send hook takes the shooter and slot of every `0x0D` from `+0x21` and `+0x23`. A meteor shower's stone has neither: `0x49DF10` leaves those bytes unset, and they hold slot 0 and a random unit from 0 to 255 ([network.md](network.md), at `0x499BA0`).

When that unit is alive and its first weapon has an ID of 256 or more, the hook sends a `WeaponFiredExt` with that weapon in place of the stone. The receiver then has a shot of that unit, at a target made of the angle's low byte: most are refused as no unit, and the stone is lost there; the rest are played as a shot nobody fired.

**Verdict: in a mod built with `TDRAW_EXTENDED_WEAPON_IDS` (Escalation, Total Mayhem, Twilight), some stones of a shower are missing in the other players' games** [DISASSEMBLED + SOURCE 2026-12-24; not reproduced in a game]. With `EXTRA_WEAPONS_ENABLE 1` the hook knows the stones by the address their broadcast returns to, `0x49DFFB`, and lets them go. Fix: do that in every build.

### 16. The pathfinder's weight, one count for every seat

`Pathfinder.cpp`, the tick (`THE WEIGHT, by the tick's load`), counts the units ready in the tick over the blocks of every served player, types 1 to 3 (local human, local computer, remote human), and gives every search of the tick one weight from that count; only this machine's own units ever ask, a remote unit's ground proxy answering no (`0x44EFF0`). The exe keeps ten weights, one per player, each from that player's own slots examined (`0x40EBBF..0x40EC06`), and credits every player the same share of the budget (`0x40EC22..0x40EC85`) ([units.md](units.md), *The pathfinder*) [SOURCE + DISASSEMBLED 2026-12-22]. TADR grades by the tick's load, one weight for all; the exe by how far its budget got round each player's own slots in 150 calls.

**Crowd costs** (`PathCrowd.h`) are TADR's alone: the exe's search charges nothing for the ways of other units, only 30 for a bad cell (`0x40DD18`) beside the steps and turns, so a group takes one way in single file [DISASSEMBLED 2026-12-28]. With them a cell costs more by the paths of the same player that are booked over it, 2 for a middling one the searcher's way or across it and 24 for one against it, 12 of each at most, against 16 for a straight step, to a searcher of middling speed (a faster one pays up to 2.5 times that, a slower one down to half, with the same most charge, 24 and 288); and each search raises the tick's weight by the share of a straight step that the paths booked on its straight line add on average, each counted at 2 whichever way it goes, for a middling path and searcher, to 2.5 times the base at most. The weights of 1 and 1.25 times below are those before this, and every figure below is without crowd costs. A path then depends on which searches the helper threads have ended before it, so the same orders need not give the same paths twice. No desync: a machine searches only for its own players' units [SOURCE + DISASSEMBLED 2026-12-28].

The limits are TADR's own (`PathWeight.h`): the base weight up to 64 units ready, 1.25 times above, and turns of a path that go round nothing taken out. In v2026.12.27.3: the base weight up to 200, 4 times above, every path left as found. Up to v2026.12.27.2 every mod but Escalation had the exe's three levels instead: the base weight up to 4 units ready, 3 times up to 64, 6 times above. At 3 times, units of a group of 5 or more on open ground swing left and right on the way and arrive later, where the exe's scheduler walks them straight [MEASURED 2026-12-22 and 2026-12-25, in game]. With the 200 and 4 times [MEASURED 2026-12-25: no unit of groups of 5 to 100 on open ground zigzags. On one stretch of rough ground, fewer of a 48-unit group have arrived after 94 s than under the exe's scheduler, 35 to 37 against 44, cause unknown].

**Verdict: in a skirmish, or on a host with computer players, a human's small group can still be searched at a higher weight, from its computer players' load.** How often that happens in a real game is not measured.

**Why 3 times weaves** [DERIVED 2026-12-26 from the costs in [units.md](units.md), *The pathfinder*, and MEASURED]. On open ground, a diagonal run to a point goal meets the goal's axis. With `w` the weight (1.5 at the base), a cell there whose estimate is `f` leads to `f + 22 - 11w` past the axis, `f + 56 - 18w` along it, `f + 82 - 25w` back across it. From 2.86 to 3.24 times the base (`w` between 30/7 and 34/7) carrying on is cheaper than turning onto the axis, and turning back cheaper than carrying on: legs of 5 cells to and fro. From 1.33 times (`w` = 2) carrying on already lowers `f`, and paths make a detour in a V instead. The exe has the same search and would weave at 3 times too, but at TADR's budget of 66 650 its scheduler seldom picks it (at the retail exe's 1333 this was not measured).

So it is not open ground alone. `path-shape` walks 43 kinds of ground and goal: 3 times fails on all of them, 6 times on 42, 4 times on 39, 1.25 and 1.3 times on none. `path-weave` sends groups of 8 to 100 units over 11 kinds of ground in OTA: with v2026.12.26.4's three levels 13 to 36 % of the long paths swung left and right for nothing, against 0 to 7 % under the exe's scheduler at TADR's budget [MEASURED 2026-12-26, a game each]. With 200 and 4 times, 0.1 to 5.1 %, all at the base weight, as these groups are 198 units together; and with groups of 240 and 200 on four of the grounds 5.4 to 19.6 %, against the exe's 5.3 to 16.8 % [MEASURED 2026-12-27, a game each]. The 4 times shows with an army: groups of 600 and 500 keep more than 200 units ready for most of the walk, and 52 to 60 % of their long paths weave, against 24 to 35 % under the exe's scheduler, where units in each other's way account for them [MEASURED 2026-12-27, flat ground with rocks and rough ground, two to four games each]. With the limits of now, 14 to 19 % [MEASURED 2026-12-27, four games each], nearly all of it at the base weight: the 1.25 times was on in 16 of 1200 ticks and 5 of 2400 in the check build. TADR's helper threads then also go on searching between the ticks: before they did, the 1.25 times was on for most of the walk, a search took 2.4 to 2.8 times the steps it takes under the rule of 200 and 4 times, and fewer of such an army arrived in 80 s than under the exe's scheduler, 73 and 78 % against 83 and 88 % on the flat ground. All of these armies are sent to one point. Sent as a click sends them, each unit keeping its place in the group, they weave little under any of the three rules: 3.5 and 3.8 % with the limits of now, 5.9 and 4.6 % with 200 and 4 times, 4.1 and 3.4 % under the exe's scheduler [MEASURED 2026-12-27, a game each].

### 17. A unit's `.OVR` file is not guarded

`ArchiveGuard.h` names what the guards leave to the engine's own unpacking (`0x4B384F`, `0x4B432A`): saved games and the banks of units. The HAPIBANK reader `0x4B3770` opens `units\<name>.OVR` for each unit file the menus' pre-scan reads (`0x42ABFA` in `0x42A8D0`), and that file can come from any mod's archive. A packed one goes through `0x4D1970` with nothing checked against the file: the sum reads as many bytes as the piece's header says, and method 1 writes as many as its data says into a block that the header's size alone gave (*HAPIBANK files* in [process](process.md#where-the-engine-looks-for-archives-verified-2026-09-09)). TADR's source has no other guard on it.

**Verdict: a damaged or malicious `.OVR` in a mod's archive can read and write past the engine's heap blocks when the menus start** [DISASSEMBLED 2026-12-21; INFERRED from the code, not run]. A saved game can do the same. Fix: check a bank's pieces as `HpiFile::Unpack` checks an archive's.

### 18. A Main Menu click kept without an answer

`ReplayQueueMainMenuProc` (hook at `0x41EE3C`, in the results screen's `OnCommand` `0x41EC50`) keeps the click while the replay's connection is still closing, and returns from the handler. `ReplayContinueMainMenuProc` (hooks at `0x41FFC3` and `0x420581`) calls `0x41EC50` again when it has closed.

**The exe:** a handler answers a click by setting `gi+0x60` to -1 (`0x4AB0A0`). The hook leaves the click in it, so the pump calls the handler once more with -1, which frees the results' data (`0x41EC6B..0x41ED53`), and takes the screen off the stack (`0x4AA79A..0x4AA7E2`). With no screen below it `gi+0x18` is then 0, and the later call reads through it at `0x41EC5B` [DISASSEMBLED 2026-12-30].

**Can it cause a bug?** Yes. In a replay watched to its end on `c277ca7`, Main Menu clicked 3 seconds after the results came up crashed the game there, reading address 4; in two more, no main menu came within a minute of the click [MEASURED 2026-12-30]. A click made once the connection has closed takes the engine's own path.

Fix, not tried: answer the click as it is kept (`gi+0x60` = -1), so the screen stays until the second call.

## In the recorder's source

Except for the unit limit in 11, none of these is in the recorder DLLs that are shipped; see the note under the summary.

### 7. `FIRE_WEAPON` on a turret weapon

`TA_FunctionsU.pas:583` declares `fire_callback0` (`0x49D580`) as `cdecl`. The function ends in `ret 0x10`, so its 16 bytes of arguments are removed twice. `fire_callback1` to `3` are declared correctly.

`TAUnit.FireWeapon` (`TA_MemUnits.pas:552`) calls it for weapon type 0, a turret weapon, when a unit script reads `FIRE_WEAPON` (137).

**Verdict: the saved registers are restored from the wrong place**, so the engine code after it runs with bad values and a crash is likely. Fix: `stdcall`.

### 8. The sine and cosine lookups

`TA_FunctionsU.pas:310-317` declares `TurnXLookup` (`0x4B70EF`) and `TurnZLookup` (`0x4B7123`) as `stdcall`. Both end in a plain `ret`, so nobody removes the arguments. `ReceiveWeaponFiredPatched` (`WeaponsExpand.pas:610-611`) calls both for a dropped weapon, a bomb (`dropped=1`), fired by another player.

**Verdict: 16 bytes stay on the stack and the saved registers are restored wrongly.** Only with `WeaponsIDPatch` set in the ini; it is off by default. Fix: `cdecl`.

### 9. The host flag read as a sharing flag

Bit 0 of `PlayerInfo+0x97` says that the player is the host. `tamem.h` has it right (`IsHost`), but `TA_MemoryStructures.pas` calls it `PlayerState_Watcher`, and `GetSharedPlayerDPID` (`0x450030`) really returns the host's id.

When a weapon hits a feature in a network game, the exe (`0x4244B0`, the test at `0x424532`) asks the host if this player is **not** the host. Otherwise it applies the damage and tells the others. TADR's replacement, `FEATURES_TakeWeaponDamagePatched` (`WeaponsExpand.pas:131`), asks the host if the flag **is** set. Because of mismatch 10, it doesn't even test that flag but the one for sharing metal.

**Verdict: a host that shares metal sends the message to itself, and a player who doesn't share metal decides alone**, so features can burn or fall differently between players. Only with `WeaponsIDPatch`.

### 10. The player flags as a Delphi set

`TPlayerSharedStates` gives its members the values 1, 2, 4, 8, `$20` and `$40`, which are masks, and then uses them in a `set of`. Delphi numbers the bits of a set by those values, which goes wrong twice [INFERRED from Delphi's rules; not compiled]:

- **The wrong bit.** `PlayerState_ShareMetal in …` tests bit 2, which is the energy flag; `ShareEnergy` tests bit 4, which is unused; `ShareRadar` tests bit 64, eight bytes further on, and `SetShareRadar`, which nothing calls, writes there.
- **The wrong size.** A set whose highest value is 64 takes 9 bytes, not 1. Every later field of `TPlayerInfoStruct` moves by 8: `PropertyMask` is read at `+0xA3` instead of `+0x9B`. The watcher checks in `BattleRoomEnhancements.pas:322`, `GUIEnhancements.pas:1008` and `:1159` `TA_MemPlayers.pas:138` and `LOS_Radar.pas:106` use it.

**Verdict: the share toggles and watcher checks read the wrong data.** Fix: make `SharedBits` a byte and test it with `and`, as `tamem.h` does.

### 11. Places patched twice

The recorder's source and `tdraw.dll` patch some of the same places, and the recorder comes last: `tdraw.dll` installs its hooks in `DllMain`, the recorder at the exe's entry point `0x4E6FA0`, "after all the DLL entry points" (`InitCode_CoreExePatching.pas:101`). It doesn't check what it overwrites [SOURCE; not run].

| Address | `tdraw.dll` | The recorder | Verdict |
|---|---|---|---|
| `0x42E46A` | `WeaponIdOverflow` has a 5-byte jump at `0x42E468` (Escalation, Mayhem, Twilight) | `WeaponsExpand.pas:838` writes 4 bytes there, with `WeaponsIDPatch` | **a crash** when the first weapon loads: the bytes land inside the jump |
| `0x469CB1` | `ReloadBars` | `GUIEnhancements.pas:1499` writes its own jump, and goes on at `0x469CFE` | **TADR's reload bars, stockpile and transport counters and group numbers disappear**, and in Escalation the health bar colours |
| `0x491640`, `0x491659`, `0x491666` | `LimitCrack.cpp:471` writes the unit limit | `UnitLimit.pas:95` writes it again; **also in the seven shipped DLLs** [MEASURED 2026-12-18] | the recorder's value wins. Both read `UnitLimit` from the ini, so they differ only if it isn't set: `tdraw.dll` then writes 3663 and the shipped recorder 1500 (a build from the source here, 1000). `totala.ini` sets it |

Another shared place, `0x49AD07` (`NotToAir` and `WeaponAimNTrajectory.pas:364`), works: `NotToAir` installs its hook only when a weapon that needs it loads, which is after the recorder, and the hook engine moves the jump it finds there.

`0x496099` is shared too (`PauseLock.pas`, installed disabled, and `LagSwitchGuard.cpp:65`), without harm.

Fix: turn the recorder's patch off where `tdraw.dll` has its own.

## 12. Harmless

| Where | TADR says | The exe | Why it doesn't matter |
|---|---|---|---|
| `TA_FunctionsU.pas` | `TextCommand_LOS` `0x416D50`, `REPORTER_PlayerInfo` `0x450F90`, `IsPositionInRect` `0x4B6720`, `DrawLine2` `0x4CC7AB`, each with a calling convention or argument count | really `ret 4`; no arguments; `ret 0xC`; `cdecl` | nothing calls them through these declarations. **Correct them before using them** |
| `TerrainFireGate.cpp:68` | `AirOrder_SetCruiseAltitude` is `0x44E6EA` | the function is `0x44E6C0`; `0x44E6EA` is a call inside it | a comment |
| `tamem.h`, `tafgamestate.h` | flag `0x80` of `PlayerInfo+0x9B` is `HUMANPLAYER` | it is the battle room's `WATCHING` option (`0x445ED0`, `0x4464D0`) | `tdraw.dll` doesn't test it. A program reading `playerPropertyMask` from `tafgamestate.h` would be misled |
| `TABugFix.cpp:716`, `:746` | `0x4FD474` and `0x4FD4A4` are vtables | they are slot 7 of the vtables `0x4FD458` and `0x4FD488` | the code uses them as slots |
| `DrawUnk1` `0x4BFD60` | the last argument is a colour offset | the value is XORed into each pixel | nothing calls it |
| the `GameRunSec` function `0x4B6340` | by its name, seconds | it returns 1/30 s ticks | the code that calls it counts in ticks |
| `MenuResolution.cpp:67` | 25 bytes at `0x491A75` | the instructions take 26 | the hook engine rounds up |
| `ReclaimAssist.cpp:76` | `0x404C65` | that code is in Escalation's exe, not in retail | the comment says which exe it describes |
| `GroundToAirGuard.h:121` | `0x43FBA9` loads `"FOLLOW_GROUND"` | `0x43FBAD` does | a comment |
| `ExactFpu.cpp:119` | the test at `0x4FB83B` chooses between two returns of the same root | that test is at `0x4FB7DE`; `0x4FB83B` is the error exit | a comment |
| `tamem.h:1129`, `UnitMoverStruct` | `Flags` (`+0x2E`) bit 0 is "init"; `Speed` (`+0x20`) is unsigned | bits 0–1 are the layer, which the placement copies to the unit's `+0x110` (`0x43D81C`, `0x43DA3B`); the constructor's 1 is the ground. The walk class compares the speed signed (`0x43DAA0`, `0x43DAB3`) [DISASSEMBLED 2026-12-21] | nothing in `tdraw.dll` tests `Flags`, and `CommanderInitialSync.cpp` only copies `Speed` from one unit's mover to its copy's |
| `tamem.h:1243` | the unit information bar draws the four resource numbers from `0x46B19B` | the first of them, `+0xE4`, is drawn at `0x46B143`; `0x46B19B` draws `+0xCC` [DISASSEMBLED 2026-12-21] | a comment |
| `CommanderInitialSyncLogic.h:104`, `ComputeGridPos` | the cell formula of `0x485A40` and `0x48B3F0` | the same formula, in 32 bits where TADR's is in 64: they differ only where the exe's product wraps (`0x485BA0..0x485BCD`, `0x48B619..0x48B64A`) [DISASSEMBLED 2026-12-21] | TADR uses it only for positions it has checked are inside the map, where the two agree |
| `CobInterpreter.cpp:371-373` | on a refused create the mobile builders retry after 300 ticks (`0x40290C`) and the factory keeps the order (`0x4140BD`) | `0x40290C` is the factory's (BuildingBuild `0x402640`), which sleeps 300 ticks as MobileBuild and Resurrect do; `0x4140BD` is VTOL_MobileBuild's (`0x413D80`), which returns 8, so an aircraft builder's order is dropped [DISASSEMBLED 2026-12-21] | a comment |
| `tamem.h:1103`, `UnitMoverStruct` | `Flags` (`+0x2E`) bit 0 is "init"; `Speed` (`+0x20`) is unsigned | bits 0–1 are the layer, which the placement copies to the unit's `+0x110` (`0x43D81C`, `0x43DA3B`); the constructor's 1 is the ground. The walk class compares the speed signed (`0x43DAA0`, `0x43DAB3`) [DISASSEMBLED 2026-12-21] | nothing in `tdraw.dll` tests `Flags`, and `CommanderInitialSync.cpp` only copies `Speed` from one unit's mover to its copy's |
| `CommanderInitialSyncLogic.h:104`, `ComputeGridPos` | the cell formula of `0x485A40` and `0x48B3F0` | the same formula, in 32 bits where TADR's is in 64: they differ only where the exe's product wraps (`0x485BA0..0x485BCD`, `0x48B619..0x48B64A`) [DISASSEMBLED 2026-12-21] | TADR uses it only for positions it has checked are inside the map, where the two agree |
