# Extractor replacement building

Select one constructor, choose a Moho or T3 extractor from its build menu, and
place it with the usual building controls. The normal nanoframe follows the
pointer. If its footprint overlaps one or more eligible owned lower-tier
extractors, the constructor reclaims all of them, then builds the exact extractor
selected in the menu. Empty-ground placement retains normal build behavior.

There is no automatic upgrade from simply hovering or clicking an extractor.
Without a selected build item, TA's selection, Shift selection, contextual
repair/guard and explicit orders retain their normal behavior in both mouse
interfaces, on the battlefield and megamap. No bypass modifier is needed.

## Footprints and supported units

Placement validity is checked within the chosen footprint; it is never shifted
automatically. Partial overlap allows precise placement on large metal patches.
Every completed, owned, reclaimable lower-tier extractor overlapping that footprint is included
once. Reclaims start with the exposed outside layer of those extractors, choosing
nearer mexes first within each layer, and then work inward before the replacement
build. The originally found extractor participates in the same ordering instead
of always being reclaimed last. Owned stationary neighbours outside the chosen footprint
are considered when identifying the pack's exposed edges, but are never added to
the reclaim list. Adjacent extractors outside it are untouched.

This is geometric ordering of the requested reclaims, not a native terrain or
reachability calculation. If all chosen mexes are buried behind buildings outside
the new footprint, the patch cannot open an entrance without reclaiming extra
buildings; it retains deterministic nearest-first ordering in that case. Choose a
replacement position that reaches the pack's edge or clear an entrance first.

Any other owned stationary building overlapping any part of the footprint makes
the placement invalid and red. This includes owned non-extractor buildings,
equal/higher-tier or unsupported extractors, and unfinished extractors.
This rule checks the entire footprint, independently of the unit under the mouse.
Ordinary and Shift clicks on that blocked placement do nothing: no orders are
issued and no existing upgrade group is cancelled. Build mode remains active
for repositioning. Windmills and other non-extractor buildings are never reclaimed.

Other players' occupants remain subject to TA's native placement and visibility
rules. The upgrade checks do not clear their yard-mask bits or refuse placement
based on their presence. With live LOS, hidden enemy buildings on explored ground
therefore do not change the preview or swallow a click that TA would accept.
Foreign occupants also do not influence the edge-first reclaim order. Once a
building is visible, the native placement check can block it normally. No allied
or enemy building is added to a reclaim group.

Friendly mobile units retain construction move-aside behavior when
`CONSTRUCTION_KICKOUT_ENABLE` is enabled; they are never reclaimed. Native terrain,
water depth, features, slope, build-menu and build-limit restrictions still apply.
An underwater replacement may require deeper water than the old extractor.
Previews issue no orders and leave the map and unit definitions unchanged.

ARM and CORE land/underwater families support T1 to T2, T2 to T3 and direct T1 to
T3, including cross-faction replacements. A captured or gifted constructor uses
its own numbered GUI build pages. Selecting a Moho retains that exact type even when
the constructor also has a T3 extractor.

Build-menu authorisation reads the constructor's `<UnitName><n>.GUI` pages.
Extractor options supplied only through download TDFs are not recognised by this
helper and retain TA's native placement behaviour.

## Queues, rows and grids

Clicking without Shift replaces the constructor's previous orders. Shift appends
the reclaim/build group, or cancels the remaining tracked group at that exact
position and extractor type. Cancellation still works after the old extractor
has been reclaimed. Native reclaim/build commands perform all work and refunds.
Ordinary queued builds at nearby positions or of other types do not suppress a
new upgrade. An exact protected replacement restored without grouping metadata
is retained rather than duplicated; use Stop to cancel and reissue that group.

The building-row key applies these checks and reclaim/build handling to each
planned position on both map views; mouse-wheel spacing is retained. Extractor
placement stays in row mode over existing buildings instead of switching to rings.
Upstream's [grid building](https://github.com/tanvanman/TADR/pull/66) uses the same
native placement dispatcher for each cell. Its normal row mode, including
diagonal rows, remains available; Alt requests grids with a non-Alt line binding.
A physical mouse hit outside a virtual row/grid
cell has no effect on that cell's footprint.

Tracked replacement builds are protected from build-only queue dragging/deletion
so their reclaim prerequisites cannot accidentally be left behind. Save games
retain native orders but not the local grouping metadata. After loading, a reclaim
followed by a compatible extractor build is conservatively protected too; use Stop
to cancel/reissue a restored group. This can include a matching sequence queued
by hand.

Placements are rechecked on click. If a previously valid site becomes blocked,
no upgrade is issued, no native success sound is played, and placement mode stays
active. A partial native insertion failure removes the newly inserted group
rather than leaving destructive reclaim work without its build.

Shift preserves the constructor's earlier orders if insertion fails. A non-Shift
request replaces the native queue as soon as its first command is issued; if a
later insertion fails, removing the incomplete group cannot restore the already
replaced queue and may leave the constructor idle. Reissue its orders in that
case. Failures detected before native dispatch leave the previous queue intact.

## Configuration and compatibility

`MEX_UPGRADE_ENABLE` is explicitly defined in all seven mod headers. Escalation
enables it; ProTA, OTA, TAZero, BTA, Mayhem and Twilight disable it. It requires
`TA_HOOK_ENABLE`. Enabled builds also honor `MexUpgrade=FALSE` in the mod INI's
`[Preferences]` section after restart.

The preview and prepared-build call sites and native acceptance/refusal
continuations are checked before installing either hook. If either hook cannot
be installed, this feature stays disabled. Ordinary map clicks and native hover
cursors are not hooked by this feature.

The patch uses existing native order commands, adds no network packets and
changes no recording formats. Replay playback never issues upgrades.

## Validation

Portable tests execute the production footprint planner, prepared native-call
wrappers, human build-menu discovery and transactional queue logic with native
boundaries mocked. Cases cover all 24 faction/terrain/tier combinations, installed
ESC constructor menu fixtures, exact types/offsets, multiple extractors, footprint
edges, stale mouse hits, moving units, blocked Shift clicks, cancellation, restored
queue protection, rollback and disabled profiles. Dense-pack queue cases cover
constructors approaching from every side, larger packs extending outside the new
footprint, unequal mex footprints, anchor-first and anchor-middle ordering, stable
unit-slot ties, unchanged map data and rollback at every reclaim/build insertion.
Row routing tests cover both map views and short synthetic click messages.
Visibility regressions compare native placement with the upgrade enabled and
disabled, including hidden and visible foreign buildings, mixed footprints,
plain extractor placement, Shift clicks and unchanged reclaim ordering when
foreign occupants appear outside the footprint.

A separate Win32 MSVC fixture executes the prepared-click wrapper at the native
call/return addresses to check stack cleanup, feedback and refusal continuations.
Native graphics, terrain/pathfinding and multiplayer still require in-game
confirmation on the current build.
