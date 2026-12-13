# Give orders during factory construction

Select an owned factory while it is being built, then use its normal build menu
to queue production. You can also select an individual mobile unit being built
inside a factory and use its normal orders menu. Constructors show their normal
build pages, so their first buildings or assistance orders can be planned before
they leave the lab. Units expose only the commands their type normally supports.

Move, attack, patrol, guard, construction and other ordinary queued orders wait
behind the native construction order. Shift appends orders; a normal click
replaces the future queue. Stop clears future work without cancelling the unit's
construction. Native settings buttons keep their normal behavior. Individual
movement/fire settings and squad assignments are preserved when the unit finishes.

An individual unit's queued orders take priority over the factory's rally queue.
Without individual orders, the factory's usual rally/Park clearance behavior remains.
Settings that have not been changed for the individual unit still inherit the
factory's settings normally. Production, factory release and construction costs
remain native.

Both factions use their existing menus and artwork. Battlefield and megamap
click/rectangle selection, counts, deselection, squad recall, category/same-type
selection, cycling and TDraw's screen/type filters include eligible unfinished
factories and products. Normal membership and Shift/additive rules remain;
switching to an army removes a nonmatching unfinished factory immediately.
There is no additional overlay or shortcut.

Unfinished units cannot be gifted through the Share dialog. A mixed selection
still shares its completed units normally and leaves unfinished entries selected
with their construction and queues intact. TA's remote give packet cannot
represent a fractional build state safely, so sharing becomes available only
after construction finishes.

## Eligibility and configuration

`FACTORY_PREQUEUE_ENABLE` is explicitly defined in all seven mod headers.
Escalation enables it; the other six profiles disable it. A zero removes all new
engine hooks and leaves original selection and command behavior in place.

Only live units owned by the local human player are eligible. Factory products
must have a mover, a protected native GetBuilt order naming their factory, and a
matching BuildingBuild production order on that owned, completed factory while
construction is ongoing. Combat units need no build pages; constructors retain
their own build menu. Carriers unrelated to that factory, transfer cooldowns,
foreign units, dead slots, other unfinished structures, watchers and replay
playback retain their native restrictions. Newly placed zero-health frames
become eligible after construction has actually begun.

## Native integration

Eighteen checked selection/menu gates cover the native cursor, click, rectangle,
selection retention, build menu, selection loops, cycling and squad/category
queries. Seventeen complete transfer/transport guard spans are also checked.
A factory product is attached through TA's carrier link during production; the
child-specific continuations accept that verified relationship without changing
transport flags or allowing unrelated transported units through. The native
membership, type-mask, screen and additive-selection branches still run.

GetBuilt remains protected at the front of ordinary work. TA's normal order
insertion performs all queue changes; no replacement queue or construction
progress writes are introduced. At GetBuilt completion, a checked continuation
skips the factory's extra rally/default Park only when the individual product
already has its own pending orders. The internal BeCarried attachment order is
not player work: an untouched product keeps the native rally/Park path that
clears the factory. The attachment order normally has no target: native
order construction clears targets unless the action has the target-reference flag.
Native activation, release, order removal
and completion effects still run.

Native movement/fire-setting handlers and squad assignment record which choices
were made for the individual product. Checked completion continuations preserve
only those choices; other settings follow the native inheritance path. This
bounded, synchronized metadata is tied to the world, unit and construction-order
identity. Factory birth, completion, save-load order restoration and shutdown
clear it. No packet, unit, order or save-record layout changes.

Saved native queues remain usable after loading. Individual setting exceptions
are not serialized: after loading an unfinished product, change its setting
again to preserve that choice over the factory's eventual inheritance.

All original splice bytes, relevant comparison/guard spans and continuations
are checked before any hook is installed. A mismatch logs a refusal and leaves
the feature disabled. Installation failure rolls back the hooks; shutdown removes
them in reverse order. Eligibility uses integer IEEE-754 inspection to preserve
native x87 comparison state.

The new sites are separate from Recorder's build-menu hooks at `0x41AB5D` /
`0x41B7A4` and per-unit hook at `0x48ADF0`, UnitTypeLimit's same-type patches at
`0x48BE08` / `0x48BE22` / `0x48BF1E`, and MinimapExpand's bytes at `0x48C50F` /
`0x48C789`. The save-load reset at `0x43A420` belongs to the saved-order TDF
constructor, separate from normal order insertion and packet decoding.

A checked per-unit filter in GiveSelectUnits at `0x493441` skips unfinished
entries through the native loop continuation at `0x49348B`. This is after
ShareGuard's seven-byte entry hook at `0x4933E0`; it does not overlap that hook
or change capture, ownership packets or selection. Completed entries retain
the native flight, cargo, carrier and commander filters. Integer inspection
accepts both zero representations without changing the x87 state.

## Validation limits

The portable ASan/UBSan suites exercise production eligibility, factory/product
selection routes, settings/completion routing, original-byte preflight, install
rollback and compiled-out behavior. Actual TDraw selection/filter/count functions
are tested with finished and unfinished combat units and constructors. The optional
`--engine` check compares the independent signature snapshots with a PE file
without launching or attaching to the game.

Win32 fixtures execute reviewed selection, queue insertion, GetBuilt completion
and setting-handler instructions through the real hook framework. They use
rebased memory and controlled bridges for unrelated native services. They verify
selection changes before another tick, ordinary queues behind protected GetBuilt,
real GetBuilt → BeCarried factory queues, native constructor target clearing,
default Park/rally and individual orders overriding factory rallies, settings
preservation, native fallback,
registers, stack/x87 balance and unchanged construction fields. These fixtures
do not run TA or simulate a complete battle.

The share fixture executes the native per-unit loop against a mixed selection:
unfinished factories and products are skipped, finished units still reach the
give call, and selection, queued orders and build fractions remain unchanged.

Windows builds cover enabled/disabled configurations and Windows 7 imports.
In-game mouse targeting, factory scripts, construction-to-production behavior,
multiplayer and replay behavior still need game testing.
