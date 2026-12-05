# Queue production before a factory is finished

Select an owned factory while it is being built, then use its normal build
menu to queue units. Ordinary quantity controls, Shift clicks, removals and
Stop remain available. Production begins after the factory completes.
Both factions' factories use their existing menus and artwork; no additional
overlay or new shortcut is introduced. Battlefield and megamap click/rectangle
selection, selection counts and deselection include eligible unfinished labs.

`FACTORY_PREQUEUE_ENABLE` is explicitly defined in all seven mod headers.
Escalation enables it; the other six profiles disable it. A zero removes its
engine hooks and leaves the original selection and menu behavior in place.
Only a live, owned, stationary factory with a build menu is eligible. Mobile
constructors, other unfinished buildings, allied/enemy units and replay
playback retain the existing restrictions. Newly placed zero-health frames
become eligible after construction has actually begun.

## Native behavior

Six checked selection/menu gates allow an unfinished factory through TA's
normal cursor, click, rectangle, selection-retention and build-menu paths:
`0x48D34E`, `0x48C85E`, `0x48C4C7`, `0x48C9D2`, `0x48AE31`, and `0x41AD02`.
Preflight verifies the exact original branches, preceding remaining-build
comparisons and zero constants before installing any hook. Native ownership,
transfer-cooldown and transport guards stay in place. Hook installation fails
closed on incompatible code. Shutdown removes the hooks in reverse order.
The per-unit tick gate at `0x48AE31` keeps the selected flag set across ticks;
the native build-card handler at `0x41ABE5` otherwise rejects clicks even when
the cached factory menu remains visible.
The predicate inspects the remaining-build fraction as integer IEEE-754 bits,
so selection callbacks do not disturb the native x87 comparison state.

The feature does not write health, remaining construction, unit definitions,
production queues or script/wake fields. The native menu handler at `0x41AA00`
uses `AdjustBuildCount` at `0x43B0B0`, which appends ordinary production orders
behind the factory's existing **GetBuilt** order. Its native handler at
`0x402DA0` waits for construction to finish. `FinishConstruction` clears the
remaining fraction, and the native dispatcher removes GetBuilt before
executing queued production. Normal quantity edits and Stop retain the
protected GetBuilt order; no full queue clear is introduced.

The new hooks are separate from Recorder's existing build-menu hooks at
`0x41AB5D` and `0x41B7A4`. No new packets or recording format are introduced.
Native factory queues belong to the owning client; subsequent production uses
the game's ordinary creation/completion effects.

## Validation limits

`test/factory_prequeue_test.py` exercises read-only eligibility, all six branch
continuations, original-byte preflight, failed hook installation/rollback and
compiled-out behavior with mocked native bridges under ASan/UBSan. Its optional
`--engine` argument checks the reviewed byte snapshots against a PE file without
launching or attaching to the game.

The Win32 fixture `test/factory_prequeue_native_test.py` executes the reviewed
per-tick selection and build-card checks through the real hook framework.
Test-only address relocation avoids Windows mappings at TA's retail addresses.
It reproduces the missing-tick-hook failure, verifies selection/card acceptance
after the fix, and checks fallback guards, registers, stack balance and unchanged
construction fields. It does not run TA or simulate production queues.

Windows builds cover enabled and disabled feature configurations and Windows 7
import compatibility. Actual selection, queue persistence, construction timing,
factory scripts and multiplayer behavior still need in-game confirmation.
