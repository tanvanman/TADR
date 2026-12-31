# TADR's own engine addresses

The addresses TADR's source uses that the pages copied from the Impure Patch don't name, checked against the exe.

*Part of the [engine map](README.md). What TADR says about an address and what the exe does sometimes differ: see [tadr-mismatches.md](tadr-mismatches.md).*

<!-- contents -->
<details>
<summary><b>Contents</b></summary>

- [New to the map](#new-to-the-map)
  - [The battle room and its dialogs](#the-battle-room-and-its-dialogs)
  - [Console commands](#console-commands)
  - [Orders and movement](#orders-and-movement)
  - [GUI sliders](#gui-sliders)
  - [The C runtime's maths errors](#the-c-runtimes-maths-errors)
  - [Data](#data)
  - [Places inside functions the map covers in part](#places-inside-functions-the-map-covers-in-part)
  - [Names only TADR had given](#names-only-tadr-had-given)
  - [Numbers that look like addresses](#numbers-that-look-like-addresses)
- [Functions the map explains under another address](#functions-the-map-explains-under-another-address)
- [Every place TADR uses](#every-place-tadr-uses)
  - [Bytes the recorder checks for cheats](#bytes-the-recorder-checks-for-cheats)

</details>
<!-- /contents -->

Each entry under [New to the map](#new-to-the-map) was read in the disassembly [DISASSEMBLED 2026-12-18]; what was only concluded from the surrounding code is marked [INFERRED].

Addresses are VAs for the retail 3.1 exe (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`, the `TAdynmemStruct`.

## New to the map

### The battle room and its dialogs

#### `0x444930` — the LOGOS dialog's handler

Installed at `0x44513E` by the function that opens the dialog, `0x445110`.

- Close (gadget −1): frees the dialog's three blocks and plays `Multi`.
- `Cancel`: returns, so the screen closes.
- Any other gadget: `0x4AB0A0`, which writes −1 to `gi+0x60`, "handled", so the screen stays.
- `LOGOS` or `SELECT` (`0x4449B2`): writes the chosen logo to the local player's `PlayerInfo+0x96`, sets bit 0 of `main+0x2BEE`, and calls `0x4526C0(logo)`.

TADR: `PlayersSlotsExpand.pas` (not registered) lists `0x4449B2`.

#### `0x445ED0` — set the battle room's option buttons from the host

Callers `0x448DB8` and `0x44A042`. Finds the host's player (`0x456850`; 10 means none, then the local one) and sets each button's stage from the word at `PlayerInfo+0x9B`:

| Button | Stage |
|---|---|
| `COMMANDER` | bits 11–12 |
| `MAPPING` | bit 8, inverted |
| `LOSTYPE` | 2 if bit 9 is clear, else bit 10 inverted |
| `WATCHING` | bit 7 |
| `CHEATING` | bit 13 |
| `FIXEDLOC` | bit 14 |
| `GAMEOPEN` | bit 15, inverted |

The last button is set by the call at `0x44600D` (`0x4A1080`); `0x446012` is the epilogue. TADR: `BattleRoomEnhancements.pas` replaces that call to grey out its own buttons for players who are not the host, makes the call, and returns to `0x446012`.

#### `0x446020` — the "reject this player?" dialog's handler

`CHOICE1` rejects: `0x453010(0x44FFD0(slot), 1)`. `CHOICE2` (No) returns at once through `0x446076`, and the screen closes. Any other gadget calls `0x4AB0A0`, which keeps the screen open.

| Address | What |
|---|---|
| `0x446044` | loads the slot, the byte at `0x505510` |
| `0x446070` | reached only by a gadget that is neither `CHOICE1` nor `CHOICE2`; **not** the "no" path |
| `0x446076` | the epilogue |
| `0x505510` | dword: the slot of the player to reject, −1 at start; written by the function that opens the dialog, `0x446080` |

TADR: `VoteReject.cpp` hooks `0x446044` and `0x446070` to turn the rejection into a vote; the second hook misses the No button ([mismatch 5](tadr-mismatches.md#5-voting-no-in-the-reject-dialog)).

#### `0x4464D0` — the handler of `CONTROL.GUI`

The dialog with the player buttons; `0x4466FB` installs the handler. The function before it, `0x446310`, fills the `SELECT VIDEO MODE` list.

- `LIVEPLYR0` to `LIVEPLYR9`: opens the "reject this player?" dialog for that slot (`0x44669B`, `0x446080(slot)`).
- `WATCHING`: toggles bit 7 of the local player's `PlayerInfo+0x9B`, sets the `WATCHING` and `GAMEOPEN` buttons from that word, and reports the player's info (`REPORTER_PlayerInfo 0x450F90`).
- `OK` (`0x446604`): with `WATCHING` off, the loop from `0x44662D` sends `0x453010(player id, 9)` for each remote player (controller 3) whose own bit 6 is set.

TADR: `PlayersSlotsExpand.pas` (not registered) lists `0x44662D`.

#### `0x4469C0` — next player on the same team

`(player, start)`: the first slot from `start` on that is the player itself, or an active player with the same team byte `+0x13F`, team 5 (no team) excepted; −1 if there is none. It doesn't wrap round, and nothing calls it. TADR: `PlayersSlotsExpand.pas` (not registered).

### Console commands

#### `0x418BB0` — the `PrintWeights` command

The handler in the command table's record at `0x5020A8` (name, handler, level 4). Needs three words: argument 1 is a player below 10 that is in play and whose `+0x146` isn't 10, argument 2 a file name. Opens the file with `w+b` (`0x4E4990`), calls `0x40C250(player, file)` and closes it (`0x4E48A0`). That writes the game time, the player, the AI profile and the difficulty, then one line per unit type: `<limit> - <base:baseML:baseEL> : <end result> - <unit name>`. `0x418BDE` is its first load of `main`; TADR: `PlayersSlotsExpand.pas` (not registered).

#### `0x4B7440` — split a command line into words

Splits at white space, stops at `#`, keeps at most 20 words: the pointers first, the text buffer at `+0x50`, the count at `+0xD0`. TADR: the limit in `GiveCommands.cpp`.

`0x4B74F0(of)`, `thiscall` on the words, `ret 4`, replaces each word `%n` with word n of `of`, when n is from 0 to `of`'s count − 1 (`atoi` `0x4E4F70`). One caller, `0x4B7A88` in `0x4B7A30`, which splits each line of a text (`0x4B7A77`) and passes its own third argument, the `scratch` of [units](units.md), as `of` [DISASSEMBLED 2026-12-21]. TADR: `AiProfileGuard.cpp`, which splits the lines itself and then calls it.

**A long line breaks it.** When the text reaches `+0xCE`, after about 126 characters, the loop no longer moves through the input but goes on writing zeros past the buffer (`0x4B74C9..0x4B74D9`), so the game would hang or crash [INFERRED from the code; not run, and whether a chat line can be that long wasn't checked].

#### `0x4B73C0` — a word of the command line

`(index, default)`: the word's text, or `default` when there are fewer words. `0x4B73E0` is the same read as an integer. TADR: called by `SharePercent.cpp`, `GiveCommands.cpp` and `PatrolReclaimThreshold.cpp`.

### Orders and movement

#### `0x438B60` — drop an order's movement goal

The tail of `0x438AD0`, which gives an order a new goal: `0x438AE3` tests bit `0x0800` of the unit definition's flags (`+0x241`) and `0x438AE6` jumps here when it is set. If the unit has a mover and the order has a goal (`+0x52`): takes the goal off the mover (vtable slot 1 with 0), deletes it and clears `+0x52`. TADR: `UnitActions.pas` hooks `0x438AE3` and resumes at `0x438AE8` (make the goal) or here.

#### `0x44E5B0` — has an aircraft reached its goal?

`thiscall(goal, unit)`, `ret 4`; slot 4 (`[vt+0x10]`, at `0x4FD3C8`) of the air movement goal's vtable `0x4FD3B8`, with no direct call. It asks the goal for its position (`[vt+0x20]`) and answers by the distance to it and the goal's flags at `+0x08`: `0x10`, within the radius at `+0x0A`; `0x01`, there must be a target unit (`+0x1A`), tested for null at `0x44E650`; `0x04`, the unit's heading (`+0x66`) must equal the target's; `0x08`, the altitude must fit. **Flag `0x04` is not covered by a null test:** with no target, `0x44E66A` reads address `0x66` and the game crashes [DISASSEMBLED 2026-12-29]. A 10-player replay reached it with goals misread from a `0x2C` message (*A unit keeps the class it was made with*, in [units.md](units.md)). TADR: `TenPlayerReplay.cpp`.

#### `0x44E6C0` — set an aircraft's cruise altitude

Method of the air movement goal, the object at the order's `+0x52`; 30 callers. Sets flag `0x08` and the altitude at `+0x0C`. With flag `0x20` the target height (`+0x2A`) becomes the altitude plus the higher of the ground below (`0x485070`, called at `0x44E6EA`) and sea level, at most `0x1FF`. TADR: `TerrainFireGate.cpp`.

### GUI sliders

#### `0x4A96D0` — slider back one step

`ret 8`. Moves the knob `+0x140` down by one, held within 0 and `(+0x136) − 1`. If it moved, redraws (`0x4A2580`, `0x4A2BE0`, `gi+0xCCA = 1`). Either way calls the gadget's callback `+0x144(gi, +0x14A)`. TADR: called by `GuiMouseWheel.cpp`.

#### `0x4A9780` — slider forward one step

The same, up by one.

### The C runtime's maths errors

`ExactFpu.cpp` checks these bytes, except `0x4EEE30` and `0x4F4C20`, before it replaces `_hypot`.

| Address | What |
|---|---|
| `0x4EB860` | the two-argument functions' answer to a NaN argument: returns the sum and reports a domain error; `0x4EB860..0x4ECA64` is the support code around it. The general report is `0x4EB9A0` |
| `0x4EBDD0` | handles a floating-point exception |
| `0x4EC1B0` | sets `errno`: kind 1 gives `EDOM` (`0x21`), 2 and 3 give `ERANGE` (`0x22`) |
| `0x4EC4F0` | raises the floating-point exceptions named by its flag bits |
| `0x4EEE30` | `_errno`: the address of the thread's `errno` |
| `0x4F4C20` | the default `_matherr`: returns 0 |
| `0x4F5ADF` | last byte of the jump table `0x4F5AC0..0x4F5ADF` of `0x4F59C0` |
| `0x4FB6A9` | the rest of the `_hypot` helper `0x4FB480`, after its fourth `ret`: the report of an inexact result, then (`0x4FB6DF`) infinity and NaN |
| `0x4FB7A0` | `sqrt` of the value on the FPU stack, up to `0x4FB859`; it leaves through `0x4ECA2E` or `0x4ECA3B` |
| `0x4FB83B` | the error exit of `sqrt`; `0x4FB859` is its `ret` |
| `0x4FDF10` | double 0.0, used by `0x4EC380` |
| `0x4FEBB0` | double 0.0, used by the `_hypot` helper (`0x4FB480`) |

### Data

| Address | What | TADR |
|---|---|---|
| `0x4FB368` | the jump to the import `SetTimer` (USER32) | `tamem.h` |
| `0x4FC354` | import slot of `SetCursorPos`; its one call is `0x4C22FA`. [DISASSEMBLED 2026-12-21] | `FloatingHud.cpp` |
| `0x4FC3D8` | import slot of `mciSendStringA`, from `WIN32.dll`, which this exe imports in place of WINMM | `HardCodeFunctions.cpp` |
| `0x4FC4A5` | last pointer of the first order template (`0x4FC490`): its type name `Stop` | `ta info.txt` |
| `0x4FC5D5` | order template `GetBuilt`, status `Under construction`, handler `0x402DA0` | `factory_prequeue_test.py` |
| `0x4FC5EE` | order template `BeCarried`, status `Being transported`, handler `0x402FC0` | none since 2026-12-24 |
| `0x4FC71A` | order template `Move_Ground`, status `Moving`, handler `0x4031D0` | none since 2026-12-24 |
| `0x4FC7C9` | order template `Patrol`, status `Patrolling`, handler `0x4033A0` | none since 2026-12-24 |
| `0x4FC82D` | order template `MobileBuild`, status `Nanolathing`, handler `0x403A20` | none since 2026-12-24 |
| `0x4FC846` | order template `HelpBuild`, status `Nanolathing`, handler `0x403F70` | none since 2026-12-24 |
| `0x4FC8C3` | order template `Reclaim`, status `Reclaiming`, handler `0x404AD0` | none since 2026-12-24 |
| `0x4FC6D0` | float 0.0, what the order handlers `SelfRepair` (`0x4025FB`), `BuildingBuild` (`0x402ACB`) and `GetBuilt` (`0x402DB1`) compare the build work left (`unit+0x104`) with | none since 2026-12-24 |
| `0x4FC950`, `0x4FCC58` | double 0.2, the reclaim threshold of the ground (`0x405980`) and air (`0x4152F0`) repair patrol | `PatrolReclaimThreshold.h` |
| `0x4FC960` | one-slot vtable `{0x405D90}` of the unit search at `0x405A47`, in the ground repair patrol | `UnitSearchHandlers.pas` |
| `0x4FCC60` | one-slot vtable `{0x410C70}` of the unit search at `0x410A92`, in `VTOL_SeekGuard` (`0x410850`) | `UnitSearchHandlers.pas` |
| `0x4FCC64` | one-slot vtable `{0x4158D0}` of the unit search at `0x4154E0`, in the air repair patrol | `UnitSearchHandlers.pas` |
| `0x4FD474` | slot 7 (`0x44F480`) of the land mover's vtable `0x4FD458` | `TABugFix.cpp` |
| `0x4FD4A4` | slot 7 (`0x44EFE0`) of the remote land mover's vtable `0x4FD488` | `TABugFix.cpp` |
| `0x4FD580` | vtable of the particle pool `0x51E610`: one slot, its destructor `0x470AE0`. The particle base class's own vtable is `0x4FD5A8` | `ParticleWalk.h` |
| `0x50100C` | entry of the table of static initialisers: `0x438450` | `GroundToAirGuard.h` |
| `0x502420` | `"Give"`, the name of the console command | `GiveCommands.cpp` |
| `0x503C94` | `"bmcode"`, pushed at `0x42C402` | `UnitInfoExpand.pas` |
| `0x503988` | `"YardMap"`, pushed at `0x42CF53` | `Builders.pas` |
| `0x504BF0` | `"tidalstrength"`, pushed at `0x43655A` | `MapExtensions.pas` |
| `0x5052FC` | `"FOLLOW_GROUND"`, loaded at `0x43FBAD` | `GroundToAirGuard.h` |
| `0x50A0FE` | entry 255 (101) of the table the sine and cosine lookups read (`0x4B70EF`, `0x4B7123`), just before the zero at `0x50A100` that the cosine reads at a quarter turn | `BallisticDivZeroGuard.cpp` |
| `0x50C35C` | five newlines, the gap the error log writes (`0x4D9841`) | `ErrorLog_ExtraData.pas` |
| `0x51FC9D`, `0x51FCA1` | begin and end of the list of console commands: created at `0x4B75A0`, freed at `0x4B75D0`, extended by the registrar `0x4B7760` | `PatrolReclaimThreshold.cpp` |

An order template is 25 bytes: the status text, the handler, the target marker's drawer or 0 (`+0x08`), the marker mask (`+0x0C`), the cursor index (a byte, `+0x10`), the flags (`+0x11`) and the type's name (`+0x15`). [Drawing](render.md) has the details.

### Places inside functions the map covers in part

#### Building, repairing, reclaiming and carrying

| Address | What is there | TADR |
|---|---|---|
| `0x4041BA` | HelpBuild (`0x403F70`): arguments for the nano spray `0x4720D0` | `BroadcastNanolathe.pas` |
| `0x4041F5` | the `1` of the `push 1` at `0x4041F4`, before `0x439E80`, in the same function | `TAMemManipulations.pas` checks the byte |
| `0x404298` | Capture (`0x404270`): loads the order's state, the byte at `node+5`, for the jump table `0x404714` | `TAMemManipulations.pas` checks the byte |
| `0x404670` | Capture: before the reversed nano spray `0x472200` | `BroadcastNanolathe.pas` |
| `0x4114A0` | `VTOL_Pickup` (`0x4111B0`), state 4: it has come down to the passenger and is about to attach it (`0x48AAC0`) | `ScriptCallsExtend.pas` |
| `0x41152B` | `VTOL_Pickup`'s exit after `Transport mission failed` | `Transporters.pas`, `VtolPickupContentionFix.h` |
| `0x41179F` | `VTOL_Unload` (`0x411560`), after `EndTransport`: arguments for the detach (cargo at `unit+0x8A`) | `ScriptCallsExtend.pas` |
| `0x4146D2` | `VTOL_HelpBuild` (`0x414380`): the nano spray | `BroadcastNanolathe.pas` |
| `0x4146F3` | the `1` of the `push 1` at `0x4146F2`, before `0x439E80`, in the same function | `TAMemManipulations.pas` checks the byte |
| `0x4147C6` | `VTOL_Reclaim` (`0x414770`), which reclaims features: `esi` becomes the pointer to the feature's definition | `ReclaimAssist.cpp` |
| `0x414981` | loads the unit, then sets its `+0xB0` to GameTime + 300 (`0x414991`). The reclaim counter is stored at `0x414966` | `ReclaimAssist.cpp` |
| `0x414A1A` | before the reversed nano spray `0x472200` | `BroadcastNanolathe.pas` |
| `0x414A44` | finishes the reclaim (`0x4237D0`) and returns 5 | `ReclaimAssist.cpp` |
| `0x415142`, `0x415145`, `0x415149`, `0x41514B`, `0x415153` | `VTOL_RepairUnit` (`0x414E70`), after `0x41BD10`: asks the script for the nano piece (`0x43E400`) | `VtolRepairBeamFix.h` |
| `0x4151E6`, `0x4151F1` | the nano spray, then the shared tail | `BroadcastNanolathe.pas`, `VtolRepairBeamFix.h` |

#### Weapons and unit choice

| Address | What is there | TADR |
|---|---|---|
| `0x409557`, `0x409590` | `0x409520`, which rates a unit's three weapons: the path for a weapon whose ID (`+0x10A`) isn't 0, and the next slot | `WeaponsExpand.pas` |
| `0x40968C`, `0x4096C9` | the same two places in `0x4095D0` | `WeaponsExpand.pas` |
| `0x439251` | range circles (`0x4390A0`): after the minimum cloak circle | `GUIEnhancements.pas` |
| `0x48DD56`, `0x48DD64`, `0x48DD69` | the selection filter `0x48DD10`, which nothing in the exe calls: the unit is finished (`+0x104` is 0) and `+0xFB` is 0 | none since 2026-12-24 |
| `0x4942E0`, `0x49437B` | picks the unit the info panel shows: the build button under the mouse (`main+0x581`), else the unit under it (`main+0x2CBA`) | `LOS refs.txt` |

#### Screens, sessions and start-up

| Address | What is there | TADR |
|---|---|---|
| `0x4195DC` | **inside an instruction:** the last byte of the call at `0x4195D8`, which registers the command table `0x501FD0`. TADR names it as the end of the bytes it checks. The next instruction is `0x4195DD`; it starts the call that sets the fallback handler and its level (`0x4B78E0`) | `PatrolReclaimThreshold.h` |
| `0x41AB62` | the build pages' handler `0x41AA00`, once the button names a type: `0x41AB62..0x41AB7F` tests the `bmcode` (`+0x22F`) of **the type the button names**, not the shown unit's. 0, a structure: it is placed on the map (order byte 14, `0x41AB89`); otherwise it is queued (`0x41ABBB`) [DISASSEMBLED 2026-12-21]. **Escalation's exe has other bytes here:** `0x41AB62..0x41AB8B` tests the `bmcode` of **the shown unit's type** (`main+0x37E9E`, the command panel's displayed type, [orders](orders.md)); not 0, a mobile builder, places the named type (order byte 14, `0x41AB8D`), and 0, a structure, queues it (`0x41AB83`, `je 0x41ABBB`) [DISASSEMBLED 2026-12-21, Escalation's `TotalA.exe`]. `HudBuildMenu.cpp` tells the two apart by the 11 bytes at `0x41AB62` | `HudBuildMenu.cpp` |
| `0x41A0FB` | epilogue of the order buttons' handler `0x419BE0`, returning 1 | `UnitActions.pas` |
| `0x41F31B` | `0x41F0A0`, which opens the end-of-mission screen (`ENDMSN.GUI`): a load of `main` | `PlayersSlotsExpand.pas` (not registered) |
| `0x426AA5` | an epilogue, after `main+0x37EEE = 2` | `PipeScenario.cpp` |
| `0x4281B5` | `0x426E80`, after the map's `.ota` is read (`0x435A20`) | `PlayersSlotsExpand.pas` (not registered) |
| `0x42A010` | frees every sprite bank of the animation list (`main+0x147AB` its count, `main+0x147AF` its 0x44-byte records, the bank at `+0x40`) and the list. One caller, `0x49174C`, as the program ends [DISASSEMBLED 2026-12-21] | `HudWidgets.cpp` |
| `0x444E4D` | `0x444CB0`, after `0x451180` | `PlayersSlotsExpand.pas` (not registered) |
| `0x4455D9` | `0x4455B0`, which builds the battle room's player rows | `PlayersSlotsExpand.pas` (not registered) |
| `0x449D71` | the battle room's set-up `0x449BB0`: the call of `0x45B660` | `sharedialog.cpp` |
| `0x44A660`, `0x44A666` | the end of that set-up (`0x4A81E0`) | `BattleRoomEnhancements.pas` |
| `0x451A7F`, `0x451A8E` | `0x4517B0`: is this player local, before the 0xBA-byte `0x20` message (PlayerInfo) | `TenPlayerReplay.cpp` |
| `0x451AC5`, `0x451AD0` | the same, before the 6-byte `0x24` message | `TenPlayerReplay.cpp` |
| `0x4578F0` | leaves the session: removes the local seats (`0x452CC0`, `0x46C190`, `0x4C9F90`), sets bit 2 of `main+0x3923B`, picks the message by the reason | `TenPlayerReplay.cpp` |
| `0x45F1D0` | opens `GAMEOPTIONS.GUI`, the list of the game's settings (called at `0x460C5D`) | `ta info.txt` |
| `0x464E50` | sets bit 2 and clears bit 4 of `main+0x3923B` | `TenPlayerReplay.cpp` |
| `0x464E70` | asks `You're out! Continue Watching?` (`YESORNO.GUI`); nothing in the exe calls it | `ta info.txt` |
| `0x46ABA3` | the bottom bar `0x46A860` reads the hovered build button (`main+0x581`), and from `0x46ABA9` the unit under the pointer (`main+0x2CBA`) [DISASSEMBLED 2026-12-21] | `tamem.h` |
| `0x46AF56..0x46AF91` | the same bar's title for a unit: in a network game (`0x435100` gives 3), a type with bit 17 or 18 of its flags at `+0x245` shows its owner's name (player `+0x2B`) in place of its own [DISASSEMBLED 2026-12-21] | `HudWidgets.cpp` |
| `0x46B78C..0x46B7BE` | the same bar for the feature under the pointer (`main+0x2CBC`, `0xFFFF` for none): one whose definition has bit 2 at `+0xFF` is named only while `main+0x3923B` bit 1, the debug mode, is set [DISASSEMBLED 2026-12-21] | `HudWidgets.cpp` |
| `0x475066` | the 128 in `add edx,0x80` (`0x475064`), the side panel's width | `MinimapExpand.pas` (not registered) |
| `0x491A75`, `0x491A7F`, `0x491A85` | `0x491A70` sets the screen back to 640×480 (`main+0x37E1F`, `+0x37E23`) | `MenuResolution.cpp` |
| `0x494A72` | the 32 in `mov [esp+0x1C],0x20` (`0x494A6E`): the top of the Kills/Losses box `0x4948E0` [DISASSEMBLED 2026-12-21] | `FloatingHud.cpp` |
| `0x494CE6`, `0x494D4A` | the same box's kills and losses: the player's words `+0x104` and `+0x106` while `main+0x37EF6` is 2, else `+0xFC` and `+0xFE` [DISASSEMBLED 2026-12-21] | `HudWidgets.cpp` |
| `0x498DA9` | the minimap's click handler `0x498DA0` tests the press against the rectangle `main+0x142BB` (`0x4B6720` at `0x498DC0`) [DISASSEMBLED 2026-12-21] | `tamem.h` |
| `0x4A1DFF`, `0x4A21FD` | the list box's drawing (`0x4A1B40`) reads the per-row flags at gadget `+0xD6` (set at `0x4A33B0`): a text row whose byte is 1, or a picture row whose bit 0 is set, is drawn grey. Its click handler (`0x4A3780`) never reads them, so a grey row can be selected `[DISASSEMBLED 2026-12-21]` | `PipeGui.cpp`, `ui.py` |
| `0x4A3E83` | a list box scrolling by itself: the redraw (`0x4A1B40`, `0x4A2BE0`) | `GuiMouseWheel.cpp` |
| `0x4CF3CF` | the DirectSound buffer flags `0x92` in the instruction at `0x4CF3CB` | `ddraw.cpp`, `dddta.cpp` |

### Names only TADR had given

The Impure Patch knew these addresses only from a symbol list extracted from TADR, so they were checked here too. The names agree with the code unless noted.

#### Functions

| Address | What it does | TADR's name |
|---|---|---|
| `0x446E90` | `(player)`: allies the player (`0x452960`) with every other player in play on the same team byte `+0x13F`; does nothing for team 5 (no team) | `OnTeamChange_BeforeChange…` |
| `0x450030` | returns the **host's** DirectPlay id: the first player whose `PlayerInfo+0x97` has bit 0 | `GetSharedPlayerDPID` ([wrong name](tadr-mismatches.md#9-the-host-flag-read-as-a-sharing-flag)) |
| `0x45D280` | handler of `MUSICRT.GUI`, installed at `0x45D82A` | `OnCommand_MUSICRT_GUI` |
| `0x45DA90` | handler of `SOUNDSRT.GUI`, installed at `0x45DE9A` | `OnCommand_SOUNDSRT_GUI` |
| `0x468310` | `(offscreen, rect, percent)`: a progress bar, the percentage capped at 100; nothing in the exe calls it | `DrawProgressBar` |
| `0x4A04F0` | `(gi, name)`: the byte `+0x29` of the named gadget, −1 when there is none | `GUIGADGET_GetActive` |
| `0x4A51D0` | draws text in the current font, breaking lines at spaces and returns; 7 arguments | `DrawText_Thin` |
| `0x4B4630` | `(name, value)`: writes an integer into the open section of a saved game (item type 1) | `HAPIBANK_WriteInteger` |
| `0x4B4750` | `(name, text)`: the same for a string (item type 3) | `HAPIBANK_WriteString` |
| `0x4B4BA0` | `(name)`: opens a section of a saved game | `HAPIBANK_AccessSafeDeposit` |
| `0x4BC8D0` | ends a file search and frees it; −1 is accepted | `HAPIFILE_FindClose` |
| `0x4BCE10` | stores the current drive's working folder at `+0x628` of the graphics object | `InitTAPath` |
| `0x4BFD60` | `(offscreen, rect, value)`: XORs every pixel of the rectangle with `value` (`0x4CCE87`) | `DrawUnk1`, whose third argument it calls `ColorOffset` |
| `0x4C01A0` | draws a dotted circle; called at `0x4670FD` | `TADrawDotteCircle` |
| `0x4C22D0` | sets the graphics object's `+0x1D2`, whether the mouse is drawn | `Mouse_SetDrawMouse` |
| `0x4C3E20`, `0x4C3E30` | get and set a TDF reader's current section (`+0x04`) | `TdfFile_GetRoot`, `TdfFile_SetRoot` |
| `0x425A90` | goes to the main menu: the front end's state `main+0x2BBE` = 2, its button `+0x2BBF` and frame `+0x2BC0` = 0, then `0x4288D0` | `SetSubMenuState_MainMenu` (`DebugPipeServer.cpp`) |
| `0x43C350` | empties the table of order templates (end `0x512348` = begin `0x512344`); called once, at `0x491781` in the shutdown `0x4916A0`. `GroundToAirGuard.h` names the store at `0x43C355` | none |
| `0x4B66A0` | counts a frame and returns the frames of the last full second; called at `0x46A01A` | `getFrate` |
| `0x4D8580` | `(block, size)`: reallocates, through `0x4D84A0` | `MEM_ReAlloc` |

#### Hook points and operands

| Address | What is there | TADR |
|---|---|---|
| `0x4140A4` | `VTOL_MobileBuild` (`0x413D80`): just after it created the unit (`0x485F50`) | `unitrotate.cpp` |
| `0x42AC7E` | unit FBI parser: `UNITINFO` was found, before `name` is read. TADR's hook here is commented out; it uses `0x42BF97` | `UnitDefExtensions.cpp` |
| `0x42C3E6` | unit FBI parser: the read of `radardistancejam` | `TenPlayerReplay.cpp` (commented out) |
| `0x42EC9F` | weapon parser: the weapon's ID (`+0x10A`) was just loaded | `HardCodedValue.cpp` |
| `0x43BC57` | epilogue of `0x43BAD0` | `TABugFix.cpp` |
| `0x448421`, `0x448479` | battle room chat: before the line is compared with `+syncerr` (TADR's hook here is commented out), and after it was shown | `BattleroomCommands.cpp` |
| `0x44FA68` | after the raw network receive (`0x4C9840`) | `TABugFix.cpp` |
| `0x44FDB1` | second instruction of `0x44FDB0`, which finds the local player's id | `TenPlayerReplay.cpp` |
| `0x45100A` | the `PlayerInfo` broadcast `0x450F90`: after a player's message is sent | `AutoTeam.cpp` |
| `0x453DB4` | the message pump `0x453D40`: a message arrived, `esi` holds its id field `main+0x4C9` | `TABugFix.cpp` |
| `0x454CA1`, `0x454D3A` | the pump's cases for an alliance request and a team message | `AutoTeam.cpp` |
| `0x45698F` | start positions `0x4568C0`: the test of the fixed-positions option | `StartPositions.cpp` |
| `0x4569DA`, `0x456A45` | the same: a player gets a fixed position; with random ones, the next number is added to the list that is then shuffled. Players get those at `0x456B47` | `StartPositions.cpp` |
| `0x458E8E` | drawing a nanoframe: loads the work left, `+0x104`, to choose its colour | `TeamColorNanolathe.cpp` |
| `0x4669B5` | `0x4669B0`: the minimap picture was just built (`0x466780`) | `HardCodeFunctions.cpp` |
| `0x468AC0` | the pop-up at the bottom `0x4689C0`: there is something to show | `UnicodeSupport.cpp` |
| `0x4739E6` | a nano particle's step `0x4739B0`: near its end, updating the frame in `+0x28` | `TeamColorNanolathe.cpp` |
| `0x49759F` | placing a mission's units `0x497180`: before the test for a network game | `MultiplayerSchemaUnits.cpp` |
| `0x497794` | the same: before a player's commander is created | `MultiplayerSchemaUnits.cpp` |
| `0x49D28B` | a weapon message arrived `0x49D270`: loads `main` to find the weapon | `HardCodedValue.cpp` |
| `0x4B5AB6` | graphics set-up `0x4B5980`: sets `+0x618` and `+0x61C` | `HPIfunc.cpp` |
| `0x4B5B82` | the same: the window procedure's address (`0x4B5CC0`), an operand | `HardCodeFunctions.cpp` |
| `0x4C1749` | end of the text drawing `0x4C14F0` | `HardCodeFunctions.cpp` |
| `0x4CED4B` | operand of `push "stop cdaudio"` | `TABugFix.cpp` |

#### Strings and variables

| Address | What |
|---|---|
| `0x505264`, `0x505274`, `0x505284` | the script names `QueryTertiary`, `QuerySecondary`, `QueryPrimary`, used at `0x43E1E0`, `0x43E240`, `0x43E2E0` |
| `0x505598` | `"FIXEDLOC"`, the fixed start positions button (`0x445FDE`, `0x448674`) |
| `0x512990` | pointer to a 200-byte buffer that the engine itself tags `OLDMAPNAME`: allocated at `0x444EA4`, freed at `0x444D10` |

### Numbers that look like addresses

These turn up in TADR's source but name no place in the exe. They are listed so that nobody looks them up again.

| Number | What it is |
|---|---|
| `0x480000`, `0x490000`, `0x4F0000` | bases of the memory regions `factory_prequeue_native_test.py` sets up |
| `0x405000`, `0x415000`, `0x419000`, `0x455000`, `0x457000` | starts of memory pages whose instruction cache TADR flushes (`Flush(…, 0x1000)`) |
| `0x503801` | an order's state value, in a comment of `TA_MemoryStructures.pas` |
| `0x49ED91` | padding after the function that ends at `0x49ED90`; `ta entry point.txt` lists it as 16 free bytes; there are 15 |

## Functions the map explains under another address

The pages explain these without naming where the function starts, or the Impure Patch explains them in a note that wasn't copied.

| Function or variable | Explained in |
|---|---|
| `0x406780`<br>`Ground_Pickup` | [recorder: The demo recorder's event sites](recorder.md#the-demo-recorders-event-sites-disassembled--measured-2026-09-30) |
| `0x40F2A0`<br>`VTOL_LandIfCan` | [map: The grid stamp's last column and row — 0x47CC30, 0x47CC8B, 0x47CCA3,…](map.md#the-grid-stamps-last-column-and-row--0x47cc30-0x47cc8b-0x47cca3-0x47cca9-disassembled--measured-2026-09-25) |
| `0x40F7D0`<br>`VTOL_Standby` | [units: The unit and player records, byte by byte: the savers, the replay…](units.md#the-unit-and-player-records-byte-by-byte-the-savers-the-replay-layouts-rows-and-what-the-values-carry-disassembled--measured-2026-09-29) |
| `0x422DD0`<br>`FeatureName2ID` | [[Impure GitHub] scenario-format](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/scenario-format.md) |
| `0x425B80` | [sim: The active GUI pointer and the images inventory](sim.md#the-active-gui-pointer-and-the-images-inventory-disassembled--measured-2026-10-04) |
| `0x453640` | [network: A computer seat in a network game: who adds it, who runs it, what…](network.md#a-computer-seat-in-a-network-game-who-adds-it-who-runs-it-what-crosses-the-wire-disassembled-2026-11-11-2026-11-12) |
| `0x456310` | [ui: Owned primary receive frames](ui.md#owned-primary-receive-frames) |
| `0x45B9B0` | [[Impure GitHub] gui-gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md) |
| `0x45BA20` | [[Impure GitHub] gui-gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md) |
| `0x45EAD0` | [sim: A level starts paused after the last one was left through the in-game…](sim.md#a-level-starts-paused-after-the-last-one-was-left-through-the-in-game-menu--the-pause-bit-main0x38a51-cleared-at-0x49842a-disassembled--measured-2026-10-01) |
| `0x46BC70`<br>`Msg_Reminder` | [[Impure GitHub] binary-patches](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/binary-patches.md) |
| `0x483370`<br>`LoadMap_AverageHeightMap` | [[Impure GitHub] terrain-depth](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/terrain-depth.md) |
| `0x499AB0` | [recorder: Driving and rebuilding puppets: pacing, the movement pass's parts,…](recorder.md#driving-and-rebuilding-puppets-pacing-the-movement-passs-parts-the-movers-layer-adoption-and-the-event-senders-disassembled--measured-2026-09-29) |
| `0x4A1450`<br>`GUIGADGET_SetGrayedOut` | [[Impure GitHub] cmdline-options](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/cmdline-options.md) |
| `0x4A32A0` | [[Impure GitHub] gui-gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md) |
| `0x4A3780` | [[Impure GitHub] gui-gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md) |
| `0x4A4170` | [orders: GUI-only writes found by the resource replay fixtures](orders.md#gui-only-writes-found-by-the-resource-replay-fixtures) |
| `0x4A99C0` | [[Impure GitHub] gui-gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md) |
| `0x4B6AF0` | [[Impure GitHub] gui-gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md) |
| `0x4BED70`<br>`DrawAlpha` | [[Impure GitHub] shadows-cloak](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/shadows-cloak.md) |
| `0x4CE910`<br>`TAPauseMusic` | [[Impure GitHub] sim-fixes-evidence](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/sim-fixes-evidence.md) |
| `0x4D8E60`<br>`CrashReport_Writer` | [survey: The recorder's patch sites — tplayx.dll 3.9.2.416](survey.md#the-recorders-patch-sites--tplayxdll-392416-disassembled-2026-09-25) |
| `0x4FB92A` | the end of the exe's code section [MEASURED 2026-12-22, the PE header] |
| `0x4FDB98` | [process: The six sites](process.md#the-six-sites) |
| `0x4FF9E4` | [[Impure GitHub] deep-plugin-abi-and-corpus](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/deep-plugin-abi-and-corpus.md) |
| `0x501310` | the text "Unable to create any more units", pushed at `0x4028FF`, `0x403D70`, `0x405119` and `0x4140B0` [DISASSEMBLED 2026-12-22] |
| `0x5050E8` | [cob: COB on a puppet: getter 75, the writers COB reaches, fresh COB](cob.md#cob-on-a-puppet-getter-75-the-writers-cob-reaches-fresh-cob-disassembled--source-2026-09-29) |
| `0x51F51A` | [orders: GUI-only writes found by the resource replay fixtures](orders.md#gui-only-writes-found-by-the-resource-replay-fixtures) |
| `0x51F51E` | [orders: GUI-only writes found by the resource replay fixtures](orders.md#gui-only-writes-found-by-the-resource-replay-fixtures) |

## Every place TADR uses

`python3 docs/engine-map/engine_map.py find 0x…` shows where TADR's source names an address, and every other place in the same function that it names. It reads the source each time, so it can't go out of date.

> **No shipped recorder is built from `src/Recorder`.** Release zips have two builds: `prebuilt/recorder`, with encryption and from private source, and `src/Recorder416/dist`, from `src/Recorder416`. The seven DLLs in `prebuilt/recorder` contain the addresses of only some of them [MEASURED 2026-12-18, recorder 2026.11.4]:
>
> - **all or most of** `TAMemManipulations`, `InitCode_CoreExePatching`, `TA_MemoryLocations`, `InputHook`, `LOS_AllyPlayer`, `LOS_GUIText`, `LOS_MiniMapUnits`, `LOS_Radar`, `LOS_UpdateTables`, `MultiAILimit`, `PauseLock`, `SpeedHack`, `UnitLimit`, `Colors` and `ErrorLog_ExtraData`;
> - **some of** `LOS_PlayerSeeUnit`, `LOS_extensions`, `COB_extensions`, `TAExceptionsLog`, `TA_FunctionsU` and `TA_MemoryConstants`.
>
> `src/Recorder416` is the source of the feature set the mods use. DLLs built from it contain the same 146 of the addresses named in the two source trees as the shipped ones do [MEASURED 2026-12-25 in the OTA and Escalation DLLs, shipped 2026.12.26]. Units it leaves out with `FeatureSet416`, such as `Builders` and `HealthBarMod`, are in its source only. In its `TA_MemoryConstants.pas`, `0x525BE8` is a comment: the place in the Boneyards exe of the pointer that is at `0x511DE8` in this one [SOURCE].
>
> A site listed for another `.pas` file exists in the source only. To be sure of one, look for its address, as four little-endian bytes, in `prebuilt/recorder` or `src/Recorder416/dist`.

### Bytes the recorder checks for cheats

**Don't patch a byte that `TAMemManipulations.pas:184-241` tests.** The shipped recorder has all 43 of its addresses. It compares each byte with the retail exe's, and reports the player to the others as cheating if one differs [SOURCE; addresses MEASURED in the DLLs 2026-12-18]. For `0x401AC1..0x401AC6` and `0x401AFE..0x401B03` it is the reverse: it reports six `nop`s. None of `tdraw.dll`'s patches touches any of these bytes today.
