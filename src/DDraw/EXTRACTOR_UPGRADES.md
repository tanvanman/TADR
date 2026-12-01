# Extractor upgrades

`MEX_UPGRADE_ENABLE` is an explicit build-time choice in every mod header.
Escalation enables it; ProTA, OTA, TAZero, BTA, Mayhem and Twilight disable it.
It requires the existing `TA_HOOK_ENABLE` input hooks. An enabled build also
honors `MexUpgrade=FALSE` in the mod INI's `[Preferences]` section after restart.

Select one compatible constructor and hover an owned extractor. The replacement
nanoframe follows the pointer on the native building grid. Position it, then use
the usual command button to issue the upgrade. The strongest extractor in that
constructor's actual build menu is used. A gifted or captured constructor uses
its own faction and build menu.

Alternatively, choose an extractor in the build menu. Placing it over owned
lower-tier extractors queues reclaiming them before building that exact selected
type. The existing building-row key applies the same behavior to every planned
position; mouse-wheel spacing is retained. Extractor placement stays in row mode
when the pointer is over an existing building. Other building tools retain rings.
Hover placement, menu placement and rows work on the battlefield and megamap.

ARM and CORE land and underwater families support T1 to T2, T2 to T3 and direct
T1 to T3. Constructor build menus and native build restrictions still apply.
In particular, an underwater extractor can require deeper water than the old
one it replaces.

Only the exact chosen footprint is checked. Partial overlap permits precise
placement around large metal patches. All owned, reclaimable stationary
buildings inside that footprint are cleared before the anchor extractor and
replacement build. Buildings outside it are not reclaimed. Equal/higher-tier
or unrelated extractors, enemy/allied buildings and invalid terrain remain
blocked. Friendly mobile units use the existing construction move-aside behavior
when that feature is enabled; they are never reclaimed. Previews issue no orders.

Shift appends an upgrade or cancels the remaining tracked reclaim/build group at
that position. Clicking without Shift replaces the constructor's previous orders.
Native reclaim/build commands perform all work and refunds. Saving retains those
native commands but not the local grouping metadata; use Stop for a restored
clearance group.

The patch does not add network packets or change recording formats. It uses
existing native order commands, and playback never issues upgrades.

## Validation

Portable tests compile the production planner, native build/click wrappers,
menu parser, transactional queues and preview renderer with native boundaries
mocked. Cases cover all twelve faction/terrain/tier paths, captured constructor
menus, multiple old extractors, native preview height/metal state, moving
blockers, exact cancellation, rollback, disabled configurations and megamap
projection. Real engine terrain/pathfinding and multiplayer still require
in-game testing.
