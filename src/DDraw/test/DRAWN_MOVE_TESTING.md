# Drawn move formations: play-test checklist

This feature is implemented in tdraw.dll. Use the DLL matching your mod; keep
its existing recorder DLL. It is on by default when compiled in; a player can turn
it off with `DrawnMoveFormations = FALSE` in the `[Preferences]` section of the
active mod INI. `DrawnMovePreview = FALSE` in the same section hides the green
squares and does not change what is ordered. Both are read once, so restart the
game after changing them.
Escalation includes this feature; the other six shipped profiles exclude it.

Select two or more completed mobile units. Hold Alt and the usual movement
mouse button on empty ground, draw a line or curve, then release the mouse
button: Alt+left drag in the left-click interface, Alt+right drag in the
right-click interface. Green squares show one destination per unit. An Alt-drawn formation
replaces current orders; hold Shift when releasing it to append destinations
to the existing queues. Explicit Move (M) uses the left mouse button in either
interface. A short Alt-click still issues a group move.

The formation key is set on the Ctrl+F2 Controls page ("Formation Key", default Alt,
saved as `DrawnMoveKey`). Formations then start with that key instead of Alt, and Alt
becomes an ordinary key that cancels a drawing in progress. It must differ from the
Autoclick Key (default X): while that key is held no formation starts and the right
click is swallowed. Close the menu with OK or Esc, not by pressing Ctrl+F2 again: a key
field that is still selected then records Ctrl (all key fields, existing behaviour).
Closing with Esc also clears the unit selection: the menu takes only the key press, and
the Esc character that follows reaches the game, which deselects (existing menu
behaviour, not changed by this feature).

Every selected, finished mobile unit that can move takes part, commanders included.

Destinations are filled nearest first: the position nearest the group goes to
the closest unit, then the next nearest, out to the farthest, and orders are
sent in that order. Two units whose paths would cross swap destinations, so the
group keeps its left/right order. Exception: when the whole group stands in a
single file and the line runs on ahead of it, the front unit takes the nearest
position and the rear unit the farthest, so the rear units walk past the front
ones. "Single file": no two units side by side relative to the group's long axis;
"ahead": every position lies beyond the front unit, the line runs within about
27 degrees of the file and its middle within 25 degrees of straight ahead. The cost:
the rear unit has the longest way to go, so a long file takes longer to form. Measured
in game with 16 Flash, two marches, one run per rule: 884 and 875 game ticks with this
rule, against 506 and 585 with an earlier version in which the rear unit took the
nearest position. The total straight-line distance was the same and the units showed no
extra delay from passing each other: the extra time is the longest single trip.

Without Alt, movement and selection retain their normal controls. In
particular, Shift-click and Shift-drag can add units to the selection, and
ordinary Shift movement commands remain queued.

Esc while drawing cancels the line and keeps the selection. This is for Esc without
Alt (let go of Alt first, or use another formation key): Alt+Esc is a Windows window
switch, which takes the focus away from the game (not tested here). If the map scrolls while
you draw (cursor at the screen edge), the line and its preview follow the cursor over
the ground, also while the mouse is still. On the battlefield, orders and preview
squares over water use the sea surface, as an ordinary click does.

**Known issue, full-screen megamap over water:** ordinary clicks and formations both
land north of the cursor, by about half the water depth. TADR's existing megamap
position code (`MegaMapControl::ScreenPos2TAPos`, which this feature calls but does not
change) finds the map position using the seabed height. In game, on a test map with
water 65 height units deep, formations landed about 31 map units north (a build square
is 16), and ordinary clicks 20 to 31 north depending on the depth. The green squares are
drawn where the orders really go, so over that deep water they appear about 8 screen
pixels above the line you draw (at that map's megamap scale).

Drawing is supported on the normal battlefield and the full-screen megamap.
The small minimap retains its existing controls. Switching views while drawing
cancels the pending gesture.
Destinations are equally spaced along the drawn path. A short or tightly curved
stroke can pack large units too closely; draw a longer line for more spacing.
The engine still handles terrain and pathfinding, so blocked or unreachable
positions may prevent an exact formation. Units move individually; they do not
maintain the wall while travelling. No new network packet types are introduced.

## Automated checks

From the repository root, on Windows (MSVC is found through vswhere; no
project setting is changed). The runner also has a g++ path with ASan/UBSan for
Linux, which has not been run since the MSVC support was added:

```
python src/DDraw/test/run_drawn_move_tests.py                  # geometry + input, all 18 build variants
python src/DDraw/test/run_drawn_move_tests.py --quick          # input: the 4 shipping variants only
python src/DDraw/test/run_drawn_move_tests.py --bench          # also the timing benchmark
python src/DDraw/test/run_drawn_move_tests.py --dll src/DDraw/Public/tdraw.dll   # also check a built DLL
```

- `drawn_move_geometry_test.cpp`: spacing along the stroke; nearest-first fill;
  the column march and each of its conditions; seven cases recorded in live runs;
  no crossing paths over 300 random groups (the original assignment produced
  29,415 on the same set) and 300 random walls beside random files; front to back
  order on 300 random single files; determinism; 1500-unit groups.
- `drawn_move_input_test.py`: the production `DrawnMove.cpp` against
  `drawn_move_test_engine.h` in both mouse interfaces, battlefield and megamap,
  feature on/off, debug/release, preview on/off. Includes the right-click
  interface regression (Alt+right drag over the arrow cursor), the megamap
  regression (hover refresh only behind `WantsPress()`), the
  eligibility regression (Hold Position and Roam units take part), order and
  preview height over water and hills (the fake engine picks on the surface, as
  the game does, while its terrain height is the seabed), Esc during a drag (the
  Esc character must not reach the game) and the line following a scrolling map.
  It also compiles the Ctrl+F2 key field's input handler with the switch on and
  off: Alt is accepted only with it on.
- `drawn_move_bench.py`: optimised timing of the module's own work.

The adapter tests use temporary copies of the selected profile header to cover
enabled and disabled modules. Production feature choices remain explicit in
the seven mod headers. Windows builds and binary-marker checks validate the
selected profile independently of these adapters. MSVC builds use run-time
checks and the checked debug runtime instead of ASan.

## Performance

The feature adds nothing to the simulation tick. It runs only in the window
procedure (input) and the frame overlay. `drawn_move_bench.py`, MSVC x86 /O2,
fake engine calls (so TA's own order handling is not included; figures vary by about
a quarter between runs):

| when | cost |
|---|---|
| idle, every window message | ~0.03 us |
| during a drag, per mouse move | 1.4-5 us (1500-5000 local slots) |
| during a drag, per frame (preview) | 11-30 us |
| release, 24 / 100 / 250 units | 0.07 / 0.61 / 2.9 ms |
| release, 500 / 1000 / 1500 units | 12 / 22 / 25 ms |

In game, single player, one run: after releasing a formation of 218 units the longest
wait for a game tick was 50 ms, against 52 ms after one ordinary group move of the
same units and 51 ms in a quiet stretch (a normal tick is 33 ms; the measurement
itself jitters by about 17 ms).

A formation sends one move per unit through TA's normal selected-unit
dispatcher, instead of one group move. Each is an ordinary order the player
could give by hand; no packet type changes. The network cost of that, compared
with one group order, has not been measured.

## Required in-game checks before declaring ready for release

- Both left-click and right-click interfaces: normal clicks and Alt-drawn
  straight lines, curves, reversed strokes, and very short strokes; two units
  and large groups. Right-click interface: Alt+right drag on plain ground
  (arrow cursor) draws a formation; Alt+right on a unit, wreck or feature keeps
  its native order; plain left drag still box-selects.
- Ordering: draw a wall in front of a blob: units keep their left/right order,
  paths do not cross, the nearest positions are reached first. Then draw a line
  straight away from a single file: the front unit takes the nearest position,
  the rear unit the farthest. A block of units must not do this.
- Select a commander (and any Hold Position unit) with other units: it takes a
  position like the rest.
- In both normal view and megamap, confirm the preview matches the release destinations at multiple resolutions,
  on slopes, near water, near map boundaries and while edge-scrolling.
- Alt-drawn formations replace current orders. Shift+Alt queues a distinct
  destination for each unit without clearing older orders. As with a native
  click, Shift at the release decides: pressing or releasing it mid-drag counts.
- Without Alt, Shift-click/Shift-drag adds units to the selection and ordinary
  Shift movement commands still queue. Neither starts a formation.
- Alt+Shift over an existing move-order marker starts a queued formation;
  Shift without Alt retains the existing queued-order drag control.
- Explicit Move exits after an ordinary release, and stays prepared while Shift
  is held; releasing Shift afterwards returns to STOP, as after a native click.
- On the megamap, short Alt-clicks send one group order, Alt-drags send no
  orders until release, and unit-icon clicks retain selection/attack/guard
  behaviour. Check
  that selection boxes and double-click camera movement still work.
- Test megamap curves near map margins, income/command panels and on slopes.
  The cursor and green markers must follow the pointer (over water the markers sit
  north of it: the known issue above); leaving the map cancels.
- Clicks on enemy/friendly units still attack/guard/select normally. Building
  placement, line building, whiteboard drawing and Shift-dragging existing queued
  orders retain their controls. A single selected unit retains stock controls.
- In both views, end a line on one of the selected units, on a damaged or unfinished
  friendly unit and on an enemy, with builders in the group: every unit still moves to
  its own position.
- Escape, another command/hotkey, the mouse wheel, the other mouse button,
  moving into the UI, loss of focus and capture loss cancel without sending an
  order. The next click must work; the original group must stay selected. After a
  focus loss with the button released outside the window, hover works again at once.
- Check Alt-key release after a formation does not activate a system menu, and
  native Alt+Tab/Alt+F4 behaviour remains available under Windows and Wine.
- Selection changes, a selected unit dying or being transferred, entering the
  other map view, a replay, a spectator view or a new game cancel the old gesture.
- Mixed selections: buildings and incomplete units must not receive formation
  orders, and the complete original selection must be restored.
- Two-player game: inspect the destinations/queues from both clients. Verify
  the normal selected-unit dispatcher emits one move for each intended unit,
  no commands reach other units, and no desynchronisation occurs.
- Record that game and replay it on both clients, including Shift queues.
- Disable DrawnMoveFormations and confirm stock input is restored.
- Ctrl+F2 Controls: set "Formation Key" to another key, close the dialog, and
  draw with it; Alt alone must no longer start a formation. Set it back to Alt
  (pressing Alt in the field must work) and restart the game: the key is kept.
  Only Formation Key and Snap Override take Alt.

Multiplayer/replay behaviour and terrain projection require the actual game;
geometry tests and a successful DLL build do not establish these properties.
