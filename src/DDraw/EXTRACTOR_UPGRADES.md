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

## Clicks, Shift and native actions

Contextual upgrading deliberately replaces the ordinary order-click on an
eligible owned, completed extractor, **including a damaged extractor**. Damage
does not change the click back to automatic Repair. The nanoframe and footprint
preview identify the replacement and its position; TA's native hover cursor
depends on the selected mouse interface and does not determine this action.

| Action on an eligible extractor | Left-click-orders interface | Right-click-orders interface |
| --- | --- | --- |
| Upgrade now, replacing previous constructor orders | Left-click | Right-click |
| Queue an upgrade, or cancel the tracked upgrade at the same footprint | Shift + left-click | Shift + right-click |
| Native selection or contextual action | Hold Alt while clicking | Left-click still selects normally; hold Alt for a native right-click action |
| Native additive selection | Alt + Shift + left-click | Shift + left-click |

In the left-click-orders interface, Shift + left-click on an eligible extractor
queues an upgrade rather than adding the extractor to the selection. Use
Alt + Shift + left-click to add it instead. Hold Alt until the click is complete.
This bypass also applies on the megamap and hides the contextual upgrade preview.
Ctrl also bypasses this shortcut, but retains TA's separate Ctrl-click meaning;
Alt is the documented way to request the original click.

To repair, guard, reclaim or move explicitly, choose the normal order button or
shortcut (for example, **R** for Repair or **G** for Guard), then target as usual
for that interface. Explicit orders bypass contextual upgrading. Outside an active
upgrade preview, other targets keep their native behaviour. Unfinished extractors,
incompatible constructors, multi-unit selections and native selection drags on
the megamap also retain their native behaviour.

While an upgrade preview is active, moving directly onto a non-extractor building
shows a **red, invalid footprint** while the original extractor is still overlapped.
Ordinary and Shift clicks are ignored there: they neither reclaim the pointed
building, repair/select it, nor cancel a queued upgrade. Move back to an eligible
extractor or nearby empty ground to continue placement. An eligible extractor
under the pointer can become the new anchor. Other unit hits, including another
constructor, drop the preview and keep their native clicks; hover an extractor
again to rearm after that. These rules apply on both map views.

Use single clicks to place upgrades. In the left-click-orders interface, native
double-click selection still runs after the first upgrade click and may change
the selection. With the same constructor selected, Shift + double-click can queue
the upgrade and then cancel it on the second release.

Alt bypasses the contextual hover shortcut. It does not disable the footprint
clearance described below when an extractor is explicitly chosen in the build
menu or row tool.

## Building from the menu or in rows

Alternatively, choose an extractor in the build menu. Placing it over owned
lower-tier extractors queues reclaiming them before building that exact selected
type. The existing building-row key applies the same behavior to every planned
position; mouse-wheel spacing is retained. Extractor placement stays in row mode
when the pointer is over an existing building. Other building tools retain rings.
Hover placement, menu placement and rows work on the battlefield and megamap.

Choosing a Moho/T3 extractor in the menu uses the same red-footprint refusal when
the pointer is on a non-extractor building overlapping that placement. Ordinary
and Shift clicks do nothing there, and the selected build mode remains active.
Move off that building to continue; the exact extractor selected in the menu is
retained. Menu placement also still allows building on empty ground.

If combined with [the grid-building change in PR #66](https://github.com/tanvanman/TADR/pull/66),
each grid cell also uses the native placement dispatcher. With both features
enabled, an explicitly selected extractor grid therefore clears owned lower-tier
extractors and reclaimable buildings under each cell, just like menu placement
and rows. Alt used for that grid does not bypass this explicit footprint clearance
or the red-building refusal. The refusal is scoped to each requested footprint:
a mouse hit outside a row/grid cell cannot block that unrelated cell.

ARM and CORE land and underwater families support T1 to T2, T2 to T3 and direct
T1 to T3. Constructor build menus and native build restrictions still apply.
In particular, an underwater extractor can require deeper water than the old
one it replaces.

Only the exact chosen footprint is checked. Partial overlap permits precise
placement around large metal patches. All owned, reclaimable stationary
buildings inside a valid footprint are cleared before the anchor extractor and
replacement build. Directly pointing at a non-extractor building instead refuses
placement as described above. Buildings outside it are not reclaimed. Equal/higher-tier
or unrelated extractors, enemy/allied buildings and invalid terrain remain
blocked. Friendly mobile units use the existing construction move-aside behavior
when that feature is enabled; they are never reclaimed. Previews issue no orders.

Shift appends an upgrade or cancels the remaining tracked reclaim/build group at
that position. Clicking without Shift replaces the constructor's previous orders.
Native reclaim/build commands perform all work and refunds. Saving retains those
native commands but not the local grouping metadata; use Stop for a restored
clearance group.

Tracked upgrades protect their replacement build from build-only queue dragging
or deletion, so reclaim cannot accidentally be left behind. After a save/load,
when the old target reference is gone, a reclaim immediately followed by a known
upgraded extractor build is conservatively protected too. This can include a
matching sequence queued by hand; use Stop to cancel/reissue such a restored
queue. With a live target, the fallback requires a compatible lower-tier
extractor and an overlapping replacement footprint.

Prepared placements are checked again on click. If the footprint becomes blocked
after a valid preview, no upgrade is issued, no success sound is played, and
placement mode stays active so the site can be repositioned.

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

Click-routing cases include healthy and damaged targets, both mouse interfaces,
both map views, Shift append/cancel, Alt and Ctrl native fallthrough, explicit
Repair/Guard/Reclaim/Move, and the other mouse button/release phases. Prepared
preview colour reset and rejection after a previously valid preview are tested
through the actual native-call wrappers. Native rendering and sounds still need
in-game confirmation on the isolated branch.

Hover-to-other-target regressions cover red, refused building hits, native clicks
on constructors, foreign units, equal-tier/unsupported/unfinished extractors and
stale hits. Both mouse interfaces and megamap release routing preserve existing
queues under blocked ordinary and Shift clicks. Normal building clicks without
an active preview, empty-ground positioning, compatible-anchor retargeting and
explicit-menu footprint clearance remain covered. Menu parity tests cover all
twelve faction/terrain/tier paths, exact selected types, ordinary/Shift refusal,
unchanged queues and mouse hits outside virtual row/grid cells.
