# Queue production during factory construction

Click an owned factory while it is being built, then use its normal build menu
to queue production. Quantity controls, Shift clicks, removals and Stop work as
usual. Production begins after the factory completes. Both factions use their
existing menus and artwork; there is no overlay or new shortcut.

## Selection rules

- **An unfinished factory is selected only by clicking it**, in the main view or
  on the megamap. With other units selected, the click does what it does on any
  unfinished unit: it orders them to help where the left button gives orders, and
  deselects them where the right button does, so that a second click selects the
  factory.
- **A double-click on an unfinished factory never selects the others of its type.**
  In the main view TA ignores the second press, so it is one click. On the megamap
  it selects that factory alone, whatever was selected before.
- **A selection box, hotkey, squad, category, same-type selection or TDraw filter
  never adds one.** These act on groups. An unfinished factory in the group would
  replace the build menu of the constructor or finished factory beside it, take a
  rally point from the group's move order, and be destroyed by its self-destruct.
- **A hotkey, squad or category selection also drops one that was clicked before**,
  with or without Shift, so that it is never mixed into the new group. A plain box
  drops it too. A Shift box follows the normal Shift rules: it is toggled off inside
  the box and kept outside. A squad number given to a clicked factory is kept, and
  works once the factory is finished.
- **A mobile unit being built inside a factory is never selectable.** Boxing or
  clicking around a producing factory selects the factory and shows its build menu,
  as in the original game. The unit takes the factory's rally orders and settings
  when it is finished. A megamap double-click on the unit still selects the finished
  units of its type, but not the unit itself.

An unfinished factory cannot be gifted through the Share dialog. A mixed selection
still shares its completed units normally and leaves unfinished entries selected
with their construction and queues intact. TA's remote give packet cannot
represent a fractional build state safely, so sharing becomes available only
after construction finishes.

## Eligibility and configuration

`FACTORY_PREQUEUE_ENABLE` is explicitly defined in all seven mod headers.
Escalation enables it; the other six profiles disable it. A zero removes all
engine hooks and leaves original selection and command behavior in place.

Only a live, stationary factory with a build menu, owned by the local human
player, is eligible. Mobile units, other unfinished structures, foreign units,
dead slots, watchers and replay playback retain their native restrictions. Newly
placed zero-health frames become eligible after construction has actually begun.

A type that stockpiles a weapon or can cloak is not eligible, even if it is a
stationary builder with a menu. Stockpiling (`BuildWeapon`, `0x402B70`) runs from
the secondary order queue and cloaking (`Cloak_On`, `0x403070`) from the head of
the main one; neither waits for construction. An unfinished silo could fill its
stockpile while it was being built, and an unfinished reactor could hide its
frame. In Escalation this leaves out the Retaliator, the Protector and the two
heavy fusion reactors.

## Native integration

Five checked gates let an eligible factory past TA's completion test on the click
route: cursor `0x48D34E`, click `0x48C85E`, build menu `0x41AD02`, and the two
places that clear the selected flag, `0x48C9D2` and the per-unit tick `0x48AE31`.
Native ownership, transfer-cooldown and transport guards stay in place.

The box gate `0x48C4C7` passes only a factory that is already selected. Without
Shift the native code has cleared the old selection before this point. The gate
`0x48D7E8`, in the camera-track mode's walk to the next unit, passes one too: the
native code then clears the old selection with its menu and moves on.

Four group gates deselect the factory and then take the native branch: select all
`0x48BDA2`, same type `0x48BEA2`, category `0x48BF8E` and squad `0x48DB48`. They are
needed because the native branch skips an unfinished unit for deselection as well as
for selection, which would leave the clicked factory in the new group. The on-screen list `0x48C030` and the selection by name `0x48D630`
clear every selected flag first, so they need no hook. The squad queries are not
hooked either.

The megamap's double-click selects the unit under the mouse and calls same type,
`0x48BE00`, whose first walk (`0x48BE41`) takes the type of an unfinished unit too.
The gate would then drop the factory for the finished ones, so
`MegaMapControl::DoubleClick` does not make that call for an eligible factory. For any
other unfinished unit it clears the flag again after the call: the engine clears it
only on the unit's next tick, and a paused game runs none.

A per-unit filter in GiveSelectUnits at `0x493441` skips unfinished entries
through the native loop continuation at `0x49348B`. This is after ShareGuard's
seven-byte entry hook at `0x4933E0`; it does not overlap that hook or change
capture, ownership packets or selection.

The feature does not write health, remaining construction, unit definitions,
orders, production queues or script fields; it writes only the selected flag and,
with it, the index of the unit whose menu is shown. The
native menu handler at `0x41AA00` uses `AdjustBuildCount` at `0x43B0B0`, which
appends ordinary production orders behind the factory's protected **GetBuilt**
order. Its handler at `0x402DA0` waits for construction to finish, and the native
dispatcher removes it before executing queued production. No packet, order or
save-record layout changes.

All original splice bytes, the preceding comparisons and the zero constants are
checked before any hook is installed. A mismatch logs a refusal and leaves the
feature disabled. Installation failure rolls back the hooks; shutdown removes
them in reverse order. Eligibility uses integer IEEE-754 inspection to preserve
the native x87 comparison state.

The sites are separate from Recorder's build-menu hooks at `0x41AB5D` /
`0x41B7A4` and per-unit hook at `0x48ADF0`, UnitTypeLimit's same-type patches at
`0x48BE08` / `0x48BE22` / `0x48BF1E`, and MinimapExpand's bytes at `0x48C50F` /
`0x48C789`.

## Validation limits

`test/factory_prequeue_test.py` exercises eligibility, every route's handling of
factories and of units on the pad, original-byte preflight, install rollback and
compiled-out behavior. Its optional `--engine` check compares the independent
signature snapshots with a PE file without launching or attaching to the game.
`test/factory_prequeue_selection_test.py` runs the actual TDraw megamap box,
filters, counts and deselection with the feature enabled and compiled out. It also
runs the megamap's click and double-click, against a model of `0x48BE00` that calls
the real gate.

`test/factory_prequeue_native_test.py` executes the reviewed native box, squad,
category, same-type, tick, build-card and sharing instructions through the real
hook framework, at rebased addresses. It covers a producing factory, a finished
factory and a constructor beside an unfinished factory, Shift boxes, and the stale
selection that remains when a group hook is removed. These fixtures do not run TA.

In-game mouse targeting, factory scripts, multiplayer and replay behavior still
need game testing.
