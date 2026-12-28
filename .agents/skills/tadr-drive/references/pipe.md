# The debug pipe

TADR's debug pipe is compiled into `tdraw.dll` only with `TADR_DEBUG_PIPE`. A thread of the DLL
serves `\\.\pipe\<name>`, where the name is the environment variable `TADR_PIPE_NAME`, or
`tadr-debug` if it is unset. `tadr-cli launch` sets the name to `tadr-<instance>`. The protocol is one
command line in, one reply line out: `OK …` or `ERR …`.

The same build reads three more variables `tadr-cli launch` sets (`src/DDraw/PipeIsolation.cpp`).
Unset, as in every game the tool did not start, none of them changes anything.

- `TADR_INSTANCE`, on both platforms: the game's window title becomes `<instance> - <title>` once
  TADR has the window (`IDDraw::SetCooperativeLevel`).
- `TADR_REGISTRY_HIVE`, on Windows: the instance's `hkcu.dat`. First in `DllMain`, before any
  reader of the registry in the process, `RegLoadAppKey` loads that file and `RegOverridePredefKey`
  makes it the process's `HKEY_CURRENT_USER`. A file that does not load ends the game with the log
  line `[DebugPipe] registry: HKEY_CURRENT_USER could not be …`; it never falls back to the
  player's registry.
- `TADR_NAME_SUFFIX`, on Windows: `-tadr-<instance>`, appended to the name of every file mapping,
  semaphore, mutex and event that code in the game's folder creates or opens (TA, TADR, the
  recorder, a mod's DLLs); Windows' own DLLs keep their names. Also first in `DllMain`: it hot-patches
  the 22 `Create…`/`Open…` entry points of kernel32 and kernelbase. Each rename is logged as
  `[DebugPipe] names: <name><suffix> (<module>)`. A name the game shares with a process outside its
  folder is suffixed too, so a DirectPlay lobby launch, whose connect data TADR reads from
  `DPLobby-ConnectDataSharedMemory-<pid>`, does not reach an instance. An entry point that cannot be patched ends the
  game with `[DebugPipe] names: … has no hot-patch site`; Wine's kernel32 is one, which is why
  Linux does not set it (each prefix has its own wineserver, and so its own names).

One more is for a test to set before `launch`, which passes its own environment on: with `TADR_PIPE_ENGINE_PATHS=1`
the engine's own scheduler serves the ground units' paths instead of TADR's (`src/DDraw/Pathfinder.cpp`), and
`tdrawlog.txt` says so. It is `src/DDraw/test/path_weave_test.py`'s control.

The pipe takes one client for the game's life, so `launch` also starts a **broker**
(`tadr-cli _broker`, `scripts/tadrdrive/broker.py`), which is that client:

- On Windows it opens the pipe itself. On Linux it cannot open a Windows named pipe, so it runs
  `wine tadrpipe.exe` (the line relay, `src/DebugPipeClient/tadrpipe.cpp`) in the instance's prefix.
- It serves the pipe on a loopback TCP port, written with a token to the instance's `broker.json`.
  A client's first line is the token. Any number of `tadr-cli` commands share the broker, one whole
  line at a time, in the order the lines arrive.
- `tadr-cli pipe <name> <command…>` sends a single raw line and prints the reply.
- A line holds at most 4094 bytes, because the relay reads 4096. The broker refuses a longer
  line rather than letting it reach the game as two commands.

## Where a command runs: the thread rule

Only TA's own thread, the one that owns its window, calls the engine, writes its memory, or walks
a structure the engine changes. Every command declares where it runs, and the queue in
`DebugPipeServer.cpp` (`PostAndWait`, `DrainQueue`) runs it only there:

| where | runs on | when |
|---|---|---|
| Direct | the pipe thread | Nothing of the engine's, a read through `ReadProcessMemory`, or a `PostMessage`. |
| Any | TA's thread | At a frame (`IDDrawSurface::Unlock`, `VoteReject::Tick`), or at the pipe's wake message. While a command waits, the pipe keeps one wake message in TA's queue, so it is handled in every state the message loop runs in (menus, loading, in game). |
| Play | TA's thread | At the in-play frame callback (GameTickHook, 0x4969CB). Refused with `ERR not in a game` outside a game. |

- **The loader.** While a level loads, a second thread writes the main structure (it reallocates
  the feature defs and frees GUI windows), and TA's thread keeps dispatching messages beside it.
  The loader lives inside the engine's state 5 (`State_GUI_CallBack`, main+0x391F1): the state-5
  handler starts it (0x4982CA) and writes state 6 (0x498445) only after the loader's last act. So
  every command that walks or writes engine memory waits while TA's thread reads state 5, or while
  the load's flags (main+0x38D75) read started (bit 0) and not finished (bit 1, the loader's last
  store), which holds whatever state a path that leaves the load early writes. Only
  `hello`, `shield`, `input` and `screen` run during a load. `gui`, `units` and `features` asked
  then answer after it, or time out.
- **Where** is decided again at the drain, from the state there: `units` is Play in a game and
  Any outside one.
- A command's state moves once: the drainer starts it, or a waiter whose bound passed first
  cancels it. A cancelled command never runs (`ERR timeout after N ms: not run`). A started
  one always answers, and its waiter waits up to 10 s more for that answer; only a game thread
  that stops answering gives `ERR timeout …: running, and TA's thread has not answered since`.
- A command that spans several frames (`input`, `scenario_apply`) is a **job**. Its `Step` runs at
  each drain until it answers. The waiter's bound counts from the job's last advance, so a long
  `input` batch that keeps moving is never cut off by its length. A job whose waiter gave up
  answers `ERR ABANDONED: …`; `input` then lets up every key it holds, posted behind the event in
  flight so each up follows its down.
- **A fault in a command** (an access violation, or a C++ exception) is caught at the command:
  it answers `ERR fault 0x<code> at 0x<address> in `<command>``, the log gets the same line,
  and the queue lives on.

## The driving commands (`src/DDraw/PipeDriving.cpp`)

These are what `tadr-cli`'s verbs use.

| command | where | reply |
|---|---|---|
| `hello` | Direct | `OK tadr-pipe 1 <every driving command>` |
| `input <tokens…>` | Any (job) | `OK done N events` once the engine has consumed every event; `ERR ABANDONED: …` after 60 s without progress; `ERR not a token: …` (a token is read whole: `wheel:1,2` is refused); `ERR more than 4096 events` |
| `shield [on\|off]` | Any | `OK on` / `OK off`. Off releases every injected key. The launch sets it from `TADR_PIPE_SHIELD`. |
| `screen` | Any | `OK <w> <h> frame=<n>`: the logical screen, and the presents (`Unlock` calls on TA's thread) so far |
| `gui` | Any | `OK {…}`: the gadget tree (`tadr-cli ui`'s JSON) |
| `units` | Any; Play in game | `OK {…}`: the unit types, plus each player's commander in game |
| `features` | Any | `OK {…}`: the feature types |
| `roster` | Play | `OK {"eye":[x,y],"me":p,"units":[…],"alive":n}` |
| `eye [<x> <y>\|release]` | Any | `OK pinned` / `OK free`. While pinned, the eye and the scroll target are written at every in-play frame, inside TADR's own camera range: from 0 (or the centring the small-map camera gives an undersized axis) to the scroll extent (main+0x1422B/+0x1422F, map size less 32 and 128) less the view. A move rebuilds the frame's visible-unit list (0x48BAE0). |
| `switches [name=0\|1…]` | Any | `OK {"ok":1,"before":b,"after":a,"bits":{…}}`. The read, the change and the write happen in one visit. |
| `write_bytes <hex addr> <hex>` | Any | `OK`, or `ERR unwritable`. At most 64 bytes, into committed writable memory. In a network game it changes this machine's memory only: nothing reaches the other peers. |
| `scenario_apply <wire file>` | Play (job) | `OK {…}`: `tadr-cli scenario apply`'s answer, at the apply. Scheduled creates (a unit's `at=`) run on at later in-play frames, and a later apply cancels those still pending. The file is relative to the game folder; an order's `after=` is refused (`PipeScenario.cpp`, THE OPEN HOLE). |

`input` cannot drive the recorder's hotkeys (`tplayx.dll`'s `WH_KEYBOARD` hook, `src/Recorder/plugins/KeyboardHook.pas`). The hook sees only keyboard messages taken from the queue, and an injected key reaches the window procedure as the pipe's own message. Its modifier tests also read `GetAsyncKeyState` through `tplayx.dll`'s own imports, and `input` patches only the exe's and `tdraw.dll`'s.

## TADR's own commands (`DebugPipeServer.cpp`)

These are the commands TADR's own tests drive. The engine-touching ones are queued as Any.

| command | where | what |
|---|---|---|
| `get_progress` | Direct | `OK <n>`: `DataShare->TAProgress` (3 in game) |
| `dump_bytes <addr> <n>` | Direct | `OK <hex bytes>`, at most 64; `ERR unreadable` |
| `find_unit_idx <objectname>` | Any | the unit def's index, 0 if none |
| `get_unit_ext_string <idx> <key>` | Any | a UnitDefExtensions string |
| `get_rotate_state` | Any | CUnitRotate's state |
| `post_key <vk>` | Direct | Posts WM_KEYDOWN and WM_KEYUP. Untagged, so the shield drops it. |
| `click <x> <y>` | Direct | Posts a click. Untagged, so the shield drops it. |
| `press_key <vk>` | Any | WM_KEYDOWN and WM_KEYUP through TA's window procedure |
| `send_char <ascii>` | Any | WM_CHAR |
| `ta_key_down <vk>` | Any | the engine's key-down handler, called directly |
| `ta_key_press <code>` | Any | the engine's key-press handler, called directly |
| `set_mouse_map_pos <x> <y>` | Any | the engine's mouse map position |
| `set_build_unit <id>` | Any | `BuildUnitID` |
| `inject_slash_key` | Any | `CUnitRotate::Message(VK_OEM_2)` |
| `get_game_time` | Any | `GameRunSec()` |
| `crowd_paths [0\|1]` | Any | Crowd costs for the ground units' paths (`src/DDraw/Pathfinder.h`, `PathCrowd.h`), turned off or on if asked; then `on=`, the paths booked and what the maps hold, 0 when every path has been given back. The player's key is Ctrl+F12. Not there with `FAST_PATHFINDER_ENABLE` 0. |
| `set_game_time <v>` | Any | the GameTimeSec global |
| `setup_player <slot> <dpid> <name>` | Any | a player slot, for the vote tests |
| `clear_player <slot>` | Any | |
| `set_local <slot>` | Any | the local player |
| `set_progress <n>` | Any | `TAProgress` |
| `set_ally <a> <b> <0\|1>` | Any | the alliance flag, symmetrically |
| `set_last_msg_ts <slot> <t>` | Any | a player's last message time |
| `dump_player_state <slot>` | Any | the dropout fields |
| `force_dropout_check` | Any | VoteReject's gap logic, once |
| `suppress_broadcast <0\|1>` | Any | |
| `inject_propose <from> <target> <mask>` | Any | |
| `inject_yes <from> <target>` | Any | |
| `inject_no <from> <target>` | Any | |
| `local_yes <target>` | Any | |
| `local_no <target>` | Any | |
| `expire_vote <target>` | Any | |
| `reset_votes` | Any | |
| `dump_votes` | Any | JSON |
| `exit_game` | Any | `ExitProcess(0)` after each module's `Shutdown()`. No reply comes. |
| `mash_s` | Any | Five S presses through the engine's key handler 0x4C1D50, 400 ms apart: it holds TA's thread for 2 s. |
| `drive_to_game [s]` | Any | Starts a thread of its own that presses S through 0x4C1D50 until TAProgress is in game. That thread calls the engine beside TA's, so use `tadr-cli skirmish` instead. |

How to build the pipe DLL: `references/building.md`.
