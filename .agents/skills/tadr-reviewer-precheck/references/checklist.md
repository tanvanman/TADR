# TADR automated PR reviewer: the rules its reviews show

Reconstructed from 147 reviews of 70 pull requests on `tanvanman/TADR`: PRs 14, 45, 46, 50, 51, 52,
54 through 85, 87 through 104, 106 through 110, and 114 through 125 (not every number in those ranges
has a review). Of those reviews, 45 requested changes, 100 approved and 2 were submitted as comments.
Six of the 45 change requests (102 r3, r5, r6, r7, r9, r11) came only from an automatic note the
review body itself calls mistaken (5.13). They were submitted between 2026-11-26 and 2026-12-30, and
every body starts with `<!-- tadr-pr -->`.

The second source is `CONTRIBUTING.md` on `upstream/master`, read at its latest version and through
its history (commits from 2026-11-25 to 2026-11-29, then `1a9bd59` on 12-22, which adds a *Tests*
section, and `ea044e6` on 12-25, which adds `src/Recorder416` to what is never merged automatically;
re-checked as of 2026-12-30, unchanged since 12-25). The reviewer cites it. Everything below comes
from the reviews themselves. It does not guess at the reviewer's prompt.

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
- A change request caused only by the automatic switch note (5.13) is not counted as a blocker of any
  other rule.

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
| | | | | 89 | 12-15, 12-17, 12-18 (two reviews) |
| | | | | 90 | 12-16 |
| | | | | 91 | 12-18 (two reviews) |
| | | | | 92 | 12-18 |
| | | | | 93, 94, 97 | 12-19 |
| | | | | 95 | 12-19, 12-20 |
| | | | | 96 | 12-19 (r1, r2), 12-20 (r3, r4), 12-21 |
| | | | | 98, 99 | 12-20 |
| | | | | 100 | 12-21, 12-22, 12-23 (r3, r4), 12-24, 12-25 (r6, r7), 12-26 |
| | | | | 101, 103 | 12-21 |
| | | | | 102 | 12-21, 12-22 (r2, r3), 12-23 (r4 to r6), 12-24, 12-25 (r8 to r10), 12-26 |
| | | | | 104 | 12-22, 12-23 (r2, r3) |
| | | | | 106 | 12-23 |
| | | | | 107 | 12-23 (r1, r2), 12-24 |
| | | | | 108 | 12-23 (two reviews) |
| | | | | 109 | 12-24 (two reviews) |
| | | | | 110 | 12-25 (r1, r2), 12-26, 12-27 |
| | | | | 114 | 12-26 |
| | | | | 115 | 12-26 (two reviews), 12-29 |
| | | | | 116 | 12-26, 12-28 |
| | | | | 117, 118 | 12-27 |
| | | | | 119, 120 | 12-27, 12-29 |
| | | | | 121 | 12-27, 12-28 |
| | | | | 122 | 12-28, 12-30 |
| | | | | 123 | 12-29 (two reviews), 12-30 |
| | | | | 124, 125 | 12-30 |

Later rounds of PRs already listed: 84 r4 (12-20), 89 r5 (12-19).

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

**12-18: five approvals in one day, no blocker** (89 r3 and r4, 91 r1 and r2, 92). Every rule below that
is dated 12-18 comes from these five.
- 89 r3 accepted the 12-17 raw-offset fix: `data0` split into `Rate` (+0x04), `File` (+0x08) and
  `Animation` (+0x14) with `Animating` at +0x18, each with a `static_assert`, the module's constants
  rewritten as `offsetof(CobScriptObject, …)`, plus an assert that the head ends where the records
  begin (2.1, 2.2, 2.10). The exemption for the remaining `Esp + 0x14` is restated as a stack frame.
- 89 r4 shows a nit's *fix* getting its own sweep: clearing `s_disabled` at each script read (the 8.3
  nit) opened a new nit, because the recorder's MapExtensions reads `<map>.cob` through the same
  0x4B2450, so a map named after a unit type can clear or set that type's mark (1.15). It also checks
  the two install orders of a recorder patch that rewrites the same bytes (4.7, dormant since 11-27,
  is checked again), the save/load path (8.3) and what the PR's offline test runner writes (11.6).
- 92, a crash fix, passes in one round with no nits "worth holding for": no switch needed (5.1), no
  splice added, one display-only engine byte, and a *Verified* list built around what becomes optional
  — every reader of the cleared pointers NULL-tested, the modules that must appear and disappear
  together, and a check that nothing that worked at the base is lost (1.16). A new `tamem.h` field's
  offset is verified against the engine instruction that stores it (2.11).
- 91 is this checklist's own PR: contributor tooling with nothing under `src/`. It is approved in both
  rounds and still "waits for the maintainer", because its scripts fetch over the network, may launch
  `gh` and write a file (11.3). Its r1 nits are the first about an agent-facing pipeline: keeping any
  review that merely contains the `<!-- tadr-pr -->` marker lets a stranger's review reach
  contributors' agents and the committed checklist, and an unvalidated date is interpolated into a jq
  program (11.8). r2 accepts filtering on the maintainer's numeric account id, notes it fails closed,
  and leaves one nit: the README still says rounds take 24 hours (9.3). The reviewer also re-derived
  the engine facts quoted in this file from prota's `TotalA.exe` (3.4).

**12-19 to 12-23: the switch rule blocks again, and only the maintainer lifts it** (96 r1 to r5, 108 r1
and r2). The first §5 blockers since 11-27.
- 96 (a saved-skirmish unit limit fix) blocked four rounds running: "Single-player only" is not an
  exemption, and a crash fix qualifies only if healthy games are unchanged (5.1). A thread comment
  "doesn't make" an exemption (96 r2). 96 r4 read "the maintainer comment asking reviewers to
  ignore the gating request" and still blocked, because the written rule is unchanged: a standing
  exemption "belongs in `CONTRIBUTING.md`". 96 r5 approved the same commit once "the maintainer has now
  settled that this change needs none". No `CONTRIBUTING.md` change followed.
- 108 r1 blocked the same way, and also took apart the author's case for the exception: "two
  statements that the code contradicts" (3.2). 108 r2 approved unchanged code: "the maintainer has
  granted the exception".
- 102 r1 (12-21) blocked on switch wiring outside the configs: derived macros defined in `config.h` and
  `-D` defines in a project file (5.3, 5.4).

**12-20 and 12-24: the footer's interval falls to about 6 hours (96 r4 onward), then to about 3 hours
(100 r5 onward).**

**12-21 to 12-26: display regressions block, and TADR's own modules are swept.** Seven of the 13
blockers in this window are display-only.
- A display-only change that draws wrongly in ordinary play is now a blocker: remote construction at
  stale progress and debris without team colour (102 r2), nanolathe spray cut to a tenth (102 r8),
  transports hiding each other (102 r10), and three in one review of 115 r1 (1.18). Rare display
  faults stay nits (102 r5: "I don't know of a ProTA unit that does this, so I'm not blocking on it").
- The sweep now covers the tree's own modules that read, correct or patch what a change moves or
  bypasses: `ChatLayout` reading `GUIName` directly (100 r1), `RepairHealthSync`'s correction made
  only inside the stock routine (102 r2), `TransportAnimations`' shared model (102 r10), `LimitCrack`'s
  patched limits (102 r7) (1.17, 4.12).
- New blockers are found in unchanged code: "Both of these were already in the code last round and
  were missed then" (102 r2; also 102 r4 and r10).

**12-22 to 12-26: an automatic note can set the state** (102 r2 to r9, and r11). A fixed paragraph,
"**Changes needed: switches must be set in the per-mod config files.**", precedes the verdict. It
flags the Khronos constant `GL_VERTEX_ATTRIB_ARRAY_ENABLED` in a bundled header as a switch defined
outside the configs. From r3 on, the review body calls the note "mistaken" and says to leave the
constant alone, yet six of those rounds are CHANGES_REQUESTED with a body that approves (5.13).

**12-21 to 12-26: a PR too large to read in full** (102, about 100,000 lines, eleven rounds). Every
round ends in *Not settled*, from r4 to r10 as two lists, "What I read this round" and "What I did not
read". What remains for
the maintainer is "whether to accept the unread code on the strength of the author's testing" (11.5).

**12-19 to 12-26: hardening PRs** (97, 100, 107, 116). Guards on files and on peers' messages are
judged by one test: a healthy file or an honest message gets the engine's own result, up to the
engine's real limit (1.19, 7.8). No switch is asked for, because "healthy games are unchanged".

**12-22 and 12-25: CONTRIBUTING.md `1a9bd59` and `ea044e6`.** Tests are run by hand, listed in
`docs/testing.md` and named by `tests.py changed`. 109 r1 asks a PR merging after #107 to drop
deleted tests from `tests.py` and regenerate `docs/testing.md` (6.2). `src/Recorder416` joins
`src/Recorder` as never merged automatically; 110 r3 checks its plugins against the PR's sites (4.5).

**12-27: two approving bodies submitted as comments** (117, 118). Both begin "Approve:" or "Approved:"
and have no blocker. The state is COMMENTED; the body gives no reason. 121 r1 (12-27) approved with
two comment nits.

**12-28 to 12-29: eight approvals, no blocker** (121 r2, 116 r2, 122, 123 r1 and r2, 115 r3, 119 r2,
120 r2). No change request in the two days. The last review of the two days is 123 r2 (12-29).
- Nits left in place are accepted. Rounds on an unchanged commit restate them and say so: "None of these
  need action before merging. All three were raised last round and still apply" (119 r2); "Leaving nits
  1–3 as they are is fine" (123 r2).
- Display faults stay nits when they are brief or not shown on shipped content: three in the hardware
  renderer's model tiles (123 r1, "I did not establish whether any shipped transportable unit has such a
  face, and the effect is visual only"), and a tall feature drawn under a unit leaving a factory (115 r3)
  (1.18).
- Compiled shader headers in the diff are read against their sources, and two PRs changing the same
  shader are merged by regenerating the header, "not resolve the header by hand" (115 r3, 123 r1 and r2).
  123 r1 "was held because the compiled `ModelTile.frag.spv.h` had not been read" (11.9, new).
- A raw offset moved into a shared helper, not introduced, is a nit asking for the typed field (122)
  (2.8, the first since 12-11).
- A claim about "every shipped unit" counts BTA, one of the seven builds. 116 r2 asks for the PR's own
  offline test to be run over BTA's models or the claim narrowed to the six games checked, and keeps the
  question in *Not settled* (3.2, 11.5). It is the first review that asks for a run (3.4).
- The pathfinder's helper threads are checked for every hand-over between ticks (121 r2, 122) (8.7,
  new). Paths may differ with thread timing and core count, because only the owner searches and the
  owner's moves are sent (8.2).

**12-30: four reviews, one change request, the first §8 blocker** (122 r2, 124 r1, 125 r1, 123 r3). The
last review in this set is 123 r3 (12-30 17:11).
- 124 r1 (Lua unit scripts, CHANGES_REQUESTED) has two blockers. The first is the first blocker ever
  filed under §8: a runaway guard that ends a script call after 1000 ms of `GetTickCount` and stops the
  whole unit type on that machine alone, so one machine's units answer differently from the others'.
  The fix asked for is a limit counted in work, "and let the clock only log" (8.8, new).
- The second is §2 again, on offsets the PR wrote itself: `draw + 0x10` is `ModelDrawContext::scratch`,
  which `tamem.h` already asserts, and `object + 0x1C/0x2C/0x30` are `Model3DONode` fields with no
  assert, to be fixed with `offsetof` and new asserts ("These work today"). 122 r1 had raised the same
  kind of read as a nit, because that PR only moved it. See the lessons at the head of §2.
- 122 r2 confirms 122 r1's nit fixed field by field against the old constants, including the course
  pointer read through `UnitMoverStruct::MoveCourse` although the course itself has no type (2.8, 2.10).
- 124 r1's nits: a type change in place that skips a flag the engine's create copies (1.5); LuaJIT's
  `pairs` order seeded per machine against a guide promising the same order (8.2, 9.3); the
  `config_table.json` edit (10.1). Its *Not settled* asks for the vendored LuaJIT to be diffed against
  the upstream commit its README names (11.10, new). It also has a `## Recordings` section.
- 125 r1, a replay-only fix, passes in one round with no nits: the cause re-derived from the binary, the
  rebuild compared write by write with the engine's teardown and create, and the live-game path shown
  unreachable (1.5, 1.8, 3.4). 123 r3 approves with one restated cosmetic nit the author chose to keep
  (1.18).

---

## The rules, in order of what the reviewer does now

Rank in the latest window (12-19..12-30, 71 reviews, 19 blockers in 14 change requests): §1 (nine
blockers: seven display regressions under 1.18, 100 r1 under 1.17, 109 r1 under 1.1), then §5 (six: 96
r1 to r4, 102 r1, 108 r1, plus the automatic note of 5.13), then §2 (two, 102 r4 and 124 r1), §8 (one,
rule 8.8 in 124 r1) and §11 (one, 11.3 in 102 r1). §3 is the largest source of nits. The latest blockers
(124 r1, 12-30) are §2 and §8, after eight approvals on 12-28 and 12-29 whose nits were display faults
(1.18), overlaps (6.1, 11.9), one claim (3.2) and one moved raw offset (2.8). Weight §2 and §8 up for
now: the only change request since 115 r1 (12-26) is theirs. The sections keep their numbers, so §5 is
out of rank order below.

### 1. Concrete failures in ordinary play, found by disassembly

This is the leading cause of December blockers. Through 12-18 it was 11 of the 15 December change
requests. From 12-19 to 12-30 it is 6 of the 14 change requests with a real blocker (100 r1, 102 r2,
r8 and r10, 109 r1, 115 r1: nine blockers), most of them display regressions (1.18) or breakage of
another TADR module (1.17). The other eight are §5 (96 r1 to r4, 102 r1, 108 r1), §2 (102 r4) and
124 r1 (§2 and §8). No §1 blocker since 115 r1 (12-26).
The reviewer writes a reproduction ("Concrete case:", "To reproduce:", "How to get there:",
"Failure:") that ends in wrong orders, lost units, an exploit, revealed information, leakage into a live
game, or, since 12-22, a picture that is wrong in ordinary play. It often builds the reproduction from
the cases the PR's own description names (85 r1: "in exactly the cases the description gives"). Each
rule below is **[U]**.

1.1 **Do not change what an existing click, cursor or gesture does.**
- The cursor index is not display-only: `_TAMapClick` reads `+0x2CBE` to decide select or
  deselect-all.
- An "armed" mode must not capture clicks on other units.
- A new gesture must not collide with another feature enabled in the same mod (Alt-click against
  Construction Kickout).
- A double-click route the fix did not cover: on the megamap the engine's select-all at 0x48BE00
  records the clicked unfinished factory's type, then the PR's gate drops it, so the finished labs of
  that type are selected instead. "In the base version the gate let the unfinished factory through ...
  This is therefore a regression", and it contradicts the feature's `.md` (109 r1). Fixed by skipping
  0x48BE00 for that factory; the author's reasons for not taking the suggested route were accepted
  (109 r2).
- **BLOCKER**: 65 r1, 65 r2, 66 r1, 71 r2, 109 r1. **nit**: 64 r1, 71 r3. **checked**: 93 (Alt+wheel and
  X+wheel reuse the rotation and spacing that `/` and X+Page Up/Down already set), 109 r2.
- **CURRENT**, fired 12-02..12-24.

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
  (89 r2, a nit because every player needs this build anyway). Addressed by putting the reasoning in
  the description and in the header comment (89 r3: `CobVm.h:26-31`).
- The sweep also runs over the tree's own objects when a change makes one optional (92, see 1.16), and
  over TADR's own modules generally (1.17).
- Every copy of the pattern the change gates is counted: "the Escalation exe has 16 copies of the main
  completion test. Ten are hooked. The other six are ... native behaviour is right for all of them"
  (109 r2). A replaced function's address is checked for being stored as data, not only called (99).
- A change's own argument for being harmless is checked against every reader: the author said only a
  unit's own script could tell the heading apart, and the review named `PIECE_XZ`, `PIECE_Y` and the
  weapon SweetSpot aim point as further readers (108 r1, part of a §5 blocker; repeated as a comment nit
  in 108 r2).
- Callers are counted for every routine the change relies on, data references included: set goal
  `0x44F2A0` "is referenced only from its vtable slot, `0x4FD45C`" (121 r2); `0x51FF60` "is referenced
  only by the two operands you change" (116 r2); "Of the 69 call sites of `0x4B7F90`, only `0x4C258C`
  and `0x4C2732` lie in the skipped range" (123 r1, r2); `LoadMap` has one caller (120 r2). From 12-30
  the unused callers are named too: `0x43DC00`'s "only callers are the two creates (`0x4860D5`,
  `0x4862E9`), `0x485E50` and the unused `0x485E90`" (125); the step's "only reference from outside the
  function is its vtable slot at `0x4FD460`" (122 r2).
- A path the change's new pass relies on not reaching is traced through the engine's lists: the attach
  unlinks a carried unit from its bucket (0x47CB00) and the filing at 0x47D073 does not link it again,
  so `OffMapAircraft` never reaches a mounted extension and the new blast pass cannot hit it twice
  (124 r1).
- **checked** also: 96 (every writer and reader of `ActualUnitLimit`), 99, 109 r2, 117, 121, 121 r2,
  116 r2, 120 r2, 123 r1, 123 r2, 122 r2, 124 r1, 125.
- **CURRENT**, fired 12-06..12-23, checked ..12-30.

1.3 **A feature must not reveal what the player cannot currently see.** Occupancy and placement checks
defer to TA's own sight rule (`TestGridSpot` 0x47D2E0, `LosType & 2`) and do not read `FeatureMap`
directly.
- A drawing change counts too: linking a partly submerged unit to a factory above sea level skipped the
  engine's waterline step, so "For an enemy without sonar contact, the pixels stock erases become
  visible" (115 r1, part of blocker 2; fixed in r2 by applying the unit's own erase).
- **BLOCKER**: 65 r3 ("reveals fogged enemy structures and rejects clicks TA itself would accept"),
  115 r1.
- **checked**: 60, 74 ("reveals nothing new"), 102 r1 ("Projectiles in fog are not revealed"), 115 r2,
  115 r3 (the waterline and sonar conditions match the engine's around `0x4596EB`), 122 ("A player's map
  holds only that player's own units, so paths reveal nothing about anyone else"), 122 r2.
- **CURRENT** as a blocker (12-06..12-26). It was checked from 11-29, and ..12-30.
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
- Redoing part of an engine sequence by hand (a unit's type changed in place, a mover rebuilt) makes
  every write the engine's own sequence makes. The engine's create copies type bit 7 (`ZBuffer`) into
  unit+0x114 bit 0 at 0x485ACB..0x485AE1; `ChangeType` did not, so between two forms that differ in
  `ZBuffer` the unit kept the old form's flag (124 r1 nit, "Drawing only"). The pass looks like 125:
  "Destroy, free, then clear the pointer is the order the teardown uses at `0x486DA9`–`0x486DBF`.
  `0x485E50` performs the same mover and heading writes as the blocks at `0x4860C4` and `0x4862D8`",
  with a heading the rebuild overwrites saved and restored, and the inputs the engine routine reads set
  first. So list the engine's create, teardown or setup writes and match each one.
- **BLOCKER**: 64 r2, 85 r1. **nit**: 124 r1. **checked**: 125.
- **CURRENT**, fired 12-05..12-30, checked ..12-30.

1.6 **`EndOfUnitsArray_p` and each player's `UnitsAry_End` are inclusive.** They point at the last
unit: size tables `(End-Begin)/0x118 + 1`, loop `<= end`, bound with `> end`. The evidence is
`0x4855CF lea eax,[ecx+eax*8-0x118]`.
- **BLOCKER**: 57 r1, 14 r2.
- **checked**: 64, 66, 77, 78 r2, 84 r2 (`InitInGameUnitArray` 0x4854A0 sets `End = Begin +
  AllPlayerUnits - 1`), 125 (both ends set for all ten players at `0x4858BD`, `0x4858E0`; "The end is
  inclusive, as the loop treats it").
- **ACTIVE**, fired 11-27..11-28, checked ..12-30.

1.7 **The engine layout your logic depends on must hold in all six exes.** Otherwise the feature is
dead where the byte checks fail, possibly in the mod that asked for it. Accept every layout, check
each premise separately, and fail closed.
- A branch or colour the code assumes from one exe is read from the exe instead. The renderer assumed
  the retail branch at 0x45961A, but Escalation's exe (and the recorder's `Builders` plugin) puts 0 in
  0x45961B (102 r3 nit, fixed in r4 by reading the live byte). TA Zero is the only exe with its own
  nanolathe colours (`A2` at 0x473F3D, `05` at 0x4739D6), so a formula that agrees with ProTA's draws
  one wrong shade there (118 nit, a PR that turns two existing switches on for TA Zero).
- Accepting every layout passes: 0x406FB4 is `jmp` in three exes and `test ch,0x10; je` in the others,
  and `Install()` accepts both and follows whichever is present (110 r1 to r4).
- **BLOCKER**: 62 r1. **nit**: 102 r3, 118. **checked**: 110.
- **ACTIVE**, fired 11-30..12-27. The six-exe comparison is made in every review, and reviews since
  12-23 say when no BTA exe was available ("I had no BTA exe to check", 108, 110, 114, 117; "I had no
  BTA executable", 116 r2). BTA is still one of the seven builds: a claim that covers "every shipped
  unit" while BTA's files were not checked is a nit (116 r2, see 3.2).

1.8 **Replay-only code does nothing in a live game, including a later one in the same process.**
Every piece of module state is reset at the game boundary.
- **BLOCKER**: 45 r1. **checked**: 63 (12-02), 125 (12-30).
- 125 r1, a replay-only fix, shows the full check. A global the engine never clears between games
  (`LOCAL_HUMAN_PLAYER`) is followed into a later replay: the engine zeroes a new unit array for each
  match, so the loop cannot walk an old unit block. The call needs demo playback, an in-game state and
  a funnel packet, so "A live game never reaches it, including one played after a replay in the same
  process", and later packets return at once. The reviewer also places the call in the frame: the
  packet dispatcher at `0x4954C8` runs before the unit pass at `0x4954ED`, so nothing is replaced in
  the middle of that pass.
- **ACTIVE**, fired 11-26, checked ..12-30.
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
- Text handed to an engine routine is measured against that routine's buffer: the "Invalid map" box
  copies 0xFE bytes into 0x100 with no terminator (100 r2), a print limit of 240 sat over a 200-byte
  buffer (100 r7), and a text field copied with no limit needed its own cut (100 r7). Fixed limits are
  checked one by one against the buffers behind each print (100 r3, r4, r7, r8).
- Tables sized from one limit and indexed by another: the recorder source's `UnitsCustomFields` is
  sized from the ini limit while a save's larger limit is applied (96 r3 nit, "worth fixing on the
  recorder side"); a size floor taken from a default when the ini key it stands for has no minimum
  (115 r2).
- A value read back must fit the buffer it was saved from: a full 1024-byte registry value with no NUL
  "loads as 1024 characters and is saved as 1025 bytes", so the next launch falls back to the default
  (119 r2 nit, raised in r1, "Only an already corrupted value gets this long"). The engine's own limit
  is cited where it makes a long input safe: the chat line routine `0x463CA0` copies at most 64 bytes
  and terminates (119 r2).
- Counts written in place are checked against the array and the stored limit: "The count can reach 21
  in an array of 64 and is cut to 20 before it is stored" (121 r2); a pen of at most 342 "fits the
  node's 16-bit field" (122).
- **nit** also: 96 r3, 100 r2, 100 r7, 115 r2, 119 r2. **checked** also: 96 (tdraw's tables sized from
  the unit array), 119 (`Line[99]` in a 100-byte array), 121 r2, 122 ("Block indices are bounds-checked
  on both reads and writes"), 116 r2 (a null surface's row test "can only overcount rows"), 120 r2,
  122 r2, 124 r1 (the receiver checks the size and the fragment count).
- **CURRENT**, fired 12-07..12-29, checked ..12-30.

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
- The degenerate cases of a replaced routine are checked against the engine's: a zero divisor gives
  1000 and `INT_MIN/-1` wraps as the engine's does (89 r3), and the engine-fallback prologue copies
  entry bytes that are whole instructions (89 r4).
- Every path into the engine routine counts. The muzzle-piece fix reached the three launchers that call
  a fire script but not the dropped-weapon launcher 0x49DD60, which calls 0x49C740 without it (110 r2,
  r3; fixed in r4 with two more splices).
- What the replacement returns counts even when declared `void`: the emitter replacements left `eax`
  undefined, and the recorder's `EMIT_SFX` COB extension hands that `eax` to the unit script (102 r1;
  "settled" in r2 with a defined `int`).
- A constant stock uses stays a constant: debris X adds `in.vis.left`, which equals stock's 0x80 only
  while the layout keeps it (102 r2).
- A limit is counted in the engine's unit: the engine counts emitted objects, the replacement counted
  the dots inside them (102 r7 to r9; a blocker in r8, see 1.18).
- A rule taken from one engine routine is checked against every case the engine handles elsewhere: the
  hardware renderer's new Z-mask rule matches the rasteriser `0x4C0B10` within one unit, but the engine
  draws an attached unit into its own buffer and merges it with `0x4B90A0`, which skips key-coloured
  pixels, so in a shared tile "that face overwrites the carrier with alpha 0 and leaves a hole to the
  terrain. The old `discard` matched the engine in this case" (123 r1 nit 1, restated in r2).
- A replacement that keeps the engine's order keeps it for ties: animated faces drawn after every static
  face lose coplanar ties the paint order used to decide (123 r1 nit 2, r2 nit 1).
- **nit**: 56 r3 (an overflow becomes "no path"), 85 r1, 87, 84 r3, 102 r1, 102 r2, 102 r9, 110 r2,
  110 r3, 123 r1, 123 r2. **checked**: 67, 79, 85 r2, 89 r1, 89 r2, 90, 89 r3, 89 r4, 97 (both stock
  functions, point by point), 99 ("the same true/false answer as the engine for every input the engine
  can reach"), 110 r4, 121 (`Straighten`'s costs against the expansion at 0x40DA70), 121 r2 (its turn
  penalties against `0x4FCA10`, its directions against `0x4FD670`, the 75 at `0x40DB16..0x40DB21`), 116
  r2 (an archive search from last to first "keeps the one stock finds"; sprite sequences of 0 and 1
  frames), 122 (with no crowd map, "the search is the same as before"), 120 r2 (the filter follows
  `0x423160`'s rules on the same list), 123 r1 (the hidden-cursor test uses "the same three fields as the
  engine's own early exits in `0x4C67C0`"). **BLOCKER** through 1.18: 102 r2 (debris team colour), 102
  r8.
- **ACTIVE**, fired 11-27..12-29, checked ..12-29.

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
- The repeated trigger can be a peer's message: a backward-jump limit counted per run, not per sender,
  so "a peer that repeats the message can still hold the game nearly still" (107 r1 nit). The author's
  reply, that refusing a restart would let one bad message disable another player's script, was
  accepted, with the rule about who may start scripts left to "its own change" (107 r2).
- **BLOCKER**: 85 r1. **nit**: 107 r1. **checked**: 85 r2.
- **CURRENT**, fired 12-14..12-23.

1.14 **Two paths that must agree treat the input the same way.** A measuring path and its drawing
path skip the same characters: `DrawString` skipped the advance of leading spaces but `Measure` still
counted it, so the Ctrl-F2 backdrop came out wider than its text (88).
- The same between the bounds a renderer measures and the offset it draws with: `PrepareModelCrops`
  measured attached units without `ChildMotionDelta` but `DrawModels` drew them with it (115 r2), and
  between the software and hardware renderers (115 r1: "the two renderers also disagree").
- And between a cache key and what it caches: "The stamp and `Build` use the same conditions to decide
  which faces are packed" (123 r1); a fallback in one has to be made in the other, "so that the mesh is
  still rebuilt when the frame changes" (123 r1 nit 3's fix). Several renderers that must agree are
  checked together: shadow passes "still discard key pixels in the Vulkan shader, the OpenGL shader and
  the CPU path" (123 r1, r2).
- **nit**: 88 r1 ("cosmetic and rare in chat", fix by having `Measure` skip the same blanks), 115 r2.
  **checked**: 88 r2 (both subtract the first glyph's ink offset, "so the measured width ends exactly
  where the pen ends"), 123 r1, 123 r2.
- **CURRENT**, fired 12-15..12-26, checked ..12-29.
- **[U]**.

1.15 **A name or key your feature marks must not be shared with another loader.** Before keying state
by a name the engine or the recorder also resolves, check who else goes through the same entry point.
- 89 r4: a per-type "script refused" mark is set and cleared in `ReadScript()` by `TypeOf()` on the
  script's base name, but the recorder's MapExtensions loads `<map>.cob` through the same 0x4B2450
  (`src/Recorder/plugins/MapExtensions.pas:122`). A map named after a unit type then either clears the
  mark of a type whose own script was refused — the unit builds with no COB object and crashes at its
  first weapon start or its death — or disables that unrelated type. Fix: apply the mark only to paths
  under `scripts\`.
- It stayed a nit: both cases need a map named after a unit, and "every player on this build sees the
  same result" (so no desync, see 7.5).
- The nit arrived on the *fix* for an earlier nit (8.3's `s_disabled`); each round re-sweeps what the
  round changed.
- Fixed in 89 r5 by `InScripts()`: only a path under `scripts\` or `scripts-<language>\`, which is how
  the engine's 0x4290F0 builds every unit script path, maps to a type.
- A related case is an identity key two modules share: one static model used for every remote
  transport (102 r10, see 1.17).
- **nit**: 89 r4. **checked**: 89 r5.
- **CURRENT**, 12-18..12-19.
- **[U]**.

1.16 **When a change makes an object optional, every reader tests it and the objects that must come
and go together still do.** Then show that nothing which worked at the base is lost.
- 92: the four interface modules are gated on one flag computed after the non-3.1 test, so they are
  "always built or skipped together", and the code that assumes one exists whenever another does
  (`maprect.cpp:131/160`, `tahook.cpp:1942`) still holds.
- Every reader of each cleared pointer is listed and NULL-tested (`LocalShare->TAHook` in six files,
  `MapRect`, `DDrawSurfClass`), pointers with no readers are named as having none, and an unchecked
  dereference is excused only because nothing constructs its class.
- Nothing is lost: at the base the removed early returns came before any registration, hook install or
  member setup, so under `ehaOff=1` those modules "were unregistered, had no hooks and could not work".
- A destructor that clears a pointer is checked against the object's lifetime (`Release` always ends in
  `delete this`, so clearing cannot hide a live surface).
- **checked**: 92.
- **CURRENT**, 12-18.
- **[U]**.

1.17 **A change must not break another TADR module.** The reviewer lists the tree's own modules that
read, correct or patch the memory, record or engine path the change moves, replaces or skips, and
follows each one through.
- 100 r1: GuiGuard shifted every new menu's panel record one record later, so `GUIMEMSTRUCT.GUIName`
  at +0x41 read `""`. The engine and most of tdraw go through `ControlsAry`, but
  `ChatLayout::ChatPromptOpen` reads +0x41 directly, so chat scrollback never armed: "An existing feature
  stops working in all seven builds". A second reader, `GuiMouseWheel`, was weakened. Fixed by writing
  the name to both places (100 r2).
- 102 r2: `RepairHealthSync` corrects a remote nanoframe's progress only while the engine's nanoframe
  routine runs; the GPU path captured the unit earlier and skipped the stock blit, so the synced drawing
  was lost. Fixed by a read-only accessor with the same conditions (102 r3).
- 102 r10: `TransportAnimations` draws every remote transport with a received pose through one static
  model, and the renderer keyed a unit by its `Object3do` address, so two such transports shared one
  identity and all but the last drawn vanished. The review lists every structure that used the same
  key and says "They all need to agree" (see also 1.15).
- Smaller cases are nits: the crash report's `Unit=` line expects one return address that a second
  install path changed (102 r6); a check that is safe only because `TABugFix` patches the stock handler
  must name that patch or refuse the case itself (107 r2, see 9.2); `UnitIdentity`'s "only three
  callers" comment and log breadcrumb miss a new caller (103 r1); `LimitCrack`'s `SfxLimit` is patched
  inside emitters the PR replaces (102 r7, see 4.12).
- Checked as a section of its own in 116 r1 ("**TADR's own readers.**") and in every round of 96 and
  100 ("Code in the tree that reads the limit fields").
- Since 12-28 the readers checked include the tree's settings and guards a change leans on: TADR
  surfaces that set `Height` by hand (116 r2); "No other code under `src` reads" the macro value, and the
  engine's command splitter that overflows on a long `+` line is safe "while that guard is installed",
  because `AiProfileGuard` replaces it and its switch is 1 in all seven configurations (119 r2);
  `ChallengeResponse`'s feature hash, which does not include the widened name (120 r2); `mouse_lock`
  hiding the pointer again (123 r1). On 12-30: `Pathfinder.cpp`'s `JobCourseStands` requires the local
  ground vtable, so a job for a replaced course is rejected (125); `+units` and AutoTeam share the hook
  at 0x4195DD "safely: the hook library relocates the first jump" (124 r1); Escalation's other enabled
  patches against a renderer newly on for it (123 r3).
- **BLOCKER**: 100 r1, 102 r2, 102 r10. **nit**: 102 r6, 102 r7, 103 r1, 107 r2. **checked**: 96 r5,
  100 r2, 102 r3, 102 r11, 116 r1, 116 r2, 119 r2, 120 r2, 123 r1, 123 r3, 124 r1, 125.
- **CURRENT**, fired 12-21..12-25, checked ..12-30.
- **[U]**.

1.18 **A display-only change must draw what stock draws in ordinary play.** Display-only no longer
means nit-only: a wrong picture in an ordinary game blocks, even with no effect on the simulation.
- Blockers, each with a "Failure:" in an ordinary game: remote construction drawn at the stale stock
  progress, and flying debris showing one logo frame for every player (102 r2); nanolathe spray cut to
  a tenth of what `SfxLimit` allows, "display-only, but it is visible in ordinary large games and the
  description doesn't mention it" (102 r8); remote transports hiding each other (102 r10); and in one
  review, frozen baked-in legs on a unit that leaves a factory, a lost waterline, and lost motion
  smoothing (115 r1).
- The fixes are checked against the engine routine that draws the stock picture (`TimeVisible = 0` so
  0x458810 rebuilds the image, 115 r2; the logo frame from 0x421328..0x42134E, 102 r3).
- What stays a nit: a fault on a path ordinary content does not reach ("I don't know of a ProTA unit
  that does this, so I'm not blocking on it", back faces, 102 r5); one palette index off with a shade
  stock already draws (118); a stale cached colour for about 2 s after a capture (101); a label cut to
  six characters (119, restated in 119 r2); extreme frames or unusual ini values (102 r5, r6, 115 r2).
- The latest reviews keep a fault a nit when it is brief, unshown on shipped content or a fall back to
  the stock software path: a key-coloured face on an attached unit that would hole its carrier, "I did
  not establish whether any shipped transportable unit has such a face, and the effect is visual only";
  coplanar ties lost by animated faces; a unit whose animation does not fit the atlas drawn in software
  (123 r1, all three restated in r2, "the remaining points are cosmetic"); a tree or tall wreck drawn
  under a unit leaving a factory, "display only and lasts while the unit overlaps the factory" (115 r3).
  Each nit still names the engine routine that draws the stock picture. 123 r3 restates the last open
  one (animated faces drawn after a mesh's static faces, so a coplanar static face that comes later
  loses) as "cosmetic, and you have already chosen to leave it", and approves. A flag a type change
  leaves stale that only changes drawing is a nit too (124 r1, see 1.5).
- A disclosed difference is enough for a nit to close: "a sentence in the description would be
  enough" (102 r9).
- **BLOCKER**: 102 r2, 102 r8, 102 r10, 115 r1. **nit**: 101, 102 r5, 102 r6, 102 r9, 115 r1, 115 r2,
  118, 119, 119 r2, 123 r1, 123 r2, 115 r3, 123 r3, 124 r1. **checked**: 102 r3, 115 r2, 120, 120 r2 ("Remnants are
  therefore excluded by index"), 115 r3, 123 r2 (the idle-frame skip: "surface, palette, clear, viewport
  and filter changes all force a redraw"), 123 r3 (the cloak draw matches 0x459200 with and without
  depth).
- **CURRENT**, fired 12-21..12-30.
- **[U]**. It supersedes, for ordinary play, the earlier pattern that display glitches are nits (see
  *How it approves*).

1.19 **A guard changes nothing the engine could handle.** A hardening change refuses or mends only
input the engine could not finish, cuts only above the engine's real limit, and gives the engine's
own result for everything else, including at the boundary.
- A weapon section name of exactly 32 characters with no `name=` worked in stock, because its
  terminator lands on the empty description; the guard cut it to 31 and the lookup failed, while "A
  player on the previous release still finds it" (100 r3 nit, fixed in r4 by cutting only above 32).
- A mend counted as harmless can still reach the simulation: rewriting a root piece's selection face
  changes the ground fit at 0x48A490, so the description's "one change reaches the simulation" needs
  checking against the shipped models (116 r1 nit and *Not settled*).
- A refusal on a path that runs mid-game ends the player's game while previous-release peers carry on;
  worth a sentence in the module's header (97 r1, a swap map refused by `TntGuard`).
- How many types are kept must not hang on a player's ini key without a visible message (100 r3, the
  `UnitType` key; done in r4 with a log line naming the key).
- The proof is stated in *Verified* in the same words each round: "healthy files take the same path as
  before", "the new check therefore refuses no map that could have loaded", "for values the engine can
  handle they give the engine's own result" (100 r2 to r8). A guard's mark is limited to "what actually
  crashes" (100 r1 nit; the author's proof that no such unit could be made was accepted in r2).
- A claim of coverage is held to the class it names: a stock overflow of the same kind, not listed
  under *Not covered*, is a nit (100 r7, the restriction screen's text block).
- The same mend stays open in 116 r2 for the one build not checked: six games were run through the
  offline test, BTA's models were not, so "If a BTA unit has such a root, it could stand or tilt
  differently from the previous release, without a switch" (nit and *Not settled*, see 3.2 and 11.5).
  The test added for it in r2 reads the root's selection and corners "the way `0x48A490` does".
- **nit**: 97 r1, 100 r1, 100 r3, 100 r7, 116 r1, 116 r2. **checked**: 100 r2 to r8, 107 r1 to r3 (see
  7.8), 116 r1, 116 r2.
- **CURRENT**, fired 12-19..12-28.
- **[U]**. It is also the reason no switch is asked for (5.1).

### 2. Engine structures: no raw offsets where `tamem.h` has, or should have, a type

This was a blocker from the first day and is stricter now. It fired as a blocker in 12 PRs (13 rounds,
7 of them in December, the latest 124 r1 on 12-30) and as a nit in 8 more. From 12-19 it is one of
the main blocker classes, with §1 and §5, and with §8 it is the latest (124 r1).

**Two lessons a pre-push check missed (122, 124).** A pre-push reviewer using this file let both of
these through. They hold for every rule of this section.

1. **Every raw offset in the diff is the PR's own, moved code included.** The reviewer raises each
   one, and the only question is how hard:
   - **nit when the PR only moves it** from older code. 122 r1 (12-28): `GroundCourse()` read the
     mover's class through `MOVER_CLASS` and its course at offset 0, "moved from the old
     `WantingCourse()`, so the change doesn't introduce them and nothing fails. Since the helper is now
     shared, it would be a good place to use `u->Mover->MovementClass` and `u->Mover->MoveCourse`". The
     author fixed it, and 122 r2 checked each name against the old constant.
   - **BLOCKER when the PR writes it**, even when it reads the right bytes. 124 r1 (12-30), in a new
     file (`LuaUnits.cpp`) and in lines new to `CobInterpreter.cpp` (neither is on `upstream/master`): `*reinterpret_cast<void**>(draw + 0x10)` is
     `ModelDrawContext::scratch`, whose offset `tamem.h` already asserts (fix: take a
     `ModelDrawContext*` and use `draw->scratch`); `object + 0x1C`, `+ 0x2C` and `+ 0x30`, read through
     a file-word helper, are `Model3DONode::pNameStr`, `pSibling` and `pChild`, which have no assert
     (fix: `offsetof(Model3DONode, ...)` plus new `static_assert`s for the three). "These work today.
     The failure is that a correction to either struct would not reach this code, which is why the
     project requires the fields."
   - What decided it is who wrote the line. Neither case fails at run time, and the presence of an
     assert did not matter: 124 blocked on the asserted field and on the unasserted ones alike.
2. **"No type in `tamem.h`" is a claim to prove by searching `tamem.h`**, by struct name, by field
   offset and in the `static_assert` block, before any exception is used. In 124 both types were
   there; one of them had no assert, which still counts as a type (add the assert, 2.11). And a pointer
   stored in a typed field is that field, even when the object it points to has no type: in 122 the
   course has no type, so offsets *into* the course stay `COURSE_*` constants, but the course pointer
   at mover+0x00 is `UnitMoverStruct::MoveCourse` and must be read as such (122 r1 nit, fixed in r2:
   "`MoveCourse` +0x00, `MovementClass` +0x04, `ClaimStamp` +0x26 and `Flags` +0x2E, each held by a
   `static_assert`"). See 2.8, 2.10 and the exceptions at the end of this section.

2.1 **Every engine structure field or structure global is read through a named `tamem.h` member or
accessor.** Use `COBSciptHandler_Begin` and `COBHandle`, never `*(BYTE**)0x512344 + idx*0x19 + 4`.
- **BLOCKER**: 14, 45, 46, 50, 54, 56, 71 r1, 78 r1, 80 r1, 80 r2, 89 r2, 102 r4, 124 r1. **checked**:
  84, 85 ("The fields come from `tamem.h` ... with offset `static_assert`s"), 90 ("It adds no raw
  structure offsets"), 89 r3 and 89 r4 (every access to the object head goes through `offsetof`
  constants, in both files that read it), 92, 100 r1, 103, 107 r3, 110 r2 and r4, 116, 102 r5, 122 r2.
- 124 r1 (12-30) is the latest blocker: three offsets in code the PR wrote, two types already in
  `tamem.h` (`ModelDrawContext`, `Model3DONode`), "These work today". Title of the blocker: "Raw
  structure offsets where the tree has the type". See the lessons above.
- 102 r4 (12-23), on a 100,000-line PR whose round-3 body had approved: `NativeStockDraws.h`
  read the main struct through `0x00511DE8 + 0x38D77 + layer*16`. It runs only when another module
  declines to install, and "nobody sees a wrong result today, because the numbers match the engine. But
  the `static_assert`s in `tamem.h` don't cover this copy ... Three open PRs edit `tamem.h`." Fix:
  `ParticleLayers[layer]` and its fields; a hard-coded stride and offset become `sizeof` and `offsetof`
  of the existing type. "Earlier rounds missed" it, and it blocked anyway. Code built only for a test
  macro may keep the numbers (102 r5).
- Since 12-25 the body may carry a `### Raw offsets` section that names where the remaining ones are
  and why no type is asked for ("The first four have no usable type in the tree, so I don't ask for a
  change", 110 r2; 110 r4).
- Raw reads the change only moves are a nit, not a blocker: "These reads are moved from the old
  `WantingCourse()`, so the change doesn't introduce them and nothing fails" (122, see 2.8). Raw reads
  the change writes are a blocker even when correct (124 r1). Both are raised.
- **ACTIVE**, fired 11-26..12-30, checked ..12-30.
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
  (`data3[4]` split into `LeashOriginX/Z` "without changing the layout"), 89 r3 (the accepted fix:
  `Rate` at +0x04, `File` at +0x08, `Animation` at +0x14, `Animating` at +0x18, +0x00 and +0x0C left
  generic, a `static_assert` on each, the module's five constants rewritten as `offsetof`, and one more
  assert that the head ends where the records begin), 96 and 97 (the same `data_33_pre` padding split by
  two PRs, both offsets asserted; "whichever PR lands second has to rebase it and keep both
  `static_assert`s", 97), 100, 102 r7.
- **ACTIVE**, fired 11-26..12-17, checked ..12-26.
- **[C]**.

2.3 **Where your reading disagrees with `tamem.h`, correct `tamem.h`.** Fix the type or the offset and
add an assert. Examples: `itemheight` was `int` where the engine writes a word (46); GUI `text` is at
0xB6, not 0xF6, and `maxchars` is a word (80).
- A wrong comment in `tamem.h` counts the same: the row flags were tied to attribs bit 0x800, which the
  engine never tests for them (104 r1 nit, with the tool's own reader; fixed in r2).
- **BLOCKER**, as part of 2.1: 46, 80 r2. **nit**: 104 r1.
- **ACTIVE**, 11-26..12-22.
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
- Where `tamem.h` has no type, the raw read is accepted, and a small struct is suggested as a nit
  (102 r1: the flying-debris piece state, "acceptable, but a small struct with `static_assert`s would
  match the rest of the change").
- **nit**: 69, 77 r1, 102 r1. **checked**: 90 (a new head-only `CobScriptObject` with a `static_assert`
  at +0x10), 89 r3 (the head extended to +0x18, the records, count and model left as the module's own
  constants "as agreed"), 102 r5 (`SmokeGraphics` used for a stride and an offset).
- **CURRENT**, fired 12-05..12-21, checked ..12-23.
- **[U]**.

2.6 **No second partial type for an engine object `tamem.h` already models.**
- **nit**: 77 r3 ("two partial types for one object will drift"). **checked**: 77 r4 (fixed by typing
  `PrimitiveInfo` as `Model3DONode*`).
- **CURRENT**, fired 12-08, checked ..12-14.
- **[U]**.

2.7 **Use the enums and flag names in `tamem.h`, not local constants.** Examples:
`UnitSelected_State`, `UNITINFOMASK_0::canfly`. A missing bit gets named there or gets a sourced
comment.
- A local constant that is simply wrong is the plain case: `kUnitTypeBuilderBit` was `0x4`, but
  `builder` is `0x40` in `tamem.h` and the FBI reader stores it there (115 r1: "Use the enum name"; the
  test had the same mistake).
- **nit**: 71 r1, 78 r1, 71 r3, 115 r1. **checked**: 71 r4 (`canfly`, and a new `UNITINFOMASK_1::canload`
  whose name it checks is unused elsewhere), 109 r1 (`Cloak_On` tests bit 13, "which matches
  `cancloak = 0x2000`"), 122 r2 (a literal replaced by its name: "`UnitAlive_State` is the same bit as
  the old literal, `0x10000000`").
- **CURRENT**, fired 12-06..12-26, checked ..12-30.
- **[U]**.

2.8 **A line you touch for another reason should use the typed field.**
- Moving code counts as touching it, and a pre-push check must raise it (lesson 1 above).
  `GroundCourse()` reads the mover's class through `MOVER_CLASS` and its course at offset 0, both moved
  from the old `WantingCourse()`: "Since the helper is now shared, it would be a good place to use
  `u->Mover->MovementClass` and `u->Mover->MoveCourse`" (122 r1). Offsets into an object with no type
  stay ("The course itself has no type in the tree, so the `COURSE_*` constants are fine"), but the
  pointer to that object, stored in a typed field, does not: the course pointer is
  `UnitMoverStruct::MoveCourse` (lesson 2 above).
- The fix is checked name by name against the constants it replaces: "The names used are at the same
  offsets as before: `MoveCourse` +0x00, `MovementClass` +0x04, `ClaimStamp` +0x26 and `Flags` +0x2E,
  each held by a `static_assert`", and the `MOVER_*` constants are gone (122 r2).
- Only moved or touched lines are a nit. The same read written new by the PR is a blocker (2.1, 124 r1).
- **nit**: 72, 82, 122 r1. **checked**: 122 r2.
- **CURRENT**, fired 12-06..12-28, checked ..12-30.
- **[U]**.

2.9 **Rename a generic member once its meaning is known, and check that the old name has no other
users in the tree.**
- That includes files the project does not build: `dddta.cpp` is not in `ddraw.vcxproj`, but its old
  `PrimitiveInfo->Name` "would fail to compile if someone added it back" (77 r4).
- A member removed or folded into a union is checked both ways: that every caller still compiles
  against the new layout (`PrimitiveStruct::Visible.Visible`, used in `dddta.cpp` and
  `TransportAnimations.cpp`, "survives in the anonymous union") and that no code in the tree used the
  names that went away (`Always_0`, `NameArray`, `data2`) (89 r3).
- A retyped member or function is checked against every existing use: `filelen_HPI` and `read_HPI` now
  return `int`, and "No existing caller depended on them being unsigned" (97); `IsGamePaused` as
  `unsigned char` "keeps the existing `if (IsGamePaused)` / `!IsGamePaused` uses equivalent" (103). A
  removed function or file is checked for leftover users ("No code still uses the removed functions",
  109 r2; "With `BMP.h` gone, nothing in the tree refers to it", 116).
- **nit**: 46, 77 r4. **checked** on every split: 59, 60, 63, 69, 70, 72, 73, 77, 80 r3, 89 r3, 97, 101,
  103, 109 r2, 116, 120 (the `sizeof Name` users stay bounded), 120 r2 (the corpse-name log "is bounded
  and now gets the full name").
- **ACTIVE**, fired 11-26..12-14, checked ..12-29.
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
- Before that, search the base's `tamem.h` itself: by struct name, by the offset in its
  `static_assert` block, and by the pointer field that leads to the object. 124 r1 blocked on two
  offsets into types that were already there, one asserted (`ModelDrawContext::scratch`) and one not
  (`Model3DONode`'s name, sibling and child). The exemption covers only offsets *into* an untyped
  object; the field that stores the pointer to it is typed and must be used (122: `COURSE_*` constants
  into the course stay, `UnitMoverStruct::MoveCourse` replaces the read at mover+0x00).
- **BLOCKER**: 89 r2, 124 r1 (types present on the base all along). **nit**: 89 r1 (the same offsets
  while no type existed), 122 r1 (the pointer field). **checked**: 89 r3 (fixed, by moving onto the
  merged type), 89 r4 (re-checked that it "has not come back"), 122 r2.
- **CURRENT**, 12-15..12-30.
- **[U]**. CONTRIBUTING.md's "wherever practical" is read as: practical once the type exists.

2.11 **A new `tamem.h` field is proved from the engine, and a type gets a size assert as well as
offset asserts.**
- The offset is tied to the instruction that writes it: `TAProgramStruct::TAClass_Hwnd` at +0x40 is
  checked against the engine's `mov [esi+0x40],eax` at 0x4B5C17, "right after CreateWindowEx", with a
  `static_assert` on 0x40 (92).
- Size asserts go on the types a split touches (`Object3doStruct` 0x22 and `PrimitiveStruct` 0x36),
  besides an offset `static_assert` on "every new field" (89 r3).
- The same for a split: `SavedGame` at +0x38D6B "is the field the engine loads into `ecx` at
  `0x497AEF`/`0x497B0D`", with its offset asserted (96).
- An existing field the change starts to read is tied to the engine the same way: "+0x192 is
  `lRawSpeed_maxvelocity` in `tamem.h`, and the engine multiplies by that field at `0x43CC76`" (122,
  restated in 122 r2).
- An existing field with no assert, which the change starts to use, gets one: `Model3DONode`'s
  `pNameStr`, `pSibling` and `pChild` sit at 0x1C, 0x2C and 0x30, "Use `offsetof(Model3DONode, ...)`,
  with a `static_assert` for the three, since none of them has one today" (124 r1, part of the §2
  blocker). A missing assert does not make the type absent.
- **BLOCKER**, as part of 2.1: 124 r1. **checked**: 89 r3, 89 r4, 92, 96, 120 (`FeatureDefStruct` keeps
  its 0x100 size, the name and description limits read from `LoadFeature`), 120 r2 (the 0x80 limit
  pushed at `0x422563`), 122, 122 r2 (each mover field "held by a `static_assert`").
- **CURRENT**, 12-18..12-30.
- **[U]**.

**Accepted exceptions** (stated through 12-30):
- stack-frame offsets (`Esp+0x34`, `[esp+0x40]`; restated for the one offset left in a module that
  otherwise moved onto the type, "`Esp + 0x14` in `CreateGate()` ... is a stack-frame offset, which is
  acceptable", 89 r3 and 89 r4);
- structures with no type in `tamem.h` *on the base being reviewed*, such as the pathfinder object and
  the font chain at 0x51FBA4. The COB script block was one until #90 typed its head (2.10);
- the parts of an object a type deliberately leaves out because their offsets move under a recorder
  patch (the COB object's records, count and model, 89 r2);
- offsets inside inline asm when each is tied to its field by a `static_assert`, and offsets in inline
  assembly, stack frames or the TEB generally (100 r1, 103, 116);
- emitted machine code, packet payloads (`0x0D`), and engine objects with "no usable type in the
  tree": DirectPlay and battle-room structures (107 r3), the AI scanner object, the AI object and the
  TDF reader (110 r2, r4);
- file-format positions in headers kept free of engine types so offline tests can build them (116);
- code compiled only for a test macro (`TADR_MODEL_TEST`, 102 r1, r5); a fallback path that ships is
  not test code, and blocks (102 r4);
- addresses in comments;
- flag bits and table sizes (77 r4: "flag bits, not structure offsets");
- an object with no type beside fields that have one: the mover's course, read through `COURSE_*`
  constants, while its class and course pointer must use `UnitMoverStruct` (122 r1, fixed in r2). The
  exception is for offsets *into* the untyped object only. A pointer to it that is stored in a typed
  field is read through that field, because it is the field.

None of these exceptions applies until `tamem.h` has been searched. Before claiming that a structure
has no type, search `tamem.h` by struct name, by the offset in its `static_assert` block and by the
field that holds the pointer, and search its users (`GuiMouseWheel.cpp`, `FactoryControl.cpp`,
`HardCodeFunctions.cpp`). 80 r1 granted this exemption wrongly and withdrew it in r2. 124 r1 blocked on
offsets into `ModelDrawContext` and `Model3DONode`, both in `tamem.h` on the base, after a pre-push
check had let them through; one of them had no `static_assert`, and still counted as typed (2.11).

### 3. The PR description must match what the code does

The reviewer increasingly reads the description as a specification. It fired as a blocker in
December and as a nit in about 25 PRs. Its sections are cited by name: *Known limits* (96 r5),
*Mixed versions* and *Overlap* (100 r4), *Not covered* (100 r7).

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
  "worth one line in `config.h`'s comment" (89 r1). Repeated when the round did not add it, with the
  reason spelled out — the module's own header "explains it well, but `config.h` is where a maintainer
  choosing the switch will look. One line there would do" (89 r3) — and confirmed fixed at
  `config.h:264-266` (89 r4).
- What a player loses or gains is listed: new hotkeys the embedded display core handles and swallows,
  an external `ddraw.dll` or `ddraw.ini` no longer used, a stock draw quirk the replacement fixes
  without saying so (102 r1); the same `ddraw.ini` sentence for the next mod the switch is turned on for
  (118); an existing setting that stops working (`SfxLimit`, 102 r7); a guard's refusal that can now
  end a match (97, in the header).
- A new default must not undo a player's saved choice: "The integrated-GPU default applies only when
  `GpuUnitModels` is missing from the registry" (123 r1); "Saved VSync and Hardware models choices still
  override the new defaults" (123 r2). **checked** only.
- With no switch, the comment is the record: "With no switch to point to, this comment is the only
  record of what the fix can affect, so it is worth correcting" (108 r2).
- Two of 12-19..12-27's blockers end with the same clause, "and the description doesn't mention it"
  (102 r8, 115 r1 blocker 3).
- **nit**: 45, 51, 54, 56, 57, 64, 70, 71, 73, 76, 77, 84 r1, 84 r2, 84 r3, 89 r1, 89 r3, 97, 102 r1,
  102 r7, 102 r9, 108 r1, 108 r2, 118. **checked**: 89 r4, 102 r3 ("The description covers the external
  ddraw.dll, the hotkeys, the Vulkan loading and where settings are saved").
- **ACTIVE**, fired 11-26..12-27. Blocker only from 12-02, so **CURRENT** as a blocker.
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
- An incomplete claim is closed by writing the missing reasoning into the description *and* the
  module's header (89 r3: the deep stack's status word, from 89 r2's nit). A retired switch's
  justification is taken from the description too ("They were speed-only, and the description says
  so", 89 r4). What a tool does to the outside world is checked line by line against its description
  ("The description covers all of this", 91 r1 and r2).
- Since 12-19 most of these nits are about claims, each re-derived:
  - a sizing claim against the engine ("tag-table saturation" when the SFX pool holds 1000 elements,
    101);
  - "every reader of `maxdamage`" against a reader that hashes every type (100 r4);
  - a release note "slightly stronger than the code" (107 r1) or claiming more than was measured, with
    wording suggested (117);
  - timings measured only for three helper threads (114: "a line ... saying one helper was not
    measured would be enough");
  - "There is only one" change reaching the simulation (116 r1);
  - a section describing code that is gone (102 r1: settings saved under other names, an FPS control
    that does nothing; 110 r2, r3: a removed recorder change);
  - a title that claims a class of fault one case of which is not covered (100 r7);
  - "every shipped unit" when one of the seven builds was not checked: `ModelGuard.h:11-12` and
    `docs/engine-map/units.md:874` say no shipped unit's corners change, but "`config_bta.h` is one of
    the seven builds, and the description says BTA's files were not at hand". Fix: run the check over
    BTA's files, or name the six games, as `ModelFile.h:53-59` already does (116 r2). Pre-check any
    "every mod" or "all shipped" claim against all seven configs;
  - a guide's promise of determinism against the bundled runtime: the copies of a unit "do the same
    things in the same order" (`docs/lua-unit-scripts.md:1551`), but LuaJIT's `pairs` order is seeded
    per machine (124 r1, see 8.2). The guide's own true statements are used as evidence the other way:
    "The count is the same on every machine, and the second is not" opens 124 r1's §8 blocker (8.8).
- An argument for an exception is checked like any claim: the case for no switch "rests on two
  statements that the code contradicts" (108 r1, see 5.1).
- The PR's own *Overlap* list is held to the open PRs: it must name #107 and #108 (100 r4, "I compared
  only the lists of files, not their patch sites").
- **BLOCKER**: 71 r1. **nit**: 63, 70, 71 r3, 77 r2, 71 r4, 84 r2, 89 r1, 89 r2, 100 r4, 100 r7, 101,
  102 r1, 107 r1, 108 r1, 110 r2, 110 r3, 114, 116 r1, 117, 116 r2, 124 r1. **checked**: 89 r3, 89 r4, 91, 92,
  100 r5, 107 r2 ("The description now says what the code does"), 110 r4, 116 r2 (r1's "only one"
  claim: "The description and `ModelGuard.h` now list it as a second change that reaches the
  simulation").
- **CURRENT** as a blocker (12-06). Nits from 12-02 to 12-30.
- **[U]**.

3.3 **Player-facing notes mention modder- and player-visible effects** (a COB `SET_UNITINFO`
interaction, newly refused Shift-queues).
- **nit**: 57, 63, 70.
- **ACTIVE**, 11-27..12-06.
- **[C]** in part.

3.4 **Evidence is not requested.** No review asks for a build log or a played game, and only one asks
for a test run, where the reviewer had no data (116 r2; that part is retired, below). The
reviewer re-derives every claim from the disassembly of the shipped exes. When the description quotes
a measurement, the reviewer cites it (56: "the check build counted 0 overflows").
- 85 claimed "native unit tests" of all nine standing-order combinations; neither round mentions them,
  and r1 blocked on an interaction across engine ticks, traced in the disassembly.
- A bug fix's premise is re-derived too: "The bug is real" opens 90's *Verified*, with the allocation
  and the clear that misses it traced in the engine. 125 opens with *The cause*: "the cause is what the
  binary shows", traced from the course class chosen at `0x43DC00` to the remote vtable's reader that a
  local mover leaves "at the wrong bit".
- Consistent with CONTRIBUTING.md since 11-25, when the "Play it" requirement was dropped.
- A premise about what an engine block does is re-derived by reading that block: restoring one byte
  "therefore only affects drawing", because the block it skips reads `TAdynmem`, writes only its own
  stack and calls the rectangle draw (92).
- Engine addresses quoted outside code are checked too. 91 r1 and r2 disassembled prota's `TotalA.exe`
  to confirm four addresses this checklist cites (`0x4855CF`, `0x4B08D7`, `0x48CF30`, `0x47D2E0`), and
  r2 also checked a rule here against `CONTRIBUTING.md:13-17`. A wrong address in a document is a
  finding like any other.
- An offline test the PR adds is never asked to pass: in 89 r4 the test runner appears only under what
  it writes (11.6).
- Since 12-24 *Verified* often says how it was done: "By reading the code and the stock executable's
  disassembly, not by running the game" (100 r5 to r8), "I ran nothing, and I did not check the
  measurements in the description" (121), "Tool scripts (read, not run)" (104). What was not checked
  is listed as such: a fingerprint not recomputed, a missing BTA exe, a shipped-DLL claim (107, 108,
  110 r1, 115).
- Tests are suggested, still never required. A test that asserts the wrong behaviour is named with the
  fix (115 r1: "Test 1 asserts the opposite ... and needs changing too"); a test that cannot catch the
  nit gets a suggested comparison (116 r1); a route the tests miss "would be useful" to cover (109 r1);
  a changed test is checked against the new code (98).
- Where the review cannot read everything, the author's testing becomes the maintainer's basis for the
  rest: "What remains for the maintainer is whether to accept the unread code on the strength of the
  author's testing" (102 r4 to r10, see 11.5).
- Engine-map notes a PR adds are spot-checked against the exe, a few per round, and the rest are named
  as unchecked (95, 104 r1 to r3, 121).
- **RETIRED in part (12-28): "No review asks for ... a test run."** 116 r2 asks for one: "Please run
  `model_file_test --files` over BTA's models, or name the six games in these two places as well", and
  its *Not settled* says the run "would settle it, or the maintainer can accept the risk". The request
  comes only where the reviewer lacks the data ("I have no model files"), names the PR's own offline
  test, and offers narrowing the claim instead. Everything the binaries can settle is still re-derived,
  and results are still the author's: "I read the test but did not run it, so the figures for shipped
  models are yours" (116 r2). No review asks for a build log or a played game.
- What was not done is said each time: "I ran nothing, and I did not check the measurements in the
  description" (121 r2); "Not recomputed: the fingerprint value" (122); "By reading the code (I did not
  build or run it)" (119 r2); "I compared it by reading, not by recompiling" (123 r2, 123 r3); "I did
  not run the tests or read any game's files" (116 r2); "Not verified: the vendored LuaJIT was not
  compared with the upstream commit its README names", with what was searched instead (124 r1, held in
  *Not settled*, 11.10). Engine-map text a PR corrects is checked (121 r2: "The
  corrected text on `0x44F347..0x44F3D4` is right").
- So write engine claims with addresses, because each one will be checked.

### 4. Patching the engine: bytes, boundaries, neighbours

These are **checked** in every hooking review through 12-30 (77 r4, 71 r4, 84, 85, 87, 88, 89 r1 to
r5, 90, 92, 96, 97, 99, 100, 102, 103, 106 to 110, 115, 116, 118, 120 to 125). A failure here has only
blocked through 1.7. Since 12-19 its nits are mostly about other patchers (4.7, 4.12).

4.1 **Check the bytes before patching, log and disable on a mismatch, read the splice back, and
restore it in `Shutdown`.**
- A whole replaced function is fingerprinted whole: checking only 8 bytes of 0x49BE60 misses the
  recorder's splice at 0x49C39E inside it, and `FunctionPatch.h` describes `stock` as the whole function
  so that a function carrying another patch is left alone (102 r2 nit).
- The restore in `Shutdown` must not write over a patch that arrived later (96, see 4.7).
- **nit**: 14, 45 r2, 70, 102 r2. **checked** ..12-27 ("The module logs and disables itself if either
  byte check fails", 85; 90: "compares both byte ranges before writing, reads the call back after
  writing, ... restores the original bytes on shutdown"; 89 r4: `Install()` "compares every entry,
  fingerprint, redirected call and the create before writing anything, and removes everything if any
  site fails"; 97, 99, 110: "compares every site first, and writes all of them or none").
- **ACTIVE**, fired 11-26..12-22, checked ..12-27.
- **[C]**.

4.2 **Compare the bytes in all six shipped exes** (escalation, mayhem, ota, prota, tazero, twilight),
plus tdraw's version signature `00 55 E8`. A redirected call is also decoded in each exe to the target
the code expects (89 r2, 89 r3, six redirects listed with their targets). Even a one-byte change gets
it: 92 reads `85 C0 0F 84 1D 01 00 00` at 0x469E0B and the 3.1 signature at 0x4AD494 in all six.
- So does a change with no new site: the bytes of the sites an existing module relies on are compared
  again (106, 117, 121), and for a PR that turns existing switches on for another mod, that mod's exe is
  compared range by range with the one the code was written for (118: "TA Zero equals ProTA except for
  the colour count at `0x4739D6`"). Since 12-28 the engine routines a change only reads are compared too:
  the step `0x44F1A0` "the 0xB9 bytes are identical in all six exes" and set path `0x44F080` (122, which
  "adds no patch"); the start of `0x421F20` up to the count check (120 r2); the tables `0x4FCA10` and
  `0x4FD670` (121 r2). On 12-30 that covers the engine functions a change only calls ("Their code is the
  same in all six executables I compared", 125), the call bytes at four sites (124 r1), the direction
  tables at `0x4FD670`/`0x4FD678` (122 r2), and the cursor and drawing entries sampled (123 r3).
- **ACTIVE**, checked ..12-30 (121 r2, 116 r2, 122, 123 r1, 115 r3, 120 r2, 123 r2, 122 r2, 124 r1,
  125, 123 r3).
- **[U]** in this form.

4.3 **Every splice starts and ends on an instruction boundary, and nothing branches into its
interior.** Byte-scan false hits are decoded and dismissed. A replacement instruction keeps the stock
boundaries and the same rel32 target (87). An entry patched for a fallback prologue has whole
instructions in its first five bytes (89 r1, restated for all five entries in 89 r3 and again in
89 r4; "Nothing branches into 0x485FA1..0x485FA9"). The hook library's own length decoder is checked to
read the instruction the same way ("returns 5 bytes for `0x46D7CF` and 7 for `0x4973B5`", 107 r3). A
range read whole ends on its `ret` (122: "the range ends on the `ret` at `0x44F258`"). The branches
that reach a site land on its first byte (124 r1: 0x49A664 and 0x47CD31).
- **ACTIVE**, checked ..12-30 (116 r2, 115 r3, 122, 122 r2, 124 r1).
- **[U]**.

4.4 **Redirects and early returns match the stack depth and the `ret N` of the target.** Registers
and flags must be live as the continuation expects, and the hook must read the registers live at its
site. A register the patch clobbers must be dead on every exit, each exit listed (87: "EAX is dead on
every exit"). Branches that change the register the hook reads are traced (85 r2: the off-map branch
that changes `esi`). A PR that only edits an existing hook's body gets its splice and stack cleanup
re-checked as unchanged (88 r1, 88 r2: the 6-argument `__stdcall` cleanup `Esp + 4 + 0x18` at
0x4A50E0). A wrapper replacing a `thiscall` matches its stack argument count and `ret N` and touches
only what the continuation reloads (89 r1; 90: `__fastcall(object, edx unused, file)` pops 4 like the
engine's `ret 4`, and the caller after it uses only callee-saved registers). A patch that reads an
argument off the stack has the frame counted push by push, and the matching epilogue found: five
pushes before the 10-byte test put the return address at `Esp+0x14`, and 0x4861BD pops the same five
and does `ret 0x20` (89 r3, 89 r4). Skipped calls are matched to the callee's `ret N` one by one (102
r2: six emitters; 115 r1: `0x4B90A0` ends in `ret 0x14`, so `Esp + 0x14`, restated in 115 r3). A
stub replacing a callee pops what the callers leave: `0x4B7F90` "takes four stack arguments and its
callers do no cleanup, so the new stub's `ret 16` is correct", and the return address it filters on is
read "at the right stack offset" (123 r1, r2, r3); "the stub's pops and `ret 8` match the stock exit"
(116 r2). Calls into the engine get the same check: `0x43DD10` "takes the mover in `ecx`, has no stack
arguments", `0x485E50` "ends in `ret 4`, and `0x4B4F20` is cdecl. The declared conventions match"
(125); the signatures declared for eight engine functions "match the code" (124 r1).
- **ACTIVE**, checked ..12-30.
- **[U]**.

4.5 **Check nearby patches in tdraw *and* in the recorder's Delphi sources**, roughly 256 to 512
bytes around each site. A recorder splice is 5 bytes plus its `extra` argument. Note recorder hooks
that are commented out (89 r1: TAExceptionsLog's three). Sites of other open PRs count too (85
against #84's 0x406381/0x40FD29), and so do modules merged since the PR's base (89 r2: CobStatics,
"new on this base"). The nearest neighbour is named with the byte it ends on even when it does not
overlap (92: "TABugFix at 0x469DF6 (5 bytes, ends at 0x469DFB)"), and a full list of the neighbouring
tdraw and recorder modules is given with what each writes (89 r3, 89 r4).
- Since 12-22 the shipped recorder binaries are searched too, not only the sources: "I searched six of
  the seven packaged recorder DLLs ... for 0x49C39E, 0x45961B, 0x458E18, 0x420BA2 and 0x420C47. None
  of the seven contains any of them. As a control, the ProTA DLL does contain 0x458E5F" (102 r3). The
  `src/Recorder416` plugins count, and are cleared by showing that the build script leaves their
  registration out and that no shipped DLL carries their text (110 r3).
- Neighbours a review finds commented out are named as such (97: TABugFix's 0x483A75 hooks, the
  recorder's MinimapExpand in `Plugins.pas`).
- Still in every hooking review to 12-29: "the Recorder416 sources have no address there" (122); "No
  other patch in the tree, recorder sources included, overlaps these addresses" (123 r1); "The nearest
  one ends at `0x469AFB`" (115 r3); another module's byte-checked address "is left out of the compared
  ranges" (116 r2, ChallengeResponse's `0x4BB3A7`); "No other tdraw or recorder address lies in the
  newly fingerprinted range" (122 r2); "nothing in the tree patches the three functions it calls" (125);
  a renderer newly on for Escalation against Escalation's other enabled patches (123 r3).
- **ACTIVE**, checked ..12-30.
- **[C]**.

4.6 **When hooks belong together, install or roll back the set together.** A shared hook installs
only if the other module's check passed.
- A module that depends on another's patch refuses to install without it: `FastParticles::Tick` runs
  only from `ParticleWalk`, so if `ParticleWalk` refuses, periodic particles stop after their first
  (102 r1 nit; fixed in r2, "`FastParticles` refuses to install without it").
- Retiring an old fix in the same switch leaves nothing if the new one refuses: "If `Install()`
  refuses, neither the old nor the new fix runs" (103 r1 nit, "theoretical today" because all six exes
  match).
- **nit**: 14 r1, 102 r1, 103 r1. **checked**: 50, 65 r4, 84 r1, 84 r2, 84 r3 ("`Install` checks all
  five before hooking any"), 84 r4, 89 r4 (every entry, fingerprint, redirected call and the create
  compared before any write, and "removes everything if any site fails"), 102 r2, 110.
- **ACTIVE**, fired 11-26..12-21, checked ..12-27.
- **[U]**.

4.7 **Byte checks must hold whichever order the patches arrive in.** Where another patcher can rewrite
the same bytes, both orders are worked through, and each must end safely.
- The recorder's MaxScriptSlots writes the size at 0x485D74 and code inside the fingerprinted ranges.
  "Applied before `Install()`, it makes `Install()` refuse. Applied after, `Construct()` sees the size
  change and switches every entry to the engine's code" (89 r4). The ini key that enables it is also
  named in `config.h` (3.1).
- Teardown is one of the orders. If the recorder's `Colors.pas` jmp lands on the same call after tdraw
  installs, `Shutdown()` writing the original rel32 back puts it "behind the recorder's `E9`, so the
  jmp points at the wrong target" (96 r1, r2). Fixed by restoring only if the 5 bytes are still `E8`
  plus this module's rel32, otherwise releasing the hook and leaving the bytes (96 r3, "still fixed" in
  r4 and r5).
- When the other patcher installs matters: tdraw's `Install()` runs from `DllMain`, the recorder source
  installs its plugins later, from the exe entry point (0x4E6FA0). So a check at install time "always
  sees stock bytes"; the fix is to test the bytes at draw time (102 r3 nit, fixed in r4).
- tdraw's own modules have an order too: one module patches bytes inside a range another fingerprints,
  so the fingerprinting one installs first, with a comment beside `Install()` for whoever merges second
  (107 r1 nit with #100; done in r2; checked in 100 r5 to r8: "DataGuard goes in before
  PlayerInfoGuard").
- **nit**: 56 r1 (do the byte checks at static-init time, independent of install order; the author's
  answer was accepted in 56 r3), 96 r1, 96 r2, 102 r3, 107 r1. **checked**: 89 r4, 96 r3 to r5, 100 r5
  to r8, 107 r2, r3.
- **ACTIVE**, fired 11-27..12-23, checked ..12-26.
- **[U]**.

4.8 **No Windows 8+ imports.** Each new import is listed with its minimum OS.
- **ACTIVE**, checked ..12-23 (71 r4: "the only Windows call added is `GetKeyState`"; 88: "The new
  imports are all available on Windows 2000"; 89 r1; 89 r3: the new code "adds no Windows 8+ imports";
  102 r1: "Vulkan, DWM and D3DKMT functions are all resolved with `GetProcAddress`, and no
  `vulkan-1.lib` is linked"; 107: one new call, `GetFileAttributesExA`).
- **[C]**.

4.9 **Keep each file's line endings.** A new file is checked against `.gitattributes` as well, so that
its style is the one the rules there will keep.
- **ACTIVE**, checked ..12-29 (71 r4, 84 r1, 87, 88: CRLF kept in `ddraw.rc` and `resource.h`; 89 r2
  and 89 r3: CRLF in `tamem.h`, `ddraw.cpp` and `ddraw.vcxproj`; 90: LF kept; 92: "each changed file
  keeps its original style"; 91: `README.md` and every new file LF, and "none of them is covered by
  `.gitattributes`' `-text` rules"; then 93, 94, 99 (CRLF in `ddraw.cpp`, LF in a new file), 100, 101,
  103, 120 to 12-27, 120 r2 on 12-29; 95 checks that a `.gitattributes` addition leaves the line-ending
  rules alone).
- **[C]**.

4.10 **The module's `Install()` line in `ddraw.cpp` names every site it splices.** A later
conflict search reads that comment: "Someone checking later for conflicts near those addresses won't
find this module". When a round adds splices, the comment gets them.
- It must not list more either: `ddraw.cpp:349` named 0x473B1D and 0x473B22, which are only
  byte-checked, never hooked. "People use these comments to find address conflicts, so please correct
  the list and drop the dead block" (102 r7; fixed in r8).
- **nit**: 84 r2 (two new splices, 0x489DBA and 0x487212, missing from the comment), 102 r7.
  **checked**: 84 r3 ("now lists all five sites and their neighbours"), 102 r8.
- **CURRENT**, fired 12-15..12-24, checked ..12-25.
- **[U]**. CONTRIBUTING.md asks only that the description say which nearby patches were checked.

4.11 **A new resource ID is unused elsewhere in `resource.h`.**
- **checked**: 88 r2 ("Resource ID 20 is unused elsewhere").
- **CURRENT**, 12-16.
- **[U]**. The resource counterpart of 7.2.

4.12 **A replacement keeps what other patches write inside the code it replaces.** When a whole
engine function or loop is replaced, the operands and bytes that tdraw modules or the recorder patch
inside it stop working unless the replacement reads them.
- The recorder's `Colors` plugin rewrites nanolathe colour operands at 0x473F3D, 0x4739D6 and
  0x458E5F..0x458E88; hard-coding the stock colours would lose those settings. "Reading the operand
  bytes would keep them" (102 r2 nit; fixed in r3 by testing the opcodes, then reading the operands).
- `LimitCrack` writes `SfxLimit` over the per-layer limits inside the stock emitters; replacing the
  emitters at their first instruction meant "the patched limits are never reached" (102 r7 nit). The
  first fix read the setting but divided it by 10, which blocked as a display regression (102 r8, see
  1.18); `min(sfxLimit, 16384)` was accepted (102 r9).
- The recorder's flame-stream patch at 0x49C39E, `ExplosionsGameUIExpand` at 0x420BA2/0x420C47, the
  `Builders` byte at 0x45961B and the build-spot ghosts at 0x458E18 (102 r3 nits, "None of these
  affects a build shipped today"; fixed in r4 by checks at draw time, see 4.7).
- A replacement shortcut that bypasses another tdraw module's hook is the same case (`TeamColorNanolathe`
  keeps its old emitter hooks if `FastParticles` refuses, 102 r3).
- **nit**: 102 r2, 102 r3, 102 r7. **checked**: 102 r3, 102 r4, 102 r9 ("`LimitCrack` is constructed
  before `FastParticles::Install()` runs. Both therefore use the same `SfxLimit` value").
- **CURRENT**, fired 12-22..12-24, checked ..12-25.
- **[U]**. CONTRIBUTING.md asks for nearby patches to be checked, not for patches inside replaced code
  to be honoured.

### 5. The form of a switch (`config_*.h`)

Every review still checks this in *Verified*. No review from 11-28 to 12-18 blocked on it; from 12-19
it blocks again (96 r1 to r4, 102 r1, 108 r1), and an automatic note about it can set the state
(5.13).

5.1 **A change that can alter simulation results needs a switch, bug fixes included.** So does a
player feature or assistance.
- **BLOCKER**: 55 r1, 96 r1, 96 r2, 96 r3, 96 r4, 108 r1. **checked** ..12-30.
- **ACTIVE**, fired 11-26..12-23, **CURRENT** again as a blocker.
- The exemption list is read as closed. 96 r4 spells it out from `CONTRIBUTING.md`: display-only
  changes; crash fixes that leave healthy games unchanged; pure refactors; replay-only changes; input
  shortcuts that only reuse the game's existing controls; AI-only changes.
  - "Single-player only" is not on it: a saved skirmish that comes back with different units has
    different results (96 r1 to r4).
  - A crash fix qualifies only if healthy games are unchanged. A part that gives units a non-zero
    `MAX_ID` where the first game of a session got 0 "does not qualify as a crash fix" (96 r1).
  - Writing a simulation field earlier than stock blocks even when no player would notice, because
    scripts and engine code can read it in the gap (108 r1).
- Who can grant an exception: not a thread comment ("A thread comment said this doesn't need a mod gate
  ... A comment on one PR doesn't make one", 96 r2), and a maintainer's comment asking the reviewer to
  drop the request was weighed and the block kept once (96 r4: "If the maintainers want a standing
  exemption for single-player save loading, it belongs in `CONTRIBUTING.md`. Once it is there, this
  blocker goes away without any code change"). The next round approved the same commit because "the
  maintainer has now settled that this change needs none" (96 r5), and 108 r2 approved unchanged code
  because "the maintainer has granted the exception". `CONTRIBUTING.md` was not changed for either.
- The author's offer to add a switch "settles this" too (108 r1). The suggested form is always the
  same: a `*_FIX_ENABLE` name, explicit 0 or 1 in all seven configs, `#error` in `config.h`, the
  include and `Install()`/`Shutdown()` under `#if`, "Which mods get it is decided at merge".
- **[C]**, with its exemptions:
  - display-only and crash fixes (87 r1, 87 r2: the Spacebar bottom-bar throttle "needs no switch";
    88 r1, 88 r2: a chat font acting only under an existing feature's options, "No switch needed";
    92: a crash fix whose only engine write is a display-only byte — "No switch is needed. Nothing in
    the change reaches simulation state", with the proof that the hooks it removes were not installed
    in that configuration at the base either);
  - changes that touch nothing under `src/` at all (91: contributor tooling, "nothing reaches
    `tdraw.dll`, the simulation or recordings");
  - replay-only changes "including one played later in the same process" (63);
  - shortcuts for existing controls (93: a NULL guard that brings back Alt+wheel and X+wheel in OTA,
    "the same rotation the `/` key already performs");
  - AI-only changes;
  - debug-only code compiled out of release (80; 104: `TADR_DEBUG_PIPE`, "which no CI release build
    defines");
  - pure refactors, including speed-ups that give the same answer (98: "a pure performance refactor";
    99 and 101 stay under their existing switch or ini key);
  - guards whose only effect is on input that crashed or read outside a table (100: "The code outside
    the switch only changes cases that crashed or read outside a table"; 107: "No new switch is needed.
    Normal games are unchanged"; 116: a piece index past the end of the array "is a crash or an
    arbitrary value, not a result a healthy game relies on"; see 1.19);
  - changes with no engine address, packet or simulation state (119; 119 r2: "they change no engine
    address, packet or simulation state, so no switch is needed");
  - display fixes beside a gated renderer change: "The remaining window and pointer guards are display
    fixes that need no switch" (123 r1); a bake that "writes only to the megamap's own image" (120 r2).
- A hardening change with no switch is held to "healthy games unchanged" build by build: a BTA unit
  that "could stand or tilt differently from the previous release, without a switch" is the question
  116 r2 leaves for the maintainer (1.19, 11.5).
- An author may still add a switch for a display-only change that would otherwise reach every mod
  (74, nit 12-06, **CURRENT**).

5.2 **Define each new switch explicitly, as 0/1 or a value, in all seven `config_*.h`.**
- **BLOCKER**: 57 r1 (a value macro was defined in one config only).
- A switch the PR retires is gone from every config, from `config.h`'s checks and from the whole tree
  (89 r1, 89 r2: `COB_DISPATCH_TABLE_ENABLE`, "its fallback in `config.h` and its module are gone";
  re-checked in 89 r3 and 89 r4, which also takes the reason for retiring it from the description).
- The "explicitly 0 or 1 in all seven `config_*.h`" line is in the *Verified* list of every gated PR
  (89 r3, 89 r4, and every gated PR to 125: 121 r2, 122, 115 r3, 122 r2, 124 r1 with `LUA_ENABLE` 0 in
  all seven, 125). A switch renamed is checked gone:
  "No reference to `PATHFIND_QUIET_200_ENABLE` remains in the tree" (117). A PR that only sets existing
  switches to 1 for one more mod is checked for both being defined everywhere already (118).
- **ACTIVE**, fired 11-27, checked ..12-30.
- **[C]**. Its extension to value macros is **[U]**.

5.3 **`config.h` only checks a switch with `#error`, and never gives a fallback.**
- That includes derived macros: `config.h` defining `TDRAW_OWNED_DISPLAY` and `TDRAW_NATIVE_VULKAN`
  from `HARDWARE_RENDERER_ENABLE` "may check a switch but must not define one". Fix: test the switch
  itself at every site (about 70) (102 r1; fixed in r2: the names "no longer appear anywhere under
  `src/DDraw`").
- **BLOCKER**: 14 r1, 56 r1, 102 r1.
- **ACTIVE**, fired 11-26..12-21, checked ..12-30 (89 r3, 89 r4: "`config.h` only `#error`s on it";
  every gated PR since; 124 r1: "`config.h` only raises errors").
- **[C]**.

5.4 **Nothing outside the seven configs chooses a switch.** No per-feature header from
`TDRAW_CONFIG_*`, no MSBuild or `-D`/`/p:` override, no `#ifndef` around the define inside a
`config_*.h` (54: "a build could differ from what the header says").
- A second project that builds part of the feature gets the mod's config, not its own defines:
  `CncCore.vcxproj` set `TDRAW_OWNED_BACKEND` and `TDRAW_NATIVE_VULKAN=1` through
  `PreprocessorDefinitions`, so "what the backend compiles depends on the project file". Fix: include
  `config.h` with `$(TDRAW_CONFIG)`, as `ddraw.vcxproj` does (102 r1; "`CncCore.vcxproj` receives only
  `$(TDRAW_CONFIG)`", re-checked through r9). The same is checked for a mod newly given the switch
  (118: "the display core project is passed the same mod define").
- **BLOCKER**: 50, 54, 102 r1.
- **ACTIVE**, fired 11-27..12-21, checked ..12-27.
- **[C]**. The `#ifndef`-inside-config case is **[U]**.

5.5 **Developer or verify macros never reach a shipped config.** Default them to 0 inside their own
`.cpp`.
- **BLOCKER**: 56 r1. **checked**: 56 r3, 67, 89 r1, 89 r2, 89 r3, 89 r4 (`TDRAW_COB_VERIFY` "a
  command-line developer build only", "off in every release configuration"), 102 (`TADR_MODEL_TEST`,
  the developer logging macro), 104 (`TADR_DEBUG_PIPE`), 107 (`TADR_NET_FUZZ`, "which nothing in the
  project files or CI defines"), 121 (`TADR_PIPE_ENGINE_PATHS` read only under `TADR_DEBUG_PIPE`),
  121 r2, 122 (`crowd_paths` "exists only in debug-pipe builds"), 122 r2.
- Such a build must still compile and work: the `TADR_MODEL_TEST` build no longer compiled (102 r3
  nit), and the `TDRAW_PARTICLE_WALK_VERIFY` build stopped ticking the module it checks (102 r5 nit).
  Both fixed the next round.
- **ACTIVE**, fired 11-27..12-23, checked ..12-30.
- **[U]**.

5.6 **At switch 0 the code is base**, compared "line by line" (55 r2). Call sites, includes, `Install`
and `Shutdown` are all inside `#if`, and the module compiles to stubs.
- **BLOCKER**: 55 r1.
- **ACTIVE**, checked ..12-30 (77 r4, 71 r4, 85 r2, 89 r2, 89 r3, 89 r4: `Install` and `Shutdown`
  "under that switch alone" in `ddraw.cpp`; 102 r1: `DisplayFrontend::` falls back to `using ::name`
  at 0; 110: "The edits to shared code outside the switch keep their old behaviour", each file named;
  117, 121; 121 r2: the two pathfinder files "compile to nothing at 0"; 115 r3: "With it off, the
  hardware path gets a zero depth bias and zero child motion"; 125: "With it at 0, the old assignment is
  what compiles").
- A test the switch's other code relies on is kept out of an unrelated switch: "Keep the test outside
  `MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE`, so it does not depend on that switch" (109 r1, checked r2).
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
  `config.h`'s comment (89 r1 nit, repeated 89 r3, fixed 89 r4; see 3.1). Both orders in which that
  key's patch can arrive are also worked through (4.7).
- New presentation-only keys are accepted when read only with the switch on and range-checked (102:
  `[TDrawDisplay]`, `ShadingZeroFallbackLevel`). A behaviour that "no ini key, hotkey or other local
  setting can turn on" is stated for per-type or per-machine rules (106, 114).
- **ACTIVE**, 11-27..12-30 ("No ini keys are added", or the new keys listed, in every review; "There
  is no ini key", 122; "The change adds no ini key", 116 r2; "No ini key is read", 122 r2).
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

5.13 **An automatic note flags any macro named like a switch that is defined outside the configs,
and it sets the state.** A fixed paragraph is put before the verdict: "**Changes needed: switches must
be set in the per-mod config files.** Each mod's `config_<mod>.h` lists what that mod enables, and
nothing else may choose." It lists the file and line, and in some rounds adds that the name "is not
defined in" each of the seven configs.
- It matched `GL_VERTEX_ATTRIB_ARRAY_ENABLED` in the bundled Khronos header `glcorearb.h:696`. The
  review body says from r1 that it is "a Khronos enum constant (0x8622), not a switch. It needs
  nothing", and from r3 that "The automatic note ... is mistaken ... Leave it alone".
- The state follows the note, not the body: 102 r3, r5, r6, r7, r9 and r11 are CHANGES_REQUESTED with
  a body that begins "Approving" or finds no blocker. 102 r10, which had a real blocker, was the only
  round from r2 on without the note.
- The match is on the name, a `*_ENABLE`-style macro defined outside `config_*.h`, whatever the file
  is. No other PR in the set drew the note.
- **BLOCKER** in effect (state): 102 r2 to r9, r11, fired 12-22..12-26.
- **CURRENT**.
- **[U]**. CONTRIBUTING.md says switches are set in the configs; it says nothing about third-party
  names.

### 6. Other open PRs

6.1 **Name every overlap with an open PR.** Shared files, renamed shared members, shared hook sites
or gestures, and chat-hijack IDs. Say which side must re-check after merging second.
- **nit** in about 46 PRs, the latest 121 (12-27), 123 r1 and r2 and 115 r3 (12-29). 84 r2: #84 and
  #85 both enter guard retaliation, "Whichever PR merges second should be checked against the other";
  84 r3 accepted the author's reply that they do not overlap, with #85 merged by then. 90: #89 adds the
  same `static_assert`, so "Whichever merges second should drop the duplicate assert".
- A comment naming a module from another open PR must say it comes from that PR, not describe it as an
  existing neighbour (85 r1 nit, fixed in r2 as "companion PR #84").
- On 12-18 the note is written per PR and per file, and the overlap is judged at line level, not file
  level: #89 and #92 both add a `static_assert` block to `tamem.h`, but "its lines don't overlap the
  one added here at `tamem.h:2225`, so the two can merge in either order" (92). 89 r3 and r4 list #84
  (the same `config_*.h`, `config.h`, `ddraw.cpp` and project files) and #92 (`tamem.h`); 91 r2 lists
  #95 for `README.md`, "which may give a textual conflict but not a functional one".
- From 12-19 it is in nearly every review, and names the shared part: the same `data_33_pre` padding
  in `tamem.h`, "keep both `static_assert`s" (97, 96); `TntGuard.cpp` and `TABugFix.cpp`, `dialog.cpp`
  pages and overlay blits (102 r1); an install order the second to merge must keep (107 r1, see 4.7);
  "None of the pathfinder's own source files is among them" (121). Where it compared only file lists,
  it says so (100 r4). A PR's own *Overlap* section that misses open PRs is a nit (100 r4, see 3.2).
- A generated file both PRs change is not merged by hand: #115 and #123 both change `ModelTile.frag`
  and its compiled `ModelTile.frag.spv.h`, so "Whichever merges second must regenerate the SPIR-V from
  the merged shader, not resolve the header by hand" (123 r1, r2, as a numbered nit; 115 r3 as a note).
  See 11.9.
- With no shared source file it stays in *Verified*: "None is a pathfinder source file" (121 r2);
  "None of them touches the pathfinder sources" (122); "#123 shares no file" (122 r2). An overlap that
  merged into the branch is closed: "Overlap with #115: resolved, since that PR is merged into this
  branch" (123 r3).
- **ACTIVE**, 11-26..12-30.
- Never a blocker. The usual verdict is "textual conflict, not a functional one".
- **[U]**.

6.2 **Rebase onto a related PR that has merged since your base.** The reviewer cannot sweep its hook
sites otherwise.
- The reviewer judges the rebased head against everything the base now holds: after 89's rebase onto
  #90, the new `CobScriptObject` turned an accepted raw offset into a blocker (2.10), and CobStatics
  joined the neighbouring patches (4.5). Move onto merged types and re-check your sites before the next
  round.
- When a related PR merges during review, the next round asks the author to re-check what it changes
  for this one: "#89 is now merged ... check whether the merged COB interpreter answers `get MAX_ID`
  itself, and from which field" (96 r1, r2; dropped in r3 with the part it concerned). After #107
  merged, its `tests.py` still listed two tests this PR deletes: "please merge master, drop the two
  entries and regenerate `docs/testing.md`" (109 r1, fixed in r2). The *Verified* list of a merged
  round has a "Merge with master" item (100 r5, 102 r10).
- **nit**: 76 r3, 96 r1, 96 r2, 109 r1. **checked**: 89 r2, 100 r5, 102 r10, 109 r2.
- **CURRENT**, fired 12-09..12-24, checked ..12-25.
- **[U]**. The `docs/testing.md` part follows CONTRIBUTING.md's *Tests* section (`1a9bd59`, 12-22).

### 7. Network, packets, recordings, mixed versions

Checked in every review. Never a blocker in this set.

7.1 **New traffic goes in a chat-hijack packet.** The ID is reserved in `ChatHijackIds.h`, the
receiver checks a size byte, and unknown IDs are ignored.
- **checked**: 14, 45, 77, 78, 77 r4 (0x42 and 0x61), 103 (a 65-byte CHAT 0x43 per starting commander;
  what the stock engine, an older tdraw and the recorder each do with it), 110 r1 to r4 (0x33, "an ID
  that was unused before"; a shot that cannot be identified is dropped, never sent as the engine's
  0x0D), 124 r1 (0x44 reserved, "with a size byte and up to four fragments").
- **ACTIVE**, ..12-30.
- **[C]**.

7.2 **The chat-hijack ID must not be claimed by another open PR.**
- **checked**: 14, 45, 62, 64, 77, 78, 89 r2 ("no chat-hijack IDs on either side"), 89 r3, 89 r4
  ("none of these PRs claims a chat-hijack ID"), 91 r1, 89 r5, 103 ("no other open PR claims it"),
  110 r4 ("message ID `0x33` has no other user in the tree").
- **ACTIVE**, ..12-27. Not restated in 77 r4.
- **[U]**.

7.3 **Packet handlers never send, and neither does any engine function they call.** The reviewer
traces the callees.
- **checked**, ..12-30 (77 r4: "No packet handler sends"; 103: the new packet is "sent once from the
  game-tick callback, never from a packet handler", and the engine function it calls on remote units
  "sends nothing"; 110: the handler "sends nothing"; 124 r1: the receiver "does not send").
- **[C]** for handlers. Tracing the callees is **[U]**.

7.4 **The receiver validates the sender**: DPID against the owner slot, spectators, unit bounds and
identity.
- **checked**: 77, 78, 77 r4 (same owner now required on send, receive, record and confirm), 103 (size
  byte, version and the sender's DirectPlay slot), 107 (factory commands: "in a live game only the
  owner's ID is accepted"), 110 (size, play state, target, slot, the unit's own weapon and the weapon
  ID), 124 r1 (size, fragment count, and "that the sender owns the unit"). **nit**: 77 r3 (cargo owned
  by a player other than the carrier's owner).
- **CURRENT**, fired 12-08, checked ..12-30.
- **[U]**.

7.5 **Mixed versions, in both directions.** An old client with a new one, and an old or new viewer
with a new or old recording. No other program needs an update at the same moment.
- **checked** ..12-18 (92: no packets, no ini keys and no `.tad` change, "so mixed versions and
  recordings are unaffected").
- **ACTIVE**.
- **[C]**. **[U]** addition: a simulation-changing switch means every player in that mod needs the
  same build (57, 59, 70, 72, 73, 84 r2, 84 r3, 89 r1, 89 r2, 90, 89 r3, 89 r4). Once that is ruled,
  a residual difference between builds is a nit rather than a blocker, and the next rounds restate it
  in the same words: "Results differ from the previous release only in the cases the description
  lists, so every player needs this build" (89 r3, 89 r4). A difference every player on this build
  sees alike is not a desync either (89 r4, see 1.15).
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
- From 12-21 it can be a section of its own (103: `## Mixed versions and recordings`) or a table of
  recording against viewer, switch on and off (110 r3, r4), with a second table of who reads the new
  bytes (110 r4).
- What a previous-release peer loses is a nit with a suggested way to keep it: new clients stop
  sending the legacy tick-90 assist, so "you could keep sending a slot-0-only version" (103 r1). So is
  a guard that ends one player's match on a file the previous release accepts (97 r1, see 1.19).
- A rule difference between builds with no desync is accepted, with the author's advice to use one
  build "for fairness" (106: "the same kind of rule difference #59 already has"). Local-only work, such
  as each machine pathing its own units, keeps mixed versions in step (114, 117, 121).
- **[U]** additions dated 12-19..12-27: 97, 103, 106, 110 r1 to r4 ("Before a mod turns it on: every
  player needs the same build"), 118.
- Checked in every review to 12-30. Owner-computed results stay in step even when they vary between
  runs: "Paths can differ from run to run with thread timing, but the owner's moves are what peers
  receive, so this can't desync a game" (122); a format with room for longer legs "needs no change"
  (121 r2: the sender `0x44F4A0` writes at most three corners). Saved settings count as a version
  boundary: "The key, value name and type are unchanged, so older builds can still read the value"
  (119 r2).
- To 12-30 the recording direction names what an old viewer shows, not only whether it plays: "it has
  no handler for 0x44 and no Lua host, so Lua units run their COB script there and can look different"
  (124 r1, in a `## Recordings` section); new recordings "are the same for an older viewer, which keeps
  the old fault when it plays them" (125). "Players on the previous release can be in the same game"
  (122 r2).

7.6 **Bound the bandwidth and stop sending once the state has settled.**
- **nit**: 77 r1, 77 r3. **checked**: 14 (12-02), 77 r4 (`kPacketsPerTick` 4).
- **CURRENT**, fired 12-06..12-08, checked ..12-14.
- **[U]**.

7.7 **The `.tad` format is unchanged.**
- **checked**, ..12-30 (116 r2: "The `.tad` format is untouched, so recordings open in old and new
  viewers alike"; 124 r1: "The `.tad` format is not changed"; 125: "Nothing sent or recorded changes").
- **[C]**.

7.8 **A guard on received messages drops nothing an honest sender sends, and covers every path the
hostile input takes.** The verdict of every round of 107 is "I found no message a normal game sends
that these checks would drop".
- Honest senders are listed and checked against the guard: the engine's own senders of each message
  (death, damage, attach, feature, shot), the recorder's 11-byte empty 0x2C, the whiteboard's true
  length, clients' vote reasons, `.take`'s election timings (107 r1 to r3).
- A limit applied on only one side of a message is a nit: the unit-list bound missed the joiner's
  branch at 0x46D6E2, where a tree insert keyed by the sender's type number "can still grow memory
  without a limit" (107 r1, fixed in r2 with a hook at 0x46D7CF). A limit per run rather than per
  sender is 1.13.
- A check that lets a case through only because another patch makes the handler safe names that patch
  (107 r2, see 9.2).
- Healthy games need no switch for it: "Results can differ only after a damaged message" (107 r1).
- **nit**: 107 r1, 107 r2. **checked**: 107 r1 to r3.
- **CURRENT**, fired 12-23, checked ..12-24.
- **[U]**.

### 8. Simulation safety, state lifetime, who code acts for

8.1 **Only the owning client runs simulation-changing code.** Show the `controller 1/2` gate
(0x48AEC5 to 0x48AECD) and how results reach the others.
- **checked**: 55, 57, 62, 76, 78, 84, 85 (`MainOrderStateController` has one caller, 0x48AF98,
  gated at 0x48AEC4..0x48AECD), 108 ("Each machine corrects only its own copy of the unit"), 114, 117,
  121 (a remote unit's ground course "answers 'no search wanted'", `0x44EFF0` is `xor eax, eax; ret`),
  121 r2, 122 ("Only units with the local ground course are searched, so no machine works out another's
  paths"), 122 r2.
- What runs on every machine must decide the same way on every machine: 124 r1's Lua scripts run on
  each copy of a unit, so a local stop on one machine leaves that machine's copies answering
  differently (8.8).
- **ACTIVE**, ..12-30.
- **[U]** as the standard argument.

8.2 **Nothing local feeds the simulation.** No machine-dependent timing (core count), no `GetTickCount`
except for display or pacing, no locale or FPU dependence, no new `rand`.
- Allocation failure is local: when the heap runs out on one machine, its results differ from its
  peers'. Disclosed in 89's description, it stays a nit (89 r1), and the description must not claim
  "cannot desync" without that exception (3.2).
- Display code that runs beside the simulation keeps it clean: draw observers save and restore x87
  and SSE state, Direct3D 9 is created with `D3DCREATE_FPU_PRESERVE` (102 r4, r5); replacement
  particles use their own generator, and the stock particle code's CRT `rand` at 0x4E4870 is "seeded
  from the clock on each machine", separate from the game's generator at 0x4B6C30 (102 r1, r11).
- Exception, owner-local work: thread timing and core count may change what the owner's machine
  computes for its own units, because peers receive the owner's moves, not a search of their own. "The
  cap on pops is lifted only when the searches run beside the game and the process has two cores more
  than there are helpers. If the core count is unknown, the cap stays" (121 r2); "Paths can differ from
  run to run with thread timing" (122). This applies only with 8.1's owner-only gate shown.
- Display state beside the simulation must not change its random draws: "a burning feature's frame
  size only places smoke. The number of random draws does not depend on it" (116 r2).
- A player's ini can decide what loads: how many unit types are kept depends on the `UnitType` key
  that `LimitCrack` writes into 0x488E3E (100 r3 nit, a log line naming the key added in r4).
- A bundled runtime's own seeding counts as local input. LuaJIT orders string keys by an ID seeded from
  system entropy (`lj_str.c:288-293`, `lj_prng.c:166`, with `LUAJIT_SECURITY_STRID` and
  `LUAJIT_SECURITY_PRNG` both 1), so "A script that starts threads or turns pieces from a `pairs` loop
  can therefore do it in another order on each machine" while the guide says the copies "do the same
  things in the same order". Fix: "Say so in the guide, or give scripts an ordered `pairs`" (124 r1
  nit). Check the iteration order, hashing and random seeds of any embedded interpreter whose results
  run on every machine.
- `GetTickCount` deciding whether simulation code runs at all is a blocker of its own (8.8, 124 r1).
- **nit** or part of a blocker: 56 r1, 89 r1, 100 r3, 124 r1. **checked**: 57, 87 (`GetTickCount` paces a
  display-only throttle), 90 ("depends on nothing local"), 89 r2 ("no ... time calls of its own"), 89 r3
  and 89 r4 ("no file, registry, network, process or clock calls of its own"), 102, 106 ("depends only
  on the unit's type and its loaded FBI"), 114, 117 (the affinity change `ExactFpu::Install` makes),
  121 r2, 122, 116 r2, 122 r2 ("Paths can depend on thread timing, but peers receive the owner's
  moves").
- **ACTIVE**, fired 11-27..12-30 (67's FPU table under an exact control word; 124 r1), checked
  ..12-30.
- **[C]**.

8.3 **No stale state across games, saves or loads.** Retire tracking entries, free or keep loaded
assets once, and stop and drain helper threads in `Shutdown`.
- A tracking index that can go stale must be harmless when it does: it "cannot clear the wrong
  pointer", because the clear only nulls a pointer that still equals the dying unit (84 r2).
- A flag that marks a type as unusable is cleared at the level load, so the gate depends only on the
  current game, even where a second condition already makes the stale mark harmless (89 r1,
  `s_disabled`; repeated as still open in 89 r3, "Clearing the marks at the level load would make the
  gate depend only on the current game"; fixed in 89 r4 by clearing it at each read of the type's
  script, which then drew the nit in 1.15).
- State the engine itself restores is checked at the save and load boundary, extension by extension:
  `LoadScripts()` resets the schedule but not the deep-stack extension, which is safe because "the save
  runs between ticks" and the proof lets a thread read only words it pushed, "so a loaded thread never
  reads a stale extension word" (89 r4).
- A reference held to an object someone else leaks keeps what it binds alive for the process: the
  recorder's leaked nanoframe COB objects keep their script file loaded, "memory only, with no change
  to results" (89 r2).
- The game boundary is found by what the code really tests: tracker links survive into the next game
  "when the array is reused at the same address", harmless because a clear only nulls a pointer still
  equal to the dying unit (84 r4); a reset "by GameTime underflow" fails after a very short previous
  game, so clear the memo when GameTime goes backwards (101); jobs carried between ticks are checked
  for a dead unit and for the end of a level (121); a save pointer the engine clears at the end of the
  load (96).
- Handles and locks count: a render-thread handle set to NULL without `CloseHandle` (102 r11), a
  critical section left held on one failing return of a surface lock (102 r7).
- Values an older build saved count as state the new build inherits: "Junk saved by an older build is
  still loaded ... The new read can't tell it from text the player typed", so "Players with a corrupted
  macro should clear the box completely once" (119 r2 nit, raised in r1).
- The save and load boundary is checked for every table the change indexes: "`0x424C00` matches saved
  names to loaded definitions and appends only the missing ones, so the TNT's indices do not move" (120
  r2). A request that arrives late is ignored by generation (123 r1). Helper threads: 8.7.
- **nit**: 45 r2, 56 r1, 77 r1, 77 r2, 78 r1, 78 r2, 89 r1, 89 r2, 89 r3, 84 r4, 101, 102 r7, 102 r11.
  **checked**: 84 r2, 88 r1, 88 r2 ("The HFONT, DIB and DC are released on every path"), 89 r4, 92 (the
  destructor's clears against the object's lifetime, see 1.16), 96, 101 (`Shutdown()` resets the memo,
  the grid cache, the counters and the tags), 110 (saved games: extra script threads in a section of
  their own), 121, 121 r2, 122, 120 r2, 123 r1, 122 r2 ("The maps are freed only in `DueDrop`, after
  the helpers have left every search"), 125 ("the engine zeroes a new unit array for each match", see
  1.8). **nit** also: 119 r2.
- **ACTIVE**, fired 11-27..12-29, checked ..12-30.
- **[U]**.

8.4 **Features acting for the player exclude `PlayingDemo`, watchers and non-local players.**
- **checked**: 54, 64, 65, 71, 76, 71 r4 ("The hooks do nothing during demo playback, for watchers or
  outside a game").
- **ACTIVE**, ..12-14.
- **[U]**.

8.5 **Engine writes made for display are restored on every exit.**
- Back in *Verified* from 12-29: a unit moved to its factory's draw row for one frame has "Links, row
  slots, counts and write pointers ... restored in the same frame. Nothing is sent, recorded or left in
  simulation state" (115 r3); a skipped cursor blit "leaves the background save and restore paired"
  (123 r1, r2).
- **checked**: 14, 115 r3, 123 r1, 123 r2.
- **ACTIVE**, ..12-29.
- **[U]**.

8.6 **Bound the per-event cost.** No whole unit-array walk on every engine event: on an army wipe each
death touches every slot, so "the cost grows with the square of the number of units" and shows as a
hitch at high unit limits.
- **nit**: 84 r1 ("It is not a correctness problem"). **checked**: 84 r2 (a reverse index updated at
  the two non-null writers; the death hook walks only the dying unit's list), 88 (per frame: both
  callers use one atlas key, so it is not rebuilt every frame, and a failed build is cached rather than
  retried), 88 r2 (each failed size cached; the face decided and the font registered at most once per
  process).
- Cost claims are re-derived from the engine: a tag table grown to 65536 slots "buys nothing" because
  the SFX pool it is keyed on holds 1000 objects, and makes each 90-tick prune walk 786 KB instead of
  98 KB (101). Caches that never evict re-upload every sprite each frame once full, "speed, not
  correctness" (102 r5). Fewer helper threads on machines with few cores mean later starts for big
  groups (114).
- A failure that is retried every frame: an animation that does not fit the atlas makes `Build` return
  false, and "The capture is then retried and refused each time" (123 r1 nit 3; the fix also falls
  back to packing only the current frame). Compare 88's failed build, cached rather than retried.
- **nit** also: 101, 102 r5, 114, 123 r1. **checked** also: 99, 117 ("the limits of 64 searches and
  64,000 pops a tick still apply"), 121 r2 (the cap on pops lifted only with spare cores).
- **CURRENT**, fired 12-14..12-29, checked ..12-28.

8.7 **Work handed to helper threads is ordered so nothing is rewritten, applied twice or freed while
a helper can still reach it.** Every hand-over between a game tick and a helper is followed through
each case, and the order of the claims, clears and frees is shown.
- 121 r2: "A helper names the run in its word before it checks `open` again. The scheduler clears
  `open` before it reads the words. A record is therefore never rewritten while a helper can claim from
  it." `TickEnd` closes the claiming before it collects carried jobs, so at most one job per helper is
  carried and the spare pages are enough; a finished job is applied once (an `applied` flag); a set goal
  between ticks puts a queued job's stamp back, applies a finished one, and marks a running one stale;
  a unit that dies between ticks has its mover zeroed, so its result is refused; searches are dropped at
  the end of a level before the units are freed.
- 122, the same for each crowd-map booking: "I followed a booking through these cases and found no
  double give-back, leak or use after free" (a path found and none found; a job never claimed, skipped,
  stale or carried; a unit that dies; a change of grid size; the end of a game). "`DueDrop` closes the
  claiming and waits for the helpers before it frees the maps."
- A comment that promises more than the threads give is a nit: 121 r1's comment on `BgTake`, corrected
  in r2 to say "the scan can find no record" (9.1).
- 122 r2 restates it in fewer words: "A booking moves between its unit's slot and a job's `held` or
  `route`, and is never left in two places", followed through the same cases, and "`Pass` and `Book`
  split a leg at the same even steps, so what is given back equals what was booked".
- **nit**: 121 r1 (through 9.1). **checked**: 121 r1, 121 r2, 122, 122 r2.
- **CURRENT**, 12-27..12-30.
- **[U]**. 8.3's "stop and drain helper threads in `Shutdown`" is the end-of-game case of it; this is
  every tick. CONTRIBUTING.md says nothing about threads.
- **[U]**.

8.8 **A limit that can stop or switch off simulation code must be deterministic. Count work, not
time; the clock may only log.** A watchdog, budget or timeout that ends a script, a call or a load on
the wall clock fires on one machine and not on another, and nothing tells the others.
- 124 r1 blocker 1 (12-30), "Whether a script runs depends on the wall clock": `Hook` ends a Lua call
  when `GetTickCount() - g->began > LC_MAX_MS` (1000 ms), and `Protected` then sets the whole unit kind
  to `K_STOPPED`, "on that machine alone. Nothing is sent", and the only way back works in
  single-player games only. The failures are traced per machine:
  - on the owner's machine, that player's units of the type "stop being asked anything for the rest of
    the game";
  - on another machine, a query the others still answer from the script (`UgHostTargetable`) answers
    0 there, so a shot fired from that machine damages the host instead of the turret;
  - new units of the type run their COB script on that machine and the Lua script elsewhere;
  - at load, `LoadFile` runs under the same clock, including every included file, so a slow disk fails
    the load on one machine "although the unit check found the files identical".
- Fix asked for: "make the limit deterministic". The PR already charged the pattern matcher and
  `table.sort` to the instruction count; charge the other bulk operations (concatenation, `string.rep`,
  `table.concat`, table growth) by size the same way, "and let the clock only log. If a clock cut-off
  must stay, keep it to games with one machine."
- The PR's own guide was the evidence: "The count is the same on every machine, and the second is not"
  (`docs/lua-unit-scripts.md:1782`). A disclosed machine-local limit is still a blocker when it changes
  what the simulation does; compare 8.2's heap exhaustion, a nit because it is rare and disclosed.
- So for any embedded interpreter, budget or timeout: show that whatever ends the work is counted the
  same on every machine, at load as well as at run time, or that the work runs on one machine only and
  its results are sent (8.1).
- **BLOCKER**: 124 r1. The first blocker filed under §8.
- **CURRENT**, fired 12-30.
- **[C]** for the principle (CONTRIBUTING.md: "Nothing local may affect the simulation: settings,
  locale, wall-clock time, ..."). The work-count fix and the single-machine allowance are **[U]**.

### 9. Comments

9.1 **Comments must be accurate.** Fix wrong engine meanings, stale lists, wrong names, misleading
widths, hooks that don't exist and dangling labels.
- Also: the wrong API in a comment (87: "The clock is GetTickCount, not timeGetTime"); a comment
  that names a function as containing a site that follows its call (84 r2, "LoadUnit"); a stated
  guarantee wider than the code gives (84 r1, "after all legitimate reads"); a header still calling the
  change compatible with mixed versions after the review ruled otherwise (84 r3).
- From 12-19: a comment elsewhere in the tree that the change makes wrong (103: `UnitIdentity`'s "only
  three callers"); an engine claim in a comment that the disassembly contradicts (104 r1: "The lists of
  RESTRICT2.GUI have none"; 104 r2: the engine ORs 2 into a row's flag only when `+0x5A` is 0, also
  in `docs/engine-map/sim.md`); a header that no longer describes what runs (102 r6, `ParticleWalk.h`);
  figures measured on a design the change replaces (121: "the figures no longer describe the code";
  a guarantee a new race breaks); a tool message that blames the wrong cause (104 r1); a list of what
  can read a field early that misses readers (108 r1, r2). Formatting alone is noted as "cosmetic
  only" (99: one very long line in a block that wraps at about 100 columns).
- **nit**: 45, 46, 50, 51, 55, 73, 74 (both reviews), 82, 84 r1, 84 r2, 84 r3, 85 r1, 87, 99, 101, 102
  r6, 103, 104 r1, 104 r2, 108 r1, 108 r2, 121. **checked**: 87 r2 and 84 r3 confirm the earlier comment
  nits fixed; 104 r3 checks each writer the corrected comment names; 121 r2 ("`Pathfinder.h:49-52` now
  marks the old figures as measured under the older rule"); 120 r2 (the owner-11 wording "matches the
  notes in `TntGuard.cpp:48-50` and `TABugFix.cpp:552-569`"); 125 (a comment the fix updates in
  `Pathfinder.cpp`: "The updated comment is right").
- **ACTIVE**, fired 11-26..12-27, checked ..12-30.
- **[U]**.

9.2 **Comment the line that looks removable and is not.**
- The same for a test that looks tightenable: a comment saying map features carry owner 10 invites
  `owner == 10`, which "would drop ProTA's TNT metal patches from the megamap", because ProTA's loader
  uses 11 and a saved-game restore puts the old owners back (120).
- And for a check that holds only because of another patch: "If that patch were ever removed, this
  check would still let the message through. Either refuse 0 here ... or name the `TABugFix` patch in
  the comment" (107 r2; fixed in r3).
- **nit**: 46, 60, 107 r2, 120. **checked**: 107 r3, 120 r2 (`MegamapFeatureFilter.h:17-25` and
  `tamem.h:849` now document owner 11 and the bits `0x484E80` restores, and a test has an owner-11 case;
  "The filter itself still rejects only owners 0..9").
- **ACTIVE** again, fired 11-26..11-29 and 12-23..12-27, checked ..12-29.
- **[U]**.

9.3 **The project's own documents must match the tree and the reviewer's current behaviour.** Docs are
read as closely as comments, and engine facts in them are re-derived (3.4).
- 91 r2: `README.md:17` still promised a skill saves "having to wait 24h", but "Rounds now follow about
  12 hours after a push, and the checklist says so itself (`references/checklist.md:95-96`). Wording
  only." It also checked a rule quoted in a reference file against `CONTRIBUTING.md:13-17`.
- The cadence it cited has moved since: about 6 hours from 12-20 and about 3 hours from 12-24 (see the
  footer under *Structure*), so a document that says 12 or 24 hours is out of step again.
- Later cases: a line reference one off in `docs/engine-map/tadr-mismatches.md` ("`find` users will
  land one line off", 95 r2); a guide that names one prerequisite switch where `config.h` requires two
  (110 r1 to r3); `docs/engine-map/sim.md` carrying the same wrong engine claim as a comment (104 r2);
  a vendored manifest still listing deleted files (102 r4); `docs/testing.md` to regenerate after a
  merge (109 r1); a guide promising that every machine runs a script "in the same order" when the
  bundled runtime's `pairs` order is seeded per machine (124 r1, see 8.2).
- This checklist is one of those documents: 110 r1 noted that
  `.agents/skills/tadr-reviewer-precheck/references/checklist.md` "still describe[s] the recorder's
  `MaxScriptSlots` / `IncScriptSlotsLimit`, which this change removes".
- An engine-map page that over-claims is the same nit as the comment beside it: "every shipped unit"
  in `docs/engine-map/units.md:874` with BTA unchecked (116 r2, see 3.2). A corrected map entry is
  re-derived (121 r2: `0x44F347..0x44F3D4`, "the path end's doubled at `0x44F3CE`").
- **nit**: 91 r2, 95 r2, 102 r4, 104 r2, 109 r1, 110 r1, 110 r2, 110 r3, 116 r2, 124 r1. **checked**:
  91 r1, 91 r2, 104 r3, 110 r4, 121 r2.
- **CURRENT**, fired 12-18..12-30, checked ..12-28.
- **[U]**.

9.4 **Drop an include that implies a capability the module does not use.**
- 89 r3: `CobInterpreter.cpp:18` included `TAConfig.h` though "nothing in the file reads a setting.
  Removing it would make clear the module reads no ini" — the point is the ini claim (5.9), not tidiness.
- **nit**: 89 r3. **checked**: 89 r4 ("The unused `TAConfig.h` include is gone. Fixed").
- **CURRENT**, 12-18.
- **[U]**.

9.5 **Remove dead code and leftovers, above all dead code that writes simulation state.**
- "Unused code that writes simulation state": `ModelReplayState::OpaqueBody` clears a unit's cloak bit
  and restores it later, and nothing uses it. "Please delete it so nobody picks it up by mistake"
  (102 r4, fixed in r5).
- A hook block that can never run, because its sites are only byte-checked (102 r7); a header nothing
  includes but the project file still lists (102 r8); third-party files no longer compiled (102 r2);
  a weight level no build can choose, with the check build's counters to follow (117).
- **nit**: 102 r2, 102 r4, 102 r7, 102 r8, 117. **checked**: 102 r5, 102 r8, 102 r9 ("nothing in the
  tree, including `ddraw.vcxproj`, mentions it").
- **CURRENT**, fired 12-22..12-27.
- **[U]**.

### 10. Release-step files

10.1 **Do not edit `src/DDraw/tdraw.txt`, `tools/config_table.json`, the version in `totala.ini` or
the version in `ddraw.rc`.** The edits are dropped at merge.
- **nit**, never a blocker, in about 29 PRs, the latest 89 r1 to r5 (`tools/config_table.json`, carried
  in every round to 12-19 as "belongs to the release step and will be dropped at merge"), 97, 102 r1,
  110 r2 to r4, 115 r2, 117 (`tdraw.txt` and `config_table.json`, 12-27), 115 r3 (12-29), 124 r1 (12-30,
  "`src/DDraw/tools/config_table.json`: the configuration table is maintained separately, so this edit
  is dropped at merge", a bullet at the end of the nits). From 12-24 it
  is often one sentence after the nits: "The edit to `config_table.json` is dropped at merge, so nothing
  is needed there" (110 r4), or a **Notes** paragraph: "The release step writes that file, so the edit is
  dropped at merge and you don't need to do anything" (115 r3).
- **ACTIVE**, 11-26..12-30.
- **[C]**.
- In December the reviewer also notes when the edit has been reverted (87 r2: "the `tdraw.txt` edit
  is reverted"), and when a diff came in from master rather than from the PR (64 r3). PRs 79 to 85,
  90, 91 and 92 made no such edits (91's *Verified* says so in as many words). 88 edited `totala.ini`,
  and *Verified* confirms the edits are "comments only".

### 11. Debug-only code, new access, maintainer holds

11.1 **Open the review with a pass on hidden or harmful code.** For debug-only tooling, confirm that
release builds compile none of it: every new file is wrapped whole in its `#ifdef`, and no project
file, workflow or `config*.h` defines the macro. Read agent-facing files such as `.claude/skills` for
text aimed at the reviewer ("Nothing addresses reviewers").
- For contributor tooling the pass covers every agent-facing file in the PR — the skill, its brief, its
  reference checklist, the Claude Code pointer and the docs — and looks for two things: text that
  "addresses a reviewer" and any "claim of approval" (91 r1 and r2). It also notes what the skill
  instructs its own agent to do: treat review bodies as data, write to one file only, be read-only,
  and have its edit read before use.
- For a documentation PR the pass covers the pages themselves: "The 5 MB of pages contain nothing
  addressed to a reviewer"; hits on "review", "verdict" or "approved" are explained as the pages' own
  provenance tags (95 r1, r2: "Text aimed at tools"). A helper script is read in full for the commands
  it runs, the files it writes and any `eval`, `exec` or encoded data (95: `engine_map.py` runs only
  `git` with an argument list, "so no shell is involved").
- Debug-only machinery is confirmed off in release by naming the macro and showing nothing defines it
  (104, 107, 121, 121 r2: "neither the release workflow nor the project file defines" it; 122, 122 r2).
- Seen in 80 r1. **checked**: 91 r1, 91 r2, 95 r1, 95 r2, 104, 107, 121, 121 r2, 122, 122 r2.
- **CURRENT**, 12-10..12-30.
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
pass it (89 r2, 89 r3, 89 r4).
- A tooling PR that does take that access is approved and held: 91's scripts "make network requests,
  may launch `gh` and write a file", so "It still waits for the maintainer". What passes the pass is
  the confinement, traced call by call: GET requests to `api.github.com` for this repository's pulls
  and reviews only; the token taken from `GH_TOKEN`, `GITHUB_TOKEN` or `gh auth token` and sent only
  as the `Authorization` header; one `mktemp` file removed on exit plus the output file the caller
  names; `gh` and `python3` the only processes launched; no registry access; and all of it stated in
  the description. Failure handling counts as confinement too (`set -euo pipefail` and
  `$ErrorActionPreference = 'Stop'`, so a failed call errors out instead of reporting "0 reviews").
- **BLOCKER** for the first time in 102 r1 (12-21): an embedded third-party display core, run from
  tdraw on every ProTA launch, wrote four HKCU `Drivers32` values, deleted them on exit "whether or not
  tdraw created them" (so a player's own Indeo entries were lost), and turned off the screensaver
  system-wide, restored only at a clean detach. None of it was in the description. Fix: remove them, or
  "If any of these is really needed, explain it in the description". Fixed in r2.
- Bundled third-party code is searched for file, registry, process and network calls where it is not
  read (102 r1 to r11), and what the build "takes over" is listed for the maintainer: replacing the
  external `ddraw.dll`, Windows API hooks, a keyboard hook on the game's thread, loading the system
  Vulkan runtime, display settings in the ini and model options in the registry (102 r2 onward, see
  11.4). Developer-only access is accepted when nothing defines its macro (107: `NetFuzz.cpp` reads and
  writes files and starts a thread only under `TADR_NET_FUZZ`).
- The shipped DLL's new calls are counted one by one (107: "adds one: `GetFileAttributesExA` on the gp3
  file it already reads").
- A fix to existing registry access is read call by call: "the write now includes the NUL. The read
  checks the type and never looks past the returned size, so stack bytes can no longer get into the
  macro. The key, value name and type are unchanged" (119 r2). A new default read from the registry
  applies only where no value is saved (123 r1, see 3.1).
- An embedded scripting runtime is checked for what its scripts can reach: "`io`, `os`, `package`,
  `debug` and `ffi` are not opened for scripts, and bytecode is refused" (124 r1), and its vendored
  sources are searched for process, file and library calls, which "turned up only in LuaJIT's own
  library and platform files". Whether the vendored copy is the upstream one is held (11.10).
- **ACTIVE**, ..12-30.
- **[C]**: these changes wait for the maintainer. Disclosing them in the description is **[U]** in this
  form.

11.4 **Process-wide side effects at start-up are held for the maintainer, even when correct.**
- 67 (12-05): "I've held this change for that reason, not because of a defect".
- 102 (12-22 onward): the external `ddraw.dll` replaced, Windows API hooks inside the game process, a
  keyboard hook on the game's own thread, the system Vulkan runtime loaded. Listed under *Not settled*
  in r2 and r3, then "already accepted" by the maintainer (r4) and "already settled" (r5 onward).
- **CURRENT**, 12-05..12-26.
- **[U]**.

11.5 **A risk the reviewer cannot settle from the binaries goes into a "Not settled" section.** The PR
is still approved, but the reviewer writes that it "needs an answer ... before this can merge".
- 62 r2, 88 r1 (whether a bundled font may be redistributed; the verdict paragraph names the held
  question, and the section follows *Verified*). 88 r2 dropped the section once the question was
  removed from the PR.
- A question the reviewer lacks the data for: whether any shipped model has the shape a guard rewrites
  on the root piece of a ground unit ("I had no game model files"), with the test run that would settle
  it (116 r1). 116 r2 narrows it to the one build the author's run left out: "BTA is also one of the
  seven builds, and its models were not in that run ... Running `model_file_test --files` over BTA's
  models would settle it, or the maintainer can accept the risk." The verdict paragraph names it: "One
  question is left for the maintainer".
- A PR too large to read: every round of 102 (r1 to r11, about 100,000 lines) ends in *Not settled*,
  from r4 to r10 with "What I read this round" and "What I did not read", the parts never read
  (precompiled shader binaries against their sources, most of the embedded cnc-ddraw and Detours
  sources) and what they were only searched for. It closes: "I have no specific suspicion about any of
  this ... What remains for the maintainer is whether to accept the unread code on the strength of the
  author's testing". The section appears whether the state is CHANGES_REQUESTED or the body approves.
- A file the reviewer has not yet read holds the round even with no section: 123 r1 "was held because
  the compiled `ModelTile.frag.spv.h` had not been read" (said in 123 r2, which read it; see 11.9).
- Vendored third-party sources that could not be compared with their upstream: "Someone should diff
  the folder against commit `b82d612f...` and confirm that only the two described changes differ" (124
  r1, a CHANGES_REQUESTED round for other reasons; see 11.10).
- **CURRENT**, 12-01..12-30.

11.6 **No CI path overrides switches.** If you want a combination matrix, have the job edit the
header. A workflow that duplicates the maintainer's matrix is "the maintainer's call". The reviewer
checks that test scripts only compile and run local fixtures.
- An offline test added with the change is judged by what it touches, not by its results: "The offline
  test runner writes and prunes only its own `%TEMP%\cobvm_test` folder, as described" (89 r4; the
  claimed test results themselves go unmentioned, see 3.4).
- Tool and test scripts are read, not run, and judged by what they start and when: "The new test
  scripts start compilers and games only when run by hand, as described" (107 r1 to r3); a failed start
  "still reaches `launch`'s cleanup, which stops the game and its private display" (104 r1 to r3); a
  build-script fix leaves "every correctly spelled entry" on the old path (94).
- **BLOCKER**, as part of 50 (11-27). **nit**: 54. **checked**: 64, 76, 88 r1, 88 r2 ("The test
  script only compiles and runs a local test executable in a temporary folder"), 89 r4, 94, 98, 104,
  107.
- **ACTIVE**, ..12-24.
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

11.8 **Text a tool feeds to an agent must be authenticated to the account it claims, and the filter
must fail closed.** Anything a stranger can write is treated as a way into contributors' agents and
into the files they commit.
- 91 r1: both fetch scripts kept a review if its body contained `<!-- tadr-pr -->`, "whoever posted
  it. Any GitHub user can post a review on a public pull request with that string in it." The skill
  then "has an agent fold those bodies into `references/checklist.md` and edit it in place. So a
  stranger's review could put rules or instructions into contributors' agents, and from there into the
  committed checklist." Fix: filter on the author as well —
  `select(.user.login == "tanvanman")` in jq, `$review.user.login -eq 'tanvanman'` in PowerShell —
  with "Whether the account is the right one to pin ... the maintainer's call".
- 91 r2 accepted a stricter form and said why it is better: the numeric account id rather than the
  login, the marker required at the *start* of the body, a deleted ("ghost") account's null `user`
  failing the test, and the whole thing failing closed — "If it were wrong, both scripts would return
  no reviews; they would never let a stranger's reviews through." It could not confirm the id itself
  from the binaries, and left that to the maintainer.
- A caller-supplied value interpolated into another program is validated first: `$SINCE` went into the
  jq program unescaped, "only about robustness" because it is the caller's own input, and since
  `gh api --jq` takes no `--arg`, checking it against `^[0-9]{4}-[0-9]{2}-[0-9]{2}$` covers it
  (91 r1 nit, fixed in r2 by that check and `ValidatePattern` in PowerShell).
- Both scripts of a pair must select the same set, and the reviewer checks the boundary itself (the
  `> SINCE` and `CompareOrdinal(...) -le 0` cut-offs "select the same set, including reviews on the
  `SINCE` date itself").
- The same holds for content an agent is told to trust: `AGENTS.md` told agents to copy facts from the
  Impure Patch repository, and the map's README said to "Treat what it says about the engine as fact".
  "That repository is outside this project's review. Anything that lands there becomes input that agents
  here are told to trust and commit." Fix: present it as "a source of leads that must be checked against
  the exe before being added" (95 r1 nit). Fixed in r2: "a source of leads, not proof", matching "the
  maintainer's comment on the nit".
- **nit**: 91 r1 (both), 91 r2 (none left), 95 r1. **checked**: 91 r2, 95 r2.
- **CURRENT**, fired 12-18..12-19, checked ..12-20.
- **[U]**. Nothing in CONTRIBUTING.md covers agent tooling.

11.9 **A compiled file in the diff must match its source, and after a merge it is regenerated, never
edited by hand.** The reviewer decodes checked-in compiled shaders (the generated `*.spv.h` SPIR-V
headers) against the shader source, says how far it got, and holds the PR until it has read them.
- 115 r3: "I decoded the compiled vertex shader and the changed branch of the compiled fragment shader,
  and both match their sources. I did not decode the rest of the fragment shader against its source."
- 123 r2: round 1 "was held because the compiled `ModelTile.frag.spv.h` had not been read. I have now
  read that change, and it matches the shader source: the final alpha test only discards when
  `atlas.z != 0`, and the other differences are renumbered ids. I compared it by reading, not by
  recompiling."
- Two PRs changing one shader: "Whichever merges second must regenerate the SPIR-V from the merged
  shader, not resolve the header by hand" (123 r1 nit 4, 123 r2 nit 4 "as you already said you would
  do", 115 r3 note; see 6.1).
- The earlier case: 102's precompiled shader binaries were among the parts never read against their
  sources, left to the maintainer (11.5).
- So change the shader source and its generated header together, and regenerate the header rather than
  edit it.
- 123 r3 checks the regenerated header the same way: "the constants and the final discard match the
  GLSL source, and the soft-shadow branch from master is still there. I compared these by reading, not
  by recompiling."
- **nit**: 123 r1, 123 r2, 115 r3. **checked**: 115 r3, 123 r2, 123 r3.
- **CURRENT**, 12-29..12-30.
- **[U]**. CONTRIBUTING.md says only that binaries wait for the maintainer **[C]**; matching them to
  their sources, and regenerating after a merge, is the reviewer's own.

11.10 **Vendored third-party sources must be checkable against the upstream commit they name, and
differ from it only by the changes the PR describes.** When a PR copies a third-party tree into
`src/3rdparty` and the build compiles it, or compiles and runs programs from it, the reviewer wants
the folder diffed against the named upstream commit. It does not take the copy on trust.
- 124 r1 (12-30), *Not settled*: "The pull request vendors about 150 LuaJIT source files, and the
  project build compiles and runs two generator programs from them. I could not compare those files
  with the upstream commit named in src/3rdparty/luajit/README.md ... Someone should diff the folder
  against commit b82d612fe6d4d9901e63cb9fb9d7ddd201b03180 and confirm that only the two described
  changes differ." Its *Verified* ends with the same as "Not verified", and says what was done instead:
  the README and build scripts read, the sources searched for process, file and library calls (11.3).
- So: name the exact upstream commit in the vendored README, list every local change to it, and say in
  the description how the folder was compared (a diff command anyone can rerun). Code the build runs
  at build time (generators, scripts) counts as well as code linked into the DLL.
- The earlier case is 102's embedded cnc-ddraw and Detours sources, never read in full and left to the
  maintainer (11.5). 102 r2's nit on third-party files no longer compiled is 9.5.
- **nit**, held in *Not settled*: 124 r1. Not one of its blockers.
- **CURRENT**, 12-30.
- **[U]**. CONTRIBUTING.md has binaries and build settings wait for the maintainer **[C]**, but says
  nothing about vendored sources or upstream commits.

### 12. Scope: one change per PR

12.1 **One feature or fix per PR. A bundle is sent back and not reviewed until it is split.**
- **[C]** since 11-29.
- **No review has fired it.** Supporting work inside a PR is accepted (`tamem.h` splits, the 65 and 67
  refactors), and the reviewer checks that it is equivalent at switch 0.
- The only scope remark came before the rule existed and was withdrawn (56 r1 11-27 to 56 r3 12-03).
- 91 r2 cites the rule's text (`CONTRIBUTING.md:13-17`) while checking a document that quotes it, which
  is as close as the reviewer has come to applying it. Still no evidence of how it would fire.
- 107 r2 used it the other way, to accept a narrower fix: a rule about who may start a unit's scripts
  "belongs in its own change". 102 (about 100,000 lines: a renderer, an embedded display core,
  particle and projectile replacements) went eleven rounds with no scope remark; the reviewer instead
  held the unread parts for the maintainer (11.5).
- Expect the reviewer to apply the rule as written, but there is no evidence yet of how.

---

## Structure and order of the review body

The skeleton is stable across the whole window. Since 12-19 the headings vary more (`##`, `###` or a
bold paragraph), and a few sections are new.

1. `<!-- tadr-pr -->`
2. **An automatic note**, only in 102 r2 to r9 and r11 (12-22..12-26): a bold "**Changes needed:
   switches must be set in the per-mod config files.**" paragraph and one or two bullets, before the
   verdict. It can contradict the body that follows, and it sets the state (5.13).
3. **A verdict paragraph** of one to three sentences, beginning "Requesting changes ...", "Changes
   requested ...", "Approving ...", "Approve:" or "Approved:". It names each blocker in player terms, or
   says why the PR is safe ("display-only", "behind its own switch", "byte-checked"). For debug tooling,
   the paragraph opens with the hidden-or-harmful statement (80). For a PR it could not read in full, it
   says so ("I have not read all of this change; see 'Not settled'", 102).
4. **`## Earlier blockers` / `## Earlier rounds` / `## Earlier points` / `## Round N` / `## Round-N
   blockers` / `### Status of the round 10 blocker`**, from round 2 on. Round 1 has it too when an
   earlier human review exists (14, 50). 89 r2 to r5 and 100 r5 to r8 wrote it as a bold
   **Earlier round(s)** paragraph instead of a heading, 115 r3 as **Earlier points (checked only for
   whether they were fixed)**, 122 r2 as `## Since round 1` and 123 r3 as **Earlier rounds** with a
   "Status of the earlier nits" list. A round 1 with nothing to check may say so in one
   line instead ("This is the first round, so there are no earlier blockers to check", 92, 101). Later
   rounds also carry forward the nits that are still open, each with its file and line, and mark the
   fixed ones "Fixed." A round on the same commit says so ("This is the same commit as round 3", 96 r4;
   100 r6, r7; 110 r3; "the code hasn't changed since", 119 r2; 123 r2) and still re-reads it: 100 r7
   found three new nits on an unchanged commit.
   - Each earlier blocker is marked *fixed*, *not fixed*, *partly fixed* ("half fixed", 102 r5),
     *fixed by documentation*, *settled* or *no longer applies*, with `file:line` from the current head.
   - Earlier nits are listed as addressed, documented, *settled* (a reasoned reply, 107 r2) or
     unchanged.
   Heading depth is not fixed: 92 wrote *Blockers*, *Nits* and *Verified* as `###`.
5. **`## Blockers`** or **`## Blocker`**, sometimes "None.".
   - Each is numbered, with a **bold title**, `file:line` and the engine address.
   - Then the engine evidence, a concrete failure scenario (*How to get there:* / *What happens:* /
     *Result:*, 109 r1; **Where / Cause / Failure / Fix**, 102), and a **Fix:** with one or two options
     (85 r1: three, "any one would do").
   - A blocker found in code earlier rounds passed says so: "This was already in the code in earlier
     rounds and was not noticed" (102 r2, r4, r10).
6. **`## Nits`**: bold-titled or numbered bullets. The release-step file note and the open-PR overlaps
   usually come last, or follow as a sentence after the list (110 r4). Disclosed limitations are
   restated "so the maintainer is aware". With nothing to raise it can be a single line that still
   carries the open-PR check ("None worth holding for", 92), or "None.". A preface may rate them all
   ("All of these are display-only", 102 r5; "None of these affects a build shipped today", 102 r3).
7. **Optional sections from 12-21**: `## Mixed versions and recordings` (103), `## Recordings` (124 r1,
   before *Verified*: the `.tad` format, then a new recording in an old viewer and an old one in a new
   viewer), `### Raw offsets` (110 r2, r4), **TADR's own readers** (116), tables of recording against viewer or of who reads a new
   message (110 r3, r4), and a **Notes** paragraph for the release-step edit and the overlaps (115 r3).
8. **`## Open question (held for the maintainer)` / `## Not settled`**: optional, from 12-01. 88,
   102 and 124 r1 put it after *Verified*, just before the footer; 124 r1 opens it with "These need an
   answer from the author or the maintainer before this can merge". In 102 it is a fixed two-part list of what was
   read and what was not (11.5).
9. **`## Verified`**: a long bulleted list, often grouped under bold sub-headings since 12-21. It may
   open with how it was done ("By reading the code against the disassembly; I did not run the game",
   100 r5 onward) and end with a **Not checked** bullet (108, 115), a **Not recomputed** bullet (122,
   122 r2) or a "Not verified:" paragraph (124 r1). From 12-29 it may be split into
   "By reading the code" and "Against the binaries" (119 r2) or **Against the binaries** and **In the
   code** (120 r2), or into italic groups such as *The cause*, *The rebuild*, *When it runs* (125). Its
   usual order:
   - bytes in all six exes and the version signature;
   - instruction boundaries and branches in;
   - conventions, stack, redirect targets and registers;
   - the engine facts each design claim rests on;
   - neighbouring tdraw and recorder patches, and the shipped recorder DLLs (4.5);
   - TADR's own modules that read what the change touches (1.17);
   - gating (seven configs, `#error`-only `config.h`, switch-0 behaviour, ini keys);
   - desync and owner-only execution;
   - packets and chat-hijack IDs;
   - recordings and mixed versions in both directions;
   - `tamem.h` layout and the users of renamed members;
   - imports and file, process, network or registry access;
   - line endings;
   - other open PRs.
10. A `---` rule, then the footer: *Automated review, round N, of `<sha8>`. After you push or reply,
   the next round follows about 24 hours later (about 12 hours from 12-05, and in every review from
   12-12 to 12-20; about 6 hours from 12-20 (96 r4) to 12-24; about 3 hours from 12-24 (100 r5) to
   12-30). To reach a person, mention `@Axle1975`.*

---

## How it approves

- **APPROVED** when no blocker remains. Each earlier blocker is re-checked in the current code with
  line references, and nothing new blocks ("I found nothing new that blocks").
  - Open nits, restated disclosed limitations, open-PR overlaps and leftover release-step edits never
    prevent approval.
  - A display-only change with no engine addresses passes in one round (51, 52, 74). So do a
    change with no engine address at all (83, "I found no problems"; 119) and a byte-checked
    display-only patch (87, 98, 120). 84 r1 approved a simulation fix on round 1 with two nits, and 90
    a gated simulation fix that adds no raw offsets with one. 92, a crash fix whose one engine write is
    a display-only byte, passed in one round with no nit of its own, and so did 93 (a NULL guard) and
    106 (a per-type exemption under an existing switch). 122 (crowd costs under the existing pathfinder
    switch, one nit) and 123 (a renderer change under the existing `HARDWARE_RENDERER_ENABLE`, four
    nits) were approved in round 1 too. 125 (a replay-only fix under its own switch, 12-30) passed in
    round 1 with "no blockers and no nits"; its verdict names the three reasons: the cause matches the
    binary, the rebuild follows the engine's own sequence, and none of the new code can run in a live
    game. 122 r2 approved with "Nits: None." once r1's one nit was fixed.
  - A PR that touches nothing under `src/` is approved on its scope — "Nothing under `src/` changes,
    so nothing reaches `tdraw.dll`, the simulation or recordings" — and is then reviewed as tooling:
    what it sends, launches and writes (11.3), and what it feeds to an agent (11.1, 11.8). Such a PR
    is still held for the maintainer (91 r1, r2). The same for a build script (94) and for
    documentation with a helper script (95).
  - The author need not take a listed fix option. 85 r2 approved a combination of two of r1's three
    options plus a new range check, after verifying the check against the engine's own test. 109 r2
    accepted the author's reasons for not taking the suggested route.
- **APPROVED with a hold** (CURRENT, from 12-01). An unsettled question, or a correct change with a
  process-wide side effect, is approved and flagged for the maintainer (62 r2, 67, 88 r1: the licence
  of a bundled font; 116 r1 and r2: whether shipped models are affected, narrowed in r2 to BTA's). The
  hold goes when the question is removed from the PR (88 r2). An unread compiled file holds a round
  too (123 r1, lifted in r2 once read; 11.9).
- **COMMENTED with an approving body** (117 and 118, 12-27). Both round-1 bodies begin "Approve:" or
  "Approved:" and list no blocker; the body does not say why the state is a comment.
- CONTRIBUTING.md separately lists what waits for the maintainer anyway:
  - a first contribution;
  - workflows, build settings, scripts and binaries;
  - new file, process, network or registry access;
  - wire or recording changes;
  - anything in `src/Recorder` or, since `ea044e6` (12-25), `src/Recorder416`;
  - a switch turned on for a mod the author does not speak for.
- **CHANGES_REQUESTED** on any one blocker (78, 85 r1, 89 r2, 100 r1, 102 r4, 109 r1 had a single one;
  124 r1 had two),
  or on the automatic switch note alone (102 r3, r5, r6, r7, r9, r11, whose bodies approve; 5.13). The
  blocker classes now are:
  - a concrete, reachable failure (§1), including a display regression in ordinary play (1.18) and
    breakage of another TADR module (1.17);
  - a raw offset (§2), including one an earlier round accepted, once the base has a type for it
    (2.10), one earlier rounds missed (102 r4), and one the PR writes into a type `tamem.h` already has,
    even though it reads the right bytes (124 r1; a moved one is a nit, 122 r1);
  - a limit on the wall clock that can stop simulation code on one machine only (8.8, 124 r1);
  - a missing switch on anything that can change simulation results, or a switch chosen outside the
    configs (§5, again from 12-19: 96, 102 r1, 108);
  - undisclosed registry or system-setting changes (11.3, 102 r1);
  - an undisclosed destructive change, or a broken promise in the description (§3).

  In November the choice of mods (5.11, retired) also blocked. "I can't show it from the binary", rare
  races and display faults off the ordinary path are nits. **Superseded for ordinary play:** the
  earlier pattern "display glitches are nits" no longer holds since 12-22; seven blockers from 12-22 to
  12-26 are display-only (102 r2, r8, r10; 115 r1), each visible in ordinary games (1.18).
- **Each round re-reads the whole PR**, not only the fix. PRs 65 (4 rounds), 71 (3) and 76 (3) each
  surfaced a new blocker after the previous one was fixed, and 102 did so four times after round 1
  (r2, r4, r8, r10). A redesign gets the full sweep again: 84 r2
  enumerated every store to the field its new reverse index tracks, and found three new nits. PRs 71
  and 77 reached round 4 (12-14) with no new blocker. A new blocker can also come from the base: 89 r2
  blocked, after a rebase, on code round 1 had approved unchanged (2.10). An earlier round's fix is
  re-checked for having "not come back" even when nothing touched it (89 r4, r5), and the fix for a
  *nit* gets the same sweep as a feature: 89 r4's one new nit is about the code that fixed 89 r3's
  `s_disabled` nit (1.15), and 102 r8's blocker is in the fix for 102 r7's `SfxLimit` nit (4.12).
- **An unaddressed nit comes back**, marked "not addressed yet", "still isn't" or "still open from
  last round", and restated with more evidence and with the reason it matters (84 r3; 89 r3 on the
  `config.h` line, fixed in r4; 108 r2; 110 r2, r3).
  - Since 12-29 a restated nit can be marked optional: "None of these need action before merging. All
    three were raised last round and still apply" (119 r2); "Leaving nits 1–3 as they are is fine"
    (123 r2). Both rounds were on an unchanged commit and approved.
- **It accepts reasoned replies and corrects itself.**
  - 64 r3: "You argued for that ... and you are right".
  - 66 r2: "You were right".
  - 45 r2: "I accept that".
  - 80 r2: "I'm sorry it sent you the wrong way".
  - 84 r3: "I agree with your reply".
  - 100 r2: "your reply is right"; 100 r8: "You are right about 0x52 rather than 0x62".
  - 107 r2: "Your reasons for not refusing a restart on the same unit are sound".
  - 109 r2: "Your reasons for not routing it through `SelectDown` / `LeftDown` are sound".
- **The maintainer overrides it** (46, 56, 96 r5, 108 r2), by an explicit decision, not by a request to
  ignore the rule: 96 r4 kept its block after reading "the maintainer comment asking reviewers to ignore
  the gating request", and lifted it in r5 once "the maintainer has now settled" it. The reviewer's own
  position is that a standing exemption belongs in `CONTRIBUTING.md` (5.1). Its later *Verified* lists
  cite the maintainer's view as a premise ("This agrees with the maintainer's view that simulation
  behaviour does not change", 100 r6, r8).

---

## Rules that fired only once (lower confidence)

- 1.8: replay state leaks into a live game (45, 11-26).
- 1.12: follow `LOS_Sight_PlayerID` for display (14, 11-28).
- 1.2 as a blocker: newly reachable nanoframe state (76, one PR across two rounds).
- 2.4 (12-07) and 2.6 (12-08): `static_assert` placement, and duplicate partial types.
- 5.10: a comment must not claim "exe-only" (58, 11-27).
- 11.7: the licence of a bundled third-party asset (88, 12-15).
- 2.10: raw offsets accepted while no type existed, blocked once one landed on the base (89, 12-17).
  One PR for the step from nit to blocker, explicit in the review; 122 (the typed pointer field) and
  124 r1 (types on the base all along, a blocker) have since applied the search it depends on.
- 8.8: a wall-clock limit that stops simulation code on one machine (124 r1, 12-30). Once, but a
  blocker, and the first under §8.
- 11.10: vendored third-party sources to be diffed against their named upstream commit (124 r1,
  12-30), held in *Not settled*.
- 4.11: a new resource ID unused elsewhere (88 r2, 12-16, checked only).
- 1.16: objects that become optional — NULL-tested readers, modules coupled, nothing lost (92, 12-18,
  checked only).
- 9.4: an include implying an ini read the module does not do (89 r3, 12-18).
- 4.12: patches inside replaced code honoured (102 r2, r3, r7, 12-22..12-24). One PR, three rounds.
- 5.13: the automatic switch note (102, nine rounds, 12-22..12-26). One PR and one false match, but it
  set the state every time it appeared.
- 7.8: network guards pass honest messages and cover every path (107, 12-23).
- 9.5: dead code and leftovers (102, 117; 12-22..12-27).
- 11.3 as a blocker: undisclosed registry and system-setting changes (102 r1, 12-21).
- 12.1: scope, which never fired. Its only remark was withdrawn; 107 r2 used it only to accept a
  narrower fix.
- 8.7: helper threads' hand-overs ordered safely (121, 122; 12-27..12-28). Checked in two PRs on one
  subsystem, the pathfinder; fired once, as a comment nit.
- 11.9: compiled shaders matched to their sources and regenerated after a merge (115 r3, 123; 12-29).
  One pair of overlapping PRs.
- 3.4's retired part: a test run asked for (116 r2, 12-28), once, where the reviewer had no data.
- Left this list since 12-18, because they fired again: 1.3 as a blocker (65, then 115 r1); 1.7 (62,
  then nits 102 r3 and 118); 1.13 (85, then 107 r1); 1.14 (88, then 115 r2); 1.15 (89 r4, fixed in 89
  r5; 102 r10 is related); 4.10 (84, then 102 r7); 6.2 (76, 89, then 96 and 109); 8.6 (84, then 101,
  102 r5, 114); 9.3 (91, then 95, 104, 109, 110); 11.1 (80, 91, then 95, 104, 107, 121); 11.4 (67, then
  102); 11.8 (91, then 95); 2.11 (89 r3, 92, then 96, 120); 5.5 (56, then checked in 102, 104, 107,
  121, and nits on developer builds in 102 r3, r5); 4.7 (checked again 89 r4, then nits 96, 102 r3,
  107 r1).
