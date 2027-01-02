# Lua unit scripts: the reference

A unit can run a Lua file in place of its COB script. This page lists every function and callback such a file has: what it takes, what it gives back, and where it differs from COB.

<!-- video -->

| | |
|---|---|
| **A unit script is** | `scripts\NAME.lua`, beside the unit's `NAME.cob` or with no `.cob` at all, in one of the mod's archives. A single-player game also reads one that lies loose in the game's folder |
| **Language** | Lua 5.1, run by LuaJIT with its compiler off |
| **It runs in** | skirmish, campaign and [network games](#network-games) |
| **The build switch** | `LUA_ENABLE` in the mod's `config_*.h`. It is 0 in every mod for now |
| **A broken script** | never stops the game: the error goes to the log and the unit carries on, or stands still |

- [A first script](#a-first-script)
- [Six rules](#six-rules)
- [Find something](#find-something)
- [How to read an entry](#how-to-read-an-entry)
- [What this version does not do](#what-this-version-does-not-do)
- [The file](#the-file)
- [What the game calls](#what-the-game-calls)
- [The unit and the game](#the-unit-and-the-game)
- [Pieces](#pieces)
- [Threads and waiting](#threads-and-waiting)
- [Weapons](#weapons)
- [Hardpoints](#hardpoints)
- [Carrying other units](#carrying-other-units)
- [Building on the unit's pieces](#building-on-the-units-pieces)
- [Extensions](#extensions)
- [Drones](#drones)
- [A menu for the unit](#a-menu-for-the-unit)
- [Movement](#movement)
- [Messages and shared values](#messages-and-shared-values)
- [Network games](#network-games)
- [Units of measure](#units-of-measure)
- [Coming from COB](#coming-from-cob)
- [Saved games](#saved-games)
- [Errors, limits and reloading](#errors-limits-and-reloading)
- [What Lua has](#what-lua-has)
- [For TADR's developers](#for-tadrs-developers)

## A first script

A tank with a turret, a gun that recoils, and a turret that turns back to the front five seconds after its last aim.

```lua
local script = Game.UnitScript{}

local turret, gun, flare = Game.Pieces("turret", "gun", "flare")

function script:Create()
	self:Hide(flare)
end

function script:TurnBack()
	self:Sleep(5)
	self:Turn(turret, "y", 0, 90)
	self:Turn(gun, "x", 0, 45)
end

function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)                -- ends this weapon's older aim and its TurnBack
	self:Turn(turret, "y", heading, 180)
	self:Turn(gun, "x", -pitch, 90)
	self:WaitTurn(turret, "y")
	self:WaitTurn(gun, "x")
	self:Start(self.TurnBack)
	return true                         -- aimed: the weapon may fire
end

function script:Fire(weapon)
	self:Show(flare)
	self:Move(gun, "z", -2, 400)
	self:Sleep(0.15)
	self:Hide(flare)
	self:Move(gun, "z", 0, { time = 0.6, ease = "out" })
end

script.FireFrom = flare
script.AimFrom = turret
script.SweetSpot = turret

function script:Killed(severity)
	self:Explode(turret, severity > 50 and { "fall", "fire", "smoke" } or "shatter")
	return severity > 50 and 2 or 1
end
```

## Six rules

Learn these and you can guess most names on this page.

1. **`Game` is the game, `self` is the unit.** `Game` finds things and tells the state of the game. Everything the unit does is on `self`.
2. **Reading is a field, doing is a function.** `self.armored` reads, `self:SetArmored(true)` changes. A field needs no brackets and is always the latest. A function that can fail gives `false` and why. Writing to one of the game's fields is an error that names the function to use.
3. **One fact, one name, one scale.** `health` is in points everywhere, `progress` always goes from 0 to 1, and times are seconds.
4. **One filter finds everything.** [`Game.Units`](#finding-units) lists enemies, drones, passengers and builds alike.
5. **Who, what, where, how.** Arguments come in that order. A place is a unit, or `x, z`.
6. **A callback's form says what it is.** A command: `Aim`, `StartMoving`. News, in the past: `OrderChanged`, `UnitLost`. A question: `ChooseTarget`, `CanFire`, `AimFrom`.

## Find something

### By what you want to do

| You want to | Use |
|---|---|
| turn a turret and tell the game it may fire | [`script:Aim`](#commands), [`self:Turn`](#selfturn-and-selfmove) and [`self:WaitTurn`](#selfwaitturn-and-selfwaitmove) |
| end the older aim when a new one starts | [`self:Restart`](#tags) |
| let shots leave several barrels in turn | [`script.FireFrom = { barrel1, barrel2 }`](#answers-that-never-change) |
| move a piece in a set time, with a soft start or end | `time` and `ease` of [`self:Turn` and `self:Move`](#selfturn-and-selfmove) |
| do something again and again while the unit lives | [`self:Start`](#threads-and-waiting) and [`self:Sleep`](#threads-and-waiting) |
| leave a wreck, or none | [`script:Killed`](#questions) |
| choose what each weapon shoots at | [`script:ChooseTarget`](#the-two-questions) or [`weapon:SetTarget`](#what-a-weapon-offers) |
| hold a shot back | [`script:CanFire`](#the-two-questions) |
| know a unit's health, name or owner | [a unit's fields](#a-units-fields) |
| find units: the player's, enemies, drones, passengers | [`Game.Units`](#finding-units) with a filter |
| find what the mod's files say of a unit | [`Game.UnitInfo`](#what-the-mods-files-say) or `unit.info` |
| pick a unit up and set it down | [`self:Attach`, `self:Detach`](#carrying-other-units) |
| let passengers shoot | a hardpoint with [`fights = true`](#hardpoints) |
| repair aircraft on the unit | a hardpoint that [`holds = "aircraft"`](#pads-for-aircraft), and [`script:CanCallIn`](#pads-for-aircraft) |
| build several units at once, also on the move | hardpoints that [`holds = "build"`](#building-on-the-units-pieces) |
| put turrets or other extensions on a unit | hardpoints that [`holds = "extension"`](#extensions) |
| give a unit drones that it builds and commands | hardpoints that [`holds = "drone"`](#drones) |
| give the unit a menu of its own | [`self:SetMenu`](#a-menu-for-the-unit) |
| slow a unit, steer it or send it somewhere | [`self:SetSpeedLimit`](#limits), [`script:Steer`](#steering), [`self:GoTo`](#sending-the-unit) |
| let one unit sail, dive, fly and walk | [`script.forms`](#forms) and `self:Become` |
| put another unit in a unit's place | [`self:Become`](#one-unit-in-anothers-place) |
| tell other units something, enemies too | [`self:Send`](#sending) and [`script:Message`](#sending) |
| tell units that have a COB script something | [`Msg_NAME`](#units-with-a-cob-script) |
| give all of a player's units an upgrade | [`self:SetShared`](#shared-values) |
| make it right in a network game | [`self.mine`](#a-units-fields) and [Network games](#network-games) |
| go on after a saved game is loaded | [`script:Loaded`](#saved-games) |
| port a `.bos` line by line | [Coming from COB](#coming-from-cob) |
| find out why a script stopped | [Errors, limits and reloading](#errors-limits-and-reloading) |

### Everything on Game

| Name | What it is |
|---|---|
| [`Game.time`](#the-game) | seconds of play |
| [`Game.paused`](#the-game) | whether the game is paused: `false` in a unit script, which runs only while the game does |
| [`Game.waterLevel`](#the-game) | the height of the sea |
| [`Game.GroundHeight`](#the-game) | the ground's height at a point |
| [`Game.Include`](#gameinclude) | runs a shared file |
| [`Game.Log`](#the-game) | writes a line to the log |
| [`Game.PieceList`](#gamepiecelist) | numbered pieces, as a list |
| [`Game.Pieces`](#gamepieces) | the unit's pieces, by name |
| [`Game.Player`](#players), [`Game.Players`](#players) | a player by number; all of them |
| [`Game.Random`](#the-game) | a whole number from the game's own draw |
| [`Game.Unit`](#finding-units) | the unit of a number |
| [`Game.Units`](#finding-units) | the units that fit a filter |
| [`Game.UnitInfo`](#what-the-mods-files-say) | what the mod's files say of a unit; or of all that fit a filter |
| [`Game.UnitScript`](#gameunitscript) | makes the file a unit script, once in every file |
| [`Game.WeaponInfo`](#what-a-weapon-offers) | a weapon's facts, by its name |

### Every function of self

| Group | Functions |
|---|---|
| [Pieces](#pieces) | `Turn` `Move` `Spin` `StopSpin` `WaitTurn` `WaitMove` `IsTurning` `IsMoving` `Show` `Hide` `Cache` `DontCache` `Shade` `DontShade` `Explode` `Emit` `PieceAngle` `PieceOffset` `PiecePosition` |
| [Threads](#threads-and-waiting) | `Start` `Call` `Stop` `IsRunning` `Sleep` `WaitUntil` `Listen` `Unlisten` `Signal` `Restart` |
| [Settings](#the-units-settings) | `SetOn` `SetArmored` `SetBusy` `SetBuildStance` `SetYardOpen` `SetBuggerOff` `SetHealthBar` `SetSpeedLimit` `SetTurnLimit` `SetAltitude` |
| [Orders for itself](#sending-the-unit) | `GoTo` `Attack` `Guard` `Patrol` `Halt` `Land` `TakeOff` |
| [Units on its pieces](#hardpoints) | `Build` `Attach` `Detach` `Remove` `UnitOn` |
| [Talking](#messages-and-shared-values) | `Send` `SetShared` `SetMenu` |
| [Measuring](#how-far-and-where-to) | `DistanceTo` `AngleTo` |
| The rest | [`Become`](#forms), and COB's [`Get` and `Set`](#selfget-and-selfset) |

### Every function of another unit and of a weapon

| Of | Functions |
|---|---|
| [any unit](#how-far-and-where-to) | `DistanceTo` `AngleTo` |
| [a unit on this one's pieces](#hardpoints) | `SetBuildSpeed` `SetTargetable` `SetHealthBar` |
| [a drone of this unit](#orders-for-a-drone) | `GoTo` `Attack` `Guard` `Patrol` `Halt` `Dock` `Repair` `Reclaim`, and `SetTargetable` `SetHealthBar` |
| [a weapon](#what-a-weapon-offers) | `SetTarget` `ClearTarget` `CanHit` |

### Every callback

| Form | Callbacks |
|---|---|
| [Commands](#commands): do this now | `Create` `Activate` `Deactivate` `StartMoving` `StopMoving` `StartBuilding` `StopBuilding` `StartTransport` `StopTransport` `Pickup` `Drop` `Aim` `Fire` `Steer` |
| [News](#news): this happened to the unit | `Damaged` `Hit` `Rocked` `TargetLost` `OrderChanged` `SharedChanged` `WindChanged` `MetalChanged` `PaceChanged` `SurfaceChanged` `Mounted` `Became` `Loaded` `Reloaded` `Message` `Killed` |
| [News of a unit on its pieces](#news-of-a-unit-on-its-pieces), or of its drone | `UnitBegun` `UnitFinished` `UnitCancelled` `UnitArrived` `UnitLeft` `UnitLost` `UnitIdle` `UnitRepaired` |
| [Questions](#questions): the game waits for the answer | `ChooseTarget` `ChooseHardpoint` `CanFire` `CanCallIn` `AimFrom` `FireFrom` `NanoFrom` `SweetSpot` |

## How to read an entry

- `[, x]` in a signature: you can leave it out.
- `-->` is what it gives back.
- **"Nothing"** means no value: `nil` in a variable, so `if not unit then return end` works.
- **"`true`, or `false` and why"** is two values: `local ok, why = self:Detach(unit)`. A refusal is not an error, and the thread goes on. A function that gives a unit gives `false` and why the same way.
- **"An error"** ends the thread or the callback, unless the script catches it with `pcall`. A wrong kind of argument is one.
- **"Another machine decides for this unit"**: the unit is another player's, in a [network game](#network-games).
- **`self:`** is the unit whose script runs. A function works in that unit's own calls and threads, and for no other unit.
- **A piece** is a value from [`Game.Pieces`](#gamepieces). Where a function takes a hardpoint, the piece's name does too.
- **A unit** is a [unit value](#a-units-fields), not its number.
- **Waits** means it works only in a [thread](#threads-and-waiting): not in a question, and not while the file loads.
- Angles are degrees, times are seconds, and places are map pixels. `Move` has a unit of its own: see [Units of measure](#units-of-measure).

## What this version does not do

- **Recordings are not tested.** A recording plays as a network game in which every unit is another machine's, and the code treats it so. No recording of a game with Lua units has been played yet: the recorder writes a sealed file that the replayer at hand does not read.
- **Three weapons a unit**, as the engine has, unless the build also has `EXTRA_WEAPONS_ENABLE`, which is 0 in every mod for now: then a unit file may give up to 16, and a Lua script runs them all.
- **The game aims and fires.** A script says which target a weapon takes and may hold a shot back ([Weapons](#weapons)). It has no call that fires a weapon or turns it.
- **The AI builds as before.** A player's unit can build several units at once on its pieces ([Building on the unit's pieces](#building-on-the-units-pieces)). The game's own AI gives its build orders to the engine, which builds one unit at a time and only in a building.
- **A carried unit carries nothing**, and no building is carried. Both are the engine's own rules.
- **An extension cannot be let go**, and a unit that already lives cannot be made a drone. `self:Free` and `self:Adopt` are names kept for that.
- **The game moves the unit.** A script limits its speed, steers it along the game's path and sends it somewhere ([Movement](#movement)). It does not put the unit at a place itself, and it steers no aircraft.
- **A unit file moves one way.** Air or surface, wheels or keel: the engine takes it from the unit file. A unit that flies and sails has a unit file for each, its [forms](#forms).
- **It runs on TADR's COB interpreter.** A build without it, or a game where the recorder's `IncScriptSlotsLimit` option is on, runs every unit's COB script. Players of one game need the same setting of it: the game does not compare it between them.

## The file

### Game.UnitScript

`Game.UnitScript{ ... } --> script`

Called once in a file, while it loads. It gives back the table it was given, and the callbacks are written in that table. A `weapons` list in it is the start of each unit's `self.weapons`:

```lua
local script = Game.UnitScript{ weapons = { { reloading = false }, {} } }
```

The game reads two other fields of the table: `hardpoints`, see [Hardpoints](#hardpoints), and `forms`, see [Forms](#forms).

**Write the callbacks while the file loads.** Which of them a script has is looked up once, when the file has run.

**A name of the game's is not free.** `script.health` or `script.order` would hide what the game tells, so a file that sets one is refused, with the name.

### self

Every callback is a method: `self` is the unit, and it is a table of the unit's own. Keep what the unit must remember in it: `self.shots = 0`. What `self` does not have, it reads

1. from the script's table, so `self.TurnBack` is the script's function. A function of the script's own named `Move` hides `self:Move`;
2. then from the functions on this page;
3. then from [the unit's fields](#a-units-fields), which the game tells.

Writing to one of the fields is an error: `unit.health is the game's: a script reads it, and keeps its own values under other names`.

`self.weapons` is a table of the unit's own as well: an entry for each weapon the unit file gives it, with what the script's `weapons` list says of it. See [Weapons](#weapons).

### Game.Pieces

`Game.Pieces("turret", "gun", ...) --> turret, gun, ...`

The unit's pieces by name, in any letter case. A name the unit does not have is an error when the file loads, so the file is not used: the units keep their COB script. Of two pieces with one name it gives the first.

### Game.PieceList

`Game.PieceList("barrel%d", 4) --> { barrel1, barrel2, barrel3, barrel4 }`

The name has one `%d`, which stands for 1 up to the number given: 0 to 1024. A name the unit does not have is an error, as in `Game.Pieces`.

### Game.Include

`Game.Include("scripts/common/smoke.lua") --> what the file returns`

Runs another file under `scripts/` with this file's globals. It can be called only while the file loads. Files can include one another 16 deep.

It reads what the game's [unit check](#network-games) counts for every unit, so that two players cannot run different scripts in one game, and refuses the rest, in every kind of game:

- a file whose name does not end in `.lua`;
- one more than four folders deep under `scripts/`, or with a folder of no name (`scripts//x.lua`);
- the script of a unit of the game (`scripts/ARMPW.lua`, where there is a `units\ARMPW.fbi`). What two units share goes in a file of another name, which both include.

### A unit with no .cob

A unit can have `scripts\NAME.lua` and no `NAME.cob`. Its pieces are the model's, under the names the `.3do` file gives them, and the game calls the script's callbacks as it does for any other unit.

Such a unit has nothing to fall back on. Where its Lua file does not run (a mistake in the file, or a network game where the file lies loose and is in no archive) it stands still: it does not move a piece, it is shot at and dies as other units do, it leaves the first wreck, and the game goes on.

## What the game calls

A callback the script does not have is simply not called. The game asks for each by its name, and a Lua script is asked whether or not the unit's `.cob` has a script of that name.

Commands and news run as [threads](#threads-and-waiting): they can sleep and wait. A question is answered at once.

### Commands

| Callback | When |
|---|---|
| `script:Create()` | The unit is made, as a frame under construction too. |
| `script:Activate()`, `script:Deactivate()` | The unit is turned on or off. The game does it too: to a plant that has a unit to build, to an aircraft as it takes off and lands. |
| `script:StartMoving()`, `script:StopMoving()` | The unit sets off or stops. |
| `script:Aim(weapon, heading, pitch)` | A weapon wants to fire. Return `true` when it is aimed. |
| `script:Fire(weapon)` | The weapon fired. |
| `script:StartBuilding(heading, pitch)` | A builder is told where its work is. A plant is told the same way that its unit is begun, with 0 and 0, and so is a unit that [builds on its pieces](#building-on-the-units-pieces), with the first build. |
| `script:StopBuilding()` | The work is done, or given up. For a unit that builds on its pieces: after its last build. |
| `script:StartTransport(height)` | An air transport is about to take a unit: `height` is how tall that unit is. |
| `script:StopTransport()` | It has set the unit down. |
| `script:Pickup(unit)` | A transport that loads by its script is told which unit to take. |
| `script:Drop(unit, x, z)` | And which to set down. `x` and `z` are where the order says to put it. |
| `script:Steer(goal)` | The unit moves on the ground: the heading and the speed it takes now. It answers at once. See [Steering](#steering). |

`heading` and `pitch` are degrees, `heading` from -180 to 180. `height` is in [script units](#units-of-measure), and `Drop`'s `x` and `z` are whole map pixels.

An `Aim` that returns `false`, `0` or nothing, or fails, is not asked again while the target stands still. To hold fire for a while, wait inside `Aim` and then return `true`, or answer `false` to [`CanFire`](#the-two-questions).

### News

| Callback | What happened |
|---|---|
| `script:Damaged(health)` | A shot hurt the unit: the health it has left, in points. |
| `script:Hit(direction, x, z)` | A shot hit the unit, from where. |
| `script:Rocked(direction, x, z)` | The unit's own weapon pushed it. |
| `script:TargetLost(weapon)` | The weapon lost its target. |
| `script:OrderChanged(order)` | The unit's order is another than a tick ago: `order` is [`self.order`](#a-units-fields), or `nil` when it has none now. The order it has at its first tick, or at the first after a load or a reload, is not told. On the owner's machine. |
| `script:SharedChanged(name, value)` | A shared value of the player was set. See [Shared values](#shared-values). |
| `script:WindChanged(speed, heading)` | A wind generator is told the wind: its speed, and where it blows. |
| `script:MetalChanged(amount)` | A metal extractor is told the metal of the ground under it. |
| `script:PaceChanged(n)` | An aircraft changes its pace: `n` is 1, 2 or 3. |
| `script:SurfaceChanged(n)` | A unit that goes over land and water is over something else: `n` is 1 to 4, and 4 is dry land. |
| `script:Mounted(host, hardpoint)` | The unit itself was finished as an [extension](#extensions) on another unit's hardpoint. |
| `script:Became(old, ...)` | The unit was made in another's place by [`self:Become`](#one-unit-in-anothers-place): `old` is that unit, then come the values it handed on. |
| `script:Message(from, name, ...)` | A unit sent it something, or the player used its [menu](#a-menu-for-the-unit). See [Sending](#sending). |
| `script:Loaded()` | The unit came out of a saved game. See [Saved games](#saved-games). |
| `script:Reloaded()` | The file was read again. See [Reloading](#reloading). |
| `script:Killed(severity)` | The unit dies. The one news that answers: see [Questions](#questions). |

`direction` is the compass angle of the push or the hit, and `x` and `z` are the two tilts COB's script gets. `WindChanged`'s `speed` is the game's own whole number for it, and `MetalChanged`'s `amount` likewise: 36 under a 3 by 3 extractor on bare ground in stock TA.

### News of a unit on its pieces

The same eight for a build, an extension, a drone, an aircraft on a pad and a passenger. Each gets the unit and the name of its hardpoint.

| Callback | What happened |
|---|---|
| `script:UnitBegun(unit, hardpoint)` | It was begun there. |
| `script:UnitFinished(unit, hardpoint)` | It is finished. |
| `script:UnitCancelled(unit, hardpoint)` | It was cancelled or destroyed before it was finished. |
| `script:UnitArrived(unit, hardpoint)` | It came aboard: an aircraft set down, a drone docked, a passenger was taken. Not for one that was built there, until it has left and comes back, and not when it goes from one hardpoint to another. |
| `script:UnitLeft(unit, hardpoint)` | One that had arrived is gone from there, and lives. |
| `script:UnitLost(unit, hardpoint)` | It is gone for good: destroyed, or an extension taken off. For a drone, wherever it was: destroyed, captured or given away. |
| `script:UnitIdle(unit, hardpoint)` | A drone has done what it was told, or can no longer. |
| `script:UnitRepaired(unit, hardpoint)` | A drone is whole again, on a hardpoint that repairs. |

In `UnitCancelled` and `UnitLost` the unit is no longer there. The `unit` they get still has its `id`, `name`, `info` and `progress`, so a script can build the next one with `self:Build(unit.name, hardpoint)`. Every other field is `nil`.

### Questions

The game waits for the answer, so a question cannot sleep or wait: calling a waiting function in one is an error.

| Callback | Gives back |
|---|---|
| `script:FireFrom(weapon)` | The piece the shot leaves. |
| `script:AimFrom(weapon)` | The piece the weapon aims from. |
| `script:SweetSpot()` | The piece enemies aim at. |
| `script:NanoFrom()` | The piece the build spray leaves. |
| `script:ChooseTarget(weapon, targets)` | The target the weapon takes, or nothing. See [The two questions](#the-two-questions). |
| `script:CanFire(weapon)` | `false` to hold the shot. |
| `script:ChooseHardpoint(name [, unit])` | The hardpoint the next unit of the player's build queue is built on; with `unit`, the one that passenger goes to. Nothing to let it wait. See [Hardpoints](#hardpoints). |
| `script:CanCallIn(aircraft)` | `true` to call in a damaged aircraft that has nothing to do. See [Pads for aircraft](#pads-for-aircraft). |
| `script:Killed(severity)` | The wreck: `1`, `2`, `3` or `"none"`. `severity` is 0 to 100 and more. |

- When one of the first four gives something that is not a piece of the unit, the model's first piece is used and the error is logged.
- A script without `NanoFrom` leaves the game its own answer.
- **A script without `Killed` leaves the first wreck.** So does a `Killed` that returns nothing, or fails.
- **An empty weapon slot is not asked about.**
- When the unit dies in a way that takes no wreck from the script, the game starts `Killed` as a thread, with the severity, and does not use what it returns.

### Answers that never change

`FireFrom`, `AimFrom`, `SweetSpot` and `NanoFrom` can be a value in place of a function: a piece, or a list of pieces that take turns, shot by shot for each weapon.

```lua
script.AimFrom = turret
script.FireFrom = { barrel1, barrel2 }
```

### What a script adds to the game's own behaviour

These are something only a Lua script has. Each is an opt-in: a script without it is treated exactly as a `.cob` is.

| Callback | Without it |
|---|---|
| `ChooseHardpoint` | A unit goes on the first free hardpoint that takes it, in the order of the model's pieces. |
| `UnitFinished` | What is built on a `"build"` hardpoint leaves at once. |
| `ChooseTarget`, `CanFire` | The game picks each weapon's target, and a weapon that is loaded and aimed fires. |
| `Steer` | The game steers the unit. |
| `CanCallIn` | Only aircraft on a patrol or in a fight come to the unit's pads by themselves. |
| `Reloaded` | After `+units reload` the unit starts afresh at `Create`. |
| `OrderChanged`, `SharedChanged`, `Mounted`, `Became`, `Message`, `Loaded` and the other `Unit...` news | The script is not told. |

## The unit and the game

### A unit's fields

`self`, an enemy, a drone, the unit an order is about: every unit has the same fields. Pick one up in a callback, in `self.order.unit`, or with [`Game.Units`](#finding-units).

| Of any unit | |
|---|---|
| `id` | Its number in the game. Always there. |
| `name`, `title` | Its name in capitals, as in its unit file, and the name the game shows. |
| `info` | What the mod's files say of it, as [`Game.UnitInfo`](#what-the-mods-files-say) gives it. One table for all units of that name: read it, do not write to it. |
| `owner` | The [player](#players) it belongs to. |
| `health`, `maxHealth` | In the game's points. |
| `progress` | 0 for a frame just begun, up to 1 for a finished unit. |
| `kills` | How many units it has destroyed. The player's own units only. |
| `x`, `y`, `z` | Its place in map pixels. `y` is the height. |
| `vx`, `vy`, `vz` | How fast its place changes, in map pixels a second. For `self`: what the last tick changed it by, whatever moved it. |
| `heading` | Where it faces, in degrees: 0 down the map, 90 towards its right edge. |
| `layer` | `"ground"`, `"air"` or `"carried"`. A ship on the water is on the `"ground"`, and so is an aircraft that has landed, on land or on water. |

| Of the player's own units | |
|---|---|
| `order` | What it is doing, or nothing. `{ kind = , unit = , x = , y = , z = }`: `kind` is the game's own name for the order, such as `"Moving"`; `unit` the unit it is about, if any; `x, y, z` its point on the map, if it has one. A unit with nothing to do mostly has an order too, `"Standby"`, with neither. |
| `host` | The unit it sits on, or a drone's mothership, also while the drone is away. |
| `hardpoint` | The name of the hardpoint, or of the piece, it sits on. |
| `role` | What it is there: `"build"`, `"extension"`, `"drone"`, `"aircraft"` or `"passenger"`, from the moment it is begun. |
| `building`, `buildProgress` | The name of the unit it works on, and how far that is, 0 to 1. |
| `on` | It is switched on. |
| `armored` | It is armoured, as a solar collector is when it has closed. |
| `busy` | It is in the middle of something, such as loading. |
| `buildStance` | A builder stands ready. |
| `yardOpen` | A plant's yard is open. |
| `buggerOff` | Units in the way are asked to leave. |
| `fireState` | The standing fire order: `"hold"`, `"return"` or `"atwill"`. |
| `moveState` | The standing move order: `"hold"`, `"maneuver"` or `"roam"`. |
| `metalMake`, `metalUse`, `energyMake`, `energyUse` | A second, as the game shows it. |

| Of the player's own units with a Lua script | |
|---|---|
| `queue` | What the player has queued with it and no piece has taken yet: `{ { name = , count = }, ... }`. |
| `menu` | The values of its [menu](#a-menu-for-the-unit): `unit.menu.rebuild`. |
| `longestReload` | The longest reload of its weapons, in seconds. |

| Of `self` alone | |
|---|---|
| `mine` | `true` when its owner plays on this machine, a person or the computer. |
| `weapons` | Its [weapons](#weapons). Also there for a finished unit on one of its pieces that runs a Lua script. |

- **A script is told of another unit what the game would show the owner of its own unit, and no more.** What the owner does not see is `nil`, and so is every field but `id` of a unit that is gone. Another player's unit that hides its damage has no `name`, `health` or `maxHealth`.
- **A unit value holds the unit's number and nothing else.** `a == b` is true for two values of one unit, and `tostring(unit)` is `"unit 257"`. The game gives the number of a unit that is gone to a later one, so a value kept for long can come to mean another unit.
- A unit value can be kept in `self`. It cannot be a table's key in a [saved game](#saved-games): use `unit.id`.
- A script keeps nothing in another unit's value: `drone.task = 5` is an error. A table of its own does, under `unit.id`.

### The unit's settings

| Function | What it does | COB's value |
|---|---|---|
| `self:SetOn(yes)` | Switches the unit on or off. The game starts `Activate` or `Deactivate`. | `ACTIVATION`, 1 |
| `self:SetBuildStance(yes)` | Says that a builder stands ready. The game waits for it before it asks where the spray comes from. The stock plants set it once their yard is open. | `INBUILDSTANCE`, 5 |
| `self:SetBusy(yes)` | Says that the unit is in the middle of something. | `BUSY`, 6 |
| `self:SetYardOpen(yes)` | Opens or closes a plant's yard. The game refuses to change it while a unit stands in the way, so read `self.yardOpen` after. | `YARD_OPEN`, 18 |
| `self:SetBuggerOff(yes)` | Asks units in the way to leave. | `BUGGER_OFF`, 19 |
| `self:SetArmored(yes)` | Makes the unit armoured, or not. | `ARMORED`, 20 |
| [`self:SetHealthBar(yes)`](#the-health-bar) | Shows or hides its health bar. | none |

Only `false` and `nil` set one off: `0` is on, unlike in COB. The last kind of setting, how the unit moves, is under [Limits](#limits).

`self:SetYardOpen` does nothing on a unit with no yard map, and `self.yardOpen` reads `false` there. The engine itself crashes on that, for a `.cob` too.

A plant opens for a build this way, as the stock plants do:

```lua
function script:Activate()
	self:Restart("yard")
	-- open the doors here, then:
	self:SetYardOpen(true)
	while not self.yardOpen do          -- a unit stands in the yard
		self:SetBuggerOff(true)
		self:Sleep(1.5)
		self:SetYardOpen(true)
	end
	self:SetBuggerOff(false)
	self:SetBuildStance(true)           -- the plant stands ready
end
```

### Finding units

`Game.Units([filter]) --> a list of units`

`Game.Unit(id) --> the unit of that number, or nothing`

The units that fit the filter. Without `owner` they are the player's own, so `Game.Units()` lists all of those, with a Lua script or not.

```lua
Game.Units{ owner = "enemy", near = self, within = 400 }       -- the enemies in sight, nearest first
Game.Units{ host = self, role = "drone" }                      -- this unit's drones
Game.Units{ builder = self, name = "ARMFLASH" }                -- what it built of them, set down since or not
Game.Units{ owner = { "me", "ally" }, builds = true }          -- every builder of the team
```

| Filter field | Passes |
|---|---|
| `owner` | `"me"`, `"ally"` or `"enemy"`. **Enemies only while the player sees them**, and in a network game only on the machine of the unit's owner, which alone knows that. |
| `near` with `within` | Units within that many map pixels of a unit: `near = self, within = 300`. The list is then in order, the nearest first. `near` alone gives all of them in that order. |
| `host` | Units on the pieces of that unit, and its drones, also those that are away. |
| `role` | What they are there: see [`unit.role`](#a-units-fields). |
| `builder` | Units that unit built on its pieces. |
| `category` | Units with that word in the `Category` of their unit file. |
| any field of [`info`](#what-the-mods-files-say) | `name = "ARMPW"`, `flies = true`, `range = { min = 400 }`, also `any`, `none` and `test`. |

- Fields combine: a unit has to fit all of them.
- **A list means any of them**: `role = { "drone", "extension" }`.
- A field that does not exist is an error.
- `Game.Units` and `Game.Unit` work in a callback or a thread, not while the file loads.

### How far and where to

| Function | Gives back |
|---|---|
| `self:DistanceTo(unit)`, `self:DistanceTo(x, z)` | How far it is there on the map, in map pixels. |
| `self:AngleTo(unit)`, `self:AngleTo(x, z)` | The compass angle to there, counted as `heading` is. |

Both work on every unit: `drone:DistanceTo(foe)`. Nothing when one of the two is out of sight. To point a turret at something, take the unit's own heading off: `self:Turn(turret, "y", self:AngleTo(foe) - self.heading)`.

### Players

`Game.Player(id) --> player, or nothing`, `Game.Players() --> a list of players`

`unit.owner` is one too.

| Field | |
|---|---|
| `id`, `name`, `side` | Its number from 1, its name and its side. |
| `relation` | `"me"`, `"ally"` or `"enemy"`, as the owner of the script's unit sees the player. |
| `ai`, `alive`, `kills`, `losses` | |
| `color`, `prefix` | One number, `0xRRGGBB`; and how the names of the side's art begin. |
| `metal`, `energy` | Each `{ stored, storage, income, use }`. Not there for an enemy. `income` and `use` are there only while this machine knows them: for a living ally whose owner plays on another machine they are not. |
| `shared` | The player's [shared values](#shared-values), by name. The unit's own player only. |

### What the mod's files say

`Game.UnitInfo(name) --> info, or nothing`, `Game.UnitInfo(name, filter)`, `Game.UnitInfo(filter [, sort]) --> a list of infos`

`unit.info` is the same table. A name is in any letter case, and one there is not gives nothing.

| Fields | Meaning |
|---|---|
| `name`, `title`, `description`, `side` | `name` is in capitals. |
| `metal`, `energy`, `buildTime` | What it costs. |
| `health` | Its full health, in the game's points. |
| `mobile`, `builds`, `armed`, `flies`, `hovers`, `water`, `cloaks`, `makesMetal` | `true` or `false`. `water`: it needs water to stand or swim in. `makesMetal`: out of energy. |
| `speed` | Map pixels a second. |
| `sight`, `range`, `radar`, `sonar`, `jammer` | How far each reaches. `range` is the weapon's that reaches farthest. |
| `metalMake`, `energyMake`, `extractsMetal`, `windPower`, `tidalPower`, `metalStorage`, `energyStorage` | What it gives and holds. |
| `footX`, `footY` | The map squares it stands on. |

A filter is a table of fields and what each must be:

```lua
Game.UnitInfo({ flies = true, side = "ARM" }, "-speed")       -- ARM's aircraft, the fastest first
Game.UnitInfo{ range = { min = 400 }, mobile = true }
Game.UnitInfo{ name = { "ARMCOM", "CORCOM" } }                -- a list: any of them
Game.UnitInfo{ any = { { flies = true }, { hovers = true } } } -- also none = { ... } and test = function(info) ... end
```

`sort` is a field's name, with `-` before it for the largest first. A field an info does not have is an error. The build menus are not known to a unit script: there is no `makes`, `builtBy` or `canBuild` here.

### The game

| | |
|---|---|
| `Game.time` | Seconds of play. |
| `Game.waterLevel` | The height of the sea, in map pixels. |
| `Game.GroundHeight(x, z)` | The ground's height at a point, in map pixels. `x` and `z` are from 0 to 32767: a number outside that is an error. |
| `Game.Random(low, high)` | A whole number from `low` to `high`, both from -1,000,000,000 to 1,000,000,000. |
| `Game.Log(...)` | Writes a line to the log, after `[Units] NAME:`. `print` does the same. |

Use `Game.Random`, not `math.random`: it is the game's own draw, the one COB's `rand` takes from. It and `Game.GroundHeight` are called in a callback or a thread, not while the file loads.

### self:Get and self:Set

```lua
self:Get(id [, a, b, c, d]) --> a whole number
self:Set(id, value)
```

COB's `get` and `set`, by the value's number and in COB's own numbers. They are there for a port, and for what has no field or function of its own.

- Each of `a` to `d` is a whole number of 32 bits, a unit, which stands for its number, or a piece, which stands for its place in the model. One left out is 0.
- `Get` knows the numbers 1 to 20 and gives 0 for any other. A unit's number that is no unit gives 0.
- `Set` changes the values 1, 5, 6, 18, 19 and 20, the six of [the unit's settings](#the-units-settings). Any other does nothing.
- A number with a fraction, or one past 32 bits, is an error.

| | | | |
|---|---|---|---|
| 1 `ACTIVATION` | 6 `BUSY` | 11 `UNIT_HEIGHT` | 16 `GROUND_HEIGHT` |
| 2 `STANDINGMOVEORDERS` | 7 `PIECE_XZ` | 12 `XZ_ATAN` | 17 `BUILD_PERCENT_LEFT` |
| 3 `STANDINGFIREORDERS` | 8 `PIECE_Y` | 13 `XZ_HYPOT` | 18 `YARD_OPEN` |
| 4 `HEALTH` | 9 `UNIT_XZ` | 14 `ATAN` | 19 `BUGGER_OFF` |
| 5 `INBUILDSTANCE` | 10 `UNIT_Y` | 15 `HYPOT` | 20 `ARMORED` |

## Pieces

`axis` is `"x"`, `"y"` or `"z"`.

### self:Turn and self:Move

```lua
self:Turn(piece, axis, degrees)                    -- at once
self:Turn(piece, axis, degrees, speed)             -- at degrees a second
self:Turn(piece, axis, degrees, { time = 2 })      -- in 2 seconds of game time
self:Turn(piece, axis, degrees, { time = 2, ease = "inout" })
self:Move(piece, axis, distance, ...)              -- the same four forms
```

- A timed move takes its time in game seconds, so it follows the game's speed.
- `ease` is `"linear"`, `"in"`, `"out"`, `"inout"`, or a function that takes 0 to 1 and gives 0 to 1. The move always ends on its target exactly. A function of your own cannot move pieces; one that fails or gives no number is dropped, and the move goes on evenly.
- `time` is 0 to 3,600 seconds. 0 is at once.
- A speed is 0 or more. Below 0 is an error.
- A timed turn goes the short way round.
- A new `Turn`, `Move` or `Spin` of the same piece and axis replaces the one under way. `StopSpin` ends a timed `Turn` of its piece and axis too.

### self:Spin and self:StopSpin

```lua
self:Spin(piece, axis, speed)                  -- at once at degrees a second; negative turns the other way
self:Spin(piece, axis, speed, acceleration)
self:StopSpin(piece, axis)
self:StopSpin(piece, axis, deceleration)
```

The acceleration is COB's number: the speed gains that many degrees a second **at each game tick**, 30 times a second, until it reaches `speed`. `self:Spin(dish, "y", 60, 5)` is at full speed after 12 ticks.

### self:WaitTurn and self:WaitMove

`self:WaitTurn(piece [, axis])`, `self:WaitMove(piece [, axis])`

Waits until the piece has arrived, on one axis or on all three. It always waits to the unit's next [turn](#turns) at least, as COB's `wait-for-turn` does. A spin never arrives.

### self:IsTurning and self:IsMoving

`self:IsTurning(piece [, axis]) --> true or false`

### Where a piece is

| Function | Gives back | Unit |
|---|---|---|
| `self:PieceAngle(piece, axis)` | The piece's turn about the axis, -180 to 180. | degrees |
| `self:PieceOffset(piece, axis)` | How far the piece is from where the model has it. | what `Move` takes |
| `self:PiecePosition(piece)` | `x, y, z`: where the piece is on the map now. Nothing when it cannot be told. | map pixels |

After `self:Move(gun, "y", 6)`, `PieceOffset` gives 6 and `PiecePosition`'s height is 15 more. See [Units of measure](#units-of-measure).

### Looks

`self:Show(piece)`, `self:Hide(piece)`, `self:Cache(piece)`, `self:DontCache(piece)`, `self:Shade(piece)`, `self:DontShade(piece)`

### The health bar

`self:SetHealthBar(shown) --> true, or false and why`

`self:SetHealthBar(false)` hides the unit's health bar, and `self:SetHealthBar(true)` shows it again. It is the bar the game draws under each of the player's own units when the player has damage bars on.

- It changes what is drawn and nothing else: the unit's health, and what `unit.health` gives, stay as they are. It works on every machine, whichever decides for the unit.
- It is for a unit whose health the player has no use for, such as an [extension](#hardpoints) that is hit as a part of its host. A hardpoint can hide it with [`healthBar = false`](#hardpoints), or the unit's own script says `self:SetHealthBar(false)` in `Create`. The bar also shows how a build goes: to keep it until the unit is finished, wait first, with `while self.progress < 1 do self:Sleep(0.1) end`.
- The bar is shown again in a loaded game until the script hides it again. `Create` runs in a loaded game too, so a call there holds.
- `shown` is `true` or `false`: anything else is an error. `false, "the game's code for the health bars is not the stock one: none is hidden"` when TADR could not put its call in.

### self:Explode

```lua
self:Explode(piece, "shatter")
self:Explode(piece, { "fall", "smoke", "fire", bitmap = 2 })
```

The words are `"shatter"`, `"explode"`, `"fall"`, `"smoke"`, `"fire"` and `"bitmap"`. `bitmap = 1` to `5` picks the look of the debris.

### self:Emit

`self:Emit(piece, kind)`

| `kind` | COB's number |
|---|---|
| `"vtol"` | 0 |
| `"thrust"` | 1 |
| `"wake"` | 2 |
| `"wake2"` | 3 |
| `"reversewake"` | 4 |
| `"reversewake2"` | 5 |
| `"smoke"` | 257 |
| `"blacksmoke"` | 258 |
| `"bubbles"` | 259 |

## Threads and waiting

A thread is a function that can wait while the game goes on. Every command and every piece of news the game calls is one. A unit can have 64 at a time.

| Function | What it does |
|---|---|
| `self:Sleep(seconds)` | Waits that many whole game ticks: the seconds times 30, cut down to a whole number, as COB's `sleep` counts its milliseconds. A sleep of less than one tick, `self:Sleep(0)` too, waits for the unit's next [turn](#turns). |
| `self:WaitUntil(test [, seconds])` | Calls `test()` at each of the unit's turns until it gives a true value. Gives `false` if the seconds ran out first. |
| `self:Start(fn, ...)` | Starts `fn(self, ...)` as a thread and gives the thread back. The call returns at once; the thread runs when its turn comes, as a script started by COB's `start-script` does. It takes 16 arguments at most. The thread is the game's to run: `coroutine.resume` refuses it. |
| `self:Call(fn, ...)` | Starts `fn(self, ...)` as a thread and waits until that thread has ended: COB's `call-script`. See below. |
| `self:Stop(thread)` | Ends a thread. One that stops itself goes on until it next waits or returns. |
| `self:IsRunning(thread)` | Whether it is still there. |

When the unit already has its 64 threads, `Start` gives nothing and `Call` does not wait, and a line in the log says so.

### Turns

A unit's threads run in turns. In a turn each thread that is ready runs once, until it waits again or ends. The threads go in the order of their places, and a new thread takes the lowest free place of the unit's 64. So a thread started in a turn runs in that same turn when its place comes after its starter's, and in the unit's next turn when it comes before.

A unit has one turn every game tick. The game gives it one more, inside the tick, each time it starts a callback that is to run at once: `Create`, `StartMoving`, `StopMoving`, `PaceChanged`, `SurfaceChanged`, `StartTransport`, `Pickup` and `Drop` are among those. The other callbacks first run at the unit's next turn.

So `self:Sleep(0)` is one tick as a rule, and less when the game starts one of the unit's callbacks in the same tick. A wait never ends in the turn it began in.

This is how the engine runs COB scripts, turn for turn. It is why a Lua port can do at each tick what its `.cob` does.

### self:Call

`self:Call(fn, ...)`

Two ways to call a function of the script:

```lua
self:Recoil()               -- plain Lua: runs inside this thread, now
self:Call(self.Recoil)      -- COB's call-script: a thread of its own, and this one waits for it
```

- A plain call is part of its caller. It can sleep and wait, and its caller goes on the moment it returns. Use it wherever the tick does not matter.
- `self:Call` does what COB does. The called function is a thread of its own, started as `self:Start` starts it. The caller waits until that thread has ended, by itself, by an error, by `self:Stop` or by a signal. It then goes on in the turn the thread ended in when its own place comes after, and in the unit's next turn otherwise. It never goes on in the turn it called in.
- `self:Call` gives nothing back. It works in a thread, not in a question.
- The called thread listens for the tags its caller listens for, as a started one does.

### Tags

A tag marks threads so that one call can end them. A tag is any value but `nil`: a text such as `"aim"` reads well.

| Function | What it does |
|---|---|
| `self:Listen(tag)` | This thread now ends when the tag is signalled. |
| `self:Unlisten(tag)` | This thread no longer ends when the tag is signalled. `self:Unlisten()`, with no tag, is for every tag. |
| `self:Signal(tag)` | Ends every *other* thread of the unit that listens for the tag. |
| `self:Restart(tag)` | Both: ends the older threads with the tag, then listens for it. |

A thread started with `self:Start` or `self:Call` listens for what its starter listens for at that moment. What either does with its tags afterwards is its own.

`Listen`, `Unlisten` and `Restart` work only in a thread. `Signal` also works in a question, and ends every thread that listens for the tag.

## Weapons

A Lua unit has one `Aim`, one `Fire`, one `FireFrom` and one `AimFrom` for all its weapons, and each is told which weapon it is for. The game stays the only one that aims and fires. The script steers it: it says which target a weapon takes, and it may hold a shot back.

The weapons, and how many there are, come from the unit file: `Weapon1` to `Weapon3`, and up to `Weapon16` in a build that also has `EXTRA_WEAPONS_ENABLE`. `self.weapons` has an entry for each, in that order, as far as the last one the file names.

```lua
-- Eight guns under one Aim. Each takes a target of its own where there are several.
function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)                -- a tag for each weapon: one tag for all would end the others' aim
	self:Turn(turrets[weapon.index], "y", heading, 180)
	self:WaitTurn(turrets[weapon.index], "y")
	return true
end

function script:ChooseTarget(weapon, targets)
	return targets[(weapon.index - 1) % #targets + 1]
end
```

### What a weapon offers

| Field | |
|---|---|
| `weapon.index` | Its number, from 1. |
| `weapon.name` | Its weapon's name in the weapon files, in capitals. `nil` for a slot without a weapon. |
| `weapon.info` | The weapon file's facts, as `Game.WeaponInfo(weapon.name)` gives them. |
| `weapon.target` | What it aims at now: a unit, or a table `{ x = , y = , z = }` for a point, or nothing. |
| `weapon.reloadLeft` | Seconds until it has reloaded, and 0 when it has. `math.huge` for one that keeps a stockpile and has no shot in it, and nothing for a slot without a weapon. |

| Function | |
|---|---|
| `weapon:CanHit(unit)`, `weapon:CanHit(x, z)` | Whether it may shoot at that unit and reaches it from here: the game's own two tests, with what the owner sees. Or whether it reaches that point of the map. |
| `weapon:SetTarget(unit)`, `weapon:SetTarget(x, z)` | The script's own target for the weapon. `true`, or `false` and why. |
| `weapon:ClearTarget()` | Takes the script's target back and leaves the weapon none: the game picks its next. `true`, or `false` and why. |

- `self.weapons[n]` is the unit's own table for weapon `n`, with a copy of what the script's `weapons` list has for it. The weapon callbacks get this table as `weapon`, so a script can keep a weapon's state in it. The five fields above are the game's: writing to one is an error, and a `weapons` list that names one is refused.
- The functions are called on one of the unit's own weapons, or on a [finished unit's on its pieces](#how-an-extension-lives), in the unit's calls and threads.
- **`weapon:SetTarget` is a preference the game keeps for the script.** It takes a unit the weapon can hit now, gives the weapon that target at once, and then holds it there: whatever target the game or an order would give the weapon instead, the weapon keeps the script's. The game aims and fires as usual. Setting the same target again changes nothing, so it does not start the aim over. It ends with `ClearTarget`, or when the target dies, leaves the weapon's reach or goes out of the owner's sight.
- **A unit that is paralysed or still under construction does not shoot**, whatever target its script sets: the weapon takes the target up when that is over. Nor does one that is carried, unless its [hardpoint](#hardpoints) says `fights = true`, or an air base (`IsAirBase=1`) carries it, which the game does not silence. A paralysed host silences what is on it. A paralysed unit's builds stand still too, and what `self:GoTo` and its like ask waits.
- `SetTarget` refuses with `the weapon cannot hit that unit now` or `the weapon cannot hit that point now`.
- **A point is held the same way.** The weapon fires at the ground there, or at the sea, whoever stands on it, until `ClearTarget`, another `SetTarget`, or until the weapon no longer reaches it. A weapon for aircraft alone takes no point. An attack order on the ground comes to [`OrderChanged`](#news) with its `x` and `z` and no `unit`: a host passes it on to its extensions so.
- A target the script set is not kept in a saved game. Set it again in `Loaded`.

`Game.WeaponInfo(name)` gives one table a weapon, the same for every script, or nothing: read it, do not write to it.

| Field | Meaning |
|---|---|
| `name`, `title` | The weapon's name and the name the game shows. |
| `range`, `areaOfEffect` | In map pixels. |
| `damage` | Its `default` damage. |
| `reload` | Seconds between shots, for an unhurt unit with no kills. |
| `velocity` | Map pixels a second. |
| `energy`, `metal` | What a shot costs. |
| `turret`, `ballistic`, `lineOfSight`, `vlaunch`, `beam`, `tracks`, `dropped`, `stockpile`, `commandFire`, `paralyzer`, `toAir`, `underwater` | `true` or `false`, as the weapon file's switches of those names. |

### The two questions

Both answer at once: they cannot sleep or wait.

| Callback | When | Answer |
|---|---|---|
| `script:ChooseTarget(weapon, targets)` | The game is about to give the weapon a target. `targets` are units the weapon can hit: the game's own choice first, an order's target if there is one, then the others nearest first. 64 at most. | One of them, or nothing. |
| `script:CanFire(weapon)` | The weapon has a target, has reloaded, reaches the target and can pay for the shot; if it has a turret or launches upward, its `Aim` has answered. | `false` holds the shot. Anything else lets it go. |

- **`ChooseTarget` with nothing** (`nil` or `false`) leaves the weapon without a target. It is asked again when the game next offers one: about once a second for a unit that fires at will, and not within half a second. A unit that holds its fire is offered a target only by an order.
- While the game offers the same unit and the one the script chose can still be hit, the script is not asked again.
- An answer that is not one of `targets` is logged, and the game's own choice stands. So does it when `ChooseTarget` fails.
- A weapon whose target the script set with `SetTarget` is not asked about.
- **`CanFire` is asked at every tick** while the weapon stays loaded and aimed, so it should be quick. A failing `CanFire` lets the shot go.
- A weapon that must stay silent: `ChooseTarget` gives nothing. A salvo, or a shot at the script's own moment: `CanFire` gives `false` until then.
- **An order does not bind the script.** The target of an attack order is offered first, and `ChooseTarget` may take another. `ClearTarget` takes the weapon off an order's target too; the order stays until its target is gone or the player gives another.
- `SetTarget`, `ClearTarget`, `ChooseTarget` and `CanFire` work on the owner's machine only: see [Network games](#network-games).

### Coming from COB's eight threads

A COB unit has eight threads for everything it runs, and an aim that waits for its turret holds one. A unit with eight weapons whose aims all wait has none left for the ninth start, which the game then drops. A Lua unit has 64, so each weapon's `Aim` can wait.

## Hardpoints

A turret, a drone, a passenger, an aircraft under repair and a unit being built are all the same thing: a unit on a piece of another one. `script.hardpoints` says which pieces those are and what each is for.

```lua
script.hardpoints = {
	turret1 = { holds = "extension", takes = { "HULLGUN", "HULLAA" } },
	dock1   = { holds = "drone", takes = { "HULLBUG" }, range = 600, repairs = true },
	pad     = { holds = "build" },
	deck    = { holds = "aircraft" },
	seat1   = { holds = "passenger", fights = true },
}
```

A key is a piece's name, or the piece. `holds` fills in all the settings, and you write only what is different.

| `holds` | What sits there | `takes` | Can also be set |
|---|---|---|---|
| `"build"` | [A unit that is built there and let go](#building-on-the-units-pieces) | optional | `healthBar` |
| `"extension"` | [A turret, a radar: built there, and stays](#extensions) | needed | `targetable`, `healthBar` |
| `"drone"` | [A drone's dock: it is built there, and comes back](#drones) | needed | `range`, `orphans`, `repairs`, `fights`, `targetable`, `healthBar` |
| `"aircraft"` | [A pad that repairs the player's aircraft](#pads-for-aircraft) | not there | `repairs`, `healthBar` |
| `"passenger"` | [A place for a carried unit](#carrying-other-units) | optional | `fights`, `healthBar` |

| Setting | The question it answers | Default |
|---|---|---|
| `takes` | Which units may sit here? A name, or a list of up to 16. | Any. |
| `fights` | Does it shoot while it is on board? | An extension does, nothing else. |
| `targetable` | Is it hit and hurt [by itself](#shot-at-by-itself) while on board? | A drone is, nothing else. |
| `healthBar` | Is its health bar shown while on board? | Yes. |
| `repairs` | Are this unit's drones repaired here? On a pad for aircraft: drones too. | No. |
| `range` | How far from this unit do the drones go? 1 to 65535 map pixels. | As far as the drone's own longest weapon reaches. |
| `orphans` | What becomes of drones that are away when this unit is gone? `"die"`, or `"stay"` as ordinary units. | `"die"`. |
| `commands` | Who orders it? `"script"` for a drone, `"game"` for all others. It can be written down and not changed. | |

- **A unit builds only on hardpoints**, whoever starts the build: those that hold `"build"`, `"extension"` or `"drone"`.
- **Two docks that take the same drone** must say the same `range` and `orphans`.
- **Wherever a function takes a hardpoint, a piece will do**: `self:UnitOn("turret1")` and `self:UnitOn(turret1)` are the same. Capitals do not matter. The callbacks get the name, as the script wrote it.
- **The table is read once, when the file loads.** What does not go together, a name that is no piece, and a setting there is not are errors with the hardpoint's name, and the file is refused. A unit has 32 hardpoints at most, all among the model's first 127 pieces.

| Function | |
|---|---|
| `self:Build(name, hardpoint) --> unit`, or `false` and why | [Starts a build](#building-on-the-units-pieces) there. |
| `self:Attach(unit [, hardpoint])` | [Takes a unit aboard](#carrying-other-units). |
| `self:Detach(unit [, x, z])` | Sets one down, or [lets a finished build go](#setting-a-unit-down). |
| `self:Remove(unit)` | [Takes it out of the game](#taking-one-away): cancels a build, takes off an extension. |
| `self:UnitOn(hardpoint) --> unit`, or nothing | Who is there, also under construction. |
| `unit:SetBuildSpeed(part)` | The part of the build speed a unit under construction gets, 0 to 1. |
| `unit:SetTargetable(yes)`, `unit:SetHealthBar(yes)` | Change that setting for this unit. See [Shot at by itself](#shot-at-by-itself). |

To list them, ask for [`Game.Units{ host = self }`](#finding-units), with a `role` if you want one kind. What happens to them comes as [news](#news-of-a-unit-on-its-pieces).

**`script:ChooseHardpoint(name [, unit])`** answers where the next unit goes: a hardpoint, or nothing to let it wait. Without `unit` it is for the player's build queue; with it, for a passenger an air transport is about to take. A script without it uses the first free hardpoint that takes the unit. A wrong answer and an error are logged, and the unit waits.

## Carrying other units

The game decides which unit is carried. The script says where on the model, and for some transports it does the taking and the setting down.

`self:Attach(unit [, hardpoint]) --> true, or false and why`

Puts the unit on that hardpoint or piece. Without one it goes on the first free hardpoint that holds passengers and takes it. With `"hidden"` in its place it is carried out of sight. It takes

- a unit the game has offered this one: the last eight that `Pickup` or `ChooseHardpoint` were about;
- one it already carries, which moves to the other piece: one still under construction that is moved to a hardpoint for drones is a [drone](#drones) from then on, and a finished one is a passenger there;
- **a finished unit of the same player within 256 map pixels**, with no order of the player's.

`self:Detach(unit) --> true, or false and why`

Sets the unit down where its piece holds it.

**An air transport** needs no function at all, only a hardpoint. The game does the taking itself: it starts `StartTransport(height)`, puts the unit on the hardpoint some seconds later, and starts `StopTransport()` when it has set it down.

**A transport that loads by its script** (the stock hover transport and transport ship) is told which unit to take and which to set down:

```lua
script.hardpoints = {
	seat1 = { holds = "passenger", fights = true },     -- the infantry shoots from its seat
	seat2 = { holds = "passenger", fights = true },
}

function script:Pickup(unit)
	self:SetBusy(true)
	-- swing the arm out, then:
	self:Attach(unit)                   -- the first free seat
	self:SetBusy(false)
end

function script:Drop(unit, x, z)
	self:SetBusy(true)
	self:Attach(unit, arm)
	self:Move(arm, "x", 24)             -- hold it out over free ground
	self:Sleep(0.2)
	self:Detach(unit)
	self:Move(arm, "x", 0)
	self:SetBusy(false)
end
```

**A transport that loads by itself** finds its passengers with a filter:

```lua
function script:LoadNearby()
	for _, unit in ipairs(Game.Units{ near = self, within = 100, name = { "ARMPW", "ARMROCK" } }) do
		self:Attach(unit, "hidden")
	end
end
```

- **A passenger that fights** picks its targets, aims and fires as any unit does, from where its seat holds it, under its own fire order. A weapon that is fixed to the front of its unit needs the seat turned to the target.
- `UnitArrived` and `UnitLeft` tell of up to 64 units aboard.

### Pads for aircraft

A hardpoint that holds `"aircraft"` is a pad. The game puts an aircraft down on it, repairs it through `NanoFrom`, and takes it off again. The unit file needs `IsAirBase=1`. The game knows four pads of a unit at a time: of a unit with more, the free ones come first. The game's own rule says which aircraft come:

- An aircraft with under 3/4 of its health goes to a pad of its player by itself while it patrols or attacks, or fights for a unit it guards, and takes up its order again when it is repaired.
- The player sends one with the default command on the unit, which the right-click interface gives. That one stays on the pad until it is ordered away.
- An aircraft with nothing to do stays where it is, however damaged, and however near the pad.
- In Escalation, an aircraft whose unit file has `cantbetransported` goes to no pad at all, and the player cannot send it to one.

A script with `CanCallIn` adds the third case. Once a second the game asks it about each such aircraft of its player within 3,840 map pixels, the reach of the game's own search, that has under 3/4 of its health and may use a pad: the nearest first, 16 at most, and only while a pad is free for one more.

```lua
function script:CanCallIn(aircraft)
	return aircraft.name ~= "ARMPEEP"   -- true: it comes, is repaired, and flies back to where it was
end
```

An error in `CanCallIn` is logged and calls none in. It is asked on the owner's machine only.

### What Attach and Detach refuse

| Reason | When |
|---|---|
| `it is no finished unit of your player nearby, and the game has not given it to carry` | COB's `attach-unit` takes any unit of the map. |
| `no free hardpoint holds it as a passenger` | `Attach` without a hardpoint. |
| `the hardpoint turret1 takes no ARMPW` | It is not in `takes`. |
| `the hardpoint turret1 holds what is built there` | |
| `another unit carries it`, `a unit does not carry itself`, `the model has no such piece`, `there is no such unit any more` | |
| `a unit is carried on one of the model's first 127 pieces` | The engine keeps a carried unit's piece in seven bits. |
| `the game did not take it: a carried unit carries nothing, and a unit that carries is not carried` | The engine's own rule. |
| `this unit does not carry it` | `Detach` of a unit that is not on this one. |
| `it is an extension: Remove takes it off` | `Detach` of an extension. |
| `the ground under it is not free` | The game sets a unit down only where it can stand. Over the transport itself it cannot, so hold the piece out to the side first. A pad cannot set its aircraft down at all. |
| `another machine decides for this unit` | On another player's machine. See [Network games](#network-games). |

A refusal is not an error: the thread goes on. A value that is no unit or no piece is an error.

## Building on the unit's pieces

A Lua unit can build several units at the same time, each on a hardpoint, and it can do so while it moves. The player queues units in its build menu as in a plant's, or the script starts a build itself.

```lua
local script = Game.UnitScript{}
script.hardpoints = {
	pad1 = { holds = "build" }, pad2 = { holds = "build" },
	pad3 = { holds = "build" }, pad4 = { holds = "build" },
}

function script:UnitFinished(unit, hardpoint)   -- it stands finished on its pad
	self:Detach(unit, self.x + 80, self.z)
end

return script
```

`self:Build(name, hardpoint) --> unit`, or `false` and why, starts a build without the queue.

A unit under construction is a unit like any other, whose `progress` is under 1 and whose `role` says what it is there for:

| | |
|---|---|
| `Game.Units{ host = self, role = "build" }` | What is on the pads, finished or not: ask for `progress`. |
| `unit.progress`, `unit.name`, `unit.hardpoint` | How far it is, 0 to 1, what it is, and where. |
| `unit:SetBuildSpeed(part)` | Gives it that part of the unit's build speed from now on: 0 to 1, and 1 at the start. **0 pauses it**: the frame keeps what it has, until it is given a speed again. |
| `self:Remove(unit)` | Cancels it. The metal it took comes back, as for a plant's cancelled unit. |

**The unit file** makes a unit a builder with `Builder=1` and a `WorkerTime`. `self:Build` takes the units of its build list: its `canbuild` lines in `gamedata\sidedata.tdf` and the entries of the `download\` files that name it. The player's queue takes whatever the unit's build menu shows.

### Speed and cost

- **Each build gets the unit's whole `WorkerTime`**, like a plant of its own: a unit takes `BuildTime / (WorkerTime / 30)` ticks, whether one is under way or four. `WorkerTime / 30` is cut down to a whole number, as the engine has it for a plant.
- **Four builds spend four times the metal and energy a second.** Each is charged by the engine's own build step, tick by tick, so a player short of metal or energy has every build slowed.
- A build is a unit under construction that the unit carries. It follows its piece as the unit moves and the script moves the piece.
- **Only units that move are built on a piece.** The engine never lets a building be carried.

### Help from other builders

- **A builder told to guard the unit helps with one of its builds**, as it would help a plant. Several guards spread over the builds under way. When that build is done the guard takes the next.
- **A builder told to repair a frame on one of the unit's pieces helps to build it.** With a mobile builder selected, the pointer over such a frame means the frame; with anything else selected it means the unit that carries it.
- A guard does not begin on a build the script has paused. A speed of 0 stops the unit's own work: a builder already at work on that frame goes on.
- The game sends a helper to a point just down the map from the frame, as for a plant's. It walks around the unit to get there.

### The player's queue

A unit with hardpoints to build on keeps its own build queue. A left click on a button of its build menu adds a unit and a right click takes one away, five with Shift, and the buttons count what is queued and under construction, all as in a plant. A right click takes from the queue first and then cancels the newest build of that unit. Move and stop orders leave the queue alone. `self.queue` lists what no hardpoint has taken yet.

The first unit of the queue goes on the hardpoint `ChooseHardpoint(name)` answers, or on the first free one that takes it. The game looks for one

- when the player queues it, and when a build ends;
- again a second later, while there is none;
- again half a second later, while the hardpoint the script gave still has a unit on it;
- at once when the script changes its build stance with `self:SetBuildStance`.

A unit the game does not build on a piece (a building) is logged once and waits in the queue until the player takes it out. One that no hardpoint takes goes to the engine's own queue.

**A building is switched on while it has something queued or under construction**, and off after: the game starts `Activate` and `Deactivate`, as for a plant. A unit that moves is left as the player set it. `StartBuilding(0, 0)` comes with the first build and `StopBuilding` after the last, on every machine.

**A plant's script ported from COB** says which piece it builds on, and that it waits for its yard. It has no `UnitFinished`:

```lua
script.hardpoints = { pad = { holds = "build" } }

function script:ChooseHardpoint(name)
	if self.buildStance then return "pad" end       -- the yard is open
end
```

The plant then builds through this queue: it waits for its yard as the engine's order does, starts the unit in the same tick, and the unit leaves the pad by itself when it is finished. `abtest.py` runs a vehicle plant and a shipyard written this way beside their COB twins and finds the same script calls in the same ticks. With more than one hardpoint, the same plant builds several units at once.

### Setting a unit down

A script with `UnitFinished` decides when a finished unit leaves: it stays on its piece, carried, until `self:Detach`. A script without it has each unit set down the moment it is finished, where its piece holds it, as a plant's.

`self:Detach(unit)` sets the unit down where it is; `self:Detach(unit, x, z)` at that point of the map, which must be within the unit file's `BuildDistance` of the unit, or 100 map pixels when that is less. The unit is put on the ground there, or on the water.

| `Detach` of a build refuses with | When |
|---|---|
| `it is not finished` | `self:Remove` is rid of a frame. |
| `the point is out of reach: over 160 map pixels from the unit` | |
| `the point is not on the map` | A place past one of the map's edges. |
| `ARMFLASH cannot stand there`, `ARMFLASH cannot stand under its piece` | The unit can only be set down where it could move: a tank not on deep water, a boat not on land, nothing on a wreck, a building or another unit. |

- **A unit that is refused stays on its piece.** The script can try another point, or wait until the unit has moved on.
- **A unit on a piece takes its squares of the map**, where its piece holds it. So a unit over its own carrier's hull cannot be set down under its piece, and of two units held close together only one can: give a point beside the carrier, or hold the piece out first.
- An aircraft is let go where it is and flies; with a point, it is put there first.
- **A click on a unit that stands on the piece it was built on selects the unit that carries it**, whose build menu the player wants. The unit itself is selected once it is set down.

| `Build` refuses with | When |
|---|---|
| `there is no such unit` | |
| `ARMROY is not in the unit's build list` | |
| `ARMLLT does not move: the game carries no building` | |
| `the unit is no builder: its unit file has no Builder=1` | |
| `the piece is taken` | A build or a carried unit is on it, or a drone is on its way to it. |
| `the hardpoint turret2 takes no HULLRADAR` | It is not in `takes`. |
| `the unit is not finished itself`, `a unit that is carried builds nothing on itself` | |
| `the game made no ARMPT: the player has no room for another unit` | The player's unit limit. |
| `this game builds nothing on a unit's pieces` | TADR could not put its calls in, because the game's code there is not the stock one. |
| `another machine decides for this unit` | On another player's machine. |

A name or a piece that is no hardpoint to build on is an error, not a refusal.

### Taking one away

`self:Remove(unit) --> true, or false and why`

- **A unit under construction** is a cancelled build: the metal it took comes back, and the unit gets `UnitCancelled`.
- **A finished extension** goes without a wreck or a blast, and nothing is given back. Its script's `Killed` does not run: the engine removes it as it removes a cancelled build. The host gets `UnitLost`.
- What this unit did not build, or does not carry, is refused: `this unit did not build it, or does not carry it`.

## Extensions

An extension is a unit built on a hardpoint and kept there: a turret, a radar, a generator. It is a unit like any other, with its own unit file, model, weapons and script, so a hull with six turrets on it has six units' guns.

```lua
local script = Game.UnitScript{}
local mast = Game.Pieces("mast")
local GUNS = { holds = "extension", takes = { "HULLGUN", "HULLAA" } }
script.hardpoints = {
	turret1 = GUNS,
	turret2 = GUNS,
	mast = { holds = "extension", takes = { "HULLRADAR" } },
}

function script:UnitFinished(unit, hardpoint)
	if unit.name == "HULLRADAR" then self:Spin(mast, "y", 60) end
end

function script:UnitLost(unit, hardpoint)
	if unit.name == "HULLRADAR" then self:StopSpin(mast, "y") end
	self:Build(unit.name, hardpoint)            -- and it is built again
end

return script
```

The player finds the extensions in the host's build menu. A click on one queues it, and it is built on the first free hardpoint that takes it, or on the one [`ChooseHardpoint`](#hardpoints) answers. An extension costs what its unit file says, takes its `BuildTime`, and counts toward the player's unit limit.

### How an extension lives

- **It follows its piece and turns with it.** `self:Turn` of the hardpoint's piece turns the extension, and its own heading with it. It moves with the host.
- **It fights by itself.** Its weapons pick targets, aim and fire as any unit's do, with its own script's `Aim` and `Fire`, from where its piece holds it.
- **A host without an `Aim` of its own is as armed as its extensions.** Until a finished one has a weapon, the host's Attack button is grey, the pointer offers no attack and the unit takes no attack order. With the first gun it can attack, and with the last one gone it no longer can. The host's unit file still needs `canattack=1` and a `Weapon1`: the game gives a unit without them no attack order at all. A host whose script has an `Aim` keeps its own say, guns or not.
- **The host's fire state and move state are its own.** A host told to hold its fire has extensions that hold theirs.
- **The host's script can steer a Lua extension's weapons.** `unit.weapons` of a finished extension is that extension's own `self.weapons`, and each [weapon](#what-a-weapon-offers) in it works from the host's script: `self:UnitOn("turret1").weapons[1]:SetTarget(enemy)`. An extension on a COB script has no `weapons` here.
- **It has no orders, and is not selected.** A click on it selects the host, and a box drawn over both takes the host alone.
- **Its ranges show with its host's.** With `+showranges` on and Shift held, the game draws the weapon ranges of a selected unit's finished extensions, each named after the extension. The game's big map does not show them.
- **It is in its host's shadow.** The shadow of a unit that moves has the shape of the unit and of the finished units on it. The game draws no shadow for a unit that moves and whose file says `Floater=1` or `canhover=1`, so neither for what it carries.
- **It is a part of its host, or a target of its own**, as its [hardpoint says](#shot-at-by-itself).
- **It dies with its host.** The host's `Killed` runs first, and still finds its extensions with `self:UnitOn`; then each extension's own `Killed` runs. The engine kills what a dying unit carries with 30,000 damage: an extension with more health than that comes down alive.
- **It knows where it is.** In the extension's own script `self.host` and `self.hardpoint` tell, `script:Mounted(host, hardpoint)` comes when it is finished there, and the two talk through [messages](#sending): `self:Send(self.host, "ready")`. Built by a plant instead, the same unit is an ordinary one, with no `host`.
- An extension builds nothing on itself, and no building is an extension.

### Shot at by itself

| Setting | `true` | `false` |
|---|---|---|
| `targetable` | A shot that reaches the unit on the hardpoint hurts that unit, and not its host. A blast hurts both, each by its own distance from it. | It is a part of its host: the host takes the shot, and a blast hurts the host alone. |
| `healthBar` | The game draws its health bar, as it does for any unit of the player's. | No bar. |

`unit:SetTargetable(yes) --> true, or false and why` and `unit:SetHealthBar(yes)` change them for one unit while it lives, such as a turret that folds into its hull. They are the unit's: the next one on that hardpoint starts with the hardpoint's settings again.

- **A targetable extension is one from the moment its frame is begun**, so it can be shot off before it is finished.
- **A shot fired at a targetable unit passes over its host** and is stopped by the unit. One fired at the host can still hit a unit that is in its way.
- **Destroyed by itself**, the extension runs its own `Killed`, the host gets `UnitLost`, and the hardpoint is free. It blows up as its unit file's `ExplodeAs` says, and that blast hurts the host as any other: give a turret a small one, or none.
- **A builder can repair a targetable extension**: with one selected, the pointer finds the hurt extension and not its host. For the enemy the pointer always finds it.
- **Enemies aim at what a unit carries either way.** The game picks its targets among all units it sees, those a unit carries too. What the setting decides is who is hurt.
- **An extension takes no squares of the map**, so what drives by goes under a turret that stands out from its hull.
- `self:SetHealthBar` in the unit's own script changes the same bar. The later of the two calls counts.
- Both are the same on every machine and are kept in a [saved game](#saved-games). A call counts as one of the host's ten [sends](#sending) a second.

## Drones

A unit with a hardpoint that holds `"drone"` is a **mothership**. What she builds there is a **drone** of hers from then on: a whole unit with its own health and weapons, which enemies aim at and destroy like any other, and which only her script gives orders.

```lua
local script = Game.UnitScript{}
script.hardpoints = { deck = { holds = "drone", takes = { "HULLBUG" }, range = 600, repairs = true } }

function script:Create()
	while self.progress < 1 do self:Sleep(0.5) end
	self:Build("HULLBUG", "deck")
end

function script:UnitFinished(drone)                 -- it stays on its dock until it is told something
	drone:Guard(self)
end

function script:UnitIdle(drone)                     -- it has nothing left to do
	if drone.health < drone.maxHealth / 2 then drone:Repair() else drone:Dock("deck") end
end

function script:UnitLost(drone)
	self:Build(drone.name, "deck")
end

return script
```

**The unit file** makes her a builder, as for [building on pieces](#building-on-the-units-pieces). A drone costs what its unit file says, and it counts toward the player's unit limit.

### Orders for a drone

Each gives `true`, or `false` and why. A new order takes the place of the last one, and a docked drone leaves its dock for it.

| Order | What the drone does |
|---|---|
| `drone:GoTo(x, z)` | Goes there. |
| `drone:Attack(unit)`, `drone:Attack(x, z)` | Attacks a unit it can see, or the ground at a point. |
| `drone:Guard(unit)` | Stays with a unit that is no enemy, its mothership too, and defends it. |
| `drone:Patrol({ {x, z}, ... })` | Goes round 1 to 16 points without end. With one point: between it and where the drone is. |
| `drone:Halt()` | Stops, and has nothing to do. |
| `drone:Dock(hardpoint)` | Comes back onto a free piece, also while she moves. The piece is kept for it meanwhile. From one dock to another it goes at once, with no `UnitArrived`. |
| `drone:Repair()` | Goes to a hardpoint that repairs; while none is free it waits in line, near her. |
| `drone:Reclaim()`, `drone:Reclaim(false)` | Takes a docked drone apart, in the time an engine's builder with her `WorkerTime` takes, and gives its metal back. `false` stops that; the drone lives on with the health it has left. |

Her drones are `Game.Units{ host = self, role = "drone" }`, wherever they are, also under construction. `drone.layer` and `drone.order` tell what one is doing, and in a drone's own script `self.host` is its mothership. `Game.Units{ role = "drone" }` without `host` gives the drones of all the player's motherships.

`UnitIdle` comes when a drone has done what it was told, or can no longer: its target is gone or out of reach. A patrol and a guard have no end. A drone she reclaimed was not lost, and gets no `UnitLost`.

- **The player cannot reach a drone.** The pointer passes through it to what is under it, and no click, box, group or select-all takes it. The enemy's pointer finds it.
- **Her fire state and move state are her drones' too.** Told to hold her fire, she has drones that hold theirs.
- **A docked drone shoots** only when its dock says `fights = true`. A drone whose guns point ahead then needs its dock to face the target: `self:Turn` of the dock's piece turns the drone.
- **No drone goes to an air base by itself.** The game sends a damaged aircraft on a patrol or an attack to any pad of its player's; a drone is mended where its mothership says.
- **She may be an aircraft, and her drones may be ground units.** Those are set down beside her, where they can stand.

### The area

A drone stays within its dock's `range` of its mothership. At the edge it turns back.

- **It may pass the edge a little**: by the way it needs to turn, or when she moves off. Then it comes back inside before it does anything else, and goes on with its order.
- **An order to a place outside is refused**: `out of the drones' range`. Attack takes a target as far outside as the drone's weapon reaches, because the drone need not go there.
- **When she moves**, an order whose place is no longer inside is over, and `UnitIdle` comes. A patrol goes on between the points that are still inside. A guard waits at the edge until what it guards is back.
- **With `+showranges` on and Shift held**, a selected mothership shows her area, and the weapon ranges of her drones that are out.

### Repairing drones

- **A drone on a hardpoint with `repairs = true` is repaired at once**, with no order, at the speed of her `WorkerTime` and for the energy the game takes for a repair. A hardpoint without it repairs no drone, also on a unit with `IsAirBase=1`.
- **`drone:Repair()` waits its turn**: the first in line gets the first such hardpoint that is free. A drone that sits on one, whole and with nothing to do, makes room.

### When she is gone

| What happens to her | Drones on board | Drones that are out |
|---|---|---|
| She is destroyed, captured or given away | They die with her. | `"die"`: they are destroyed. `"stay"`: they live on with the player they have, who can select them. |
| Another unit [takes her place](#one-unit-in-anothers-place) | They are the new unit's drones when its script has a dock for them. | The same. |

A unit that changes hands is a new unit to the game, and the old one is removed as if destroyed. The new one starts with no drones and builds its own.

A [saved game](#saved-games) keeps every drone, its mothership and its order.

| An order is refused with | When |
|---|---|
| `the unit is not a drone of this unit` | |
| `the drone is not finished` | It is under construction. |
| `out of the drones' range` | The place, or the unit, lies outside the area. |
| `the unit is gone, or out of sight` | `Attack`, `Guard` |
| `it is no enemy`, `it is an enemy` | `Attack`, `Guard` |
| `the drone has no weapon for it` | `Attack`: for example, a gun against aircraft and a tank. |
| `the piece is taken` | `Dock`: also when another drone is on its way to it. |
| `the unit has no repair pad for drones`, `the drone is not damaged` | `Repair` |
| `the drone is not docked` | `Reclaim` |

A point off the map, a patrol of no points or of more than 16, and a name that is no piece are errors.

## A menu for the unit

A script gives values to a menu that a mod's widget draws for the unit while it is selected, and is told what the player did there.

`self:SetMenu(name, value) --> true`, or `false` and why

Sets one: `value` is `true`, `false`, a number or a text of up to 32 bytes; nothing takes the value away. A name has 1 to 31 bytes, and a unit has 64 values: `a unit's menu has 64 values`. `self.menu.NAME` reads one.

What the player did comes as a [message](#sending) whose `from` is the player. The script decides what it means, and sets the value the menu is to show.

```lua
function script:Create()
	self:SetMenu("rebuild", true)
end

function script:Message(from, name, value)
	if from == self.owner and name == "rebuild" then
		self:SetMenu("rebuild", value == true)
	end
end
```

- The values are for the machine that owns the unit: a menu shows for no other player.
- **Check what comes.** The widget is another file, and it can send any name and value.

## Movement

The game moves a unit: it finds the way, turns the unit, and stops it at what is in the way. A script takes part in three ways. It limits the unit, it steers it along the game's path, and it sends it somewhere. The functions are for the owner's machine: on another machine each gives `false, "another machine decides for this unit"`. The engine moves a unit's copies on the other machines too, toward what the owner's sends, so the owner's limits go to them ([Limits](#limits)); `Steer` is asked there as well ([Steering](#steering)).

### Limits

| Function | Does |
|---|---|
| `self:SetSpeedLimit(part)` | Holds the unit's speed to a part of the unit file's `MaxVelocity`: 0 to 1, and anything else is an error. With 0 the unit stays where it is and its order waits. |
| `self:SetTurnLimit(part)` | The same for its `TurnRate`. |
| `self:SetAltitude(height)` | An aircraft flies at this height, in map pixels, in place of the unit file's `cruisealt`. A height over `cruisealt` is `cruisealt`. Below 0 or over 10,000 is an error. |

- Each gives `true`, or `false` and why. Called with nothing it lifts the limit: `self:SetSpeedLimit()`. A limit is lifted in any [form](#changing-form), also in one that does not move or fly, and one on its height holds in the next form as it was given.
- A limit holds until the script changes it, and a [saved game](#saved-games) keeps it.
- In a network game the owner's limits go to the copies on the other machines, whose engine moves them too between what the owner's machine sends: within a tenth of a second of a change, and again each second while a limit holds the unit, and they arrive as the owner's other messages do. They do not count in the unit's ten sends a second.
- **A limit of 1 is no limit**: the unit moves as its unit file says, to the last digit.
- An aircraft's speed limit holds its acceleration by the same part, so that it comes to the lower speed within a second.
- An aircraft's height counts from the highest ground around it, as `cruisealt` does. It changes height at 30 map pixels a second.
- A unit whose unit file has no `canmove` is refused: `ARMRAD does not move`. `SetAltitude` on a unit that does not fly: `ARMFAV is no aircraft`.

```lua
function script:Deploy()
	self:SetSpeedLimit(0.3)         -- a walker that slows while its guns are out
	self:Turn(guns, "x", -40, 60)
end
```

### Steering

`script:Steer(goal) --> heading, speed`

The game asks at every tick a unit of the ground or the water moves along its path, about 30 times a second, and the script answers at once: it cannot sleep or wait here. An aircraft is not asked. In a network game it is asked on every machine, for the copies too, since each engine moves them between what the owner's sends: answer from what every machine knows alike (`goal`, `self`, the unit's own values), not from `Game.Random` or from what only the owner's machine keeps, or the copies steer elsewhere until the owner's next correction.

| `goal` | |
|---|---|
| `goal.x`, `goal.z` | The next point of the game's path, in map pixels. |
| `goal.last` | `true` when that point is the end of the path. |
| `goal.heading` | The heading the game would take, in degrees, as `self.heading` counts. |
| `goal.speed` | The unit's speed now, in map pixels a second. |

The script returns the heading it wants, in degrees, and the speed, in map pixels a second. `nil` for either leaves the game's own. The game still turns the unit by its turn rate at most, changes its speed within the unit file's `Acceleration` and `BrakeRate`, and stops it at what blocks the way. An answer that is no number, or a speed below 0, is reported once and the game's own is used.

```lua
function script:Steer(goal)
	if goal.last then return nil, 15 end        -- comes in slowly at the end of its way
end
```

### Sending the unit

| Function | Does |
|---|---|
| `self:GoTo(x, z)` | The unit goes to that point of the map. It is a move order of the script's own, put in front of the unit's orders: the player's orders wait behind it and go on when the unit has arrived. A second `GoTo` takes the place of the first. |
| `self:Halt()` | Ends what the script itself told the unit: a `GoTo`, a `TakeOff`, an `Attack`, a `Guard` or a `Patrol`. The player's orders are not touched. |
| `self:Land()` | An aircraft sets down where it is, or as near as it finds room. It takes the place of the unit's orders, as the player's stop does. Where the mod has TADR's fix for a loaded transport's stop (ProTA, TA Zero, Total Mayhem), the player's stop does not land an aircraft that carries any unit, and one with an extension or a docked drone always carries one: `Land` still lands it. |
| `self:TakeOff()` | A landed aircraft lifts off and stays over its place. |
| `self:Attack(unit)`, `self:Attack(x, z)`, `self:Guard(unit)`, `self:Patrol({ {x, z}, ... })` | What the same [orders for a drone](#orders-for-a-drone) do. The player's orders wait behind an attack and a guard, as behind a `GoTo`. A patrol takes their place, and the next thing the script tells the unit ends it. |

To land at a point, go there first. Each gives `true` when the game took it, or `false` and why: `the unit is not finished itself`, `a unit that is carried goes nowhere by itself`, `ARMRAD does not move`, `the point is not on the map`, `ARMFAV is no aircraft`, `the unit has landed`, `the unit is in the air`.

- The game carries it out at the end of the unit's tick. Of several asked for in one tick, the last one counts.
- `true` says the order is given, not that the unit has arrived. Watch `self.x` and `self.z`, `self.layer`, or [`script:OrderChanged`](#news).
- The game starts `Deactivate` when an aircraft begins to land and `Activate` when it lifts off, as for every aircraft.
- **An aircraft with nothing to do lands by itself**, and one that carries units stays in the air: that is the engine's own rule. A carrier that is to stay down calls `self:Land()`.
- **A Lua aircraft lands with units aboard.** The engine lets no aircraft land on a place where a unit is, and counts the units the aircraft itself carries: a stock transport with a unit aboard never sets down. A Lua unit's own passengers, builds and extensions are left out of that test.

### Landing on water

An aircraft sets down on water when its unit file lets it:

| Unit file | Why |
|---|---|
| `Amphibious=1` | Without it the engine finds no place to land on water. |
| `MaxWaterDepth=255` | The deepest water it lands on. |
| `MaxSlope` as wide as the sea bed is steep | The landing test measures the ground under the water. |
| `Floater=1` and `WaterLine=` | It sits at the water's level, less its waterline. Without `Floater` it sinks to the sea bed. |

A Lua unit that floats comes down to its waterline. Under a COB script the same unit dives to the sea bed first and is put on the surface once it has landed.

A landed aircraft does not move, on land or on water. To sail, it changes to a [form](#forms) that is a ship.

### Forms

`self:Become(form) --> self`, or `false` and why

One unit can go through several unit files while it plays: a hull that sails, dives and walks, an aircraft that comes down and sails on. Each way of moving is a **form**, with a name of the script's own:

```lua
script.forms = {
	air  = { unit = "CARRIER",  seconds = 2 },
	sea  = { unit = "CARRIERS", seconds = 1.5 },
	deep = { unit = "CARRIERU", seconds = 3 },
}

self:Become("sea")         -- the same unit, now sailing; the script goes on at the next line
```

| Setting | |
|---|---|
| `unit` | The unit file of the form, by its unit name. |
| `seconds` | How long the unit takes to come to its new height, tilt and speed, 0 to 60. 1 when it is left out. |

**It stays the same unit.** It keeps its number, its script and `self`, what it carries, its extensions, drones and builds, its kills and the player's selection. Its threads run on: nothing is called, neither `Create` nor `Became`. What it takes from the new unit file is everything that file says: how it moves, how fast, where it may go, its footprint, its sight, its cost and weapons. Its health stays in proportion. A weapon that both files have in the same place keeps its reload, its stockpile and its target.

**Its orders go on** in the new form: a patrol by sea is a patrol by air, an attack stays on its target. An order the new form has no way to carry out is dropped, such as a capture in the air.

**The script says when.** The game changes nothing by itself, not at a shore and not for an order. The change is made at the end of the unit's tick: `self.name`, the name of the unit file it is on, tells the new one from the next tick on. Of several asked for in one tick the last counts.

What the files need:

- **One script.** The main unit has the Lua file, `scripts/CARRIER.lua` here, and names the others. They have none of their own.
- **One model.** Every form's file has the same `Objectname`.
- **A `.cob` for the main unit alone**, if any. A form without one gets a copy of it. One that has its own must list the same pieces in the same order.
- **Only units that move.** A building has no forms.
- **No commander.** The game knows a commander by its type, and ends the game of a player who has none left. So a commander has no forms and is none.
- **Only one in a build menu.** The others are never built. A unit that is made as one of them all the same, or loaded as it from a saved game, runs the same script.

Name the main unit in the table too, or there is no way back to it. A form the game cannot use is told in the [errors](#errors-limits-and-reloading) when the file loads, with the reason, and the script runs without it.

| `Become` refuses a form with | When |
|---|---|
| `CARRIERS cannot stand here` | The unit file's own limits: the water is too shallow or too deep, the ground too steep, something is in the way. A form that flies can be taken anywhere. Try again further on. |
| `the unit is not finished itself`, `a unit that is carried stays what it is`, `the unit is paralysed` | |
| `CARRIERS cannot be a form of this unit: the errors say why` | |
| `the player can have 2 of CARRIERS` | The game limits that unit, and the player has as many. |
| `another machine decides for this unit` | On another player's machine, where the unit changes by itself with its owner's. |

A form it already has gives `self`, and nothing changes. **The animation is the script's**: fold the legs, then call `Become`, or the other way round. Stop the unit first with `self:SetSpeedLimit(0)` if it is to stand meanwhile.

**A shore** is where the script has the most to do, because the game ends an order that the form it has cannot carry out: a ship told to go inland stops at the edge of its depth and stands by. So remember where the unit was to go. This boat stops in the shallows, puts its legs out, walks to where it was sent, and floats again on its way back:

```lua
script.forms = {
	sea  = { unit = "CRAFT",  seconds = 1.5 },
	land = { unit = "CRAFTL", seconds = 2 },
}

local function depth(x, z) return Game.waterLevel - Game.GroundHeight(x, z) end

function script:OrderChanged(order)
	if order and order.x then self.goal = { x = order.x, z = order.z } end
end

function script:Change(form)
	self:SetSpeedLimit(0)
	self:Sleep(1)
	self:Call(form == "land" and self.LegsOut or self.LegsIn)
	if self:Become(form) then self.form = form end
	self:SetSpeedLimit()
	if not (self.order and self.order.x) then self:GoTo(self.goal.x, self.goal.z) end
end

function script:Create()
	self.form = "sea"
	while true do
		self:Sleep(0.2)
		local goal, here = self.goal, depth(self.x, self.z)
		local idle = not (self.order and self.order.x)
		if goal and self.form == "sea" and depth(goal.x, goal.z) < 0 and (here < 16 or idle) then
			self:Change("land")
		elseif goal and self.form == "land" and depth(goal.x, goal.z) > 12 and here > 12 then
			self:Change("sea")
		end
	end
end
```

The two files need depths in common, here 12 to 16: where the ship may still be and the walker may already stand (`MinWaterDepth`, `MaxWaterDepth` and the movement class). A walker with a class for deep water, such as `TANKDH3`, also takes an order across the water.

### One unit in another's place

`self:Become(name, ...) --> unit`, or `false` and why

With the name of a unit, and not of one of the script's forms, another unit takes this one's place. Use it for a change of model or of script: what it hands on is less.

A finished unit of the name `name` is made where the unit stands and takes over from it; the old unit leaves the game without a wreck. The values after the name go to the new unit's `script:Became(old, ...)`, as a [message's](#sending) do: up to 8, of the kinds a message carries.

The new unit has the old one's place and heading, its health in proportion, its kills, its standing orders, and the player's selection. It takes over:

- **what the old unit carried**, each on the piece of the same name in the new model, hidden or shown as it was. The new script gets `UnitArrived` for each;
- **its builds**, which go on, and the player's queue, as far as the new script has a [hardpoint](#hardpoints) for it: what it has none for leaves the queue. The `UnitFinished` of a build under way comes to the new script;
- **its extensions**, where the new script holds extensions on the piece of the same name. The new script gets `UnitFinished` for each and the extension's own script `Mounted` again, with its new host; the old script gets no `UnitLost`. On a piece that is no such hardpoint, an extension is carried as a passenger is;
- **its drones**, where the new script has a [dock](#drones) for them. One it has no dock for is no drone any more: aboard it is carried on, as a passenger is;
- the list of what it has built.

It does not take over the old unit's orders, its limits or its script's `self`: hand on what matters as values.

| `Become` refuses with | When |
|---|---|
| `there is no such unit` | |
| `the unit is not finished itself`, `a unit that is carried stays what it is` | |
| `the unit is paralysed` | Try again when it is not. |
| `the unit is in the air: it becomes another on the ground or the water` | Land first. |
| `ARMTSHIP has no piece arm3 among its first 127, for what the unit carries there` | The new model needs a piece of that name. |
| `ARMTSHIP runs no Lua script: it cannot take what the unit carries` | Or `what the unit builds`. A unit with a COB script takes over one that carries and builds nothing. |
| `the game made no ARMTSHIP: the player has no room for another unit` | For a moment both units are in the game. |
| `another unit has taken its place already` | |
| `the unit is its player's commander: the game would take it for dead` | The game ends for a player whose commander leaves it, whatever took its place. |
| `a unit is being made in another's place just now` | In the `Create` of a unit that `Become` is making. Do it in `Became`, and begin builds there too: `self:Build` is refused as well. |
| `a unit that carries more than 64 units stays what it is` | |
| `the values are too long to send: 200 bytes in all` | |
| `another machine decides for this unit` | On another player's machine. See [Network games](#network-games). |

In a [saved game](#saved-games) the new unit is a unit like any other. In a network game the other machines put their copy of it in the old one's place too.

## Messages and shared values

A unit can tell other units something, and a player's units share a set of named values. A message reaches the units alive now. A shared value is also there for the units built later, which is what an upgrade for all of a player's units needs.

### Sending

`self:Send(to, name, ...) --> true, or false and why`

| `to` | Reaches |
|---|---|
| a unit, `self` too | That unit, if it is the same player's. |
| a list of units, such as [`Game.Units`](#finding-units) gives | Each unit in it that is the same player's. An empty list reaches no one, and one of more than 32 units is an error: a filter reaches more. |
| a filter | Every unit that passes it, where the message arrives: each machine works the filter out itself. `{}` is every unit of the player. |

A message's filter has `name`, `category`, `owner`, `near = self` with `within`, and `builder = self`, and no other field. **With `owner` it reaches other players' units**: `"ally"`, `"enemy"`, or a list. A message to enemies reaches everyone in range, seen or not, and tells the sender nothing.

`script:Message(from, name, ...)`

What a unit that was sent to is called with: the sender as a unit, the name, and the values. It runs as a thread of the receiver, at the receiver's next tick, on every machine, so it can wait. When the player used the unit's [menu](#a-menu-for-the-unit), `from` is the player.

```lua
function script:Activate()
	if self.mine then self:Send({ name = "ARMFIG", near = self, within = 600 }, "scramble") end
end

function script:Message(from, name)
	if name == "scramble" then self:Start(self.TakeOffFrom, from) end
end
```

- **A name** of 1 to 31 bytes, and **up to 8 values**: `nil`, `true`, `false`, numbers, texts of up to 32 bytes, units and pieces. A whole number arrives as it was; any other as Lua's own number. A piece arrives as the receiver's piece of the same number, so it is meant for units of one model. A table is an error.
- **200 bytes a message**, with its name, its values and whom it is for. A longer one is refused: `false` and why.
- **10 a second** for each unit, `Send`, `SetShared`, `SetTargetable` and `SetHealthBar` of a unit on it together. The eleventh is refused: `a unit sends ten times a second`.
- **Only from the owner's machine.** On another machine's copy of a unit, `Send` sends nothing and gives `false, "another machine decides for this unit"`: so nothing arrives twice. Test `self.mine` where a script sends from a callback that runs everywhere.
- **`self:Send(self, ...)`** goes from the copy on the owner's machine to every machine's copy of the unit.
- **No answer comes back.** The receiver has `from` and can send its own message.
- A unit that is gone is skipped. A receiver with 64 threads loses the message, and the log says so.
- A send to a list or a filter is one message between machines, however many units hear it.

### Units with a COB script

A message named `shield` starts the COB function `Msg_shield` in each finished unit it reaches that has one. The function gets up to four of the values, as whole numbers: a fraction is cut off, `true` and `false` are 1 and 0, a unit is its number, and anything else is 0. It is not told who sent it.

```c
Msg_shield()
{
	signal 64;
	set-signal-mask 64;
	set ARMORED to 1;
	sleep 5000;
	set ARMORED to 0;
}
```

This armour lasts five seconds from the last message, so it ends by itself when the shield generator is lost.

### Shared values

| | |
|---|---|
| `self.owner.shared.NAME` | A value of the unit's player, as this machine has it now, or nothing. |
| `self:SetShared(name, value) --> true, or false and why` | Sets it for every unit of the player, on every machine. `nil`, or no value, takes the name away. |
| `script:SharedChanged(name, value)` | Called for every unit of the player with a script, on every machine, as a thread at the unit's next tick. Not called when the value set is the one it had. |

- A value is `true`, `false`, a number or a text of up to 32 bytes. A name has 1 to 31 bytes, and a player has up to 256 names. One more is refused: `a player has 256 shared values`.
- `SetShared` works on the machine of the unit's owner, as `Send` does, and counts in its 10 a second.
- `SharedChanged` is given the value as it was set. `self.owner.shared` reads what the machine has when it is asked: where a value is set and set again within a tick, the handlers on the owner's machine read the last one, and those on another machine may still read the first.
- A unit made later reads the values: it is not called for what was set before it was made.
- A [saved game](#saved-games) keeps them.

## Network games

TA's machines do not compute the same game side by side. Each one decides for the units of its own player and tells the others what happened. A Lua script therefore runs on every machine, for every copy of its unit, and has one rule to keep: **decide on the owner's machine, show on all**.

| | On the owner's machine | On every other machine |
|---|---|---|
| `Create`, the script's threads, the animation, `Fire`, `Rocked`, hits, `Activate`, `StartMoving` | run | run, at the copy's own ticks |
| `Aim`, `StartBuilding`, `StopBuilding`, `StartTransport` | run when the game decides | run when the owner's message arrives |
| Targets, shots, damage, builds, death | decided | applied from what the owner sent |
| Movement | decided: the path, the limits, `Steer` | the engine moves the copy toward the path the owner sends, under the owner's limits, asking `Steer` |
| `Send`, `SetShared`, `SetTargetable`, `Become` | work, and the others follow | do nothing: `false, "another machine decides for this unit"` |
| `Build`, `Attach`, `Detach`, `Remove`, `SetBuildSpeed`, `weapon:SetTarget`, `weapon:ClearTarget` | work | do nothing, with the same reason |
| `GoTo`, `Attack`, `Guard`, `Patrol`, `Halt`, `Land`, `TakeOff`, every order for a drone | work | do nothing, with the same reason |
| `SetSpeedLimit`, `SetTurnLimit`, `SetAltitude` | work, and the others follow | do nothing, with the same reason; the owner's limits arrive and hold the copy |
| `self:SetHealthBar` | works | works: it changes the drawing on that machine only |
| `unit:SetHealthBar` of a unit on this one | works, and tells the others | does nothing, with the same reason |
| `Became`, `Message`, `SharedChanged` | run | run when the owner's message arrives |
| `Steer` | asked | asked, at the copy's steps ([Steering](#steering)) |
| `OrderChanged` | called | never |
| `ChooseTarget`, `CanFire`, `ChooseHardpoint`, `CanCallIn` | asked | never asked |
| `UnitBegun`, `UnitFinished`, `UnitCancelled`, `UnitArrived`, `UnitLeft`, `UnitLost`, `Mounted`, and what `Game.Units{ host = self }`, `UnitOn`, `host`, `role` and `progress` tell | tell what is on the unit | tell the same, from what the owner's machine sent |
| `UnitIdle`, `UnitRepaired` | called | never |
| `self.queue`, `self.menu` | the player's queue, the menu's values | empty: they are not sent. A menu has what the copy's own script set |
| `SetOn`, `SetArmored`, `self:Set` of the same two | work, and the game tells the others, also from `Create` | do nothing, but in `Create`, up to its first wait: for a new unit the owner's word follows; a copy the game makes again later keeps what `Create` set until the unit's next turn to be sent, as a COB unit's does |
| `Pickup`, `Drop`, `StopTransport`, `TargetLost` | called | never: the engine runs them on the owner's machine alone, a COB script's too |
| `SetBuildStance`, `SetBusy`, `SetYardOpen`, `SetBuggerOff` | work on this machine alone | work on this machine alone |

- `self.mine` tells a script which side it is on.
- The last row is the engine's: no message of the game carries those four, so every copy's script sets them for itself, as every copy's COB script does.
- **A copy does not know everything.** On another player's machine `self.order` and `weapon.target` are nothing, `weapon.reloadLeft`, `metalMake`, `metalUse`, `energyMake` and `energyUse` are 0, and an enemy's `health` may be nothing.
- **A docked drone can be a carried aircraft on another machine.** Now and then the game destroys its copy of a unit and makes it again. When it does that to a mothership with a finished drone in its dock, or to that drone, that machine no longer knows the drone as hers: its `role` is `aircraft` there, and a shot at it is taken as one at any unit carried. On the owner's machine nothing changes.
- **`health` and `progress` lag on a copy.** The owner's machine sends them with each of its units in turn, one unit a tick, over as many ticks as a player may have units: at a limit of 1,500 a unit's turn comes every 50 seconds. Hits in between arrive at once. So a unit that has just been built reads a `health` of 0 on a copy until its first turn. COB scripts read the same.
- **A copy finds no enemies.** What a player sees is known on that player's machine alone: `Game.Units{ owner = "enemy" }` gives an empty list on a copy, and the rest of a filter finds the same units on both.
- **A player's `id` is this machine's own number for it**: each machine counts its own player first. Send a unit, whose `owner` each machine finds for itself, and never a player's number.
- A copy's clock is its own. The two machines' copies of a unit do the same things in the same order, a few ticks apart, as long as the script does not take its order from `pairs` ([What Lua has](#what-lua-has)), and `Game.Random` draws other numbers on each. What must be the same everywhere goes through `self:Send(self, ...)`.
- A unit with no `.cob` works as any other: the copy on another machine is started by the name the owner's machine sends.

**Archives only.** In a network game a unit's Lua file, and every file it includes, is read from the mod's archives and never from a loose file. A loose `scripts\NAME.lua` beside an archived one is not read; one with no archived twin leaves the unit on its COB script.

**The Lua files are part of the game's unit check.** When players meet in the battle room, the game compares every unit's files between them and leaves out of the game, for everyone, a unit that differs. With Lua unit scripts on:

- a unit's own `scripts\NAME.lua` counts for that unit: where it differs on one machine, that unit is left out for all;
- every other `.lua` file the archives hold under `scripts\`, in any folder down to four deep, counts for every unit that has a Lua script: where one of them differs, all those units are left out, and the units with a `.cob` alone stay.

A unit file that is only a [form](#forms) of another and has no `.lua` of its own is not left out with that one. No player can build it, if it is in no build menu.

The game says nothing when it leaves a unit out. So do the players' builds: a player whose TADR has the switch off, or an older one, counts no Lua file, and every unit with a Lua script is left out of a game with that player.

**`+units reload` is for single-player games.** A network game refuses it: one machine alone would start its units' scripts again. Script errors go to the log there, not to the chat.

**Recordings.** A recording is played as a network game in which no unit is this machine's, with the messages and shared values that were sent in the game. The viewer needs the script files and the build the game had. This has not been tested yet: see [What this version does not do](#what-this-version-does-not-do).

## Units of measure

| What | Unit |
|---|---|
| Angles | degrees |
| Turn speeds | degrees a second |
| Times | seconds of game time |
| `health` | the game's points |
| `progress`, `buildProgress`, and every part of something | 0 to 1 |
| `Move`'s distances, `PieceOffset`, and `StartTransport`'s height | a script's unit of length: what a `.bos` writes as `[1]`, which is 2.5 map pixels |
| `Move`'s speeds | script units a second |
| `PiecePosition`, a unit's `x`, `y` and `z`, an order's point, `Drop`'s place, `Game.GroundHeight`, `Game.waterLevel` | map pixels, as unit positions and weapon ranges are |
| `vx`, `vy` and `vz`, an info's `speed`, and `Steer`'s speeds | map pixels a second |
| `SetAltitude`'s height | map pixels over the ground |
| `self:Get` and `self:Set` | COB's own numbers, as a `.cob` reads and writes them |

A game tick is 1/30 second. Nothing a script does shows between two ticks.

## Coming from COB

| COB | Lua |
|---|---|
| `turn turret to y-axis <90> speed <45>;` | `self:Turn(turret, "y", 90, 45)` |
| `turn turret to y-axis <90> now;` | `self:Turn(turret, "y", 90)` |
| `move gun to z-axis [-2.4] speed [500];` | `self:Move(gun, "z", -2.4, 500)` |
| `spin dish around y-axis speed <60> accelerate <5>;` | `self:Spin(dish, "y", 60, 5)` |
| `wait-for-turn turret around y-axis;` | `self:WaitTurn(turret, "y")` |
| `sleep 250;` | `self:Sleep(0.25)` |
| `start-script Smoke();` | `self:Start(self.Smoke)` |
| `call-script Recoil();` | `self:Call(self.Recoil)`, or `self:Recoil()` where the tick does not matter |
| `signal SIG_AIM; set-signal-mask SIG_AIM;` | `self:Restart("aim")` |
| `set-signal-mask 0;` | `self:Unlisten()` |
| `set-signal-mask SIG_MOVE;` where the script already has a mask | `self:Unlisten()` then `self:Listen("move")` |
| `emit-sfx 257 from flare;` | `self:Emit(flare, "smoke")` |
| `get HEALTH` (0 to 100) | `self.health` (points, of `self.maxHealth`) |
| `get BUILD_PERCENT_LEFT` (100 to 0) | `self.progress` (0 to 1: the other way round) |
| `get ACTIVATION`, `set ACTIVATION to 1;` | `self.on`, `self:SetOn(true)` |
| `set INBUILDSTANCE to 1;` | `self:SetBuildStance(true)` |
| `set BUSY to 1;`, `set ARMORED to 1;` | `self:SetBusy(true)`, `self:SetArmored(true)` |
| `set YARD_OPEN to 1;`, `set BUGGER_OFF to 1;` | `self:SetYardOpen(true)`, `self:SetBuggerOff(true)` |
| `get STANDINGFIREORDERS` (0, 1, 2) | `self.fireState` (`"hold"`, `"return"`, `"atwill"`) |
| `get PIECE_XZ(piece)`, `get PIECE_Y(piece)` | `self:PiecePosition(piece)` |
| `get UNIT_XZ(unitid)`, `get UNIT_Y(unitid)` | `unit.x`, `unit.z`, `unit.y` |
| `get GROUND_HEIGHT(xz)` | `Game.GroundHeight(x, z)` |
| `get ATAN(dx, dz)`, `get HYPOT(dx, dz)` | `self:AngleTo(x, z)`, `self:DistanceTo(x, z)`: to a place, not of a step |
| any other `get` or `set` | `self:Get(id, ...)`, `self:Set(id, value)` |
| `attach-unit unitid to link;` | `self:Attach(unit, link)` |
| `attach-unit unitid to 0 - 1;` | `self:Attach(unit, "hidden")` |
| `drop-unit unitid;` | `self:Detach(unit)` |
| `TransportDrop(unitid, position)` | `script:Drop(unit, x, z)` |
| `rand(1, 6)` | `Game.Random(1, 6)` |
| `a XOR b` | `bit.bxor(a, b)`: the engine's `XOR` is bitwise, not logical (`0x4B1875`), so `2 XOR 1` is 3 |
| a static variable | a field of `self` |

A port that uses `self:Call` for each `call-script` and keeps each `sleep` does at every tick what its `.cob` does. Sleeps count the same way: `sleep 30;` and `self:Sleep(0.03)` are both less than one tick, and both wait for the unit's next turn.

Six things behave differently:

- **`self:Signal` never ends its caller.** COB's `signal` also ends the script that sent it when its own mask matches. Write `return` after the `Signal` where a script relies on that.
- **An explosion at a piece the model lacks is not made.** COB still makes one that has `BITMAPONLY`, at the unit's own place. It matters only for a `.cob` that names more pieces than its model has.
- **`self:Attach` takes only a unit the game gave this one to carry, or a finished one of the same player nearby.** COB's `attach-unit` takes any unit of the map by its number.
- **`unit.x` is `nil` for a unit the owner does not see.** COB's `UNIT_XZ` tells where any unit is. `self:Get(9, unit)` is COB's, for a port.
- **`self:SetYardOpen` does nothing on a unit with no yard map.** COB's `set YARD_OPEN` crashes the game there.
- **A script without `Killed` leaves the first wreck.**

### COB's own names

A script may also define a callback under COB's own name. It is used when the Lua name is missing, and gets what COB's script gets. So a `.bos` can be ported function by function.

| COB's name | What it gets | The Lua name |
|---|---|---|
| `AimPrimary(heading, pitch)`, `AimSecondary`, `AimTertiary`, `AimWeapon4` to `AimWeapon16` | Degrees, and no `weapon`. | `Aim` |
| `FirePrimary()`, `FireSecondary`, `FireTertiary`, `FireWeapon4` to `FireWeapon16` | Nothing. | `Fire` |
| `QueryPrimary()`, `QuerySecondary`, `QueryTertiary`, `QueryWeapon4` to `QueryWeapon16` | Nothing. They give the piece. | `FireFrom` |
| `AimFromPrimary()`, `AimFromSecondary`, `AimFromTertiary`, `AimFromWeapon4` to `AimFromWeapon16` | Nothing. They give the piece. | `AimFrom` |
| `QueryNanoPiece()` | Nothing. It gives the piece. | `NanoFrom` |
| `QueryBuildInfo()` | Nothing. It gives the piece a plant builds on, one unit at a time from the game's own queue. | a hardpoint that holds `"build"` |
| `QueryTransport(unit)` | The unit. It gives the piece the passenger hangs from. | a hardpoint that holds `"passenger"` |
| `QueryLandingPad()` | Nothing. It gives up to four pieces, or a list of them. What is no piece is no pad. | hardpoints that hold `"aircraft"` |
| `TransportPickup(unit)`, `TransportDrop(unit, x, z)` | The unit, and the point. | `Pickup`, `Drop` |
| `BeginTransport(height)`, `EndTransport()` | The unit's height; nothing. | `StartTransport`, `StopTransport` |
| `TargetCleared(n)` | The weapon's number, from 0. | `TargetLost` |
| `RockUnit(x, z)` | The two tilts, in degrees. | `Rocked` |
| `HitByWeapon(x, z)` | The two tilts, in degrees. | `Hit` |
| `TakeDamage(percent)` | The health left, 0 to 100. | `Damaged` |
| `MoveRate1()`, `MoveRate2`, `MoveRate3` | Nothing. | `PaceChanged` |
| `setSFXoccupy(n)` | What `SurfaceChanged` gets. | `SurfaceChanged` |
| `SetDirection(heading)`, `SetSpeed(speed)` | COB's own whole numbers, as a `.cob` gets them. | `WindChanged`; `MetalChanged` for an extractor's `SetSpeed` |
| `SetMaxReloadTime(milliseconds)` | Once, the longest reload of the unit's weapons. | the field `self.longestReload` |

`Create`, `Activate`, `Deactivate`, `StartMoving`, `StopMoving`, `StartBuilding`, `StopBuilding`, `SweetSpot` and `Killed` have one name in both.

## Saved games

A saved game keeps each unit's `self`. When the game is loaded:

1. Each unit's script starts again at `Create`, on a new `self`. Threads are not kept: whatever ran when the game was saved is gone.
2. What the save kept is put back into `self`, over what `Create` has set by its first wait. A field only the new `Create` set stays.
3. `script:Loaded()` runs at the unit's next tick, before the threads `Create` left go on.

So `Create` sets the unit up as for a new unit, and `Loaded` takes up what `self` remembers:

```lua
function script:Create()
	self.open = false
	self:Start(self.Idle)
end

function script:Loaded()
	if self.open then self:Turn(door, "x", 90) end      -- self.open is the saved one here
end
```

| | |
|---|---|
| **Kept** | `true` and `false`, numbers, texts, tables, pieces and unit values |
| **As a table's key** | `true`, `false`, a number, a text or a piece |
| **Left out, with its key** | functions, threads, and anything else |
| **Not in it** | [the unit's fields](#a-units-fields), such as `self.health`: the game tells them anew |

- **A save needs the build and the scripts it was made with.** With the switch off, or where a `.lua` file is gone, what the scripts kept is lost and a unit runs its `.cob`, if it has one. Loading one so has not been tried.
- `self.weapons` is kept, with what the script put in each weapon's table. A target set with `weapon:SetTarget` is not: set it again in `Loaded`.
- A table held in two places is one table after the load, and `self` inside itself is `self`.
- A piece the model no longer has comes back as `nil`.
- A unit value comes back as the unit of the same number. A saved game keeps every unit's number.
- **256 KB a unit.** A table that takes more in the save is not kept at all, and the log says so.
- **Tables 48 deep.** A table further down is left out, and the log says so.
- A unit whose table was not kept still gets `Loaded`, with what `Create` set.
- **Each player's [shared values](#shared-values) are kept**, also while none of the player's units runs a Lua script, and are back before any `Loaded` runs. No `SharedChanged` is called for them.
- **What a unit [builds on its pieces](#building-on-the-units-pieces) is kept**: each build with its speed and whether it is paused, the player's queue, and which units it has built. `UnitBegun` comes again for each build under way.
- **The [limits](#limits) a script set are in force again**: speed, turn and altitude.
- **A unit is in the [form](#forms) it had**, on the same script. A change that was under way is over at once.
- **What `self:GoTo` or `self:TakeOff` began goes on**, and `self:Halt` still ends it.
- **Units on board** are not told of again: no `UnitArrived` comes for one that was there.
- **Extensions are on their [hardpoints](#hardpoints) again**, and no `UnitFinished` or `Mounted` comes for them a second time. A script reads them in `Loaded`, with `Game.Units{ host = self }` or `self.host`. What `SetTargetable` and `SetHealthBar` changed is in force.

The engine puts a loaded unit's pieces back as the save had them, after `Create` has started. So what `Create` does to a piece before its first wait is replaced, and what it does after one stays. A timed move that was under way does not go on: its piece stays where the save had it.

## Errors, limits and reloading

A script's mistake does not stop the game, and a script cannot hold it for long.

| What goes wrong | What happens |
|---|---|
| The file does not compile, or fails while loading | Logged. The units run their COB script, or stand still when there is no `.cob`. |
| An error in a callback or a thread | Logged with its line. That thread ends; the unit's other threads go on. |
| A call that runs 1,000,000 Lua instructions without waiting | Ended as an error: "ran too long without waiting and was stopped". A callback the game runs from inside it, such as the new unit's `Create` inside `self:Build` or `self:Become`, runs on the owner's machine only, so it does not change that count, nor the 200 lines of `print`; the callbacks run inside one call have 1,000,000 instructions and 200 lines among them. So on the owner's machine a call that builds many units leaves the later units' `Create` less, or none, while on the other machines each copy's `Create` runs with a whole count of its own: keep `Create` short. |
| A call that takes over a second by the clock | Not ended: the clock is not the same on every machine. The log says so, once for each script. |
| One text or one table over 8 MB (a text of 8 million bytes, a table of 524,288 values in a row or 262,144 keys) | An error: "not enough memory". |
| The same error again | Counted, not logged again. `+units errors` shows each with its count. |
| 100 errors of one script in a game | Logged once more as broken. After that only the errors already seen are counted; new ones are not logged. |
| Functions that call one another without end through `string.gsub`, `table.sort` or coroutines | Ended as an error: "functions call one another too deep". Plain Lua recursion ends as Lua's own "stack overflow". |
| A 65th thread | Logged. `Start` gives nothing, `Call` does not wait, and a callback of the game is not started. |

Every line goes to TADR's log as `[Units] NAME: text`, and the newest are shown in chat in a single-player game. A network game's chat shows none.

| Limit | Value |
|---|---|
| Threads of one unit | 64 |
| Arguments of a thread | 16 |
| Timed moves of one unit at once | 256 |
| The time of a timed move | 3,600 seconds |
| A move's distance, and its speed | 13,000 script units, and as many a second |
| A turn's or a spin's speed | 1,000,000 degrees a second |
| A sleep | 86,400 seconds |
| Lines `print` and `Game.Log` write in one call | 200 |
| Files that include one another | 16 deep |
| Builds of one unit at once, and different units in its queue | 32 each; 9,999 of one |
| The piece a unit is built on | one of the model's first 127 |
| Hardpoints of one unit, and units one hardpoint takes | 32, and 16 |
| Weapons of one unit | 16, with `EXTRA_WEAPONS_ENABLE`; 3 without |
| Targets `ChooseTarget` is given | 64, the nearest |
| Units on one unit that `UnitArrived` and `UnitLeft` tell of | 64 |
| Aircraft `CanCallIn` is asked about in one second | 16, the nearest |
| Lua memory of all unit scripts together | 128 MB. Past it: "not enough memory". The memory counts what Lua has not yet let go, and some calls run on the owner's machine only, so near it one machine can refuse before another. A table's size near 8 MB depends on when Lua last grew it, which differs the same way |
| A unit's table in a saved game | 256 KB, tables 48 deep. One over that is left out |
| A message | a name of 31 bytes, 8 values, texts of 32 bytes, 200 bytes in all |
| Units a list reaches | 32 |
| Sends of one unit | 10 a second |
| Shared names of one player | 256 |

### Reloading

Scripts are read when a game loads. Three chat commands help while writing one, without leaving the game. `reload` works in a skirmish or campaign game only:

| Command | What it does |
|---|---|
| `+units reload` | Reads every unit's Lua file again. `+units reload NAME` reads one. |
| `+units errors` | The six newest errors, each once with its count. |
| `+units time` | How many scripts, units and threads there are, and the time they take a game tick. |

After a reload, each living unit with that script:

- with a `script:Reloaded`: keeps `self` and its pieces as they are. Its threads are ended and `Reloaded` is called.
- without one: has its pieces put back as the model has them, gets a new `self`, and starts at `Create`.

In both cases the [limits](#limits) the script set, a hidden [health bar](#the-health-bar) and the player's [shared values](#shared-values) stay as they were.

A file that does not compile changes nothing: the units go on with what they had. A unit that ran its COB script because the file was broken passes to Lua once the file is corrected and reloaded.

## What Lua has

The standard `string`, `table` and `math` libraries, LuaJIT's `bit`, and the basic functions. `print` writes to the log.

Not there: `io`, `os`, `debug`, `ffi`, `jit`, `package`, `require`, `dofile`, `loadfile`, `load`, `loadstring`, `module`, `collectgarbage`, `string.dump`. A script reads other files only through `Game.Include`, and only under `scripts/`.

Three things differ from plain Lua:

- `self:Sleep`, `self:WaitTurn`, `self:WaitMove` and `self:Call` cannot be called inside a function that `string.gsub`, `table.sort` or the like calls. It is an error there.
- `xpcall` calls its handler after the error is caught, not at the place it was raised. With no `debug` library a script cannot tell the difference.
- `coroutine.resume` refuses a unit's own threads. Coroutines a script makes for itself work as usual, but cannot sleep.

What one instruction does counts too, by its size, so that no call can take long inside its count:

- each step `string.find`, `string.match`, `string.gmatch` or `string.gsub` takes in matching a pattern counts as one instruction, so a pattern that backtracks without end is stopped like a loop that never ends. An ordinary pattern on a short text takes a few dozen steps;
- each comparison `table.sort` makes counts as six instructions, which leaves room for a table of about ten thousand in one call;
- every 256 bytes of a text made, compared or searched count as one: a text of 8 MB made once is about 31,000 instructions, and one made again and again ends the call within about a tenth of a second;
- each value `table.insert` moves to make room counts as one.

The count is the same on every machine, so a call ends at the same instruction on each, and in a recording played back. The clock is not, so it ends nothing.

**`pairs` and `next` go through a table's keys in an order that can differ from one machine to another**: Lua orders a table's keys by a number it works out from each, from a seed this LuaJIT draws anew in each game for a text, and from where it lies in memory for a table or a function. A script whose copies must do the same things in the same order, a network game's copies of a unit, starts threads, turns pieces or sends from an `ipairs` loop, or from a list of the keys it sorts first, and not from `pairs`.

**A table with `__mode` in its metatable, a weak table, loses its entries when Lua lets their values go**, which happens at different times on different machines. Such a table is fine as a cache; a script whose copies must agree does not read from it what to do. The same goes for `#` on a table with holes in it, and so for `table.insert` into one: where `#` finds an end depends on how Lua laid the table out. On a list without holes both are the same everywhere.

All unit scripts share one Lua state, but each file has its own globals: a global set in one file is not seen in another.

## For TADR's developers

- The host is plain C in [`src/units/host.c`](../src/units/host.c), with its interface to the game in `host.h`. `src/DDraw/LuaUnits.cpp` binds it to the engine, and `CobInterpreter.cpp` hands a unit to it when its type has a Lua file. `CobInterpreter.cpp` also makes the script of a type that has no `.cob`, and keeps a unit in a saved game (its table in an item `LuaSelfNNNN`, what it builds, how it moves and its drones in `LuaBaysNNNN`, `LuaMoveNNNN` and `LuaDronNNNN`, and one `LuaSharNNNN` a player with what its units share, beside the player's first unit).
- **A type's file is found where the engine loads the type's script, and run once every type is read** (`0x42D926`): the engine reads the types one after the other by name, so `Game.UnitInfo` would know nothing of the later ones before.
- The guards on what a script may do (memory, the count of instructions, depth, lines written, the libraries it gets) are not the host's own: they are in [`src/lua/core.c`](../src/lua/core.c), written to be shared with whatever runs Lua in the game next, so that a guard added for one is there for the other. It is in the build when `LUA_ENABLE` is 1.
- What a script is told of players, units and unit types is shared the same way: the tables are made in [`src/lua/facts.c`](../src/lua/facts.c) and filled from the game in `src/DDraw/LuaFacts.cpp`, under one set of names and one set of rules about what a player may see.
- The host is tested without the game by `python3 src/units/test/host_test.py`.
- **`src/units/test/ingame/abtest.py` tests it in a running game**: it makes pairs of unit types from stock units, one on a `.cob` and one on the same script in Lua, and compares what the engine saw of each, tick by tick. The scripts are small ones it writes both ways, and the stock units' own, read back from their `.cob` and written in Lua. It also runs Lua check files, the reload steps, a saved game and a network game. Run it after every change to the host. Its [README](../src/units/test/ingame/README.md) says how.
- **In a network game** a message or a shared value goes between machines in the engine's chat message, as TADR's other additions do (`ChatHijackId::LuaUnitMessage`, up to four packets a message), and is taken only from the machine that owns the sending unit. What another machine's engine says of a unit aboard a Lua unit, that it is let go or hit as its carrier died, the owner of both ignores (`LuaUnits::Ignores`, asked by `UnitMessageGuard`): it says so whenever it makes its own copy again. A unit's movement limits go the same way (`M_LIMIT` in `host.c`), since the engine steps every machine's copies of a unit between its owner's `0x2C` messages (`0x48BA46`, beside the owner's own `0x48AFAA`). The Lua files enter the engine's unit check at `0x42A816`, where it stores a type's value. A script the engine starts by its number in the `.cob`, which a type with a Lua script alone has not, gets a number past the `.cob`'s own (`NameToIndex` in `CobInterpreter.cpp`), so the engine's own message starts it on the other machines.
- **A message to units with a COB script** starts their function `Msg_NAME` through the engine's start by name (`0x4B0A70`), once its lookup (`0x4B07C0`) has found one. Every machine works the filter out and starts it for its own copies, as `Message` is.
- **A script's say over its weapons** is two calls out of the engine's aim loop and one at its target setter (`LuaUnits::MayFire`, `LuaUnits::Target`). `CanFire` is asked at `0x49E419`, where a slot has passed every test and is about to be fired, and from `ExtraWeapons.cpp`'s own loop for a unit with more than three weapons. `ChooseTarget` and a target the script set stand at the setter `0x48A060`, which every order and the weapon scan go through: `ExtraWeapons.cpp`'s wrapper asks when that module is installed, and a hook of `LuaUnits.cpp`'s own when it is not. A slot the script leaves empty is given back to the weapon scan, because an order that holds a slot (a tower's standing guard does) waits for its own target and would never fill it again. The engine map has the sites in `weapons.md`.
- **Building on pieces** is TADR's own queue and the engine's own functions: `LuaUnits.cpp` keeps each unit's builds and queue, and every tick, on the owner's machine, does for each build what the factory's order `0x402640` does for its one: makes the unit, puts it on the piece, gives it `GETBUILT`, and calls the build step `0x41BA60`, which charges, raises and finishes it and sends the other machines what they need. Five calls of the engine are pointed at this module, each checked against the stock bytes first: the finish's detach at `0x41B9A1` (a unit stays on its piece), the build menu's click at `0x41AC3C` and its two counts at `0x419A14` and `0x419A39` (the queue), and the pointer's unit at `0x499278` (a click finds the carrier). With one of the first four not stock, nothing is built on pieces and the log says so. The engine map has the order and the step in [orders.md](engine-map/orders.md).
- **A hardpoint** is a build on a piece that is never set down, and two things more. The engine keeps a carried unit from fighting by its BeCarried order alone, whose first step takes the unit's weapon slots off the target scan (`0x4898B0`); its aim function runs for a carried unit like any other (`0x48ADDA`). So `LuaUnits.cpp` gives a finished extension's slots back each tick (`0x489800`) and copies the host's move and fire states to it, on the owner's machine; nothing of TADR's aims or fires. A passenger and a docked drone whose hardpoint says `fights` get theirs the same way. `self:Remove` deals a finished extension the damage a plant deals a cancelled frame (30,000 of kind 9). See `docs/engine-map/cob.md`.
- **What hits an extension** is `src/DDraw/LuaExtensions.cpp`'s. The engine finds what a shot or a blast hits by the map's squares, and a carried unit takes the free ones under it, so by itself it hurts an extension only where that one stands out from its host. An extension therefore takes no squares (the stamp, at `0x47CD31`), and each shot is tried against the extensions' boxes along its last step before the engine's own test (the call at `0x49BD88`, which goes on to where `OffMapAircraft.cpp` sends it). What is not targetable gives the hit to its host. A shot fired at a targetable extension passes the host's squares until it is past the extension. A blast reaches the targetable ones after the engine's walk (`0x49A664`), by the engine's own falloff. All of it runs on the machine of whoever fired, as the engine's does, so `SetTargetable` is sent; and so is the number of each unit begun on a piece, because a quick build is finished before the other machines see its frame.
- **Movement** is the engine's own, with a script's limits put in where the mover reads the unit file: the ground step's top speed (`0x43CCD3`) and turn (`0x43CFCD`, `0x43D014`), the air step's speed and turn (`0x43D2FB`, `0x43D542`), and `Steer`'s heading and speed at `0x43CF12` and `0x43D0BA`. Each hook leaves a unit with no Lua script, and a Lua unit with no limit, what the engine computed: `movecmp` in the test's README compares ten stock units' moves with and without them, tick for tick. `GoTo` and `TakeOff` are a move order put first, `Land` the engine's own landing order. Three more places serve a unit that carries others: the landing test (`0x47E2D0`, at its two calls) and the movement step's test of the square a unit moves to (`0x47DB70` at `0x43D912`) leave out of the map's squares what the unit itself carries, for a Lua unit only, because the engine files a carried unit in the squares under it and both tests then find the place taken; and the landing order's height over water (`0x40F490`) is a floating Lua unit's waterline, not the sea bed. `Become` is `UNITS_CreateUnit`, the engine's attach for each carried unit, and the damage that removes a unit with no wreck. The engine map has each under [orders](engine-map/orders.md), *An aircraft's landing* and *The mover's places*.
- **A form** is the engine's own unit with another type written into it, at the end of the unit's turn (`ChangeType` in `LuaUnits.cpp`). The engine writes a unit's type only as it makes and removes it, so what it derives from the type there is made again: footprint and squares, weapon slots, sight, and the mover, in the memory it has (`0x43DD10`, `0x43DC00`). The orders are taken off and given again on the new mover. The height and tilt come over by degrees behind the engine's own fit `0x48A870`, and the top speed at `0x43CCD3`. A form's type is bound to the main type's script as that file has run (`ShareLua` in `CobInterpreter.cpp`), so a saved game needs nothing new. **In a network game nothing is sent**: the owner's `0x2C` says each unit's type, and where that differs from the copy's the engine removes the copy and makes another (`0x48BA00`, `0x48B497`). `UnitMessageGuard.cpp`, which stands at both calls, has the copy changed in place instead.
- **A builder that guards** a unit which builds on its pieces finds no build order at the head of that unit's orders, which is what the engine's guard looks for (`0x40654B`, and `0x40FEDC` for an aircraft). There `LuaUnits.cpp`'s `Assist` gives the guard the engine's own HelpBuild on one of the unit's frames: one that is not paused, chosen by the guard's own number so that several guards spread over several builds.
- The feature is on only where a mod's `config_*.h` says so: in none for now. The test above builds from a copy of the sources in which it sets the switch to 1, so no config in the repository changes for it.
