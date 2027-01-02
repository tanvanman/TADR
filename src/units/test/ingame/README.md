# Unit scripts tested in a running game

`abtest.py` starts one game with `tadr-cli` ([tadr-drive](../../../../.agents/skills/tadr-drive/SKILL.md)),
runs every test in it at once at the game's top speed, and prints one line a test. It then saves
that game and loads it in a second, and with `--join` plays four more on two machines. A full run
with the network games takes about ten minutes: some 320 tests.

```
python3 src/units/test/ingame/abtest.py --game <an OTA game folder>   # the first time: makes the instance unit-ab
python3 src/units/test/ingame/abtest.py                               # builds the DLL, runs everything
python3 src/units/test/ingame/abtest.py --only gun,sleep --no-build   # some tests, the DLL as last built
python3 src/units/test/ingame/abtest.py --only stock-                 # a group: every name that holds the text
python3 src/units/test/ingame/abtest.py --join <a second instance>    # the network games too
python3 src/units/test/ingame/abtest.py --join <it> --only network    # the first of them alone
python3 src/units/test/ingame/abtest.py --join <it> --only netcases,netfuncs   # everything Lua, from one machine to the other
python3 src/units/test/ingame/abtest.py --three                       # a build with three weapons a unit, as the engine has
python3 src/units/test/ingame/abtest.py --list                        # names them
```

It exits with 0 when everything passed, 1 when a test failed, 2 when the run itself broke. The trace,
the scripts it made, the scenario and the report are left in `abtest/` in the instance's folder
(`--out` to change it).

The DLL is built from a copy of this checkout's `src/` that the run keeps beside the instances
(`abtest-src/`), with the debug pipe. A switch is turned on in the mod's
config file only, and every mod has Lua off for now, so the run sets `LUA_ENABLE` and
`EXTRA_WEAPONS_ENABLE` to 1 in the copy's `config_<mod>.h` and nowhere else. A file is copied only
when it changed, so a second run compiles what you edited and no more.

`--three` builds a second copy (`abtest-src-three/`) with `LUA_ENABLE` alone, and
leaves out the tests of a unit with more than three weapons. The two builds reach a weapon's
target by different code: with `EXTRA_WEAPONS_ENABLE` that module stands at the engine's target
setter and asks the Lua script from there, and without it `LuaUnits.cpp` has a hook of its own.
Run both when you change either: 227 tests passed in five minutes on the second.

**Nothing made from the game's files is ever committed.** The unit types (a stock unit's `.fbi`
under a new name, a `.cob`, copies of its build menus), the Lua text written from a stock unit's
script, and a port by hand are all game content. The run writes them into the instance's game
folder under names of its own (`ZA..`, `ZK..`, `ZR..`) and takes them away at the next run. The
network games' types (`ZN..`) go into an archive, `zzabtest.ufo`, in both instances' game folders,
which the run takes away when it ends. The results go into the instance's `abtest/`, the recording
of the network game among them. Keep them out of the repository.

Run on Linux under Wine. The Windows build line is written and has not been run.

The host has a second suite that needs no game: `python3 src/units/test/host_test.py`, 529 checks.

## What it tests

**Cases: COB against Lua (`cases.py`).** A case is a small unit script written once, as data.
`program.py` turns it into a `.cob` and into Lua text. Two unit types are made from a stock unit's
`.fbi` under new names: one with the `.cob`, one with the same `.cob` and the Lua file. One unit of
each is placed the same way on flat ground, with the same target or attacker if the case has one.
The DLL writes what each script is asked and what it does at every game tick, and the two units'
lines must be the same from their first tick on. There are 73: pieces, sleeps, sums, threads and
signals, weapons, deaths, and what the engine tells and asks each class of unit (a builder, an air
and a hover transport, an aircraft, a pad, a wind generator, an extractor, a hovercraft, a passenger
a transport comes for).

**Every instruction of the engine's COB runner is in a case but one.** Of its 57 words, `bits` has
the bitwise ones, `>` and `xor` (the engine's is bitwise too, `0x4B1875`, and the Lua is written
`bit.bxor`); `stack-words` the three that only pop (`0x10024000`, `0x10009000`, `0x1000A000`: the
script must go on after each); the hover transport asks whether its passenger is its cargo
(`0x10044000`) before and after it takes it and sets it down, and `ride`'s passenger whether it is
carried (`0x10045000`). The one left, `0x10063000`, writes into the runner's own frame and, with a
count of five, over its return address ([cob.md](../../../../docs/engine-map/cob.md)); TADR's
interpreter refuses any file that has it, so no unit on it is made, and no case can have it.

**And every function the engine starts or asks by name**: `move-rates` is a tank whose unit file has
`MoveRate1` and `MoveRate2` below its top speed, so that it goes through all three rates and back
(without those lines a unit never passes the first: `0x43DA9A`), and `sixteen-one-aim` has the
names of the weapons up to the sixteenth. Both fail when one of the names is not called. `emit` has
all nine kinds of `emit-sfx`.

Three of them are about a script's say over its weapons, which COB has no word for, so the COB unit
shows what must not change:

- `three-asked`: a three-weapon tower whose Lua twin also has a `ChooseTarget` that gives the
  first target offered and a `CanFire` that gives `true`. Asked and answered so, the Lua unit must
  do exactly as the COB one.
- `eight-one-aim`: eight weapons. The COB unit has the fourth to the eighth under
  `AimWeapon4`, `FireWeapon4`, `QueryWeapon4` and `AimFromWeapon4` and so on, as
  `ExtraWeapons.cpp` names them; the Lua unit has the one `Aim`, `Fire`, `FireFrom` and `AimFrom`.
  Its first three weapons wait for their turrets and the other five answer in the call. With
  eight aims that all wait the two differ, and rightly: a COB unit has eight threads, its ninth
  start is refused (seen: its first weapon's next aim, for three ticks after its shot), and the
  Lua unit, with 64, starts it.
- `sixteen-one-aim`: the same with sixteen, the most a unit can have.

**Stock units: the game's own scripts (`STOCK` in `cases.py`, `decompile.py`).** One stock unit
of each class runs its own `.cob`, and its twin runs that same script read back from the `.cob`
and written in Lua. `decompile.py` reads the code Scriptor writes back into `program.py`'s
statements (an `if` and a `while` by the shape of their jumps), and `program.py` writes the Lua a
modder would port it to. It reads back all 278 of OTA's scripts; what it cannot read it refuses,
with the function and the word it stopped at. The 41 cases are named `stock-<unit>`: tanks and
kbots that fight and walk, both commanders, the three builders, towers, buildings that open, four
plants that build a unit, a pad an aircraft lands on, both transports, a hovercraft, aircraft,
ships, a submarine and a tidal generator.

- `--stock UNIT` adds any unit of the game's, standing alone, compared for `--stock-ticks` game
  ticks (300 if not given). It can be given more than once, and it runs in a mod.
- In OTA the 41 run with everything else.
- Nothing is damaged below two thirds of its health: there the stock scripts' smoke draws random
  numbers, and the two units of a pair never draw the same.

**Plants that build by the Lua queue (`bays` in `cases.py`).** `bay-armvp` and `bay-armsy`: a
vehicle plant and a shipyard on their own scripts, as the stock cases above, whose Lua twin also
has a hardpoint on its pad that holds `"build"`, and a `ChooseHardpoint` that answers it while its yard is open. With them the twin builds
through TADR's queue and its own build step and not through the engine's factory order, and it
must still do everything in the tick its COB twin does: open, start the unit, close, switch off.
Two things are left out of the comparison and said in the case: `QueryBuildInfo`, which the
engine's order asks of the COB plant each tick and nothing asks of the other, and the order of
the lines within one tick.

**The fixtures of TADR's COB interpreter (`fixture-` in `cases.py`).** The walker and the
transport that `src/DDraw/test/cobvm_test.cpp` runs in an interpreter with no game, script for
script, on a stock model: `fixture-walker-aim`, `-walk`, `-hit` and `-die` on ARMROCK, and
`fixture-transport` on ARMTHOVR. Here the game runs them, on a `.cob` and on Lua. That test's other
files hold what no compiler writes, to try the interpreter with; `checks/edges.lua` tries the Lua
functions the same way.

**Checks: the Lua functions themselves (`checks/*.lua`).** Each is a Lua unit script that tests in
the game what has no COB twin. It logs `CHECK <name> ok` or `CHECK <name> FAILED: <why>`.
`checks/lib.lua` says how to write one. There are 69:

| File | What it checks |
|---|---|
| `pieces`, `timed`, `threads`, `weapon`, `errors`, `sandbox`, `neighbour` | The pieces, moves in time, threads and tags, a weapon's calls, a script's mistakes, what a script cannot reach, and that each file has its own globals. |
| `values`, `reads` | COB's values under their names and by number; what a script reads of its unit, its owner, the map and the mod's units, against what the game says another way; that no field of the game's can be written. |
| `builder`, `carry`, `lift`, `pad`, `flight`, `hover`, `hurt`, `told`, `metal` | What the game tells and asks a builder, a hover transport, an air transport, a pad, an aircraft, a hovercraft, a unit under fire, a wind generator and an extractor. |
| `target` | One weapon steered by its script, with three enemy buildings in its reach. `ChooseTarget` is asked with the three it can hit, the nearest first after the game's own pick, and the weapon takes and shoots the farthest because the script said so, and no other. `CanFire`'s `false` holds every shot for two seconds while the weapon is asked more than 20 times, stays loaded and keeps its target. `SetTarget` moves it to another building, which is then hit; set again, it does not start the aim over, and the script is not asked meanwhile; a unit it cannot hit is refused. After `ClearTarget` and a `ChooseTarget` that gives nothing the weapon has no target and is silent for 2.5 seconds, asked again 1 to 8 times; with an answer again it shoots. And what a script reads: `weapon.name`, `weapon.info`, `weapon.target`, `weapon.reloadLeft` after a shot, `CanHit`, the enemies `Game.Units` gives. 33 checks. |
| `targetall` | A `ChooseTarget` that calls `SetTarget` on the unit's two other weapons, while the engine is setting the first one's target: each of the three gets what it was told. With an observer on the engine's setter (`0x48A060`) in place of the jump, the game crashes. 7 checks. |
| `ground` | A laser tower aimed at a point of the map with `SetTarget(x, z)`, three enemy buildings in its reach: it is asked to aim that way, shoots there again and again and hurts no building, though the game offers them. Points out of reach and off the map are refused. A unit takes the point's place and a point the unit's, and after `ClearTarget` the game picks the target again. |
| `aim` | **Eight weapons under one `Aim`, split across three targets**: a tower whose unit file gives it eight lasers and whose script describes none. `ChooseTarget` deals the buildings out by the weapon's number. After four seconds each of the eight has the target the script gave it (three on the first building, three on the second, two on the third), each was aimed by the one `Aim` and fired more than once from the piece `FireFrom` named, and all three buildings were hit. Left out with `--three`. 10 checks. |
| `alone`, `inert` | A unit with a Lua script and no `.cob`: it runs, aims and fires; and with a mistake in the file its unit stands still, is shot dead, and the game goes on. |
| `bays` | **A ship that builds four boats at once while it sails**, 63 checks. All four are done in the tick one boat alone takes, each on its piece within 2 pixels as the ship moves; four cost four times the metal a second of one; `SetBuildSpeed`, also of 0, and `Remove` do what they say to the tick, and a cancelled build pays back the metal of the progress lost; `Detach` sets a boat down at a point and refuses one out of reach, on another unit or under the ship; a tank, a hovercraft and an aircraft are built at once, the tank refused over deep water where the hovercraft is set down, the aircraft let go to fly; and a click in the build menu reaches `ChooseHardpoint`, which is asked again while it gives nothing. |
| `yard` | A plant with two builds under way, one slowed and paused, and a unit waiting in its queue, in a game that is then saved: in the loaded game the builds, their progress and speed, the queue and what the plant built are back, and the builds go on (below). |
| `hard` | **A hull with three hardpoints and two kinds of turret**, 55 checks: a hover transport with no weapon, a tank on a Lua script ([`checks/parts/gun.lua`](checks/parts/gun.lua)) and one on its stock `.cob`, and three enemy buildings in reach. `Build` and its refusals, `unit.hardpoint`, `UnitOn` and `Game.Units{ host = self }` during and after the build, the role `extension` from the first moment, `UnitFinished` once each, `Mounted` and `self.host` in the turret's script. Both turrets fire from their hardpoints and hurt the enemy while the hull is unhurt; the host sets the Lua turret's target through `unit.weapons`; a moved hardpoint takes its turret along and a turned one turns it by the same angle; `Detach` is refused; `Remove` of a finished turret (gone, `UnitLost`, the hull unhurt, no `Killed` in the turret's script) and of one under construction (`UnitCancelled`). The player's click on the hull's menu reaches `ChooseHardpoint`, which is asked again a second after it gave nothing, and the turret is built where it says. |
| `hardfree` | A hull with no `ChooseHardpoint` that holds its fire: its turret fires no shot in eight seconds with the enemy in reach, and the player's click goes to the first free hardpoint that takes the unit, by the model's piece order. The game is then saved: in the loaded game both turrets are on their hardpoints, the same units, `UnitFinished` does not come again, each turret's script finds its host in `Loaded`, and one comes off (below). |
| `hardbox`, `freebox` | A hull that is an air pad (`IsAirBase=1`), on which the game lets a selection box take what a unit carries. A box dragged over the hull and the turret on its hardpoint takes the hull alone. And when that hull becomes a pad without hardpoints, a box takes what was its turret again. |
| `harddie` | A hull under a laser tower's fire with a turret on it: the turret is never hit, the dying hull's `Killed` still finds it with `self:UnitOn`, and the turret's own `Killed` runs after. |
| `limits`, `rooted` | **The limits a script sets, measured on the unit**, 23 checks: a scout's top speed is the unit file's to 1.5 pixels a second, half of it under `SetSpeedLimit(0.5)`, the same to 0.01 under a limit of 1, and nothing under 0, where its order waits; its sharpest turn of a tick is the unit file's `TurnRate` and a quarter of that under `SetTurnLimit(0.25)`; `GoTo` brings it within 12 pixels and `Halt` ends that. A radar tower is refused each of them: it does not move. |
| `steer` | `script:Steer` is asked at least 20 times a second while the unit moves and not while it stands; the speed it answers is the unit's speed, the heading it answers is the heading the unit takes, to 3 degrees; a bad answer is reported once and the game's own is used. |
| `flyer` | **An aircraft under its script**, 24 checks, on wide level land: `TakeOff`, `GoTo`, the unit file's cruise altitude to a pixel, `SetAltitude(25)` to a pixel and held up to its goal, a height over `cruisealt` held to `cruisealt`, half its speed, a quarter of its turn rate, `Land`, and the refusals of an aircraft that has landed or is in the air already. |
| `drone` | **A mothership and a drone**: built on a dock, every order once with its refusals, docking on a piece that is kept for it, reclaim, and that a unit's `vx` and `vz` are what its place changes by. |
| `dockgun` | A docked drone shoots from a dock with `fights = true`, when the dock is turned to the enemy, and not from one without. |
| `seats` | **Passengers that shoot**, and `Attach` of a unit nearby with no order: which one it takes, on which seat, and what it refuses. |
| `jam` | **Messages to units with a COB script and to the enemy**: `Msg_shield` starts in a unit of the player's own, with the values as whole numbers, and `Msg_jam` keeps an enemy tower from firing until it is told again. `owner` in filters: enemies, own units, and both. |
| `tgton`, `tgtoff`, `tgtframe`, `tgtdock`, `tgtlost`, `tgtmend`, `tgtkept` | Who is hurt when what a unit carries is shot at: a turret that is a target of its own, one that is not, a frame, a docked drone; one that is destroyed, one that a builder repairs, and one in a saved game. |
| `dronearea` | The drones' area: a patrol to its edge, a mothership that drives off with one drone on guard and one on a patrol, and two that dock while she drives. |
| `dronerise` | A drone that has landed beside its mothership takes off and docks again. |
| `dronenano` | Another unit takes the mothership's place in the middle of the game's walk through her drones, from `NanoFrom`: none is lost. |
| `dronemend`, `dronebase` | Docks that repair: two hurt drones and one pad, a reclaim taken back and one that goes on. A hurt drone on a patrol beside an air base of its player's does not go there. |
| `dronelost`, `dronedie`, `droneorphan` | A drone that is shot down. A mothership that is destroyed, with `orphans` left out and with `orphans = "stay"`. |
| `droneform` | A drone that changes form on its way goes on with what it was told. |
| `dronewide` | A ground drone leaves a mothership wider than a script may set a unit down from her. |
| `dronekept` | A drone on a patrol and one that is docked, in a saved game. |
| `become`, `hardbecome` | A hover transport with a kbot aboard becomes another type ([`checks/parts/heir.lua`](checks/parts/heir.lua)): the new unit is where the old one was, faces as it did, has its health in proportion and its passenger on the piece of the same name; `Became` gets the old unit and the values handed on; the old unit is gone half a second later. And a hull with a turret on a hardpoint: the turret is the new unit's extension, unhurt, told its new host, and the old script hears of no loss. |
| `forms` | **One unit in four forms**: it hovers, sails, dives and flies on one patrol, and at no tick does its height, speed or heading jump. The other forms' units have no script file. |
| `formarms` | A unit that attacks changes its weapons, its footprint and then to an aircraft and back: the attack goes on, a weapon that both files have keeps its reload. A ship on land and a unit with another model are refused. |
| `formparked` | An aircraft on the ground, told to attack, becomes a tank: the tank has a tank's attack order. |
| `formkept` | A hull with a turret and two drones changes to an aircraft, one drone out and one docked, and is saved as that. |
| `formshore` | A boat ordered inland stops in the shallows, becomes a walker and goes on, comes back to sea the same way, and dives: the example of the reference. |
| `formair` | A fast, high aircraft becomes a slow, low one and back on its way to a place: it stays in the air, nothing jumps, and it gets there. |
| `formcarry` | A transport flies up and comes down in another form with its passenger aboard, then sets it down on the player's order. |
| `formwork` | A construction kbot takes off in the middle of a job and finishes it from the air. |
| `dronebox` | A click on a drone, docked or out, a box and select-all: none takes a drone. |
| `queue` | A ship with a boat in its build queue becomes a unit without hardpoints: the queue is emptied there. |
| `carrier` | **The carrier that flies and sails**, 33 checks, two unit types with one model. The aircraft sits on the water at its waterline, begins four boats on its four arms, takes off and finishes them in the air at the same speed, sets down on the water again with the four aboard, and becomes the ship ([`checks/parts/hull.lua`](checks/parts/hull.lua)); the ship carries the four, sails 15 pixels and more while it builds a fifth, and becomes the aircraft again with that build under way, which lifts off the water and finishes it in the air. In the loaded game it is in the air still, with its table and its five boats. |
| `guard`, `guardair` | **A builder that guards a unit which builds on its pieces**, 11 checks with a construction vehicle beside a hovercraft that builds two scouts, and 4 with a construction aircraft, whose guard is other code in the engine. The build's speed is the unit's own plus the vehicle's, each to 5 %; the vehicle takes the build that goes on and not the one the script paused; while the script pauses the unit's own work the vehicle's alone is measured; and when the first scout is done the vehicle helps the next. |
| `stun`, `stunhull`, `silent` | **When a unit must not shoot, whatever target its script sets**: an enemy ARMSPID paralyses a turret, which goes silent, stays so with its target cleared, and cannot become another unit; it paralyses a hull, whose turret on a hardpoint goes silent with it; and a tank on a hover transport shoots neither as a frame nor carried, and does once it is set down. |
| `patrol` | `Halt` ends a patrol of the script's own, and no order the player gave in its place. |
| `saved`, `kept`, `keptlimits`, `keptgo`, `keptpatrol` | What a saved game does to a script, to `self`, to the limits a script set, to the move its `GoTo` began and to its patrol: they pass again in the loaded game (below). |
| `edges` | The numbers no script should give, given to every function: each call works or is refused with an error the script can catch, and the unit's other thread runs through all of it. |

**Reload steps (`steps.py`).** One unit type whose Lua file is rewritten while the game runs, with
`+units reload` typed in the chat after each change: a file that does not compile at the start
(the unit runs its COB script), the file corrected (the unit passes to Lua), `script:Reloaded` keeping
`self`, an error in a thread, a reload that does not compile (nothing changes), a reload without
`script:Reloaded` (the unit starts again at `Create`). Named `reload` for `--only`. A step that forbids
a line of the new file says where the new file's lines begin (`new_from` in `steps.py`): the old
file's thread may write one more line between the chat line and the reload.

**The plants (a step of its own).** A plant builds only when its menu is clicked. In the pause of
the second orders each plant is selected with a click and its menu's button for a unit clicked
(`then=("build", UNIT)`). The step passes when each plant, the COB one and the Lua one, has built
exactly one such unit: the units of that type the game has had since the click are counted, each
for the plant nearest to it when it is first seen.

Two more change the unit to another of its forms (`script.forms`) and reload it there: the reload
reaches it once, and it changes back.

**True line of sight and a commander (`sight`).** A short game of its own, as the first shows the
whole map and has no script on a commander. A unit goes ten times between a form that sees 200 map
pixels and one that sees 500, and the player's sight is then byte for byte what it was. A commander
with a script asks for a form and for another unit, and stays what it is.

**The saved game (`saved`).** At the end the game is saved from its own menu, with every unit of
the tests in it, and ended. The save is loaded in a game started afresh, which must reach play and
run, with every test's unit in it, every Lua file loaded again and none failing. Two check files
then pass a second time, with the count their `-- loaded:` line gives:

- `checks/saved.lua`: a loaded game starts a unit's script again at `Create`, and its threads run.
  The engine puts a loaded unit's pieces back as the save had them after `Create` has started, so
  the file checks pieces only after a sleep.
- `checks/kept.lua`: the unit fills its table before the save. In the loaded game `Create` runs on
  an empty table, the table is put back over what `Create` set, and `Loaded` runs before `Create`
  goes on: numbers, texts, lists, tables in tables, a table held twice, the table inside itself,
  pieces as values and as keys, and a weapon's table all come back, and a function does not. The
  player's shared values, set before the save, are read again in `Loaded`.

**The network game (`network`, with `--join NAME`).** `NAME` is a second instance of the same
game (`tadr-cli create`); a network game needs DirectPlay, as
[tadr-drive's multiplayer page](../../../../.agents/skills/tadr-drive/references/multiplayer.md) says.
The two play one game, this instance its host, both on the DLL with unit scripts switched on, and
Lua scripts run on both. The code is [`network.py`](network.py), its unit scripts are in
[`net/`](net/). A network game reads Lua files from archives alone, so the step packs its unit
types into an archive for each machine. Each machine owns the same set of units, 1,500 pixels
from the other's at least, and all of it runs in the one game:

| What | How it is measured |
|---|---|
| **18 pairs a machine**, a unit on a `.cob` and its twin on the same script in Lua: the cases that need nothing beside the unit, or the order to move, and six stock units | Both machines trace both sets, so each pair is compared four times: the host's on the host and on the joiner, the joiner's on both. About 6,800 lines each. |
| **Three talkers a machine** ([`net/talk.lua`](net/talk.lua)): a message to itself, to a unit, to a list, through each filter, one of 198 bytes in four packets, one over 200, fourteen in a tick, shared values set, changed and taken away | Every copy logs what it hears. The two machines' logs must hold the same 86 lines, and those are the lines the units' numbers and places call for. The speaker's 16 sends are checked one by one on its own machine, and the other machine's copies must refuse to send and to share. |
| **A mothership and her drone** a machine ([`net/mother.lua`](net/mother.lua)) | The drone is built, sent out, docked and taken apart, and after each step the other machine has it in the same place. The copy there gives it no orders. |
| **A unit that changes its form** a machine ([`net/shift.lua`](net/shift.lua)) | Six changes between two ground forms and an aircraft on one patrol. The copy on the other machine makes the same changes and is in the same place, and neither machine makes the unit a second time. |
| **A walker its owner holds** a machine ([`net/held.lua`](net/held.lua)): sent on a move, then stopped for six seconds with `SetSpeedLimit(0)` | On both machines it moves at most 24 pixels while held, and on its owner's it came 40 at least before: the copy has its owner's limit, which the engine there moves it under (it drove 180 pixels on without it). |
| **An armed unit with no `.cob`** a machine ([`net/aim.lua`](net/aim.lua)), an enemy building of the other machine in its reach | The copy on the other machine logs that it aims too, with a file the script includes from the archive. |
| **That unit's weapon is steered on its owner's machine alone** | `ChooseTarget` and `CanFire` are logged for it on the machine that owns it and never on the other, whose copy fires all the same. `SetTarget` and `ClearTarget` give `true` on the owner's machine and `false, "another machine decides for this unit"` on the other. |
| **The unit check** ([`net/plain.lua`](net/plain.lua) under three names) | Every type of the archive has the same value in the game's unit check on both machines. The type whose Lua file has a byte more on the joiner is in neither machine's game. The type with another file of the same name loose on the host runs the archive's on both. |
| **A unit that builds on its piece** a machine ([`net/yard.lua`](net/yard.lua)): it builds a scout on its turret and sets it down | The copy on the other machine gets `StartBuilding`, `UnitBegun`, `UnitFinished` and `StopBuilding` too and sees the scout carried and then gone from the piece, while `Build`, `Remove` and `Detach` do nothing there. The scout stands in the same place on both machines, within 24 pixels, carried on neither. |
| **A unit with a hardpoint** a machine ([`net/hull.lua`](net/hull.lua)): it builds a scout on its turret as an extension and takes it off | Both machines log `UnitFinished` with the same unit, an `extension`, carried, and `UnitLost` after; the unit is gone from both. `Build` and `Remove` do nothing on the other machine's copy, with the reason. |
| `+units reload`, typed on the host | Refused, and the log says so. |
| The whole game | No script logs an error on either machine, and the machines agree on every unit (`tadr-cli mp check`). |

On the machine that does not own a pair, the game starts the two units' scripts as the owner's
messages come, a few ticks apart for each unit. So a pair is compared there in two ways, and
passes when one of them finds the same lines: each line counted from the engine's last start
(right for a script that answers the engine), or the script's own lines counted from the unit's
first tick with the engine's asks compared by what they ask alone (right for a script that goes
by the clock).

**The second network game (`library`).** A short one: the file the armed unit's script includes
has a byte more on the joiner. Both machines must then lack all 24 types with a Lua script, and
have the 18 with a `.cob` alone.

**Every case between two machines (`netcases`).** All the A/B cases once more, in a game of two
machines ([`netcases.py`](netcases.py)). A case's two units belong to one machine, by turns the
host and the joiner, and what stands against them to the other. Both machines trace both units. On
the owner's the pair must agree tick for tick, as in the first game; on the other, where both units
are copies, the Lua copy must do what the COB copy does. Two copies get the owner's messages some
ticks apart, so there the lines are compared in three ways, the strictest first, and the report
(`netcases.txt`) says which one held: tick for tick; counted from the engine's starts; or each
piece coming to rest at the same places in the same order. `--cob-twins` makes both units run the `.cob`: what differs then is
the test's own noise.

**Every function between two machines (`netfuncs`).** Each file of [`net/funcs/`](net/funcs/) is a
probe: a unit script that uses some functions where its unit is owned, and has both machines write
down what they then see. Its first lines say what that is to be. Each machine owns one unit of each
probe, so everything is tried in both directions, and the copy also calls each function that only
the owner may, to be told that another machine decides. [`netfuncs.py`](netfuncs.py) says what the
first lines may hold.

**Nothing of the Lua interface may be left out.** When both steps run in full, the last test takes
the names of all functions, fields, callbacks, filter fields and hardpoint settings from `host.c` and the guide, 212 of them, and fails for each that
no probe and no case has shown on the other machine, and for each the owner decides that no copy has
been seen refused. So a new function needs a probe. Which functions
the owner decides is listed in `netfuncs.py` and read from `host.c`, and the two must agree. `netcoverage.txt` lists what shows each name.
Four callbacks the engine runs on the owner's machine alone, for a `.cob` too; the test checks that
this is still so. `Loaded` and `Reloaded` do not happen in a network game.

**What the steps were tried against.** A test that cannot fail shows nothing, so the code was broken on
purpose (2027-01-01): each kind of message `host.c` sends was dropped where it arrives, one kind a run.

| Dropped | What fails |
|---|---|
| `M_LIMIT` (the bug found in review: a unit's limits did not reach the other machine) | `SetSpeedLimit`, `SetTurnLimit` and `SetAltitude`, from the host and from the joiner: the copy drives, turns and climbs as if there were no limit |
| `M_PLACED` | `self:Detach`: the unit is 90 pixels off |
| `M_HARD` | `unit:SetHealthBar`, `unit:SetTargetable` |
| `M_BUILDS` | `filter.builder` for a build of one tick, and a drone that is away: its `host`, its `role`, and `Game.Units{ host = self }` |
| `M_LOST` | `UnitLost` of a drone that is away |
| `M_SHARED` | the shared values |
| `M_BECAME`, `M_MESSAGE` | nearly every probe: they start and report by these |

The faults that reviews found were put back the same way, one at a time. Each has a check in a game of one
player where it shows there, and a probe between two machines:

| The fault | In skirmish | Between two machines |
|---|---|---|
| A unit whose file says hold or roam takes no order to move and no limit | `stance` | `orders` (roams), every other probe (holds) |
| `SetOn` and `SetArmored` in `Create`, called for the owner's unit alone | | `settings` |
| After `Become`, the unit aboard a dock that does not take its type is still called a drone | `droneheir` | `heir` |
| And it is hit as a drone in its dock is, by itself or for its host, where a passenger is hit by the map's squares | `droneheir` | `heir` |
| A drone whose create message is lost, or the one that takes it aboard, is no drone on the other machine once it is there finished | | `unheard`, `astray` |
| A passenger is her drone on the other machine alone, once its carrier has become another unit and then what it was | | `again` |
| A copy whose `Create` alone switched it on stays on, while its owner's unit is off | | `alone` |
| A limit on the height is cut to what the form flies at that it was given in, for good | `formlimits` | `reform` |
| A limit on the speed cannot be lifted while the unit is in a form that can not move | `formlimits` | |
| A frame moved to a dock with `Attach` is a drone on the other machine alone | `dockmoved` | `moved` |
| A copy made again later is without the switches `Create` sets, until its unit's turn in the stream | | `late` |
| A unit's height limit cannot be lifted while it is in a form that does not fly | `formheight` | `eased` |
| The owner loses what is on its unit when another machine's engine makes its copy again, and that copy knows the drone no more | | `remade` |

One thing stays: a copy of a mothership that is made again while a *finished* drone is in its dock has it as
an aircraft it carries (`remade`, `kept`). The owner's machine and its orders are right.

**The recording (`replay`).** The host's recorder keeps the first network game (the step sets
its `autorec` for that game), and the step plays the recording on the second instance through TA
Forever's `replayer.exe` (`--replayer FOLDER`; by default where its Linux client keeps it): the
pairs are compared as copies, the talkers must hear the game's 86 lines again, and both armed
units must aim. **It does not run yet**: the recorder TADR ships writes a sealed file (its first
bytes `TAFDEMO`) that this replayer does not read, so the step reports itself as not run. The
lobby steps in it have not been run either.

**Ports (`--port FILE.lua`).** A stock unit's script ported to Lua by hand, compared with the unit's
own `.cob` the way a case is. The file's first lines name the unit and what to do to it:

```lua
-- carrier: ARMSTUMP
-- stimulus: attack
-- seconds: 20
```

`--port` and `--stock` are the two tests that also run in a mod (`--game <folder> --mod mayhem`
when the instance is made). The cases, checks, reload steps, saved game and network games are made
from OTA's units and laid out by their weapons' ranges, so they run in OTA only. No `--stock` run
has been made in a mod's game yet.

**Stock units' movement, with the feature built in and without (`movecmp.py`).** A script's limits
and `Steer` are hooks in the engine's mover, which every unit passes through, and a unit with no
Lua script must move as it always did. `python3 src/units/test/ingame/movecmp.py --instance NAME`
builds `tdraw.dll` twice from this checkout, with the two switches off and with them on, plays the
same game under each, and compares ten stock units that are each given two moves with a turn
between them: a scout, a kbot, two tanks, a construction vehicle, a hovercraft, a fighter, an air
transport and two ships. Each unit's script trace must be the same tick for tick (when the engine
called `StartMoving` and `StopMoving`, every piece a walk script moved), and so must its place at
the end. The hooks go in when a script first needs them, so an eleventh unit that stands apart, and
is not compared, runs a Lua file that sets a speed limit; the run stops if the hooks are not there
with the switches on, or are there with them off. It is a run of its own, about two minutes once
both are built, because it needs a build without the switch. When it finds a difference it plays
a third game, with the switches on again, to tell a difference between the builds from a game
that is not the same twice.

## The map

The run takes the first of Red River and Moon Quartet the game has (both are The Core
Contingency's), or the map `--map` names. The map's own file says where the ground is flat, dry
and bare, and where the water is deep enough for any stock ship.

- Units that stand alone are placed in rows from the top of the map, units with an enemy or an
  order from its bottom, and a case with `sea=True` in deep water.
- Red River has land and sea. Moon Quartet has no water: there the nine cases of the sea are left
  out, and the run says so in a line.

## What the game does to a unit

A case's `stimulus`, or a check's `-- stimulus:` line:

| | |
|---|---|
| none | The unit stands alone and holds its fire. |
| `attack` | A sturdy enemy building in reach, and the order to attack it. |
| `weak` | The same with a building that dies at once, so the target clears. |
| `hit` | An enemy laser tower ordered to attack the unit, which holds its fire. |
| `die` | The same with the unit at 5 % health. |
| `move` | The order to move away. |
| `hurt` | The unit at 60 % health. |
| `repair` | A half-built building of the unit's side beside it, and the order to work on it. |
| `load` | A kbot of the unit's side beside it, and the order to load it. |
| `pad` | A badly damaged fighter of the unit's side beside it. |
| `guard` | A construction vehicle of the unit's side just below it on the map, facing it, with the order to guard it. |
| `airguard` | The same with a construction aircraft. |
| `room` | Nothing: the unit has room to drive, and no other test's unit in it. |
| `sky` | The same for an aircraft, on wide level land. The check is left out on a map that has none: an aircraft's height over the ground under it changes with the ground around it. |
| `build` | Nothing beside it: its second order clicks its build menu. |
| `foe:CORLLT` | An enemy of that type which holds its fire, until its own script or `-- then: shoot` gives it a target. With `+ARMCV` after it, also such a unit of the unit's side with no order. |

Some units get a second order, and a check's unit can get a last one. Each kind is given to every
such unit in one pause, so all have it at the same tick: the second orders 300 game ticks after
the units are made, the last ones at 600.

| | |
|---|---|
| `then=("unload", dx, dy)`, `-- then: unload 0 -120` | The transport is ordered to unload at that place from where it was made. |
| `-- then: move 120 0` | The unit is ordered to that place, as the player orders it: the orders it has go. |
| `then=("land",)`, `-- then: land` | The fighter beside the unit is selected with a click and the unit right-clicked, as a player sends an aircraft to a pad. |
| `then=("build", UNIT)`, `-- then: build ARMPT` | The plant is selected with a click and its menu's button for the unit clicked. The run then counts what each plant built: one such unit, appearing within 400 pixels of it. |
| `-- then: box 0` | A selection box is dragged over the unit. It must select the unit, and so many of the units on it. A type after the number is the one the unit has become by then. |
| `-- then: queue ARMFAV` | The same click, with nothing counted: for a check that keeps the unit in its queue. |
| `-- then: shoot @GUN@` | The enemy beside the unit is ordered to attack the nearest unit of that type, such as one that stands on the unit. |
| `-- then: bar on ARMSTUMP` | The screen must show a whole health bar under the nearest unit of that type, or with `off` none. |
| `-- last: leave` | The aircraft on the unit is ordered away. |
| `-- then: mend ARMCV @GUN@` | The nearest unit of the first type is selected with a click and that of the second right-clicked: a builder sent to repair. |

A case can also change lines of the stock unit's `.fbi` for its two types (`settings=`): the plants
build at ten times their speed, so the unit is out and the yard shut within the game's time. A
type made from a builder gets copies of the stock unit's build menus under its own name, or it
would have none.

## The trace

`tadr-cli pipe NAME script_trace start FILE` and `script_trace stop` (debug-pipe builds only;
`src/DDraw/ScriptTrace.h`). A line is `tick unit what`:

| line | meaning |
|---|---|
| `U name` | the unit's type, before its first line |
| `C name now a0 a1 a2 a3` | the engine starts a script; `-` is one the `.cob` lacks |
| `Q name a0 a1 a2 a3` | the engine asks one for its words |
| `R result [a0..a3]` | what that call gave back |
| `D where value` | a started script's answer; `where` tells one weapon's aim from another's |
| `E piece type`, `X piece flags` | a particle emitter, a piece thrown off |
| `P piece x z y xturn zturn yturn flags` | a piece that changed in this tick |
| `Z` | the unit is gone |

A failure prints the first line that differs, the four before it, and whether the engine itself asked
the two units different things there. If it did, look at the test's set-up before the script.

The first word of `TransportPickup` and `TransportDrop` is a unit's number, which is another for
the twin, so it is read as `unit`.

## How two units are compared

Line for line, each unit's lines counted from its own first tick, for the case's `ticks`. Four
things a case can say change that:

- **`expect=[names]`**: scripts the engine must start or ask of both units. Without them the two
  agree about nothing, and the case fails.
- **`by_start=True`**: the lines are counted from each script the engine starts, not from the
  unit's first tick. For a unit the engine does not ask at the same ticks as its twin: an aircraft
  drifts as it hovers, by the game's random numbers. The compared time then ends in the middle of
  a start for each, so one unit may have begun up to three starts more than the other.
- **`loose=True`**: the pieces' lines are left out, and the others must be the same in the same
  order, each within 20 ticks of its twin's. For a script that works with where its unit points.
  The one such case is the stock hover transport: it turns its boom by `get XZ_ATAN`, which
  subtracts the unit's own heading, and no two hovercraft have the same heading.

- **`fire="at_will"`**: the lines are taken by what they say. Each line that is not a piece's must
  come as often for both units, its nth time within 2 ticks of the twin's nth, and each piece must
  go through the same positions in the same order. The engine gives a weapon that has no order
  its target when its weapon scan comes to the unit (`0x4089A0`: so many units a tick, from a
  cursor that is never set back), and that can be a tick later for one of two units made in the
  same tick. From there that weapon's lines are a tick later for one unit, among the lines of the
  ordered weapon, which are not. The three cases with three weapons are compared so; one of them
  failed in four runs of five on a difference of that one tick before they were.

`--cob-twins` gives both units of every pair the `.cob`. What differs then, the game does
differently for two units of one type, and no script can be held to it. That is how the hover
transport's case was found to need `loose`: two of them on the same `.cob` end the boom's turn at
different angles.

## What two units can be compared on

The engine is exactly repeatable: two units of one type, placed the same way, give the same lines.
A test must keep it so. What `abtest.py` and `cases.py` do for that, each found by a run that failed:

- **Flat, dry, bare ground**, read from the map's own file, with every unit on the same 32-pixel
  grid. A unit's way over the ground depends on where in the map's squares it starts.
- **Still targets, facing the same way.** A solar collector that opens is aimed at differently.
- **Full stores.** A weapon that costs energy does not fire when another unit's shot took it.
- **No planner on the enemy's seat.**
- **Fire held.** A unit shoots the target it is ordered to and nothing after. A case that needs fire
  at will (the three-weapon building: its second and third weapons shoot no other way) gives its
  range as `reach`, which keeps the other tests out of it, and ends before its target is gone.
- **No damaged unit fires, and no script draws a random number.** The engine spreads a damaged
  unit's shots at random, and the random numbers are one stream for the whole game.
- **A target in range from the start.** A unit that must walk to its target is asked to aim at
  ticks of its own, so the stock units that attack are ones whose weapon reaches the enemy from
  where they are made.
- **A compared time that ends before what the engine does at a tick of its own for each unit.**
  The air transport is compared while it loads and not as it sets its passenger down, where the
  engine ends the carrying a few ticks apart for two aircraft. The plasma battery (ARMGUARD) is
  compared up to its second salvo, which is aimed a hair apart for each.

## Differences on record

A case with `differs=` shows something Lua does not do as COB does, on purpose. It passes while the
difference is there and fails when it is gone.

- `signal-self`: `self:Signal` never ends the thread that calls it. COB's `signal` ends its own
  script when its mask matches.

There was a second, `call-order`: a function called from Lua ran inside its caller, where COB runs
a called script as a script of its own. `self:Call` now does what COB's `call-script` does, the
case passes line for line, and `program.py` writes every `call` as `self:Call`.

## Adding a test

- **A case:** an `add(...)` in `cases.py`. Statements and values are listed at the top of
  `program.py`, which refuses what the Lua functions have no word for.
- **A stock unit:** a line in `cases.py`'s `STOCK`: the unit, its stimulus, how many ticks, the
  scripts the engine must start or ask, and what else the case needs (`then`, `sea`, `by_start`,
  `loose`, `settings`).
- **A check:** a file in `checks/`. Its first comment lines tell the run how to use it:

  | line | meaning |
  |---|---|
  | `-- carrier: ARMSTUMP` | The stock unit whose model, weapons and `.cob` it runs on (the default). |
  | `-- stimulus: attack` | What the game does to the unit (the default: nothing). |
  | `-- seconds: 10` | How long it needs, in seconds of play (the default). |
  | `-- cob: none` | The unit has no `.cob`: the Lua file alone. |
  | `-- inert: yes` | The file is not to load. It passes when the load fails, its unit logs no check, and the game goes on. |
  | `-- loaded: 4 <what>` | The saved step loads the game again, where the file must pass 4 checks; `<what>` names them in the report. |
  | `-- then: unload 0 -120`, `-- then: land`, `-- then: build ARMPT`, `-- then: queue ARMPT`, `-- then: box 0` | A second order (above). |
  | `-- sea: yes` | The unit is made in deep water. The check is left out on a map that has none. |
  | `-- set: Builder=1 WorkerTime=600` | Lines of the unit file to change or add. |
  | `-- menus: ARMSY` | The stock unit whose build menu pages the type gets (the carrier's own by default). |
  | `-- builds: ARMPT ARMSH` | The types on its build list, written as a `download` file for the type. `self:Build` goes by that list. |
  | `-- part: GUN ARMSTUMP gun.lua MaxDamage=4000` | Another type for the check, made from that stock unit with [`checks/parts/gun.lua`](checks/parts) as its script, or with `-` for its stock `.cob` alone. Lines of its unit file to change or add may follow, and it gets the check's own build list. With `cob:shield` or `cob:jammed` in the script's place it runs that small COB script, which `parts` in `cases.py` writes. `@GUN@` in the check's text, its header lines and its parts is the type's name, and `@SELF@` the check's own. A part's log lines are judged with the check's. |
  | `-- buttons: ARMSTUMP=@GUN@` | A button of the build menu builds another type: for the player's click on an extension. |
  | `-- last: leave` | A last order (above). |
  | `-- expect: <pattern>` | A line the unit must log besides its checks, such as an error it makes on purpose. Any other line fails the file. |

- **The matrix** ([`matrix/`](matrix)): what a shot at an extension hurts, for each host (on the
  ground, at sea, in the air, a building) and each weapon (a laser, a shell, a blast beside the host,
  a tracking missile, a paralyser), each of these 20 pairs with the hardpoint targetable or not, its
  health bar shown or not, set by the table or by `SetTargetable` and `SetHealthBar`: 160 combinations. The shell and
  the blast meet the aircraft on the ground. `abtest.py`'s `matrix()` makes a check for each pair from
  three files. They need as many unit types as all other checks and four and a half minutes, so they
  are a run of their own: `--only matrix-`. The four `bar-` checks, made the same way, are in every run.
- **A step:** an entry in `steps.py`'s `STEPS`: the new Lua text, the lines the log must and must not
  hold after the reload.

The suite was tried against wrong scripts once, when it had 51 cases: with every sleep one tick
longer, or the first turn one angle unit further in a script that has no sleep, 42 of the 51 fail.
In the other nine the changed line never runs or never shows (a turn at speed 0, a script the
engine never starts).
