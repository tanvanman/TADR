# Multiplayer and the network

The network receivers, unit identity on the wire, the unit sync, match identity and the player metadata.

*This page was copied from the [Impure Patch](README.md#where-it-came-from-the-impure-patch), like nearly all of the [engine map](README.md). "We", "this project", "the recorder", "the wiki" and names like `tagpu` or `tacli` are [that project's, not TADR's](README.md#how-to-read-an-entry). A function's entry is the section whose heading names it; the [address index](address-index.md) lists them.*

<!-- contents -->
<details>
<summary><b>Contents</b></summary>

  - [Multiplayer contribution wrapper [DISASSEMBLED and MEASURED 2026-10-04]](#multiplayer-contribution-wrapper-disassembled-and-measured-2026-10-04)
  - [Multiplayer start action and match identity [DISASSEMBLED 2026-10-04]](#multiplayer-start-action-and-match-identity-disassembled-2026-10-04)
  - [File authority reconstruction [SOURCE-VERIFIED 2026-10-04]](#file-authority-reconstruction-source-verified-2026-10-04)
  - [Native player metadata and resource-message carriers [DISASSEMBLED 2026-10-04]](#native-player-metadata-and-resource-message-carriers-disassembled-2026-10-04)
  - [The battle room's Start [DISASSEMBLED 2026-11-06]](#the-battle-rooms-start-disassembled-2026-11-06)
  - [The map checksum — `CalculateOTACRC 0x4373A0` [DISASSEMBLED 2026-12-21]](#the-map-checksum--calculateotacrc-0x4373a0-disassembled-2026-12-21)
  - [The load-progress packet — `0x456DE0` [DISASSEMBLED 2026-12-21]](#the-load-progress-packet--0x456de0-disassembled-2026-12-21)
  - [Native TCP/IP provider address reads [DISASSEMBLED 2026-10-05]](#native-tcpip-provider-address-reads-disassembled-2026-10-05)
  - [Player-row coordinates across multiplayer peers [DISASSEMBLED 2026-10-04]](#player-row-coordinates-across-multiplayer-peers-disassembled-2026-10-04)
  - [A computer seat in a network game: who adds it, who runs it, what crosses the wire [DISASSEMBLED 2026-11-11, 2026-11-12]](#a-computer-seat-in-a-network-game-who-adds-it-who-runs-it-what-crosses-the-wire-disassembled-2026-11-11-2026-11-12)
  - [The network receivers take a unit index straight off the wire — `0x09`, `0x0B`, `0x0C`, `0x2C` [DISASSEMBLED 2026-09-25]](#the-network-receivers-take-a-unit-index-straight-off-the-wire--0x09-0x0b-0x0c-0x2c-disassembled-2026-09-25)
  - [Unit identity on the wire: a hit names its victim by slot, and first-free reuses a slot at once — `0x0B`, `0x485F50` [DISASSEMBLED + MEASURED 2026-09-25]](#unit-identity-on-the-wire-a-hit-names-its-victim-by-slot-and-first-free-reuses-a-slot-at-once--0x0b-0x485f50-disassembled--measured-2026-09-25)
  - [The unit sync's keys, and the join's pace — `0x4B6BA0`, def `+0x13E`, `0x46D6C0..0x46DEC8` [DISASSEMBLED + MEASURED 2026-09-24]](#the-unit-syncs-keys-and-the-joins-pace--0x4b6ba0-def-0x13e-0x46d6c00x46dec8-disassembled--measured-2026-09-24)
- [The network game's end test](#the-network-games-end-test)
  - [The other ends of a network level](#the-other-ends-of-a-network-level)
  - [The duel lever](#the-duel-lever)
- [Where received frames, the games list and colours are kept](#where-received-frames-the-games-list-and-colours-are-kept)

</details>
<!-- /contents -->

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`, the `TAdynmemStruct`.

### Multiplayer contribution wrapper [DISASSEMBLED and MEASURED 2026-10-04]

Work branch checkpoint; native observed-world files are written whenever the game is recorded, which is by default ([[Impure GitHub] GPU status](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/gpu-status.md) §2.6e), with owner authority in a separate contribution ledger and engine playback unfinished. See the [[Impure GitHub] multiplayer slice](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-multiplayer-slice.md#contribution-transport-checkpoint) for its runtime evidence and open protocol gates.

- `0x4C9840..0x4C9885`: the complete 69-byte receive wrapper was read during the earlier shared-session feasibility work. It is no longer redirected by the contribution channel. The trace helper `0x4C9740` is a single `ret`. The wrapper reads the interface at network-context `+0x4C5`, receives through vtable `+0x64`, and uses context `+0x4B5/+0x4B9` for source/destination outputs. The raw and reliable callers reach this stock boundary; contribution packets use a distinct native application/session and never enter its pump.
- The context is `main+0x14`, so those fields are main `+0x4D9`, `+0x4C9` and `+0x4CD`. `HAPINET_uninitmultiplay 0x4C9B70` calls interface `Close` at `0x4C9B92`, then `Release` at `0x4C9B9E`, then zeroes its field at `0x4C9BA1`. An AddRef cannot preserve that session. The isolated contribution worker retains no primary interface or context pointer. The teardown's four direct callers are `0x4446F4`, `0x450E06`, `0x4523C8` and `0x46C1B2`. The `0x450DD0` path calls `0x46BF20` and bypasses uninitialization on a nonzero result (`0x450DF3..0x450DFA`), then clears network bit 0 at `main+0x2A44` (`0x450E10`). `0x450D80` is a separate preceding function, ending at `0x450DC0`. A native session GUID is not assumed to identify one level; the fresh start GUID supplies match identity.
- The same teardown also closes the original DirectPlay interface at context `+0x4C1` (main `+0x4D5`): vtable `+0x10` at `0x4C9BB4`, Release at `0x4C9BC0`, and zero at `0x4C9BC3`. The following interface fields, context `+0x4CD/+0x4C9`, are released at `0x4C9BD6/0x4C9BEC` and zeroed. Context `+0x4D1` is freed through `MEM_Free 0x4D85A0` at `0x4C9C00`; `+0x4D1/+0x4D5` are then zeroed. A hook deferring only `0x4C9B92` would leave a second Close path intact. This audit has not established a safe deferred engine shutdown.
- `0x4CA780..0x4CA7B7` is the stdcall network-player destroy wrapper (`ret 8`): context and native player ID are its arguments, the interface is context `+0x4C5`, and vtable `+0x24` is called at `0x4CA7A3`. It returns 1 only for HRESULT zero, or 0 for a null interface. A whole-`.text` direct-call sweep found one caller, `0x452E59`. Its enclosing player removal is `0x452CC0(dpid)`: the prologue searches ten native IDs through `0x44FFD0` (`0x452CD9`), resolves a matching row through `0x44FE40` (`0x452CFF`), and refuses a null/inactive row, a controller outside 1/2/3, or row `+0x146` equal to 10. It saves PlayerInfo `+0x97` bit 0 at `0x452D63..0x452D6E`. The span at `0x452D72..0x452DBA` iterates all ten `0x14B` player rows, clearing row `+0x113/+0x108` entries for active local controllers 1 or 2; the following native-ID scan is bounded to ten rows (`0x452DC1..0x452E0B`). It passes that scan's row to the kill-all root `0x486F10` at `0x452E17`. At `0x452E22..0x452E81`, main `+0x2A44` bit 2 set makes an active local controller 1 or 2 skip both DestroyPlayer and the row reset. With that bit clear it calls DestroyPlayer for those controllers, then `0x463C60`, zeroes row `+0/+0x0C`, sets `+4` to `0xFFFFFFFF`, and decrements main's word `+0x2A3C`. The following cleanup clears PlayerInfo `+0x9D` bit 2 through row `+0x27`, clears row `+0x108..+0x112`, and tests the object at main `+0x391E9` through `0x435100` before a conditional `0x46C620(3)`. These are disassembled branch facts; all indirect routes to native DestroyPlayer have not been established; the loader/game-thread removal callers and later host migration remain covered by the existing session/host audit below. No engine teardown patch follows from this partial audit.
- At a network game's end a joiner clears the other remote players' rows before their recorders stop. MEASURED 2026-10-06 on the reference setup under Wine, five Impure peers each seating one AI, only the host recording: after the host's final seals had reached every joiner, each joiner's rows of every other remote player read active `0`, ID `0xFFFFFFFF` and controller `0`, at GameTime 666..669, while those players' recorders were still sending. The row writes match the removal `0x452CC0`'s reset above; that it ran once per row is [INFERRED], not traced. The contribution recorder reads these rows as data: a player image whose seat no longer holds its origin with controller 3 is refused, and that refusal ends only the refusing peer's own recording (`tagpu_recorder.c:mp_relinquish`, [[Impure GitHub] the slice note](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-multiplayer-slice.md#channel-failure-handling)).
- `0x46BF20..0x46BF2D` returns whether global `0x51E58C` is nonzero; its two direct callers are the cleanup paths at `0x450DF3` and `0x4523B5`. `0x51E58C` is a `reporter.dll` module handle: `0x46C002` pushes its string at `0x507AF8`, `0x46C007` calls `LoadLibraryA` through import `0x4FC0D4`, and `0x46C00F` stores the return. `0x46BF30` resolves `_RIEnable@4`, `_RIGetVersion@4`, `_RIInitializeEx@8`, `_RIReport@40`, `_RIReportGameChat@8`, `_RISetCallbacks@8`, `_RIIntervalTimer@0` and `_RITerminate@0` from the strings at `0x507AEC`, `0x507ADC`, `0x507AC8`, `0x507AB8`, `0x507AA4`, `0x507A90`, `0x507A7C` and `0x507A6C`, respectively, through `GetProcAddress` at import `0x4FC094`. Failure/initialization paths free the module and zero `0x51E58C` at `0x46C119/0x46C11F` or `0x46C143/0x46C149`. Cleanup `0x46C190` first calls `0x4C9B70` if the handle is nonzero (`0x46C1A1..0x46C1B2`), then calls the terminate export, `FreeLibrary` through `0x4FC0C0`, and zeroes the handle at `0x46C1CF`. A whole-`.text` operand sweep found the one load-result writer and those three zero writers; the handle is not a match ordinal. The preceding `0x46BF47..0x46BF63` copies 16 bytes from the object at main `+0x4E5`, field `+0x10`, into main `+0x39201`; `0x46BF75..0x46BFB5` compares it with constants `0x4FCD98`, `0x4FCDB8` and `0x4FCDC8`. This pass did not establish that object's type or the copied field's meaning.
- The contribution resource capture reads the fixed ten player records at `main+0x1B63`, stride `0x14B`, their controller at `+0x73`, transport ID at `+4` and the 32 resource bytes at `+0x8C`. The local row is bounded from main `+0x2A42`; a received human's or hosted AI's resource sample is matched by transport ID to a type-3 row. The two peers' row 0 is local on each, not the same player. Measured tick-1 owner production was energy 25 / metal 1; remote stock production remained zero, and a real solar changed the host's energy production to 45.
- The network list reader first maps a unit's owner `+0x96` to one of those ten records by arithmetic. With main `+0x2A44` bit 0 set, it refuses to follow unit `+0x5C/+0x60` unless that bounded owner is type 1 or 2. For a type-3 owner it can instead copy a complete authoritative cache list, requiring its origin to match player `+4` and its exact birth to match the declared `s_hitStamp` row. The stamp column has the permanent allocation and load-before-capture ordering documented beside `hit_layout` in `tagpu_patches.c`; unknown/lower-bound stamps cannot authorize a queue for a recycled slot. This covers `cap_orders`, `cap_verify` and `dump_write`. It supplies the missing lifetime boundary for node `+0x52`; the type-3 air proxy can delete that object independently of the node (the order-object map below). A measured network dump retained the local slot 1501's one-node list and omitted both remote slot 1 lists.
- The order-contribution receiver reads player `+0x67/+0x6B`, the inclusive first/last unit pointers assigned at `0x4858BD/0x4858E0` (the unit-block ordering section below). Both become IDs in `[main+0x14357, main+0x14357 + main+0x14351 * 0x118)` before the source's slot is authorized. No live unit pointer is needed for that authorization: a private queue may precede its stock create. The list reader separately requires an exact matching incarnation before using that queue.

Recheck with `objdump -d -M intel --start-address=0x4C9720 --stop-address=0x4C9885 pristine/TotalA.exe.pristine`, `0x4C9B70..0x4C9C20`, `0x4CA780..0x4CA7B7`, `0x452CC0..0x452ECA`, `0x450DD0..0x450E1A`, `0x452370..0x4523DF`, and `0x46BF20..0x46C1D5`; read the export strings with `objdump -s --start-address=0x507A58 --stop-address=0x507B08 pristine/TotalA.exe.pristine` and imports with `objdump -p`. The caller/writer sweep is over `.text`; runtime resource and dump conditions are in the slice note. A distinct native application/session separates contribution packets from every engine frame without filtering the primary receive. The native file writer now validates terminal proofs and persists observed-world/contribution namespaces; engine authority materialization remains open. The engine-start match ID is described below. Native sender identity authorizes each locally hosted AI separately, and source sequences detect gaps and collapse duplicate physical deliveries; neither condition alone establishes a complete recording.

The signature audit also read these transport paths; it does not yet establish all raw-mode senders:

| Address | Established fact |
|---|---|
| `0x4C9840` callers | Two direct calls in retail `.text`: `0x44FA63` from `0x44F9C0`, and `0x4535B1` from the raw receive branch. `0x462F30` reaches it through `0x44F9C0`, at `0x4630DE` and its grown-buffer retry `0x46314D`. |
| `0x44F9C0` | Receive/decode wrapper, `ret 12`. Pending decoded bytes are copied from its own buffer before another Receive (`0x44F9D3..0x44FA4F`). Its DirectPlay call is `0x44FA63`. A non-system packet whose first byte is neither 3 nor 4 returns success **without decoding it** (`0x44FA91..0x44FAA8`); it is not rejected. A 3/4 packet is length-tested, its encrypted bytes summed and XORed with their byte offsets (`0x44FAC4..0x44FAF7`), then its checksum at `+1` is compared. A 4 calls `0x4D1480` between `0x4D1810` and `0x4D1800`; this audit did not read those bodies or establish their lifetime mechanism. A 3 copies the body from `+3` into the decoder's own buffer (`0x44FB30..0x44FB4C`). |
| `0x44FC44..0x44FD14` | The encoded send branch selects header byte 4 at `0x44FC5E` when compression saves bytes and main `+0x4ED` is zero; otherwise it copies the original body and selects 3 at `0x44FC75`. It XORs/checksums bytes, writes that selected header at `0x44FCB0`, and sends through `0x4C97B0` at `0x44FD0D`. The surrounding compression call is `0x4D0F60` between `0x4D1810` and `0x4D1800`, whose bodies were not audited. The optional send-drop branch reads main `+0x37F35` and calls CRT rand `0x4E4870` with arithmetic helpers `0x4E4400` and `0x4E4440`; it may skip the send. These are reads, not recorder patches. |
| `0x4C97B0`, `0x4C9800` callers | The general wrapper has three direct retail calls: `0x44FD0D`, `0x451DAC` and `0x451EFD`. The adjacent guarantee-forcing wrapper `0x4C9800` has no direct call in that sweep. No claim about indirect calls follows from it. |
| `0x463173..0x4631CB` | After the receive, the reliable layer copies context source/destination into its own `+0xC/+0x10`. Non-system data is length-tested, then its first dword is tested against `0xFFFFFFFF` before source lookup `0x462D90`. This audit did not prove its sequence semantics. |
| `0x453D40` / `0x45473F..0x4547AD` | The pump maps transport IDs to player rows and separates system source 0. The game-message branch reads main `+0x391F1` and admits byte codes through mask table `0x512BC0`: bit 1 in state 5, bit 2 in state 6, bit 0 otherwise. The established receive-mask initialization `0x451FD0` remains the fuller map above; a raw signature cannot be justified solely by the encoded send's 3/4 prefix. |

Recheck `0x44F9C0..0x44FBFA`, `0x44FC44..0x44FD14`, `0x4630B9..0x4631CB`, and `0x453D85..0x4547AD` in the pristine executable. These negative results prevented a whole-engine signature proof for the earlier shared-channel filter. The isolated channel removes that filter and leaves these paths stock.

### Multiplayer start action and match identity [DISASSEMBLED 2026-10-04]

The contribution checkpoint carries a fresh match GUID in the engine's existing
start action. A DirectPlay session GUID is still checked in the bounded descriptor,
but does not identify a level. No capability or version negotiation is added.

| Address | Established fact and use |
|---|---|
| `0x490B30`, `0x490B89..0x490B99` | The state setter writes main `+0x391F1`; its state-3 table case assigns handler `0x496CE0` to main `+0x391F5`. The state-2 case at `0x490B77` assigns `0x496BB0`. |
| `0x496BB0`, `0x496C95`, `0x496CA4` | The lobby handler [INFERRED name] checks main `+0x2A44` bit 2 and lobby fields `+0x2BBE`, `+0x2BBF`, `+0x2B4C`, then writes state 3 and handler `0x496CE0`. Its earlier mode-1/mode-2 branches select the campaign/skirmish load handlers. |
| `0x496CE0..0x496DA4` | The start handler [INFERRED name] selects the controlled row through main `+0x2A42`, takes PlayerInfo from player `+0x27`, and tests Info `+0x97` bit 0 at `0x496D0C`. Only that host branch builds byte `0x08` on its stack (`0x496D15`) and sends `(player+4, &byte, 1)` through call `0x496D25 → 0x451DF0`. A whole-`.text` sweep found no direct E8 call to the handler; its state-pointer assignments are the entries above. A 22-line disassembly lookback at every direct call to `0x451DF0`/`0x451BC0` found this one immediate byte-8 constructor; that is not a proof about computed constructors. Both branches select state 5 and handler `0x497F40`, at `0x496D65/0x496D75` or `0x496D87/0x496D9D`. |
| `0x451DF0`, `0x451EE0`, `0x451EFD` | Generic sender, stdcall `ret 12`, validates an active local type-1/type-2 source and tests the network bit. Reliable mode calls `0x461990`; raw mode calls `0x4C97B0`. B8 owns its entry; the recorder redirects only the start call, preserving B8's path. The targeted sender `0x451BC0` is stdcall `ret 16`, validates a local source and remote destination, and uses its raw call at `0x451DAC`. |
| `0x461990`, `0x462710`, `0x4628D0` | Reliable queue path: the wrapper forwards to `0x462710`, whose copy routine `0x4628D0` proves old payload plus incoming bytes fits `0x42A` (1066), copies the exact span into queue-owned memory at record `+0x14+offset` (the bound at `0x462911`, the copy at `0x462919..0x46292C`), and stores its length. The caller's 25-byte stack start, and the 97-byte identified text built on the sender's stack, is no longer needed after return. The queue has a `0x400` entry bound. |
| `0x451FD0`, `0x452040`, `0x4520BE..0x4520D4` | Packet-table initializer. ESI is 1 at `0x452040`; `0x4520BE` writes that fixed length to `0x512AF8`, the `0x08` entry in length table `0x512AD8`. Mask `0x512BE0` is 7 (all three pump phases), set at `0x4520CE`. The recorder redirects the six-byte length store to write 25 and resumes at `0x4520C4`, so reinitialization retains the extended format. |
| `0x453D40`, `0x453E14`, `0x453E84..0x453EA2` | The retail receive pump keeps the message at stack `+0x10`; B3's fallback receive note repairs this pointer after realloc and retains the delivered length in TLS. The recorder's owned receive path assigns that slot from its private allocation instead: it redirects the pump's entry `0x453D40` (`A1 E8 1D 51 00`, `mov eax,[0x511DE8]`) to a wrapper that runs those five bytes and resumes at `0x453D45` (`sub esp,0x51C`), and the receive call at `0x453D94`. The queued receiver's copy `0x46354F..0x463567` does not check its caller's capacity; every length the splitter hands it is a `u16`, the `0x2C` size read through `0x415DC0(0x10)` (`0x463919..0x463923`, the call at `0x46391F`) or the table word at `0x463931` (`mov ax,[eax*4+0x512AD8]`), so the private allocation is 65,536 bytes. Stack `+0x14` is the source row **index**, initially 10 for no match, not a player pointer. The pump derives source player EDI from it at `0x453E9B`. Recorder metadata bounds that saved EDI to the ten-row array before reading native ID `+4` and process-lifetime PlayerInfo `+0x27/+0x97`. |
| `0x45473F..0x4547AD`, `0x4547AD..0x45483F` | Pump phase mask and player admission. States 5/6 test mask bits 1/2; other states test bit 0. The source row is EDI and destination row is EBX. The recorder accepts start metadata only on the GUI/game thread, in network mode 3 and states 2/3; a late loading/play delivery does not replace its token. |
| `0x455F9C`, `0x4553BE..0x4553D5` | The dispatch-table slot for `0x08` points to `0x4553BE`. Its first instruction loads main from `0x511DE8` (five bytes; the observer runs them and resumes at `0x4553C3`); the body clears stack `+0xF0`, sets main `+0x2A44` bit 2 and jumps to `0x455F50`. The observer preserves all registers/flags, validates actual length/version/native host identity, then executes this original action even when metadata is invalid. |
| `0x45522E`, `0x45534E`, `0x4553B5` | Alternative carriers read and left alone: fixed-65-byte chat case, `0x06` reply construction and `0x07` readiness-bit store. A chat-plus-start batch depends on the reliable splitter; the raw mode has no splitter. Extending the existing start itself serves both paths without introducing chat metadata. |

The start wire image is packed: code 8 (one byte), version/length (two bytes each),
host native ID (four bytes), match GUID (16 bytes), total 25. The host creates its
GUID at the existing start send. A failed GUID creation sends a same-size zero-ID
start: the stock game action remains possible, contributions refuse it. The
receiver checks native sender equals the declared origin and the bounded source
row's native ID, and requires the source Info host bit. It consumes a pending token
once at the first network B2 capture attempt; load teardown may precede that
capture and therefore preserves the pending token. Every contribution is filtered
by match GUID before binding its origin's stream or sequence.

At attach, `mp_init` verifies the complete start argument/call span, the start dispatch slot/body and length store, plus native player creation and accepted-size branches below. It allocates all four stubs and acquires every page for the five redirects before writing any site; an allocation, byte-match or protection failure leaves all five sites stock. Its writes are those redirects, startup table `0x512AF8`, native CreatePlayer initial data and the original extended start action. It writes no receive output, resource or order field.

Recheck with `objdump -d -M intel` against `pristine/TotalA.exe.pristine`, ranges
`0x490B30..0x490BD0`, `0x496BB0..0x496DB0`, `0x451BC0..0x4520D4`,
`0x461990..0x4619D0`, `0x462710..0x462960`, `0x453D40..0x453ED0`,
`0x45473F..0x45483F` and `0x45522E..0x4553DA`; inspect table slot `0x455F9C`
with `objdump -s`. The splitter and receive-wrapper map above remains applicable.
This does not establish terminal delivery or a complete network recording.

The source-prefix ledger adds no engine patch or field write. Its `advance` call runs at the existing recorder B2 boundary (`0x4954ED`) before capture; GameTime has advanced at `0x4954C0`, so the preceding capture tick can close after all its producer messages. Repeated visits to the same tick do not close it. The existing teardown pre-hook at `0x491B60` calls `tagpu_rec_level_end` before the unit-array cascade; the engine's game-thread state handlers serialize it with capture, as documented in the recorder and `tagpu_reclaim.c:reclaim_teardown_pre`. Final source seals use the copied producer ledger and last captured tick, with no post-teardown engine read. Refused capture aborts instead. These seals name a source prefix, not a peer-clock mapping, recorder application cut or complete file.

The same B2 consumer now passes its actual GameTime to `tagpu_recmp_take_at`, which retains per-source packet consumption metadata in owned channel storage. Teardown's atomic stop publishes its immutable consumption cut; a covering verified source seal and authenticated final-marker receipt govern private-worker close. An explicitly retained consumer can drain proof tails after teardown without changing that cut. These changes add no patch or engine-state write, and provide no post-teardown engine lifetime. Semantic application history and game capture's attachment to the optional multiplayer file context remain open.

The optional recording journal copies local publications and remote consumptions on that same game-thread boundary, with a shared ordinal and a separate application tick. Source envelopes remain unchanged. Its producer pointer is never accessed by the private worker; failed local storage detaches without ending contributions. `RecRing` can transfer its copied context to the world-file writer; the synthetic file fixture validates late proof tails and frozen cuts through that path. Native capture attaches it before any publication/consumption when local recording is enabled. Its game-thread borrow clears before context end permits writer reclamation. This adds no engine read/patch/write beyond the existing capture boundary.

The network adapter now reuses `player_image` at B2 for every local human/hosted AI, rather than reading only resources at player `+0x8C`. It copies the existing normalized 520-byte record/PlayerInfo image. DISASSEMBLED: main's eleven PlayerInfo objects are allocated by `0x463BE0` from `0x41D98B` and retained across reset `0x464508`; destructor `0x463C40` is called only for stack-local records at `0x454538`/`0x454607`. Thus the fixed ten-row bound plus process lifetime, and the existing game-thread capture ordering, authorize this tail read. No probe establishes that lifetime. The recorder's layout keeps the `+0x27` pointer as presence and the `+0x67/+0x6B` block pointers as unit IDs; every other existing normalization remains unchanged.

Bootstrap additionally freezes each active origin's recorder-local row and inclusive global block. It reads `main+0x37EE6` (u16 each), `+0x14351` (u16 slots), `+0x14357/+0x1435B` (array/last-slot pointers) and bounded player `+4`, `+0x73`, `+0x67/+0x6B`. DISASSEMBLED: `0x4854A0` allocates `10*each+1` unit records; `0x485657..0x4856C0` sorts network players by native ID and `0x4858A6..0x4858E0` assigns each rank's fixed block, so rank differs from local row. A roster requires unique nonzero origins, distinct rows/blocks and exactly each-sized aligned intervals inside that allocation. A normalized source player image must retain its own block IDs; remote queue authorization uses the frozen inclusive slots even before a stock create. The cache and delta codec add no byte patch, engine write or new engine address. The optional file context now copies and persists this mapping in `RT_MP_SEATS` (176 bytes), validated against the source roster, world slot/each counts and described seat ownership. The context adds no engine write or byte patch. Network capture creates it through `mp_record_begin` when saving is enabled; mandatory contributions continue with saving off. Complete owner-only unit/effect/Impure authority and native engine playback remain open.

### File authority reconstruction [SOURCE-VERIFIED 2026-10-04]

`tagpu_recmp_history.c` reconstructs copied player/order source history against the frozen roster, without reading engine memory. Separate bounded source and application caches let it validate a proof-tail order completion/player delta while preserving the recorded last complete authority. The writer and C file scan use this semantic validation; a seal over an incomplete order transaction refuses the file. Committed order metadata now includes the source GUID alongside source/application ticks and final sequence; this changes owned cache metadata, not an engine field or the file wire layout.

The reader's `recr_mp_player`/`recr_mp_orders` return authority at its current world tick, rebuilding application prefixes after seek or index/segment changes. Its separate owned contribution payload preserves a partly read world block's lifetime, and each reread block header must match the bounded index and its checksum before allocation. It restores the file cursor afterwards. Unknown stays unknown, and proof records never enter this application cursor. The 2851-byte controlled world-file fixture validates four synthetic player images, a complete nonempty list, a partial 46-node replacement completed only in the proof tail, and exact seek/provenance. Eighteen body mutations with valid rebuilt source seals/cuts refuse in C/Python. This adds no engine address, byte patch or engine write; `RecWorld`/engine authority merging and actual network recording remain open.

### Native player metadata and resource-message carriers [DISASSEMBLED 2026-10-04]

These reads support the isolated-recorder transport's source binding. The work
branch extends native CreatePlayer's initial data and its accepted size; resource
messages remain unchanged. The production adapter and native fixture are described in the
[[Impure GitHub] multiplayer slice](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-multiplayer-slice.md#isolated-native-adapter-and-source-binding-fixture).

| Address | Established fact |
|---|---|
| `0x4CA6A0..0x4CA77F` | Native player creation wrapper, stdcall `ret 0x1C`. It takes the interface from context `+0x4C5`, constructs a 16-byte DPNAME with flags zero, copies the two names into context `+0x11/+0x21` through `0x4E4760`, and supplies 21 bytes of initial player data. The first sixteen bytes are copied from its argument; byte `+0x10` is zero and WORDs `+0x11/+0x13` come from arguments (stored at `0x4CA740` and `0x4CA74B`), which the one caller pushes as the constants 0 (`0x451375`) and 0x50 (`0x45135F`): the two words the host's accepted branch tests. Impure's redirect of the call writes its play revision over WORD `+0x11` (*What Impure sends*, below). Native CreatePlayer, vtable `+0x18`, is called at `0x4CA762`, event NULL and flags zero. The sole direct E8 caller in retail `.text` is `0x451421`; a native ownership record is not unused recorder storage. |
| `0x4513A0..0x45143D`, `0x451421` | Read caller span: PlayerInfo receives values from main `+0x37F1B/+0x37F1F` into `+0x8B/+0x8D`, and main `+1/+2` into `+0xA7/+0xA8`; the call passes main `+0x14` as network context. This partial span does not establish every argument's semantic name. |
| `0x4C9D30..0x4C9D73` | SetPlayerData wrapper, stdcall `ret 0x10`: context `+0x4C5`, vtable `+0x74` at `0x4C9D5F`, flags 2 (`DPSET_GUARANTEED`). A NULL interface or nonzero HRESULT returns 0; zero returns 1. A whole-`.text` E8/E9 scan found no direct callers; it proves no indirect-call absence. |
| `0x4C9D80..0x4C9DC3` | GetPlayerData wrapper, stdcall `ret 0x10`: the same interface, vtable `+0x50` at `0x4C9DAF`, flags 0 (`DPGET_REMOTE`), and the same HRESULT-to-BOOL result. No direct E8/E9 caller in the sweep. Adjacent `0x4C9CE0..0x4C9D2D` and the start of `0x4C9DD0..0x4C9E40` were also read; the latter uses `0x4D83B0/0x4D85A0` for session-descriptor storage. Their complete indirect ownership paths were not established here. |
| `0x453D90..0x453F50`, `0x45413F..0x454425` | Read system dispatch and native-create case. Source 0 selects system handling; source/destination IDs are mapped through ten-row scans. In the create case the native ID is message `+8`, initial-data pointer `+0x10`, and size `+0x14`. The size test runs **on the host alone**: `0x454212..0x454262` finds the first row whose PlayerInfo `+0x97` bit 0 is set (the test at `0x454240`) [INFERRED: the host's row], and `0x456030(row)` (`0x454289`) answers 1 only for an active row (`+0x00` nonzero) of type 1 or 2 — a row this peer controls (`0x456030..0x456048`, DISASSEMBLED). After it, `0x45429F` loads the message into `ebp`, and `0x4542A3..0x4542CC` (the bit test at `0x4542C6`) refuses with reason 3 once the controlled player's PlayerInfo `+0x9B` bit 15 is set [INFERRED: the game has begun]. Retail `0x454315` requires **exactly 21 bytes** before branching to `0x45435B`; another size goes to the rejection at `0x45431B`, which, when the joiner's row (`bl`: the second scan, `0x45419F..0x4541F8`, of rows whose type `+0x73` is nonzero for the one whose `+0x04` is the message's ID, stored at `0x4541F4` and loaded at `0x4541FF`; the first scan `0x45415C..0x454184` only decides whether the lookup `0x44FE40` runs) has a nonzero type (`0x454336`), calls `0x453010(+0x04, 8)` (`0x45434E`): the joiner lands on Select Game with no message (MEASURED on Wine). With no such row (`bl` = 10) it would call `0x453010(-1, 8)` at `0x454415`, which sends nothing (`0x453083`); it does not arise, since `0x450A10` (`0x454143`) has just made the joiner's row, type 3 (`0x450B16`), asking DirectPlay its name through `0x4CA7C0` (GetPlayerName, `0x450B6F`). Impure redirects these six bytes to `mp_join_admit`, which takes only the 301 bytes of the key with 1 to 1024 more of the fingerprint tail, and of those only data whose WORD `+0x11` is this build's play revision, and sends everything else to `0x45431B`: stock's 21, an older Impure's 301 with no tail, and an Impure's of another revision. A joiner it takes resumes at `0x454362`, the second of the engine's two tests, since the stub has made the first. Every `CreatePlayer` the engine makes — players and hosted AIs alike — is the one call `0x4CA762` inside `0x4CA6A0`, whose only caller is `0x451421`, so a current peer's AIs carry the tail too. A stock host, or an Impure build from before the tail, likewise refuses a current player: reason 8. The message's DPNAME pointers (`+0x20`, `+0x24`) lead outside the frame the recorder's pump received (MEASURED), so the refused player's name is asked of DirectPlay by its ID. Stock's accepted branch tests initial-data WORDs `+0x11 == 0` and `+0x13 == 0x50` at `0x45435B/0x454362`, each failing to `0x4543DD`, a second copy of the reason-8 refusal (`0x453010(+0x04, 8)` at `0x45440B`); `edi`, the data pointer both read, is loaded from the message's `+0x10` at `0x4542B2`. A host that resumes at `0x45435B` after its size test — stock, and every Impure release through v0.6.1 (v0.4 to v0.6.1 redirect the size test, the earlier ones keep stock's) — therefore refuses any joiner whose WORD `+0x11` is not 0, whatever its size. When its password branch is armed, `0x454381` compares the prefix's password bytes (`+0..+0x10`, which Impure leaves as the engine wrote them) with main `+0x2BE3` through `0x4F8A70`. Calls `0x450A10`, `0x44FFD0`, `0x44FE40` and `0x456030` were read as part of this case; no new names or guarantees about their unread paths follow. |
| `0x4CA749..0x4CA767` | The 30-byte argument/call span is byte-matched before patching. The redirect at `0x4CA762` replaces `call [ecx+0x18]; xor ecx,ecx` with a stub calling `mp_create_player` on the seven already-pushed stdcall arguments. That helper preserves the original 21 bytes and appends a fixed 280-byte public-key record and the fingerprint's 160-byte tail, or the key alone when the fingerprint could not be made ([[Impure GitHub] mods](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/mods.md), *The fingerprint*), or forwards the original arguments when key creation fails. The stub restores `xor ecx,ecx` before resuming at `0x4CA767`; the original `test eax,eax; sete cl; mov eax,ecx` still converts HRESULT zero to BOOL one. The stdcall helper consumes the same 28 argument bytes as the original COM method. |
| `0x4573D0..0x457539` | Existing 58-byte `0x28` sender (the economy map below owns its fields). Both native-source-preserving targeted sends go through `0x451BC0`: the explicit-target call is `0x4574BC`, the bounded ten-row remote-destination loop calls at `0x457515`. The packet starts at stack `+0x0C`; each call pushes 58. Its direct E8 callers are exactly `0x420524`, `0x457380`, `0x4576E5` and `0x4655A1` in the retail sweep. **Preconditions** (`0x4573DA..0x4573F7`): `[rec]` ≠ 0, `rec.+0x73` 1 or 2, `rec.+0x22` = 0, else it sends nothing; a non-NULL target needs only `+0x22` = 0 (`0x4574A2`); a NULL target sends to every active type-3 record whose PlayerInfo `+0x94` = 1 and `+0x22` = 0 (`0x4574CA..0x45752B`) — remote humans, never a remote AI. The source is always `rec.+0x04`, so for a hosted AI's record the message leaves from the AI's own DPID; every test passes for a type-2 record, and stock already calls it for each local type-1/2 record at `0x4576E5` and from `0x4572A0`. `0x451BC0` needs the network bit (`0x451C87`), an active type-1/2 source with `+0x22` = 0 and an active type-3 destination with `+0x22` = 0 (`0x451C94..0x451CDF`); it sends through the reliable queue `0x4619B0` when `[0x506DBC]` ≠ 0, else native Send `0x4C97B0` [INFERRED: the queue keeps `from` on the wire]. Payload: `[0]` 0x28, `[1]` the flag, then the receiver's fields below. [DISASSEMBLED 2026-11-15] |
| `0x46555F..0x4655B5` | The row index BL must equal main `+0x2A43` before the minimap/radar work and network mode test. Counter `0x51E53C` increments at `0x46558D..0x465595`; every fourth increment reaches `0x4655A1`, with `(EDI,0,0)`. This is a **viewed-record** resource broadcast, not a periodic sender for every hosted AI; Impure redirects the call to send it for each local AI as well (`ai_economy_send`, [[Impure GitHub] hook map](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/hook-map.md)). |
| `0x4204E0..0x420555`, `0x457300..0x4573C4`, `0x457640..0x457702` | Read additional sender call sites. `0x420524` uses the controlled row (main `+0x2A42`) twice with target/flag zero. `0x457380` lies in resource-exchange row loops ending with delay root `0x4B6B50(250)`, with `+0x11E/+0x129/+0x134` condition tests; the earlier function entry was not read here. The receiver's flag branch iterates active local type-1/2 rows, emits `0x29` through `0x4576B5`, and conditionally sends `0x28` with flag 1 at `0x4576E5`. These branches do not establish a guaranteed post-start advertisement for idle hosted AI. |
| `0x4558FE..0x455909`, `0x45601C` | Resource dispatch-table entry points to `0x4558FE`. It loads its message from stack `+0x10`, pushes source EDI and that message, calls `0x457540` at `0x455904`, then exits through `0x455F50`. Nearby entries `0x456018/0x456020` and cases `0x4558D0/0x45590E` were read only to locate it; no new patch follows. **The record it writes is the transport's source**: the pump maps `main+0x4C9` through the ten-row `+0x04` scan (`0x453DBD..0x453E12`); the game-message path drops a source that is local here (active type 1/2, `0x4547AD..0x4547C2`), rejects an inactive one or one with `+0x146` = 10 through `0x453010(src, 6)` (`0x4547DB..0x4547F0`), and so takes type 3; the `0x28`'s state mask `[0x512C60]` = 7 passes it in every state. It tests neither controller nor PlayerInfo `+0x94`, so a remote AI's `0x28` lands in that AI's record exactly as a human's. **`0x457540(msg, src)`** (`ret 8`) returns for a NULL `src` or `src.+0x22` ≠ 0 (`0x457548..0x457555`), skips the writes while any local record k has `k.+0x129[src.+0x146]` set (`0x45755B..0x4575B1`; set only at `0x45768A` by a flagged `0x28`, sent at a game's end [INFERRED] and by the reply `0x4576E5`; zeroed by the activation `0x464290`), and writes (`0x4575B7..0x457637`) msg `+0x02/+0x06/+0x0A/+0x0E` words → `+0xFC` (kills), `+0xFE` (losses), `+0x104`, `+0x106`; `+0x12/+0x16` → stored `+0x98/+0x8C`; `+0x1A/+0x1E` → storage `+0xA8/+0xA4`; six floats widened → the lifetime totals `+0xAC`, `+0xBC`, `+0xCC` (energy produced, used, wasted) and `+0xB4`, `+0xC4`, `+0xD4` (metal). It carries no income or spending (`+0x90/+0x94/+0x9C/+0xA0`), no share level (`+0xE4/+0xE8`) and no PlayerInfo `+0x97`. Every delivered message also refreshes the source's `+0x1C` (`0x454856`). [DISASSEMBLED 2026-11-15] |
| `0x4522DA..0x4522E4`, `0x512B78` | Packet initializer's complete ten-byte instruction is `C7 05 78 2B 51 00 3A 00 00 00`: fixed code-`0x28` length 58. Its immediate begins at `0x4522E0`. A longer sender must change the initializer as well as preserve the original resource prefix; neither change is installed. |
| `0x457D30..0x457FC0`, `0x49563A` | Auto-share root, one direct caller `0x49563A`, not the resource-message constructor. Read prefix tests the network bit, GameTime `+0x38A47` modulo 60, PlayerInfo `+0x97` share bits and the player's resource/share thresholds, then uses `0x464C60/0x464B30`. The rule, the constants `0x4FD4B8` (⅓) and `0x4FD4BC` (½) and the modulo-450 map share are in [recorder](recorder.md)'s auto-share row [DISASSEMBLED 2026-11-14]. |
| `0x450F90`, `0x454874` | The PlayerInfo broadcast and its receiver. `0x450F90` (no arguments, plain `ret`; network only, `0x450F9B`) copies each active type-1/2 record's 0xB9-byte PlayerInfo to a 0xBA-byte `0x20` message (the PlayerInfo at message `+1`) with the record's DPID at message `+0x91` (`0x450FF4`), which lands on the copy's PlayerInfo `+0x90`, and broadcasts it through `0x451DF0` (`0x451005`), then a 6-byte `0x24 {DPID, +0x13F}` (`0x45101B..0x451040`). The receiver `0x454874` finds the record by that DPID, requires it active and type 3, and copies the 0xB9 bytes over its PlayerInfo (`0x454927..0x45493B`): so a remote player's share bits `+0x97` are live on every peer. 36 direct callers: the share commands, the lobby, `0x4656D3`, the loader `0x497C06`. The `0x20` is not checked against its sender. [DISASSEMBLED 2026-11-14] |
| `0x452960`, `0x454B64` | The alliance apply and its message `0x23`. `0x452960(fromDPID, toDPID, value, force)` (`ret 0x10`) sets a local A's row `A.+0x108[B]` (`0x452A2D`), and its mirror `A.+0x113[B]` when B is an AI or `force`; a local B's mirror `B.+0x113[A]`, and its row `B.+0x108[A]` when B is an AI or `force` (`0x452ADB`); for a remote B it sends a 14-byte `0x23` to B's peer alone through `0x451BC0` (`0x452AED..0x452B1A`). The receiver `0x454B64` applies it when B is local and writes `A.+0x108[B]` in every case (`0x454CFD..0x454D2A`). So a peer holds both rows that involve its own records, and the rows between two other players are not maintained. The in-game ALLIES dialog (`0x4478B0`, `ALLIES.GUI`) toggles the local row at `0x447225` and calls it with `force` 0 (`0x447235`); the battle room's team apply `0x446F12` calls it with `force` 1 [INFERRED role]. **The engine's "B allies me" is my own mirror `me.+0x113[B]`**: its one mutual test, in the victory test `0x490080`, reads `me.+0x108[i]` and `me.+0x113[i]` (`0x49016F`, `0x49017A`), both in the controlled player's record. For a remote AI B, `0x452960` writes `A.+0x113[B]` at once when A allies it (B type 2, or type 3 with PlayerInfo `+0x94` = 2, `0x452A3A..0x452A75`): an AI is taken to reciprocate. A remote record's `+0x108` on this peer is written only by the team fill `0x446C70` (both rows, `0x446D2F`/`0x446D3A`, for every same-team pair; callers `0x446F99`, `0x447B5A`, `0x4480BE`, `0x4491AA`, all in the battle room), the activation and reset, and the `0x23` receiver (`0x454D2A`). Other readers of `+0x113`: `0x447FC9`, `0x449725` (the state `+0x113<<1 \| +0x108`), `0x4470FD`. [DISASSEMBLED 2026-11-15] |
| `0x457050`, `0x456EE0`, `0x4557AC` | The transfer message `0x16 {u8 0x16, u32 kind (1 energy, 2 metal, 3 map), u32 fromDPID, u32 toDPID, f32 amount}`, 17 bytes, sent by the transfers point to point to the recipient's peer (`0x451BC0`). The sender debits before it tests that both records are active and alive (`0x464CF4` precedes `0x464D85`), so a give to a player who left is lost. The test, in each sender for the giver's record and then the recipient's: a record whose own index `+0x146` is 10 sends nothing, nor one with no unit alive (`+0x144`, a word) that has created one (`+0x140` ≠ 0) (energy `0x456F43..0x456FAB`, metal `0x4570B3..0x457119`); a record that has created none yet passes. The receiver `0x4557AC` resolves both DPIDs and calls the transfer with `send` 0 (`0x4558D6`, `0x4558F4`) or the map share `0x485420` (`0x4558B8`); it checks neither the amount nor that `from` is the sender. [DISASSEMBLED 2026-11-14] |
| `0x51E53C`, `0x4655A1` | The `0x28`'s cadence: in the players phase, for the viewed record only and in a network game (`0x435100` = 3, `0x465588`), the counter `0x51E53C` counts the 30-tick passes and every fourth sends `0x4573D0(viewed, 0, 0)`: once per 120 ticks, to every remote human, allies and enemies alike. A remote record's production and expense (`+0x90`, `+0x94`, `+0x9C`, `+0xA0`) are written only by the economy pass `0x401360`, which runs for types 1 and 2 (`0x465539`), so they stay 0 on every other peer. [DISASSEMBLED 2026-11-14] |

Recheck these ranges with `objdump -d -M intel` against
`pristine/TotalA.exe.pristine`; use `objdump -s` for `0x456018..0x456024`.
The direct-call counts come from relative E8/E9 targets across the retail `.text`
section, not from a claim about computed calls. SDK player-data ownership and
native Send-from-remote refusal do not establish a periodic AI advertisement.
The installed initial-data extension gives each native human/hosted-AI ID its
owner's public key before play. The private worker's signature covers that origin,
stream, match, private session and actual private sender. Keys come from native
GetPlayerData for the primary ID, not from a private packet. The game thread also calls native GetPlayerCaps at vtable `+0x4C` to check local ownership, GetPlayerData at `+0x50` for each actual primary key, and GetPlayerAddress at `+0x48` for the validated start host ID. Those offsets are the DirectPlay2 SDK interface layout; the native game verifies the calls on TA's existing interface. The bounded 4096-byte compound address, ten-actor roster, match and host role are copied before starting the private worker. Its backend derives the TCP/IP provider through native EnumAddress; no additional engine provider field is read. No primary interface or engine pointer survives in worker storage.

### The battle room's Start [DISASSEMBLED 2026-11-06]

| Address | Established fact and use |
|---|---|
| `0x456760` | Everyone ready, no arguments; preserves `ecx`, `ebx`, `ebp`, `esi`, `edi`. Answers 0 when no seat is remote (`main+0x1B63` rows, `+0x73 == 3`), then walks the ten rows (`0x456778` and `0x4567C0` test a seat by its row `+0`): an active type-1, -2 or -3 seat needs PlayerInfo `+0x9B` bit `0x20`, and each active one bit `0x40`. Two direct callers, both setting START's grayed state for a host: `0x44A167` and `0x44AC46`. Neither reads `ecx` or `edx` afterwards, so a cdecl wrapper is safe at both. |
| `0x44A162..0x44A19F` | Grayed unless the seat is the host (`bx`), `0x456760` answers and `0x46E000` on `main+0x2A30` answers: `GUIGADGET_SetGrayed 0x4A1250(gui, "START", grayed)`. |
| `0x44AC33..0x44AC5F`, `0x44ADC0..0x44ADC6` | The same in `LOUNGE2.GUI`'s branch of the screen's update: only with PlayerInfo `+0x97` bit 0, the host, and a non-host skips to `0x44AE00`. |
| `0x44871D`, `0x49FD60` | `0x49FD60(message, name)`, `stdcall`, compares the gadget a message names. `0x448722` falls to `0x448A62` on 0, the next compare. START's action then asks about game CDs (`0x448781..0x4487AA`; the message at `0x505D08`), teams (`0x448885`, `0x505D38`) and a chosen map (`0x4488D5`, `0x444EA0`; `0x505B58`) but stops for no seat's readiness, so the grayed state is all that stands in front of that. The action's `0x448927` reads each active remote seat's PlayerInfo `+0x9B` bit `0x40` and calls `0x453010(native, 9)` when it is clear, and goes on. The host's READY handler writes START to GUI `+0xCC` and its index to `main+0x531 -> +0x20` (`0x448212..0x448263`) [INFERRED: focus]. |
| `0x4481B8..0x4481C9`, `0x4481BE` | The ready button's own map test: the call `0x4373A0` at `0x4481BE`, on `main+0x391E9`, against PlayerInfo `+0xA9`. Stock's check of the map, which is why the fingerprint leaves `maps\` out. |
| `0x505DB4`, `0x505EA0`, `0x505E38`, `0x505EC4` | `"START"`, `"LOUNGE2.GUI"`, `"OUTPUT"`, `"SYNCHING"`. |

`0x463CA0(text, 8, 0, 10)` puts a line in the room's Messages box, as it does for chat ([ui](ui.md)); a source row of 10 plays no sound (`0x463DED`), and it keeps 0x40 bytes (`0x463D10`). In play, a
row below 10 leads the line with that player's colour square (MEASURED 2026-11-16: the drawing
board's `Name: text` line with the sender's row, [[Impure GitHub] board](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/board.md)).

MEASURED 2026-11-06 on Wine, two instances: the print reaches each peer through `GetPlayerData`, a grayed START with both ready, and a click placed at its rectangle by the display server left both players in the room.

### The map checksum — `CalculateOTACRC 0x4373A0` [DISASSEMBLED 2026-12-21]

`thiscall` on the map object `main+0x391E9`, no arguments. It answers `[+0xC1C] ^ [+0xC20]`: the TNT's
sum, and the sum of the text of the `.ota`'s `[GlobalHeader]` section, which the `.ota` reader stores
(`0x4361EF`; the TDF parser takes it with `0x4B6BA0` at `0x4C4183`). Two of its six callers store the
answer in PlayerInfo `+0xA9` (`0x444E2E`, `0x44A531`), four compare it with that (`0x440D4F`,
`0x4481BE`, `0x448F27`, `0x44A714`).

- `+0xC1C` is kept once it is nonzero, and also in a list by TNT path (`0x5122C0`, begin and end at
  `+4`/`+8`, `{name, sum}`), so a map is read once per run. A new map zeroes `+0xC1C` (`0x435C06` and
  others).
- The sum is `0x4B6BA0` of three parts, XORed: the `0x40`-byte header, the cells (`W·H·4` bytes at
  header `+0x10`) and the feature names (`count·0x84` at `+0x20`). **The tiles, the tile map and the
  minimap picture are not in it**: two maps that differ only there pass for the same.
- A version other than `0x2000` answers 0 (`0x43742F..0x437442`), without the `.ota`'s sum and without
  closing the file. So any two v1 maps pass for the same, and each call leaks a handle.
- No offset is checked against the file's size.

### The load-progress packet — `0x456DE0` [DISASSEMBLED 2026-12-21]

No arguments; one caller, the loading screen (`0x498C9E`). It averages the six bytes
`main+0x38D6F..0x38D74`, one per loading bar [INFERRED: there are six of each] (`+0x38D70` is the map load's), stores the result in
`+0x20` of every active player of type 1 or 2, and sends `{0x2A, average}` (2 bytes) through `0x451DF0`
from each of them. A part that never reaches 100 therefore holds that player's progress below 100.

### Native TCP/IP provider address reads [DISASSEMBLED 2026-10-05]

These are the native DirectPlay files installed by `tools/dpinstall.sh`, not
addresses in `TotalA.exe`. `tools/dpport.py` verifies their masked file hashes
before patching its seven discovery-port immediates. The reads support startup
diagnosis; they introduce no provider or engine patch.

| Native binary/range | Established fact |
|---|---|
| `dpwsockx.dll`, `0x5DF075C4..0x5DF0765F` | Address callback compares the GUIDs at `0x5DF01394`, `0x5DF01384` and `0x5DF01374`. Their bytes match SDK `DPAID_INet`, `DPAID_INetW` and `DPAID_INetPort`. ANSI input of at most 128 bytes is copied in full; a larger input is truncated to 127 bytes. The Unicode branch uses conversion root `0x5DF099BF`; the port branch copies a WORD into provider context `+0xF0`. No recorder callback uses this provider context. |
| `dpwsockx.dll`, `0x5DF08260..0x5DF083A0` | Read setup span: a nonzero context `+0xF0` is passed through helper `0x5DF0C902` at `0x5DF082E5`; that helper jumps through `0x5DF011F0`, WSOCK32 ordinal 9. Zero uses the `0x08BA` immediate at `0x5DF082FC`, the site `dpport.py` changes. The address/task path calls `0x5DF08FB3`, `0x5DF0621A` and `0x5DF0776E`. This partial span alone does not name the complete setup function or prove why Open failed. |
| `dpwsockx.dll`, `0x5DF07578..0x5DF079FF` | Additional read spans cover the address callback, table allocation at `0x5DF07667`, task setup at `0x5DF0776E`, worker body at `0x5DF0784E` and thread/event creation at `0x5DF0796A`. The latter returns `80004005` when its event or thread creation fails; other read paths also return that same HRESULT. A generic SDK error cannot identify one of these paths without a runtime observation. |
| `dplaysvr.exe`, `0x01002260..0x01002430` | Read name-server setup span includes the two `push 0x08BA` discovery-port sites at `0x010022FD` and `0x010023E2`, already covered by `dpport.py`. No new claim about the earlier function entry or the entire server lifetime follows from this span. |

MEASURED on the reference setup: a current coverage-build TA host successfully
opens and binds its private session while the primary session is live. Its Wine
Winsock trace shows an exclusive TCP bind at 2300 and 2301 fail with status
`C0000043`, then 2302 succeed; the socket closes and a socket with reuse enabled
binds/listens on 2302. Thus an occupied candidate port occurs on a successful
startup. This is one provider trace, not proof of a race or a fix for the earlier
`80004005` creation/enumeration failures.

### Player-row coordinates across multiplayer peers [DISASSEMBLED 2026-10-04]

The recorder's player-ID normalization (`tagpu_recorder.c`, `id_of`, `RL_T_PLAYER`) is the local engine row plus one. `player_image` also retains the five eleven-byte player vectors and own row byte. Its existing pointer/mask normalization does not convert these local coordinates into another peer's rows. Origin and fixed unit-block identity must establish that conversion before contributed images are applied.

The player/unit-record map above is reconfirmed by aligned retail disassembly. Reset `0x4644D0` is called at `0x42734F`, `0x427D73` and `0x4518AC`. The activation range belongs to `0x464290`, with the fill/join/setup callers listed above. Resource receiver `0x457540` is called by dispatcher `0x455904`; unit array initialization `0x4854A0` by level initialization at `0x4918D4`.

| addresses read | record fields and evidence |
|---|---|
| `0x4644D0..0x4646FA`, player reset | Reads the main pointer at `0x511DE8`; loops rows at `main+0x1B63`, stride `0x14B`, including row 10 (`0x4646D0`/`0x4646D3`). The initial clear retains each `+0x27` PlayerInfo pointer. It clears eleven bytes each at `+0x108` and `+0x113`, then sets each row's own element (`0x4645B3`, `0x4645BB`). `0x4646B4` writes self row `+0x146` to 10 for a free record. At that store the already-advanced `ebp` makes displacement `-0x118` equal the previous row's `+0x146`. The reset's name-format calls at `0x464599` and `0x4645AE` target `0x4E42B0`; this mapping does not change names or PlayerInfo. |
| `0x46434D..0x464381`, player activation | Stores self row at `+0x146`, scoreboard rank at `+0x148` and start position at `+0x147`. Those last two happen to share an initial value; their later writers in the player-record table show different meanings. Only self row is a player reference. |
| `0x45590E..0x455938`, dispatcher statistics flags | Message bytes select writes at `0x45591D` and `0x455930` into `+0x11E` and `+0x134`, indexed by the sender row. These are branches inside the dispatcher, not separate callable functions. |
| `0x457682..0x4576B5`, in `0x457540` | Reads the sending player's `+0x146`, writes the receiving record's indexed `+0x129` at `0x45768A`, and reads indexed `+0x11E` at `0x45769C`. The response uses native IDs from each player's `+0x04` through sender `0x451BC0`. |
| `0x4858BD..0x48592E`, in array initialization `0x4854A0` | Freezes each player's inclusive unit-block endpoints `+0x67`/`+0x6B` and slot bounds `+0x6F`/`+0x71`; its inner loop assigns unit `+0x96` to that player at `0x485902`, then copies player `+0x146` to unit `+0xFF` at `0x485908`/`0x48590E`. The inclusive last-pointer compare is at `0x485923`/`0x485925`; ten player blocks at `0x48592B`/`0x48592E`. |

`tagpu_recmp_seat_map` operates on copied rosters, requiring the same origin set and global block endpoints and a bijection of the ten active-or-vacant rows plus fixed dummy row 10. Active rows match by origin; vacant rows pair in ascending order so unused vector bytes remain reversible. `tagpu_recmp_player_map` first validates the source self row and normalized block IDs, maps the five vectors and self row in a copied 520-byte image, and retains every other byte. The Wine fixture passes 640 roster permutations and 3,520 exact inverse image mappings, including 1–10 actors, shuffled local seats, reversed actor order, preserved vacant/dummy entries, in-place copies, refusal canaries and guarded spans. This is utility verification, not a native multiplayer replay result.

Wire version 2 carries each origin's copied 176-byte source roster as kind 7 at source sequence 1, before typed player/unit/order state. The game adapter validates raw images against that frozen map without engine writes. File history validates all-source and applied maps separately; reader player queries permute the five vectors and self row into recorder coordinates while retaining source provenance. Raw delta baselines stay in source coordinates. A proof-only map/full image validates but supplies no applied map or player. The independent Python decoder and actual C writer/readers verify all eleven vector entries through synthetic playback/seek. The source advertisement copies the bootstrap roster already bounded above. Projectile `+0x66`, explored bits and declared Impure player IDs still require separate integration/audit work.

**Copied unit coordinates and owner authority.** `tagpu_recmp_unit_map` requires the frozen origin to own the slot's global block, normalized owner ID `+0x96` to equal source row + 1, and owner byte `+0xFF` to equal the source row. It maps those fields and nullable resource player ID `+0xEC` (0..11, zero retained), plus attacker row `+0xF4` (0..10, dummy ten retained). Slot zero is outside every owner block: its `+0xFF = 255` sentinel cannot authorize an ordinary unit. Every other byte of the 328-byte normalized record/mover image is retained. The isolated Wine fixture passes 640 roster permutations and 464,640 byte-exact inverse mappings, including every bounded attacker/resource-player value, in-place copies and unchanged-output refusals. These utilities touch no engine allocation.

| addresses read for unit-coordinate audit | ownership, callers and evidence |
|---|---|
| `0x485A40`, unit create | Sets alive bit 28 at `0x485A7B`, clears attacker pointer at `0x485C7D` and writes attacker row ten at `0x485C83`. Reads the fixed owner byte at `0x485CF7` and passes it to resource initializer `0x401070` at `0x485D0A`. The create callers and owned objects are listed in the record map above. |
| `0x401070(row)`, thiscall, `ret 4` | Zeroes thirteen resource-object dwords (0x34 bytes), masks the argument to a byte at `0x401089`, and writes `main+0x1B63+row*0x14B` to object `+0x30` at `0x4010A3`. There is **no ten-row bound** in this initializer. Direct callers are player resource initialization `0x4647EA` and unit create `0x485D0A`. In a unit this pointer is record `+0xEC`, not its owner pointer `+0x96`. Equality in the earlier live sample is a measurement, not the codec's safety argument. |
| `0x489CE0`, damage | Reads attacker unit `+0xFF` at `0x489DB4` and writes victim attacker row `+0xF4` at `0x489DC0`; its damage callers are listed above. Death calls `0x44FE40` at `0x486782` and stores the returned row at `0x486787`. |
| `0x44FE40(netid)`, `ret 4` | Returns dummy row ten for −1 or no active matching native ID. Direct `.text` callers: `0x451BFF`, `0x451C62`, `0x452999`, `0x4529C0`, `0x4529CE`, `0x452CFF`, `0x453057`, `0x453F74`, `0x45418C`, `0x454485`, `0x4546E8`, `0x486782`, `0x493576`. The ten-row scan is described below. |
| `0x44FEB0(pointer)`, `[INFERRED] player-pointer-to-row`, `ret 4` | NULL returns byte ten at `0x44FEB8`; otherwise reads byte `pointer+0x146` at `0x44FEBD`. A complete retail `.text` sweep finds no direct caller, and the binary contains no four-byte literal occurrence of its address. This does not establish indirect unreachability. The contribution mapper does not call it. |
| `0x44FED0(netid)`, `[INFERRED] transport-ID-to-player-record`, `ret 4` | Scans ten rows with active controller `+0x73` and native ID `+4` (`0x44FEED..0x44FF2E`). An initial miss returns NULL at `0x44FF36..0x44FF3B`. A match takes `0x44FFBC` back to `0x44FF32` and performs a **second** active-ID scan (`0x44FF4E..0x44FF8B`) before constructing `main+0x1B63+row*0x14B` at `0x44FFB2`. A second-scan miss uses dummy row ten (`0x44FF95`). Direct callers: `0x46DA37`, `0x46E02E`, `0x46E0D0`. The contribution mapper does not call it. |

Wire kind 8 carries bounded batches of full/changed-word live images or explicit absence. The game adapter reads only a frozen local type-1/2 owner's bounded slots and follows a mover only after the live owner pointer agrees with that actor. Birth comes from the already declared `tagpu_patches.c:s_hitStamp` table; `HIT_UNKNOWN` is refused for live units. A cleared alive bit permits an absence record with birth metadata zero when the raw stamp is unknown: this neither changes nor records the underlying Impure table. Complete declared-state authority remains outstanding. The cache validates the whole copied packet and source-to-destination allocation agreement before any slot publication, including tombstones. Source and applied file caches remain separate; proof-only full/delta/absence establishes no applied unit. The four-actor native test verifies all four first full unit-image source checksums/provenance, human owner-row remapping, and ordinary-exit cuts/receipts. Reader queries reconstruct copied unit authority through synthetic seek; engine application, owned COB/model/effect objects and full Impure state remain open. Native files retain these copied contributions separately from the observed world. No byte patch or engine write is added by this carrier.

### A computer seat in a network game: who adds it, who runs it, what crosses the wire [DISASSEMBLED 2026-11-11, 2026-11-12]

**The AI is not lockstep: only the peer that added a computer seat runs it**, and that peer can be
the host or any joiner. There the seat's record is type 2 and has the AI object `+0x74`; on every
other peer it is a type-3 record with neither the AI object nor the acquisition record, so neither
`0x408C40` (called only for `+0x74` ≠ 0, `0x46502A..0x465031`) nor the body of `0x40B2C0` runs there
([orders](orders.md), *The AI object*). MEASURED 2026-10-04
([[Impure GitHub] multiplayer slice](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/demo-recorder-multiplayer-slice.md)): with one AI on each of two
peers, each AI was type 2 on its own peer and type 3 on the other, and its sender was its own
DirectPlay player, not its human's. The stock AI's own RNG draws happen on that one peer only, so a
shared-RNG lockstep could not hold.

**Adding the seat** — the battle room's handler `0x447B10` (`stdcall(msg)`, `ret 4`, installed for
`LOUNGE2.GUI` at `0x449CB9`). A row's `PLAYER%d` gadget (`0x505BE0`, `0x447C29..0x447C50`) cycles the
row by its `+0x73` (`0x447C6A..0x447D90`), with `esi` = **`0x457A50()`, "this peer is the host"**: the
host row found as `0x456850` finds it (the first row with `+0x73` ≠ 0 whose PlayerInfo `+0x97` has bit
0, the host bit), active and of type 1 or 2, i.e. local (`0x457A50..0x457AE2`). The peer's own human
row does nothing (`0x447C56`); an unused row goes to blocked on the host (`0x463C60(4)`, `+4` = −1,
`main+0x499` − 1) and, through the add-AI path, to an AI on a joiner; a blocked row goes back to
unused and on to the add-AI path; on the host an active type-3 row is kicked (`0x446080`, its body not
read). **The removal of the peer's own AI** (`0x447C9D..0x447CC7`) takes a row that is active, of type 2
— an AI this peer added, since type 2 exists only on the adding peer — and older than 30 ticks of
`0x4B6340` (one second) since `+8`: `0x453010(+4, 1)` (the `0x1B` to every peer, then `0x452CC0`, the
row freed) and `0x463C60(0)`. So the host cycles Unused → Blocked → AI → Unused and a joiner Unused →
AI → Unused. Every click ends at `0x447E27`: the room's dirty bit `main+0x2BEE` bit 0, `0x451180` and
`0x450F90`. The branch targets inside `0x447C56..0x447D95` are `0x447C95`, `0x447CCC`, `0x447CF2`,
`0x447CF6` and `0x447D0F` only, and nothing branches into `0x447CB3..0x447CB7` (`mov edx,[ebx+4]; push
1`, reached only by falling through `0x447CB1`; `eax`, `ecx`, `edx` and the flags dead there — `eax` reloaded at `0x447E27`, `ecx` set at `0x447CC0`, `edx` by the load itself; `0x447CB8`
is the removal's `push edx; call 0x453010`). Impure's AI button detours `0x447CB3` ([[Impure GitHub] ImpAI in the
engine](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/impai.md), *The network choice*).

**The room compacts its rows by moving records.** When the dirty bit is set and the room is not being
built (`0x512994` ≠ 0), the update finds the first free row and the next seated row after it
(`0x44A7EC..0x44A877`; seated: `[rec]` ≠ 0 and type 1, 2 or 3 with `+0x146` ≠ 10) and swaps the two whole
`0x14B`-byte records through a frame copy (`0x44A889..0x44A8BE`), then sets the later one to type 0 and
`[rec]` 0 (`0x44A8BF..0x44A8C6`). So a row index is not a seat's identity in the room: whatever is kept
beside the records by row follows the wrong player after a compaction, and what the record itself holds
— its DPID, its names — moves with it.

**The add-AI path** (`0x447D0F..0x447D90`) reads the host's PlayerInfo (`0x456850`) and adds nothing when:

1. `+0x9B` bit 15 is set, **the game is closed** — written only from the `GAMEOPEN` gadget (`0x505538`,
   `0x448A7D..0x448AA8`); `0x448313` shows "Can't add another player when game is closed."
   (`0x505D84`) and sets the row to type 0;
2. `+0x9B & 0x1800` is `0x1000`, **the commander option 2, Deathmatch** — the `COMMANDER` gadget's bits
   (`0x50554C`, cycled 0→1→2 at `0x4484FD..0x448546`, copied to `main+0x39229` at Start). The room's
   update `0x448C70` also **removes every AI already seated** in that mode: each active row of type 2,
   or type 3 with `+0x94` = 2, gets `0x453010(dpid, 0xB)` and `0x450F90()` (`0x4490C1..0x449129`);
3. `0x457B90()` ≠ 0 — **this peer already runs an AI**: it counts the active type-2 rows
   (`0x457B90..0x457BBB`), so stock lets each peer host one AI seat at a time (a row added but not yet
   activated is not counted). Its neighbours: `0x457AF0` counts active humans (type 1, or type 3 with
   `+0x94` = 1), `0x457B40` active AIs (type 2, or type 3 with `+0x94` = 2).

Otherwise it calls **`0x451220(row, 2)`** (`0x447D90`), picks the first logo no active row uses
(PlayerInfo `+0x96`), and goes on to the tail at `0x447E27`.

**The row's label** is the record's long name: the room's update tests the dirty bit at `0x44A7CC`
and calls the row refresh **`0x448C70`** (at `0x44AE00`, host and joiner alike; its other caller the
room's init `0x44A5C6`), which writes each `PLAYER<n>` gadget's text from `rec+0x2B`
(`0x4A0BF0(gui, "PLAYER<n>", name, 0)`, `0x4495A4..0x4495E3`), and clears the bit at `0x44AC02`. The
`0x20` PlayerInfo carries no name: a row's names reach another peer from DirectPlay, copied by the
join (`0x450A10` from GetPlayerName `0x4CA7C0`, an unbounded copy, `0x450B7E..0x450BC4`) and by the
system case `0x103` (`DPSYS_SETPLAYERORGROUPNAME`, each name bounded to 30 bytes,
`0x45469E..0x454737`). **`0x450090(row, short, long)`** (stdcall, `ret 0xC`) renames a row: `+0x2B`
and `+0x49`, both bounded to 30 bytes (`0x4500B5..0x4500D6`), then DirectPlay's SetPlayerName on the
row's DPID (`0x4CA800`, vtable `+0x78`, guaranteed); no call and no stored pointer reach it in
retail [INFERRED: SetPlayerName raises the `0x103` on the other peers, DirectPlay's documented
behaviour].

**`0x451220(row, type)`**, add a local player (`stdcall`, `ret 8`; callers `0x447D90` with type 2,
`0x427EC3` with type 1 for the local human, and `0x451A30`, the join): `0x463C60(type)`
(`0x45125E`); the name is the player's for type 1, else `AI:%s` (`0x5064B4`, pushed at `0x451310`, its
only reference) with the long name `+0x2B` of the controlling row `main+0x2A42` (`0x4512F0..0x45131E`),
written by an unbounded `sprintf` into a 0x100-byte frame buffer and **cut to 16 characters by the
store at `0x45131E`**, whatever the format — the cut that keeps the join's unbounded copy into the
30-byte name fields safe; PlayerInfo and record fields; then the native
CreatePlayer `0x4CA6A0` (`0x451421`) with `rec+4` as its `lpidPlayer` (`0x4513AD`), so **the AI gets
its own DirectPlay ID in `rec+4`**. A failure undoes the type (`0x463C60(0)`) and shows "Direct Play
failed to add new player". It never writes `[rec]`.

**Activating it: `0x450A10(dpid)`**, the join (callers `0x427EEE`, `0x4281DD`, `0x45162D`, `0x454143`).
A row that already holds the DPID with type 1 or 2 and `[rec]` = 0 is activated as that type,
`0x464290(row, +0x73)` (`0x450C29`); a DPID no row holds takes the **first row with `[rec]` = 0 and
`+0x73` ≠ 4**, which becomes type 3 (`0x450B16`) and gets the DirectPlay names. Either way `+4` =
DPID (`0x450C39`). In a network game every active local type-1 or type-2 row then broadcasts its
PlayerInfo as a `0x20` (`0x450C56..0x450D1C`), with the row's DPID at message `+0x91`. **A battle-room
AI is activated on its own peer by the create-player system message, `0x454143`** [INFERRED by
elimination]: `0x427EEE` passes the local human's DPID; the start path's loop `0x4281BD..0x4281F4`
passes only rows already active, which case (a) refuses; `0x45162D` is the enumeration callback
`0x4515D0` of the join `0x451A30`, run before this peer can have added an AI; and the system dispatch
`0x453D90` runs case 3 only when the destination is an active local type-1 row
(`0x453ED4..0x453EF1`). That DirectPlay delivers the message for a locally created player is the
inference. **The activation is fast, and the room moves the seat as soon as it lands**: the add takes
the clicked row (`push ebp`, `0x447D8F`), and once the row is seated the compaction moves it to the
first free row before it. MEASURED 2026-11-12, the reference setup, Wine (`tools/impai/netprobe.py
activation`, host in record 0, joiner in record 1): the joiner clicked `PLAYER3`; at the first read,
0.58 s later, record 3 was free again (`[rec]` 0, `+0x73` 0, `+4` −1, `+0x1C` 0) and stayed so for
5 s, while the `PLAYER2` row read `AI:<the joiner's name>`. The compaction swaps only a seated record
(`[rec]` ≠ 0), so the seat was activated within 0.58 s of the click; which caller activated it is not
established by that.

**The same seat on two peers:**

| Field | The peer that added it | Every other peer |
|---|---|---|
| `[rec]` | 1 | 1 |
| `+4` | the AI's own DPID | the same DPID |
| `+0x73` | **2** | **3** |
| PlayerInfo `+0x94` | 2 (`0x463C60`) | 2, copied from the owner's `0x20` by its receiver `0x454874`, for an active type-3 row only (`0x45490F..0x45493B`) |
| row index | the row clicked, then the first free row before it once the room compacts (MEASURED, above) | the first free row at the join: **can differ** |
| unit block | sorted by DPID in a network game, so the same block on every peer ([units](units.md)) | the same |
| AI object, acquisition record, profile, economy pass and handicap | yes | none |

**A departed peer's AI seats go with it, on every peer that remains.** An AI row carries its adding
human's `+0x0C` on every peer: `0x450530` (the end of every activation, `0x450D22`) numbers each
active row with `+0x0C` = 0 — 1 at once on the host, else through a `0x21` to the host carrying, for an
AI, the controlling human's DPID (`0x45070E..0x450729`); the host's `0x21` case (`0x4559F5`) takes the
controller row's `+0x0C` (`0x455D22..0x455D4F`), else the lowest free number 1..10, and answers a
`0x22` that writes it (`0x455E3B..0x455F41`) [INFERRED: on every peer; its sender is the generic
`0x451DF0`]. A departure reaches the leave `0x453010(dpid, reason)` by the leaver's own `0x1B` (one per
local type-1/2 row; the receiver `0x454E09`), by DirectPlay's drop (system case 5, `0x453F20`; in play
`0x453010(dpid, 1)` at `0x45404B`) or by `TIMEOUT.GUI`'s `REJECT` (`0x453A2B`, reason 6). On a type-3
remote **human** `0x453010` removes **every row whose `+0x0C` equals the human's** (`0x4532B7`), its
AIs with it, through `0x452CC0`, and sets each `+0x22` = reason (`0x4532D6`, a byte); a remote AI named
directly is removed alone (`0x4532FA`). `0x452CC0` clears the local rows' alliance bytes for it, runs the
**kill-all `0x486F10`** — every live unit detonated (`0x49B000(unit, 1)`) and destroyed — and frees the
record (`0x463C60(0)`, `[rec]` 0, `+4` −1, `+0x0C` 0, `main+0x2A3C` − 1), electing a new host when the
departed held the host bit (`0x452EE3..0x452FF8`, the active type-1 or type-3 row with the highest DPID,
`+0x94` not tested). The `0x1C` case `0x454EC4` is no route: its only sender `0x452800` has no caller.
The `0x1B` receiver passes the message's byte `+5` as the reason (`0x454EAC..0x454EBA`).

**A peer that leaves through its menus takes its AI seats at once; one that dies does not, for minutes.**
MEASURED 2026-11-12, the reference setup, Wine (`tools/impai/netprobe.py departure`, one computer seat
on each peer, the joiner gone at GameTime 1800, the host's records and units read 28 times in 60 s):

- **through its menus** (`--route menu`): both of the joiner's records on the host — its human and its
  AI, each with `+0x0C` 2 before — were free 1.3 s after it left, `+0x22` 1, and neither owner had a
  live unit;
- **its processes killed** (`--route kill`, `tacli stop --hard`): for the whole 60 s both records stood
  as before (`[rec]` 1, their DPIDs, `+0x73` 3, `+0x0C` 2, `+0x22` 0), both owners kept their live
  units, and the host's game ran on (its heartbeat's `tick` kept advancing). So no
  DirectPlay drop (system case 5) reached the host's pump in 60 s.

What removes a dead peer is then the timeout [DISASSEMBLED; not yet seen to fire]: `0x453C20`, from the
dispatcher's tail, raises it for the first type-3 row silent for more than `main+0x37F31` seconds — 30
by default (`0x49EE9A`), a command-line value clamped to 30..300 (`0x49F43D..0x49F454`) — unless two
silent rows have different `+0x0C`, and the countdown at `0x453832..0x4538C6` shows
`main+0x37F31` + 120 less the silence and, when it runs out, calls `0x453010(dpid, 6)` itself
([units](units.md), the player record's `+0x1C`). On a type-3 human that removes its AIs with it, as
above. So with the default a dead peer's seats stand for about 150 s, past the probe's 60 s; the
probe now watches the kill route for 200 s.

**The engine's own "remote AI" test is `+0x73` = 3 and PlayerInfo `+0x94` = 2**: the unit-sync wait
`0x46E000` does not wait for such a row, or for a type-2 row (`0x46E03D..0x46E04C`), and the alliance
code at `0x452A3A..0x452A57` treats both alike. The `0x28` resource send `0x4573D0` goes only to
remote humans (`+0x94` = 1), so other peers' copies of an AI's resources are not refreshed by stock.
**The loader does not run the skirmish seat fill in a network game** (`0x497532..0x497540`: the fill
at `0x49757C` needs game mode 2), so the battle room's rows reach the level as they are.

**The battle room's Start refuses only a game on one team** [DISASSEMBLED 2026-11-12]. A row's team is
`rec+0x13F`, 0..4 or 5 for none. The START action (`0x44871D`, in `0x447B10`) first counts the humans
whose PlayerInfo `+0x9D` has bit 2 (`0x44872A..0x44877F`) and refuses with fewer than one, or with
more humans (`0x457AF0`) than three for one such human and six for two (`0x448781..0x4487AA`) [what bit
2 means not traced]; then, for each team 0..4 (`0x4487C2..0x448893`), it counts the seated records of
type 1, 2 or 3 with `+0x146` ≠ 10 on that team (in play, `main+0x2A44` bit 2, only those with units
alive or none yet created) and refuses with "Can not start game with all players on the same team."
(`0x505D38`, `0x4488A5..0x4488CC`) when that count equals every seat, humans `0x457AF0` plus AIs
`0x457B40` (`0x4487B0..0x4487C4`). A seat with team 5 is counted in no team. **Every seat starts at
5**: the activation `0x464290` writes it (`0x464371`), and every path of the join `0x450A10` reaches
the activation at `0x450C29`. The team changes only through the `TEAMICONS<n>` gadget (`0x505C8C`) in
`0x447B10`, which steps it (team + 1) mod 6 (`0x4480A7..0x4480B3`, then `0x452BD0`, not read);
`0x447FB9`, which sets it back to 5; and the receiver at `0x454DE4`, which copies another peer's value
for its row. A sixth writer, `0x446F8E` in `0x446F50`, has no caller and no stored pointer (call
listing, rel32 scan, absolute-address scan). The room's compaction moves the byte with its record. So
**a room in which nobody clicks a team gadget always starts**: every team 0..4 counts no seat, and the
seats are at least the two humans.

**No order crosses the wire.** The order code (`0x438000..0x441000`: `0x43ADC0`, `0x43F0E0`,
`0x43B0B0`, `0x43A1F0`, the controllers `0x43B7C0`/`0x43BAD0`) calls neither sender `0x451DF0` nor
`0x451BC0`, except through the COB script-start senders `0x456190`/`0x456290` (a `0x10`, from the
unit owner's DPID). On a receiving peer a unit of a type-3 owner runs no order controller, no mover
and no AutoAim (`0x48AEB5..0x48AECD`); it moves when its owner's `0x2C` arrives. The owner streams
the results from the AI's own DPID: the `0x2C` unit stream is built per local type-1/2 record by
`0x48B710(rec)` (one caller `0x48B003`) and sent from `[rec+4]` (`0x48B8FD`), and the creates `0x09`,
hits `0x0B`, deaths `0x0C`, shots `0x0D` and script starts `0x10` come from the unit's owner
(*The network receivers take a unit index straight off the wire*, below).
The sender `0x451DF0(src, buf, len)` refuses a source that is not an active local type-1/2 row with
`+0x22` = 0 (`0x451E7E..0x451EA5`), so only the adding peer can speak for the AI, and the receive
pump drops a message whose source is local. Only the owner decides a death.

**Not measured**: which caller activates a battle-room AI (`0x454143`, inferred by elimination above;
the activation itself is measured within 0.58 s), the timeout's removal of a dead peer
(`tools/impai/netprobe.py departure --route kill`, now 200 s), and a joiner's records on a third
peer. The host's kick `0x446080` is not read. A joiner's Difficulty after Start is measured: 0, its
own ([sim](sim.md), *Difficulty and the AI handicap*).

### The network receivers take a unit index straight off the wire — `0x09`, `0x0B`, `0x0C`, `0x2C` [DISASSEMBLED 2026-09-25]

Landing B3 of [[Impure GitHub] the port's section B](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/sim-fixes.md). The dispatcher `0x45486D` indexes the
jump table `0x455F84` by `code − 2` and gives each case the sender's player record in `edi` and the
record pointer on the stack. Five cases index the unit array — begin `*(main+0x14357)`, last
inclusive `*(main+0x1435B)`, stride `0x118` — by a `u16` from the record with no bound, and one also
by a signed delta, an unbounded type, and a signed round-robin remainder (the heading keeps the
four this section first listed, since other pages link to it):

| code | case | handler | the unbounded reads |
|---|---|---|---|
| `0x09` | `0x4553DA` (→ `0x4553E9`) | `CreateFromNetwork 0x4861D0(player [esp+0x14], rec)` `ret 8` | index `rec+3` (0 faults at `0x486237`), type `rec+1` (indexes the def table `main+0x1439B + type·0x249` at `0x48626F`) |
| `0x0B` | `0x45540D` | `0x489CE0(rec)` `ret 4` | victim `rec+1`, attacker `rec+3` (`0x489CED..0x489D36`); a heal-kind writes HP at `0x489D80` |
| `0x0C` | `0x45541C` | `0x4866D0(rec, 0)` `ret 8` | index `rec+1` (0 faults at `0x486706`), killer `rec+7` (`0x486753..0x486777`; 0 → NULL, handled) |
| `0x2C` | `0x4553EE` | `0x48B920(player edi, pkt)` `ret 8` | dirty-entry delta (signed, `0x48B985`), type (`0x48B9AD`), the mover after a refused create (`0x48BA05`, TADR's 13 field faults at `0x48BA07`), the round-robin type (`0x48B40E`) and model object (`0x48B49C`), and the **signed** `idiv` remainder at `0x48BAAB`; the bit reader has no end, and the message's own `[16]` size is read and discarded (`0x48B944`). Two unit references ride inside it: a `0x4FD9E0`-class move payload's target (`0x44E0D0`, scaled at `0x44E0DE..0x44E0F9`) and the round robin's carrier (`0x48B56B`, scaled inside `0x48AB70` at `0x48ABAF..0x48ABC4`) — below |
| `0x0A` | `0x4553FE` (→ `0x455408`) | `0x48AB70(rec)` `ret 4`, [attach and detach](units.md#0x48ab70--attach-and-detach-one-unit-to-another--mapped-by-us) | child `rec+1` (`0x48AB8A..0x48AB9F`), parent `rec+3` (`0x48ABAF..0x48ABC4`), each 0 → NULL, and a NULL child returns having done nothing (`0x48ABC7`) while a NULL parent is the detach (`0x48ABA9`); the child is then read at `+0x110` (`0x48ABCF`) and the parent at `+0x110` (`0x48ABFD`) and written at `+0x8A` (`0x48AC82`). The sender, the wrapper `0x48AAC0`, writes its child's own `+0xA8` (it reads the child's `+0x110` at `0x48AAC7` first, so the child is never NULL) and its parent's or 0 |

**The player block** each `0x2C` path trusts: `[player+0x67]` = first slot, `[player+0x6B]` = last, and
`10·[main+0x37EE6]+1` slots with slot 0 a sentinel. The block is assigned at `0x4858A6..0x4858E0` as
`first = begin + (1 + k·N)·0x118`, `last = first + (N−1)·0x118`; that is the shape the entry check
`0x48B960` verifies (a wild `[player+0x67]` fails it even where a 16-bit delta could not). `k` is a
**rank**, not the record's index: the blocks are handed out in the order of an insertion sort
(`0x485657..0x4856C0`) that, in a network game, compares the records' DirectPlay ids `[rec+4]`
(DISASSEMBLED). Confirmed live 2026-09-25 in a four-player game with an AI seat: blocks at slots 1,
1501, 3001, 4501 and 6001, `N` 1500, and on one joiner record 2 held the block at 6001.

DISASSEMBLED 2026-10-05 for offline owner reconstruction: `0x48566C` calls
`0x435100`; only result 3 takes the ID comparison (`0x485671..0x48567E`).
Other modes compare record pointers at `0x485680`. Changing native IDs in an
offline skirmish therefore cannot recreate the recorded native block order.
The block initializer writes player first/last pointers `+0x67`/`+0x6B` at
`0x4858BD`/`0x4858E0`, copies those units' global `+0xA8` IDs into player
`+0x6F`/`+0x71` at `0x4858ED`/`0x4858F8`, then loops inclusively through the
block (`0x4858FC..0x485925`), fixing unit owner pointer `+0x96` at `0x485902`,
owner row `+0xFF` at `0x48590E` and group `+0xAC=-1` at `0x485914`.
Sentinel slot zero gets owner `NULL`/row 255 at `0x485880`/`0x485887` and is
outside the loop. The insertion fallback calls comparator `0x485940` at
`0x485691`. Its body (`0x485940..0x485974`) calls `0x435100`, the three-byte
`mov eax,[ecx]; ret` mode getter, then returns unsigned less-than on native
IDs for mode 3 or record pointers otherwise. The insertion helper `0x488920`
calls that comparator at `0x488938` and `0x48894C`, shifts pointers backwards
and returns with `ret 0xC` at `0x488958`. The minimum-element invariant and the
other sort comparisons are in *Replay player names and unit-block ordering*.

**Allocation ownership boundary [DISASSEMBLED + SOURCE + MEASURED 2026-10-05].**
Both sort branches reach `0x48587E`; the fixed ten-row branch jumps there at
`0x4856C2`. Its stack holds the freshly allocated unit base at `esp+0x14`
and exactly ten sorted player pointers at `esp+0x18..+0x3F`. The array is
zeroed by `0x485554..0x48555E`; the global slot word `+0xA8` is assigned at
`0x485603` and definition-table pointer `+0x92` at `0x485617`, before sorting.
`0x48587E` clears EDI, `0x485880` sets the sentinel owner row to 255 and
`0x485887` sets its owner pointer to NULL. `0x48588D` then points EBP at the
stack's player table and `0x485894..0x48592E` initializes all ten paired blocks.
The native allocator's three named allocation calls are at
`0x485515`, `0x48557D` and `0x48559C`, all targeting `0x4D83B0` with two
caller-popped arguments. This work reads their call contract, not the allocator's
complete heap implementation.

`tagpu_replay.c:mp_arena_order` observes the nine nonrelative bytes at
`0x48587E` (XOR EDI and the whole sentinel-row MOV). A multiplayer puppet
reorders only the bounded stack permutation according to frozen actor global
blocks; vacant rows and ranks pair in ascending order. The native loop remains
the sole initializer of all paired player/unit ownership fields. Counts and the
fresh arena base must agree with the recording before the stack changes. A
refusal stops application before any recorded unit is constructed. The seating of a
mode-3 recording arms it, and that recording's first step refuses to apply units
unless it reported READY. Other levels leave the stack unchanged.

**The allocator run outside the game** [DISASSEMBLED + MEASURED 2026-10-05]
(`tools/replay/recmp_arena_test.c`, `recmp_arena_test.py`). The test loads the retail
image into its own process under Wine and runs `0x4854A0..0x48593B` (the allocator,
whose plain `ret` is `0x48593B`) with the comparator `0x485940..0x485974`, retargeting
24 absolute operands: the 21 four-byte reads of the main pointer `0x511DE8` in that span,
each after an `A1` or an `8B` with a disp32 ModRM (`0x4854A4`, `0x4854B5`, `0x4854CA`,
`0x4854DD`, `0x4854F7`, `0x48551C`, `0x48552C`, `0x485562`, `0x485584`, `0x4855A3`,
`0x4855B2`, `0x4855E0`, `0x48560C`, `0x48561E`, `0x48562D`, `0x48565C`, `0x485794`,
`0x48582D`, `0x485896`, `0x4858C2`, `0x485941`), and the three `push 0x485940`
operands naming the comparator (`0x48568B`, `0x485744`, `0x485765`). A byte scan of
`0x4854A0..0x485974` finds those 21 and those 3 and no other occurrence of either value.
Relative calls keep their displacements, since the whole image moves together; the
allocation call `0x4D83B0` is the one dependency substituted. MEASURED: 206 reordered
allocations and two stock-order controls preserve every global slot and all ten blocks.

**Thread handoff.** This allocator runs on the loader thread, through
`0x497180` → `0x497581` → `0x4917D0` → `0x4918D4` → `0x4854A0`.
The Start's seat fill precedes the loader-start call `0x4B6B20` at `0x4982CA`,
which takes entry `0x497C70` (the CRT thread wrapper), not the allocator itself.
The callback consumes an immutable copied roster published at seating with
`InterlockedExchange`, claims it with `InterlockedCompareExchange` and publishes
READY or FAILED through another interlocked operation. It neither reads the
mutable reader nor writes the game-thread failure flag. At the first step,
`first_checks` requires READY before construction. The engine reaches that step
only after its loading-state test of `main+0x38D75` bit 1 at
`0x498342..0x49834D`; the loader's final store sets that bit at `0x497C62`,
after the allocator and its callback have returned. Start undo precedes thread
creation, and replay teardown follows that load-done gate, so the copied plan
cannot be reset while this loader still consumes it. The owning thread and the
publication/result ordering are separate facts; a fast load proves neither.

`tools/replay/recmp_arena_test.py` executes the retail allocator, comparator and
insertion helper in a relocated image inside a standalone Wine fixture. Its
24 verified absolute operands (21 main-pointer reads and three comparator PUSH
arguments) are retargeted; all relative calls retain their original displacement.
Only the three heap calls use a fixture allocator. It does not call the exe
entry point or launch a game. Two untouched controls reproduce pointer-order
offline blocks and native-ID-order multiplayer blocks; 206 reordered allocations
then verify all ten first/last pointers and IDs, every unit owner pointer/row,
group -1, preserved global slot ID and the sentinel. Actors cover one through
ten, including noncontiguous active blocks; each values 1, 20, 1,500 and 6,553
exercise the copied bounds. The latter is a format-bound control, not a claim
that the game permits that unit limit. 640 copied permutations, overlapping
input/output and twelve unchanged-output refusals also pass. The production hook
is installed and inert through all four processes of the coverage skirmish
regression. Multiplayer loader admission and native owner-unit reconstruction
remain unverified.

**Which thread.** The receivers above run on the game thread only, by the dispatcher's gate:
`0x451FD0` (called at `0x491369`) is the only filler of the receive-mask table `0x512BC0` for these
codes, and gives `0x09`, `0x0A`..`0x10` and `0x2C` the mask 4 (`0x451FE7..0x452017`, one store each;
`0x0E`'s is `0x45200B`). The dispatcher passes a code in net state 5 only with mask bit 1
(`0x454745..0x454760`), in state 6 only with bit 2 (`0x454762..0x45477D`), and in any other state only
with bit 0 (`0x454791..0x4547A7`); a code whose bit fails in state 5 or 6 goes straight to `0x455F50`
(`0x45477F..0x45478B`, the `je` at `0x45478B` state 6's), never on to the bit-0 test. State 6 is set at
`0x498445`, on the game thread after the load (state 5 during it).

**One receive, one message.** In retail, the pump `0x453D40` calls `0x4534E0` per message (`0x453D94`), which
receives into the buffer at `main+0x2A38` — through the transport `0x462F30` when `[0x506DBC]` is set
(the image's 1), or straight from DirectPlay (`0x4C9840`, `IDirectPlay::Receive`) when a `-p` switch
below 0 has cleared it (`0x49F23F` → `0x4578D0` → `0x4619EB`). A too-small buffer is grown and the receive retried
(`0x453565`, `0x4535EE`). The delivered length is handed only to the statistics call `0x415EF0` (code,
length, 0; at `0x453595` and `0x45361F`) and then dropped: the pushes before each call,
`0x453585..0x453594` (transport) and `0x45360F..0x45361E` (raw), take the length from the local
`[esp]` and the code from the buffer's first byte, so the spans B3 compares before replacing the calls
are `0x453585..0x453599` and `0x45360F..0x453623`. The transport's splitter `0x463790` walks a
packet after its 4-byte header, taking each message's length from the table at `0x512AD8` by code —
except a `0x2C`, whose length is its own `[16]` size, read at `0x46391F`/`0x4639E5` — and stops at a
message that does not fit what is left (`0x46393E`, `0x463B3B`), so on the transport a delivered
`0x2C`'s length **is** its size field. A code outside `[2, 0x2C]` ends the walk (`0x4638F2..0x4638FC`).
The pump takes its message pointer once, before its loop (`0x453D90` → `[esp+0x10]`; the back edge
`0x455F59` re-enters at the call `0x453D94`, which returns to `0x453D99`, `test eax,eax`, the result kept
at `[esp+0xF0]` for `0x455F50` to test — the return address B3's length capture checks before it
writes the pump's `[esp+0x10]`), and the dispatcher's cases read the message there
(`0x4553DA`, `0x4553EE`, `0x4553FE`, …; one, `0x45504A`, builds a `0x1C` reply in the buffer itself);
no other instruction of the pump writes that slot or takes its address. The growth is `0x4D84A0(block, "PACKET DATA AGAIN", size)` → `0x4D84C0`, a realloc
[INFERRED: the block and size in, the block out; `0x4E9020(block, size)` inside], so a growth that moves
the block inside one pump call leaves every later message of the call dispatched from the freed
block (DISASSEMBLED). `main+0x2A34` (the capacity) and `main+0x2A38` (the buffer) have no writer by
displacement other than the two growth paths, yet hold 0x2000 bytes at the main menu before any
session, so something of another form sets them; MEASURED 2026-09-25, they stayed 0x2000 at one
address through a four-peer tier-2 game on every peer. On the transport no well-formed message
comes near that: the splitter's longest fixed length is 186 (code `0x20`) and a `0x2C` is capped by
its sender, so a growth — and the stale pointer — takes a malformed message. Nothing reads a message after its case returns: each
case jumps to `0x455F50` (the case calls return to `0x4553E9` for `0x09`, `0x4553F9` for `0x2C`,
`0x455408` for `0x0A`, `0x455417` for `0x0B` and `0x455428` for `0x0C`, each a `jmp 0x455F50`), and
the next message is a new receive. A length of 0 keeps the splitter's
counting loop (`0x4638F0..0x463947`) on the same message for good whatever the code (`sub edi,eax`
with eax 0, then `inc ebp` and back), and its third walk (`0x463AD3..0x463B8B`, entered at
`0x463ABB`) queues the same message until the queue holds 512 (`0x463B46`) (DISASSEMBLED). Both
take the length at one place after the `0x2C` and table paths join: `0x463939` (code at `[esp+0x28]`,
stored `0x4638F4`) and `0x463B33` (code at `[esp+0x2C]`, stored `0x463AD9`); the queuing pass
`0x4639BC` runs the count the counting pass found. Each loop's head loads and stores the code —
`0x4638F0..0x4638F7`, and `0x463AD5..0x463ADC` from the third walk's `mov al,[esi]` at `0x463AD5`
(entered there from `0x463AD1`, and through `0x463AD3` from the back edge) —
the spans B3 compares with the two length points. The counting loop's exit is `0x463949` (`mov
[esp+0x24],ebp`, the count found; `[esp+0x28]`, what is left, at `0x46394D`), where a code outside
`[2, 0x2C]` (`0x4638F8`, `0x4638FC`) and a message that does not fit (`0x463940`) go; the splitter's
`return 1`, `0x463B91` (`pop edi` … `ret 0x18`), is where a count of 0 (`0x463953`) and every end of
the third walk go — a code outside `[2, 0x2C]` (`0x463ADD`, `0x463AE5`), a message that does not fit
(`0x463B3D`), a full queue (`0x463B4C`). B3's refusal of a length ends each walk through those same
exits (`0x463949`; `0x463B91`). The table `0x512AD8` (a `u16` per code, stride 4,
filled at `0x451FD0..0x452311`) read live 2026-09-25: 0 for codes 4 and `0x2B` — which would hang the
counting loop the same way — and at most 186 (code `0x20`) for the rest of `[2, 0x2B]`.

**A packet's messages are not all read at once.** With its last argument nonzero (`0x463963`) the splitter gives
each message a due tick: the first the current one, and one tick more for each next message (`0x463A79..0x463A8B`),
or all of them spread over 30 ticks when there are more than that (`0x46396F..0x4639A6`: the window is the
current tick less the queue's first dword, 30 at most). `0x462F30` leaves a message queued while it is 1 to 30 ticks
from due (`0x462F79..0x462F88`). A packet that finds messages still queued makes those due at once
(`0x4637C0..0x46385D`) (DISASSEMBLED). MEASURED 2026-12-31: a 24-message packet was read one message at a time,
31 ms apart, so the window was not the few ticks since the sender's previous packet; the first dword
stays 0 [INFERRED]. What is still queued when the sender's disconnect is noticed is never read (same games).

**A wire `0x09` comes from its unit's own player.** The transport sender is the dispatcher's `edi`,
which `CreateFromNetwork` pushes last (`0x4861EC`), so it is `[esp+0]` at `0x4861F7`. MEASURED
2026-09-25 on four peers of a tier-2 game (three humans and an AI seat on the host): all 18 011 wire
creates put the unit in the sender's own block, the player argument always equal to the sender —
including the AI's, which arrive from the AI's own player record, not from the human hosting it.
The pump names that record before the dispatch (DISASSEMBLED): it compares `[main+0x4C9]` [INFERRED:
the id the receive reports as the sender] with the DirectPlay id `[rec+4]` of each of the ten records
whose `[rec+0x73]` is nonzero (`0x453DBD..0x453E12`), keeps the match's index at `[esp+0x14]`
(`0x455F78`), or 10 when none matches or the id is −1 (`0x453E14`, `mov byte [esp+0x14],0xA`), and
takes the record `main+0x1B63 + index·0x14B` (`0x453E84..0x453EA1`) — for a sender it cannot find,
record ten, one past the ten. Ten is the engine's own count of the records: the loop at `0x406E05`
(`mov ebx,0xA`, in the AI plan's `Weight` command `0x406DB0`) steps `0x14B` over them (`0x406E2D`)
and ends after ten (`0x406E33`). B3's `0x09` stub bounds the sender to one of the ten before it reads
the sender's block.

**The `0x2C` stream.** `0x48B920` reads `[8] code, [16] size, [32] GameTime` (the bit reader
`0x415DC0(nbits)`, thiscall `ret 4`, ecx the reader `{u32* buf, u32 dword_idx, u32 bit_idx}`), then a
dirty list of `[16] delta, [typeBits] type` (typeBits `main+0x14393`) and the move class's payload
(the writer ends the list once the message holds 0x200 bytes, a test made after each entry is
written, `0x48B7E5..0x48B7FB`, so the last entry, the terminator and the round-robin entry can take a
message past 0x200), a `[16] 0xFFFF` terminator, and one round-robin full-state entry
for slot `GameTime % N` (`0x48B3F0`). The **dirty list's walk** starts at the block's first unit every message
(`0x48B766`, `mov esi,[edi+0x67]`; the block's end test `0x48B76C`) and an entry's slot is its index
less the block's first (`[[unit+0x96]+0x6F]`); the receiver places it from the block's first slot
again (`0x48B985..0x48B99A`: `first + delta × 0x118`, the delta signed and `0xFFFF` the end), so the
entries may come in any order. At about 15 bytes an entry the 0x200-byte budget (`0x48B7F6`) holds
about 33 a message, and while more units are dirty the block's high slots wait for the round robin:
MEASURED 2026-11-20 (`tools/mp_agree.py`, two peers of 1499 kbots on Town & Country paused at GameTime
5400, `tagpu_netlog.on`; each figure the worse of the two peers, a lag the worst over the runs named):
with our pathfinder 509 units left dirty after the average message, a unit's entry waiting up to 5266
ticks and its copy standing up to 1408 world units off its owner's (three runs), worst in the top fifth
of the slots; with the engine's pathfinder 328 left, 2273 ticks and 296 world units (two runs). Impure
walks the list in turn, in up to four messages a tick (`tagpu_patches.c`, `unit_stream`; *The size
of a `0x2C` and the step it drives*, below). In turn with one stock-sized message: 297 left, at most
42 ticks and 157 world units (one run), the lag the same in every fifth of the slots (90th
percentile 16 to 30). A dirty entry whose type differs from its slot creates the unit
(`0x48BA00 → 0x4861D0`, returning to `0x48BA05`); the round robin creates at `0x48B497` (returning
to `0x48B49C`). A type with no move class (`def+0x22F != 1`, `0x4862CF`) leaves the mover `[esi]` at
0, and `0x48BA05` dereferences it — so the **dirty list** checks the move class, which is also the
sender's own rule (it lists only units with a mover, `0x48B782..0x48B786`). The **round robin**
carries every unit, structures included, and tests the mover itself before its one use (`0x48B6E8`:
`[edi] == 0` skips to `0x48B6FC`), so there a type with no move class is well-formed and only the
type is bounded; its after-create guard is on the model object `[edi+0x9E]` (the Object3do, set at
`0x485DCC`; `+0x9A` is the COB script), which `0x48B4A6` writes through
(DISASSEMBLED; MEASURED 2026-09-25: the AI's structures, types 78 and 112, arrive in the round robin
on every joiner of a four-peer game). GameTime is `main+0x38A47`,
incremented at `0x4954C0`; `UNITINFOCount` is `main+0x1438F` (the type bound `[1, count)`).

**What the round robin means for a copy.** N is the slots of a player's block, the word
`main+0x37EE6` (`0x48BAA3`), so a unit's full state reaches a peer once every N ticks, its build
fraction `+0x104` among it as a byte (`0x48B246..0x48B275`): 0 for 0.0 (`fcomp [0x4FD748]`, `0x48B24C..0x48B257`), else
`1 − _ftol(f × −254.0)`, which is 1 + ⌊254 f⌋ (`0x48B259..0x48B26F`, the −254.0 at `0x4FD74C`);
the receiver multiplies it by 1/255 (`0x4FD750`), so a copy of f > 0 reads (1 + ⌊254 f⌋) / 255
[DISASSEMBLED 2026-12-11]. A structure's copy, which
the dirty list never carries, is still between two turns. MEASURED 2026-12-11, two peers on
loopback, 1500 slots, an ARMVP the host built in 164 s, both machines' `+0x104` read about every
0.5 s: the joiner's changed at 6.09, 55.19, 105.27 and 155.76 s, to 245, 168, 92 and 15 255ths,
each within a 255th of the owner's at that reading; it went to 0.0 within one reading of the
owner's. A second build:
9.23, 59.20, 109.32 and 158.91 s. The message's GameTime is its owner's, and the receiver keeps
it at the owner's player record `+0x18` (`0x48B963`). Two peers' own GameTimes differ (MEASURED
the same day: 35 178 on the joiner while its record of the host read 35 220), so the turn a copy
holds is dated by `+0x18`, not by the local clock: the last tick T below it with `T % N` the
copy's slot, the slot being the unit's index `+0xA8` less the block's first (the player record's
`+0x6F`). Below, not at: Impure's sender puts a tick's stream in up to four messages and the
round robin rides the last, so the turn of the tick `+0x18` names may not have come yet.
So a copy's fraction is no rate: [[Impure GitHub] build time](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/build-time.md) times a remote ally's
build from its owner's own record, which the contribution channel carries every tick it changes
([[Impure GitHub] recorder](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/recorder.md)), and gives a build the channel does not tell
of no time.

Locally none of these indices can be 0 (`0x4864B0` writes the live unit's own `+0xA8`, ≥ 1), so only a
malformed or foreign message reaches them — the fix is stock-exact for every well-formed one and is
[[Impure GitHub] class local](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/sim-fixes.md#the-landings). Our stubs are entered by a jmp at a
clean 5-byte boundary (the `0x0C` destructor at `0x4866E5`, after stock's `push edi`), verify the
whole stock span first, and continue at the same address; a misframed `0x2C` points the reader at a
zero dword and jumps to the engine's own end-of-list `0x48BA28`. The `0x2C` is parsed from a copy:
at `0x48B92B` (eax = the message, loaded at `0x48B923`, stored as the reader's buffer at `0x48B933`;
`0x48B933..0x48B93E` sets the reader `{buffer, word 0, bit 0}` at `[esp+0x14..0x1C]`, with `push 8` taken)
the message's length — the receive's delivered length, kept per thread at the two statistics calls,
and the size field, the smaller — is copied into one static DLL buffer (the receiver runs on the
game thread only, by the dispatcher's gate) followed by 48 zero bytes,
and eax is the copy. The reader is then bounded by that length before each read the stubs precede:
the entry (header and first delta), the delta (the type read next), `0x48BA5E` (the flag bit read
directly at `0x48BA71`, and when set the round-robin type read `0x48B409`) and `0x48B40E`. Past the
last check the engine reads at most **229 bits** (DISASSEMBLED, every path): the move-class payload
`[vt+0x24]` then the next delta `0x48BA19` — the vtables `0x4FD458`, `0x4FD980`, `0x4FD9B0` →
`0x44EFD0` (none), `0x4FD488` → `0x44F5C0` (1 + 2 + 3 × 32 = 99, its loop a 2-bit count),
`0x4FD9E0` → `0x490A10` (2 + max(`0x44E080` 184, `0x44E9C0` 209) + 2 = 213), + 16 — and the round
robin's tail after `0x48B40E` at most 211 (`0x48B4A9..0x48B6F2`); none loops on data it reads. The
reader `0x415DC0` also loads the next dword whenever a read reaches the end of one
(`0x415E0C..0x415E3E`; a read from bit 0 of a dword takes it alone, `0x415DF5`), so 29 + 3 + 8 bytes
cover it and the padding is 48.

**The size of a `0x2C` and the step it drives** [DISASSEMBLED 2026-11-21].

- **The writer.** `0x48B710` builds the message in a bit writer inside its own frame
  (`sub esp,0x410`; the struct at `[esp+0xC]`): `0x415B60` sets `{+0 dword index 0, +4 bit index 0,
  +8 capacity 0x100 dwords, +0xC buffer = the struct's own +0x10}`, a 1024-byte inline buffer.
  `0x415C10` (thiscall `(value, nbits)`, `ret 8`) writes least significant bit first and, when a
  write fills the buffer's last dword (the index reaching the capacity, `0x415C72`, `0x415D05`),
  grows it — wrongly: `push 4; call 0x4B4F10` allocates **four bytes** (`0x415C76..0x415C7B`), the
  doubled capacity is stored into them and the whole old buffer copied over them
  (`0x415C8F..0x415CAA`); a value that spans two dwords takes the same growth at `0x415D14`.
  `0x415BB0` is the same growth with the same four bytes (`0x415BB6`; callers `0x48B87A`, `0x48B2EF`,
  `0x48B361`, `0x44F505`). So a message of 8192 bits or more writes 1 KB over a
  4-byte heap block; stock never reaches it (0x200 bytes and one entry's overshoot).
- **Its end.** After the list: `[16] 0xFFFF` (`0x48B80E`), one flag bit set unconditionally
  (`0x48B81B..0x48B84C`), the round-robin entry (`0x48B200`), the size — `dword index × 4 +
  (bit index + 7) / 8` — patched into bytes 1 and 2 (`0x48B8A9..0x48B8E3`: `0x415DA0` at `0x48B8C3` and `0x48B8E3`), and
  `0x451DF0([rec+4], buffer, size)` (`0x48B903`, stdcall, `ret 0xC`). Nothing in `0x48B710` tests the size.
- **The queue below.** In the default, queued mode `0x451DF0` hands the message to channel 0
  (`0x461990` → `0x462710`, the channel at `0x513008`). `0x4628D0` appends it to a pool buffer only
  while `used + length ≤ 0x42A` (`0x462911`), retries once on a fresh buffer, and otherwise drops it
  ("out of space in buffer!", `0x462996`). Before that, `0x462710` forces a flush (`0x4624A0(1)`,
  `0x462716..0x46272C`) when the channel's pending bytes `[ch+0x20]` have reached 0x42A or its ring
  holds 0x400 entries, and drops the message when the ring is not empty afterwards
  (`0x462731` → `0x46284B`); the flush sends the ring's entries that share the first entry's key
  (`0x46250D`, `0x462570`) and puts the others back (`0x4625CE..0x4625EE`) [the key not identified]. **A message is never split: one over 0x42A = 1066
  bytes is always dropped.** Every message of every local record shares the channel.
- **The receiver's step.** After a `0x2C`'s list `0x48B920` (stdcall `(rec, message)`, `ret 8`; its
  one caller the dispatcher's case, `0x4553F4`) walks the sender's whole block
  (`0x48BA28..0x48BA5C`) and calls, for every live unit with a mover, the movement pass `0x43DD20`
  and the sight pass `0x48A870`: a remote unit steps **once a message received**, not once a tick
  of the receiver's own clock. It then reads the flag bit (`0x48BA5E..0x48BA97`): set, the round
  robin's entry follows (`0x48BA9F`); clear, the message ends (`0x48BAC8`) — a path stock's sender
  never takes. MEASURED 2026-11-21 (`.data` archive `stream-rate`, the fight battle of
  `tools/mp_agree.py`): a sender made to send two or four whole `0x2C`s a tick put the other peer's
  copies up to 842 world units ahead of their owners, with about as many messages received as sent
  (host to joiner 10 783 sent and 10 794 received, joiner to host 10 799 and 10 781; the two peers'
  150-tick windows are not aligned, so the counts agree to a few messages and no closer).

**What Impure sends** (`tagpu_patches.c`, `unit_stream`; both sites in the fail-closed table). The
dirty list is walked in turn, from the unit the last tick stopped at. Before each entry the message
must have room for the largest entry (`16 + typeBits + 213` bits, the air payload) and the largest
end after it (`16 + 1 + typeBits + 211`) under 8191 bits; when it has not, the message ends with
its flag **clear**, is sent, and the list continues in a new message on the same writer, up to
**four messages a tick a record** (the owner's bound on a tick's traffic, 2026-11-21); the tick's
last message is the engine's own, flag set, round robin after it. The receiver's sweep is taken only
for a message whose flag is set (branch at `0x48BA28`), so a tick's messages step the sender's units
once. The largest message is 1024 bytes: under the writer's growth and under the queue's 0x42A.
MEASURED 2026-11-21, two peers of 1499 kbots, each army ordered to move as one ten times, 150 ticks
apart (`mp_agree.py --marches 10`), the worse peer:

| a tick's messages | a unit's longest wait | mean | left dirty, mean | bytes a second | a tick's most |
|---|---|---|---|---|---|
| one of 0x200 bytes, in turn | 42 ticks | 17.7 | 854 | 15 KB | 557 B |
| one of 960 bytes | 22 | 7.8 | 474 | 23 KB | 1005 B |
| up to four | 4 | 2.2 | 81 | 27 KB | 3.9 KB |
| up to eight | 2 | 1.2 | 29 | 29 KB | 7.8 KB |

The queue refused none of them and the peers agree in every row. With **two local records a peer**
— each peer its player and one hosted AI seat, all four with 1499 units ordered onto the centre, so
that a peer's two streams go through the one channel, up to 3.9 KB a tick each — the queue refused
none either (0 of 5781 and 5310 messages) and a unit's entry waited 4 ticks at most. **Every peer
of a game plays one revision.** A receiver without the branch at `0x48BA28` steps the sender's units
once a message, up to four times a tick, so the sender's format is not one an older build can be
sent. The join data's WORD `+0x11`, which stock sends and tests as 0, carries Impure's **play
revision** (`MP_PLAY_REVISION` in `tagpu_recorder.c`, 1 for this format): the host's `mp_join_admit`
takes only its own, and a host from before the number refuses it — v0.5.1 to v0.6.1 by stock's
test of the WORD for 0 (`0x45435B`), which they resume at; v0.4, v0.5 and stock before that by the
data's size — so neither build gets into the other's room. The sender uses its several messages
only while the process **holds** the revision (`tagpu_rec_mp_revision_held`: the recorder's network
sites are in, so every player it makes carries the number and its host test asks it; and the test
lever `tagpu_modprint_stock.on`, under which its players carry stock's data, is off). Otherwise a
tick is one message with the flag set, which any receiver steps as stock's. A player whose key
could not be made sends the engine's 21 bytes at the revision, which every host refuses: a current
one by the size, any other by the WORD. MEASURED 2026-11-21 on Wine (`tools/mods/modmp.py --only
older|olderhost`, v0.6.1's and v0.5's release DLLs as the older build): a v0.6.1 joiner is refused
by this build's host, *JOIN refused: older Impure build*, and logged `play revision 0, this build's
is 1`; this build's joiner lands back on Select Game from a v0.6.1 host and from a v0.5 host; two
peers of this build join and play (`mp_agree.py --marches 10`, a unit's wait 4 ticks at most, the
peers agree); with the host under the lever (`--host-as-stock`) the host sent one message a tick at
most (a unit's wait 21 ticks at most), the joiner up to four, and the peers agree. Not run: a
launch whose network sites do not go in. **Not
measured:** a link that
loses packets (the channel keeps a sent buffer about four seconds for a resend, `0x462860(4000 ms)`
at `0x460E7F`, and past 0x22 buffers reuses one still inside that window, `0x461BED` — whether a
burst of four messages a tick meets that under loss is open [INFERRED from the disassembly, not
run]); more than two peers; aircraft, whose entries are larger.

**What TADR sends** (`UnitSyncTurns.cpp`; `UNIT_SYNC_ENABLE` is the one switch of this and the two modules below). The same list, aircraft first, then ground units held up or
free again, then new paths, each kind in turn (`UnitSyncOrder.h`), but one message a tick, its flag
set, filled to 960 bytes at most (the relay, below). So the format is stock's, and it may be played with a peer that does not have
it. The air payloads' sizes were read from their writers [DISASSEMBLED 2026-12-30]: `0x44DDC0` writes 8 + 32 + 3 × 16 + 96 = 184
bits at most and `0x44E930` 1 + 6 × 32 + 16 = 209, both called through the movement's `[vt+0x28]` by `0x4908C0` (`0x490909`),
which adds 2 bits before and 2 after.
A second message of the same tick would also be wrong in a recording. The recorder's `SmartPak`
(`src/Recorder416/idplay.pas:1576`) keeps the tick of a packet's first `0x2C` and drops the others', and the reader
(`unSmartPak.txt`, `src/Server/savefile.pas:184`) counts one up for each, so the round robin's entry would be read for another
slot.
MEASURED 2026-12-30, two peers of 1499 units each on Town & Country, 1100 kbots and 399 scout planes on patrol, read paused at 30,
60, 90 and 120 s; how far a copy stands from its owner's unit, in world units, the worst of the four:

| the sender | planes: mean | planes: farthest | kbots: mean | kbots: farthest | more than 256 off |
|---|---|---|---|---|---|
| stock's list | 978 | 2853 | 153 | 1673 | 362 to 582 of 1500 |
| in turn, one message to 1024 bytes, as it then was | 81 | 239 | 11 | 99 | 0 |

With one peer of each kind, each sender's units stand on the other peer as its own row says.

**What a copy goes by, and what TADR adds** (`UnitSyncTail.cpp`). An entry of the list holds
waypoints or a goal, not the unit's place (*The payloads*, in [units](units.md)), so between two round-robin turns a copy stands
where its own steps took it. **What parts a ground copy from its owner's unit is only what it is told late.** Its step takes nothing
but its place, heading, speed and pitch, up to three waypoints, one bit, its type and the terrain. The bit is `+0x2E` bit 2,
"refused a taken cell". For its own units (owner type 1 or 2) a machine asks the occupancy test `0x47DB70` and sets it
(`0x43D8E3..0x43D92C`); a copy skips that test, so other copies never hold it up, and obeys the bit it was told last
(`0x43D92F`). A change of the bit alone makes a course dirty (`0x44F480..0x44F499`), and it is the first bit of the entry
(written at `0x44F4C6`, read at `0x44F5F9`) [DISASSEMBLED 2026-12-31]. MEASURED 2026-12-31: a port of the step (`0x43CD20`,
`0x43CC20`, `0x43D6D0`, `0x48A490`) gave the owner's place, heading and speed of the next tick to the last bit in every one of
6.5 million recorded steps of three games, and, fed only with what was sent, the real copy's place and heading on the other
machine to the last bit in every one of 4.0 million looks, two armies fighting included.

An aircraft's step `0x490690` is as exact, given its goal, with three exceptions [DISASSEMBLED 2026-12-31]: a goal set and dropped in one step
is never sent; the round robin sets place, angles and speed but not the velocity `+0x08..+0x10`; and the point of a moving goal
(table `0x4FD3F8`, point `+0x0A`, velocity `+0x16`) is moved on by the owner's step (`0x44EA60`) before it is written
(`0x44E930`), and by the copy's again, in x and z: its height `+0x0E` stays, though the velocity has one. `UnitSyncTurns` writes it as it
was before the step.

**A lost datagram is not sent again**: the queue numbers its frames, but the request for the missing ones, `0x4568B0`, is a bare
`ret 0Ch` [DISASSEMBLED 2026-12-31]. A lost `0x2C` costs every copy one step, and the units it listed their course.
One that comes after a later one is read as if it were new: old courses replace newer ones, and every copy steps once more. `UnitSyncTail`
counts the ticks of a sender who has it. At the receiver's entry `0x48B920`, before anything of the message is read, it drops one
that a later one has overtaken and makes up the steps of those that did not come, 30 at most: after the list is read they would be made with the courses of a
later tick. Two armies of 900 in battle, copies exactly in place [MEASURED 2027-01-01]: 95 to 100% with 3 of 100 datagrams lost, 95 world units off at most, where the release has 16 to 31%, and 1665; 97 to 100% with 3 of 100
400 ms late, 61 world units off at most, where the release has 13 to 45%, and 1545. Where an aircraft flies to is in the
engine's list alone, once, when it changes, and so lost with a datagram until it changes again: `UnitSyncTurns` lists it a second time in a later message.

**Behind the engine's end of a `0x2C`** nothing is read: its length is its own size field everywhere (the splitter, recorders), and `0x48B920`
returns after the round-robin entry (`0x48BAC8`). There `UnitSyncTail` adds, in the layout of `UnitTail.h`, the bits and paths that changed in this
tick and in the one before, and the exact place of units told late and of two in turn, one of them an aircraft. It is taken in at the entry, before the list and the step,
and the places at `0x48BAC8`, after it. A message with an empty list gets none if it has no round-robin entry either: the recorder counts
units by it (`idplay.pas`, `$2c`). Nor may its size's low byte be `0x0B`, which the recorder takes for a unit that is gone.
**The queue** `0x513000` sends when 1066 bytes wait (`0x462716`; the count is `[channel+0x20]`, added to at `0x462826`, cleared by the send at `0x462604`) or
every 6 ticks (`0x4624A0`). It doesn't ask how long the message is that joins them, so a datagram could be twice as long. `UnitSyncTurns` has it send what
waits first if the two together are over 972 bytes. Before and after a message of 512 bytes or more `UnitSyncTail` has it send at once (`0x4618A0`), and the rest goes at the end of the tick, unless someone has an older version (below).

MEASURED 2026-12-31 on Painted Desert, two peers on one machine: one army of 57% kbots, 27% tanks and 17% fighters on patrol, and two armies of
600 in battle; each copy at every tick against its owner's unit at the same tick, the mean over all units and ticks in world units.
The first seconds are in it, when all units get their order in one tick and the lists are full at any size:

| units on the move | the list in turn alone: ground, air | kinds in order: ground, air | with the tail: ground, air | the tail, bytes a tick |
|---|---|---|---|---|
| 300 | 0.1, 1.5 | | 0.00, 0.02 | 105 |
| 1000 | 8.4, 11.7 | 2.9, 1.3 | 0.00, 0.26 | 300 |
| 1500 | 15.6, 61 | 17.3, 2.5 | 0.00, 0.21 | 440 |
| the battle, one army | 0.5, 6.4 | | 0.00, 0.62 | 210 |
| the battle, the other | 0.5, 26 | | 0.00, 0.00 | 190 |
| 1000, 1% of the datagrams lost | | 10.5, 32 | 0.68, 1.1 | 300 |
| 1000, 5% lost | | 23, 105 | 1.4, 3.8 | 300 |

After the first 12 seconds every ground copy was its owner's unit to the last bit in all games without loss. The losses are the engine's own:
`main+0x37F35` is the percentage of datagrams that `0x44FCBF` drops. A recording of the game of 1000, played in the replayer, showed the units
within a world unit of where they had been, as near as the check could read; the release before this plays it too, 14 off on the ground and 5.5 in
the air. A player on that release sees an army sent with the tail 23 off, and 387 from one of his own release.

**When a message is taken in, and why remote units stood and jumped** [DISASSEMBLED 2026-12-31]. A copy steps when its owner's `0x2C` is
taken in, so it moves as evenly as the messages do.
- **Sending.** The step's last call but the tail, `0x495646`, is `0x4618A0(0)`: `0x4624A0` sends only once its deadline `[ch+0x24]`, 6 ticks on, has
  passed, unless the argument (pushed at `0x49563F`) is not 0. So stock sends a small army's ticks six to a datagram, and more often when 1066 bytes wait.
- **Receiving.** Each sender has one of ten contexts (`0x51E320`, `0x34` bytes, found by `0x462D90`) with a ring of 512 entries at `+0x28` {count, read,
  write, then {due tick, pointer, length}}, whose pointers go into the context's **one** copy of a datagram. The splitter `0x463790` gives n messages that
  come e ticks after the sender's last datagram due ticks from now on, n/e a tick (`0x46396F..0x4639A6`, e from 1 to 30); its last argument, set at `0x463480` unless a datagram was
  put aside, turns that off (`0x463ABB`: all due now). `0x462F30` hands out an entry once it is due (`0x462F79..0x462F88`; also when more than 30 ticks off, or at GameTime 0). When
  the next datagram comes before the ring is empty, all that is left becomes due at once (`0x4637C0..0x46385D`), as its bytes are about to be overwritten.
- DirectPlay's own messages (player 0) are copied out byte for byte (`0x4633E3..0x463401`), with their pointers, which lead into the block `[0x51E300+0x18]`
  that the next datagram is received into (`0x4630C7`). So one must be dealt with before `0x462F30` is called again. [DISASSEMBLED 2027-01-01]
- So datagrams that come evenly are played evenly, up to 5 ticks late; any that comes early makes a jump, and what follows it a pause.

**What TADR does about it.** `UnitSyncTail` calls `0x4618A0(1)` in place of the last send `0x495646`, or `(0)` as stock while someone has an older version: every tick goes at its end, in one datagram, or in two or more when its messages are long. `UnitSyncPace`
turns the splitter's spreading off during a game or a replay, takes all that has come out of `0x462F30`, and hands each sender's messages out in
order, a `0x2C` in the tick of ours that is its own tick plus a wait. The wait follows the connection: all but 2 of the last 128 come in time, at most 8 ticks beyond the soonest of the last 8 ticks in which any came, as his game may have stood still and be behind from then on
(`UnitSyncPlayout.h`); in a replay all of them, 30 at most. Far behind, it plays two a tick or a quarter of what waits. While the clock stands (a pause), everything goes through after 200 ms, as the
message that ends the pause must; and at once while
`LagSwitchGuard` has the game stand still, where a tick every 500 ms restarts those 200. NetTransportGuard, which owns the call at `0x453520`, asks it in place of the engine.

MEASURED 2026-12-31, one army on patrol, 40 s from the 12th second on: the share of the other peer's ticks in which the copies made no step / two or more, and how
long after the owner's machine they were at a tick. Two peers on one machine; the connections are made by holding every datagram back, in order, 40 ms and an exponential extra of 5 ms on
average ("good"), or 15 ms and 1% lost ("poor"):

| units, connection | the release | with both |
|---|---|---|
| 100, good | 2.2% / 1.4%, 233 ms | 0.3% / 0.3%, 67 ms |
| 100, poor | 10.4% / 3.8%, 252 ms | 1.9% / 1.9%, 127 ms |
| 300, good | 9.1% / 6.8%, 220 ms | 0.8% / 0.8%, 73 ms |
| 300, poor | 15.4% / 7.5%, 231 ms | 1.8% / 1.7%, 116 ms |
| 1000, good | 1.8% / 1.8%, 147 ms | 0.7% / 0.8%, 76 ms |
| 1000, poor | 10.0% / 8.2%, 156 ms | 1.5% / 1.3%, 128 ms |

Without the wait, one datagram a tick: 300 units 1.4% / 1.4% on the good connection, 19.7% / 16.0% on the poor one. With the datagrams of 512 bytes sent
at once and the others every 6 ticks, as `UnitSyncTail` first did: 23.3% / 11.9% with no delay at all, against the release's 10.5% / 8.2%.

**Ten players** [MEASURED 2027-01-01]: 1499 units each on the move, the poor connection for all, ten games on one machine, all of them at 30 ticks a second. None / two or more steps
in a tick: 19.1% / 15.1% in the release, 6.0 to 6.5% / 5.9 to 6.3% with both (up to a quarter of the ticks for the owners whose own game ran unevenly here). With the game paused, 11 to 15% of the 134,982 copies
were exactly where their owner had them, and now 95 to 98% in two games; on average 317 to 322 world units off, and now 1.7 to 2.0. Each game sends 149 kB a second in all, and now 263.

**Half of ten players on each version** [MEASURED 2027-01-01]: two games as above, the halves swapped in the second, each version the host once; no message refused, no crash. None / two or more
steps in a tick, and how far off:

| who looks, whose units | with these | the release |
|---|---|---|
| with these | 2.8% / 2.7%, 3.3 off | 3.2% / 2.5%, 316 off |
| the release | 29.4% / 24.5%, 25 off | 24.9% / 18.9%, 319 off |

So the places depend on who sends, the evenness on who looks. Since then `UnitSyncTail` keeps the stock six ticks to a datagram while someone in the game sends no tail. (A watcher never does, so one with an older version is not noticed.) The release's
view of one army on the poor connection, none / two or more steps in a tick [MEASURED 2027-01-01, two players]: 100 units 7.3% / 3.6% if the release sends, 16.7% / 14.3% from this with a datagram a
tick, 10.9% / 6.9% now; 300 units 11.6% / 7.0%, 18.8% / 15.2%, 16.8% / 12.3%; 1000 units 10.2% / 7.7%, 19.0% / 16.2%, 20.0% / 17.1%, as each message then fills a datagram. This sees the release's
units stand in 1.6 to 3.9%, and its own in 1.8 to 2.3%. Players of the release see each other less evenly than in a game of their own (19.0 and 19.1% / 15% in two): the cause was not looked for.

**Replays** [MEASURED 2027-01-01]. To the engine a replay is a network game: each player is a sender with a context of his own, also the tenth, whose datagrams `TenPlayerReplay` gives the
viewer's own id where `0x4C9840` returns. TA Forever's `replayer.exe` sends every 33 ms, each time as much as makes the slowest player's tick grow by the play speed, in the order in which
the datagrams once reached the recorder, so what came unevenly is played unevenly. Hence `UnitSyncPace` works there too. None / two or more steps in a tick, the mean of the recorded players,
and how far they were from where they had been in their owners' games:

| recording | seen with the release | with both |
|---|---|---|
| 2 players, 1500 units each, by the release | 6.5% / 4.1%, 402 off | 0.0% / 1.1%, 407 off |
| the same, by this version | 12.7% / 12.0%, 49 off | 0.4% / 1.5%, 0.1 off |
| 10 players, 1499 units each, by the release | 47.7% / 20.1%, 290 off | 1.1% / 1.8%, 290 off |
| the same, by this version | 47.0% / 24.6%, 44 off | 2.7% / 3.8%, 1.7 off |

The replayer's clock is 1% faster than the game's, so a step of two in 1% of the ticks stays. A pause, ten times the speed up to 30 minutes into a game of ten players, and the recording's last tick all came out
as they should. With `UnitSyncPace` the last datagram received is no longer the one whose messages are taken in: whatever asks "whose datagram was this" then must ask by the sender's player.

**The traffic**, all of a peer's datagrams with their UDP and IP headers, to one other peer, kB a second: with an idle side 0.4 before and 1.65 now, 100 units on the
move 2.5 and 5.5, 300 7.0 and 13.0, 1000 15.6 and 31.8; 1500 16.7 and 29 (32 with messages of up to 1064 bytes, as the 31.8 were). It is sent to each other peer. The
largest datagram is 987 bytes, in a battle of two armies of 900; it was 1624, and 69 of 100 were over 992 [MEASURED 2027-01-01].

**TA Forever's relay and the size of a datagram.** Under TA Forever the games do not reach each other: each talks to a `gpgnet4ta` on its own machine, and these to each other through
the ICE adapter (source: github `ta-forever/gpgnet4ta`, `TafnetGameNode.cpp`, `TafnetNode.cpp`, read 2026-12-31). Its client starts it with `--maxpacketsize 992`. A datagram of up to that
many bytes passes as it came, and once; a longer one, and any with a chat, an alliance or a few other messages in it, or in a game's first 300 ticks, goes in pieces that are confirmed and handed on
strictly in order, a lost piece sent again after 1.1 pings and 50 ms, looked at every 100 ms. So with one lost, the whole army waits. Where its own test datagram of 992 bytes is not answered when two
players meet, as 1% of loss makes happen now and then, the limit stays at 703 for that game. A datagram is the queue's bytes, DirectPlay's 8, the frame's 7
and, in some, 5 that the recorder adds behind the queue: where its player looks (`0xFC`, `idplay.pas:3009`) [MEASURED 2027-01-01].
MEASURED 2026-12-31 with the client's own `gpgnet4ta` and `faf-ice-adapter`, two games in two network namespaces, the connections as above, each side the same army: none / two or more steps in a tick,
the time behind the owner, and kB a second to the other, the relay's own included:

| units, connection | the release | messages to 1064 bytes | messages to 960 bytes |
|---|---|---|---|
| 300, good | 8.3% / 6.5%, 243 ms, 6.6 | 0.5% / 0.7%, 69 ms, 12 | 0.6% / 0.6%, 70 ms, 12 |
| 300, poor | 13.7% / 7.1%, 259 ms, 7.1 | 1.1% / 1.3%, 131 ms, 12 | 1.6% / 1.7%, 134 ms, 12 |
| 1500, good | 3.1% / 3.1%, 133 ms, 19 | 0.5% / 0.5%, 94 ms, 38 | 0.8% / 0.8%, 71 ms, 30 |
| 1500, poor | 19.2% / 14.5%, 154 ms, 20 | 1.7% / 1.5%, 241 ms, 39 | 1.7% / 1.7%, 129 ms, 30 |

What is not confirmed can be lost. Of 2200 ground copies at most one was then over 64 world units off, and of 800 aircraft up to 10, each until its turn comes, one a tick.

**Where each stub continues and drops** (DISASSEMBLED 2026-09-25). The span is the stock bytes
compared before any write; the branch sits at its first clean 5-byte boundary.

- **`0x09`**, `CreateFromNetwork`: span `0x4861F7..0x48621F`. Stock stores player·0x14B over its own
  player argument at `0x4861FE` (`mov [esp+0x20],edx`), which the stub repeats, and it continues at
  `0x486220` with `esi` = the unit. `0x486220` reads the create's player's `[rec+0x67]` (`mov
  eax,[ebx+edx+0x1BCA]`, its block's first slot), and `0x486229` (`jne 0x486237`) falls, when that is
  0, into `0x48622B`: `xor eax,eax` and the epilogue, `ret 8` — the engine's own refusal of a create
  for a player with no block, and the stub's drop.
- **`0x0C`**, the destructor `0x4866D0`: span `0x4866E0..0x486705`, from the index read `mov
  ax,[ebx+1]`; stock's `push edi` at `0x4866E4` lies inside it and stays, since the branch is at
  `0x4866E5`. It continues at `0x486706` (the live test on `[esi+0x110]`) with `esi` = the unit and
  drops to `0x486E59`, the destructor's own epilogue (`pop edi` … `ret 8`), which a victim that is not
  live takes (`0x486710`), so the kept `push edi` balances. The killer: span `0x486753..0x486777`,
  always continuing at `0x486778`, `mov [esi+0xF0],eax`, the killer pointer into the victim's `+0xF0`.
- **`0x0B`**, `0x489CE0`: span `0x489CED..0x489D36`, both reads. It continues at `0x489D37` (`test
  esi,esi`: a victim of 0 exits there, a dead one at `0x489D4A`) and drops to `0x489F93`, the
  receiver's epilogue (`pop edi; pop esi; pop ebx; ret 4`), where both of those go. The `0x0B` and
  `0x0C` stubs count a record as the wire's by the dispatcher's return address (`0x455417`,
  `0x455428`): `0x489CE0` is also called by the damage function and `0x0B` sender `0x489BB0`
  (`0x489C89`), and `0x4866D0` by `Send_UnitDeath` (`0x486679`); an E8/E9 scan finds no other callers.
- **`0x2C`**, `0x48B920`: the copy (span `0x48B92B..0x48B932`, continuing at `0x48B933`) and the entry
  (span `0x48B960..0x48B96D`, `mov eax,[edi+0x67]; mov [edi+0x18],ebp; cmp eax,esi; je 0x48BAC8`,
  continuing at `0x48B96E`, the first delta's `push 0x10`) drop to `0x48BAC8`, the receiver's epilogue
  (`pop edi` … `add esp,0x24; ret 8`) — stock's own exit for a player with no block (`0x48B968`), for
  a clear round-robin flag (`0x48BA97`), and after the round robin. The delta (span
  `0x48B985..0x48B99C`) continues at `0x48B99D` (`mov ecx,[eax+0x14393]`, typeBits, for the type read
  at `0x48B9A8`). The type (span `0x48B9AD..0x48B9B5`) continues at `0x48B9B6` for a create — `mov
  dx,[esi+0xA8]`, the start of the `0x09`-shaped record built on the stack for `0x4861D0`, called at
  `0x48BA00` with the slot's `[esi+0xFF]` as the player — or at `0x48BA05` for the slot's own type;
  the after-create check (span `0x48BA05..0x48BA0C`) at `0x48BA0D`, `push eax`, the reader handed to
  the move class's `[vt+0x24]` at `0x48BA10`. The flag's stub replaces `0x48BA5E..0x48BA65` (`mov
  ecx,[esp+0x18]; mov eax,[esp+0x10]`, replayed in the stub) and continues at `0x48BA66` (`mov
  esi,[esp+0x14]`, the reader's dword index, before the bit read at `0x48BA71`), or ends at
  `0x48BAC8`. After the remainder, patched in place at `0x48BA9F..0x48BAAC`, `0x48BAAD` (`mov
  ecx,[edi+0x67]`) scales it from the player's first slot — with the dirty loop and the block sweep
  `0x48BA28`, one of the reads of the block the entry check covers.
- **The round robin** `0x48B3F0`: the type's span is `0x48B40E..0x48B414` (`xor ebp,ebp; cmp ax,bp;
  jne 0x48B43F`). A stop goes to `0x48B435`, the entry's epilogue (`ret 8`); type 0 to `0x48B415`,
  stock's own type-0 path (the slot `[esp+0x38]`: an empty one skips to `0x48B6FC`, an occupied one
  has bit 14 of its `+0x110` set, `0x48B426..0x48B42F`, and returns through `0x48B435`); any other type
  to `0x48B43F` (`mov edi,[esp+0x38]`: the slot's own type goes on at `0x48B49C`, another is created
  at `0x48B44C..0x48B497`). After the create the span is `0x48B49C..0x48B4A1` (`mov eax,[edi+0x9E]`),
  continuing at `0x48B4A2`, `push 0x10`, before `0x48B4A6` writes through `eax`.

**The unit references inside a `0x2C`** (DISASSEMBLED 2026-09-25, every decoder the dirty list and
the round robin reach). Two of the values the stream carries are unit indices that address the array,
each an optional reference whose 0 the engine itself takes as no unit; both are bounded:

- **A move payload's target.** `0x44E080` (thiscall `ret 8`: `this`, a `+0x12` pointer, the
  reader) is the payload parse of the `0x4FD9E0` move class, reached only from `0x490A10` (its
  `[vt+0x24]`, called for a dirty entry at `0x48BA10`) at `0x490A4F` when the 2-bit selector read at
  `0x490A30` is 1. Under flag bit 0 of the 8-bit `[this+8]` it reads `[16]` into `[this+0x10]` and
  then `[16]` the target index (`0x44E0D0`); stock's zero test `0x44E0D5` (`cmp ax,bp`, `ebp` zeroed at
  `0x44E089`) sends index 0 to `0x44E0DA` (`xor eax,eax`), and any other is
  scaled to `first + idx·0x118` with no bound (`0x44E0DE..0x44E0F9`), and either is handed at
  `0x44E0FC..0x44E0FF` to `0x489690`, the reference set (thiscall on the reference at `[this+0x16]`,
  `ret 4`): it unlinks the reference from its old unit's `+0xA2` chain (`0x489690..0x4896BC`), then
  links it into the new unit's — reading `+0xA6` and writing `+0xA2` — or, for NULL (`0x4896C3`) or a
  slot whose `+0xA6` is 0 (`0x4896C7`), clears it: `0x4896E6` zeroes the reference's `+4` and `+8`
  (`0x4896BF..0x4896ED`). The owner's writer `0x44DDC0` sends the target's
  own `+0xA8`, or 0 for none (`0x44DDEC..0x44DDF9`). `[this+0x10]` is not a unit index: the class
  passes it as the piece to `0x43E060(out, unit, piece)` (`0x44E400`), and `0x43DEF0` bounds a piece
  itself; the `0x44E190` constructor sets it `0xFFFF`. **Bounded at `0x44E0DE`** (span `0x44E0D5..0x44E103`,
  from the zero test to the call of `0x489690`, continuing at `0x44E0FC`): an index past the array
  takes `0x44E0DA`'s own NULL, counted (`target`).
- **The round robin's carrier.** The round-robin entry `0x48B3F0` (`ret 8`, called once, at
  `0x48BAC3`) is the full-state reader, `0x48B409..0x48B6F9`. After the type and the create it reads
  `[16]` into `+0x108`, `[8]` ÷ 255 (the float at `0x4FD750`) into `+0x104` when it differs (MEASURED:
  the refresh a non-owner's copy took 26–37 s after a create at 1500, which the kill count reads —
  *The kill count reads this peer's copy of the victim*, below), `[8]` a state mask handed to
  `UNITS_SetStateMask 0x48B090` (`0x48B50E`, `0x48B519`), `[2]` into `ebx` and one flag bit read in
  place (`0x48B527..0x48B557`). With the flag set it takes the child id, its own `+0xA8` (`0x48B55B`),
  reads a **15-bit carrier index** (`0x48B56B`) and
  an 8-bit attach point (`0x415E60`, `0x48B579`) and applies the attach record `{+1 the unit's own
  +0xA8, +3 the carrier, +5 the point, +6 ebx}` through `0x48AB70` (`0x48B58B`), which scales the
  carrier with no bound; with it clear, a unit whose `+0x86` is set is detached (`0x48B59A..0x48B5C5`,
  parent 0 written at `0x48B5B5`, point `0xFF`). The owner's writer sets the flag exactly when its unit
  has a carrier and sends the carrier's own `+0xA8` in 15 bits — `0x48B300..0x48B321`: the carrier
  `[unit+0x86]`, 0 for none, else its `+0xA8`, written by `0x415C10` at `0x48B321` — and the unit's own
  `+0xF9` in 8 (`0x48B2A4..0x48B332`). The flag-set
  path returns after the attach (`0x48B590`); the flag-clear path goes on to `[32] × 3`, the
  position, into `+0x6A` (read `0x48B5CA..0x48B5E6`; stored `0x48B676..0x48B682` when its grid
  cell `+0x76`/`+0x78`, recomputed from the new position, and `+0x110`'s low two bits are
  unchanged (`0x48B64B..0x48B66C`), else `0x48B684..0x48B6A7` between the grid's remove
  `0x47D0E0` and re-stamp `0x47CC30`, then `0x4827B0` — so the round robin corrects a copy's
  position within N of the owner's ticks), `[16] × 3`, the body turn, into `+0x64`
  (`0x48B5EB..0x48B60F`, stored `0x48B6C4..0x48B6E4`) and `[32]` into the mover's `+0x20`
  (`0x48B6F2`) — all into the entry's own slot. **Bounded at `0x48B574`** (the record's
  `mov [esp+0x17],ax`; span `0x48B55B..0x48B58F`, from the child id to the call of `0x48AB70`,
  continuing at `0x48B579`): a carrier past the array becomes 0, `0x48AB70`'s own no parent
  (`0x48ABA9`), counted (`carrier`).
- **The kill count reads this peer's copy of the victim** [DISASSEMBLED + MEASURED 2026-09-26].
  The destructor runs on every peer and counts a kill only when that peer's copy of the victim
  reads `+0x104` = 0.0 (the gates, and the three-peer measurement:
  [its entry](memory.md#0x4866d0--the-unit-destructor-inferred-name-units_destroy), *Who counts a
  kill*). A non-owner's copy made by a create keeps its `+0x104` until the owner's round robin
  writes it (above), so a victim that dies before that is counted only on its owner's peer.
- **The other decoders carry no unit index.** `0x44E9C0` (the `0x490A10` selector's 2): `[1]` flags,
  `[32] × 6` and, under flag bit 0, `[16]` into `+0x24`, which the class's `0x44EA60` (vtable
  `0x4FD3F8` `+0x20`) takes as a signed angle to step toward, by the def's `+0x1BA` over 8 — a
  heading [INFERRED from `0x44EABA..0x44EB0F`], not an index. `0x44F5C0` (`0x4FD488`): one bit, a 2-bit count
  into `+0x18`, and that many `[16]`,`[16]` pairs into `+0x0C..+0x16` — three pairs of room, and the
  count cannot exceed 3. `0x490A10` itself: the 2-bit selector and a 2-bit value handed to
  `0x43D210` (`0x490A7C..0x490A8C`). `0x44EFD0` reads nothing.

**The `0x0A` receiver** is bounded at its case, not inside `0x48AB70`, whose other callers are
local ([its call sites](units.md#0x48ab70--attach-and-detach-one-unit-to-another--mapped-by-us)): B3's stub
replaces the case's `mov eax,[esp+0x10]; push eax` at `0x4553FE` (entry 8 of the jump table, read
at `0x455FA4`) and requires the child in `[1, max]` and the parent 0 or in `[1, max]`; a record
that fails goes to `0x455F50`, the pump's back edge, which every case and every code the table
does not handle (`0x45486D`'s `ja`, and entries 1, 2, 35 and 41) jumps to, and which reloads its
own state (`0x455F50` reads `[esp+0xF0]`) before re-entering the receive at `0x453D94` (counted as a
`0a` drop). A child of 0, which `0x48AB70` ignores, drops there too: no sender writes one. The
diverged `0x0D` is dropped in `wpn_rx_fired` (`0x49D280`, [the
weapon-ID receiver](weapons.md#a-weapons-id-and-the-messages-that-carry-it--0x42e440-0x49d270-0x45544d-0x42454b-disassembled--measured-2026-09-24)) by resolving the shooter's own slot weapon and comparing it to
`&Weapons[id]`: stock divides by the local slot weapon's `+0x68` (`0x49CE62..0x49CE6A`) and faults only
when that is 0, otherwise building a projectile from the packet weapon's branch and the local
weapon's velocity. Between consistent peers the two never differ (DISASSEMBLED): the sender's aim
routine `0x49D580` fires the weapon of the shooter's own slot, `[slot+0xC]` read at `0x49D742` (its
flags `+0x111`, `0x49D74B`, choose `0x49CDE0` at `0x49D76E` or `0x49C9C0` at `0x49D77E`), and when
`[main+0x2A44]` bit 0 is set (`0x49D7A0` [INFERRED: a network game]; the pump tests the same bit at
`0x453D4B`) builds the `0x0D` from that same slot — the weapon's ID byte `+0x10A` into `+0x19`
(`0x49D7D6..0x49D7F5`), the slot's number (bits 2–3 of its `+0x1B`) into `+0x23` (`0x49D7ED`) — and
broadcasts it through `0x451DF0` (`0x49D859`).

### Unit identity on the wire: a hit names its victim by slot, and first-free reuses a slot at once — `0x0B`, `0x485F50` [DISASSEMBLED + MEASURED 2026-09-25]

Landing B4 of [[Impure GitHub] the port's section B](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/tadr-port/sim-fixes.md) ("B4 DESIGN"). Nothing on the wire
says which unit a slot held when a message was made, and the owner hands a freed slot to its next
create in the same tick, so a hit in flight lands on whatever the slot holds when it arrives.

**The hit, `0x0B`, 9 bytes.** Built by `0x489BB0` (twelve callers): `[0]` `0x0B`, `[1]` `u16` the
victim's index, `[3]` `u16` the attacker's (0 for none), `[5]` `u16` the damage (after armour, except
for kind `0x0A`), `[7]` a byte argument, `[8]` the kind (`0x0A` heal, `0x0B` never sent, `2`
paralysis: its path pushes `0x508D80`, "paralyze", at `0x489E49`). It applies the hit locally first (`0x489C89`),
then sends it only when the victim's player (`+0x96`) exists with type 3 at `+0x73`, a remote
player (`0x489C99`), and the kind is not `0x0B`: from the attacker's player's DPID (`+0x96` → `+4`,
`0x489CB9`), or the local player's (`0x44FDB0`, `0x489CCD`) when there is no attacker; both sends
take the length 9 from one `push 0x9` at `0x489CA8`, before the attacker test. **The
receiver `0x489CE0(rec)`** refuses a victim that is not alive (`+0x110` bit `0x10000000`) or already
pending death (bit `0x4000`) (`0x489D45`, `0x489D50`); a heal adds to hit points up to the type's
maximum (`0x489D59..0x489D80`); any other kind calls `0x467950(victim)` and, but for kind `0x0B`,
`0x406F80(attacker, victim, damage)`, and records the kind at `+0xF5` and the attacker at `+0xF0`/
`+0xF4`. Kind 2 then leaves by `0x489DF5` without touching hit points, and paralyses only a
victim whose player is local (`0x489E24`); the rest subtract from them (`0x489EB5`), and hit points
at or below 0 set pending death only when the victim's player is local (`+0x73` 1 or 2,
`0x489EC6..0x489EE5`), a remote copy's being clamped to 0 (`0x489EF1`). `0x406F80` tells the
victim's orders (`0x4897B0`, event `0x10`) and does everything else only for a local victim
(`0x406FC3`, `0x407013`). So every peer applies every hit to its own copy and the owner alone decides
the death. The round robin carries hit points (`0x48B235`, written at `0x48B4B2`), so a bystander's
copy is rewritten within N ticks.
It never asks who sent the hit: a quitting player's teardown kills the cargo of the others this way
([units.md](units.md#what-a-death-sends-and-who-removes-a-player)).

**The create, `0x09`, 23 bytes.** Built by `0x456050(unit)` `ret 4`, whose only caller is the create
at `0x486115`: `[0]` `0x09`, `[1]` `u16` type (`+0xA6`), `[3]` `u16` index (`+0xA8`), `[5]` twelve
bytes from `+0x6A` (the position), `[17]` `u32` from `+0x64`, `[21]` `u16` from `+0x68` [INFERRED:
the orientation]; its send `0x4560AE` takes the length 23 from `push 0x17` at `0x45605C`. Of
`0x451DF0`'s 57 callers, `0x4560AE` is the only one that sends a `0x09` and
`0x489CB9`/`0x489CCD` the only ones that send a `0x0B` (an E8 scan, and the type byte each call site
stores or builds). Every byte of both messages carries a field; neither has room for more.

**The allocator.** `0x485F50` (`ret 0x20`, eleven callers) walks the player's block
(`[player+0x67]`..`[player+0x6B]`, read as `main+0x1BCA`/`+0x1BCE` + `k·0x14B`) and takes the first
slot whose type `+0xA6` is 0 (`0x486036`, `cmp word [esi+0xA6],0; je 0x48605D`). A free slot goes on
at `0x48605D` (`test esi,esi`), the take, which writes the type at `0x486086`; a taken one goes to
`0x486040`, the step: `test dx,dx` ends a requested index there (`jne 0x4861BD`, which returns NULL
like `0x486053`), and otherwise the next slot is tried while it is at most `[player+0x6B]`
(`0x486049..0x486051`). Its arg 8 is a requested index: then only that slot is
tried, and only when it lies inside the owner's block `[+0x67, +0x6B]` (`0x48600B..0x486030`, the compares at `0x486026..0x486030`; NULL
otherwise). Only the argument's low word counts (`test dx,dx` at `0x486006`; `and ecx,0xFFFF` at
`0x48600D`), and the slot is formed as `main+0x14357 + 0x118·index` (`0x486013..0x486023`), the
array's own index, never a position in the block; 0 is "the first free slot", and slot 0 is no
player's (its `+0x96` is NULL, `0x485880`), so every block's slots can be asked for (DIS
2026-11-13). All eleven callers pass 0 but the saved-game restore `0x48718E`, which passes the saved
index (each push DIS 2026-11-11: `0x4028C5`, `0x403D36`, `0x4050D1`, `0x414072`, `0x417923`,
`0x4653B2`, `0x487157`/`0x487161`, `0x48843B`, `0x4886D1`, `0x496FE1`, `0x497798`; the create reads
the argument at `0x486002`). In Impure the replay's `make()` passes a recorded slot, only for a
puppet seat (`tagpu_replay.c`, `owner_holds`), and the scenario applier passes one only for a unit
whose wire line says `slot=` (the packed calibration lane's), admitted by `sched_slot_ok`: inside the
owner's block, holding no unit, not emptied by the apply's clear or in the current tick, and watched
by no delayed order (`tagpu_scenario.c`). Every other create that runs in play is a take with no
request, which Impure's slot hold sees. It returns NULL when no slot is free (`0x486053`), and below the cap for a type 0
(`0x485F7C`), a type without def `+0x241` bit `0x800000` (`0x485FAA`) and a type at its own
limit, def `+0x15A` (`0x485FE4`). **Its callers and NULL**: the four factory and build callers
(`0x4028EA`, `0x403D5B`, `0x405104`, `0x41409B`) link the result to the order (`0x489690` takes
NULL) and test the link: NULL says "Unable to create any more units" (the string `0x501310`, `0x4028FF` → `0x47F780`),
and the first three sleep the order 300 ticks (`0x439E80`) while `0x41409B` returns 8 at once
(`0x4140BD`), which drops the order: result 8 unlinks and frees the node (`0x43B8A8`). The text is `0x501310`, passed
with kind 7 to `0x47F780(unit, kind, text)` (`0x4028FF`, `0x403D70`, `0x405119`, `0x4140B0`), where a text
replaces the kind's own from the table `0x5086E8` (`0x47F7B6..0x47F7BD`) [DISASSEMBLED 2026-12-21]. `0x41794F` ignores it; `0x48718E`, `0x488462` and `0x488700` test it; `0x497002`
and `0x4977BB` are the level load's; **`0x4653D9`**, the Deathmatch respawn below, uses it at
`0x465414` with no test, so stock faults there on every NULL.

**The Deathmatch respawn, `0x4653D9`** [DISASSEMBLED; its trigger's meaning INFERRED]. It is in
the players phase `0x464F80`, which walks the ten players and does a player's periodic work only
on its pass, when GameTime reaches its `+0xF0` (`0x465083`, then `+0xF0 += 0x1E`: every 30
ticks). On the controlled player's pass (`main+0x2A42`, `0x46509D`) outside a campaign
(`0x435100` ≠ 1), with the options word's bit `0x40` clear (`[player+0x27]+0x9B`, `0x465154`) and
`0x490360` nonzero (a test on `main+0x391ED` with a GameTime-keyed timer at `0x51E6C4`), it runs
the countdown **`main+0x39239`**: below 0 it reloads to 4 and stops (`0x46518B`), else it
decrements, and on reaching −1 it fires (`0x4651A4`). A fire with `ActiveCommanderDeath`
(`main+0x37EF6`) at 2 creates a unit of a type named in the side's record (`0x488B10`)
[INFERRED: the side's commander] for the controlled player at a free place: up to 9999 random
points (`0x465236`), each tested over a 3 × 3 block of cells (`0x47DB70`). The new unit's resource
object is credited a word of its def times `0x4FD550`, at its `+0xBC` (`0x46547B`) and `+0xD4`
(`0x4654E7`), scaled as stock scales a give to a local AI when the owner `[unit+0xEC]` is type 2
(`0x465437`, `0x4654A3`) at difficulty 0 or 1 (−0.5 `0x4FD548` at `0x465463`/`0x4654CF`, −0.7
`0x4FD540` at `0x465451`/`0x4654BD`); Impure's `ai_untaxed` patches the transfers alone, so this
scale stays [DISASSEMBLED 2026-11-15]. At any other value it
goes to `0x465643`. That acts only in a network game (`0x435100` = 3, `0x465643..0x465651`), for
a record whose `+0x22` is 0, and when the seat `0x456850` names has PlayerInfo `+0x9B` bit `0x80`
or `0x457BC0` answers above 0 (`0x465657..0x465694`); it sets the player's PlayerInfo `+0x9B` bit
`0x40` (`0x46569D`, the bit `0x465154` tests, so the path stops; the radar pass shows a viewer with
it every unit, `0x4674E4`). For the controlled player it then clears LosType bits 0 and 1
(`0x4656B5`, `0x4656C5`), calls `0x4816A0(1)` (`0x4656CE`) and `0x450F90`, and shows "You're out!
Continue Watching?" (`0x507318`, pushed at `0x465763`) when `0x457BC0` answers 0, else the
hosting-AI watch notice (`0x507338`, `0x4657FE`) when `0x457CB0` answers above 0. A record that
fails any of the three tests goes to the game-over bits of `main+0x3923B` (`0x46582E`). Mode 2 is
"Deathmatch" (the in-game options label, `0x45F279`), reachable from the
multiplayer battle room, whose button cycles 0 → 1 → 2 → 0 (`0x448504..0x448546`, the options
word's bits 11–12), and not from the skirmish screen, whose toggle is `xor [options+0x108],1`
(`0x47B690`). **The countdown's readers and writers**: set to `0xFFFF` at a level's entry
(`0x498199`); the respawn's path above (`0x46517F..0x4651A4`); two objective copies that set
bits of `main+0x3923B` at their fire, `0x4650F3..0x465118` (a campaign, behind `0x490360`) and
`0x465881..0x4658A6` (behind `0x490230`, campaign or not); a copy after the loop
(`0x4655E8..0x465610`, a network game whose `ActiveCommanderDeath` is not 2, behind `0x457CB0`)
[INFERRED: the end of a network game]; and **`0x46554F`**, on every
player's 30-tick pass, before the economy pass `0x401360(player)` at `0x46555A`, its only call (no
stored pointer). The call is made for a record with a nonzero first dword, `+0x73` 1–3 and `+0x146`
≠ 10 (`0x465508..0x465523`), not for one with no live units that has created some (`+0x144` = 0,
`+0x140` ≠ 0; `0x465525..0x465537`), for `+0x73` 1 or 2 only (`0x465539..0x46553F`), while
`main+0x3923B` bit 2 is clear (`0x465546`) and while the countdown is below 0 (`0x46554F`).
`0x401360` zeroes the storage maxima `+0xA4`/`+0xA8` (`0x40137D`, `0x401383`) and re-sums them
from each live, finished unit's (`+0x104` = 0.0, `0x4016C5..0x4016D6`) def `+0x1E2` (energy) and
`+0x1E6` (metal) (`0x4017A1..0x4017C5`), folds in
the `+0xEC` record (`0x40190E..0x40193D`; it reads `+0x00/+0x04/+0x08/+0x0C/+0x18/+0x1C/+0x20/+0x24`, and a transfer's debit, `obj+0x04`/`+0x1C` from `0x401220`/`0x401260`, reaches only the expense rates `+0x94`/`+0xA0` and the used totals `+0xBC`/`+0xC4`: the subtraction from stored `0x401A4D..0x401AB1` uses the two consumption tiers alone, so a give is debited once, at the call; the reset `0x401BAE..0x401C16` zeroes `+0x00/+0x04/+0x08/+0x18/+0x1C/+0x20`, copies `+0x00/+0x04/+0x18/+0x1C` to `+0x10/+0x14/+0x28/+0x2C` and carries the unmet tiers into `+0x0C`/`+0x24`; DISASSEMBLED 2026-11-15), adds the base storage `+0xDC`/`+0xE0` only while
`+0x149` bit 0 is set (`0x401941`, `0x401988..0x4019AA`), writes production and expense
`+0x90`/`+0x94`/`+0x9C`/`+0xA0` and adds them to the totals `+0xAC`/`+0xBC`/`+0xB4`/`+0xC4`
(`0x4019C6..0x401A3D`), adds production to current (`0x401A1D`, `0x401A25`), subtracts the
consumption up to what there is, keeping the fraction met per resource (`0x401A4D..0x401AB1`), and
clamps `+0x8C`/`+0x98` to storage, the excess into wasted `+0xCC`/`+0xD4`
(`0x401AB3..0x401B27`). **Each production rate includes the `+0xEC` record's produced float**: energy's `+0x00` (loaded at `0x401914`, added to the units' sum at `0x401927`) and metal's `+0x18` (`0x40191F`, `0x401954`), which the pass's reset then zeroes (`0x401BAE..0x401C16`), so a transfer's credit to the recipient (`0x464C44` energy, `0x464D77` metal) reaches its next pass as production, counted in `+0x90`/`+0x9C` [DISASSEMBLED 2026-11-16]. The energy rate is never in memory before its store: at `0x4019B0` it is the x87 stack's top, the units' sum and the record's `+0x00` already added, and it is stored at `0x4019C6`. The pass is stdcall, `ret 4` at `0x401C1C`. **Impure redirects the call at `0x46555A`** to the income lever's wrapper, which credits a lever-armed seat's extra production to its `+0xEC` record's produced floats before the call, so the pass folds it in as it folds a give ([[Impure GitHub] the income lever](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/income-lever.md)); with no lever it is the stock call. The players phase, and so the pass, runs on the game thread in play and once on the loader during a load (`0x497C10`). A type-2 player's income is scaled there by the difficulty
`main+0x37EEE`: eight reads `0x401441..0x40175E`, each behind its own test of the unit's owner record
for type 2 (`0x401435` is the first); rows 1–8 of [sim](sim.md), *Difficulty and the AI handicap*. The type is written at `0x486086` and the `0x09` sent at `0x486115`. **The blocks go to the
records in DPID order in a network game**: `0x485842` sorts the ten record pointers on `+4` when
`0x435100` answers 3 (otherwise on the pointer itself), and `0x4858BD` gives the k-th of the sorted
list the block `1 + k·N` (`+0x67`, and its last slot at `+0x6B`, `0x4858E0`), so record k owns
block k only on the peer first in DPID order. **The type word of a
unit slot has three writers**: this create, `CreateFromNetwork` (`0x4862A2`), and the destructor `0x4866D0`'s
free (`0x486DC7`, type 0). `0x421FE2` writes the same offset in a record the feature code allocates
for itself (`0x421F9B`), and `0x485ED2` is in `0x485E90`, which nothing calls and no dword in the
image points at — dead code. **`0x4854A0`** allocates and zeroes the unit array (`0x485515`,
`0x485557`); its one call is `0x4918D4`, in the level's init. Before it allocates, it sets the slot
count, `u16 main+0x14351`, to `10·[main+0x37EE6] + 1` in 16-bit arithmetic (`0x4854E3..0x4854EF`:
`mov dx,[eax+0x37EE6]; imul dx,dx,0xA; inc edx; mov [eax+0x14351],dx`).

**`CreateFromNetwork 0x4861D0`'s exits.** It refuses at `0x48622B` (the player has no block) and
returns the unit from `0x48634F` (`mov eax,esi; pop edi; pop esi; pop ebp`, then `0x486354` `pop ebx`
… `ret 8`). At `0x48634F` its frame is the one `0x4861ED` reads the record argument from (`mov
edi,[esp+0x24]`), with the caller's return address at `[esp+0x1C]`. Its three callers are the `0x09` case (`0x4553E4`, returning to
`0x4553E9`), the `0x2C` dirty entry (`0x48BA00` → `0x48BA05`) and round robin (`0x48B497` →
`0x48B49C`). The two `0x2C` creates pass the slot's own `+0xFF` as the player (`0x48B9E7`,
`0x48B47E`), not the sender. **The `0x2C` header's GameTime** (`[32]`, read at `0x48B955`) is
stored at the sender's `player+0x18` (`0x48B963`) before the first entry.

**Replica creation observation [DISASSEMBLED 2026-10-05].** The record read at
`0x4861ED` supplies slot at `+3` (`0x4861F7`), type at `+1` (`0x48625F`) and
three position dwords at `+5` (`0x48624F..0x486263`). `0x4862B8` calls unit init
`0x485A40` with finished zero; the constructor then creates COB (`0x4862BE` →
`0x485D40`), weapon queries (`0x4862C4` → `0x49E070`), orders (`0x4862CA` →
`0x437840`), the mover when applicable, sight (`0x486306` → `0x48A870`), the
footprint (`0x48630C` → `0x47CC30`) and the bucket (`0x486312` → `0x482AC0`).
It increments the owning player's word/dword counts at `0x486322`/`0x486338`,
then calls `0x490580` at `0x48634A` before the success exit.
B4's existing exit callout applies valid carried build/HP state through
`kill_apply_state`, stores its incarnation/local clock, then calls
`tagpu_rec_network_created`. That observer copies the constructor arguments,
bounded owner, slot water and the post-B4 `+0x104`/`+0x108` values into native
`RK_EV_NET_CREATE`; it adds no byte site or engine field write. The local create
observer at `0x4861B3` does not see this constructor. Native playback remains
unfinished; the root is stored for its eventual materializer.

**Native constructor inputs and carried state [DISASSEMBLED, SOURCE-CHECKED
2026-10-05].** `0x4861D8` masks the owner to a byte, then scales it by
`0x14B`; it does not bound it to ten records. The nonzero slot from `record+3`
is scaled by `0x118` at `0x486208..0x48621D`, without a slot-count check.
The type from `record+1` indexes `main+0x1439B` with stride `0x249` at
`0x48626F..0x48627F`, without a definition-count check. The player block test
at `0x486220..0x486227` checks only a nonzero first-slot pointer. An occupied
slot's nonzero type at `0x486237` calls `Send_UnitDeath(unit,0)` at `0x486244`
before initialization. A replay caller therefore has to establish the owner,
slot, type and free-slot invariants before entering this root; the engine does
not supply those bounds, and a puppet gate refusing the death does not free it.

The mover branch tests definition `+0x22F == 1` at `0x4862CF`; it allocates
`0x2F` bytes through `0x4B4F10` at `0x4862DA`, constructs through
`0x43DC00(unit)` at `0x4862E9`, stores `unit+0`, and copies definition `+0x210`
to unit `+0x66` at `0x4862FA..0x486301`. In B4's `hit_created`, only the
recognized carried-create return applies `kill_apply_state` before publishing
the exact birth and invoking the recorder. Its carried record uses birth at
`+23`, build fraction at `+27`, HP at `+31` and presence at `+33`. That helper
accepts only presence 1 and fraction 0..1, clears model-object `+0x10`, writes
unit `+0x108`, and, on a changed fraction, writes `+0x104` and sets state bit 13.
It calls no build-completion function. Calling the local constructor with
finished nonzero is therefore a different path from this unfinished native
constructor followed by carried state. No native playback root is enabled here.

**The dispatcher's switch and gate.** The jump table `0x455F84` is indexed by `code − 2`
(`0x454861`): `0x05` at `0x455F90` (→ `0x45522E`), `0x09` at `0x455FA0` (→ `0x4553DA`), `0x0B` at
`0x455FA8` (→ `0x45540D`), `0x0F` at `0x455FB8`. Before it, `0x45473F` gates on the state
`main+0x391F1`: `[0x512BC0 + 4·code]` bit 2 in state 5, bit 4 in state 6, bit 1 otherwise; `0x451FD0`
fills it, `0x05` with 7 (every state), `0x09` and `0x0B` with 4 (state 6 only). The subpacket lengths
are at `0x512AD8 + 4·code` (`0x05` `0x41`, `0x09` `0x17`, `0x0B` 9). A case finds the message at
`[esp+0x10]`, the player at `[esp+0x14]` and the sender's record in `edi`, whose `+0x10` counts its
messages and `+0x1C` holds the time of the last (`0x45484A..0x45485C`). Stock's chat `0x45522E`
passes the text from `msg+1` to `0x463CA0`, which returns at once when it starts with a zero byte
(`0x463CA7`).

**GameTime `main+0x38A47` has five writers** (every store to that offset): the tick's increment
`0x4954C0`, the shell's network clock `0x44A696` (in `0x44A680`, called from the menu's state
machine at `0x42837F`), and three zeroings at a level's entry — `0x491979` (just after `0x4854A0`
in the level init), `0x4971BB` (the loader), `0x498180` (the load state's first call). In play it only
increments. It is not 0 when play starts: the in-play entry runs up to five catch-up ticks in state 5
before its state-6 store (below, *A create refused during the load*).

**The send layer** (read, not patched). `0x451DF0(net, msg, len)` `ret 0xC` checks the sender
(`0x44FFD0`, type 1 or 2) and, with `[0x506DBC]` set, queues through `0x461990` → `0x462710`
(`ecx = 0x513000`): per destination, a packet of at most `0x42A` bytes and a ring of `0x400` sent
packets [INFERRED: a resend queue]. Otherwise `0x4C97B0` calls `IDirectPlay::Send` (vtable `+0x68`)
to DPID 0, every player, guaranteed when `[0x50A780]` is set. **Whether one peer's messages reach
another in the order sent is not established** (the port's open question); B4 does not rely on it.

**What B4 patches** (the design and its argument are in the plan; the code is `fix_stale_hits`):
the three sends above call ours with the send's own signature and put the stock record inside a
tagged `0x05` (`05 00 4A` + the `0x09` + the owner's birth, `05 00 4B` + the `0x0B` + the sender's
stamp of its victim), and the stock lengths the tagged copy takes, `push 0x17` at `0x45605C` and `push
0x9` at `0x489CA8`, are compared rows of the table, not written; the `0x05` slot `0x455F90` becomes
the receiver, which applies the carried
type's own gate and enters stock's handler with the return address stock's case pushes (`0x4553E9`,
`0x455417`), so B3's bounds and its counters, which key on them, run unchanged; the `0x09` and `0x0B`
slots drop a bare message; `0x48634F` stamps a copy (exact after a carried `0x09`, its birth
read from `CreateFromNetwork`'s own record argument; after a recreate, the `0x2C`'s GameTime as a
lower bound, from the record whose block holds the slot), then replays `mov eax,esi; pop edi; pop
esi; pop ebp` and goes on at `0x486354`; `0x486036` decides first-free once, at
the block's first free slot: an unheld one, else the one freed longest ago if in an earlier tick,
never one freed this tick (arg 8 = 0 only) — a slot it takes goes on at `0x48605D`, a taken one to
`0x486040`, and with none to take it leaves `esi` at the block's last slot and goes to `0x486040`,
whose step ends the loop at `0x486053`, NULL, as at the unit cap; `0x486DC1` stamps the free;
`0x4854A0` resets the tables with the array and sizes them from its count, computed as
`0x4854E3..0x4854EF` computes it, in place of `sub esp,0x30; mov eax,[0x511DE8]`, going on at
`0x4854A8`; `0x4653DE` sends a NULL from `0x4653D9` to the block's end `0x4654FB` (a unit goes on at
`0x4653E6`, after the replayed `mov esi,eax; xor eax,eax; mov edi,[esp+0x34]`). `0x4654FB` runs on
the site's own stack — the calls between clean their own arguments: `0x496E90` (`ret 0xC` at
`0x496ED4`; it sets bit 0 of its first argument's `+0x149` and stores the other two, each at least
200, as floats at `+0xE0` and `+0xDC`), `Game_SetLOSState 0x4816A0` and `0x48D630` (each `ret 4`,
pushed `1` at `0x4654ED` and `0x4654F4`) — and reloads `edi`, `bl` and `ebp` itself
(`0x4654FB..0x465503`). The stub writes nothing, so the countdown stays at −1 as stock's fire leaves
it and fires again six passes later while its trigger holds. All are rows of
the fail-closed table, in both builds.
MEASURED 2026-09-25 (the plan's *B4 LANDED* section, three peers, every hit held 30 ticks by the test
lever): hits applied to a unit younger than the delay fell from 1 562 to 0 on the owner and from
1 406 to 1 on a bystander (0 in a second run); a hit costs 65 bytes on the wire instead of 9. After
the fix round the owner still applied none young, both joiners computed real lower bounds with
none unknown, and a bystander applied 52 undecidable hits on a `0x2C`-made commander copy.

### The unit sync's keys, and the join's pace — `0x4B6BA0`, def `+0x13E`, `0x46D6C0..0x46DEC8` [DISASSEMBLED + MEASURED 2026-09-24]

**The key.** The menu-time loader `0x42A8D0` reads each FBI whole (`0x4BB7C0`) and stores
`0x4B6BA0(bytes, size)` at def `+0x13E` (`0x42ABB3`, `0x42ABBC`). `0x4B6BA0` is four 8-bit lanes, not a
CRC: with `i` the offset's low byte and `b` the byte, the key is `xor(i+b) << 24 | sum(i^b) << 16 |
xor(b) << 8 | sum(b)`. A `units\<name>.OVR` file with a `TA Unit Override` header can replace it with
its `Compatability` value (`0x42ABCB..0x42AC43`; the file's shape is [INFERRED] from the strings
`units`, `OVR`, `TA Unit Override`, `Compatability`, `%u`). The def clone `0x42B370` copies it. The
**value** at `+0x142` is filled lazily by `0x42A610`, only while it is 0: the xor of `0x4B6BA0` over
`scripts\<name>.cob`, every `guis\<name>*.gui` (`0x4BCA30` enumerates them) and
`download\<name>.tdf`, and then of `+0x146` [role INFERRED]. It reads files, so its first call for a
type costs a file lookup and a read.

**The engine write-protects the def array.** `0x4D86B0(ptr, size, prot)` calls `VirtualProtect` over
the range's whole pages when `0x4D8140` answers nonzero (`[0x5289A0]`, set once through `0x4D9FE0`
with the `gonzo` switch at `0x50C290`/`0x50C298`); `0x4D8690` and `0x4D86F0` pass `PAGE_READONLY` and
`PAGE_READWRITE` for a range, and `0x4D8710` and `0x4D8780` do the same for a whole heap block
(`0x4D8720`, its size from `0x4D8360`). The loader seals the def array at its success exit
(`0x42B328`), and a writer opens and seals it around its writes (`0x42A610`: `0x42A63A`, `0x42A829`).
MEASURED: protection is on in a plain launch; a write into the array after the load faulted.

**The loader's call.** `0x42A8D0` has one call, `0x42BD29` in `0x42BD10`, which runs it when
`UNITINFOCount` is 0 or the reload flag `[main+0x14397]` is set and then clears the flag;
`0x42BD10`'s one call is the state callback `0x496BB0`. The loader has two exits: `0x42B357` returns 1
after the seal, and `0x42B200` returns 0 without it, when a unit file has no `[UNITINFO]` section
(`0x42AC78`).

**The shell and a level hold the unit types in different orders.** MEASURED 2026-10-02 on retail,
reading `UNITINFOCount` and every UnitName (`+0x20`) through `tacli peek`:
- At the main menu, before the first level and again after one, the count was 279 and the
  names stood in the start-up load's order (`None`, `ARMSEER`, `ARMSILO`, …). Their FNV-1a, as
  `RT_UNITDEFS` takes it, was `0x93B2B33D`.
- In a level, the same 279 names stood sorted, `None` first (`ARMAAP`, `ARMAAS`, `ARMACA`, …),
  hash `0x54F5FE19`, which is what the level's recording carried.
So a type ID, and the defs fingerprint, mean what they mean in a level only once the level has
loaded. The level's unit-data load `0x42D2E0` makes that order and then re-reads every name from
its file; the shell's order comes back because that load ends by setting the reload flag
(`0x42DB2B`), so the next `0x42BD10` runs the loader again (*`0x42D2E0` — the level's unit-data
load*, below, has the steps). That is why Watch compares the defs at the first step
(`tagpu_replay.c`, `data_match`), and why the Replays browser locks a recording only once Watch
has refused it (the S5 note, *The lock*).

**The sync.** The object is `[main+0x2A30]`: `+0x58` nonzero on the host, `+0x64` a disable flag, the
per-peer records of 0x5C bytes at `[+0x14, +0x18)`, a tree of keys at `+4`, its count at `+0xC` (`0x46E9B0` finds,
`0x46EF50` inserts), a circular list of keys at `+0x24` with its size at `+0x28`, and the joiner's
cursor into the def array at `+0x60`. A peer's record holds the keys received from it (a vector,
`[+8, +0xC)`), their values (`[+0x18, +0x1C)`), the count it announced (`+0x24`), and `+0x28` and
`+0x2C`, which the status prints as `packets sent=%d  ackd=%d`. Its message is type `0x1A`, 14 bytes: the subtype at `+1`, a
sequence at `+2`, the key at `+6`, a value or count at `+0xA`.

- **The joiner's tick** (`0x46DD52`, in `0x46DAD0`, called from `0x44AF44`; about 220 times a second
  in the measured lobby) sends subtype 1 with its number of types, then subtype 2 — a key and its value from `0x42A610` (`0x46DE28`) — for
  **four types a tick** (`0x46DDFA..0x46DE95`, `cmp ebp,4` at `0x46DE8F`), and subtype 4 every tick
  once the cursor passes the count (`0x46DEA3`).
- **The host's receive** `0x46D6C0` finds the sender's record (linear over the peers) and switches on
  the subtype (table `0x46D84C`): 1 stores the count (`+0x24`), 4 keeps the largest count (`+0x2C`),
  and 2 (`0x46D748`), when the record has not seen the key (`0x46D755`, linear), appends the key and
  value to the record's two vectors (`0x46E640`) and calls `0x46D970`. That finds the key in the
  tree, or walks the defs for the first with the key (`0x46D9E3`) and fills its value, compares it
  with the value each peer sent for the key (`0x46DA7A`), and calls `0x46D860`, which sends subtype 3 for the key to every
  peer (`0x46D4C0`) and appends the key to the list unless the list holds it (`0x46D906`, linear).
- **The joiner's receive** takes subtype 3 only (`0x46D7C0`): the key into its tree, then
  `0x46D860`, which appends it to the list. The sender is not looked at (`[esp+50h]` is read on the host's
  side only) and neither the tree nor the list has a limit [DISASSEMBLED 2026-12-23]; TADR's
  PlayerInfoGuard stops at 65,536 keys.
- **How it starts.** `0x46D040` (thiscall, one argument: nonzero on the host) makes the object: the tree
  (`0x46F720`; `+8` is 0, so a key is kept once), the empty list, and a tree entry for each loaded type from 1
  on. `0x46F720` and `0x46EF50` hold the C++ library's lock, `0x4E39B0` to take and `0x4E3A70` to give back:
  one critical section, `0x529EA8`, made at its first use [DISASSEMBLED 2026-12-23].
- **The host's tick** (`0x46DAE4..0x46DD4A`) drops the records of players gone, makes records for
  new ones, and when either happened runs `0x46D970` for every key in the tree (`0x46DD1E`).
- **The room waits** until the peers' records are complete (`0x46E000`): the keys received number
  the count announced, which must not be 0, and `+0x28` equals `+0x2C`. It skips a peer
  `0x44FED0` does not find and one whose state byte `+0x73` is 2, or 3 with `+0x94` at 2. The
  `+syncerr` chat command (the text compared at `0x448427`, `0x46DF40` called at `0x44843F`) says
  which is missing: `No units_expected sent from player`, `expected %d units, got %d`, or the
  packet counts.
- The sequenced channel (`+0x2C`, receive `0x46CEF0`) answers subtype `0x65` with a resend from its
  history (`0x46CF12`, linear); `0x46D500` is the unsequenced path into `0x46D6C0`.
- **Other readers of the key.** The restriction screen's saved lists, `*.LST`, hold a key and a value
  a type: `0x44B230` writes them and `0x44B140` reads them back, applying each to the first def
  with the key (a walk from `defs + 0x387`, def 1's `+0x13E`, so a search for `0x13E` misses it).
  `0x44C2B7`, the restriction pictures, reads it too. No save-game or in-game packet does.

**What goes wrong.** A joining peer with two types of one key sends that key twice, the host keeps it
once (`0x46D755`), and its record for the peer never reaches the count the peer announced: the
battle room shows SYNCHING for good. On the host, a shared key answers with the first type that
has it (`0x46D9E3`). MEASURED: 16 105 generated FBIs that differ only in their digits gave 9 991
keys, the host's list of keys stopped at 10 269 of 16 383 (the checksum above, computed over the
install's FBIs and the generated ones, gives the same count), and the join had not ended after 10
minutes. The time a join
takes is the joiner's pace, not the searches: at 16 383 types with unique keys, 20 s, the cursor at a
steady ~880 types a second; at 64 a tick, 12.5 s; and a rejoin in the same processes, whose values
`0x42A610` had already filled, under 2 s, while the host's record for the joiner was new and its
searches ran again. So what a first join at the ceiling still costs is the value's file reads.
Stock content joins in under 2 s.

**The def array's order is the order the files were found in.** The loader's list comes from
`0x4BCA30`: loose files first (the C runtime's find-first, `0x4E7DD0`), then the archives, which
`0x41D4C0` opens as `rev31.GP3`, `*.CCX`, `*.UFO` and `*.HPI`, each pattern in the order the
directory lists them (`0x4BC4B0`). Nothing sorts it before the game load (`0x42D533..0x42D610`, by name through
`0x42DB60`); the menu-time load's end only fills the slot of a type it drops with the last def
(`0x42B2A3..0x42B2BB`, through `0x42B370`). So two peers with the same files can hold the types in a different order: a
different file system, a renamed archive, a loose copy of a file.

**The fixes.** `fix_sync_keys` hooks the loader's call (`0x42BD29`): when it returns 1, the types are
taken by key and then by name (`+0x20`, `strncmp` over its 32 bytes); in each group that shares a
key the first keeps it, and each other type takes an FNV-1a hash of its name, moved on past every
value a type holds or has been given. So every key is a function of the loaded types' names and
natural keys, not of their order. The array is opened with `0x4D8780` for the writes and sealed again
with `0x4D8710`. Types that do not collide keep their keys, so stock content is unchanged: the
install's 821 FBI files, 278 names, share no key between two names. The pace, a raised-limits site:
64 types a tick (`0x46DE91`). MEASURED: the colliding 16 105 re-keyed 6 114 types identically on
both peers, and the join ended in 13 s. And 2000 colliding types split over two archives, every
other type in each, the archive names swapped on the second peer so that every type sat at another
index: a re-key by index gave 357 types a different key on each peer, and those 357 vanished from
both at the start with no message; this one gives all 2000 the same key on both, and all remain.

What the fix leaves:

- **A peer without it** (stock TA, or a build before it) in a game with a mod whose keys collide:
  as a joiner it stalls the room as stock does; as the host it holds no entry for the keys the
  others were given, so `0x46D970` gives those types no verdict, and the types' availability can
  differ between the peers. Every peer runs the same build (the raised limits' contract).
- **A saved `*.LST` list** names a re-keyed type by its given key. That key is the first free value
  from a hash of the name, so it moves when the types around it change: a type that held a value
  in its run comes or goes, or a type with the same natural key and an earlier name arrives and
  takes the natural key, re-keying the old keeper. The list's entry then applies to whichever type
  holds the key. A list saved by stock gives a re-keyed type nothing, and in stock a shared key
  applied to the first type with it.
- **Two types with one name and one key** cannot be told apart by the sync either; which of them
  keeps the key follows the def array's order.

## The network game's end test

| Address | What it is |
|---|---|
| `0x4655C0..0x46563A` | In the players phase `0x464F80`, after its loop over the ten records, so on every call of the phase: when the call at `0x4655C0` answers 3 (a network game), main `+0x37EF6` (ActiveCommanderDeath) is not 2, and `0x457CB0` answers 0, the `jne 0x46563B` at `0x4655E0` (`75 59`) is not taken and the code falls through to the level's end, `0x4655E2..0x46563A`; any other answer jumps past it to the phase's return `0x46563B`. The end is a copy of the countdown main `+0x39239`: below 0 it is set to 4 and the phase returns (`0x4655F4`); else it is decremented, and once it is below 0 again the game-over word main `+0x3923B` takes the stop bit 2, loses the won bit 4 and takes the lost bit 6 (`0x46561A..0x465634`). **No jump from outside enters `0x4655E2..0x46563A`**: the only branches to that range in `.text` are the tail's own `0x4655F2` and the fall-through. The duel lever writes the `jne`'s opcode (*The duel lever*, below). DISASSEMBLED. |
| `0x457CB0..0x457D25` | Counts the humans still in the game, over the ten player records from main `+0x1B63` (stride `0x14B`); no arguments, the count in EAX, EBX, EBP, ESI and EDI kept. A record counts when it is active (`+0x00` not 0), its controller `+0x73` is 1 (the local human), or 3 (a remote seat) with its PlayerInfo (`+0x27`) holding `+0x94` equal to 1, and bit `0x40` of its PlayerInfo's `+0x9B` is clear; its `+0x146` is not 10 (a watcher); and it holds units (`+0x144` not 0) or has created none yet (`+0x144` and `+0x140` both 0). **Controller 2, a computer seat, is never counted**, so a network game ends when its last human has no unit, whatever the computer seats hold. Two callers: the end test `0x4655D9`, and `0x4657E8`, which shows a local human who is out the hosting-AI watch notice only while the count is above 0 (*The other ends of a network level*). DISASSEMBLED. |
| `0x457BC0..0x457C0B` | Counts the local computer seats still in the game: active, controller `+0x73` 2, `+0x146` not 10, holding units or having created none yet; no arguments, the count in EAX. Two callers, both in the out path below: `0x46568D` and `0x4656D8`. DISASSEMBLED. |
| `0x490080..0x4901F9` | The network game's victory test, `0x490230`'s case for mode 3 (its only caller, `0x490270`); 0 at once when ActiveCommanderDeath is 2. It walks every record but the controlled one that is active, of controller 1 to 3, with `+0x146` not 10 and PlayerInfo `+0x9B` bit `0x40` clear. One that has created no unit yet (`+0x140` 0) answers 0. One with no unit alive is passed over. One with units alive answers 0 unless bit 1 of PlayerInfo `+0x9D` is set on it and on the controlled record, the controlled record's bytes `+0x108` and `+0x113` for it are both set [INFERRED: allied, both ways], and its own `+0x108` byte is set for every record still in the game (`0x490185..0x4901D6`). Every record passed: 1. So a win needs every seat that still holds units to be an ally, allied to all the others. DISASSEMBLED. |

MEASURED 2026-11-17 (`tools/impai/codeduel.py`'s exploration games, two peers, each with one human and one ImpAI seat): with both humans as battle-room watchers the level ended at GameTime 35; with both commanders self-destructed, the game went on after the first death -- that peer's ImpAI seat kept playing, from 1 unit to 2, behind the watch notice `MSGBOX.GUI`, GameTime 1 006 to 1 287 -- and the level ended on both peers after the second (GameTime 1 945 on the host, 1 988 on the joiner).

MEASURED 2026-11-18 (`tools/impai/codeduel.py`'s looks and four scripted games, two peers): the game-over word main `+0x3923B` reads 0 in play; `0x44` on both peers when both commanders self-destructed and the level ended (GameTime 341 and 325); `0x34` on the joiner once the host had left, the host's records freed there -- a peer left alone wins. The watch notice `MSGBOX.GUI` takes the Pause key while it is up, and any peer's Pause key lifts a pause another peer set.

### The other ends of a network level

Everything else that sets the stop bit 2 of main `+0x3923B` in a network game, DISASSEMBLED 2026-11-18 (the sweep: every write of `+0x3923B` and `+0x39239` in `.text`, and every caller of `0x457CB0`, `0x457BC0`, `0x490230` and `0x490360`):

- **The controlled record's 30-tick pass** (`0x46509D`, the record main `+0x2A42` names). The loop passes over a record whose `+0x146` is 10 before it (`0x46501D`), so **a battle-room watcher runs neither test below**.
    - *Out.* While the record's PlayerInfo `+0x9B` bit `0x40` is clear and `0x490360` answers nonzero (its answer for a skirmish or a network game is "the controlled record's `+0x144` is 0", `0x4903F0..0x490417`; its gates before that, on its object's `+0x88` and on `0x511DE4`, are not read here), the countdown runs (`0x46517F..0x4651A4`). At its fire, with ActiveCommanderDeath not 2, `0x465643` takes a network game's record whose `+0x22` is 0: when the seat `0x456850` names has PlayerInfo `+0x9B` bit `0x80`, or `0x457BC0` counts a local computer seat, the record's PlayerInfo takes bit `0x40` (`0x46569D`) and the level goes on. The player then sees "You're out! Continue Watching?" when `0x457BC0` answers 0, else the hosting-AI watch notice when `0x457CB0` answers above 0, else nothing (`0x4656D8..0x4657EF`). Failing those tests, `0x46582E` sets the stop bit, and the lost bit `0x40` when the record's `+0x22` is 0 (`0x465848..0x46584D` passes over it otherwise; `0x46565C` reaches the site with `+0x22` nonzero): the level ends on that peer.
    - *Won.* With bit `0x40` set, or `0x490360` answering 0, `0x465864` asks `0x490230`, which in a network game is `0x490080` (above); nonzero runs the countdown's copy `0x465881..0x4658A6` and then sets the stop bit and the won bits 4 and 5 (`0x4658B4..0x4658CC`). So a human who is out still wins with its allies.
- **A peer's departure and the session's loss**: the pump's leave case sets the stop bit when the packet names the local human's DirectPlay ID (`0x45513F..0x455154`); `0x450EA6` and `0x457961` set it after removing the local seats and closing the session (`0x452CC0` a seat, `0x46C190`, `0x4C9F90`) [INFERRED: the session lost]. A departing peer's seats are removed on the others (`0x452CC0`), whose levels go on.
- **The debug console's `+IWin` and `+ILose`**, in any game mode: `0x4169D0` sets bits `0x10` and `0x20` and the stop bit (`0x416A0A`, `0x416A16`, `0x416A22`), `0x416A30` the stop bit alone (`0x416A7C`); rows of the command table at `0x501FF4` and `0x502000`. `0x465126` is the campaign's copy of the end (mode 1) and no network game's.
- **The player's own menus**: the in-game menu `0x46061F` and the "Continue watching?" dialog's CHOICE2 `0x464E55`.

### The duel lever

`tagpu_impai_duel.on`, in a test launch, writes `0x4655E0`'s opcode `75` to `EB` at attach ([[Impure GitHub] the duel lever](https://github.com/Code-Herder/ta-impure-patch/blob/bee842fd55a2ce817d31edcd1935a064b4bd99e2/research/notes/modules/duel-lever.md); `patch_duel_lever`, `tagpu_patches.c`), after matching `0x4655C5..0x4655E1` byte for byte. The `jmp 0x46563B` is then always taken: the count at `0x4655D9` is still called and its answer ignored, and the end's tail `0x4655E2..0x46563A` never runs. Everything in *The other ends of a network level* is as stock, the count's other call `0x4657E8` included.

MEASURED 2026-11-18 (`codeduel.py --no-humans`, two peers on one build, Lava Mania): `tacli peek` read `85 C0 EB 59` at `0x4655DE` on an instance with the lever and `85 C0 75 59` on one without; with both humans battle-room watchers, the game that ended at GameTime 35 above played to its cap of 6 000 on both peers, each running its own computer seat, the two seats on the map's starts 0 and 1. A peer's copy of another peer's record does not hold that seat's start at `+0x147`: the two peers read 0 and 3, and 2 and 1, for the seats whose commanders stood on starts 0 and 1 [it read the record's index there].

## Where received frames, the games list and colours are kept

[DISASSEMBLED 2026-12-22, for TADR's network checks (`NetTransportGuard.cpp`, `PlayerInfoGuard.cpp`, `UnitMessageGuard.cpp`)]

- **`0x44F720`** allocates, once, the block a received frame is unpacked into: `0x6D60` bytes (`0x44F721`), its
  address kept at `0x5129F8`. It zeroes `0x5129FC`, `0x512A00` and `0x512A04`, and allocates two more blocks of
  `0xAF0` bytes.
- **`0x4D1480`** unpacks a compressed frame and takes only the output and the input, no size of either. It returns
  the bytes written (`0x4D1638`, `0x4D1662`). `0x4FC190` and `0x4FC0C8`, which it calls through, are the imports
  `GetCurrentThreadId` and `WaitForSingleObject`: one thread unpacks at a time. The flags `0x526FF8` (set to 1 at
  `0x4D178E`) and `0x526FFC` (`0x4D1800` clears it, `0x4D1810` sets it) are read by it (`0x4D1531`, `0x4D153B`)
  and by the packer (`0x4D1089`, `0x4D109C`) [INFERRED: a starting dictionary is loaded, and is used].
  **`0x4D1670`** opens a file with `0x4E8EA0` and keeps its handle at `0x526FF4`; `0x4D1605` closes it.
  `0x4E8F50` prints a string to the stream `0x510A10`.
- **`0x462ED0`** `(ecx = the message queue)` makes it ready for a new game: takes the spare block `+0x1C` as the
  current `+0x18`, or allocates `0x42A` bytes, and empties the list at `+0x14`. Answers 0 when it cannot allocate.
- **`0x4C9C50`** is the callback DirectPlay gives each game found (registered at `0x4C9F07`), `ret 0x10`; with
  bit 0 of its third argument set it answers 0, which ends the search. From `0x4C9C69` it fills row `[context+0x4E9]`
  of the list at `[context+0x4BD]` and adds one to that count. A row is `0x54` bytes: `+0x04..+0x10` the four user
  dwords, `+0x14` the players in it, `+0x18` the name, `+0x38` the game's ID. It compares neither the name's length
  nor the count with the room there is.
- **The browser** allocates its rows at `0x443CF7`: `0x690` bytes, 20 rows, at `main+0x2AA7`. **`0x441460`** shows
  them (called at `0x4438F9` and `0x443E7B`): it copies 32 bytes of the name (`0x44162A`), shows the first 16 as
  the game's name and the next 15 as its map (`0x4416B5`).
- **`0x4523E0`** gives a player a colour: a requested one of ten or more counts as 0 (`0x4523F1`, a signed compare at
  `0x4523F4`). **`0x452570`** says whether a colour is free, and answers for 0 to 9 only (`0x452581..0x452592`); it
  marks the other players' colours in ten bytes of its stack by PlayerInfo `+0x96`, skipping only `0xFF`, no colour
  (`0x452672..0x452681`).
- **The map's name in PlayerInfo**, `+0x00`: `0x444E05..0x444E21` copies the whole of it, whatever its length. The
  next field always written is the screen's width at `+0x8B` (`0x4462E2`), so 138 characters fit. `0x451860` puts up
  to 11 bytes at `+0x80` from the text at `0x512D28`, and sets bit 0 of `+0x9D`, only when that text is not empty.
- **`0x499BA0`** and `0x49DF10` send a shot without an attacker as a `0x0D`; they set the start, the target and the
  weapon, `+0x19`, and leave what the message has after them as the stack held it, so a receiver can use none of it.
  For a stone those bytes come from `0x4B7123`, called just before (`0x437FE7`): `+0x23` is the top byte of the `ebx`
  it saved, the stone's angle of 16 bits, so always 0; `+0x21` is that angle's high byte, 0 to 255; `+0x20` its low
  byte [DISASSEMBLED 2026-12-24]. Nothing in the exe calls `0x499BA0` directly.
- **The piece a carried unit hangs from**, `[unit+0xF9]`, is a signed byte that `0x43E180` uses every tick as an index
  into the carrier's model (`0x43E19E`), without a compare. -1 is what shipped scripts use to carry a unit unseen.
  Both `0x0A` and the `0x2C` round robin write it.
