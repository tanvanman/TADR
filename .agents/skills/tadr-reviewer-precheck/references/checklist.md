# TADR automated PR reviewer: the rules its reviews show

Reconstructed from 71 reviews of 39 pull requests on `tanvanman/TADR`: PRs 14, 45, 46, 50, 51, 52,
54 through 85, and 87 through 90 (not every number in those ranges has a review). Of those reviews,
25 requested changes and 46 approved. They were submitted between 2026-11-26 and 2026-12-17, and every
body starts with `<!-- tadr-pr -->`.

The second source is `CONTRIBUTING.md` on `upstream/master`, read at its latest version and through
its history (commits from 2025-11-25 to 2026-11-29; none since, as of 2026-12-17). The reviewer cites it. Everything below comes from
the reviews themselves. It does not guess at the reviewer's prompt.

## Legend

- **BLOCKER**: this rule caused a CHANGES_REQUESTED at least once. **nit**: raised, never blocked.
  **checked**: the reviewer checks it in *Verified* every time it applies, and it has not failed yet.
- **[C]**: CONTRIBUTING.md states it. **[U]**: the reviewer's own rule, unwritten in CONTRIBUTING.md.
  The [U] rules are the most useful to pre-check.
- **Dates** (all 2026): `fired MM-DD..MM-DD` is the first and last review where the rule was raised as
  a blocker or a nit. `checked ..MM-DD` is the last review whose *Verified* section checks it.
- **Status**, weighted toward the latest reviews:
  - **CURRENT**: first appears in December reviews. New behaviour.
  - **ACTIVE**: fired in November and still fires or is checked in December.
  - **DORMANT**: fired only in November, never contradicted, not seen since. Lower weight.
  - **RETIRED**: the reviewer stopped, reversed it, or a CONTRIBUTING.md change superseded it. The
    evidence is given for each.
- PR numbers are where the rule fired. `r2` means round 2.

Review dates by PR (first review to last):

| PR | dates | PR | dates | PR | dates |
|---|---|---|---|---|---|
| 14 | 11-26, 11-28, 12-02 | 58 | 11-27 | 71 | 12-06, 12-07, 12-08, 12-14 |
| 45 | 11-26, 11-28 | 59 | 11-27 | 72, 73 | 12-06 |
| 46 | 11-26, 11-28 | 60 | 11-29 | 74 | 12-06 (two reviews) |
| 50 | 11-27 | 62 | 11-30, 12-01 | 76 | 12-06, 12-07, 12-09 |
| 51, 52 | 11-26 | 63 | 12-02 | 77 | 12-06, 12-07, 12-08, 12-14 |
| 54 | 11-27 | 64 | 12-03, 12-05, 12-06 | 78 | 12-07, 12-07 |
| 55 | 11-26, 11-28 | 65 | 12-02, 12-04, 12-06, 12-07 | 79 | 12-07 |
| 56 | 11-27, 12-03 | 66 | 12-03, 12-05 | 80 | 12-10, 12-11, 12-12 |
| 57 | 11-27, 11-29 | 67, 69 | 12-05 | 81, 82 | 12-10, 12-11 |
| | | 70 | 12-06 | 83 | 12-14 |
| | | | | 84 | 12-14, 12-15, 12-16 |
| | | | | 85, 87 | 12-14, 12-15 |
| | | | | 88 | 12-15, 12-16 |
| | | | | 89 | 12-15, 12-17 |
| | | | | 90 | 12-16 |

---

## Timeline: how its behaviour changed

**2026-11-25: CONTRIBUTING.md before any review.**
- The rules first published required the PR to say what was played in multiplayer and replayed.
  Commit `2073a28` made that "welcome, not required" the same day. No review has ever asked for it.
- Also that day, CONTRIBUTING.md added three rules: ini keys are not gates, name fields in `tamem.h`,
  and spare packet bytes. Replay-only changes were exempted from needing a switch.

**11-26 to 11-27: the first wave (PRs 14, 45, 46, 50 to 59).** The reviewer enforced the original
gating text to the letter.
- Every new feature, including a UI addition, needed a switch (46).
- A new switch had to be 0 for every mod the author does not "speak for" or "sponsor" (50, 54, 55,
  56 r1).
- No fallback in `config.h`, no `#ifndef`/`-D`/MSBuild overrides (14, 50, 54, 56).
- Raw offsets were already a blocker (14, 45, 46, 50, 54, 56).

**11-26: CONTRIBUTING.md `a570d4b`.** Interface shortcuts for existing controls need no switch.
The 46 r2 review on 11-28 dropped its gating blocker: "The maintainer has settled that this needs no
`config_*.h` switch".

**11-28: CONTRIBUTING.md `6ce6f88`.** The maintainer chooses the mods, "so the review won't ask you to
change it". AI-only changes need no switch.
- The sponsor blocker never fired again.
- 56 r3 (12-03): "no longer applies. Which mods get a switch is the maintainer's choice".

**11-29: CONTRIBUTING.md `90f6e96` and `a802952`.** One change per PR, and a bundle "isn't reviewed
until it is" split.
- No review has fired this rule.
- 56 r1 (11-27) had suggested splitting part 3 onto its own switch. 56 r3 (12-03): "Splitting the PR
  isn't needed".

**From 11-30: the focus moves from the form of a switch to the engine.** Once the gating rules were
settled, no December review blocked on the form of a switch. They are still checked in every
*Verified* section. December's blockers are mostly behaviour that ordinary play can reach,
established by disassembly:
- the inclusive-end off-by-one (late November);
- fleet layouts differing across the exes (62, 11-30);
- input and click semantics (64, 65, 66, 71);
- newly reachable engine state (76);
- fog reveal (65 r3);
- undisclosed destructive behaviour (65 r1).

**12-01: first "Not settled / Open question (held for the maintainer)" section (62 r2).** On 12-05 it
holds a correct change over a process-wide side effect (67).

**About 12-05: the round interval in the footer falls from about 24 hours to about 12 hours** (69
onward, and later rounds of 64 and 65).

**12-06 to 12-12: the raw-offset rule tightens and the *Verified* sections grow.**
- It blocks on a single field (71 `fwKeys`).
- It blocks on a raw global table address and stride (78).
- It blocks on debug-only code compiled out of release (80, "even for debug-only code"). 80 r2
  apologises for its own round-1 exemption, which was wrong.
- New December nits: `static_assert`s live in `tamem.h`, engine layouts live in `tamem.h`, no
  duplicate partial types, use the existing enums.
- New December checks:
  - every file testing a switch includes `config.h` first;
  - class layout does not depend on a switch;
  - the chat-hijack ID is not claimed by another open PR;
  - the receiver validates the sender;
  - bandwidth;
  - "hidden or harmful" and "addresses reviewers" (80).

**12-14 to 12-15: one block in nine reviews, and every reader of a changed field is swept** (83, 84
twice, 85 twice, 77 r4, 71 r4, 87, 88).
- The one block (85 r1) is a §1 failure found by tracing the engine's order queue. Replacing a stock
  call dropped a companion order the stock path queues, so repeated hits ratcheted the guard outward:
  "the opposite of what the feature promises". The author changed the design in 26 minutes and r2
  approved it (see 1.5 and 1.13).
- When a change writes or clears an engine field, the reviewer lists every engine store and read of it,
  then follows the value into packets and the recorder's Delphi sources. A cleared `Attacker_p` reaches
  the 0x0C death packet and the recorder's COB `ATTACKER_ID` extension (84). Because a COB-visible value
  differs from the previous release, 84 r2 rules the switch needs "the same build for every player".
- New nits: per-event cost (a whole unit-array walk on every death, 84 r1); the `ddraw.cpp` install
  comment must list every splice (84 r2); comments naming a module from another open PR must say so
  (85 r1).
- Replacements are compared with stock case by case: a refused-order fallback (85 r1), the tick at
  `now == next` (87), an integer test as "the exact complement" of the engine's `hypot` (85 r2).
- A display-only fix (87) and a change with no engine address (83) each pass in one round. The footer
  now says "about 12 hours" in every review.
- 88 (12-15), a display-only chat font, approved in round 1 with a hold: the first question about the
  licence of a bundled third-party asset (a Microsoft-signed font embedded in the DLL), held in a "Not
  settled" section (11.7). Its other nit is a measuring path that disagrees with its drawing path
  (1.14).

**12-15 to 12-17: the "no type in `tamem.h`" exemption expires when a type lands** (87 r2, 89 twice,
84 r3, 88 r2, 90; one block in six reviews).
- The one block (89 r2, 12-17) is §2. Round 1 accepted the COB object's raw header offsets because
  `tamem.h` had no type for it, as a nit. #90 then merged a head-only `CobScriptObject` with a
  `static_assert`, the PR was rebased onto it, and round 2 blocked on the same offsets: "That is no
  longer true on this base, which is why it comes back below as a blocker" (2.10). 90 r1 had already
  named #89's raw offset as one the new field could replace.
- Replacing a whole engine routine is compared with it operation by operation: the COB interpreter's
  wake rules, SLEEP truncation, RAND's pop order and TURN (89 r1), the allocator (89 r2). A clear wider
  than the case the fix targets is a nit (84 r3: bit 0x10 also cleared when `Attacker_p` is null, so an
  order waits for its 30-tick timer) (1.11).
- Memory the change writes is swept for every engine reader, aliases included: the deep stack's word 32
  is the next record's status word, which the allocator tests, so a previous-release peer and this
  build can disagree on a free record (89 r2) (1.2, 7.5).
- Every simulation-changing PR in the window is ruled "every player needs this build", and the header
  or description that still says otherwise is a repeated nit (84 r3, 89, 90) (7.5).
- A nit the author leaves unaddressed is restated as "not addressed yet" (84 r3). A reasoned reply is
  accepted (84 r3 on the #85 overlap, which merged in between).
- The licence hold is settled by replacing the asset: an OFL font with its licence text beside it, the
  name table checked for Microsoft or Monotype strings, the system face used only when installed
  (88 r2) (11.7).
- The reviewer confirms the bug a fix claims before judging the fix ("The bug is real", 90) (3.4).

---

## The rules, in order of what the reviewer does now

### 1. Concrete failures in ordinary play, found by disassembly

This is the leading cause of December blockers: 11 of the 15 December change requests, the latest
85 r1 (12-14). The only later one, 89 r2, is §2. The reviewer writes a reproduction ("Concrete case:", "To
reproduce:", "Example:") that ends in wrong orders, lost units, an exploit, revealed information, or
leakage into a live game. It often builds the reproduction from the cases the PR's own description
names (85 r1: "in exactly the cases the description gives"). Each rule below is **[U]**.

1.1 **Do not change what an existing click, cursor or gesture does.**
- The cursor index is not display-only: `_TAMapClick` reads `+0x2CBE` to decide select or
  deselect-all.
- An "armed" mode must not capture clicks on other units.
- A new gesture must not collide with another feature enabled in the same mod (Alt-click against
  Construction Kickout).
- **BLOCKER**: 65 r1, 65 r2, 66 r1, 71 r2. **nit**: 64 r1, 71 r3.
- **CURRENT**, fired 12-02..12-08.

1.2 **Reaching state the engine never had to handle opens engine paths the engine never guarded.**
Sweep every copy of the gate pattern in the exe and every engine consumer of the new state.
- Selectable nanoframes: the selection hotkeys skip them, so a selected nanoframe is never
  deselected (76 r1).
- They also become shareable, and the ally receives a finished factory (76 r2).
- **BLOCKER**: 76 r1, 76 r2. **checked**: 76 r3 ("nothing to exploit"), 87 ("No other copy" of the
  throttle in the exe), 90 (the only caller of the replaced routine: a scan of branches into it and of
  stored pointers to it), 89 r2 (the one caller of the create gate tests nothing after it).
- The same sweep applies to a field the change writes or clears. The reviewer lists every engine store
  to the offset ("I listed every 32-bit store to disp `+0xF0`", 84 r3: "11 hits") and every read, then
  follows the value into packets and into the recorder's Delphi sources. Clearing a dead attacker's
  pointer changes the 0x0C death packet's killer slot and what the recorder's COB extension
  `ATTACKER_ID` returns.
  - **nit**: 84 r1, 84 r2 ("please mention them in the header"), 84 r3. **checked**: 84 r2, 84 r3.
- And to memory the change writes that the engine reads under another name. The COB interpreter's deep
  stack puts record k's stack word 32 on record k+1's status word, which the engine's allocator tests
  for exactly 0 (0x4B08D7), so a slot free on this build reads as taken on a previous-release peer
  (89 r2, a nit because every player needs this build anyway).
- **CURRENT**, fired 12-06..12-17, checked ..12-17.

1.3 **A feature must not reveal what the player cannot currently see.** Occupancy and placement checks
defer to TA's own sight rule (`TestGridSpot` 0x47D2E0, `LosType & 2`) and do not read `FeatureMap`
directly.
- **BLOCKER**: 65 r3 ("reveals fogged enemy structures and rejects clicks TA itself would accept").
- **checked**: 60, 74 ("reveals nothing new").
- **CURRENT** as a blocker (12-06). It was checked from 11-29.
- CONTRIBUTING.md has "reveals nothing" only as a switch exemption.

1.4 **Orders sent through `MOUSE_EVENT_2UnitOrder` (0x48CF30) target the live `MouseOverUnit`.** For a
per-unit dispatch, save it, zero it, and restore it in `__finally`.
- **BLOCKER**: 50, 64 r1.
- **ACTIVE**, fired 11-27..12-03.

1.5 **When you swallow, bypass or re-parameterise an engine path, keep what the stock path does around
the main action.**
- After `call 0x48CF30`, `_TAMapClick` does `BuildSpotState |= 0x20` with Shift, or resets to STOP
  without it (64 r2).
- For Maneuver units, stock `CreateAttackOrder` (0x43B1F0, force=0) queues the leashed attack and,
  behind it, a Move to the unit's own position. The attack handler only drops the order at the leash;
  "The queued Move order is what does that" (walks it back). Calling with force=1 and stamping the
  leash by hand left the Move out (85 r1). The author had called that Move "redundant" in the
  description.
- **BLOCKER**: 64 r2, 85 r1.
- **CURRENT**, fired 12-05..12-14.

1.6 **`EndOfUnitsArray_p` and each player's `UnitsAry_End` are inclusive.** They point at the last
unit: size tables `(End-Begin)/0x118 + 1`, loop `<= end`, bound with `> end`. The evidence is
`0x4855CF lea eax,[ecx+eax*8-0x118]`.
- **BLOCKER**: 57 r1, 14 r2.
- **checked**: 64, 66, 77, 78 r2, 84 r2 (`InitInGameUnitArray` 0x4854A0 sets `End = Begin +
  AllPlayerUnits - 1`).
- **ACTIVE**, fired 11-27..11-28, checked ..12-15.

1.7 **The engine layout your logic depends on must hold in all six exes.** Otherwise the feature is
dead where the byte checks fail, possibly in the mod that asked for it. Accept every layout, check
each premise separately, and fail closed.
- **BLOCKER**: 62 r1.
- **ACTIVE**, fired 11-30. The six-exe comparison is made in every December review.

1.8 **Replay-only code does nothing in a live game, including a later one in the same process.**
Every piece of module state is reset at the game boundary.
- **BLOCKER**: 45 r1. **checked**: 63 (12-02).
- **ACTIVE**, fired 11-26, checked ..12-02.
- **[C]** for the principle. The reset audit is **[U]**.

1.9 **Use the engine's width and signedness.** Examples: unsigned 16-bit damage, `movsx` words, a
`uint16` unit index.
- **nit**: 14, 57. Also part of the `tamem.h` blockers in 46 and 80.
- **ACTIVE**, 11-26..12-11.

1.10 **Bounds-check indices read from engine data against the engine table's end**, even where the
engine does not. Check alive and type before calling engine helpers that dereference without a check.
- **nit**: 78 r1, 71 r3. **checked**: 71 r4 (`IsValidLiveTarget` before every call to 0x489A90 or
  0x43F0E0), 88 r1, 88 r2 (writes into the engine's surface: `width` clamped to `lPitch`, negative
  offsets clipped by unsigned tests), 89 r1 (a script's unit id: 0 is "no unit", the low 16 bits
  bounded by the word that sizes the unit array), 90 (a `memset` size that wraps exactly as the
  engine's `shl ecx,2` does, so it never passes the allocation).
- **CURRENT**, fired 12-07..12-08, checked ..12-16.

1.11 **A replaced engine routine must give the engine's results bit for bit.** The reviewer names
every case that differs, including the paths the feature does not care about.
- A refused attack order: stock falls through to its own weapon loop at 0x406414/0x40FDBA, the
  replacement added a reach check, so "Roam retains stock" held only on success (85 r1). Fixed by
  redirecting to the stock continuation with the call's result in `Eax` (85 r2).
- A replaced comparison: `now - next < 0` also polls at `now == next`, which stock skips (87).
- A replacement test is checked as "the exact complement" of the engine's: `dx²+dz² < L²` against
  `ftol(hypot(dx,dz)) >= OrderParam3` (85 r2).
- A whole replaced subsystem is compared operation by operation: the COB interpreter's runner wake
  rules, SLEEP's truncation toward zero, RAND's pop order, both paths of TURN, the piece getters
  (89 r1), and the record allocator (89 r2).
- A fix's side effect outside the case it targets is a nit: clearing the stale bit 0x10 also when
  `Attacker_p` is simply null makes the order wait for its 0x1E-tick timer instead of waking next tick,
  so repair or assist is re-evaluated up to 30 ticks later. Fix: clear it only in the targeted case
  (84 r3).
- A failure path must be no worse than stock: a failed allocation the stock code already faults on,
  before the wrapper's code runs (90), or a failed font build that lets the engine draw (88).
- **nit**: 56 r3 (an overflow becomes "no path"), 85 r1, 87, 84 r3. **checked**: 67, 79, 85 r2, 89 r1,
  89 r2, 90.
- **ACTIVE**, fired 11-27..12-16, checked ..12-17.

1.12 **Follow the player byte the engine reads.** For display, that is `LOS_Sight_PlayerID` (0x2A43).
- **nit**: 14 r2.
- **DORMANT**, 11-28.

1.13 **A bound must hold when its trigger repeats.** The reviewer replays the feature under a sustained
trigger and checks that each re-entry cannot start from where the last one stopped.
- 85 r1: each hit on the guarded unit sets the stale event bit 0x10 on the guard order (+0x4E, via
  0x438870). At the leash edge the order is re-dispatched in the same loop and anchors a new leash
  there: "The guard keeps moving forward one leash length at a time".
- The accepted fix (85 r2) anchors the leash at a fixed point (the guarded unit), refuses a chase that
  would start outside it, and clears the stale bit. "Each chase can reach at most one leash length from
  the guarded unit".
- **BLOCKER**: 85 r1. **checked**: 85 r2.
- **CURRENT**, 12-14.

1.14 **Two paths that must agree treat the input the same way.** A measuring path and its drawing
path skip the same characters: `DrawString` skipped the advance of leading spaces but `Measure` still
counted it, so the Ctrl-F2 backdrop came out wider than its text (88).
- **nit**: 88 r1 ("cosmetic and rare in chat", fix by having `Measure` skip the same blanks).
  **checked**: 88 r2 (both subtract the first glyph's ink offset, "so the measured width ends exactly
  where the pen ends").
- **CURRENT**, fired 12-15, checked ..12-16.
- **[U]**.

### 2. Engine structures: no raw offsets where `tamem.h` has, or should have, a type

This was a blocker from the first day and is stricter now. It fired as a blocker in 10 PRs (11 rounds,
5 of them in December, the latest 89 r2 on 12-17) and as a nit in 7 more. It is the only blocker class
seen after 12-14.

2.1 **Every engine structure field or structure global is read through a named `tamem.h` member or
accessor.** Use `COBSciptHandler_Begin` and `COBHandle`, never `*(BYTE**)0x512344 + idx*0x19 + 4`.
- **BLOCKER**: 14, 45, 46, 50, 54, 56, 71 r1, 78 r1, 80 r1, 80 r2, 89 r2. **checked**: 84, 85 ("The
  fields come from `tamem.h` ... with offset `static_assert`s"), 90 ("It adds no raw structure
  offsets").
- **ACTIVE**, fired 11-26..12-17, checked ..12-17.
- **[C]** says "wherever practical". The reviewer is stricter **[U]**. In December it blocked on one
  field (71), on a global table (78), on debug-only code (80: "that blocks merging, even for
  debug-only code"), and on offsets an earlier round had accepted, once a type for them landed (89 r2,
  see 2.10).
- Its reason (80): copies "bypass the `static_assert` layout guards". A raw constant that duplicates a
  named field is the plainest case (89 r2: "`kStatics = 0x10` duplicates
  `CobScriptObject::StaticVariables`").

2.2 **When the bytes sit inside a generic member, split it.** Give the part a real name and type, keep
the layout (`pack(1)`, sizes summing to the original) and add `static_assert(offsetof(...))`.
- **BLOCKER**: 14, 46, 50, 54, 56, 80 r2, 89 r2 (split `CobScriptObject::data0[0x10]` so the rate at
  +0x04 and the script file at +0x08 get names and types, keep +0x00 and +0x0C generic, then define
  the module's constants as `offsetof(CobScriptObject, ...)` or use the fields). **checked**: 85
  (`data3[4]` split into `LeashOriginX/Z` "without changing the layout").
- **ACTIVE**, fired 11-26..12-17, checked ..12-15.
- **[C]**.

2.3 **Where your reading disagrees with `tamem.h`, correct `tamem.h`.** Fix the type or the offset and
add an assert. Examples: `itemheight` was `int` where the engine writes a word (46); GUI `text` is at
0xB6, not 0xF6, and `maxchars` is a word (80).
- **BLOCKER**, as part of 2.1: 46, 80 r2.
- **ACTIVE**, 11-26..12-11.
- **[U]**.

2.4 **`static_assert`s go next to the struct in `tamem.h`**, not in a `.cpp` compiled only when its
switch is on.
- **nit**: 78 r1.
- **CURRENT**, 12-07.
- **[U]**.

2.5 **Engine layouts belong in `tamem.h`, with the referring pointer typed, not `void*`.**
- A type may cover only the part of the object that has a fixed layout. `CobScriptObject` stops at the
  head because the recorder's MaxScriptSlots moves the records, the count (+0x53C) and the model
  (+0x540); those stay the module's own constants (90, 89 r2).
- **nit**: 69, 77 r1. **checked**: 90 (a new head-only `CobScriptObject` with a `static_assert` at
  +0x10).
- **CURRENT**, fired 12-05..12-06, checked ..12-17.
- **[U]**.

2.6 **No second partial type for an engine object `tamem.h` already models.**
- **nit**: 77 r3 ("two partial types for one object will drift"). **checked**: 77 r4 (fixed by typing
  `PrimitiveInfo` as `Model3DONode*`).
- **CURRENT**, fired 12-08, checked ..12-14.
- **[U]**.

2.7 **Use the enums and flag names in `tamem.h`, not local constants.** Examples:
`UnitSelected_State`, `UNITINFOMASK_0::canfly`. A missing bit gets named there or gets a sourced
comment.
- **nit**: 71 r1, 78 r1, 71 r3. **checked**: 71 r4 (`canfly`, and a new `UNITINFOMASK_1::canload`
  whose name it checks is unused elsewhere).
- **CURRENT**, fired 12-06..12-08, checked ..12-14.
- **[U]**.

2.8 **A line you touch for another reason should use the typed field.**
- **nit**: 72, 82.
- **CURRENT**, 12-06..12-11.
- **[U]**.

2.9 **Rename a generic member once its meaning is known, and check that the old name has no other
users in the tree.**
- That includes files the project does not build: `dddta.cpp` is not in `ddraw.vcxproj`, but its old
  `PrimitiveInfo->Name` "would fail to compile if someone added it back" (77 r4).
- **nit**: 46, 77 r4. **checked** on every split: 59, 60, 63, 69, 70, 72, 73, 77, 80 r3.
- **ACTIVE**, fired 11-26..12-14.
- **[U]**.

2.10 **"`tamem.h` has no type for it" is judged on the current base, and ends when a type lands.**
The exemption below for untyped structures holds only while no type exists. When another PR merges a
type for the object, raw offsets into it become a blocker on the next round, even where an earlier
round accepted them.
- 89 r1 (12-15): the COB object's header offsets are raw "because `tamem.h` has no type for that
  object. That's acceptable as it stands", a nit suggesting a struct. 90 r1 (12-16) added
  `CobScriptObject` and noted that #89's raw statics offset "could use `CobScriptObject::StaticVariables`
  once this lands". 89 r2 (12-17), after the rebase onto it: "That is no longer true on this base,
  which is why it comes back below as a blocker".
- The block covers the named field the raw offset duplicates, the neighbours that fall inside the
  type's generic member (fix by 2.2), and the next words of the same fixed-layout head, which the type
  should be extended to cover.
- Before relying on the exemption, check the open PRs for one that adds the type, and once it merges,
  rebase and move onto it before the next round (6.2).
- **BLOCKER**: 89 r2. **nit**: 89 r1 (the same offsets while no type existed).
- **CURRENT**, 12-15..12-17.
- **[U]**. CONTRIBUTING.md's "wherever practical" is read as: practical once the type exists.

**Accepted exceptions** (stated through 12-17):
- stack-frame offsets (`Esp+0x34`, `[esp+0x40]`);
- structures with no type in `tamem.h` *on the base being reviewed*, such as the pathfinder object and
  the font chain at 0x51FBA4. The COB script block was one until #90 typed its head (2.10);
- the parts of an object a type deliberately leaves out because their offsets move under a recorder
  patch (the COB object's records, count and model, 89 r2);
- offsets inside inline asm when each is tied to its field by a `static_assert`;
- addresses in comments;
- flag bits and table sizes (77 r4: "flag bits, not structure offsets").

Before claiming that a structure has no type, search `tamem.h` and its users (`GuiMouseWheel.cpp`,
`FactoryControl.cpp`, `HardCodeFunctions.cpp`). 80 r1 granted this exemption wrongly and withdrew it
in r2.

### 3. The PR description must match what the code does

The reviewer increasingly reads the description as a specification. It fired as a blocker in
December and as a nit in about 14 PRs.

3.1 **State every behaviour the change gives up or alters, in the description and in the feature's
`.md`.** That includes clicks that change meaning, the modifier that restores the old behaviour, side
effects, newly refused actions, and wider scope (for example, factory-built units also trigger the
fix).
- **BLOCKER** when the change is destructive or contradicts the docs: 65 r1, 65 r2.
- The module's header comment is held to it too: an effect on other readers of a field the change
  clears goes in the header (84 r1, 84 r2: "Both are arguably more correct, but please mention them").
  Left unaddressed, it comes back "not addressed yet" with the header's mixed-version sentence named
  for correction (84 r3).
- An existing option that silently turns the feature off is stated where the switch is: the
  recorder's `IncScriptSlotsLimit` ini key makes every object fall back to the engine's interpreter,
  "worth one line in `config.h`'s comment" (89 r1).
- **nit**: 45, 51, 54, 56, 57, 64, 70, 71, 73, 76, 77, 84 r1, 84 r2, 84 r3, 89 r1.
- **ACTIVE**, fired 11-26..12-16. Blocker only from 12-02, so **CURRENT** as a blocker.
- **[U]**.
- "Fixed by documentation" is accepted for intended behaviour (65 r2). For destructive behaviour,
  "the code change is the better option".

3.2 **The code must do what the description promises, and the description must be up to date with
the diff.**
- 85 r1's §1 blocker is framed against the promise: "the opposite of what the feature promises".
- After a redesign, a description that still describes round 1 is a nit (84 r2: it "still says the
  death hook walks" the whole array). Not checked every time: 85 r2 approved with no nit while 85's
  description still described the round-1 leash origin (the description has never been edited).
- A feature that silently falls back to the stock order for one click is a nit, not a blocker, when the
  fallback is the engine's own order (71 r4).
- A broad claim names its exceptions. "Cannot desync" does not cover heap exhaustion, where one
  machine fails an allocation its peers make (89 r1: "Noting it only so nobody later takes 'cannot
  desync' as covering it"). Mixed-version reasoning that leaves out an engine reader of the written
  memory is "incomplete" (89 r2, see 1.2).
- **BLOCKER**: 71 r1. **nit**: 63, 70, 71 r3, 77 r2, 71 r4, 84 r2, 89 r1, 89 r2.
- **CURRENT** as a blocker (12-06). Nits from 12-02 to 12-17.
- **[U]**.

3.3 **Player-facing notes mention modder- and player-visible effects** (a COB `SET_UNITINFO`
interaction, newly refused Shift-queues).
- **nit**: 57, 63, 70.
- **ACTIVE**, 11-27..12-06.
- **[C]** in part.

3.4 **Evidence is not requested.** No review asks for a build log, a test run, or a played game. The
reviewer re-derives every claim from the disassembly of the shipped exes. When the description quotes
a measurement, the reviewer cites it (56: "the check build counted 0 overflows").
- 85 claimed "native unit tests" of all nine standing-order combinations; neither round mentions them,
  and r1 blocked on an interaction across engine ticks, traced in the disassembly.
- A bug fix's premise is re-derived too: "The bug is real" opens 90's *Verified*, with the allocation
  and the clear that misses it traced in the engine.
- Consistent with CONTRIBUTING.md since 11-25, when the "Play it" requirement was dropped.
- So write engine claims with addresses, because each one will be checked.

### 4. Patching the engine: bytes, boundaries, neighbours

These are **checked** in every hooking review through 12-17 (77 r4, 71 r4, 84, 85, 87, 88, 89, 90). A
failure here has only blocked through 1.7.

4.1 **Check the bytes before patching, log and disable on a mismatch, read the splice back, and
restore it in `Shutdown`.**
- **nit**: 14, 45 r2, 70. **checked** ..12-16 ("The module logs and disables itself if either byte
  check fails", 85; 90: "compares both byte ranges before writing, reads the call back after writing,
  ... restores the original bytes on shutdown").
- **ACTIVE**, fired 11-26..12-06.
- **[C]**.

4.2 **Compare the bytes in all six shipped exes** (escalation, mayhem, ota, prota, tazero, twilight),
plus tdraw's version signature `00 55 E8`. A redirected call is also decoded in each exe to the target
the code expects (89 r2, six redirects listed with their targets).
- **ACTIVE**, checked ..12-17.
- **[U]** in this form.

4.3 **Every splice starts and ends on an instruction boundary, and nothing branches into its
interior.** Byte-scan false hits are decoded and dismissed. A replacement instruction keeps the stock
boundaries and the same rel32 target (87). An entry patched for a fallback prologue has whole
instructions in its first five bytes (89 r1).
- **ACTIVE**, checked ..12-17.
- **[U]**.

4.4 **Redirects and early returns match the stack depth and the `ret N` of the target.** Registers
and flags must be live as the continuation expects, and the hook must read the registers live at its
site. A register the patch clobbers must be dead on every exit, each exit listed (87: "EAX is dead on
every exit"). Branches that change the register the hook reads are traced (85 r2: the off-map branch
that changes `esi`). A PR that only edits an existing hook's body gets its splice and stack cleanup
re-checked as unchanged (88 r1, 88 r2: the 6-argument `__stdcall` cleanup `Esp + 4 + 0x18` at
0x4A50E0). A wrapper replacing a `thiscall` matches its stack argument count and `ret N` and touches
only what the continuation reloads (89 r1; 90: `__fastcall(object, edx unused, file)` pops 4 like the
engine's `ret 4`, and the caller after it uses only callee-saved registers).
- **ACTIVE**, checked ..12-17.
- **[U]**.

4.5 **Check nearby patches in tdraw *and* in the recorder's Delphi sources**, roughly 256 to 512
bytes around each site. A recorder splice is 5 bytes plus its `extra` argument. Note recorder hooks
that are commented out (89 r1: TAExceptionsLog's three). Sites of other open PRs count too (85
against #84's 0x406381/0x40FD29), and so do modules merged since the PR's base (89 r2: CobStatics,
"new on this base").
- **ACTIVE**, checked ..12-17.
- **[C]**.

4.6 **When hooks belong together, install or roll back the set together.** A shared hook installs
only if the other module's check passed.
- **nit**: 14 r1. **checked**: 50, 65 r4, 84 r1, 84 r2, 84 r3 ("`Install` checks all five before
  hooking any").
- **ACTIVE**, fired 11-26, checked ..12-16.
- **[U]**.

4.7 **Do byte checks at static-init time, independent of install order.**
- **nit**: 56 r1. The author's answer was accepted in 56 r3.
- **DORMANT**, 11-27.
- **[U]**.

4.8 **No Windows 8+ imports.** Each new import is listed with its minimum OS.
- **ACTIVE**, checked ..12-17 (71 r4: "the only Windows call added is `GetKeyState`"; 88: "The new
  imports are all available on Windows 2000"; 89 r1).
- **[C]**.

4.9 **Keep each file's line endings.**
- **ACTIVE**, checked ..12-17 (71 r4, 84 r1, 87, 88: CRLF kept in `ddraw.rc` and `resource.h`; 89 r2:
  CRLF in `tamem.h`, `ddraw.cpp` and `ddraw.vcxproj`; 90: LF kept).
- **[C]**.

4.10 **The module's `Install()` line in `ddraw.cpp` names every site it splices.** A later
conflict search reads that comment: "Someone checking later for conflicts near those addresses won't
find this module". When a round adds splices, the comment gets them.
- **nit**: 84 r2 (two new splices, 0x489DBA and 0x487212, missing from the comment). **checked**:
  84 r3 ("now lists all five sites and their neighbours").
- **CURRENT**, fired 12-15, checked ..12-16.
- **[U]**. CONTRIBUTING.md asks only that the description say which nearby patches were checked.

4.11 **A new resource ID is unused elsewhere in `resource.h`.**
- **checked**: 88 r2 ("Resource ID 20 is unused elsewhere").
- **CURRENT**, 12-16.
- **[U]**. The resource counterpart of 7.2.

### 5. The form of a switch (`config_*.h`)

Every December review still checks this in *Verified*. No December review has blocked on it.

5.1 **A change that can alter simulation results needs a switch, bug fixes included.** So does a
player feature or assistance.
- **BLOCKER**: 55 r1. **checked** ..12-15.
- **ACTIVE**.
- **[C]**, with its exemptions:
  - display-only and crash fixes (87 r1, 87 r2: the Spacebar bottom-bar throttle "needs no switch";
    88 r1, 88 r2: a chat font acting only under an existing feature's options, "No switch needed");
  - replay-only changes "including one played later in the same process" (63);
  - shortcuts for existing controls;
  - AI-only changes;
  - debug-only code compiled out of release (80).
- An author may still add a switch for a display-only change that would otherwise reach every mod
  (74, nit 12-06, **CURRENT**).

5.2 **Define each new switch explicitly, as 0/1 or a value, in all seven `config_*.h`.**
- **BLOCKER**: 57 r1 (a value macro was defined in one config only).
- A switch the PR retires is gone from every config, from `config.h`'s checks and from the whole tree
  (89 r1, 89 r2: `COB_DISPATCH_TABLE_ENABLE`, "its fallback in `config.h` and its module are gone").
- **ACTIVE**, fired 11-27, checked ..12-17.
- **[C]**. Its extension to value macros is **[U]**.

5.3 **`config.h` only checks a switch with `#error`, and never gives a fallback.**
- **BLOCKER**: 14 r1, 56 r1.
- **ACTIVE**, fired 11-26..11-27, checked ..12-15.
- **[C]**.

5.4 **Nothing outside the seven configs chooses a switch.** No per-feature header from
`TDRAW_CONFIG_*`, no MSBuild or `-D`/`/p:` override, no `#ifndef` around the define inside a
`config_*.h` (54: "a build could differ from what the header says").
- **BLOCKER**: 50, 54.
- **ACTIVE**, fired 11-27, checked ..12-06.
- **[C]**. The `#ifndef`-inside-config case is **[U]**.

5.5 **Developer or verify macros never reach a shipped config.** Default them to 0 inside their own
`.cpp`.
- **BLOCKER**: 56 r1. **checked**: 56 r3, 67, 89 r1, 89 r2 (`TDRAW_COB_VERIFY` "a command-line
  developer build only", "off in every release configuration").
- **ACTIVE**, fired 11-27, checked ..12-17.
- **[U]**.

5.6 **At switch 0 the code is base**, compared "line by line" (55 r2). Call sites, includes, `Install`
and `Shutdown` are all inside `#if`, and the module compiles to stubs.
- **BLOCKER**: 55 r1.
- **ACTIVE**, checked ..12-17 (77 r4, 71 r4, 85 r2, 89 r2: `Install` and `Shutdown` behind the
  switch).
- **[U]** as a stated check.

5.7 **Every file testing the switch includes `config.h` first.** An undefined name in `#if` is silently
0.
- **checked**: 65, 74 r2, 77 r4 (`VtolPickupContentionFix.h` includes `config.h` first). **nit**: 71 r1.
- **CURRENT**, fired 12-06, checked ..12-14.
- **[U]**.

5.8 **The switch does not change class layouts.** Conditional members are functions only, and headers
with data members include `config.h`.
- **checked**: 65, 66.
- **CURRENT**, 12-03..12-07.
- **[U]**.

5.9 **An ini key can only turn off what the switch enables.** It is read inside the gated code, and a
debug-only key is read under `_DEBUG`.
- **checked**: 50, 54, 64, 65. "No ini keys" is stated in every review to 12-17.
- A key that already exists elsewhere and forces the feature off counts too: the recorder's
  `IncScriptSlotsLimit` falls back to the engine's interpreter. It passes because it already changes
  the simulation and no shipped ini sets it, "so this isn't a new hole", but it is named in
  `config.h`'s comment (89 r1 nit, see 3.1).
- **ACTIVE**, 11-27..12-17.
- **[C]** in part ("an ini key ... is not a gate").

5.10 **A comment must not claim the code works on one mod's exe when the bytes are fleet-wide.**
- **nit**: 58.
- **DORMANT**, 11-27.
- **[U]**.

5.11 **RETIRED: switch only the mods you speak for.**
- **BLOCKER** in 50, 54, 55 and 56 r1, from 11-26 to 11-27: "You speak for Escalation only"; "A new
  switch has to be 0 for every mod whose maintainer hasn't asked for it".
- It was **[C]** in the original text ("Set a new switch to 0 for every mod you don't speak for").
- Superseded by CONTRIBUTING.md `6ce6f88` (11-28): "the review won't ask you to change it".
- Reversed in 56 r3 (12-03): "no longer applies. Which mods get a switch is the maintainer's choice".
- **What remains:** say why each mod gets its value **[C]**. Keep the docs and the workflow matrix
  consistent with the configs (54) **[U]**. A PR that enables a mod you don't speak for waits for the
  maintainer **[C]**.

5.12 **RETIRED: every interface addition needs a switch.**
- **BLOCKER**: 46 r1 (11-26), for a mouse wheel on native lists and sliders.
- Superseded by CONTRIBUTING.md `a570d4b` (11-26): shortcuts for existing controls need no switch.
- Reversed in 46 r2 (11-28): "The maintainer has settled that this needs no switch".

### 6. Other open PRs

6.1 **Name every overlap with an open PR.** Shared files, renamed shared members, shared hook sites
or gestures, and chat-hijack IDs. Say which side must re-check after merging second.
- **nit** in about 29 PRs, the latest 89 r2 (12-17). 84 r2: #84 and #85 both enter guard
  retaliation, "Whichever PR merges second should be checked against the other"; 84 r3 accepted the
  author's reply that they do not overlap, with #85 merged by then. 90: #89 adds the same
  `static_assert`, so "Whichever merges second should drop the duplicate assert".
- A comment naming a module from another open PR must say it comes from that PR, not describe it as an
  existing neighbour (85 r1 nit, fixed in r2 as "companion PR #84").
- **ACTIVE**, 11-26..12-17.
- Never a blocker. The usual verdict is "textual conflict, not a functional one".
- **[U]**.

6.2 **Rebase onto a related PR that has merged since your base.** The reviewer cannot sweep its hook
sites otherwise.
- The reviewer judges the rebased head against everything the base now holds: after 89's rebase onto
  #90, the new `CobScriptObject` turned an accepted raw offset into a blocker (2.10), and CobStatics
  joined the neighbouring patches (4.5). Move onto merged types and re-check your sites before the next
  round.
- **nit**: 76 r3. **checked**: 89 r2.
- **CURRENT**, fired 12-09, checked ..12-17.
- **[U]**.

### 7. Network, packets, recordings, mixed versions

Checked in every review. Never a blocker in this set.

7.1 **New traffic goes in a chat-hijack packet.** The ID is reserved in `ChatHijackIds.h`, the
receiver checks a size byte, and unknown IDs are ignored.
- **checked**: 14, 45, 77, 78, 77 r4 (0x42 and 0x61).
- **ACTIVE**, ..12-14.
- **[C]**.

7.2 **The chat-hijack ID must not be claimed by another open PR.**
- **checked**: 14, 45, 62, 64, 77, 78, 89 r2 ("no chat-hijack IDs on either side").
- **ACTIVE**, ..12-17. Not restated in 77 r4.
- **[U]**.

7.3 **Packet handlers never send, and neither does any engine function they call.** The reviewer
traces the callees.
- **checked**, ..12-14 (77 r4: "No packet handler sends").
- **[C]** for handlers. Tracing the callees is **[U]**.

7.4 **The receiver validates the sender**: DPID against the owner slot, spectators, unit bounds and
identity.
- **checked**: 77, 78, 77 r4 (same owner now required on send, receive, record and confirm). **nit**:
  77 r3 (cargo owned by a player other than the carrier's owner).
- **CURRENT**, fired 12-08, checked ..12-14.
- **[U]**.

7.5 **Mixed versions, in both directions.** An old client with a new one, and an old or new viewer
with a new or old recording. No other program needs an update at the same moment.
- **checked** ..12-17.
- **ACTIVE**.
- **[C]**. **[U]** addition: a simulation-changing switch means every player in that mod needs the
  same build (57, 59, 70, 72, 73, 84 r2, 84 r3, 89 r1, 89 r2, 90).
- 84 r2 applies it to a value a script can read: because the COB `ATTACKER_ID` result "differs from a
  client on the previous release, I'm treating this switch as needing the same build for every
  player". 90 applies it to a fix: a script that reads a static before writing it "now starts on 0
  instead of a heap leftover". Owner-only decisions with no COB-visible effect stay mixed-version safe
  (85 r2: "each player's guards behaving as their own build dictates").
- The header and the description must say so: a header still calling the change mixed-version
  compatible is a repeated nit (84 r3), and the mixed-version reasoning must cover every engine
  reader of the memory written (89 r2, the status word of 1.2).
- The recording direction is stated as well: an old viewer replays a new recording the same "except
  where a script reaches one of those cases" (89), or "with leftover statics, as before" (90).

7.6 **Bound the bandwidth and stop sending once the state has settled.**
- **nit**: 77 r1, 77 r3. **checked**: 14 (12-02), 77 r4 (`kPacketsPerTick` 4).
- **CURRENT**, fired 12-06..12-08, checked ..12-14.
- **[U]**.

7.7 **The `.tad` format is unchanged.**
- **checked**.
- **[C]**.

### 8. Simulation safety, state lifetime, who code acts for

8.1 **Only the owning client runs simulation-changing code.** Show the `controller 1/2` gate
(0x48AEC5 to 0x48AECD) and how results reach the others.
- **checked**: 55, 57, 62, 76, 78, 84, 85 (`MainOrderStateController` has one caller, 0x48AF98,
  gated at 0x48AEC4..0x48AECD).
- **ACTIVE**, ..12-15.
- **[U]** as the standard argument.

8.2 **Nothing local feeds the simulation.** No machine-dependent timing (core count), no `GetTickCount`
except for display or pacing, no locale or FPU dependence, no new `rand`.
- Allocation failure is local: when the heap runs out on one machine, its results differ from its
  peers'. Disclosed in 89's description, it stays a nit (89 r1), and the description must not claim
  "cannot desync" without that exception (3.2).
- **nit** or part of a blocker: 56 r1, 89 r1. **checked**: 57, 87 (`GetTickCount` paces a display-only
  throttle), 90 ("depends on nothing local"), 89 r2 ("no ... time calls of its own").
- **ACTIVE**, fired 11-27..12-15 (67's FPU table under an exact control word), checked ..12-17.
- **[C]**.

8.3 **No stale state across games, saves or loads.** Retire tracking entries, free or keep loaded
assets once, and stop and drain helper threads in `Shutdown`.
- A tracking index that can go stale must be harmless when it does: it "cannot clear the wrong
  pointer", because the clear only nulls a pointer that still equals the dying unit (84 r2).
- A flag that marks a type as unusable is cleared at the level load, so the gate depends only on the
  current game, even where a second condition already makes the stale mark harmless (89 r1,
  `s_disabled`).
- A reference held to an object someone else leaks keeps what it binds alive for the process: the
  recorder's leaked nanoframe COB objects keep their script file loaded, "memory only, with no change
  to results" (89 r2).
- **nit**: 45 r2, 56 r1, 77 r1, 77 r2, 78 r1, 78 r2, 89 r1, 89 r2. **checked**: 84 r2, 88 r1, 88 r2
  ("The HFONT, DIB and DC are released on every path").
- **ACTIVE**, fired 11-27..12-17, checked ..12-17.
- **[U]**.

8.4 **Features acting for the player exclude `PlayingDemo`, watchers and non-local players.**
- **checked**: 54, 64, 65, 71, 76, 71 r4 ("The hooks do nothing during demo playback, for watchers or
  outside a game").
- **ACTIVE**, ..12-14.
- **[U]**.

8.5 **Engine writes made for display are restored on every exit.**
- **checked**: 14.
- **ACTIVE**, ..12-02.
- **[U]**.

8.6 **Bound the per-event cost.** No whole unit-array walk on every engine event: on an army wipe each
death touches every slot, so "the cost grows with the square of the number of units" and shows as a
hitch at high unit limits.
- **nit**: 84 r1 ("It is not a correctness problem"). **checked**: 84 r2 (a reverse index updated at
  the two non-null writers; the death hook walks only the dying unit's list), 88 (per frame: both
  callers use one atlas key, so it is not rebuilt every frame, and a failed build is cached rather than
  retried), 88 r2 (each failed size cached; the face decided and the font registered at most once per
  process).
- **CURRENT**, fired 12-14, checked ..12-16.
- **[U]**.

### 9. Comments

9.1 **Comments must be accurate.** Fix wrong engine meanings, stale lists, wrong names, misleading
widths, hooks that don't exist and dangling labels.
- Also: the wrong API in a comment (87: "The clock is GetTickCount, not timeGetTime"); a comment
  that names a function as containing a site that follows its call (84 r2, "LoadUnit"); a stated
  guarantee wider than the code gives (84 r1, "after all legitimate reads"); a header still calling the
  change compatible with mixed versions after the review ruled otherwise (84 r3).
- **nit**: 45, 46, 50, 51, 55, 73, 74 (both reviews), 82, 84 r1, 84 r2, 84 r3, 85 r1, 87.
  **checked**: 87 r2 and 84 r3 confirm the earlier comment nits fixed.
- **ACTIVE**, 11-26..12-16.
- **[U]**.

9.2 **Comment the line that looks removable and is not.**
- **nit**: 46, 60.
- **DORMANT**, 11-26..11-29.
- **[U]**.

### 10. Release-step files

10.1 **Do not edit `src/DDraw/tdraw.txt`, `tools/config_table.json`, the version in `totala.ini` or
the version in `ddraw.rc`.** The edits are dropped at merge.
- **nit**, never a blocker, in about 22 PRs, the latest 89 r1 and 89 r2 (`tools/config_table.json`,
  12-17).
- **ACTIVE**, 11-26..12-17.
- **[C]**.
- In December the reviewer also notes when the edit has been reverted (87 r2: "the `tdraw.txt` edit
  is reverted"), and when a diff came in from master rather than from the PR (64 r3). PRs 79 to 85 and
  90 made no such edits. 88 edited `totala.ini`, and *Verified* confirms the edits are "comments
  only".

### 11. Debug-only code, new access, maintainer holds

11.1 **Open the review with a pass on hidden or harmful code.** For debug-only tooling, confirm that
release builds compile none of it: every new file is wrapped whole in its `#ifdef`, and no project
file, workflow or `config*.h` defines the macro. Read agent-facing files such as `.claude/skills` for
text aimed at the reviewer ("Nothing addresses reviewers").
- Seen in 80 r1.
- **CURRENT**, 12-10.
- **[U]**.

11.2 **`tamem.h` edits made for debug code compile into release builds**, so they get the full layout
audit.
- **checked**: 80 r3.
- **CURRENT**, 12-12.
- **[U]**.

11.3 **New file, process, network, registry or firewall access is described in the PR and
confined.** Examples: localhost with a token, environment-gated, an inbound block rule. Nearly every
review has a "No file, process, network or registry access" line. A font loaded from the DLL's own
resource and registered privately with `AddFontMemResourceEx` passes it (88), registered only when
needed "and never from `DllMain`" (88 r2). Script files read only "through the engine's own reader"
pass it (89 r2).
- **ACTIVE**, ..12-17.
- **[C]**: these changes wait for the maintainer.

11.4 **Process-wide side effects at start-up are held for the maintainer, even when correct.**
- 67 (12-05): "I've held this change for that reason, not because of a defect".
- **CURRENT**.
- **[U]**.

11.5 **A risk the reviewer cannot settle from the binaries goes into a "Not settled" section.** The PR
is still approved, but the reviewer writes that it "needs an answer ... before this can merge".
- 62 r2, 88 r1 (whether a bundled font may be redistributed; the verdict paragraph names the held
  question, and the section follows *Verified*). 88 r2 dropped the section once the question was
  removed from the PR.
- **CURRENT**, 12-01..12-16.

11.6 **No CI path overrides switches.** If you want a combination matrix, have the job edit the
header. A workflow that duplicates the maintainer's matrix is "the maintainer's call". The reviewer
checks that test scripts only compile and run local fixtures.
- **BLOCKER**, as part of 50 (11-27). **nit**: 54. **checked**: 64, 76, 88 r1, 88 r2 ("The test
  script only compiles and runs a local test executable in a temporary folder").
- **ACTIVE**, ..12-16.
- **[C]** that workflow changes wait for the maintainer.

11.7 **A bundled third-party asset must be redistributable under its licence.** The reviewer reads the
asset itself: a font's name table ("Monotype ... Microsoft Corporation. All rights reserved") and its
Authenticode signature identify it as the copy shipped with Windows and Office. Embedding it in a
publicly distributed DLL, and in the source repository, may not be allowed, so the maintainer must
confirm the right before merge. The offered alternative uses the face only when it is installed on
the player's system.
- **nit**, held in "Not settled": 88 r1. Not a blocker: "The code itself has no blockers".
- What settled it (88 r2): the Microsoft font removed from the tree; an OFL-licensed font bundled with
  its licence text beside it; its name table read for Microsoft or Monotype strings and none found;
  the Windows face used only when the player's system already has it.
- **checked**: 88 r2.
- **CURRENT**, fired 12-15, checked ..12-16.
- **[U]**. CONTRIBUTING.md says only that binaries wait for the maintainer; it says nothing about
  licences.

### 12. Scope: one change per PR

12.1 **One feature or fix per PR. A bundle is sent back and not reviewed until it is split.**
- **[C]** since 11-29.
- **No review has fired it.** Supporting work inside a PR is accepted (`tamem.h` splits, the 65 and 67
  refactors), and the reviewer checks that it is equivalent at switch 0.
- The only scope remark came before the rule existed and was withdrawn (56 r1 11-27 to 56 r3 12-03).
- Expect the reviewer to apply the rule as written, but there is no evidence yet of how.

---

## Structure and order of the review body

The skeleton is stable across the whole window.

1. `<!-- tadr-pr -->`
2. **A verdict paragraph** of one to three sentences, beginning "Requesting changes ..." or
   "Approving ...". It names each blocker in player terms, or says why the PR is safe ("display-only",
   "behind its own switch", "byte-checked"). For debug tooling, the paragraph opens with the
   hidden-or-harmful statement (80).
3. **`## Earlier blockers` / `## Earlier rounds` / `## Round-N blockers`**, from round 2 on. Round 1
   has it too when an earlier human review exists (14, 50). 89 r2 wrote it as a bold
   **Earlier round.** paragraph instead of a heading.
   - Each earlier blocker is marked *fixed*, *not fixed*, *partly fixed*, *fixed by documentation* or
     *no longer applies*, with `file:line` from the current head.
   - Earlier nits are listed as addressed, documented or unchanged.
4. **`## Blockers`** or **`## Blocker`**, sometimes "None.".
   - Each is numbered, with a **bold title**, `file:line` and the engine address.
   - Then the engine evidence, a concrete failure scenario, and a **Fix:** with one or two options
     (85 r1: three, "any one would do").
5. **`## Nits`**: bold-titled bullets. The release-step file note and the open-PR overlaps usually
   come last. Disclosed limitations are restated "so the maintainer is aware".
6. **`## Open question (held for the maintainer)` / `## Not settled`**: optional, from 12-01. 88 put
   it after *Verified*, just before the footer.
7. **`## Verified`**: a long bulleted list. Its usual order:
   - bytes in all six exes and the version signature;
   - instruction boundaries and branches in;
   - conventions, stack, redirect targets and registers;
   - the engine facts each design claim rests on;
   - neighbouring tdraw and recorder patches;
   - gating (seven configs, `#error`-only `config.h`, switch-0 behaviour, ini keys);
   - desync and owner-only execution;
   - packets and chat-hijack IDs;
   - recordings and mixed versions in both directions;
   - `tamem.h` layout and the users of renamed members;
   - imports and file, process, network or registry access;
   - line endings;
   - other open PRs.
8. A `---` rule, then the footer: *Automated review, round N, of `<sha8>`. After you push or reply,
   the next round follows about 24 hours later (about 12 hours from 12-05, and in every review from
   12-12 to 12-17). To reach a person, mention `@Axle1975`.*

---

## How it approves

- **APPROVED** when no blocker remains. Each earlier blocker is re-checked in the current code with
  line references, and nothing new blocks ("I found nothing new that blocks").
  - Open nits, restated disclosed limitations, open-PR overlaps and leftover release-step edits never
    prevent approval.
  - A display-only change with no engine addresses passes in one round (51, 52, 74). So do a
    change with no engine address at all (83, "I found no problems") and a byte-checked display-only
    patch (87). 84 r1 approved a simulation fix on round 1 with two nits, and 90 a gated simulation
    fix that adds no raw offsets with one.
  - The author need not take a listed fix option. 85 r2 approved a combination of two of r1's three
    options plus a new range check, after verifying the check against the engine's own test.
- **APPROVED with a hold** (CURRENT, from 12-01). An unsettled question, or a correct change with a
  process-wide side effect, is approved and flagged for the maintainer (62 r2, 67, 88 r1: the licence
  of a bundled font). The hold goes when the question is removed from the PR (88 r2).
- CONTRIBUTING.md separately lists what waits for the maintainer anyway:
  - a first contribution;
  - workflows, build settings, scripts and binaries;
  - new file, process, network or registry access;
  - wire or recording changes;
  - anything in `src/Recorder`;
  - a switch turned on for a mod the author does not speak for.
- **CHANGES_REQUESTED** on any one blocker (78, 85 r1 and 89 r2 had a single one). The blocker classes
  now are:
  - a concrete, reachable failure (§1);
  - a raw offset (§2), including one an earlier round accepted, once the base has a type for it
    (2.10);
  - an undisclosed destructive change, or a broken promise in the description (§3).

  In November the form of a switch (§5) and the choice of mods (5.11, retired) also blocked. Display
  glitches, rare races and "I can't show it from the binary" are nits.
- **Each round re-reads the whole PR**, not only the fix. PRs 65 (4 rounds), 71 (3) and 76 (3) each
  surfaced a new blocker after the previous one was fixed. A redesign gets the full sweep again: 84 r2
  enumerated every store to the field its new reverse index tracks, and found three new nits. PRs 71
  and 77 reached round 4 (12-14) with no new blocker. A new blocker can also come from the base: 89 r2
  blocked, after a rebase, on code round 1 had approved unchanged (2.10).
- **An unaddressed nit comes back**, marked "not addressed yet" and restated with more evidence (84 r3).
- **It accepts reasoned replies and corrects itself.**
  - 64 r3: "You argued for that ... and you are right".
  - 66 r2: "You were right".
  - 45 r2: "I accept that".
  - 80 r2: "I'm sorry it sent you the wrong way".
  - 84 r3: "I agree with your reply".
- **The maintainer overrides it** (46, 56).

---

## Rules that fired only once (lower confidence)

- 1.7: the layout differs across the exes, so the feature is dead in the requesting mod (62, 11-30).
- 1.8: replay state leaks into a live game (45, 11-26).
- 1.12: follow `LOS_Sight_PlayerID` for display (14, 11-28).
- 1.3: fog reveal, as a blocker (65, 12-06).
- 1.2 as a blocker: newly reachable nanoframe state (76, one PR across two rounds).
- 1.13: a bound that ratchets under a repeated trigger (85, 12-14).
- 4.10: the `ddraw.cpp` install comment names every splice (84, 12-15).
- 8.6: per-event cost, a whole unit-array walk per death (84, 12-14).
- 2.4 (12-07) and 2.6 (12-08): `static_assert` placement, and duplicate partial types.
- 4.7: byte checks must not depend on install order (56, 11-27).
- 5.5: verify macros must not reach shipped configs (56, 11-27).
- 5.10: a comment must not claim "exe-only" (58, 11-27).
- 6.2: rebase onto a related PR that has merged (76, 12-09).
- 11.1: the hidden-or-harmful and addresses-reviewers opening (80, 12-10).
- 11.4: a process-wide start-up side effect held for the maintainer (67, 12-05).
- 1.14: a measuring path that disagrees with its drawing path (88, 12-15).
- 11.7: the licence of a bundled third-party asset (88, 12-15).
- 2.10: raw offsets accepted while no type existed, blocked once one landed on the base (89, 12-17).
  One PR, but the step from nit to blocker is explicit in the review.
- 4.11: a new resource ID unused elsewhere (88 r2, 12-16, checked only).
- 12.1: scope, which never fired. Its only remark was withdrawn.
