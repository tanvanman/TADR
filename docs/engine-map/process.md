# Process, threads, files and registry

Start-up, the crash filter, the threads and the load flags, DirectDraw, the archives, the registry, sound and the movie player.

*This page was copied from the [Impure Patch](README.md#where-it-came-from-the-impure-patch), like nearly all of the [engine map](README.md). "We", "this project", "the recorder", "the wiki" and names like `tagpu` or `tacli` are [that project's, not TADR's](README.md#how-to-read-an-entry). A function's entry is the section whose heading names it; the [address index](address-index.md) lists them.*

<!-- contents -->
<details>
<summary><b>Contents</b></summary>

  - [TA's crash filter — `0x4DA1D0`, `0x4DA2A0` [DISASSEMBLED + MEASURED 2026-09-27]](#tas-crash-filter--0x4da1d0-0x4da2a0-disassembled--measured-2026-09-27)
  - [TA's single-instance test — `0x49E877..0x49E8AB` [DISASSEMBLED + MEASURED 2026-09-27]](#tas-single-instance-test--0x49e8770x49e8ab-disassembled--measured-2026-09-27)
  - [WinMain's exit with code 0 before a window — `0x49E977..0x49E98C`, `0x4B5BDA..0x4B5CA2` [DISASSEMBLED + MEASURED 2026-11-12]](#winmains-exit-with-code-0-before-a-window--0x49e9770x49e98c-0x4b5bda0x4b5ca2-disassembled--measured-2026-11-12)
  - [The engine's mouse thread `0x4C2990`, and TotalA's other threads during play [DISASSEMBLED + MEASURED 2026-10-01]](#the-engines-mouse-thread-0x4c2990-and-totalas-other-threads-during-play-disassembled--measured-2026-10-01)
  - [The x87 control word, and the CRT's `_ctrlfp` `0x4EC4C0` [DISASSEMBLED 2026-11-21; MEASURED 2026-11-21]](#the-x87-control-word-and-the-crts-_ctrlfp-0x4ec4c0-disassembled-2026-11-21-measured-2026-11-21)
  - [The in-play publish point, the loader thread and the load flags `main+0x38D75` [VERIFIED by disassembly 2026-09-12; the order MEASURED the same day]](#the-in-play-publish-point-the-loader-thread-and-the-load-flags-main0x38d75-verified-by-disassembly-2026-09-12-the-order-measured-the-same-day)
  - [What the frame packet's publisher copies, per in-play draw [VERIFIED 2026-09-12, landing 3]](#what-the-frame-packets-publisher-copies-per-in-play-draw-verified-2026-09-12-landing-3)
  - [The sound object and its table of 32 playing sounds — `*(main+0x10)` [DISASSEMBLED 2026-09-23; MEASURED 2026-09-23]](#the-sound-object-and-its-table-of-32-playing-sounds--main0x10-disassembled-2026-09-23-measured-2026-09-23)
  - [The unit replies, the named sounds and the player's sound settings [DISASSEMBLED 2026-10-28]](#the-unit-replies-the-named-sounds-and-the-players-sound-settings-disassembled-2026-10-28)
  - [Where the engine looks for archives [VERIFIED 2026-09-09]](#where-the-engine-looks-for-archives-verified-2026-09-09)
  - [How the engine resolves a path, a unit's files and a model's textures: the rules the wiki's asset loader repeats [DISASSEMBLED 2026-10-26, MEASURED on retail]](#how-the-engine-resolves-a-path-a-units-files-and-a-models-textures-the-rules-the-wikis-asset-loader-repeats-disassembled-2026-10-26-measured-on-retail)
  - [DirectDraw recreation and the borderless handoff [DISASSEMBLED + MEASURED 2026-10-04]](#directdraw-recreation-and-the-borderless-handoff-disassembled--measured-2026-10-04)
- [The movie player — mapped by us [DISASSEMBLED + MEASURED 2026-09-26]](#the-movie-player--mapped-by-us-disassembled--measured-2026-09-26)
  - [`0x4B5330` — the display-mode callback, and why `max_resolutions` is bounded [DISASSEMBLED 2026-09-24]](#0x4b5330--the-display-mode-callback-and-why-max_resolutions-is-bounded-disassembled-2026-09-24)
- [The registry — every call site, key and value — mapped by us [DISASSEMBLED + MEASURED 2026-09-25]](#the-registry--every-call-site-key-and-value--mapped-by-us-disassembled--measured-2026-09-25)
  - [The imports, and every call through them](#the-imports-and-every-call-through-them)
  - [The six sites](#the-six-sites)
  - [What the game reads and writes [MEASURED 2026-09-25]](#what-the-game-reads-and-writes-measured-2026-09-25)
  - [Outside TotalA.exe's own code](#outside-totalaexes-own-code)
- [The sites a Patch Loader's named keys write — mapped by us [DISASSEMBLED 2026-11-05]](#the-sites-a-patch-loaders-named-keys-write--mapped-by-us-disassembled-2026-11-05)

</details>
<!-- /contents -->

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`, the `TAdynmemStruct`.

### TA's crash filter — `0x4DA1D0`, `0x4DA2A0` [DISASSEMBLED + MEASURED 2026-09-27]

**`0x4DA1D0(flags)`**, cdecl, sets up crash reporting once (the latch `0x5289CC`). It reads the
command line's `-debughelper` (`0x4D9F60` with the text at `0x50D1A8`, then `=%d`), and then, by
bit:

- bit 2 clear: `SetUnhandledExceptionFilter(0x4DA2A0)` at `0x4DA247` (the IAT slot `0x4FC1AC`).
  The previous filter it returns is **discarded**.
- bit 4 clear: `0x4DF160`.
- bit 8 clear: more setup from `0x4DA266` on, not traced.

Its one live caller is WinMain, `0x49E83C`, with flags 8, just before it installs the
out-of-memory handler above (`0x49E849`). The other call site, `0x4DA3E0` (flags 0), has no
callers: no call, no jump and no pointer to it anywhere in the image.

**`0x4DA2A0`**, the top-level filter, stdcall on the `EXCEPTION_POINTERS*`: it returns
`0x4D8E60(e, "Global Exception Handler")` (the text at `0x50D2D0`) and calls no earlier filter,
because none was kept. `0x4D8E60` is the crash report: an `0x143F0`-byte frame, and a re-entry
latch at `0x5289C0`, so a fault inside the report answers 0 (`EXCEPTION_CONTINUE_SEARCH`) at
once. Its other callers are `0x49E6BF` (inside `0x49E680`, the out-of-memory handler's register
dump), `0x4CBABD` and `0x4D9C07`.

**The C runtime's pair.** `0x4F2240` installs `0x4F21E0` and keeps the previous filter at
`0x52A428`; `0x4F2260` puts that one back. Neither has a direct caller: the only references are
the pointers at `0x50105C` and `0x50107C`, in two null-bounded tables of function pointers in
`.data` — the runtime's start-up and exit lists [INFERRED]. So the runtime's filter is in place
before WinMain and is replaced, unchained, by `0x4DA2A0`.

**What this means for us** ([[Impure GitHub] gpu-status](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gpu-status.md) §2.102): a filter installed after
WinMain sees an exception first and must pass on what is not its own; `tagpu_restore_guard.c`'s
is installed at the restorer's first bring-up and logs `004DA2A0` as the filter it passes to
(MEASURED on the reference setup).

### TA's single-instance test — `0x49E877..0x49E8AB` [DISASSEMBLED + MEASURED 2026-09-27]

In WinMain, right after the crash-reporting setup above: `OpenSemaphoreA(0x1F0003
SEMAPHORE_ALL_ACCESS, FALSE, name)` at `0x49E885` (the IAT slot `0x4FC0AC`, KERNEL32's seventh
thunk from `0x4FC094`), the name through the pointer at `0x50971C`, which holds `0x507A58`,
`"Total Annihilation"`. A non-NULL handle means another TotalA.exe runs, and WinMain returns −1
at once (`0x49E88F`), with no message. Otherwise `CreateSemaphoreA(NULL, 1, 1, name)` at
`0x49E8AB` (the slot `0x4FC0B0`) creates it, and the process holds it until it ends.

**What this means for us**: a process that starts TotalA.exe again, as the restorer's crash
relaunch does ([[Impure GitHub] compute-restorer](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/compute-restorer.md)), must not let the new process reach
`0x49E885` while the old one still holds the semaphore, or the relaunch silently exits.
`tagpu_rguard_attach` waits for the old process at `DLL_PROCESS_ATTACH`, which runs before WinMain:
a terminating process's handles are closed before its process object is signalled, so once the
wait returns the semaphore is gone. MEASURED: on the reference setup the relaunch has logged
both that it waited and, on another run, that the old process had already ended, and came up
each time; on the Windows test setup it came up.

Under Wine the name lives in the prefix's wineserver, which can hold it after the process's
leader thread is gone, so `tacli launch` ends that server (`wineserver -k`, then `-w`) before
starting a game ([[Impure GitHub] tacli-design](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tacli-design.md), *A launch ends the prefix's wineserver
first*). MEASURED 2026-10-09: with another process holding the semaphore, `wine TotalA.exe`
exits with code 255, the −1 above.

### WinMain's exit with code 0 before a window — `0x49E977..0x49E98C`, `0x4B5BDA..0x4B5CA2` [DISASSEMBLED + MEASURED 2026-11-12]

WinMain returns 0 at `0x49E980` when the graphics init `0x4B5980` (called at `0x49E977`) answers
0. The init answers 0 from one place, `0x4B5C44..0x4B5CA2`, reached when `RegisterClassA`
(`0x4B5BDA`, IAT `0x4FC338`) or `CreateWindowExA` (`0x4B5C0F`, IAT `0x4FC334`) fails, or when the
DirectDraw setup `0x4B5510` (called at `0x4B5C3B`; its `DirectDrawCreate` thunk call at
`0x4B55FB`) does: it frees through `0x4B4FF0`, shows `MessageBoxA` (`0x4B5C89`) with
`"Error:  Environment Initialization Failed!\nCheck your DirectX setup"` (`0x509E68`), destroys
the window (`0x4B5C93`) and returns 0. Before `0x4B5510`, a created window is shown and updated
(`0x4B5C21`, `0x4B5C2B`). So a run whose DLL log has no `takeover:` line (the DLL logs it at
DirectDrawCreate) failed at the class or the window. MEASURED under Wine: a launch whose X
connection the server dropped printed `nodrv_CreateWindow ... no driver could be loaded`, its box
could not open either, and the process exited with code 0 within a second
([[Impure GitHub] tacli-design](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tacli-design.md), *Exit code 0 is the display, not the semaphore*).

### The engine's mouse thread `0x4C2990`, and TotalA's other threads during play [DISASSEMBLED + MEASURED 2026-10-01]

Found while the demo recorder's dumps were checked: 2 of 16 stock-fixture dumps summed bytes that
differed from the file, because the dump wrote a buffer and then read it again for its CRC while
another thread wrote some of its bytes (the slice note's *S3b, verified and measured*). This is
that thread, and the inventory that shows it is the only one. Each "no caller" below is a byte scan
of the whole image for rel32 calls and jumps to the address and for the address as a stored dword.

**The mouse thread runs from the graphics init to the process's exit.** WinMain `0x49E830` builds the
graphics globals' `+0x202` word with `or ah,2` at `0x49E936`, unconditionally, and calls the graphics
init `0x4B5980` once (`0x49E977`) with the globals block `0x51F320`, a static in `.data` (`push
0x51F320` at `0x49E8ED`), which it stores in `0x51FBD0` (`0x4B5990`; MEASURED: the dumps' `.data`
holds `0x51F320` there). The init turns that bit into the mode argument of the cursor init
`0x4C2BD0` (`0x4B5A3A..0x4B5A67`), whose mode-1 branch starts `0x4C2990` through `0x4B6B20` at
`0x4C2C91` and sets `+0x1CE` = 1 (`0x4C2CA0`). Nothing stops it: the stop routine `0x4C2AC0` (it sets
`+0x1D6` and waits) and the restart `0x4C2A80` have no caller and no stored address.

**Its loop, `0x4C2990..0x4C2A74`**: `SetThreadPriority(GetCurrentThread(), 2)`, THREAD_PRIORITY_HIGHEST
(`0x4C2990..0x4C2999`); then each iteration takes the deadline `GetTickCount() + 0x21`
(`0x4C29C1..0x4C29C5`, IAT `0x4FC0DC`), acquires the tagged lock `0x52A4E8` with the tag `'MOUS'`
(`InterlockedExchange`, IAT `0x4FC174`, `0x4C29BB`, `0x4C29D3`; the protocol is *The tagged lock at
`0x52A4E8`* above) and stores the owner tag `0x52A4EC` (`0x4C29F2`), draws the cursor when `+0x1B2`
is non-zero (`0x4C2A02..0x4C2A0D`), releases unless it already held the lock (tag 0 at `0x4C2A1C`,
`InterlockedExchange(0x52A4E8, 0)` at `0x4C2A22`, `SetEvent([0x52A4F0])` through IAT `0x4FC170`), and
sleeps to the deadline, at least 1 ms (`0x4C2A31..0x4C2A4A`, `Sleep` at IAT `0x4FC0E0`) — **about
every 33 ms**, while `+0x1D6` is 0 (`0x4C2A50..0x4C2A5C`).

**Its draw `0x4C25E0(globals)`**, under the lock, returns early when `+0x1D2` is 0 (`0x4C25E8`) or
when the context acquire `0x4C5FF0` answers 0 (`0x4C25FB`; with GDI mode `+0x44` it copies `+0x50`,
otherwise it locks the primary surface `[+0x88]` through the DirectDraw vtable's `+0x64`). Past them
it stores four `.data` words of the globals block: the cursor's position from `GetCursorPos`,
`+0x196`/`+0x19A` = `0x51F4B6`/`0x51F4BA` (`0x4C2624`, `0x4C262A`), and its drawn position, the
position less the hotspot, `+0x1B6`/`+0x1BA` = `0x51F4D6`/`0x51F4DA` (`0x4C284C`, `0x4C2852`). The
game thread writes the same two pairs (WM_MOUSEMOVE; the flip's cursor draw `0x4C67C0`). MEASURED in
all 403 saved dumps that carry `.data`: `+0x1CE` = 1, `+0x1D2` = 1 and `+0x1B2` ≠ 0, so the draw runs
in play. Its closure over direct calls (17 functions) names no address of the main block, the explored
map or the sight counters, and its only absolute `.data` stores are the two tag writes; the
back-buffer lock's stores in `0x4C5E70`/`0x4C5FA0` are reached only for a NULL context, which the
mouse thread never passes.

**What it writes during play, then**: the lock word `0x52A4E8` and its owner tag `0x52A4EC`, each twice
an iteration (`'MOUS'` and 0), and the cursor's two positions when the pointer moves. MEASURED: each
of the two dumps whose sum differed from its file sums right with those 8 lock bytes in the lock's
other state and nothing else changed (one held `'MOUS','MOUS'`, the other `0,0`), and the lock was
held in the file image of 1 of 416 dumps. None of these bytes is recorded (`replay-globals.tsv` names
them under what it leaves out), so two dumps of one GameTime can differ there.

**`.data` around the locks.** `0x52A4E8..0x52A4FF` holds two tagged locks: the first (word
`0x52A4E8`, tag `0x52A4EC`, event `0x52A4F0`), which the mouse thread takes and so does game-thread
code, among it the flip `0x4C63A0`, `0x4B5510`, `0x4BA200`, the cursor-sprite setter `0x4C2B20` and
`0x4CBAB0`,
and a second (tag `0x52A4F4`, event `0x52A4F8`, word `0x52A4FC`) used only by `0x4D0F60` and
`0x4D1480`. The two events are the only `CreateEventA` sites (`0x4C22C3`, `0x4D0A03`). Around them,
`0x52A41C..0x52A4E0` and `0x52A508..` are read by C runtime functions, and `0x52A4E4` and
`0x52A500..0x52A505` are static-initialisation guards (`0x463BA0`, `0x4E4140`).

**TotalA's other threads.** `CreateThread` has three call sites (`0x4DA27A`, `0x4E616E`, `0x4E780C`;
*Thread creation* above):

- **The debug helper's message pump `0x4DA2C0` never starts.** WinMain calls its init `0x4DA1D0` with
  flag 8 (`push 0x8` at `0x49E83A`), which skips the `CreateThread` at `0x4DA27A`; the init's other
  caller, `0x4DA3E5` in `0x4DA3E0`, is itself never referenced.
- **`_threadstartex` `0x4E61A0` serves one thread**, the DirectPlay lobby join `0x451770`, started from
  `0x4516F5` (`_beginthreadex` `0x4E6120`) by `0x451640`, which waits for it up to 40 s. It writes the
  network object at `main+0x14` (`0x4C9A70`'s stores), during a lobby-launched join only, before any
  level [INFERRED: after the 40 s time-out it can still be inside DirectPlay].
- **The `_beginthread` wrapper `0x4E77D0`** (through `0x4B6B20`) starts the loader (`0x4982CA`) and
  the mouse thread (`0x4C2C91`; and the restart's `0x4C2A9A`, never run). The loader's body ends with
  `0x497C62` and its thread with `_endthread` `0x4E7900`, which frees the thread's CRT block under the
  heap lock and calls `ExitThread`: once per load, not during play. (*The in-play publish point*
  below measured the loader thread alive at four teardowns; the disassembly shows no path that keeps
  it alive past `0x497C6C`, so that was a later load's loader or one still between there and
  `ExitThread` [INFERRED; not re-measured].)
- **The C runtime's heap lock** is lock 9, the critical section `0x529FC8` through `_locktable`
  `0x50DF60`, taken by `malloc`/`free`/`calloc` (`0x4E8890`, `0x4E8820`, `0x4E8EA0`); in play no thread
  but the game thread calls them (the mouse thread's closure holds no CRT function, and Impure's
  threads use their own C runtime).
- **Two more of its functions** [DISASSEMBLED 2026-12-21], both cdecl: `isspace` `0x4E4CF0`, bit
  `0x08` of the ctype table `[0x50E020]`, or `_isctype` `0x4EAFA0` when `MB_CUR_MAX` `[0x50E22C]` is
  over 1 (13 callers); and `sscanf` `0x4E6680`, a string read through `_input` `0x4EF910`
  (22 callers, among them `0x487CD1..0x48823B` [INFERRED: a mission unit's orders] and the
  objectives' readers `0x48E2CC`, `0x48E38A`, `0x48E496`, `0x48E57F`).
- **`fread` and `fseek`** [DISASSEMBLED 2026-12-21], cdecl, each the stream's lock (`0x4EAD00`)
  around the unlocked call and the unlock (`0x4EAD70`): `fread(out, size, count, stream)` `0x4E5BC0`
  calls `0x4E5C00`, which multiplies size by count (12 callers, the list load `0x44B140` and the
  archive read `0x4BB902` among them); `fseek(stream, offset, origin)` `0x4E7530` calls
  `0x4E7570`, which refuses an origin other than 0, 1 or 2 and clears the end-of-file flag
  (`0x4E758F`; 16 callers). The archives' `FILE*` is TADR's `Stream` in `ArchiveGuard.cpp`, its
  handle at `+0x10`.
- **Callbacks** handed out: the DirectPlay enumerations (lobby only, synchronous), `EnumWindows`, the
  window procedure (the window's thread, the game thread), the crash filter `0x4DA2A0`, and two
  `SetTimer`s with a NULL TIMERPROC in the debug helper's never-made window; `signal()` `0x4E68C0`,
  which would install a console handler, has no caller. Nothing is handed to DirectSound or winmm.

**Impure code that runs on the mouse thread** (SRC): `fake_GetCursorPos` (`winapi_hooks.c`), the
primary surface's Lock and Unlock (`ddsurface.c`; their critical section is the render thread's too,
so the thread's hold can wait for the renderer [INFERRED]), and the two observers chained on the sprite
blit `0x4B7F90` — `tagpu_fxown.c`'s leaf detour, which reads a DLL byte, and the UI census, which returns
at once off the game thread (`on_game_thread()`). None stores into engine memory.

**So during play no thread but the game thread writes the main block, the explored map or the sight
counters** (DISASSEMBLED inventory; MEASURED by the two sums, in which nothing else had changed).
**Not established**: how long the mouse thread holds its lock per iteration; what Wine's own
DirectPlay and DirectSound threads write [INFERRED: nothing of TotalA's, which hands them no buffer of
its images].

### The x87 control word, and the CRT's `_ctrlfp` `0x4EC4C0` [DISASSEMBLED 2026-11-21; MEASURED 2026-11-21]

**The word play runs under is the CRT's, set once.** The CRT's start calls `0x4EA5B0`
(`0x4E432F`), which is `_controlfp(0x10000, 0x30000)` (`_PC_53`, `_MCW_PC`; the public `_controlfp`
is `0x4E8CE0`), then `fnclex` (`0x4E4334`). The engine's own code holds no `fldcw`, `fnstcw` or
`fninit` (the one match below `0x4E0000`, `0x40425C`, is a jump table read as code); its other
`_controlfp` calls change only the invalid and zero-divide masks (`0x18`): three around what looks
like a DirectSound buffer's creation (`0x4CF3F3`, `0x4CF401`, `0x4CF423`) [INFERRED], and the
`-fpufussy` switch's two (`0x4DF1B1` unmasks them when the byte `0x5292BC` is set, `0x4DF1BC` masks
them). `_ftol` `0x4E43A0` switches to truncation only around its `fistp`. MEASURED: `0x027F` at
Impure's attach, and on the game thread at every call of the rotator in the 13.5k battle up to its last summary: of the first
268 435 456 (2^28) calls, 163 405 054 of angle 0 and the other 105 030 402 all under the word the table was built under.

**`0x4EC4C0` is the CRT's internal `_ctrlfp(new, mask)`**: `fstcw`, merge, `fldcw`, return the old
word. Its 23 call sites are all in the CRT: `floor` `0x4E5050` (`0x173F`, round down, read from
`0x50DED0`; `0x4E5061`, `0x4E50B7`, `0x4E5116`), `_hypothlp` `0x4FB480` (`0x133F`; `0x4FB491`,
`0x4FB545`, `0x4FB695`, `0x4FB766`, [cob](cob.md), `0x4FB440`), `_logb` `0x4F5B60`, `_nextafter`
`0x4F5C80` and `ldexp` `0x4F9420` (each `0x133F`; nothing calls, jumps to or stores a pointer to the
first two, and `ldexp`'s one caller is `_scalb` `0x4F5B40`, which nothing reaches), and the error paths that restore a saved word: `_handle_qnan1` (`0x4EB853`),
`_handle_qnan2` (`0x4EB8C3`), `_except1` (`0x4EB98A`), `_except2` (`0x4EBA77`), `_umatherr`
(`0x4EC15B`, `0x4EC190`) and `_87except` `0x4F59C0` (`0x4F5A56`). The names are MSVC's [INFERRED
from the code's shape].

**Nothing in the engine reads a sticky exception flag for a value.** Of the exe's 314 status-word
reads, 282 test condition codes (`test ah`/`sahf`); the rest test the stack top (`and eax,0x3800`,
`0x4F521D..0x4F53D9`), C0 (`0x4F558A`, `0x4F5842`), `fprem`'s condition codes (`and eax,0x4300`,
`0x4F561B`, `0x4F58D3`), the precision flag at the `_CI*` exits (`0x4ECA4B`, `0x4ECAA4`), which
chooses the report path and not the result, and `_statfp` `0x4EC490`, read only by the CRT's
exception record (`0x4EBB8B`); `_statusfp` `0x4E8C60` has no caller. This is what lets a replacement
that skips an instruction (an `fsincos`, the report path) leave other flags than the engine's.

### The in-play publish point, the loader thread and the load flags `main+0x38D75` [VERIFIED by disassembly 2026-09-12; the order MEASURED the same day]

[This project — `objdump -d -M intel` of the pristine build for every reference to
`main+0x38D75`, the thread creation at `0x4982CA`, the import thunks it reaches and the function
boundaries; the ORDER measured live by the log lines of the frame packet's publisher
(`tagpu_packet_pub.c`, landing 1 of the [[Impure GitHub] frame packet exchange](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/frame-packet-exchange.html)),
`200v200` at 1920×1080.]

**The image, for the build rule's address ranges** (`objdump -h` of the pristine exe, 2026-09-12):
`.text` at `0x401000` (size `0xFA92A`), `.rdata` at `0x4FC000`, `.data` at `0x501000` (file size
`0x10A00`, its bss extending to the `.tls` at `0x52C000` — which is where `0x511DE8` the main pointer,
`0x511DF0..0x511F80` stock's 100 flying-piece slots (unused under the raised limits, which move them into the DLL), `0x512344` the order descriptors, `0x51FBD0`
the graphics globals and `0x5289A4` the allocator's flag byte live), `.rsrc` at `0x52D000`. So an
engine virtual address is `0x4xxxxx` or `0x5[0-2]xxxx`, which is what `tools/thread-split-check.sh`
looks for.

**One call of `DrawGameScreen 0x468CF0` is the played frame, and its return address names it.**
The four call sites are in the sweep-order table above; only `0x4969CD` — inside the in-game
frame callback `0x496790`, `push ebx; push ebx` with `ebx = 1`, i.e. `DrawGameScreen(1, 1)` —
is the played path, and the address the call pushes, **`0x4969D2`**, is what the publisher gates
every action on. That gate excludes the shell (no call), the movie recorder (`0x4962C2`), the
screenshot function `0x495A30` and, the reason it is a correctness gate and not a filter, every
frame drawn while a level is loading (below). Two facts about `0x495A30` *[name INFERRED from
its loop]*: it is one function, `0x495A30..0x495E7E` (`ret 0x18`), with one caller, `0x417738`,
and it holds both `0x495C76` (`DrawGameScreen(1, 0)` in its loop, after `0x41C4C0` and the
HotUnits cull `0x48BAE0`) and `0x495E66` (`DrawGameScreen(1, 1)`, once, at the end); it never
calls the flip itself. The scenario applier's tick stub lands its `jmp` AT `0x4969D2` while a
scenario is being applied (`tagpu_scenario.c`, stolen `A1 E8 1D 51 00`): that changes the bytes
there, not the return address the call pushed, so the gate holds with it installed.

**A paused frame still reaches `0x4969D2`** [DISASSEMBLED 2026-09-28; MEASURED 2026-09-29: the
demo-recorder probe rebuilt 838 units there on a paused frame, *Driving and rebuilding puppets*,
above]. In `0x496790` the pause tests skip only the tick: the single-player test at
`0x496920..0x496926` (`IsGamePaused`, `main+0x38A51`) jumps over the tick calls `0x495230` and
`0x495490` to `0x496969`, and the network branch's test of the same byte at `0x4968AA..0x4968B0`
also lands at `0x496969`. Every path from there reaches `0x4969CB` and the draw call `0x4969CD`, so
the scenario applier's stub runs on paused frames too, and applies there: MEASURED 2026-10-09,
`resource-mex` launched under a test launch's hold applied its 8 units on frames held at
GameTime 1, which stayed 1. Its watchdog's message names the menus and the mission-end screen
only.

**What follows the draw call `0x4969CD`** [DISASSEMBLED 2026-11-13], which NO DRAW's skippable stub
there rests on (`tagpu_nodraw.c`, THE SITES): the two arguments are `push ebx; push ebx` at
`0x4969CB`, and after the call nothing reads EAX, ECX, EDX or a flag before writing it: `0x4969D2`
reloads EAX (`mov eax,[0x511DE8]`), `0x4969DD` calls `0x4B6560`, an import thunk that reads no
register, `0x4969E4` and `0x4969E7` write EDX and ECX, and the `sub` at `0x4969E9` sets the flags.
So a stdcall function of two arguments that keeps EBX, ESI, EDI and EBP may stand in for the draw.

**THE SHELL HAS NO DRAWGAMESCREEN CALL, SO IT HAS NO RETURN ADDRESS TO GATE ON — and the flip
cannot stand in for one [VERIFIED 2026-09-13].** `tagpu_gui_hook` already observes `0x4C63A0`
with an `after` (it hijacks the return to close its census), and `tagpu_detour_observe` refuses
to chain onto a stub that hijacks (tagpu_detour.h, THE CHAIN RULE) — nor can the packet's
observer be installed first, because `tagpu_gui_init` runs before `tagpu_packet_pub_init` in
`dllmain.c`. The shell's publish point is therefore the cursor draw the flip makes, `0x4C67C0`
(above): unowned, once per present, and the only thing there that writes the rect the GL UI
layer needs. **The gate that makes it the shell's and not the game's is TWO tests —
`s_retDepth == 0` AND `!s_levelOpen`** (landing 6). The first is necessary because the cursor
draw runs inside `DrawGameScreen`, so on an in-play frame the observer's own hijack of that
call is on the stack. It is not sufficient, and this note asserted it alone until the
2026-09-14 review: **`s_retDepth == 0` is not the complement of the in-play gate**, because
`DrawGameScreen 0x468CF0` has **four** callers — `0x495C76`, `0x495E66`, `0x4962C2` and the
in-play `0x4969CD` — so three of them return somewhere other than `0x4969D2`. Taking `0x495E66`
(`6a 01 / 6a 01 / e8 85 2e fd ff`) as the example
whose return address is `0x495E6B`, not the in-play `0x4969D2` the observer counts — a
screenshot draw is in-play with `s_retDepth` at 0. `!s_levelOpen` — this module's own "a level
is being played", set at the level's first in-play publish and cleared at the teardown — is
what actually keeps the channel out of a level. `tagpu_packet_pub.c` carries the argument under the
comment *"THE GATE IS TWO TESTS, AND NEITHER IS A DELAY"*, immediately above
`before_cursor`; the tests themselves are that function's first two early returns,
`if (s_retDepth != 0) return 0;` and `if (s_levelOpen) return 0;`. (Cited by
anchor rather than by line: the line numbers this note carried were already
stale one commit after they were written, which is what citing a moving file by
line number always costs.)

**The commands, applied in `before` [landing 2, 2026-09-12].** The same observer's `before`, on
the same in-play gate, is where every engine word the zoom used to write from the render thread
is written now, on the game thread. **The ordering it rests on, verified by disassembly of the
frame callback `0x496790`:** the stepper `0x41CA10` is called at `0x495599` inside `0x495490`,
which the callback calls at `0x49680C` and `0x49693E`, and the scroll poll `0x41CE90` at
`0x496976` — every one of those call sites precedes the draw call at `0x4969CD`, and the
HotUnits cull `0x48BAE0` at `0x49697B` does too. None of them is guaranteed to RUN on a given
frame: `0x496918` (`test [main+0x37EBE],1`, set at `0x45D002` when an in-game GUI screen is
pushed) and `0x49696F` jump straight to `0x49697B`, skipping both the stepper's function and
the poll, and `0x4968B0`/`0x496926`/`0x49693A` skip `0x495490` when the sim is paused or
`[main+0x38A3B]` is 0. So the property the apply actually needs is the other one: **no
instruction in `DrawGameScreen` `0x468CF0..0x46A200` stores to the eye** — all nine references
to `main+0x1431F`/`+0x14323` inside it are loads, the first at `0x468DD9`, ~0xE9 bytes in, past
only `0x4C69A0`, `0x4C2470`, `0x4C6B10`, `0x483FA0` and `0x418310` — so nothing moves the camera
between the apply at the function's entry and the draw's reads, whichever of the engine's own
writers ran that frame, and the frame, its fog rebuild at `0x4848E0`/`0x469D8E` and its minimap
box all see the commanded camera. *[The first draft of this paragraph said the stepper and the
poll "have run for this frame"; the landing review found the skip paths.]* One consequence,
named: the HotUnits cull at `0x49697B` runs before the apply, so on the one draw that applies a
wheel delta the engine's HotUnits list was culled for the pre-delta eye. Everything that list
feeds — the engine's own unit, bar and selection draws — is replaced by passes that gather from
the unit array or the packet, so the skew has no reader of ours; it is the same one-draw skew an
edge scroll applied after the cull would have. The render thread posts
one record per present through a second instance of the packet's own mailbox (latest wins; the
anchor's delta is a cumulative sum, so an overwritten record loses nothing), and
`tagpu_zoom_apply` / `tagpu_vpwide_apply` take the latest one. What they write, and where:

| field | written by the apply | how |
|---|---|---|
| `main+0x1431F`/`+0x14323` (eye) and `+0x14327`/`+0x1432B` (scroll target) | the cursor anchor's delta (`cum − applied`, consumed once), the scenario camera handed over by `tagpu_zoom_place_eye`, the drawing board's jumps handed over by `tagpu_zoom_jump_eye` (the same, with the unit follow released where the apply writes the eye), the replay's Follow or Jump handed over by `tagpu_zoom_follow` from the replay's frame visit before the draw call `0x4969CD` (since 4c-2, 2026-10-06), the `tagpu_eye.txt` hold, and the camera range's walk-home after a zoom-out | always the pair together, then `clamp_pair` into the range at the commanded level (`zoom_eye_range`). A Follow ends when the target at the apply's entry is not where its last write left it: every player camera move writes the target and nothing else between two applies does (`0x41C3C0` clamps only the eye; the stepper writes the target only from a followed unit, object or remembered position, released on the epoch's first write). Where no apply runs (GDI) `tagpu_zoom_follow` writes the pair itself, at the frame visit, with the same comparison |
| `main+0x1434B`, `+0x142F7`, `+0x142F3` (the follow) | zeroed on the draw that applies a NON-ZERO delta from a gesture that wants the camera, and on the first write of a replay Follow or Jump epoch | the three stores of `0x41C390`, same order, same thread |
| `main+0x142CB` (the minimap view rect) | recomputed through `0x466B70` after any eye the apply moved | the engine's own wrapper, scaled by 1/z as the two redirected sites inside `0x41C3C0` are |
| `main+0x142F1` bit 1 (DrawMinimap's dirty flag) | **set** after any eye the apply moved | the `orb $2` every engine eye writer makes before its `0x41C3C0` call (`0x41C598`, `0x41D04D`, …); safe here because it is the game thread, the one `0x466B16` clears it on |
| `main+0x14281` bit 3 (the screen fog grid is current) | **cleared** after any eye the apply moved | the same clear `0x41CB6B` makes; safe here because it is the game thread (the row on this bit in the camera module) |
| `main+0x37E27..0x37E33` (the viewport rect L, T, R, B) | widened to the transform's range at zoom < 1, restored otherwise | `tagpu_vpwide_apply`; W/H at `+0x37E37`/`+0x37E3B` are never written, and a mismatch against the screen-derived size is COUNTED (`vpwh=`, 0 on the landing) instead of repaired, since `0x497F40`'s own stores and ours are on one thread now |

And what the `after` READS for the packet that landing 2 added: the viewport rect as it stands
(`+0x37E27..+0x37E33`, the rect the engine can name), the palette table `main+0x143A7` (1 KB,
copied) and the gamma factor `[0x51FBD0]+0x614` (bounded to 0.05..8.0), plus the apply's own
record of what it applied (`cmd_ack_seq`, the cumulative delta), which is how the render thread
reconciles the eye it predicted. At the level teardown the apply's state is handed back on the
game thread as well — the range flag cleared, the rect restored — before the shell draws.

**The observer chain on `0x468CF0`.** `tagpu_menu.c` observes the site first (`before` only, the
tick of its trigger poll; it never hijacks the return) and `tagpu_packet_pub.c` chains after it
(`before` = the commands above, `after` = the publish, post-flip). `tagpu_detour_observe`
chains by rewriting the earlier stub's copy of the stolen bytes into a `jmp` to the new stub, so
the `before`s run in install order and each stub sees the engine's own stack. **An observer that
hijacks the return must be installed AFTER every observer that does not, and there can be only
one hijacker per site in practice**: a later observer reads `((void**)entry_esp)[0]` after an
earlier hijacker replaced it with a trampoline, so its return-address gate would never match. The
menu's observer never hijacks; the publisher's is the last installed (`dllmain.c`) — and since the
landing review `tagpu_detour_observe` REFUSES to chain onto a stub that has an `after`, so the
constraint holds by construction rather than by install order alone.

**The level load runs on a LOADER THREAD, and the in-play gate is what orders the first publish
after it.** The engine review of the plan found what the cross-thread audit had missed; the
disassembly confirms it:

| where | what |
|---|---|
| `0x497F40` | the game-screen enter callback (the one `0x49821D` writes the viewport rect from, §vpwide). Its first test is bit 0 of `main+0x38D75` (`mov cl,[eax+0x38d75]; test cl,1` at `0x497F4B`/`0x497F54`): set → `0x498340`, the POLL path; clear → the first-entry path |
| `0x4982C3`..`0x4982CA` | `push ebp; push ebp; push 0x497C70; call 0x4B6B20` — the thread is created here. `0x4B6B20(start, stack, arg)` is a three-argument wrapper (`ret 0xC`) over the CRT's `0x4E77D0`: a `0x74`-byte thread block, **`CreateThread`** (IAT `0x4FC1A8`) with flags `4` = suspended, then **`ResumeThread`** (IAT `0x4FC240`) — the `_beginthread` shape |
| `0x49832A` | the game thread sets **bit 0** (`or ecx,1`) right after creating the thread, calls `0x45B640`, and falls into `0x498342`: **bit 1** tested (`shr dl,1; test dl,1`), clear → `je 0x4984DD`, the loading-screen path; set → the in-play handler is installed |
| `0x497C70` | the thread's entry: an SEH frame (`push -1; push 0x4FDA48; push 0x4E6718`) around `call 0x497180(arg)` at `0x497CA1`. Stolen bytes `55 8B EC 6A FF` are position-independent, which is what lets an observer sit on it. Its address occurs once in the image, as the operand of the `push` at `0x4982C5` [byte search, 2026-11-13] |
| `0x497180` | the loader body: one function, `0x497180..0x497C6C`, one `ret`. First act `QueryPerformanceCounter` (IAT `0x4FC0BC`, it times itself); calls **`LoadGameData_Main 0x4917D0`** at `0x497581` — the routine the *per-map arrays* section left as "entry not traced": its one caller is this thread, and everything that section lists as allocated by the load (layers, projectiles, `LoadMap`, the unit array, the minimap) is allocated **on the loader thread**. **Every game mode reaches `0x497581`** [DISASSEMBLED 2026-11-13]: the mode tests at `0x4971D8`, `0x4971DF` and `0x4971E6` branch to `0x49745C`, `0x4973C1` and `0x4974E3` or fall through to `0x4971EC`; those blocks meet at `0x4974E3` (`jmp` at `0x4973BC` and `0x497457`, `je` at `0x4972E2`, and `0x49745C..0x4974DE` falls into it), every branch between `0x4974E3` and `0x497581` lands inside that range or on `0x497581`, and no `ret` comes before it. `0x497180`'s only caller is `0x497CA1`, and neither it nor `0x4917D0` occurs in the image as a dword. That is the argument that the effect pools' level reset (`0x420620`, [weapons](weapons.md), *The level load empties the pools*) runs on every level load |
| `0x4975C7` / `0x4975DE..0x4975F1` | the loader sets **bit 2** (`or edx,4`) and then waits for **bit 3** in a loop: `push 0x32; call SleepBatch100ms 0x4B6B50` per iteration *[name from `tools/ta_symbols.txt`]* |
| `0x498539..0x498580` | the game thread's half of that handshake, inside `0x497F40`'s poll path: bit 2 set and `0x4568C0` non-zero → clear bit 2 (`and ecx,0xFFFB` at `0x49855D`), set bit 3 (`or edx,8` at `0x498576`), `call HAPINET_guaranteepackets 0x4C9790`. The in-game frame callback `0x496790` clears bit 2 the same way at `0x496868` (`0x496846..0x49686E`) |
| `0x497C57..0x497C62` | the loader body's LAST act: **bit 1** set (`or ecx,2` at `0x497C5F`, the store at `0x497C62`), then `ret` at `0x497C6C` |
| bits 0/1, the readers | `0x45290E`/`0x452917`, `0x4550C2`/`0x4550CB`, `0x494E8B`/`0x494E94` (`test byte,1` / `test byte,2` pairs), `0x497D28`, `0x497F4B` (bit 0), `0x498342` (bit 1); bit 2: `0x45578A`, `0x498539`, `0x496846` |

The table lists the individual bit updates: `or 1`, `or 2`, `or 4`, `or 8`
and the two `and ~4`. The in-play entry also clears the word by a bulk store:
`0x498478` forms `main+0x38D6F`, `0x49847E` zeroes its first dword and
`0x498480` zeroes the next, covering `main+0x38D73..+0x38D76` and therefore
the complete flag word. These stores follow state 6 at `0x498445` and the
catch-up frame's return. This explains the measured `0x0003` at the first
in-play draw and subsequent `0x0000`; zero flags during play do not mean the
loader is still running.

**The order, measured** (the log of `tagpu_packet_pub.c`, one append per line, so the file's order
is the time order; game thread 736, render thread 744 then 760 after the mode switch):

```
packet: loader thread 756 entered 0x497C70 (entry #1; game thread 736; load flags 0x0001; level gen 0; 0 in-play draw(s) so far)
packet: loader thread 756 leaving 0x497C70 (load flags 0x0003; level gen 0; 0 in-play draw(s) so far; first in-play packet of this level not yet)
packet: font 06C3E3A8 copied: rows=11 yoff=1 first=0x00 glyphs=95 bytes=1612 dropped=0 gen=1 fg=255
packet: level gen 0: first in-play packet at draw #1 (tick 4, load flags now 0x0003, ...)
```

So "the game thread owns all of `main`" is false while the loader runs and true for every in-play
draw — exactly the set the `0x4969D2` gate selects — and the audit's open begin/end hazard closes
by the engine's own ORDERING once the readers take the packet (landing 3), not because any copy is
faster than the load. Nothing of ours may publish or apply outside the gate: the GL UI's minimap
observer, which fires inside `BuildMinimapSurface 0x466780` on *this* thread (the "own thread"
that note measured is the loader thread), goes with landing 4c.

### What the frame packet's publisher copies, per in-play draw [VERIFIED 2026-09-12, landing 3]

[This project — the offsets collected from the nine render-thread files landing 3 of the
[[Impure GitHub] frame packet exchange](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/frame-packet-exchange.html) converted, each already binary-verified where
it was first used; the costs MEASURED the same day on `200v200`, Two Continents, 1920×1080,
`--maxfps 0`, 298 published frames a second against a 60 Hz sim.]

The publisher reads exactly this set, on the game thread, inside the `0x4969D2` gate. It is
listed here because it is now **the whole census of what the world needs out of engine memory**:
anything a render-thread pass wants that is not below has to be added here, on this thread, with
its bound.

| Where | Offsets | Bound applied, and by what |
| --- | --- | --- |
| the unit array | walked as `begin + i·0x118`, `i = 1 .. count−1`, `count = u16 main+0x14351` | the COUNT, never the `end` pointer — so the pair that was the audit's open hazard is not read at all. `end == begin + (count−1)·0x118` is asserted for the record (`relbad=`, 0 over every run) |
| one unit record | `+0x64` rot triple, `+0x6A/+0x6E/+0x72` the 16.16 position, `+0x8A`/`+0x8E` the cargo chain, `+0x92` def, `+0x9E` Object3do, `+0xA6` ModelId, `+0xA8` the stable id, `+0xAC` the group tag (a DWORD, as `0x469C55` reads it), `+0xFF` owner, `+0x104` the build fraction, `+0x108` health, `+0x10E` cloak, `+0x110` state | the walk's own bound; `ModelId` is DROPPED unless `< UNITINFOCount`, the cargo links resolve to packet indices or −1 |
| its UnitDef | `+0x20` UnitName (inline, lowercased into 16 bytes), `+0x1FA` MaxHitPoints, `+0x241` the FBI booleans | the pointer is turned into a ROW: it must lie in `main+0x1439B`, be a multiple of `0x249`, and be inside `UNITINFOCount` — otherwise the entry carries no def at all |
| its Object3do | `+0x00` nparts, `+0x10` the composite GAFFrame (W/H/hot x/y at `+0x00..+0x06`, the depth plane at `+0x14` as a flag), `+0x18` the cached body turn, `+0x1E` the base PrimitiveStruct, `+0x22 + i·0x36` the pieces | `nparts` against `TAGPU_PBMAXPIECE`; the base prim becomes an INDEX and must be inside `nparts` |
| one piece | `+0x00` the template node (crosses as a value the fence covers), `+0x04` the COB move, `+0x10` the COB turn, `+0x28` the flags | copied whole, `nparts` of them |
| the feature grid | `main+0x14287`, `0x0D` per cell: `+0x04` height, `+0x08` def index, `+0x0A` wreck index, `+0x0C` flags | the rect is clamped to `main+0x14233`/`+0x14237`; a def index `≥ 0xFFFB` is not an anchor |
| a wreck record | `main+0x1420B + idx·0x30`: `+0x04` Object3do, `+0x08/+0x0C/+0x10` the 16.16 position | reached only from an anchor whose FeatureDef row is inside `main+0x14253` and whose `FeatureMask` bit 0 is clear — **and whose cell index is under the pool's count** (`WR_COUNT` = `TAGPU_LIM_WRECKS`: 2048 in stock, 8192 under the raised limits), the pool `0x421F29` allocates. **[ADDED 2026-09-12, a landing review]** the index had no bound at all before, and this walk is not the engine's: the engine's own read at `0x46A6C4` is equally unbounded but only ever forms the address for a cell it is drawing, where the publisher covers the zoom-floor rect plus a 32-cell margin. The allocator `0x4232A0` returns the count itself when the free list is empty, so the count is the engine's own "no record" value as well as the array's length |
| the frame's option bytes | `main+0x0DCB` the GUI colour array — **256 bytes, not 64** [CORRECTED 2026-09-12, landing 4a: `0x4AC7D0` rebuilds it from `guipal` and its loop at `0x4AC7FF..0x4AC88F` writes exactly `0x100` of them], `+0x2C76`/`+0x2C7A` the dispatched mouse point, `+0x2C92..+0x2CA6` the build cursor's two corners, `+0x2CC3` the cursor mode, `+0x2CC6` the region flags, `+0x37F06` the option byte (damagebars, Shadow, TShadow, FShadow), `+0x1424B`/`+0x1424F` the feature sweep | none needed: they are values, and every consumer of them already treated them as such |
| the map's own features, once a load | **not read by the publisher**: built on the LOADER thread at LoadMap's join `0x483B53` from the TNT's own records, and adopted by the publisher from a hand-over under a lock — see "LoadMap's feature placement, and a saved game" below | the TNT's version, records and threshold from LoadMap's frame; `main+0x14233`/`+0x14237` 1..4096; `NumFeatureDefs` 0..4096 and a def read only under it; the heights of the grid LoadMap has just written; 65 536 entries at most (`TAGPU_PK_TRUNC_MAPFEAT`) |
| the shade table | `[0x51FBD0]+0xC4`, 32 × 256 bytes | the FORMAT is the bound: `0x459C70`'s Gouraud path indexes it with a 5-bit row and a byte, so a copy of exactly that size reads what the rasteriser reads. The unit lane does not remap through it: `tagpu_render3do.c` fits one RGB multiplier per row from it (`shade_k_build`, [[Impure GitHub] GPU status](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gpu-status.md) §2.88) |

### The sound object and its table of 32 playing sounds — `*(main+0x10)` [DISASSEMBLED 2026-09-23; MEASURED 2026-09-23]

`MixingBuffers` is not a site of the limits table: it is a registry value, and the settings store
owns it (`impure.cfg`'s `mixingbuffers`, renderers.md 2.10b). The engine side:

- **The fields.** `+0x2C` MixingBuffers, `+0x30` the sounds in use, `+0x34` a play sequence, and
  one table of **32** slots in three arrays: `+0x38` the buffer, `+0xB8` its sequence number,
  `+0x138` the looping flag. Every loop over it stops at `cmp 0x20`.
- **Who writes `+0x2C`.** The registry loader `0x42F9A0` reads `MixingBuffers` (default 8) at
  `0x42FE4F` and stores it through the setter `0x4CF210`, which takes any value. The getter
  `0x4CF220` has one reader, the registry save (`0x4310A5` / `0x4310AB`).
- **The play `0x4CF570`.** While `+0x30 >= +0x2C` it evicts (`0x4CF5B2..0x4CF5CB`, `0x4CF180`);
  after the play it takes the first empty slot of the 32 (`0x4CF792..0x4CF7A3`) and bumps `+0x30`,
  and **with none free it returns without tracking the sound**. A looping sound is refused while one
  is tracked (`0x4CF592..0x4CF5A3`), so at most one is.
- **The eviction `0x4CF180`** stops the oldest non-looping sound. With none it falls out of its loop
  at 32 and reads slot 32, which is `+0xB8`: past the table.
- **So the table is the bound.** Past 32 the eviction never fires once 32 are playing, and the 33rd
  sound plays untracked, out of reach of the stop-all `0x4CF150`; a looping one (`0x4CF540`, the
  flag at `0x51FF48`) plays on. Below 2, a tracked looping sound leaves the eviction no victim.
  TADR's 128 is past the table; the store offers 8, 16, 24 and 32.
- **MEASURED 2026-09-23**, tier 1 with sound on a null device: `+0x2C` read 32 and `+0x30` stood at
  32 through two minutes of the fight, never above, the sequence at 83 146; the same fight with the
  store at 8 held `+0x30` at 8. Effect sounds also need the registry's `fxvol` (`main+0x37F0C`)
  above zero, which `tacli` sets to 0 on every silent launch.

### The unit replies, the named sounds and the player's sound settings [DISASSEMBLED 2026-10-28]

What the in-game wiki's own mixer repeats (`tagpu_wikisim.h` *THE SOUND*, `tagpu_wikisound.h`;
[[Impure GitHub] the COB plan](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/ingame-wiki-cob-plan.md), *Sound*). The wiki calls none of these functions. Every
fact below was read in the retail executable (`i686-w64-mingw32-objdump -d -M intel`); callers by a
rel32 `E8`/`E9` scan of `.text` plus a grep of every operand in the full listing. Pointers stored
in data and computed jumps were not searched unless a line says so. The notice queue's table,
priorities and the replay-side facts are in
[[Impure GitHub] the demo recorder's events](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-s2-events.md) §1.8 and §4.

**The settings.** `main+0x37F0C` **fxvol**, dword: the registry loader `0x42F9A0` stores it at
`0x43070E` (default 27, `0x43071B`), and the options' reset `0x45C570` writes 27 again
(`0x45C575`). `main+0x37F19`, a byte of bits: `& 7` **Sound Mode** (0 off; the reset makes it 1,
`0x45C5B6..0x45C5C6`), bit 3 RestoreVolume, bit 4 **ackfx**, bit 5 **buildfx**, bit 6 **speechfx**
(the reset sets all three, `0x45C584`, `0x45C590`, `0x45C59C`). `main+0x37F17` **unitchat**, a
byte 0..10 (the reset writes 10, `0x45C5D2`). `0x51E690` **NoDirectSound** and `0x51E694`
**UseWindowsSound**, dwords, set by the sound init `0x47ED40` (one caller, `0x491352` in
`UIPipelinesInit 0x491200`) from `totala.ini`'s `[Preferences]` through `0x49F5A0`
(GetPrivateProfileIntA, *The per-player unit cap* above): `0x47ED58`, `0x47ED6D`. UseWindowsSound also
sets NoDirectSound (`0x47ED8A`), so the DirectSound object is never made under it, and a
`DirectSoundCreate` that answers no driver sets NoDirectSound too (`0x47EDCA`).
- **ackfx and buildfx are read by no playback.** Every operand `main+0x37F19` in `.text` lies in
  the registry's load and save (`0x42FDF4..0x431428`), the options screen (`0x45C584..0x45E095`)
  or the sound module, whose five reads test `& 7` (`0x47F116`, `0x47F2CD`, `0x47F34C`,
  `0x47FEB2`) or bit `0x40` (`0x47FE18`) [operand search only: a copy of the byte taken into a
  register elsewhere would not show].
- **fxvol is not a buffer volume.** `0x45BCC0` (one caller, start-up's `0x49147C`) passes
  `fxvol << 10` (`0x45BCE5..0x45BCEB`) to `0x4D0070`, and so do the options screen's sites
  `0x45BDB2`, `0x45BE72` and `0x45BF32` (`0x45BDA5..0x45BDB2`; 0x4D0070's other 12 callers, the
  registry's `WaveOutVolume` at `0x42FF02` among them, were not read). `0x4D0070` clamps it to
  0..`0xFFFF` and calls `waveOutSetVolume` (IAT `0x4FC3D0`) with the value in both halves for every
  wave-out device `0..[obj+0x10]` (`0x4D0092..0x4D00BC`). The Options slider's `thick` is 64
  ([[Impure GitHub] GUI gadgets](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gui-gadgets.md)), so 64 is full volume. Whether a buffer of a second
  DirectSound object in the process follows the wave-out volume as the engine's do, on Windows and
  under Wine, is [INFERRED], not measured: the wiki relies on it and applies no fxvol of its own.

**The engine's DirectSound object.** `0x4CEF90(11025, 16, 2, hwnd)` on the sound object
`*(main+0x10)` (from `0x47EDB0`, hwnd `[[main+0xC]+0x40]`): `DirectSoundCreate(NULL, &[obj+0x24],
NULL)` at `0x4CEFA8` (thunk `0x4FB002`, IAT `0x4FC044`, imported from `DSOUND.dll`), then
`SetCooperativeLevel(hwnd, 2)` = `DSSCL_PRIORITY` (`push 2` at `0x4CEFBB`, the call `0x4CEFC1`).
Its sounds are played on the game thread (the consumer below, the projectile and order code);
there is no audio thread of the engine's.

**The named sound `0x47F0C0(index, broadcast)`** (`ret 8`) plays allsound's buffer set
`[main+0x33A13 + 4·index]` (index `0xFFFF` plays nothing, `0x47F0C7`). UseWindowsSound branches
first (`0x47F0D9`) to `0x49F6A0` or `0x49F680`. Then fxvol 0, Sound Mode 0 or NoDirectSound
returns without a sound (`0x47F10C..0x47F127`); otherwise `0x4CF570(set, −585, 0)` at `0x47F180`
(`push 0xFFFFFDB7` at `0x47F17A`), or the looping `0x4CF540` when `0x51E69C` is set. **No point is
passed**, so it is not positional. `0x47F1A0(name, broadcast)` finds the index by a linear
`0x4F8A70` over the 32-byte names at `main+0x33E13` below the count `main+0x33A0F`; `0x4F8A70` is
the CRT `_stricmp`, so `oktobuild` and `OKTOBUILD` are one name.
- **The table** is built at the level's init by `0x42F7E0` (one caller, `0x49137D`): it zeroes the
  count (`0x42F808`), opens `<gamedata>\allsound.TDF` by the built path `0x4290F0`, and for each
  section passes its name and `sound` key to `0x429470`, which skips a name already held and
  refuses past 255 entries (`0x4294F0`: count + 1 below `0x100`), loading `sounds\<wav>.WAV` into
  the set.
- **The names the wiki plays** (the engine's callers push them as immediates; all 230 call sites
  were listed): the box select's `SelectMultipleUnits` (`0x508D8C`, `0x48C681`); placement's
  `oktobuild` (`0x509660`, `0x498FA4` in the click `0x498F70`) and `notoktobuild` (`0x509650`,
  `0x49901D`); the sidebar's, in `0x41AA00`: ORDERS `ordersbutton` (`0x5027F8`, `0x41AB04`), BUILD
  `buildbutton` (`0x5027EC`, `0x41AB45`), a build button that arms a structure `addbuild`
  (`0x5026B8`, `0x41ABA3`, after writing `main+0x2CC3` = 14 and the type to `main+0x2CC4`), STOP
  `immediateorders` (`0x50271C`, `0x419CF2` jumping to `0x41A0EA`); PREV and NEXT, through the
  dispatcher `0x41C180` (NEXT `0x41BDE0` at `0x41C1A5`, PREV `0x41BF10` at `0x41C1C2`), play
  `nextbuildmenu` (`0x502850`) at `0x41BF01` and `0x41C04C` on every press: the exits for no unit
  shown or a unit with no pages (`0x41BDF2`, `0x41BE1F`, `0x41BF21`) jump to the play. The in-game
  menu's controls play `Options`. Every caller passes a fixed name; none takes one from a gadget.

**The voices: `0x4CF570(set, volume, point)`** (`ret 0xC`). A set is four `IDirectSoundBuffer*`.
The loop `0x4CF5E5..0x4CF631` (`cmp esi,4`) takes the first copy whose `GetStatus` (vtable `+0x24`)
answers 0, stopped; it remembers an empty slot, and of the playing copies the one with the
largest play cursor (`GetCurrentPosition`, vtable `+0x10`, `0x4CF615`). With none stopped it
duplicates copy 0 into the empty slot (`IDirectSound::DuplicateSoundBuffer`, the object's
`[+0x24]` vtable `+0x14`, `0x4CF666`), else it restarts the copy furthest through with
`SetCurrentPosition(0)` (vtable `+0x34`, `0x4CF696`). So one sound plays at most four times at
once. A 3D object (`[obj+4]`) with a point sets the copy's position, minimum and maximum distance
(`0x4CF6C3..0x4CF70E`); **with no point it sets the copy's 3D mode to 2, disabled** (`0x4CF713..0x4CF71E`).
A failing `GetStatus` returns at once (`0x4CF5F8`).

**Sounds from a file, and a briefing's voice** [DISASSEMBLED 2026-12-21].
- **`0x47F290(path)`**, `stdcall`, `ret 4`, plays a file once. UseWindowsSound hands it to
  `0x49F6C0`; otherwise an empty name, fxvol 0, Sound Mode 0 or NoDirectSound answers 0, and the
  rest is `0x4D0640(path, −585, 0)` on `*(main+0x10)` (`0x47F2EB`). One caller, `0x45DC74` in
  `SOUNDSRT.GUI`'s handler `0x45DA90`, with `sounds\explode.wav` (`0x5069D8`).
- **`0x4D01B0(file)`**, `stdcall`, `ret 4`, is the load's one test of what a file holds (called at
  `0x4D02D2` in `0x4D02A0`): 1 for `DIGI` at 0, `HSHD` at 8 and `SDAT` at `0x20`; 2 for `RIFF` at 0
  and `WAVE` at 8; else 0. Every read goes into one buffer of 4 bytes, which a short read leaves as
  it was, so after a failed `DIGI` test it is the last bytes read that are compared with `RIFF`.
- **`0x47F090(path, volume, delay)`**, `stdcall`, `ret 0xC`, does nothing under NoDirectSound and
  otherwise calls `0x4D06C0` on `*(main+0x10)` (`0x47F0B0`). Its four callers pass a mission's
  `camps\briefs\<narration>.WAV`, string slot 3 of `0x4356C0` (`0x476C94`, `0x476E7A`, `0x478DD5`),
  or its `glamoursound`, slot 8 (`0x476CC4`), with 0 and `0x3C`; the slots are built at `0x4362AF`
  and `0x43634F`, 0x100 bytes each.
  - `0x4D06C0(path, volume, delay)`, `thiscall`, `ret 0xC`, copies the path into `0x51FF60` with
    no bound (`0x4D06E1..0x4D06F3`), keeps `volume` at `0x51FF58`, and sets the engine's timer
    `0x4B63F0(delay, 0, 0x4D0680)`, keeping its slot at the sound object's `+0x288`. The next
    address the code names is `0x51FFD0` (`0x4D10AF`, `0x4D154A`, `0x4D1752`), so the copy has
    0x70 bytes for a path that can be longer.
  - `0x4D0680(data)`, `stdcall`, `ret 4`, runs when the timer is due: it frees the slot
    (`0x4B64D0`), writes −1 there, and loads the path with `0x4D02A0(0x51FF60, 2, [0x51FF58], 0)`
    (`0x4D06B1..0x4D06B6`).
  - TADR: `SoundGuard.cpp` points both (`0x4D06B2`, `0x4D06E2`) at a buffer of 0x100 bytes and
    refuses a longer path at `0x47F0B0`.

**The reply: the notice queue's consumer `0x47F680`**, called once a main-loop pass (`0x4999A6`).
- **The push `0x47FAD0`** refuses a kind while GameTime `main+0x38A47` is below its next time
  `[0x5086EC + 0x18·kind]` (`0x47FAF0`, `jb`), and a kind already queued (`0x47FB0A`); with eight
  queued it shows the last as text only (`0x47FD70(7, 0, 1)` at `0x47FB27`) and drops it; the new
  entry goes in before the first of a lower priority (`0x47FBA4..0x47FBC0`, `jl`: an equal one
  stays ahead).
- **The gap is fixed, not the previous reply's length.** The consumer takes entry 0 and plays it
  with sound only when GameTime ≥ `[q+0x9D] + [q+0xA1]` (`0x47F6BB`, `jb`), then stores GameTime
  in `[q+0x9D]` (`0x47F6D7`) whether or not a sound follows. `[q+0xA1]` is 30 and `[q+0xA5]` 150,
  set when the queue is made (`0x47EE07`, `0x47EE11`; `0x47F960`, which sets them too, has no
  `E8` caller). So at most one reply with sound a second, whatever its WAV's length.
- **The player `0x47FD70(entry, sound, text)`**: the category is `[unit+0x92]+0x20E`, the record
  `[main+0x37E13] + 0x160·cat` (unbounded), the count `[rec + 0x40 + 0xC·kind]`, the variant the
  CRT `rand` (`0x4E4870`) × count / `0x8000` (`0x47FDC6..0x47FDD6`). The four gates: priority >
  10 − unitchat (`0x47FDEC..0x47FDFB`), count > 0 (`0x47FE01`), `sound` set (`0x47FE10`), speechfx
  (`0x47FE18`). Past them the file `sounds\<wav>.WAV` is built by `0x4290F0` (`0x47FE70`) --
  `honk`, or `sing` when (GameTime / 30) & 7 is nonzero, while `0x51E698` is set (`0x47FE25..0x47FE4D`;
  the `+Sing` command's handler `0x4172E0` toggles it, its record at `0x501E64`). UseWindowsSound
  plays it through `0x49F6C0` (`PlaySoundA`, IAT `0x4FC3D4`, `0x47FE75..0x47FE83`); otherwise
  fxvol 0, Sound Mode 0 or NoDirectSound skips the play (`0x47FEA8..0x47FEC2`: fxvol `main+0x37F0C`
  at `0x47FEB0`, Sound Mode `main+0x37F19 & 7` at `0x47FEB9`, `0x51E690` at `0x47FEC2`, each a jump to
  the write below) and
  `0x4D0640(file, −585, 0)` plays it (`0x47FED0`, `0x47FED6`), which is `0x4D02A0(file, 1, −585, 0)`:
  the file opened through the archive layer and played by name each time, **no point passed**.
  **Every one of those branches then writes the kind's next time**, GameTime + 30 × interval
  (`0x47FEE1..0x47FEFD`, the interval `[0x5086E0 + 0x18·kind]`): a reply silenced by fxvol, Sound
  Mode, NoDirectSound or played through PlaySoundA still spends its cooldown. Only the four gates
  leave it unwritten (`0x47FDFB..0x47FE1F` jump to `0x47FF03`).
- **The kind table `0x5086D8`**, 24 records of 24 bytes `{+0 kind, +4 priority, +8 interval in
  seconds, +0xC sounds.tdf key, +0x10 default text, +0x14 next time}` (dumped from `.data`):
  1 select p10 i0 · 2 underattack p9 i20 · 3 activate p4 i2 · 4 deactivate p4 i2 · 5 ok p5 i1 ·
  6 arrived p3 i4 · 7 cant p8 i1 · 8 unitcomplete p3 i3 · 9 build p4 i2 · 10 repair p3 i1 ·
  11 working p2 i1 · 12 load, 13 unload, 14 cloak, 15 uncloak p7 i1 · 16 capture p4 i1 ·
  17..22 count5..count0 p10 i0 · 23 canceldestruct p10 i0.

**`<gamedata>\sound.TDF`: `0x42F580`** (one caller, `0x42F8A2` inside `0x42F7E0`). The count
`main+0x37E17` is the file's sections and the table `main+0x37E13` holds one 0x160-byte record
each: the section's name cut to 63 characters (`0x42F67E`), then for kinds 1..23 (the key pointer
walks `0x5086FC..0x508924`) at `+0x40 + 0xC·kind` `{count, wavs, texts}`. A kind's variants are
`<key>` (`0x42F694`, kept only when present), then `<key>1`, `<key>2`, … by `"%s%i"` (`0x504338`,
`0x42F6A6`) until the first missing one (`0x42F6F1`); each value is read into 0x40 bytes (`0x42F472`)
and its text from `<key…>text` (`"%s%s"`, `0x42F491`). The WAVs are not loaded here: a reply opens
its file at play time.

**A unit's category, def `+0x20E`** (the FBI loader, `0x42CC54..0x42CCB8`): `soundcategory`
(`0x5039A8`) read into 100 bytes (`push 0x64`, `0x42CC5A`); **absent, 0** (`0x42CCB8` stores the
zero `esi`); present, the index of the first record whose name matches it by `_stricmp`
(`0x42CC74..0x42CCA0`); no match, its `atoi` (`0x42CCA7`). The play reads the record unbounded, so
a number past the file's sections addresses past the table.

**The triggers the wiki repeats**, each a `0x47F780(unit, kind, text)` push, the kind the immediate
pushed (82 sites; [[Impure GitHub] the demo recorder's events](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-s2-events.md) §1.8 has
select, ok and `0x48B090`'s):
- select, kind 1: the box `0x48C668` when exactly one unit was taken (`ebp == 1`, `0x48C65A`),
  else `SelectMultipleUnits` (`0x48C681`), none returning first (`0x48C64A`); a click's `0x48C8B9`,
  `0x48C997`.
- ok, kind 5: one push, `0x438899` in `0x438880`, which speaks once an order (it clears the
  order's `+0x42` bit `0x2000` first, `0x438883..0x43888B`). Thirty handlers call it at their
  start, Move_Ground (`0x40322D`), VTOL_Move (`0x40FA20`, at `0x40FA6B`), ReclaimUnit (`0x4047C1`)
  and Follow_Ground (`0x40670C`, `0x406800`) among them; MobileBuild (`0x403A20..0x403F6F`) never does, so a build order says no
  ok [DISASSEMBLED: the 30 calls of `0x438880` listed, none in that range]. The bit is `0x43ADC0`'s: it sets
  `+0x42 |= 0x2000` only when its `shift` is 0 (`0x43AEE7`), and the push refuses a kind already
  queued (`0x47FB0A`), so a group given one move without Shift answers with one ok and a Shift
  append with none. An order the DLL makes through `0x43ADC0` with stock's shift therefore sounds
  as stock's click does, with no sound call of its own (the formation move).
- arrived, kind 6: Move_Ground (`0x4031D0`) says it in state 1 only on its goal event `0x20`
  (`0x4031EB..0x403206`: the events argument tested against `0x20` at `0x4031EB`, then
  `0x47F780(unit, 6, 0)` at `0x4031FB`, result 5; DISASSEMBLED 2026-11-11); without it (a give-up, `0x40`) the order ends silent with
  result 9 (`0x403209`). State 0 says ok (`0x40322D`) and starts the move (`0x438930(order+0x22,
  order+0x36 + 4)`, `0x403232..0x40323F`), whose goal `0x44CF60` keeps the goal's footprint cell,
  `(P − (fx << 19) + 0x80000) >> 20` on the 16.16 position for each axis (`0x44CF7F..0x44CFA7`,
  the footprint the unit's `+0x7E`/`+0x80`), and the squared radius `((radius) / 16)²`
  (`0x44CFBA..0x44CFC8`); its test `0x44D310` passes when the unit's cell `+0x76`/`+0x78` (the
  same rounding, `0x48AA00..0x48AA32` in the position setter `0x48A9F0`) is within it. The ground
  mover's tick `0x44F1A0` posts `0x20` when the test passes (`0x44F1B2..0x44F1BE`). A click's move
  carries `+0x36` = 0: the map click `0x4991E2..0x4991F5` passes type 0 to `0x48CF30`, which hands
  it on to `0x43AFC0` (`0x48D1D9..0x48D1F4`), and `0x43ADC0` to the node constructor `0x43A0C0`,
  which stores it at `+0x36` (`0x43A116`); so the radius is (0 + 4) >> 4 = 0, the goal's own cell.
  `0x4032C2` is in the handler `0x403260`, which says arrived on `0x20` and then queues
  SELFDESTRUCT (`0x501520`, `0x4032C7..0x4032F7`); on `0x40` it ends silent. `0x40FA53`, VTOL_Move
  (`0x40FA20`), says it in state 2 only when no order follows (`[order+0x4A]` = 0,
  `0x40FA43..0x40FA48`).
- cant, kind 7: about 40 sites, each with a failure text. MobileBuild's site test
  `0x47DB70(def, 0, cell, 1)` (`0x403CC7`) fails on an occupied cell as on a refused one; it
  notices at the first failure only (`[order+0x3E]` = 0, zeroed in state 0 at `0x403B19`;
  `0x403CD0..0x403CDF`, "Waiting for target area to clear", `0x50155C`), then counts the failure
  and waits 30 ticks (`0x439E80(30)`, `0x403CE4..0x403CEF`); failures 2 to 11 retry silently, and
  the twelfth, the counter past 10 (`0x403D03`), notices "Target area was blocked" (`0x501544`,
  `0x403D10`) and ends the order (result 8). Before that test, a move that gave up (`0x40`,
  `0x403B63`) is measured: `floor(|unit − site centre|)` (the 16.16 distance's high word,
  `0x403B6C..0x403BA9`) less `trunc(8 · hypot(unit fx, fz))` (`0x4FC910` = 8.0, `0x403BD6`) plus
  `trunc(−8 · hypot(site fx, fz))` (`0x4FC918` = −8.0, `0x403C1A`); past the builder's
  BuildDistance (def `+0x212`, read at `0x403C32`; the signed compare `cmp ebx,edx` at `0x403C39`,
  `jle 0x403C59`; DISASSEMBLED 2026-11-11) it notices "I can't reach the construction site"
  (`0x501580`, `0x403C45`) and ends the order; within it, the site test follows (`0x403C59`).
- build, kind 9 "Starting construction" (`0x5012F8`): BuildingBuild `0x402937`, MobileBuild
  `0x403DA0`, `0x4140D4`.
- unitcomplete, kind 8: BuildingBuild `0x402B10` (the table's "Nanolathe Complete"), MobileBuild
  `0x403F39` and HelpBuild `0x40422F` ("Building complete", `0x501530`), `0x41430C`. HelpBuild then
  returns 5, done (`0x40423C..0x404248`; DISASSEMBLED 2026-11-14), so a help ends with its frame.
- working, kind 11: `0x404571`, ReclaimUnit `0x4048BE`, `0x404C6E`, `0x404FF1`, `0x414942`,
  `0x414D20`; none in BuildingBuild or MobileBuild.
- repair, kind 10: `0x402491`, `0x4056FE`, `0x4057A1`, `0x415219`, `0x415298`.
- activate and deactivate, kinds 3 and 4: `0x48B110`, `0x48B135` in the state setter `0x48B090`.

**Negative results.** No nanolathe loop sound: a build's sound is the one-shot reply of kind 9,
and no build handler plays a sound per tick [the 82 notice sites and the 230 named-sound sites
read; a loop sound would need `0x47F210`, whose two callers are `0x426453` and `0x45DD5D`]. The
factory's yard `0x47DAC0` (YARD_OPEN, `0x47DAC0..0x47DB11`) makes no direct call of `0x47F780`,
`0x47F1A0`, `0x47F300` or `0x47F610` (its callees `0x47D970`, `0x47C790` and `0x440A40` were not
searched). A script makes no sound: `PLAY_SOUND`
(`0x10072000`) kills its thread (*The COB engine*). Only `0x47F300`, the combat sounds (fire,
burst, impact; [[Impure GitHub] the demo recorder's events](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-s2-events.md) §4.2), and
`0x47F610` (treeburn) pass a point, so Sound Mode's off-screen −1585 and its 3D placement apply to
those alone, never to a reply or a named sound.

### Where the engine looks for archives [VERIFIED 2026-09-09]

`InitTAHPIAry 0x41D4C0` globs four patterns through `0x4BC4B0`, in this order, and every one
of them is a **bare relative pattern** — so the process's working directory is where an
archive must land:

| order | pattern | at |
|---|---|---|
| 1 | `rev31.GP3` (`"rev%s.GP3"` `0x5028CC` + `"31"` `0x5028D8`) | `0x41D4E0` |
| 2 | `*.CCX` (`0x5028C4`) | `0x41D537` |
| 3 | `*.UFO` (`0x5028BC`) | `0x41D571` |
| 4 | `*.HPI` (`0x5028B4`) | `0x41D5AB` |

`DDRAW.dll` is the **first static import** of `TotalA.exe`, so `DLL_PROCESS_ATTACH` runs
before the exe's entry point and therefore before this — an archive the DLL writes at attach
is on disk in time by the loader's rules, not by luck. Measured: written at attach, globbed
and read in the same launch.

**The current directory** [DISASSEMBLED 2026-11-06]: `InitTAHPIAry` first calls `0x49F540` (`0x41D4DB`), which takes the exe's own path
(`GetModuleFileNameA`), cuts the file name (`0x4BB120`) and sets it with `SetCurrentDirectoryA` (slot `0x4FC0A0`), so every mount pass runs in
the exe's folder whatever the process started in. It is the engine's only caller of that import; the other uses (`0x49F7BE`, a jump thunk, and `0x4E7AFF`,
`0x4E7D3B`) are outside this function and not traced.

**What actually opens one is `OpenHAPIFile 0x4BDD70`** — and the name is the engine's own, not
ours: the allocation tag it passes is the string `"OPENHAPIFILE structure"` at `0x50A5A8`.
`stdcall`, `ret 8`. It calls `0x4E4990(name, "rb")` (`0x505F10`) and returns 0 outright if that
fails; otherwise it allocates a `0x118`-byte handle with `0x4D83B0(tag, 0x118)` — the tag is the
FIRST argument — stores the `FILE*` at `+0x00` and `-1` at `+0x04`, and fills `+0x14` with
`GetFullPathNameA(name, 0x104, handle+0x14, …)`, i.e. the **resolved absolute path**, not a
copy of the name it was given. The
36-byte trailer test that decides whether the file counts as an archive at all — the last 36
bytes must read `Copyright <year> Cavedog Entertainment` for any four year bytes, and anything
else is skipped silently — is documented with the rest of the container in
[[Impure GitHub] file formats](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/file-formats.md) §5 (measured 2026-09-02). The year is never compared: the open
seeks 36 bytes from the end and reads them, copies `"0000"` (`0x50390C`) over the read year at the
place `0x4E49B0` finds it in the template `"Copyright 0000 Cavedog Entertainment"` (`0x4FDBF0`;
the copy is `0x4E4760`, `0x4BDE72..0x4BDE98`), and compares the two inline
(`0x4BDEA0..0x4BDED4`) [DISASSEMBLED 2026-10-26; the retail archives carry 1997 to 2000]. `tagpu_ufo.c` writes that trailer for exactly this reason.

**The directory in memory** [DISASSEMBLED 2026-11-06]. The open reads the file's header and directory into one block, `0x4D83B0(0x50A598, size)` with the size from the header's offset 8 (`0x4BDEF4..0x4BDEFE`), keeps it at handle `+0x08` (`0x4BDF06`), and reads the file's start into it (`0x4BDF1E`), so block `+0x08` still holds that size. It decrypts from `+0x14` (`0x4BDF5A..0x4BDF83`), turns block `+0x10` from an offset into the root's pointer (`0x4BDF85..0x4BDF8D`), and then turns every offset below it into a pointer: the root's loop at `0x4BDF96..0x4BDFDB`, each subdirectory by the recursive `0x4BE010`. A directory is `{ i32 count; ENTRY* first }`, and an entry is 9 packed bytes, `{ char* name; void* child; u8 flag }`, flag bit 0 a directory (`tamem.h`: `HPIDirectoryBlock`, `HPIDirectory`, `HPIDirectoryEntry`, the block at `HPIArchive::Directory`; the open archives are `TAProgramStruct::HAPIFILE_array`, `+0x618`, and their count `+0x61C`). Lookup `0x4BB4E0` and the listing `0x4BC640` take `count` from the directory at each call, and no reference to an entry outlives a lookup's caller; the prune `0x4BE180` skips an archive whose `FILE*` is open (`0x4BE1A3`), and frees and drops one that is NULL and will not reopen, which a later mount would read afresh; an archive mounted with flag 1 keeps its `FILE*` open, so it is never rebuilt. So taking an entry out of its directory, by moving the later ones down and lowering `count`, is safe between a mount and the next engine call, and [[Impure GitHub] mods](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/mods.md) does that for a mutator's files and hides, on flag-1 archives alone.

**A packed piece, `0x4D1970(out, piece)`** [DISASSEMBLED 2026-12-21], `stdcall`, `ret 8`. A piece
starts with `0x13` bytes: `SQSH` (`0x50BA94`), at `+5` the method, at `+6` whether it is scrambled,
at `+7` the packed size, at `+0xB` the size and at `+0xF` the sum of the packed bytes. It answers 1
without the marker, 4 for a method of 4 or more, and 2 when the sum is wrong; the sum adds as many
bytes as `+7` says, wherever the block ends. It then unscrambles the data, byte i becoming
`(b − i) ^ i`, and unpacks it:
- method 1 with `0x4D1480(out, data)`, an LZ77 with a window of 0x1000 bytes that stops only at a
  reference of offset 0. Nothing bounds what it writes;
- method 2 with `0x4D1D20(out, &size, data, packed)`, zlib's `uncompress` (version `1.0.4`,
  `0x50BB0C`), the header's size as the room. Its answer is not looked at (`0x4D1A6C` jumps past
  it), and on an error `size` stays as it was, so a stream that fails partway counts as whole;
- methods 0 and 3 not at all.

It answers 3 when the size unpacked is not `+0xB`, else 0, and `0x4D1C60(code)` names the code
(`SQUASHERR_OK` to `SQUASHERR_BADUNPACKTYPE`, the table `0x50B9E0`). Its callers: the archive read
`0x4BB7C0` at `0x4BB962`, into the open file's piece block of 0x10000 bytes (`0x4BB8BB`), which
shows `[HAPI_readfromfile] Decompression Error` (`0x50A4D0`) and ends the game (`0x4BBA2A`); and
the two HAPIBANK reads below. TADR: `ArchiveGuard.cpp` replaces `0x4BB7C0` and unpacks the
archives' pieces itself (`HpiFile.h`).

**HAPIBANK files** [DISASSEMBLED 2026-12-21] are saved games (the bank `Total Annihilation 3.0`,
`0x50332C`, opened at `0x432550` and `0x4325DB`; [recorder](recorder.md) has the writer) and a unit's
`units\<name>.OVR` (the bank `TA Unit Override`, `0x5038AC`, opened by the pre-scan at `0x42ABFA`,
[network](network.md) has its `Compatability`). Both are opened through the archives.
- `0x4B3770(path, bank, account)`, `thiscall`, `ret 0xC`, *OpenBank* in its error text
  (`0x509CA4`), reads a header of `0x22` bytes: `HAPIBANK` (`0x509CD4`), at `+8` the bank's name
  as a place in the tail, `+0xC` where the tail starts, `+0x10` where the accounts start, `+0x14`
  a version that must be 1, and `+0x18` whether the tail is packed. It reads the tail, from `+0xC`
  to the end of the file. A packed one it unpacks with `0x4D1970` (`0x4B384F`) into a block of the
  size the piece's own header gives (`0x4D1B40`, 0 without a marker), and a fault ends the game.
  A bank of another name is closed and answers 0. Then it reads accounts until the file's place
  reaches `+0xC` (`0x4B3977`).
- `0x4B4270(file, tail, account)`, `thiscall`, `ret 0xC`, *LoadAccount* (`0x509CE8`): an account's
  header has 0x20 bytes, `+0` its size with the header, `+4` its name's place in the tail, `+0x18`
  1 when packed. With `account` given, one of another name is skipped. A packed one is unpacked the
  same way (`0x4B432A`). It then opens the account (`0x4B4560`) and stores its items, the
  integers first (`0x4B4630`) [the other kinds not read].
- **Nothing checks a packed block against the file**: the sum reads `+7` bytes of a block of the
  tail's or the account's size, and method 1 writes past the block that `+0xB` sized [INFERRED from
  the code; not run]. TADR guards neither read ([mismatches](tadr-mismatches.md#17-a-units-ovr-file-is-not-guarded)).

**The mount list** [DISASSEMBLED 2026-10-02, for the recorder's `RT_ARCHIVE`]:
- **Where it is.** The graphics globals `*(0x51FBD0)` (`0x4B6220` returns it) hold the list at
  `+0x618`, a `HANDLE**`, and its i32 count at `+0x61C`.
- **The mounter `0x4BE0B0(name, flag)`** (stdcall, `ret 8`, entered by `sub esp, 0x104`, the six bytes
    [[Impure GitHub] mods](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/mods.md) detours; no mod's table touches them):
  - It resolves the name with `GetFullPathNameA` (`0x4BE0D7`), into 0x100 bytes (`push 0x100` at
    `0x4BE0D1`, the result ignored), and skips one already mounted, compared case-insensitively (`0x4BE0FB`). A return of 0, for
    that or a file that does not open, does not count toward `*.HPI`'s ten (`0x41D5D5`). The open `0x4BDD70` keeps the
    path at the handle's `+0x14` in 0x104 bytes (`0x4BDDC1`), and the prune re-opens from it (`0x4BE1B5`).
  - Otherwise it opens the archive (`0x4BE11B`), reallocates the list to `count + 1` entries on
    every mount (`0x4BE140..0x4BE159`) and appends it (`0x4BE162`); it has no branch on the flag, which goes to the open.
- **The prune `0x4BE180`** re-opens each entry whose `FILE*` is NULL, and removes one that fails,
  shifting the rest down without reallocating.
- **Writers.** `0x4BE270`, an unmount by handle, has no caller and no stored pointer. The list is
  zeroed at start-up (`0x4B5980`) and freed at exit (`0x4B6110`).
- **Who mounts.** Only `InitTAHPIAry 0x41D4C0` calls the mounter and the prune. Its mounts:
  - `rev31.GP3` with flag 1, `*.CCX` with flag 1, `*.UFO` and `*.HPI` with flag 0;
  - `%c:\*.hpi` on each drive `0x4BB190` returns.
- **Bounds.** `*.HPI` stops after ten successful mounts per call (`0x41D5C0`, `0x41D5D9`); nothing
  bounds the count otherwise. An archive already mounted does not count, so each call mounts the
  next ten, and the list grows over the first calls of a process. **MEASURED 2026-10-02** on
  retail (13 `.hpi`): the main menu of a fresh start held 28 archives, without `totala3.hpi`,
  `totala4.hpi` and `worlds.hpi`; a level held all 31, mounted by the Start's call. So the
  archive fingerprint taken at the first main menu is not the one a level records. The Replays
  browser calls `0x41D4C0` until a call mounts nothing before it takes the fingerprint
  (`tagpu_replays.c`, `mount_all`): from the main menu's dispatch, as MULTI's click calls it
  (`0x425E0B`), and after Leave from `menu_built`, once the main menu's builder `0x4263B0` has
  returned at `0x4270A9`. The engine's own calls in play, at RESTART (`0x460428`) and in the
  load-game dialog (`0x49257A`), show it is not tied to a shell menu. Its stop test is the count,
  which a call can leave unchanged by pruning one archive (`0x4BE180`) and mounting another: it
  may then stop early. `MOUNT_CALLS_MAX` (64) bounds it.
- **The eleven callers** are all on the game thread:
  - WinMain's start-up `0x49E996`;
  - the shell menus `0x41EF71`, `0x425E0B`, `0x4775C9`, `0x47761B`, `0x47772D`, `0x477BC3` and
    `0x478D12`;
  - the skirmish menu's Start `0x47AF2E`, before its `.ota` read;
  - in play, RESTART in the in-game options (`0x460428`) and the load-game dialog (`0x49257A`).
  The loader thread reaches neither the mounter nor `0x41D4C0`. So the list is final by a
  skirmish's first iteration, and a RESTART or a load can change it before the teardown.

**The main menu's version text** is the string at `0x5031B4`, `"v3.1"`, which MAINMENU's
enter function `0x4263B0` puts into its `DebugString` gadget. Seven characters and a NUL fit
before the next string. Some mods patch it into the exe (Escalation `10.2`); others have the
Patch Loader write it at run time (ProTA `4.8`, Mayhem `11.3.0`). Twilight leaves it and shows
its own text in a gadget of its `mainmenu.gui`. [DISASSEMBLED, and read from the compatibility
fixtures, 2026-10-02.]

### How the engine resolves a path, a unit's files and a model's textures: the rules the wiki's asset loader repeats [DISASSEMBLED 2026-10-26, MEASURED on retail]

The in-game wiki's 3D asset loader (`tagpu_wikiasset.c`, over `tagpu_vfs.c`, `tagpu_hpi.c` and
`tagpu_tdf.c`; [[Impure GitHub] the 3D stage plan](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/ingame-wiki-3d-stage-plan.md), landing 6e) reads the player's
archives on a thread of its own and must find the copy the running game draws. These are the
rules it repeats; it calls none of these functions and reads no engine memory but what
`tagpu_replays.c` copies on the game thread (the mount list above, `language` and the folder
names). Established by the landing's scouts' disassembly, with the points marked re-read for the
landing; MEASURED by the native load's equality with an independent Python resolution on retail
(`tools/wiki/assetcheck.py`).

**Opening a path, `0x4BB2E0(path, mode)`.** The loose file first (`call 0x4E4990` at `0x4BB32D`, cdecl
`(path, mode)`, the CRT open, relative to the current directory: its only loose attempt, DISASSEMBLED
2026-11-05), then the first archive of the mount list whose directory
holds the path as a file (an entry whose flag byte `+8` has bit 0, the directory bit, clear: `test
byte [edi+8],1` at `0x4BB378`). The archive lookup `0x4BB4E0` splits the path at `\` (`push 0x5C`
before the `strchr` call at `0x4BB4EA`) and scans each
directory level's 9-byte entries **last to first** with `_stricmp 0x4F8A70`, which folds `A`..`Z`
alone while the C locale handle `[0x52A018]` is 0 (no reference sets the locale). So of two
entries of one name in one directory, the later wins.

**Reading an open file: the handle, `0x4BB710`, `0x4BB7A0`, `0x4BB7C0` and `0x4BBD00`** [DISASSEMBLED 2026-12-21].
The handle holds `+0` the CRT file of a loose one, `+4` the archive (0 for a loose file), `+8` the
archive's 9-byte entry (`+0` offset, `+4` size, `+8` the compression byte), `+0xC` the position, `+0x10` the
chunk sizes and `+0x14` the current 64 KB chunk, unpacked.

- **Seek `0x4BB710(h, pos)`**: −1 means the end. In an archive any other position is stored
  unchecked (`0x4BB733`) and answered with 0; a loose file goes to the CRT.
- **Tell `0x4BB7A0(h)`**; **size `0x4BBD00(h)`**: the entry's size, or the CRT's `0x4E79D0`.
- **Read `0x4BB7C0(h, buf, n)`** answers the bytes read, the smaller of `n` and what is left
  (`0x4BB7F0..0x4BB7F8`), or −1 when a chunk is cut short on disk (`0x4BBAF8`). A chunk that doesn't
  unpack ends the process through `0x4B6290` (`0x4BBA2A`).
- **What is left is signed and not floored at 0.** After a seek past the end of a compressed file but
  within its last chunk, the copy takes the negative count as unsigned (`0x4BBA53..0x4BBA83`) and runs
  off the buffer. A read of 0 bytes at a chunk's start, as from an empty compressed file, works out to 65,536
  chunks (`0x4BB817..0x4BB83F`). So test an offset taken from a file before seeking to it.

**The path builder `0x4290F0(out, dir, name, ext)`** (re-read for the landing at `0x429114`): it
tries `"<dir>-<language>\<name>"` (`0x503378`) first and keeps it if `0x4BB5B0` opens it, else
`"<dir>\<name>"`; with an `ext`, the name is cut at its last `.` (`0x4BB0F0`) and `"." + ext`
appended. `0x435430`, the map builder, does the same (`0x4354E3`).

**Enumerations list each path once, from the first source that has it.**
- `0x4BC4B0`/`0x4BC640` walk the loose files (`_findfirst`/`_findnext`; the first is `call 0x4E7DD0` at
  `0x4BC5D3`, cdecl `(spec, data)`, -1 for none, DISASSEMBLED 2026-11-05; `_findnext` is `0x4E7F00`
  and `_findclose` `0x4E8020`, cdecl, through the imports `FindNextFileA` `0x4FC258` and `FindClose`
  `0x4FC25C`, -1 on failure, DISASSEMBLED 2026-12-21) and then the archives in
  mount order, each directory's entries **forwards** (in `0x4BC640`, `0x4BC6FF..0x4BC754`: the
  index `+0x209` is incremented and compared with the directory's count, `jl` back at `0x4BC754`), skipping an entry that fails the wildcard
  match `0x4BC370` (`*` and `?`, both sides upper-cased by `0x4E71C0`) or whose flag byte has
  bit 1 (`test byte [edi+8],2` at `0x4BC735`).
- `0x4BC640` copies an archive entry's name into the caller's buffer with no limit, and its callers have 260
  bytes; TADR's `PathGuard` passes over a name that does not fit. `LuaFacts.cpp` (`EachArchived`) reads the directories in memory instead, and starts at the
  folder `0x4BC800(directory, "scripts\\")` finds: stdcall, `ret 8`, the path with its last backslash; one
  part of it at a time, the names without regard to case and from the last entry to the first
  (`0x4BC849..0x4BC86E`), and only an entry with bit 0, a folder (`test byte [eax+8],1` at `0x4BC87B`;
  tamem.h's `HPIEntry_Folder`). `[DISASSEMBLED 2026-12-26]`
- **Bit 1 is the shadow mark**, written only by `0x4BE320`, which `InitTAHPIAry 0x41D4C0` calls
  last (`0x41D688`): it clears the bit everywhere, then `0x4BE400("", -1, 1)` walks every source
  (the loose files as source −1) and, for each **file** of source *k*, looks the same path up in
  every later archive and marks a non-directory hit (`0x4BE658..0x4BE65B`). Directories are never
  marked. The marks are as current as the last `0x41D4C0` call. The clearing walks each archive's
  root, last entry first, and calls `0x4BE3B0(directory)` (`stdcall`, `ret 4`) for each
  subdirectory (`0x4BE379`), which does the same and calls itself (`0x4BE3E7`), with no limit on
  the depth [DISASSEMBLED 2026-12-21].
  A folder it finds in an archive it searches in that archive only: the source found in is passed down
  (`0x4BE5AD..0x4BE5B5`), and only -1 goes to the disk (`0x4BC5BC..0x4BC5CB`). It searches it by its path, which
  `0x4BC800` leads to the last folder of a name, so of two of one name the last is searched twice: some twenty
  such pairs in one another take seconds, and 126, in 5 KB, never end [MEASURED 2026-12-26, the four functions
  run outside the game]. TADR's `HpiFile.h` leaves the earlier one out.
- `0x4BCA30(pattern, dirsOnly, vec)` stores bare names; `0x4BCB50(dir, filter, vec, start, flag)`
  stores `"<dir>\<name>"` (`0x504594`) and recurses into a subdirectory **at once, within the
  source it was found in** (`start = k, flag = 0`; re-read for the landing at
  `0x4BCC1F..0x4BCC5B`).
- MEASURED (retail, 30 archives): `units\*.FBI` lists 821 entries without the mark and 278 with
  it, the measured `UNITINFOCount` less `None`.

**A unit type in a level** (`0x42D2E0`'s per-type loop): `units\<UnitName>.FBI` **by path**
(`0x4290F0(buf, "units", def+0x20, "FBI")` at `0x42D709`), not by enumeration; the model
`objects3d\<Objectname, else UnitName>.3DO` (`def+0x80`, 0x20 bytes, the default copied at
`0x42C0D1..0x42C0EA`; built at `0x42D759`, loaded by `0x4CB560` at `0x42D766`, a missing model
fatal through `0x4B6290`); the script `scripts\<UnitName>.COB` (`0x42D8E5`), never by
`Objectname`. Two FBIs sharing a `UnitName` give two types, both read from the file of that name.

**The 3DO in memory is the file reshaped** (`0x4CB560` → `0x4CB4C0`, `0x4CB370`, then the caller's
`0x4CB590` and `0x42A140`):
- `0x4CB4C0` rebases the node's `+0x1C` name and `+0x20` (when nonzero), `+0x24` vertices and
  `+0x28` faces (always), `+0x2C` sibling and `+0x30` child (when nonzero, each recursed), and each
  face's `+0x08` (when nonzero), `+0x0C` indices (always) and `+0x10` texture name (when nonzero).
  Nothing is bounded.
- `0x4CB370`, at the end of every node: when the selection primitive `+0x0C` is not −1 and there
  are faces, face `[sel]` and face 0 swap their 32 bytes and `+0x0C` becomes 0; faces `[1, n)` are
  then bubble-sorted ascending by `Σ y / vcount` (a 32-bit sum, `idiv` truncating), equal keys
  keeping their order. A face of 0 vertices divides by zero (no stock face has one: MEASURED).
- `0x4CB590`: every vertex's X and Z and the node's `+0x10`/`+0x18` negated, recursively.
  [DISASSEMBLED 2026-10-27, `0x4CB590..0x4CB5EC`: `neg` of each vertex's `+0` and `+8` over `+0x04` vertices
  at `+0x24`, then of `+0x10` and `+0x18`, recursing into the sibling `+0x2C` and looping into the child `+0x30`.]
  The negation is a half turn about Y, so a model the engine holds is the file's turned by `0x8000`, and
  a body turn of heading `h` (`piece_local`'s Y rotation, `(c, -s; s, c)` on (x, z)) draws the file's
  model turned by `h + 0x8000`. MEASURED in a skirmish 2026-10-27: an ARMCK walking toward +x reads
  heading `+0x66` `0xBE2E`..`0xBFE7` (`0xC000` once settled), a scenario facing of 90 places one at
  `0xC000` and of -90 at `0x4000`, and structures placed at the default facing read `0x7A3C`..`0x834E`,
  the engine's jitter about `0x8000`. The in-game wiki's stage poses the engine-held nodes with the
  record's yaw and its mockup turns the file's mesh by the yaw after that half turn (`gfx.js` `held`);
  the two draw the same model, which the live engine's ARMMOHO confirms (its crane box toward +z).
- **The binder `0x42A140(node, name)`** (re-read for the landing at `0x42A195..0x42A295`): for each
  face with a texture name it clears FF_TEAM (bit 2); takes the **first GAF of the texture bank**
  holding the name (`0x4B8D40`, `_stricmp`, the first sequence of that name); else `logos.GAF`,
  setting FF_TEAM only for exactly 10 frames (`0x42A1F2`); else writes `+0x00 = 0xD1` and FF_FLAT
  and stops (`0x42A204..0x42A20F`: the store of `0xD1` is `0x42A207`, FF_FLAT bit 0 is OR-ed into `+0x1C`). A sequence of more than one frame gets the anim state `0x4B8B30` writes (u16 `+0x10`
  = 0, u16 `+0x12` = `[seq+0x2C]`, byte `+0x14` = `[seq+2]`, `+0x18` = the sequence) and FF_ANIM,
  and a face without FF_TEAM has that state's address appended to the animated-face list `main+0x148EB`
  (`0x42A232..0x42A282`), which `0x415B30` steps from the game loop ([render](render.md), *Which
  pieces animate*);
  otherwise `+0x10` = `[seq+0x28]` and FF_ANIM cleared. A face with no texture name is not touched.
  A sequence of 0 frames reads past its table (the loader takes such a sequence as a miss).

**The texture bank `0x42A440`**, per level on the loader thread (`0x49189D`): it enumerates
`"textures\*.GAF"` (`0x503720`, `0x50372C`, `0x502E38`), counts the listing with `0x4BC930`, sets
the bank count to **count − 1** (`0x42A480`), skips `logos.GAF` (`0x503704`, `_stricmp` at
`0x42A4CD`) and loads every other entry through the builder and `0x4B8C60`. With no `logos.GAF` in
the folder the last GAF loaded is never searched. `logos.GAF` is a second bank, `textures\logos`
(`0x504734`) loaded once at init by `0x4318C0` (`0x491486`). MEASURED: 10 bank GAFs on retail. The bank holds the files in
listing order (`0x42A4AD`, `0x42A504`) and the binder searches it from index 0 (`0x42A1A8..0x42A1C9`), `0x4B8D40` returning a
file's first sequence of that name, so of two GAFs holding one name the first listed wins [DISASSEMBLED 2026-11-06].

**The GAF in memory, `0x4B8C60`**: the file rebased in place, nothing decoded. The sequence count
is the **signed** i16 at `+4`; each sequence's frame entries (`+0x28`, stride 8) have only their
first dword rebased; each frame's `+0x10`, and, when its sub-frame count is nonzero, each
sub-frame offset and that sub-frame's `+0x10`. The sub-frame count is the **byte** at `+0x0A`
(re-read for the landing at `0x4B8CC0`).

**A feature**, `LoadFeature 0x4224B0`: the first TDF of `0x4BCB50("features", "*.tdf")`
(`0x502C7C`, `0x502C88`) that holds the section (the loop `0x4224C9..0x4224F3` walks the TDF
pointers from `[0x511FB4]+4` to `+8` and asks each `0x4C3410(section)`; a hit leaves for
`0x422DBB`); its GAF `anims\<filename>.GAF` (`0x502E30`), its
model `objects3d\<object>.3DO` through `0x42A2C0`.

**The folder names a mod renames in place** (`.data`, every reference passes them as a path or
pattern [INFERRED: none writes them]): `units` `0x503920`, `textures` `0x503720`, `logos`
`0x504734`, `logos.GAF` `0x503704`, `objects3d` `0x5036E4`, `scripts` `0x503740`, `anims`
`0x502E30`, `features` `0x502C7C`, the weapons `0x50392C` and their pattern `0x503934` (DISASSEMBLED: the
pattern pushed at `0x42A8EC` and `0x42E350`, the name at `0x42A98B` and `0x42E39B`, the two weapon loads), `ai` `0x504B10`
(MEASURED 2026-11-06 by listing every string each mod's table changes: `weaponE`, `WeaponM`, `weaponP`, `ZWeapon`, and
`aE` and `zi`; no v1 mod renames `features`). Escalation renames `units` to `unitsE`; TA Zero `units`,
`textures`, `logos` and `logos.GAF` to `ZUnits`, `Textures`, `logoz`, `logoz.GAF` (MEASURED on
the compatibility fixtures' executables). The `language` value `0x51FB50` (above, the path
builder) is set once by WinMain's init.

**Where the loader pushes each name** [DISASSEMBLED 2026-11-17, each site `68 <VA>` read from
`pristine/TotalA.exe.pristine`]. The wiki's install loader reads every one of these strings out of the
running mod's image through the sites below and refuses an image whose site does not hold its push
(`tools/wiki/tavfs.py`, `PROFILE_STRINGS`; `tools/tasim/tasim_load.c` follows the same reads). A path is
built by `0x4290F0(buf, folder, name, ext)` unless the row says otherwise.

| name | VA, text | pushed at | the read |
|---|---|---|---|
| the archive patterns | `0x5028CC` `rev%s.GP3`, `0x5028C4` `*.CCX`, `0x5028BC` `*.UFO`, `0x5028B4` `*.HPI` | `0x41D4EC`, `0x41D540`, `0x41D57A`, `0x41D5B4` | InitTAHPIAry `0x41D4C0`; the first formatted by `0x4E42B0` at `0x41D4F2` with `31` (`0x5028D8`, pushed at `0x41D4E0`) |
| `units` | `0x503920` `units` | `0x42AA25`, `0x42AB68`, `0x42ABDC`, `0x42D6F1` | the pre-scan `0x42A8D0`'s listing path (built at `0x42AA2B`, listed by `0x4BCA30` at `0x42AA4F`), its per-file open (`0x42AB3E..0x42AB6E`), its `.OVR` open (`0x42ABE2`), and the level's re-read in `0x42D2E0` (`0x42D6E9..0x42D722`) |
| `*` | `0x50372C` | `0x42AA1C`, `0x42DD03` | the unit listing above; the download listing (`0x42DCFE..0x42DD34`) |
| `FBI` | `0x503928` | `0x42AA17`, `0x42AB3E`, `0x42D6CF` | the three unit sites above |
| the weapons folder | `0x50392C` `Weapons` | `0x42A98B`, `0x42E39B` | each listed weapon file's open: the pre-scan's (`0x42A980..0x42A99B`) and the level's weapon load `0x42E310`'s (`0x42E391..0x42E3A1`) |
| the weapon listing | `0x503934` `Weapons\*.tdf` | `0x42A8EC`, `0x42E350` | the pattern `0x4BCA30` lists in the same two |
| `TDF` | `0x50341C` | `0x42A980`, `0x42E391`, `0x42D2F3`, `0x42D937`, `0x429EA3`, `0x42DCFE`, `0x42DDA3` | the two weapon opens, moveinfo, sidedata at the level's load and at the menu's, the download listing and its opens |
| `gamedata` | `0x503360` | `0x42D301`, `0x42D945`, `0x429EB1` | moveinfo's folder and sidedata's |
| `moveinfo` | `0x503F48` | `0x42D2F8` | the move classes, built at `0x42D307` (`0x42D2F3..0x42D307`) |
| `sidedata` | `0x503410` | `0x42D93C`, `0x429EA8` | the sides, built at `0x42D94B` (`0x42D937..0x42D94B`) and at `0x429EB7` (`0x429EA3..0x429EB7`) |
| `download` | `0x503730` | `0x42DD0E`, `0x42DDB0` | the listing's path (built at `0x42DD24`) and each listed file's open (`0x42DDA3..0x42DDB6`) |
| `guis` | `0x502820` | `0x42D82A`, `0x41AD2C` | the page probe `0x42D824..0x42D83F` (built at `0x42D830`, sized by `0x4BBC40` at `0x42D83A`) and the page loader `0x41AD17..0x41AD5F` (built at `0x41AD4B`, sized at `0x41AD58`; a size of 0 falls through to the side's `%sDL` page, `0x502818` pushed at `0x41AD8E`) |
| `GUI` | `0x502828` | `0x42D824`, `0x41AD17` | the same two |
| `features`, `*.tdf` | `0x502C7C`, `0x502C88` | `0x422324`, `0x42231F` | `0x4BCB50(features, *.tdf, -1, 1)`, its arguments set at `0x422310..0x422335` and the call at `0x422339` (`0x422310..0x422331` in the loaders' comments) |
| `scripts`, `COB` | `0x503740`, `0x503EC8` | `0x42D8DF`, `0x42D8D5` | a type's script from its UnitName (def `+0x20`, `lea` at `0x42D8D2`), built at `0x42D8E5` and loaded by `0x4B2450` at `0x42D8EF` |
| `objects3d`, `3DO` | `0x5036E4`, `0x5036F0` | `0x42D753`, `0x42D74D` | a type's model, built at `0x42D759` and loaded by `0x4CB560` at `0x42D766` |
| the Copyright reference, the year template | `0x5038CC`, `0x50390C` | `0x42AABF`, `0x42AAB7` | the pre-scan's `strstr` of the template in the reference; then `mov eax,[0x50390C]` at `0x42B102` and `mov esi,0x5038CC` at `0x42B107` for the compare ([keys](keys.md), the pre-scan) |
| the Copyright default | `0x5037BC` | `0x42B0E6` | the default `0x4C48C0` copies at `0x42B0FD`, `0x80` bytes, for an FBI without `Copyright` (`0x5037B0`) |

**The level's re-read of a type** (`0x42D6E9..0x42D722`): the path is built at `0x42D709` from the def's
UnitName, sized by `0x4BBC40` at `0x42D713`, and only a size above 0 reaches the FBI reader `0x42BF40` at
`0x42D722` (`je` past it at `0x42D71A`), so a type whose own file is empty or missing keeps what the pre-scan
wrote [INFERRED from the skip]. Two
types of one UnitName (Total Mayhem's `tronmakenuke.fbi` names `EMPMAKENUKE`) are both re-read from the one
file of that name (MEASURED 2026-11-13, `tools/tasim/defcheck.py`). **One byte of a name**: the Total Mayhem
list the profile's test models patches `0x503932` and `0x50393A` (file offsets `0x101F32`, `0x101F3A`), the
last byte of `Weapons` in each of the two weapon strings, to `M` -- `WeaponM` in both.

**Not established**: run-time patches of these strings by a DLL (TADR's, the loaders); whether a
mod adds a file layer of its own. The loader reads what the engine mounted at the wiki's first
open: an archive mounted later in the process (a RESTART's `0x41D4C0`) is not seen.

### DirectDraw recreation and the borderless handoff [DISASSEMBLED + MEASURED 2026-10-04]

All addresses below are from the pristine executable. Direct call sites are from a full-image
`objdump -d -M intel` scan; runtime return addresses are from temporary proxy boundary logs.
The full protocol, captures, controls and unresolved compositor timing are in
[[Impure GitHub] fullscreen-handoff](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/fullscreen-handoff.md).

| Address | Established behaviour and ownership |
|---|---|
| `0x4B4FF0` | **`DDrawReleaseObjects` [INFERRED name]**, stdcall(program*), `ret 4`. Tests `program+0x84` for nonzero, then releases and clears palette `+0x94`, attached backbuffer `+0x8C`, primary `+0x88`, clipper `+0x90`, and device `+0x84`, in that order. Does not destroy the game HWND at `+0x40`. Four direct callers: `0x4B5574`, `0x4B5C45`, `0x4B61BC`, `0x4CBB46`. |
| `0x4B5061` / `0x4B5064` | The final device's vtable `+8` Release call / return address inside `0x4B4FF0`. Measured: proxy global ref reaches zero at game entry here, so the renderer join and `g_ddraw` reset happen before the next engine resize. |
| `0x4B5510` | **`DDrawDeviceCreateAndCaps`**, corpus name, stdcall(fullscreen), `ret 4`. Calls `0x4B4FF0` at `0x4B5574`; then resizes the existing HWND before `DirectDrawCreate` at `0x4B55FB`. Direct callers: `0x4B5924`, `0x4B592C`, `0x4B5971`, `0x4B5C3B`, `0x4B5CF3`, `0x4B6250`. Owns recreation of `TAProgram+0x84/+0x88/+0x8C/+0x90/+0x94`; see [[Impure GitHub] resolution](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/resolution.md) §1.2. |
| `0x4B55D7` / `0x4B55DD` | `SetWindowPos` import call / return address; HWND `TAProgram+0x40`, size `+0xD4/+0xD8`, flags 6 (`SWP_NOMOVE \| SWP_NOZORDER`). Measured after final Release: proxy ref=0, tracked HWND=NULL, actual HWND unchanged. Before the lifetime-property fix, the resize guard was skipped; the same top-level X client shrank 1280×1024 → 1024×768 → 1280×1024, with 13.37 ms between its two size events. |
| `0x4B5940` | **`NewTAScreen`**, corpus name, stdcall(w,h), `ret 8`. Writes `TAProgram+0xD4/+0xD8`, reads bit 1 of `+0xF0`, calls `0x4B5510` at `0x4B5971`. Three direct callers: `0x491B0B` (leave game), `0x4980B7` (loading screen), `0x4983EA` (desired game mode). |
| `0x4B5613`, `0x4B5639` / `0x4B563C` | The replacement device's SetCooperativeLevel (`0x53`) and SetDisplayMode / return address; mode takes `TAProgram+0xD4/+0xD8` and hard-coded bpp 8. Runtime: same HWND `00020058`, proxy borderless state `windowed=1, fullscreen=1`, device mode 1024×768, presentation target 1280×1024. These calls follow the escaping resize. |
| `0x4B6700`, `0x4B6710` | Current **logical** mode width/height getters [INFERRED names], no arguments, plain `ret`. Read `TAProgram*` at `0x51FBD0`, then `+0xD4` / `+0xD8`; no Win32 screen-size query. The loading comparisons therefore read shell 640×480, not the actual 1280×1024 borderless client. Width's 14 direct callers: `0x41CCE9`, `0x46BCA5`, `0x49121B`, `0x491A8F`, `0x494A47`, `0x498044`, `0x498362`, `0x4A823E`, `0x4A826C`, `0x4A82A0`, `0x4A82B3`, `0x4A833E`, `0x4ABF06`, `0x4C648F`. Height's 17: `0x41CCF6`, `0x467DE4`, `0x46A284`, `0x46A8E0`, `0x46AD69`, `0x49122C`, `0x491A9B`, `0x498050`, `0x498375`, `0x4A8252`, `0x4A828C`, `0x4A82C7`, `0x4A82DA`, `0x4A834F`, `0x4A84F9`, `0x4ABF1A`, `0x4C649C`. Full-image direct call/jump scan found no direct jumps to either. |
| `0x498342..0x4983EA` | The loading handler tests `main+0x38D75` bit 1; clear goes to the loading-frame path `0x4984DD`. Set compares current width/height through `0x4B6700` / `0x4B6710` against desired `main+0x37F1B/+0x37F1F` at `0x49836D` / `0x498380`. A mismatch frees `main+0x37E1B`, calls the surface restore helpers `0x4C61F0` / `0x4C62C0`, requests a resize at `0x4983D1`, then calls `NewTAScreen` at `0x4983EA`. Both resizes are now blocked through the actual window-lifetime property; the inner resize escaped the old ref/hwnd guard. Matching 640×480 skips recreation: measured no long end-of-load presentation gap. |

**The loading screen.** Game entry, `0x498109..0x498156`: `0x4290F0(&path, "palettes" (`0x5031BC`),
"guipal", …)`, `0x4BBE50(path)` loads the file, then **`0x4AC7D0(GUIInfo, main+0x143A7, data)`**
(`ret 0xC`) copies its 256 entries to `GUIInfo+0xB2` (`main+0x5CB`) and rebuilds the 256-byte
LUT at `GUIInfo+0x8B2` (**`main+0xDCB`**) by nearest RGB match of each `guipal` entry against the
live table (`0x4AC7FF..0x4AC88F`: `|ΔR|+|ΔG|+|ΔB|`, minimum seeded at `0x98967F`) — **so
`guipal` is the GUI's logical palette and touches the live table not at all**; `MEM_Free(data)`;
`0x4B6340()` → `main+0x38A37`. Then, the viewport rect written (`0x4981C9..0x498237`),
**`0x4288D0("loadgame2bg", 0, 0, 0)`** at `0x49823D` — `ret 0x10`, and not the palette init
[[Impure GitHub] resolution](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/resolution.md) §2.2 called it. Its second argument (`[esp+0x38]` at `0x4288D3`,
tested at `0x4288DC`) gates a blank-and-present: non-zero makes `main+0x37E1B` the back buffer
(`0x4C69A0`, `0x4288F5`), fills it (`0x4C6890`, `0x4288FC`) and flips (`0x4C63A0`, `0x428901`);
zero, as here, skips all three [DISASSEMBLED 2026-09-29; no flip returning to `0x428906` runs
inside a load, MEASURED the same day]. It looks the name up in a ten-deep most-recent-first
cache of decoded backgrounds (`0x428912..0x428954`; a hit moves the record to the front and
skips the load, `0x428956..0x4289BC`) and on a miss loads the PCX (`0x429290`, `0x4289DE`, with
its own first argument, the name pointer, re-read at `0x4289D3` from `[esp+0x4C]` and pushed
as is, so an observer on the loader's return `0x4289E3` can tell a caller's name by its address
[DISASSEMBLED 2026-10-02]) into
it, unless `main+0x391F1` is 6 (`0x4289F1`, no insertion) (records of 0x28 bytes from `0x5120B8`,
the surface at `+0`, the name at `+4`; the oldest is `SurfaceFree`d and its name `MEM_Free`d at
`0x428A04`), and with no GUI screen on top (`main+0x531` zero, tested at `0x428A7F`) and its fourth
argument zero (`0x428A70`) stores the surface in **`main+0x11EB`** (`0x428AB2`) and its name at
`main+0x11EF` (`0x428AB0`, when the name is non-null); with one on top it hands
the surface to `0x4AB290(GUIInfo, surface)` instead and stores nothing. 42 callers, the shell's
`FrontendX` background among them (`0x478F19`). The surface is a `0x4C69F0` object tagged
`"bitmaps\loadgame2bg.PCX"`, 640×480 [MEASURED 2026-09-29, `gui trace: alloc`]. How the picture
then reaches the frame is *The loading frame*, below.

**Background-cache helpers [DISASSEMBLED 2026-10-05].** `0x428730` walks the ten
`0x28`-byte records from `0x5120B8` to the exclusive end `0x512248`. A non-NULL
surface is freed through `0x4C6AC0` at `0x428741`, and its name through `0x4D85A0`
at `0x42874A`. It clears a matching `main+0x11EB` at `0x428763` and a matching
active GUI screen's background pointer `screen+0x24` at `0x428781`, then zeroes
the record. Direct callers are `0x4916F6` and `0x49835D`. `0x4287B0`, called at
`0x491635`, initializes that cache with 100 zero dwords. The name lookup
`0x4287D0` walks the cached names at `0x5120C0` with the same stride and returns
the associated name pointer at `0x5120BC`; no direct CALL to its entry was found.
That negative result does not exclude an indirect caller. None of these helpers
writes the adjacent `main+0x11E7` gadget-status latch.

## The movie player — mapped by us [DISASSEMBLED + MEASURED 2026-09-26]

The movies are Smacker streams, `Data/1.ZRB` … `5.zrb`, 640×240 at 30 fps (`ffprobe` on the
retail files: `1.zrb`, the intro, is 599 frames and opens with a fade from black; `2.zrb` is
4 058). The decoder's own header reports **480** rows for them (`smk+8`, logged by the DLL), and
the engine's frame shows every second row black: the 240 rows go to alternate lines of a
640×480 box. That look is the engine's own picture, not a renderer artefact.

| address | what | established |
|---|---|---|
| `0x430DEC` | the settings loader reads `PlayMovie` (`0x504398`) into `main+0x3923D`; an absent value stores 1 (`0x430E0E`) | DISASSEMBLED |
| `0x426F06` | the shell's start tests `main+0x3923D`; non-zero plays `"1.zrb"` (`0x50329C`) at `0x426F13`, sets the frontend state `main+0x2BBE` to 1 (`0x426F36`), clears the field (`0x426F5F`) and calls `REGISTRY_SaveSettings 0x430F00`, which writes it back at `0x431723`. From state 1 the frontend plays the cinematic `2.zrb` next: with `PlayMovie` 1 a launch shows `1.zrb` and then `2.zrb`, once | DISASSEMBLED; the cinematic MEASURED |
| `0x426F74` | with `PlayMovie` 0: unless the game was lobby-launched (`main+0x39245`, set by `-c`/`-n`, `cmdline-options.md`), `0x426F81` plays `"1.zrb"` alone and sets state 2 (`0x426FBD`). **So the intro plays at every plain launch that finds `1.zrb`**, and `PlayMovie` only adds the cinematic | DISASSEMBLED + MEASURED |
| `0x4271FE..0x4272AA` | the player's other callers, `2.zrb`–`5.zrb`, reached through the frontend's jump table at `0x4285A0` (entry 0 is `0x4271FE`, `"2.zrb"`). The main menu's INTRO button plays `2.zrb` alone [MEASURED]; which screens reach `3.zrb`–`5.zrb`: not traced | DISASSEMBLED |
| `0x426780(name)` | the player: makes the offscreen the back buffer and flips it once (`0x4267D4`, returning to `0x4267D9`) before anything is decoded, so a movie begins with an ordinary flip; builds the movie object, `operator new(0x5B8)` (`0x4267E0`) and ctor `0x47BDF0`; stores it at `main+0x38D7B` (`0x426817`) and runs the loop from `0x426829` (its only call). After it, the object is destroyed (`0x47BF20`, the only close of its Smack) and freed (`0x426845`); while the loop flag `main+0x39241` is set the player goes back to `0x4267E0` with no flip, so the field dangles between that free and the next store and no flip runs there; otherwise it clears the field (`0x42685C`) and clears and flips the offscreen once more (`0x426892`) | DISASSEMBLED |
| `0x47C6C0` | the loop, `this` = the movie object. While `[obj+8]` is 0: `PeekMessageA` (`0x4FC2D4`) with `PM_REMOVE`; a `WM_CHAR` ends the movie (`[obj+8] = 1` and the loop flag `main+0x39241` cleared); `WM_SYSKEYDOWN` `VK_F4` ends it the same way and calls `PostQuitMessage(0)` (`0x47C762`). With no message, `SmackWait` (`0x47C731`) and, when it answers 0, the frame routine at `0x47C741` (its only call) | DISASSEMBLED |
| `0x47C3A0(hwnd)` | the frame routine. Nothing happens unless `GetFocus()` (`0x47C3A4`) is the argument window and `[obj+8]` is 0. A new palette (`smk+0x68` set, 256 RGB at `smk+0x6C`) is copied into 256 RGBX entries at `obj+0x10` (`0x47C3C8..0x47C3E9`) and handed to the palette's `SetEntries` through `[obj+0x544]+0x10` (`0x47C404`), before the decode; `obj+0x10` keeps it until the next. `*(main+0x37E1B)` (the offscreen) becomes the back buffer (`0x4C69A0`, `0x47C413`); `SmackToBuffer(smk, 0, (480 − H) >> 1, pitch [surf+8], H, bits [surf+0xC], 0)` at `0x47C441` aims the decoder at it, with `H = smk+8` and the unsigned `0x1E0 − H` of `0x47C434..0x47C43B`; `SmackDoFrame(smk)` at `0x47C44A` writes the frame; the flip `0x4C63A0` at `0x47C450` shows it. That is the routine's only call of the flip, so **a flip returning to `0x47C455` is a movie frame and nothing else**. After it, `SmackToBufferRect(smk, 1)` (`0x47C45A`) and the dirty rect at `smk+0x380..` compared with `smk+4`, the width (`0x47C47A..0x47C490`) | DISASSEMBLED |

**No drawing routine touches a movie frame.** The decoder writes the offscreen and the ordinary
flip presents it, so an observer of the engine's leaves sees nothing but flips. The DLL records
the frame at the flip itself (`gui-renderer.md` §25).

**`smackw32.DLL` is imported by ordinal** (ordinal base 1 in its export table). The fifteen IAT
slots from `0x4FC3E0`, with each export's `@n` checked against the pushes at its call:

| slot | ord | export | | slot | ord | export |
|---|---|---|---|---|---|---|
| `0x4FC3E0` | 21 | `SmackNextFrame` | | `0x4FC3FC` | 15 | `SmackSimulate` |
| `0x4FC3E4` | 19 | `SmackDoFrame` | | `0x4FC400` | 38 | `SmackSoundUseDirectSound` |
| `0x4FC3E8` | 23 | `SmackToBuffer` | | `0x4FC404` | 14 | `SmackOpen` |
| `0x4FC3EC` | 20 | `SmackSummary` | | `0x4FC408` | 17 | `SmackSoundOnOff` |
| `0x4FC3F0` | 27 | `SmackGoto` | | `0x4FC40C` | 32 | `SmackWait` |
| `0x4FC3F4` | 28 | `SmackToBufferRect` | | `0x4FC410` | 2 | `SmackBufferOpen` |
| `0x4FC3F8` | 18 | `SmackClose` | | `0x4FC414` | 5 | `SmackBufferNewPalette` |
| | | | | `0x4FC418` | 25 | `SmackColorRemap` |

**`GetFocus` (IAT `0x4FC2E0`) has two callers, both gates**: the frame routine above
(`0x47C3A4`), and the scroll poll's off-screen clamp (`0x41CF1C`, *The camera module*). The
import thunk `0x49F7C4` (`jmp [0x4FC2E0]`) has no callers. An instance whose window does not
have focus therefore sits in the movie loop without ever flipping, which is why the DLL's
armed input shield answers `GetFocus` with the game window.

**Palettes, from the files' frame-type tables** (bit 0 = the frame carries one): every retail
movie sets its palette at frame 0 only, and `5.zrb` (640×304) at frames 0 and 1.

**Pacing is `SmackWait`'s, and it follows the movie's audio clock** [MEASURED 2026-09-26, Wine,
the reference setup]. Into a PulseAudio null sink, a clock that runs in real time, every flip
interval of the intro was 30–37 ms (449 of 449 and 899 of 899 in two runs), the same with the
DLL's movie code on and off. Into Wine's ALSA `null` device the intervals scatter, again with the
movie code on or off: that device's clock is not real time. Under `NoDirectSound` nothing holds
the loop back: the launch's `1.zrb` has flipped all 599 frames before the renderer is up, and
`2.zrb`'s 4 058 go by in seconds.

### `0x4B5330` — the display-mode callback, and why `max_resolutions` is bounded [DISASSEMBLED 2026-09-24]

`stdcall(DDSURFACEDESC* desc, list* ctx)`, `ret 8`, handed to `EnumDisplayModes` by `0x4B5370`
(`call [vt+0x20]` at `0x4B54EB`). Its **only filter** is `desc+0x54 == 8` (the pixel format's
bit count); a match writes `{+0x0C width, +0x08 height, +0x18 refresh}` at `modes + count*12`
(`lea ecx,[ecx+ecx*2]` / `lea ecx,[edx+ecx*4]`) and increments `*ctx` — **with no bounds check**
against the `"DISPLAY MODES"` allocation, `0x4B0` bytes = 100 entries. It always returns 1
(`DDENUMRET_OK`). So the fork's mode list must never offer more than 100 descriptors: this DLL
sets `max_resolutions` 90 in code (`tagpu_cfg.c`, a static assert against 100), since cnc-ddraw's
default of 0 means no cap. The list object and the windowed path: [[Impure GitHub] resolution](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/resolution.md) §6.

## The registry — every call site, key and value — mapped by us [DISASSEMBLED + MEASURED 2026-09-25]

What the game asks of the registry. It was mapped for the test-mode registry store,
`tagpu_regstore.c`, which answers these calls from a file beside `TotalA.exe` in every tacli
test launch: a remote test folder's ([[Impure GitHub] tacli design](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tacli-design.md) §"The registry: a file in
the test folder") and a local instance's gamedir (§"The registry: a store per instance"). The disassembly is of
`pristine/TotalA.exe.pristine`. The values come from a logged run of the store under wine
(startup, the menus, a skirmish started through `tacli ui`): the DLL logs every key and value
the first time it is opened, read or written, with the answer.

### The imports, and every call through them

Nine ADVAPI32 imports, all by name, at the start of `.rdata`. Several sites load the slot into
a register once and call through it; the register is given with the load.

| IAT slot | function | call sites |
|---|---|---|
| `0x4FC000` | `RegOpenKeyExA` | `0x49EA8D`, `0x49ECF0`, `0x4B5151` |
| `0x4FC004` | `RegQueryValueExA` | `0x49EAB1`, `0x4B51B1`, `0x4B692D`, `0x4E2D2A`, `0x4E2DBA` |
| `0x4FC008` | `RegCreateKeyA` | `0x4E2C6A`, `0x4E2C7B`, `0x4E2C90` (`ebp`, loaded at `0x4E2C55`) |
| `0x4FC00C` | `RegOpenKeyA` | `0x4DA629`, `0x4DA69C` (`ebx`, `0x4DA610`); `0x4E2C17`, `0x4E2C28`, `0x4E2C3D` (`ebp`, `0x4E2C02`) |
| `0x4FC010` | `RegQueryValueA` | `0x4DA644`, `0x4DA6BA` |
| `0x4FC014` | `RegCreateKeyExA` | `0x4B68CB`, `0x4B68EE`, `0x4B690D` (`edi`, `0x4B689F`) |
| `0x4FC018` | `RegSetValueExA` | `0x49EACE`, `0x49ED17`, `0x4B6961`, `0x4E2D83`, `0x4E2E13` |
| `0x4FC01C` | `RegFlushKey` | `0x49EB63`, `0x49ED22` |
| `0x4FC020` | `RegCloseKey` | `0x49EB6E`, `0x49ED2D`, `0x4B51BE`, `0x4B6985`/`0x4B6990`/`0x4B699B` (`esi`, `0x4B697A`), `0x4DA65D`, `0x4DA6C9` (`ebp`, `0x4DA656`) |

**The import slots are the only way in** (negative results):

- the nine `jmp [slot]` thunks (`0x49F83C..0x49F854`, `0x4FB422..0x4FB434`) have no caller: no
  relative call or jump reaches them, and no absolute pointer to them is in the file;
- no registry function is looked up by name: the only strings of the exe that name one are the
  import table's;
- `RegFlushKey` is called only on the CD autoplay key (below). TA never flushes its own key.

### The six sites

1. **The CD autoplay verb** — in `0x49E830` [INFERRED: WinMain; its one caller is `0x49EDDD`,
   the call TADR hooks as the entry point]. At startup (`0x49EA67..0x49EB6E`, right after
   `UIPipelinesInit 0x491200` at `0x49EA62`) it opens `HKLM\SOFTWARE\Classes\AudioCD\shell`
   (`0x5097B0`) with `KEY_ALL_ACCESS` (`0xF003F`), and skips everything below if the open fails
   (`jne 0x49EB74`). If the key has a default value (read into 50 bytes), it sets the default to
   the empty string (`0x5119B8`, a zeroed `.data` string that other sites push as `""`), which
   turns CD autoplay off while the game runs. If TA's own `cdshell` (`0x5097A8`, read through
   `0x42F980`) is empty, it saves the old default there (`0x42F960`, REG_BINARY). Then it
   flushes and closes. At exit (`0x49ECDB..0x49ED6A`, after the message loop) it reopens the
   key the same way, writes the saved default back, flushes, closes, and saves an empty
   `cdshell` (`0x49ED65`).
2. **The DirectX version check `0x4B5070`** (one caller, `0x4266A0`; its warning is the one
   `tagpu_patches.c` patches out at `0x4266A7`): `RegOpenKeyExA(HKLM, "Software\Microsoft\DirectX",
   KEY_READ)` at `0x4B5151`, one read of `InstalledVersion` (`0x4FDB80`) or `Version` (`0x4FDB78`),
   chosen at `0x4B5169`, at `0x4B51B1`, and a close. Read-only.
3. **The settings accessor `0x4B6880(subkey, name, data, size*, type, read)`**, `ret 0x18`. It
   opens three levels with `RegCreateKeyExA` from `HKCU`: `Software` (`0x509ED0`), `Cavedog
   Entertainment` (`0x509EB8`), then `subkey`, asking for `KEY_READ` (`0x20019`) when reading
   and `KEY_WRITE` (`0x20006`) when writing, so **a read creates the keys it does not find**.
   Then it calls `RegQueryValueExA` with no type pointer (success and `ERROR_MORE_DATA`, 0xEA,
   both count as success) or `RegSetValueExA(type, data, *size)`, and closes all three. The
   callers pass the section `Total Annihilation` (`0x5032E8`), except the six values of each
   skirmish player, whose section is `Total Annihilation\Skirmish` (`0x503300`): six callers of
   the dword read from `0x430C40` on and six of the dword write from `0x43161B` on. The two
   pushes that name the key are `68 D0 9E 50 00` at `0x4B68B1` (`Software`) and `68 B8 9E 50 00`
   at `0x4B68E8` (the root), its rights chosen at `0x4B688E..0x4B68A5` and its three creates at
   `0x4B68CB`, `0x4B68EE` and `0x4B690D`. **The root is a string, not the code**: every exe of the
   compatibility setups carries the stock pushes, and each names its root in the string at
   `0x509EB8` -- `Cavedog Entertainment` in retail, Total Mayhem's and ProTA's exes (md5-identical
   to retail) and Twilight's, `TA Esc` in Escalation's, `TA Zero` in TA Zero's (read 2026-11-13 from
   `pristine/TotalA.exe.pristine` and the seven fixture exes) -- while the Patch Loaders of Total
   Mayhem and ProTA write `TotalM` and `ProTA` over it in their `DllMain` (MEASURED 2026-11-13: the
   string read back in a running game, `tools/tasim/engrun.py` `engine_reads`, and the store's alias
   line). Because a read creates every level, a root the registry refuses to create reads no setting
   at all: the start-up's `gamespeed` falls back to 10 ([sim](sim.md), *The scheduler, the clock and the test pacing*) and the
   skirmish's map and seats are the defaults. In a test launch Impure's store serves
   `HKCU\Software\<the root at 0x509EB8>` as its own key ([[Impure GitHub] settings](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/settings.md),
   *TA's key wherever the exe names it*). Its
   wrappers:

   | wrapper | what | callers |
   |---|---|---|
   | `0x4B6860`, `0x4B69B0` | read raw bytes into `buf` (size in and out) | 1 (`0x42F980`), 6 |
   | `0x4B69D0` | read a dword | 61 |
   | `0x4B6A00` | write REG_BINARY | 1 (`0x42F960`) |
   | `0x4B6A20` | write a string (REG_SZ, `strlen + 1`) | 7 |
   | `0x4B6A50` | write a dword (`SaveSetting`) | 92 |

   **Escalation GOLD 10.2.0 variant [DISASSEMBLED 2026-09-28]:** the same accessor's
   `0x4B68B1` still pushes `Software` at `0x509ED0`, but `0x4B68E8` pushes `TA Esc` at
   `0x509EB8`. The skirmish caller `0x430C3B` still supplies `0x503300`, so the effective
   key is `HKCU\Software\TA Esc\Total Annihilation\Skirmish`, independent of TADR. A mod chosen
   by `mod=` reads under its own exe's root too: the mod loader lays the exe's image over the
   process's (`tagpu_modload.c`, `put_image`), before the startup's registry load [INFERRED from the
   measurement that follows]. MEASURED
   2026-11-12 (`tacompat.py wine --impai-survey`): Escalation's `managed-escalation` row, whose
   `TotalA.exe` on disk names `Cavedog Entertainment`, played the skirmish saved under
   `Software\TA Esc` and saved its settings back there at the level load.
   `0x50DDF4` also contains the combined root string. The option accessor `0x49F5A0`
   formats the executable directory with `0x5098A0` at `0x49F5CE`; in this executable
   that format is `%s\taesc.ini`, not retail's `%s\totala.ini`. Its
   `GetPrivateProfileIntA` call at `0x49F5F9` reads the `Preferences` section
   (`0x509894`). A test which edits retail's settings is therefore not configuring ESC.
   The highest-ID fixture observed the consequence: retail-key/ini edits left the match
   at 1000 units per player with player nine absent. See [[Impure GitHub] the COB gate](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/cob.md).

   **The options file's name is the string at `0x5098A3`** [DISASSEMBLED 2026-11-03]: the tail
   of the format `0x5098A0` (`%s\totala.ini` in retail), whose one reference in `.text` is that
   `push 0x5098A0` at `0x49F5CE`; no instruction names `0x5098A3` itself. In retail it is
   `totala.ini`, followed by three NULs, so the name has 12 characters and a NUL of room before
   the next string at `0x5098B0`. The Community Patch Loader's `ConfigFileName` writes it at start
   ([[Impure GitHub] deep-patch-loader.md](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/deep-patch-loader.md)), and TADR names its own ini from it and the
   exe's directory (`TAIniStr`, `HardCodeFunctions.cpp:799`); the names measured on the setups
   are `taesc.ini` (Escalation GOLD 10.2.0), `tazero.ini` (TA Zero alpha 5), `ta.ini` (Twilight,
   gammata's) and `totala.ini` in the ProTA and Mayhem exes, which their loader rewrites to
   `ProTA.ini` and `mayhem.ini`. The strategic icons read it in the running process, within 33
   bytes, to find a mod's TADR icon set ([[Impure GitHub] strategic icons](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/icons.md), *Mod icon
   sets*).

   The dword wrappers carry the options: the loader `0x42F9A0` and the saver
   `REGISTRY_SaveSettings 0x430F00` ("The Visuals options the store owns" above). `0x42F980` and
   `0x42F960` are the raw read and the binary write with the section bound, used for `cdshell`,
   `language` (read at `0x49E9F7`), `CDLISTS` (read at `0x490F58` and `0x491412`, written at
   `0x490FD1` and `0x4916F1`) and the multiplayer connection values (`TCPADDR`, `SERBAUD`,
   `SERPORT`, `MODEMNUMBERS`, …).
4. **Open a document, `0x4DA5B0(hwnd, file)`**: `ShellExecuteA(hwnd, "open", file, NULL, ".",
   SW_SHOWNORMAL)` at `0x4DA5DD`. When that fails, it reads the file type's association from
   `HKCR` by hand: `RegOpenKeyA` on the extension (found with `strrchr(file, '.')`) and
   `RegQueryValueA` for its class, then `%s\shell\open\command` (`0x50D318`) and
   `RegQueryValueA` for the command, and runs that (`0x4DA730`). Read-only. Callers `0x4DF974`
   and `0x4E132A` [screens not identified]; the logged runs never reached it.
5. **A registry-key object, `0x4E2BE0(this, read, subkey, section)`**, `ret 0xC`. It opens
   (`RegOpenKeyA`, for reading) or creates (`RegCreateKeyA`, for writing)
   `HKCU\Software\Cavedog Entertainment` (`0x50DDF4`, pushed at `0x4E2C0D` and `0x4E2C60`; Escalation's
   exe holds `Software\TA Esc` there and TA Zero's `Software\TA Zero`, each its own `0x509EB8` root,
   and Total Mayhem's loader writes its root at `0x50DDFD` [DISASSEMBLED 2026-11-13 in the loader]), then `section` (the string at
   `*0x529E80` when NULL), then `subkey`. Its four constructions name the engine library's own
   keys [INFERRED from the names]: `CavedogLibrary` (`0x50D74C`) with `PerformanceSettings`
   (`0x50DD84`) at `0x4E1B26` and with a computed subkey at `0x4E053A`, and `Cavedog library`
   (`0x50DE40`) with a computed subkey at `0x4E3140` (reading) and `0x4E3481` (writing). It keeps the last handle at `this+0` and the direction at `this+4`, and
   **never closes any of the three**: no `RegCloseKey` is reached from it or its methods, so
   every construction leaks three handles. Its value methods clamp: `0x4E2D00` (signed) and
   `0x4E2D90` (unsigned) read a `REG_DWORD` of exactly 4 bytes and clamp it to `[min, max]`, or
   return the default; `0x4E2D70` and `0x4E2E00` write a `REG_DWORD`. The exchangers `0x4E2E20`,
   `0x4E2E60`, `0x4E2EA0`, … pick the read or the write on `this+4`, so one routine both loads
   and saves a record. The logged runs never reached it: no key under either section was
   opened.
6. **The `-r` switch** reaches the registry through no import of its own: the handler
   `0x49F249` loads `dsetup.dll` (`0x4FDAC0`) and calls `DirectXRegisterApplicationA`
   (`0x4FDAA0`, found with `GetProcAddress`), which writes DirectPlay's application key through
   `dsetup.dll`'s own imports, then quits ([[Impure GitHub] command-line options](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/cmdline-options.md)). In
   test mode `tagpu_patches.c` points two entries of the switch's jump table `0x49F494` (indexed
   through the byte table `0x49F500`, `jmp [ecx*4+0x49F494]` at `0x49EF33`) (`0x49F4B8` for `R`,
   `0x49F4EC` for `r`, both `0x49F249`) at the loop tail `0x49F461`, where every unknown letter
   goes (entry 26, `0x49F4FC`). The parser is `CmdlineArgsNormalize 0x49EE30` (called at
   `0x49E8D2`, its token loop head `0x49EED3`); the same rule is what lets tacli's token
   `-xtacli-test` through untouched ([[Impure GitHub] command-line options](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/cmdline-options.md)).
   **MEASURED**: `TotalA.exe -r` in a test-mode instance logged `the -r switch (DirectPlay
   registration through dsetup.dll) is ignored` and stayed in its front end until stopped 45 s
   later; stock, the switch quits.

### What the game reads and writes [MEASURED 2026-09-25]

The logged run, all under `HKCU\Software\Cavedog Entertainment\Total Annihilation`:

- **Read and written** (52 values): `Interface Type`, `DisplaymodeWidth`,
  `DisplaymodeHeight`, `side`, `Difficulty`, `scrollspeed`, `Single`/`Multi`/`Skirmish` ×
  `CommanderDeath`, `Mapping`, `LineOfSight`, `LOSType`, `SkirmishDifficulty`,
  `SkirmishLocation`, `SkirmishMap`, `screenchat`, `damagebars`, `Sound Mode`, `MixingBuffers`,
  `RestoreVolume`, `Anti-Alias`, `Shadows`, `FeatureShadows`, `VehicleShadows`, `Shading`,
  `DitheredFog`, `Gamma`, `SwitchAlt`, `Password`, `Nickname`, `Game Name`, `textlines`,
  `textscroll`, `mousespeed`, `gamespeed`, `unitchat`, `unitchattext`, `musicmode`, `cdmode`,
  `ackfx`, `buildfx`, `speechfx`, `fxvol`, `musicvol`, `clock`, `PlayMovie`; and
  `FixedLocations`, written without being read.
- **Read only**: `CDLISTS`, and, absent in that key, `language`, `Image Output Directory`,
  `Movie Output Rate`, `NumSkirmishPlayers`, `DisplaymodeDepth`, `AllMissions`.
- **`Skirmish\`**: `Player0..3` × `Controller`, `Side`, `Color`, `AllyGroup`, `Metal`, `Energy`,
  read and written (24 values).
- Outside the key: the CD autoplay key (refused in test mode, so `cdshell` was never reached)
  and the DirectX version (passed through, read-only).

The store's counters at its last rewrite of the file in that run (a stopped game logs no exit
line): 424 opens, 164 reads (11 of them absent) and 48 writes. The accessor (site 3) opens the
keys again for every value, hence the opens.

**`MixingBuffers` is the settings store's value, written into the registry by the game.** The
loader reads it at `0x42FE4F` into the sound object through `0x4CF210`; `tagpu_menu.c`'s
`eng_push_mixing` then writes `impure.cfg`'s value into the same field (`+0x2C`) after every
load; and the saver reads that field back (`0x4CF220` at `0x4310A5`) and writes it at
`0x4310AB`. So every launch whose saver runs writes `impure.cfg`'s mixing buffers into the
registry: a player's into the player's key, a tacli instance's into its store (the logged run
wrote 32).

### Outside TotalA.exe's own code

- **`win32.dll`**, which the Steam/GOG build imports where the retail build imported `WINMM.dll`
  ([[Impure GitHub] binary patches](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/binary-patches.md)), imports `RegOpenKeyExA` and `RegQueryValueExA` and
  nothing else of the registry. It reads `musicvol` (`0x100011AE`, `0x100011D4`) and `cdmode`
  (`0x10001259`, `0x1000127F`) from `HKCU\SOFTWARE\Cavedog Entertainment\Total Annihilation\`
  with `KEY_READ`, and imports no `RegCloseKey`, so it never closes them [DISASSEMBLED, image
  base `0x10000000`]. The store hooks its two imports as it does those of every DLL loaded from the folder
  ([[Impure GitHub] settings](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/settings.md)).
- **`online.dll` and what it loads and starts.** `TotalA.exe` loads `online.dll` itself: a
  path built into `0x512DD0` from `online.dll` (`0x4FD4D0`, at `0x45B30B`), then `LoadLibraryA`
  at `0x45B33F` (the same at `0x45B557` and `0x45B747`). `online.dll` imports no registry
  function, but it searches the game folder for `ta*.dll` and loads each as a **Total
  Annihilation Extension DLL**: `tamplayx.dll`, `takalix.dll`, `taheatx.dll`, `tawirepx.dll`,
  `tadwngox.dll` and `tatenx.dll` export exactly `TotalAExtVersion`, `TotalAExtGetButtonText`
  and `TotalAExtAction` (they are not DirectPlay service providers). The first four import
  `RegOpenKeyExA`, `RegQueryValueExA` and `RegCloseKey`, the other two nothing of the registry.
  `online.dll` starts each online service's client with `CreateProcessA` or `ShellExecuteA`
  (its strings: `online.exe returned from CreateProcess`, `exec'ing command`). A client started
  that way is another process, and that is what would load `mptaext.dll`: its exports are
  Mplayer's offer negotiation (`MPOpenOffer`, `MPPrelaunchOffer`, …), it imports
  `RegSetValueExA`, and no string of `TotalA.exe` or `online.dll` names it [INFERRED from the
  exports]. `audiere.dll` and `smackw32.dll` import no registry function. Neither
  `reporter.dll` nor `DebugHelper.dll`, which `TotalA.exe` also loads by name, is in the Steam
  install.
- **Our DLL**: the fork's `debug.c` reads `HKLM` version values, in `make DEBUG=1` builds only;
  `utils.c` reads a Voobly key only when `age.dll` is loaded; `indeo.c` writes four `vidc.iv*`
  values under `HKCU\…\Drivers32` at attach and deletes them at detach, which test mode skips
  (the game plays Smacker and loads no Video for Windows codec). Nothing of ours writes
  `scrollspeed`: the engine's own save `0x430F00` does, through `SaveSetting 0x4B6A50` and so
  through TA's own imports, and the byte it saves is never written by the DLL ([input](input.md),
  *Fields this module owns*).
- **Not examined**: the system DLLs that may touch the registry for the game (DirectPlay,
  DirectSound); what `ShellExecuteA` starts, from `0x4DA5B0` or from `online.dll`; what the
  extension DLLs read, what `online.dll`'s child processes do, and `mptaext.dll` itself; and
  the other names `TotalA.exe` gives `LoadLibraryA` (`DebugHelper.dll`, `reporter.dll`,
  `IMAGEHLP.DLL`, `psapi.dll`). None of it is hooked, so none of it is covered by the test
  mode's guarantee ([[Impure GitHub] tacli design](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tacli-design.md) §"The registry: a file in the test
  folder").

## The sites a Patch Loader's named keys write — mapped by us [DISASSEMBLED 2026-11-05]

The fixed sites of a loader list's `[Settings]` keys, from its `patches_apply_presets`, with what
each holds in the stock exe. `modpack.py loaderdump` measured every byte of three lists landing in
the process ([[Impure GitHub] the Patch Loader](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/deep-patch-loader.md)); the sites not listed here have entries of
their own on this page and on the units and UI pages.

| VA | key | what it holds in stock |
|---|---|---|
| `0x50DDFD` | `RegistryPath` | `Cavedog Entertainment`, the tail of `Software\Cavedog Entertainment`; `0x509EB8` is the second copy |
| `0x49E9C0` | `MultiplayerVersionMajor` | the immediate of `mov byte [edx+1], 3` |
| `0x49E9C9` | `MultiplayerVersionMinor` | the immediate of `mov byte [eax+2], 1` |
| `0x43E786` | `CursorReclaim` | the low two bytes of the displacement of `je 0x43F098` at `0x43E784`; zeroed, the branch falls through |
| `0x496776`, `0x496779` | `EnableF10Debug` | two bytes of a byte table of `0x22..0x27` values [INFERRED: a key's dispatch index] |
| `0x4FCC7F` | `IncreaseATMToFillResources` | the top byte of the float `-1000.0` (`0xC47A0000`) |
