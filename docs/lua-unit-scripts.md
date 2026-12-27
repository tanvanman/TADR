# Lua unit scripts: the reference

A unit can run a Lua file in place of its COB script. This page lists every function and callback such a file has: what it takes, what it gives back, and where it differs from COB.

<!-- video -->

| | |
|---|---|
| **A unit script is** | `scripts\NAME.lua`, beside the unit's `NAME.cob` or with no `.cob` at all, in one of the mod's archives. A single-player game also reads one that lies loose in the game's folder |
| **Language** | Lua 5.1, run by LuaJIT with its compiler off |
| **It runs in** | skirmish, campaign and [network games](#network-games) |
| **The build switch** | `LUA_UNIT_SCRIPTS_ENABLE` in the mod's `config_*.h`. It is 1 for Total Mayhem and 0 in the other six mods |
| **A broken script** | never stops the game: the error goes to the log and the unit carries on, or stands still |

- [A first script](#a-first-script)
- [Find something](#find-something)
- [How to read an entry](#how-to-read-an-entry)
- [What this version does not do](#what-this-version-does-not-do)
- [The file](#the-file)
- [What the game calls](#what-the-game-calls)
- [Pieces](#pieces)
- [Threads and waiting](#threads-and-waiting)
- [The unit and the game](#the-unit-and-the-game)
- [Weapons](#weapons)
- [Carrying other units](#carrying-other-units)
- [Building on the unit's pieces](#building-on-the-units-pieces)
- [Hardpoints](#hardpoints)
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
local script = TA.UnitScript{}

local turret, gun, flare = TA.Pieces("turret", "gun", "flare")

function script:Create()
	self:Hide(flare)
end

function script:TurnBack()
	TA.Sleep(5)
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
	TA.Sleep(0.15)
	self:Hide(flare)
	self:Move(gun, "z", 0, { time = 0.6, ease = "out" })
end

function script:FireFrom(weapon) return flare end
function script:AimFrom(weapon) return turret end
function script:SweetSpot() return turret end

function script:Killed(severity)
	self:Explode(turret, severity > 50 and { "fall", "fire", "smoke" } or "shatter")
	return severity > 50 and 2 or 1
end
```

## Find something

### By what you want to do

| You want to | Use |
|---|---|
| turn a turret and tell the game it may fire | [`script:Aim`](#what-the-game-calls), [`self:Turn`](#selfturn-and-selfmove) and [`self:WaitTurn`](#selfwaitturn-and-selfwaitmove) |
| end the older aim when a new one starts | [`self:Restart`](#tags) |
| let shots leave several barrels in turn | [`weapon.flares`](#self), or [`script:FireFrom`](#callbacks-that-answer-at-once) |
| move a piece in a set time, with a soft start or end | `time` and `ease` of [`self:Turn` and `self:Move`](#selfturn-and-selfmove) |
| do something again and again while the unit lives | [`self:Start`](#threads-and-waiting) and [`TA.Sleep`](#threads-and-waiting) |
| leave a wreck, or none | [`script:Killed`](#callbacks-that-answer-at-once) |
| choose what each weapon shoots at | [`script:ChooseTarget`](#the-two-questions) or [`weapon:SetTarget`](#what-a-weapon-offers) |
| hold a shot back | [`script:CanFire`](#the-two-questions) |
| know a unit's health, name or owner | [a unit's fields](#other-units) |
| find the player's own units, or the enemies in sight | [`self:Units`](#finding-units), [`self:Enemies`](#what-a-weapon-offers) |
| find unit types that fit some criteria | [`TA.UnitInfo`](#the-map-and-the-unit-types) with a filter |
| pick a unit up and set it down | [`self:Attach`, `self:Detach`](#carrying-other-units) |
| repair aircraft on the unit | [`script:LandingPads`](#callbacks-that-answer-at-once) and [`script:CallIn`](#carrying-other-units) |
| build several units at once, also on the move | [`script:ChooseBay`](#the-players-queue) or [`self:Build`](#building-on-the-units-pieces) |
| put turrets or other extensions on a unit | [`script.hardpoints`](#hardpoints) |
| give a unit drones that it builds and commands | [`script.drones`](#drones) |
| repair drones on the unit | [`script.repairPads`](#repair-pads) |
| give the unit a menu of its own | [`self:SetMenu`](#a-menu-for-the-unit) |
| slow a unit, steer it or send it somewhere | [`self:SetSpeedLimit`](#limits), [`script:Steer`](#steering), [`self:GoTo`](#sending-the-unit) |
| turn a unit into another type | [`self:Become`](#one-unit-two-types) |
| tell other units something | [`self:Send`](#sending) and [`script:Message`](#sending) |
| give all of a player's units an upgrade | [`self:SetShared`](#shared-values) |
| make it right in a network game | [`self.mine`](#self) and [Network games](#network-games) |
| go on after a saved game is loaded | [`script:Loaded`](#saved-games) |
| port a `.bos` line by line | [Coming from COB](#coming-from-cob) |
| find out why a script stopped | [Errors, limits and reloading](#errors-limits-and-reloading) |

### Every function

| Function | What it does |
|---|---|
| [`TA.Angle`](#the-map-and-the-unit-types) | the compass angle of a step on the map |
| [`TA.Distance`](#the-map-and-the-unit-types) | the length of a step |
| [`TA.GameTime`](#the-game) | seconds of play |
| [`TA.GroundHeight`](#the-map-and-the-unit-types) | the ground's height at a point |
| [`TA.Include`](#tainclude) | runs a shared file |
| [`TA.Log`](#the-game) | writes a line to the log |
| [`TA.PieceList`](#tapiecelist) | numbered pieces, as a list |
| [`TA.Pieces`](#tapieces) | the unit's pieces, by name |
| [`TA.Random`](#the-game) | a whole number from the game's own draw |
| [`TA.Sleep`](#threads-and-waiting) | waits so many seconds |
| [`TA.Unit`](#other-units) | the unit of a number |
| [`TA.UnitInfo`](#the-map-and-the-unit-types) | what the mod's files say of a unit type; or all types that fit a filter |
| [`TA.UnitScript`](#taunitscript) | makes the file a unit script, once in every file |
| [`TA.WaitUntil`](#threads-and-waiting) | waits until a test comes true |
| [`TA.WaterLevel`](#the-map-and-the-unit-types) | the height of the sea |
| [`TA.WeaponInfo`](#what-a-weapon-offers) | a weapon's facts, by its name |

### Every method of self

| Method | What it does |
|---|---|
| [`self:Armored`](#the-units-state) | whether the unit is armoured |
| [`self:Attach`](#carrying-other-units) | takes a unit onto a piece |
| [`self:Attack`](#orders-for-a-drone) | attacks a unit, or the ground at a point |
| [`self:Become`](#one-unit-two-types) | puts a unit of another type in this one's place |
| [`self:BuggerOff`](#the-units-state) | whether units in the way are asked to leave |
| [`self:Build`](#building-on-the-units-pieces) | starts a build on a piece |
| [`self:BuildExtension`](#hardpoints) | starts an extension on a hardpoint |
| [`self:BuildLeft`](#the-units-state) | how much of the unit is still to be built |
| [`self:BuildStance`](#the-units-state) | whether a builder stands ready |
| [`self:Busy`](#the-units-state) | whether the unit is in the middle of something |
| [`self:Cache`](#looks) | COB's `cache` of a piece |
| [`self:Call`](#selfcall) | runs a function as a thread and waits for its end |
| [`self:Carried`](#carrying-other-units) | the units it carries |
| [`self:Detach`](#carrying-other-units) | sets a carried unit down |
| [`self:DontCache`](#looks) | COB's `dont-cache` of a piece |
| [`self:DontShade`](#looks) | COB's `dont-shade` of a piece |
| [`self:Drones`](#orders-for-a-drone) | the unit's drones |
| [`self:Emit`](#selfemit) | smoke, wakes and bubbles from a piece |
| [`self:Enemies`](#what-a-weapon-offers) | the enemies in sight, nearest first |
| [`self:Explode`](#selfexplode) | breaks a piece off or apart |
| [`self:Extension`](#hardpoints) | what is on a hardpoint |
| [`self:Extensions`](#hardpoints) | what is on all of them |
| [`self:FireState`](#the-units-state) | the standing fire order |
| [`self:Flying`](#where-the-unit-is-and-what-it-does) | whether the unit is in the air |
| [`self:Get`](#selfget-and-selfset) | COB's `get`, by number |
| [`self:GoTo`](#sending-the-unit) | sends the unit to a point |
| [`self:Guard`](#orders-for-a-drone) | guards a unit |
| [`self:Halt`](#sending-the-unit) | ends the script's own `GoTo` or `TakeOff` |
| [`self:Heading`](#where-the-unit-is-and-what-it-does) | where the unit faces |
| [`self:Health`](#the-units-state) | the unit's health, 0 to 1 |
| [`self:Hide`](#looks) | hides a piece |
| [`self:Host`](#hardpoints) | the unit an extension sits on |
| [`self:Jobs`](#building-on-the-units-pieces) | the builds under way on its pieces |
| [`self:Land`](#sending-the-unit) | sets an aircraft down |
| [`self:Layer`](#where-the-unit-is-and-what-it-does) | on the ground, in the air or carried |
| [`self:Listen`](#tags) | the thread ends when a tag is signalled |
| [`self:Mothership`](#orders-for-a-drone) | in a drone's script: its mothership |
| [`self:Move`](#selfturn-and-selfmove) | moves a piece |
| [`self:MoveState`](#the-units-state) | the standing move order |
| [`self:Moving`](#selfturning-and-selfmoving) | whether a piece is still moving |
| [`self:On`](#the-units-state) | whether the unit is switched on |
| [`self:Order`](#where-the-unit-is-and-what-it-does) | the order the unit has |
| [`self:Patrol`](#orders-for-a-drone) | goes round some points without end |
| [`self:PieceAngle`](#where-a-piece-is) | a piece's turn about an axis |
| [`self:PieceFree`](#building-on-the-units-pieces) | whether nothing is on a piece |
| [`self:PieceOffset`](#where-a-piece-is) | how far a piece has moved |
| [`self:PiecePosition`](#where-a-piece-is) | where a piece is on the map |
| [`self:Player`](#where-the-unit-is-and-what-it-does) | the unit's owner |
| [`self:Position`](#where-the-unit-is-and-what-it-does) | where the unit is |
| [`self:Queue`](#building-on-the-units-pieces) | what the player has queued |
| [`self:Release`](#setting-a-unit-down) | sets a finished unit down |
| [`self:RemoveExtension`](#taking-one-off) | takes an extension out of the game |
| [`self:Restart`](#tags) | ends the older threads of a tag, and listens for it |
| [`self:Running`](#threads-and-waiting) | whether a thread is still there |
| [`self:Send`](#sending) | tells other units something |
| [`self:Set`](#selfget-and-selfset) | COB's `set`, by number |
| [`self:SetAltitude`](#limits) | the height an aircraft flies at |
| [`self:SetArmored`](#the-units-state) | makes the unit armoured, or not |
| [`self:SetBuggerOff`](#the-units-state) | asks units in the way to leave |
| [`self:SetBuildStance`](#the-units-state) | says that a builder stands ready |
| [`self:SetBusy`](#the-units-state) | says that the unit is in the middle of something |
| [`self:SetExtension`](#shot-at-by-itself) | makes a hardpoint's extension a target of its own or not, and hides or shows its health bar |
| [`self:SetHealthBar`](#the-health-bar) | hides or shows the unit's health bar |
| [`self:SetMenu`](#a-menu-for-the-unit) | a value for the unit's menu |
| [`self:SetOn`](#the-units-state) | switches the unit on or off |
| [`self:SetShared`](#shared-values) | sets a value for all of the player's units |
| [`self:SetSpeedLimit`](#limits) | holds the speed to a part of the unit file's |
| [`self:SetTurnLimit`](#limits) | holds the turn rate to a part of the unit file's |
| [`self:SetYardOpen`](#the-units-state) | opens or closes a plant's yard |
| [`self:Shade`](#looks) | COB's `shade` of a piece |
| [`self:Shared`](#shared-values) | reads a value of the player's units |
| [`self:Show`](#looks) | shows a piece |
| [`self:Signal`](#tags) | ends the other threads that listen for a tag |
| [`self:Spin`](#selfspin-and-selfstopspin) | keeps a piece turning |
| [`self:Start`](#threads-and-waiting) | starts a thread |
| [`self:Stop`](#threads-and-waiting) | ends a thread |
| [`self:StopSpin`](#selfspin-and-selfstopspin) | ends a spin |
| [`self:TakeOff`](#sending-the-unit) | lifts a landed aircraft off |
| [`self:Tell`](#sending) | tells the unit itself, on every machine |
| [`self:Turn`](#selfturn-and-selfmove) | turns a piece |
| [`self:Turning`](#selfturning-and-selfmoving) | whether a piece is still turning |
| [`self:Units`](#finding-units) | the player's units that pass a filter |
| [`self:Unlisten`](#tags) | the thread no longer ends for a tag |
| [`self:Velocity`](#where-the-unit-is-and-what-it-does) | how fast the unit's place changes |
| [`self:WaitMove`](#selfwaitturn-and-selfwaitmove) | waits until a piece has moved |
| [`self:WaitTurn`](#selfwaitturn-and-selfwaitmove) | waits until a piece has turned |
| [`self:YardOpen`](#the-units-state) | whether a plant's yard is open |

### Every method of a weapon, a build and a unit

`weapon` is an entry of `self.weapons`, `job` a build on one of the unit's pieces, and `unit` another unit. Their fields are in the same entries.

| Method | What it does |
|---|---|
| [`drone:Attack`](#orders-for-a-drone) | attacks a unit, or the ground at a point |
| [`drone:Dock`](#orders-for-a-drone) | comes back onto a piece |
| [`drone:GoTo`](#orders-for-a-drone) | goes to a point |
| [`drone:Guard`](#orders-for-a-drone) | guards a unit |
| [`drone:Halt`](#orders-for-a-drone) | stops, with nothing to do |
| [`drone:Layer`](#orders-for-a-drone) | in the air, on the ground or carried |
| [`drone:Order`](#orders-for-a-drone) | what the drone does |
| [`drone:Patrol`](#orders-for-a-drone) | goes round some points without end |
| [`drone:Reclaim`](#orders-for-a-drone) | is taken apart, for its metal |
| [`drone:Repair`](#orders-for-a-drone) | goes to a repair pad |
| [`weapon:CanHit`](#what-a-weapon-offers) | whether it may shoot at a unit or point and reaches it |
| [`weapon:ClearTarget`](#what-a-weapon-offers) | leaves the weapon no target |
| [`weapon:Loaded`](#what-a-weapon-offers) | whether it has reloaded |
| [`weapon:ReloadLeft`](#what-a-weapon-offers) | seconds until it has |
| [`weapon:SetTarget`](#what-a-weapon-offers) | the script's own target for it |
| [`weapon:Target`](#what-a-weapon-offers) | what it aims at now |
| [`job:Cancel`](#building-on-the-units-pieces) | takes the frame away |
| [`job:Pause`](#building-on-the-units-pieces) | stops the work, or goes on |
| [`job:Progress`](#building-on-the-units-pieces) | how far the build is, 0 to 1 |
| [`job:Speed`](#building-on-the-units-pieces) | the part of the build speed it gets |
| [`unit:Position`](#other-units) | where another unit is |

### Every callback

A script may also define a callback under [COB's own name](#cobs-own-names).

| Callback | When it comes, or what it is asked |
|---|---|
| [`script:Activate`](#what-the-game-calls) | the unit is turned on |
| [`script:Aim`](#what-the-game-calls) | a weapon wants to fire |
| [`script:AimFrom`](#callbacks-that-answer-at-once) | the piece a weapon aims from |
| [`script:Became`](#one-unit-two-types) | the unit was made in another's place |
| [`script:BeginTransport`](#what-the-game-calls) | an air transport is about to take a unit |
| [`script:BuildDone`](#building-on-the-units-pieces) | a unit on a piece is finished |
| [`script:BuildFrom`](#callbacks-that-answer-at-once) | the piece a plant builds on |
| [`script:BuildStarted`](#building-on-the-units-pieces) | a unit was begun on a piece |
| [`script:BuildStopped`](#building-on-the-units-pieces) | it was cancelled or destroyed |
| [`script:CallIn`](#carrying-other-units) | whether to call in a damaged aircraft |
| [`script:CanFire`](#the-two-questions) | whether the weapon may fire now |
| [`script:CarryAt`](#callbacks-that-answer-at-once) | the piece a passenger hangs from |
| [`script:ChooseBay`](#the-players-queue) | the piece the next queued unit is built on |
| [`script:ChooseHardpoint`](#hardpoints) | the hardpoint the next queued extension is built on |
| [`script:ChooseTarget`](#the-two-questions) | the target a weapon takes |
| [`script:Create`](#what-the-game-calls) | the unit is made |
| [`script:Damaged`](#what-the-game-calls) | a shot hit the unit: the health it has left |
| [`script:Deactivate`](#what-the-game-calls) | the unit is turned off |
| [`script:DroneDocked`](#orders-for-a-drone) | a drone is back on a piece |
| [`script:DroneIdle`](#orders-for-a-drone) | a drone has nothing left to do |
| [`script:DroneLost`](#orders-for-a-drone) | a drone is gone |
| [`script:DroneRepaired`](#orders-for-a-drone) | a drone is whole again, on a pad |
| [`script:Drop`](#carrying-other-units) | a transport is to set a unit down |
| [`script:EndTransport`](#what-the-game-calls) | an air transport has set its unit down |
| [`script:ExtensionBuilt`](#hardpoints) | an extension on a hardpoint is finished |
| [`script:ExtensionLost`](#hardpoints) | a finished extension is gone |
| [`script:Fire`](#what-the-game-calls) | a weapon fired |
| [`script:FireFrom`](#callbacks-that-answer-at-once) | the piece a shot leaves |
| [`script:HitByWeapon`](#what-the-game-calls) | a shot hit the unit: from where |
| [`script:Killed`](#callbacks-that-answer-at-once) | the wreck the unit leaves |
| [`script:Landed`](#carrying-other-units) | an aircraft has set down on the unit |
| [`script:LandingPads`](#callbacks-that-answer-at-once) | the pieces an aircraft may set down on |
| [`script:Loaded`](#saved-games) | the unit came out of a saved game |
| [`script:Menu`](#a-menu-for-the-unit) | what the player did in the unit's menu |
| [`script:Message`](#sending) | another unit sent something |
| [`script:Metal`](#what-the-game-calls) | the metal under an extractor |
| [`script:Mounted`](#hardpoints) | the unit itself was finished on a hardpoint |
| [`script:MoveRate`](#what-the-game-calls) | an aircraft changes its pace |
| [`script:NanoFrom`](#callbacks-that-answer-at-once) | the piece the build spray leaves |
| [`script:OrderChanged`](#what-the-game-calls) | the unit has another order |
| [`script:Pickup`](#carrying-other-units) | a transport is to take a unit |
| [`script:Reload`](#reloading) | the file was read again |
| [`script:Rock`](#what-the-game-calls) | the unit's own weapon pushed it |
| [`script:SetMaxReloadTime`](#what-the-game-calls) | the longest reload of its weapons |
| [`script:SharedChanged`](#shared-values) | a shared value was set |
| [`script:StartBuilding`](#what-the-game-calls) | a builder begins its work |
| [`script:StartMoving`](#what-the-game-calls) | the unit sets off |
| [`script:Steer`](#steering) | the heading and speed the unit takes |
| [`script:StopBuilding`](#what-the-game-calls) | a builder's work is over |
| [`script:StopMoving`](#what-the-game-calls) | the unit stops |
| [`script:SweetSpot`](#callbacks-that-answer-at-once) | the piece enemies aim at |
| [`script:TargetCleared`](#what-the-game-calls) | a weapon lost its target |
| [`script:TookOff`](#carrying-other-units) | an aircraft has left the unit |
| [`script:WaterState`](#what-the-game-calls) | what a unit that crosses land and water is over |
| [`script:Wind`](#what-the-game-calls) | the wind at a wind generator |

## How to read an entry

- `[, x]` in a signature: you can leave it out.
- `-->` is what it gives back.
- **"Nothing"** means no value: `nil` in a variable, so `if not unit then return end` works.
- **"`true`, or `false` and why"** is two values: `local ok, why = self:Detach(unit)`. A refusal is not an error, and the thread goes on. A function that gives a unit or a job gives `nil` and why.
- **"An error"** ends the thread or the callback, unless the script catches it with `pcall`. A wrong kind of argument is one.
- **"Another machine decides for this unit"**: the unit is another player's, in a [network game](#network-games).
- **`self:`** is the unit whose script runs. A method works in that unit's own calls and threads, and for no other unit.
- **A piece** is a value from [`TA.Pieces`](#tapieces), not its name.
- **A unit** is a [unit value](#other-units), not its number.
- **Waits** means it works only in a [thread](#threads-and-waiting): not in a callback that answers at once, and not while the file loads.
- Angles are degrees, times are seconds, and places are map pixels. `Move` has a unit of its own: see [Units of measure](#units-of-measure).

## What this version does not do

- **Recordings are not tested.** A recording plays as a network game in which every unit is another machine's, and the code treats it so. No recording of a game with Lua units has been played yet: the recorder writes a sealed file that the replayer at hand does not read.
- **Messages stay with one player.** A unit tells the units of its own player, never an ally's or an enemy's.
- **Three weapons a unit**, as the engine has, unless the build also has `EXTRA_WEAPONS_ENABLE`, which is 0 in every mod for now: then a unit file may give up to 16, and a Lua script runs them all.
- **The game aims and fires.** A script says which target a weapon takes and may hold a shot back ([Weapons](#weapons)). It has no call that fires a weapon or turns it.
- **The AI builds as before.** A player's unit can build several units at once on its pieces ([Building on the unit's pieces](#building-on-the-units-pieces)). The game's own AI gives its build orders to the engine, which builds one unit at a time and only in a building.
- **An extension is a part of its host, unless its hardpoint says otherwise.** A shot at a unit on a [hardpoint](#hardpoints) hurts the unit that carries it. With [`targetable = true`](#shot-at-by-itself) it is hit and hurt by itself.
- **The game moves the unit.** A script limits its speed, steers it along the game's path and sends it somewhere ([Movement](#movement)). It does not put the unit at a place itself, and it steers no aircraft.
- **A unit type moves one way.** The engine takes air or surface movement from the unit file, for good. A unit that flies and sails is two types, one put in the other's place with [`self:Become`](#one-unit-two-types).
- **It runs on TADR's COB interpreter.** A build without it, or a game where the recorder's `IncScriptSlotsLimit` option is on, runs every unit's COB script.

## The file

### TA.UnitScript

`TA.UnitScript{ ... } --> script`

Called once in a file, while it loads. It gives back the table it was given, and the callbacks are written in that table. A `weapons` list in it is the start of each unit's `self.weapons`:

```lua
local script = TA.UnitScript{ weapons = { { reloading = false }, {} } }
```

The game reads one other field of the table, `hardpoints`: see [Hardpoints](#hardpoints).

**Write the callbacks while the file loads.** Whether a script has `CanFire`, `ChooseTarget`, `ChooseBay`, `ChooseHardpoint`, `CallIn`, `Steer`, `OrderChanged`, `Landed`, `TookOff`, `BuildStarted`, `BuildDone`, `BuildStopped` and `hardpoints` is looked up once, when the file has run.

### self

Every callback is a method: `self` is the unit, and it is a table of the unit's own. Keep what the unit must remember in it. What `self` does not have, it reads from the script's table, so `self.TurnBack` is the script's function. What the script's table does not have either is one of the methods on this page, so a function of the script's own named `Move` hides `self:Move`.

It starts with five fields:

| Field | Meaning |
|---|---|
| `self.id` | The unit's number in the game. |
| `self.name` | Its type's name. |
| `self.weapons` | The unit's weapons: an entry for each weapon the unit file gives it, with what the script's `weapons` list says of it. See [Weapons](#weapons). |
| `self.mine` | `true` when the unit's owner plays on this machine, a person or the computer. The game sets it again when the unit changes hands. |
| `self.info` | What the mod's files say of the type, as [`TA.UnitInfo`](#the-map-and-the-unit-types) gives it. One table for all the type's units: read it, do not write to it. |

`self.weapons[n]` is the unit's own entry for weapon `n`, with `index = n` and a copy of what the script's `weapons` list has for it. A weapon the script's list does not describe has an entry all the same. The weapon callbacks get this entry as `weapon`, so a script can keep a weapon's state in it. Two fields are read by the game when the script has no `FireFrom` or `AimFrom`:

| Field | Meaning |
|---|---|
| `weapon.flares` | A list of pieces. Shots leave them in turn. |
| `weapon.turret` | The piece the weapon aims from. |

### TA.Pieces

`TA.Pieces("turret", "gun", ...) --> turret, gun, ...`

The unit's pieces by name, in any letter case. A name the unit does not have is an error when the file loads, so the file is not used: the type's units keep their COB script. Of two pieces with one name it gives the first.

### TA.PieceList

`TA.PieceList("barrel%d", 4) --> { barrel1, barrel2, barrel3, barrel4 }`

The name has one `%d`, which stands for 1 up to the number given: 0 to 1024. A name the unit does not have is an error, as in `TA.Pieces`.

### TA.Include

`TA.Include("scripts/common/smoke.lua") --> what the file returns`

Runs another file under `scripts/` with this file's globals. It can be called only while the file loads. Files can include one another 16 deep.

It reads what the game's [unit check](#network-games) counts for every type, so that two players cannot run different scripts in one game, and refuses the rest, in every kind of game:

- a file whose name does not end in `.lua`;
- one more than four folders deep under `scripts/`, or with a folder of no name (`scripts//x.lua`);
- the script of a unit type of the game (`scripts/ARMPW.lua`, where there is a `units\ARMPW.fbi`). What two types share goes in a file of another name, which both include.

### A type with no .cob

A unit type can have `scripts\NAME.lua` and no `NAME.cob`. Its pieces are the model's, under the names the `.3do` file gives them, and the game calls the script's callbacks as it does for any other unit.

Such a type has nothing to fall back on. Where its Lua file does not run (a mistake in the file, or a network game where the file lies loose and is in no archive) its units stand still: they do not move a piece, they are shot at and die as other units do, they leave the first wreck, and the game goes on.

## What the game calls

A callback the script does not have is simply not called. The game asks for each by its name, and a Lua script is asked whether or not the unit's `.cob` has a script of that name.

All callbacks but the ones that answer at once run as [threads](#threads-and-waiting): they can sleep and wait.

| Callback | When | COB's name |
|---|---|---|
| `script:Create()` | The unit is made, as a frame under construction too. | `Create` |
| `script:Activate()`, `script:Deactivate()` | The unit is turned on or off. The game does it too: to a plant that has a unit to build, to an aircraft as it takes off and lands. | the same |
| `script:StartMoving()`, `script:StopMoving()` | The unit sets off or stops. | the same |
| `script:MoveRate(n)` | An aircraft changes its pace: `n` is 1, 2 or 3. | `MoveRate1`, `MoveRate2`, `MoveRate3` |
| `script:WaterState(n)` | A unit that goes over land and water is told what it is over: `n` is 1 to 4, and 4 is dry land. | `setSFXoccupy` |
| `script:Aim(weapon, heading, pitch)` | A weapon wants to fire. Return `true` when it is aimed. | `AimPrimary`, `AimSecondary`, `AimTertiary`, `AimWeapon4` to `AimWeapon16` |
| `script:Fire(weapon)` | The weapon fired. | `FirePrimary`, ..., `FireWeapon4`, ... |
| `script:TargetCleared(weapon)` | The weapon lost its target. | `TargetCleared` |
| `script:Rock(direction, x, z)` | The unit's own weapon pushed it. | `RockUnit` |
| `script:HitByWeapon(direction, x, z)` | A shot hit the unit. | `HitByWeapon` |
| `script:Damaged(health)` | A shot hit the unit: the health it has left, 0 to 1. | `TakeDamage` |
| `script:SetMaxReloadTime(seconds)` | Once, with the longest reload of the unit's weapons. | `SetMaxReloadTime` |
| `script:StartBuilding(heading, pitch)` | A builder is told where its work is. A plant is told the same way that its unit is begun, with 0 and 0, and so is a unit that [builds on its pieces](#building-on-the-units-pieces), with the first build. | `StartBuilding` |
| `script:StopBuilding()` | The work is done, or given up. For a unit that builds on its pieces: after its last build. | `StopBuilding` |
| `script:BuildStarted(job)`, `script:BuildDone(job)`, `script:BuildStopped(job)` | A unit was begun on one of the unit's pieces; it is finished; it was cancelled or destroyed. See [Building on the unit's pieces](#building-on-the-units-pieces). | none |
| `script:ExtensionBuilt(hardpoint, unit)`, `script:ExtensionLost(hardpoint, name)` | A unit built on one of the unit's hardpoints is finished; one that was finished is gone. See [Hardpoints](#hardpoints). | none |
| `script:Mounted(host, hardpoint)` | The unit itself was finished on another unit's hardpoint. | none |
| `script:BeginTransport(height)` | An air transport is about to take a unit: `height` is how tall that unit is. | `BeginTransport` |
| `script:EndTransport()` | It has set the unit down. | `EndTransport` |
| `script:Pickup(unit)` | A transport that loads by its script is told which unit to take. | `TransportPickup` |
| `script:Drop(unit, x, z)` | And which to set down. `x` and `z` are where the order says to put it. | `TransportDrop` |
| `script:Wind(speed, heading)` | A wind generator is told the wind: its speed, and where it blows. | `SetDirection`, then `SetSpeed` |
| `script:Metal(amount)` | A metal extractor is told the metal of the ground under it. | `SetSpeed` |
| `script:Landed(aircraft, piece)`, `script:TookOff(aircraft, piece)` | An aircraft has set down on the unit, or has left it. Not for one the unit builds on its piece, until it has left and comes back. | none: a COB script is not told |
| `script:OrderChanged(order)` | The unit's order is another than a tick ago: `order` is what [`self:Order()`](#where-the-unit-is-and-what-it-does) gives, or `nil` when it has none now. The order it has at its first tick, or at the first after a load or a reload, is not told. On the owner's machine. | none |
| `script:Became(old, ...)` | The unit was made in another's place by [`self:Become`](#one-unit-two-types): `old` is that unit, then come the values it handed on. | none |
| `script:Message(name, from, ...)` | A unit of the same player sent it something. See [Sending](#sending). | none |
| `script:SharedChanged(name, value)` | A shared value of the player was set. See [Shared values](#shared-values). | none |
| `script:Loaded()` | The unit came out of a saved game. See [Saved games](#saved-games). | none |
| `script:Reload()` | The file was read again. See [Reloading](#reloading). | none |

`heading` and `pitch` are degrees, `heading` from -180 to 180. `direction` is the compass angle of the push or the hit, and `x` and `z` are the two tilts COB's script gets. `height` is in script units, and `Drop`'s `x` and `z` are whole map pixels. `Wind`'s `speed` is the game's own whole number for it, and `Metal`'s `amount` likewise: 36 under a 3 by 3 extractor on bare ground in stock TA. See [Units of measure](#units-of-measure).

An `Aim` that returns `false`, `0` or nothing, or fails, is not asked again while the target stands still. To hold fire for a while, wait inside `Aim` and then return `true`, or answer `false` to [`CanFire`](#weapons).

`SetSpeed` is `Wind` for a unit the game has told a wind direction, and `Metal` for any other.

### What a script adds to the game's own behaviour

A callback whose COB name is `none` in this chapter's tables is something only a Lua script has. Each is an opt-in: a script that does not have it is treated exactly as a `.cob` is, so a port that adds none of them plays as its `.cob` does.

| Callback | Without it: the game's own behaviour, a `.cob`'s |
|---|---|
| `ChooseBay` | The unit builds one unit at a time, at `BuildFrom`'s piece, from the game's own queue. |
| `BuildDone` | A finished unit leaves at once. |
| `ChooseHardpoint` | An extension goes on the first free hardpoint that takes its type. |
| `ChooseTarget`, `CanFire` | The game picks each weapon's target, and a weapon that is loaded and aimed fires. |
| `Steer` | The game steers the unit. |
| `CallIn` | Only aircraft on a patrol or in a fight come to the unit's pads by themselves. |
| `Reload` | After `+units reload` the unit starts afresh at `Create`. |
| `Landed`, `TookOff`, `OrderChanged`, `BuildStarted`, `BuildStopped`, `ExtensionBuilt`, `ExtensionLost`, `Mounted`, `Became`, `Message`, `SharedChanged`, `Loaded` | The script is not told. |

### Callbacks that answer at once

These cannot sleep or wait, and calling a waiting function in one is an error.

| Callback | Gives back | COB's name |
|---|---|---|
| `script:FireFrom(weapon)` | The piece the shot leaves. | `QueryPrimary`, ..., `QueryWeapon4`, ... |
| `script:AimFrom(weapon)` | The piece the weapon aims from. | `AimFromPrimary`, ..., `AimFromWeapon4`, ... |
| `script:ChooseTarget(weapon, targets)` | The target the weapon takes, or nothing. See [Weapons](#weapons). | none |
| `script:CanFire(weapon)` | `false` to hold the shot. See [Weapons](#weapons). | none |
| `script:ChooseBay(name)` | The piece the next unit of the player's build queue is built on, or nothing to let it wait. See [Building on the unit's pieces](#building-on-the-units-pieces). | none |
| `script:ChooseHardpoint(name)` | The hardpoint the next extension of the player's build queue is built on, or nothing to let it wait. See [Hardpoints](#hardpoints). | none |
| `script:Steer(goal)` | The heading and the speed the unit takes now, or nothing for the game's own. See [Movement](#movement). | none |
| `script:SweetSpot()` | The piece enemies aim at. | `SweetSpot` |
| `script:Killed(severity)` | The wreck: `1`, `2`, `3` or `"none"`. `severity` is 0 to 100 and more. | `Killed` |
| `script:NanoFrom()` | The piece the build spray leaves. | `QueryNanoPiece` |
| `script:BuildFrom()` | The piece a plant builds its unit on. | `QueryBuildInfo` |
| `script:CarryAt(unit)` | The piece an air transport's passenger hangs from. | `QueryTransport` |
| `script:LandingPads()` | The pieces an aircraft may set down on, four at most: a list of them, or the pieces themselves. | `QueryLandingPad` |
| `script:CallIn(aircraft)` | `true` to call in a damaged aircraft of the unit's player that has nothing to do: it comes and lands on one of the unit's pads. See [Carrying other units](#carrying-other-units). | none: the game's own rule alone |

- When one of these gives something that is not a piece of the unit, the model's first piece is used and the error is logged. For `LandingPads` there is then no pad in that place, so that no aircraft is let down on a wrong piece.
- A script without `NanoFrom`, `BuildFrom`, `CarryAt` or `LandingPads` leaves the game its own answer.
- **A script without `Killed` leaves the first wreck.** So does a `Killed` that returns nothing, or fails.
- **An empty weapon slot is not asked about.** The game asks `FireFrom` and `AimFrom` for all three slots of every unit; the script is asked only for a slot the unit file gives a weapon.
- When the unit dies in a way that takes no wreck from the script, the game starts `Killed` as a thread, with the severity, and does not use what it returns.

### COB's own names

A script may also define a callback under COB's own name. It is used when the Lua name is missing, and gets what COB's script gets.

| COB's name | What it gets |
|---|---|
| `script:AimPrimary(heading, pitch)`, `AimSecondary`, `AimTertiary`, `AimWeapon4` to `AimWeapon16` | Degrees, and no `weapon`. |
| `script:FirePrimary()`, `FireSecondary`, `FireTertiary`, `FireWeapon4` to `FireWeapon16` | Nothing. |
| `script:QueryPrimary()`, `QuerySecondary`, `QueryTertiary`, `QueryWeapon4` to `QueryWeapon16`; `script:AimFromPrimary()`, `AimFromSecondary`, `AimFromTertiary`, `AimFromWeapon4` to `AimFromWeapon16` | Nothing. They give the piece. Asked after `weapon.flares` and `weapon.turret`. |
| `script:RockUnit(x, z)` | The two tilts, in degrees. |
| `script:MoveRate1()`, `MoveRate2`, `MoveRate3` | Nothing. |
| `script:setSFXoccupy(n)` | What `WaterState` gets. |
| `script:SetDirection(heading)`, `script:SetSpeed(speed)` | COB's own whole numbers, as a `.cob` gets them. |
| `script:TakeDamage(percent)` | The health left, 0 to 100. |
| `script:TransportPickup(unit)`, `script:TransportDrop(unit, x, z)` | What `Pickup` and `Drop` get. |
| `script:QueryNanoPiece()`, `QueryBuildInfo()`, `QueryTransport(unit)`, `QueryLandingPad()` | What `NanoFrom`, `BuildFrom`, `CarryAt` and `LandingPads` get. They give the same. |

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

### self:Turning and self:Moving

`self:Turning(piece [, axis]) --> true or false`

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
- It is for a unit whose health the player has no use for, such as an [extension](#hardpoints) that is hit as a part of its host. A hardpoint can hide it with [`healthBar = false`](#shot-at-by-itself), or the unit's own script says `self:SetHealthBar(false)` in `Create`. The bar also shows how a build goes: to keep it until the unit is finished, wait first, with `while self:BuildLeft() > 0 do TA.Sleep(0.1) end`.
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

A thread is a function that can wait while the game goes on. Every callback that does not answer at once is one. A unit can have 64 at a time.

| Function | What it does |
|---|---|
| `TA.Sleep(seconds)` | Waits that many whole game ticks: the seconds times 30, cut down to a whole number, as COB's `sleep` counts its milliseconds. A sleep of less than one tick, `TA.Sleep(0)` too, waits for the unit's next [turn](#turns). |
| `TA.WaitUntil(test [, seconds])` | Calls `test()` at each of the unit's turns until it gives a true value. Gives `false` if the seconds ran out first. |
| `self:Start(fn, ...)` | Starts `fn(self, ...)` as a thread and gives the thread back. The call returns at once; the thread runs when its turn comes, as a script started by COB's `start-script` does. It takes 16 arguments at most. The thread is the game's to run: `coroutine.resume` refuses it. |
| `self:Call(fn, ...)` | Starts `fn(self, ...)` as a thread and waits until that thread has ended: COB's `call-script`. See below. |
| `self:Stop(thread)` | Ends a thread. One that stops itself goes on until it next waits or returns. |
| `self:Running(thread)` | Whether it is still there. |

When the unit already has its 64 threads, `Start` gives nothing and `Call` does not wait, and a line in the log says so.

### Turns

A unit's threads run in turns. In a turn each thread that is ready runs once, until it waits again or ends. The threads go in the order of their places, and a new thread takes the lowest free place of the unit's 64. So a thread started in a turn runs in that same turn when its place comes after its starter's, and in the unit's next turn when it comes before.

A unit has one turn every game tick. The game gives it one more, inside the tick, each time it starts a callback that is to run at once: `Create`, `StartMoving`, `StopMoving`, `MoveRate`, `WaterState`, `BeginTransport`, `Pickup` and `Drop` are among those. The other callbacks first run at the unit's next turn.

So `TA.Sleep(0)` is one tick as a rule, and less when the game starts one of the unit's callbacks in the same tick. A wait never ends in the turn it began in.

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
- `self:Call` gives nothing back. It works in a thread, not in a callback that answers at once.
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

`Listen`, `Unlisten` and `Restart` work only in a thread. `Signal` also works in a callback that answers at once, and ends every thread that listens for the tag.

## The unit and the game

### The unit's state

| Function | Gives back |
|---|---|
| `self:Health()` | 0 to 1. |
| `self:BuildLeft()` | 1 for a frame just begun, 0 for a finished unit. |
| `self:MoveState()` | The player's standing move order: `"hold"`, `"maneuver"` or `"roam"`. |
| `self:FireState()` | The standing fire order: `"hold"`, `"return"` or `"atwill"`. |

Six values are on or off. Each has a function that reads it as `true` or `false`, and one that sets it. Only `false` and `nil` set it off: `0` is on, unlike in COB.

| Read | Set | What it is | COB's value |
|---|---|---|---|
| `self:On()` | `self:SetOn(yes)` | The unit is switched on. Setting it makes the game start `Activate` or `Deactivate`. | `ACTIVATION`, 1 |
| `self:BuildStance()` | `self:SetBuildStance(yes)` | A builder stands ready. The game waits for it before it asks where the spray comes from. The stock plants set it once their yard is open. | `INBUILDSTANCE`, 5 |
| `self:Busy()` | `self:SetBusy(yes)` | The unit is in the middle of something, such as loading. | `BUSY`, 6 |
| `self:YardOpen()` | `self:SetYardOpen(yes)` | A plant's yard is open. The game refuses to change it while a unit stands in the way, so read it back. | `YARD_OPEN`, 18 |
| `self:BuggerOff()` | `self:SetBuggerOff(yes)` | Units in the way are asked to leave. | `BUGGER_OFF`, 19 |
| `self:Armored()` | `self:SetArmored(yes)` | The unit is armoured, as a solar collector is when it has closed. | `ARMORED`, 20 |

`self:SetYardOpen` does nothing on a unit whose type has no yard map, and `self:YardOpen()` reads `false` there. The engine itself crashes on that, for a `.cob` too.

A plant opens for a build this way, as the stock plants do:

```lua
function script:Activate()
	self:Restart("yard")
	-- open the doors here, then:
	self:SetYardOpen(true)
	while not self:YardOpen() do        -- a unit stands in the yard
		self:SetBuggerOff(true)
		TA.Sleep(1.5)
		self:SetYardOpen(true)
	end
	self:SetBuggerOff(false)
	self:SetBuildStance(true)           -- the plant stands ready
end
```

### self:Get and self:Set

```lua
self:Get(id [, a, b, c, d]) --> a whole number
self:Set(id, value)
```

COB's `get` and `set`, by the value's number and in COB's own numbers. They are there for a port, and for what has no function of its own.

- Each of `a` to `d` is a whole number of 32 bits, a unit, which stands for its number, or a piece, which stands for its place in the model. One left out is 0.
- `Get` knows the numbers 1 to 20 and gives 0 for any other. A unit's number that is no unit gives 0.
- `Set` changes the values 1, 5, 6, 18, 19 and 20, the six above. Any other does nothing.
- A number with a fraction, or one past 32 bits, is an error.

| | | | |
|---|---|---|---|
| 1 `ACTIVATION` | 6 `BUSY` | 11 `UNIT_HEIGHT` | 16 `GROUND_HEIGHT` |
| 2 `STANDINGMOVEORDERS` | 7 `PIECE_XZ` | 12 `XZ_ATAN` | 17 `BUILD_PERCENT_LEFT` |
| 3 `STANDINGFIREORDERS` | 8 `PIECE_Y` | 13 `XZ_HYPOT` | 18 `YARD_OPEN` |
| 4 `HEALTH` | 9 `UNIT_XZ` | 14 `ATAN` | 19 `BUGGER_OFF` |
| 5 `INBUILDSTANCE` | 10 `UNIT_Y` | 15 `HYPOT` | 20 `ARMORED` |

### Where the unit is and what it does

| Function | Gives back |
|---|---|
| `self:Position()` | `x, y, z` in map pixels. `y` is the height. |
| `self:Heading()` | Where the unit faces, in degrees, as `TA.Angle` counts: 0 down the map, 90 towards its right edge. |
| `self:Velocity()` | `x, y, z` in map pixels a second: what the unit's place changed by in the last tick, whatever moved it. |
| `self:Layer()` | `"ground"`, `"air"` or `"carried"`. A ship on the water is on the `"ground"`, and so is an aircraft that has landed, on land or on water. |
| `self:Flying()` | `true` in the air. |
| `self:Order()` | The order the unit has, or nothing. `{ kind = , unit = , x = , y = , z = }`: `kind` is the game's own name for the order, such as `"Moving"`; `unit` the unit it is about, if any; `x, y, z` its point on the map. |
| `self:Player()` | The unit's owner, or nothing. `{ id, name, side, prefix, color, ai, alive, kills, losses, relation }`, and `metal` and `energy`, each `{ stored, storage, income, use }`. `relation` is `"me"`, `"ally"` or `"enemy"`, as the person at this machine sees the player. An enemy's `metal` and `energy` are not there. `income` and `use` are there only while this machine knows them: for a living ally whose owner plays on another machine they are not. `color` is one number, `0xRRGGBB`, and `prefix` is how the names of the side's art begin. |

### Other units

A script meets other units as values: `Pickup`, `Drop`, `CarryAt`, `Landed` and `TookOff` get one, `self:Carried()` lists them, `self:Order()` has one, and `TA.Unit` gives one.

`TA.Unit(id) --> unit, or nothing`

The unit of that number, if the owner of the script's unit sees it.

| | |
|---|---|
| `tostring(unit)` | `"unit 257"` |
| `a == b` | `true` for two values of one unit. |
| `unit.id` | Its number in the game. Always there. |
| `unit:Position()` | `x, y, z`, or nothing. |
| `unit.name`, `unit.title` | Its type's name, in capitals, and the name the game shows. |
| `unit.owner`, `unit.player`, `unit.mine` | Its owner's name and number, and whether that is the owner of the script's unit. |
| `unit.health`, `unit.maxHealth` | In the game's points. |
| `unit.kills`, `unit.metalMake`, `unit.metalUse`, `unit.energyMake`, `unit.energyUse`, `unit.building`, `unit.buildDone` | For a unit of the same owner. `building` is the type it works on and `buildDone` 0 to 1 of that, while it builds. |
| `unit.piece`, `unit.role` | For a unit this one carries: the piece it is on, `nil` for one out of sight; and `"frame"` while it is under construction, `"extension"` when it is finished on a [hardpoint](#hardpoints), and else `"aircraft"` or `"passenger"`. |
| `unit.weapons` | For a finished extension of this unit whose type runs a Lua script: that script's `self.weapons`. `nil` for any other unit. |

- A field is read from the game when the script asks for it, so it is always the latest.
- A script is told of another unit what the game would show the owner of its own unit, and no more. A unit that is gone, or that the owner does not see, has only its `id`: every other field is `nil` and `Position` gives nothing. Another player's unit whose type hides its damage has no `name`, `health` or `maxHealth`.
- A unit value holds the unit's number and nothing else. The game gives the number of a unit that is gone to a later one, so a value kept for long can come to mean another unit.
- A unit value can be kept in `self`. It cannot be a table's key in a [saved game](#saved-games).

### The map and the unit types

| Function | Gives back |
|---|---|
| `TA.GroundHeight(x, z)` | The ground's height at a point, in map pixels. `x` and `z` are from 0 to 32767: a number outside that is an error. |
| `TA.WaterLevel()` | The height of the sea. |
| `TA.Angle(dx, dz)` | The compass angle of a step on the map, in degrees: 0 for a step down the map (`dz` grows), 90 for one to the right (`dx` grows), -90 to the left, 180 or -180 up. COB's `ATAN`. |
| `TA.Distance(dx, dz)` | The length of the step. COB's `HYPOT`, not cut to a whole number. |
| `TA.UnitInfo(name)` | What the mod's files say of a unit type, or nothing for a name there is not. The name is in any letter case. |
| `TA.UnitInfo(name, filter)` | The same, and nothing when the type does not fit the filter. |
| `TA.UnitInfo(filter [, sort])` | A list of the types that fit. |

A type's table, `self.info` too, has:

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
TA.UnitInfo({ flies = true, side = "ARM" }, "-speed")       -- ARM's aircraft, the fastest first
TA.UnitInfo{ range = { min = 400 }, mobile = true }
TA.UnitInfo{ name = { "ARMCOM", "CORCOM" } }                -- a list: any of them
TA.UnitInfo{ any = { { flies = true }, { hovers = true } } } -- also none = { ... } and test = function(info) ... end
```

`sort` is a field's name, with `-` before it for the largest first. A field a type's table does not have is an error. The build menus are not known to a unit script: there is no `makes`, `builtBy` or `canBuild` here.

`TA.GroundHeight`, `TA.Angle` and `TA.Unit` are called in a callback or a thread, not while the file loads.

### The game

| Function | Gives back |
|---|---|
| `TA.GameTime()` | Seconds of play. |
| `TA.Random(low, high)` | A whole number from `low` to `high`, both from -1,000,000,000 to 1,000,000,000. |
| `TA.Log(...)` | Writes a line to the log, after `[Units] NAME:`. `print` does the same. |

Use `TA.Random`, not `math.random`: it is the game's own draw, the one COB's `rand` takes from. It is called in a callback or a thread, not while the file loads.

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

| Field or function | Gives or does |
|---|---|
| `weapon.index` | Its number, from 1. |
| `weapon.name` | Its weapon's name in the weapon files, in capitals. `nil` for a slot without a weapon. |
| `weapon.info` | The weapon file's facts, as `TA.WeaponInfo(weapon.name)` gives them. |
| `weapon:Target()` | What it aims at now: a unit, or a point's `x, y, z`, or nothing. |
| `weapon:Loaded()` | `true` when it has reloaded, and has a shot in its stockpile if it keeps one. |
| `weapon:ReloadLeft()` | Seconds until it has reloaded; 0 when it has. Nothing for a slot without a weapon. |
| `weapon:CanHit(unit)`, `weapon:CanHit(x, z)` | Whether it may shoot at that unit and reaches it from here: the game's own two tests, with what the owner sees. Or whether it reaches that point of the map. |
| `weapon:SetTarget(unit)`, `weapon:SetTarget(x, z)` | The script's own target for the weapon: a unit, or a point of the map in map pixels. `true`, or `false` and why. |
| `weapon:ClearTarget()` | Takes the script's target back and leaves the weapon none: the game picks its next. `true`, or `false` and why. |
| `self:Enemies([range])` | The units of the players the owner is not allied with that the owner sees, nearest first: all of them, or those within `range` map pixels, 0 to 65535. 64 at most. |
| `TA.WeaponInfo(name)` | A weapon's facts by its name, or `nil`. |

- The functions are called on one of the unit's own weapons, `self.weapons[n]` or the `weapon` a callback was given, in that unit's calls and threads.
- `weapon.name` and `weapon.info` are read from the game each time. They are not kept in the table, so a saved game does not hold them.
- **`weapon:SetTarget` is a preference the game keeps for the script.** It takes a unit the weapon can hit now, gives the weapon that target at once, and then holds it there: whatever target the game or an order would give the weapon instead, the weapon keeps the script's. The game aims and fires as usual. Setting the same target again changes nothing, so it does not start the aim over. It ends with `ClearTarget`, or when the target dies, leaves the weapon's reach or goes out of the owner's sight.
- **A unit that is paralysed, still under construction or carried does not shoot**, whatever target its script sets: the weapon takes the target up when that is over. A finished extension on its [hardpoint](#hardpoints) does shoot, unless its host is paralysed. So does a unit carried by an air base (`IsAirBase=1`), which the game does not silence. A paralysed unit's builds stand still too, and what `self:GoTo` and its like ask waits.
- `SetTarget` refuses with `the weapon cannot hit that unit now` or `the weapon cannot hit that point now`.
- **A point is held the same way.** The weapon fires at the ground there, or at the sea, whoever stands on it, until `ClearTarget`, another `SetTarget`, or until the weapon no longer reaches it. A weapon for aircraft alone takes no point. An attack order on the ground comes to [`OrderChanged`](#what-the-game-calls) with its `x` and `z` and no `unit`: a host passes it on to its extensions so.
- A target the script set is not kept in a saved game. Set it again in `Loaded`.

`TA.WeaponInfo` gives one table a weapon, the same for every script: read it, do not write to it.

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

## Carrying other units

The game decides which unit is carried. The script says where on the model, and for some transports it does the taking and the setting down.

| Function | What it does |
|---|---|
| `self:Attach(unit, piece [, hidden])` | Puts the unit on the piece. With `hidden` true it is carried out of sight. Gives `true`, or `false` and why. |
| `self:Detach(unit)` | Sets the unit down where its piece holds it. Gives `true`, or `false` and why. |
| `self:Carried()` | A list of the units it carries, 64 at most. |

**A transport that loads by its script** (the stock hover transport and transport ship). The game starts `Pickup` with the unit to take and `Drop` with the unit to set down:

```lua
function script:Pickup(unit)
	self:SetBusy(true)
	-- swing the arm out, then:
	self:Attach(unit, link)
	self:SetBusy(false)
end

function script:Drop(unit, x, z)
	self:SetBusy(true)
	self:Move(link, "x", 24)        -- hold it out over free ground
	TA.Sleep(0.2)
	self:Detach(unit)
	self:Move(link, "x", 0)
	self:SetBusy(false)
end
```

**An air transport.** The game does the taking itself. It asks `CarryAt(unit)` for the piece, starts `BeginTransport(height)`, puts the unit on the piece some seconds later, and starts `EndTransport()` when it has set it down.

**A pad.** The game asks `LandingPads()` where an aircraft may set down, puts it there, repairs it through `NanoFrom`, and takes it off again. It tells a COB script none of that, so the Lua host watches the unit's aircraft and starts `Landed(aircraft, piece)` and `TookOff(aircraft, piece)`. It watches only when the script has one of the two as the file loads, and 16 aircraft at most on one unit.

**Which aircraft come to a pad.** The game's own rule is all a `.cob` gets, and a Lua script without `CallIn` keeps it unchanged:

- An aircraft with under 3/4 of its health goes to a pad of its player by itself while it patrols or attacks, or fights for a unit it guards, and takes up its order again when it is repaired.
- The player sends one with the default command on the unit, which the right-click interface gives. That one stays on the pad until it is ordered away.
- An aircraft with nothing to do stays where it is, however damaged, and however near the pad.

A script with `CallIn` adds the third case. Once a second the game asks it about each such aircraft of its player within 3,840 map pixels, the reach of the game's own search, that has under 3/4 of its health: the nearest first, 16 at most, and only while a pad is free for one more.

```lua
function script:CallIn(aircraft)        -- a unit value: aircraft.name, aircraft.health, aircraft:Position()
	return aircraft.name ~= "ARMPEEP"   -- true: it comes, is repaired, and flies back to where it was
end
```

`LandingPads` decides which pads are free, so a pad it leaves out, such as one a unit is being built on, takes no aircraft. An error in `CallIn` is logged and calls none in. It is asked on the owner's machine only, and only of a unit type with `IsAirBase=1`.

What `Attach` and `Detach` refuse, with the reason they give:

| Reason | When |
|---|---|
| `the game has not given this unit to carry` | `Attach` takes only a unit the game has offered this one: the last eight that `Pickup` or `CarryAt` were given, and any it already carries. COB's `attach-unit` takes any unit of the map. |
| `another unit carries it` | |
| `a unit does not carry itself` | |
| `the model has no such piece` | |
| `a unit is carried on one of the model's first 127 pieces` | The engine keeps a carried unit's piece in seven bits. |
| `there is no such unit any more` | |
| `the game did not take it: a carried unit carries nothing, and a unit that carries is not carried` | The engine's own rule. |
| `this unit does not carry it` | `Detach` of a unit that is not on this one. |
| `it is an extension: RemoveExtension takes it off` | `Detach` of a unit on a [hardpoint](#hardpoints). |
| `the ground under it is not free` | The game sets a unit down only where it can stand. Over the transport itself it cannot, so hold the piece out to the side first. A pad cannot set its aircraft down at all. |
| `another machine decides for this unit` | On another player's machine. See [Network games](#network-games). |

- A refusal is not an error: the thread goes on. A value that is no unit or no piece is an error.
- `Attach` of a unit already carried moves it to the other piece.
- After `Detach` the unit is the game's to offer again. `Attach` refuses it until then.

## Building on the unit's pieces

A Lua unit can build several units at the same time, each on a piece of its model, and it can do so while it moves. The player queues units in its build menu as in a plant's, and the script says which piece takes each; or the script starts a build itself.

```lua
local script = TA.UnitScript{}
local pad1, pad2, pad3, pad4 = TA.Pieces("pad1", "pad2", "pad3", "pad4")

function script:ChooseBay(name)                 -- the next unit of the player's queue
	for _, pad in ipairs{ pad1, pad2, pad3, pad4 } do
		if self:PieceFree(pad) then return pad end
	end
end                                             -- nothing: it waits, and the game asks again

function script:BuildDone(job)                  -- the unit stands finished on its piece
	local x, _, z = self:Position()
	self:Release(job.unit, x + 80, z)
end
```

| Function or callback | Gives or does |
|---|---|
| `script:ChooseBay(name)` | The player's queue has a unit of that type next. Answer a piece, at once, or nothing to let it wait. |
| `script:BuildStarted(job)` | A unit was begun on a piece. |
| `script:BuildDone(job)` | It is finished. With this callback in the script, the unit stays on its piece until `Release`. |
| `script:BuildStopped(job)` | It was cancelled or destroyed. |
| `self:Build(name, piece) --> job`, or nothing and why | Starts a build without the queue. |
| `self:Jobs() --> list of jobs` | What is under construction now, 32 at most. |
| `self:Queue() --> list of { name = , count = }` | What the player has queued and no piece has taken yet, in its order. |
| `self:Release(unit [, x, z]) --> true`, or `false` and why | Sets a finished unit down where its piece holds it, or at a point within reach. An aircraft is let go in the air. |
| `self:PieceFree(piece) --> true or false` | Nothing is built or carried on it. |

A job is one table for the whole build: the one `Build` gave is the one the callbacks get and `self:Jobs()` lists.

| Of a job | |
|---|---|
| `job.unit`, `job.name`, `job.piece` | The [unit](#other-units) being built, its type's name, and the piece it is on. |
| `job:Progress()` | 0 to 1. Of a build that is over: how far it came. |
| `job:Speed(fraction)` | Gives the build that part of the unit's build speed from now on: 0 to 1, and 1 at the start. Another number is an error. |
| `job:Pause([yes])` | Stops the work for now; `job:Pause(false)` goes on. The frame keeps what it has. |
| `job:Cancel()` | Takes the frame away. The metal it took comes back, as for a plant's cancelled unit. |

`Speed`, `Pause` and `Cancel` give `true`, or `false` and why: `"the build is over"`.

**The unit file** makes a unit a builder with `Builder=1` and a `WorkerTime`. `self:Build` takes the types of the unit's build list: its `canbuild` lines in `gamedata\sidedata.tdf` and the entries of the `download\` files that name it. The player's queue takes whatever the unit's build menu shows.

### Speed and cost

- **Each build gets the unit's whole `WorkerTime`**, like a plant of its own: a unit takes `BuildTime / (WorkerTime / 30)` ticks, whether one is under way or four. `WorkerTime / 30` is cut down to a whole number, as the engine has it for a plant.
- **Four builds spend four times the metal and energy a second.** Each is charged by the engine's own build step, tick by tick, so a player short of metal or energy has every build slowed.
- A build is a unit under construction that the unit carries. It follows its piece as the unit moves and the script moves the piece.
- **Only units that move are built on a piece.** The engine never lets a building be carried.

### Help from other builders

- **A builder told to guard the unit helps with one of its builds**, as it would help a plant. Several guards spread over the builds under way. When that build is done the guard takes the next.
- **A builder told to repair a frame on one of the unit's pieces helps to build it.** With a mobile builder selected, the pointer over such a frame means the frame; with anything else selected it means the unit that carries it.
- A guard does not begin on a build the script has paused. `job:Pause` stops the unit's own work: a builder already at work on that frame goes on.
- The game sends a helper to a point just down the map from the frame, as for a plant's. It walks around the unit to get there.

### The player's queue

A unit whose script has `ChooseBay` keeps its own build queue. A left click on a button of its build menu adds a unit and a right click takes one away, five with Shift, and the buttons count what is queued and under construction, all as in a plant. A right click takes from the queue first and then cancels the newest build of that type. Move and stop orders leave the queue alone.

`ChooseBay` is asked for the first unit of the queue:

- when the player queues it, and when a build ends;
- again a second later, while the script answers with no piece;
- again half a second later, while the piece it gave still has a unit on it;
- at once when the script changes its build stance with `self:SetBuildStance`.

An answer that is no piece of the unit, or an error in `ChooseBay`, is logged, and the unit waits like one that got no piece. A type the game does not build on a piece (a building) is logged once and waits in the queue until the player takes it out.

**A building is switched on while it has something queued or under construction**, and off after: the game starts `Activate` and `Deactivate`, as for a plant. A unit that moves is left as the player set it. `StartBuilding(0, 0)` comes with the first build and `StopBuilding` after the last, on every machine.

**A plant's script ported from COB** needs one function more, and no `BuildDone`:

```lua
function script:ChooseBay(name)
	if self:BuildStance() then return pad end       -- the yard is open
end
```

The plant then builds through this queue: it waits for its yard as the engine's order does, starts the unit in the same tick, and the unit leaves the pad by itself when it is finished. `abtest.py` runs a vehicle plant and a shipyard written this way beside their COB twins and finds the same script calls in the same ticks. With more than one piece to answer, the same plant builds several units at once.

### Setting a unit down

A script with `BuildDone` decides when a finished unit leaves: it stays on its piece, carried, until `self:Release`. A script without `BuildDone` has each unit set down the moment it is finished, where its piece holds it, as a plant's.

`self:Release(unit)` sets the unit down where it is; `self:Release(unit, x, z)` at that point of the map, which must be within the unit file's `BuildDistance` of the unit, or 100 map pixels when that is less. The unit is put on the ground there, or on the water.

| `Release` refuses with | When |
|---|---|
| `this unit does not carry it` | |
| `it is not finished` | Cancel a build to be rid of its frame. |
| `the point is out of reach: over 160 map pixels from the unit` | |
| `the point is not on the map` | A place past one of the map's edges. |
| `it is an extension: RemoveExtension takes it off` | See [Hardpoints](#hardpoints). |
| `ARMFLASH cannot stand there`, `ARMFLASH cannot stand under its piece` | The unit can only be set down where it could move: a tank not on deep water, a boat not on land, nothing on a wreck, a building or another unit. |
| `another machine decides for this unit` | On another player's machine. See [Network games](#network-games). |

- **A unit that is refused stays on its piece.** The script can try another point, or wait until the unit has moved on.
- **A unit on a piece takes its squares of the map**, where its piece holds it. So a unit over its own carrier's hull cannot be set down under its piece, and of two units held close together only one can: give a point beside the carrier, or hold the piece out first.
- An aircraft is let go where it is and flies; with a point, it is put there first.
- What `self:Build` and a finished build leave on a piece is a carried unit like any other: `self:Carried()` lists it, and `self:Attach(unit, piece)` moves it to another piece.
- **A click on a unit that stands on the piece it was built on selects the unit that carries it**, whose build menu the player wants. The unit itself is selected once it is set down.

`self:Build` refuses with:

| Reason | When |
|---|---|
| `there is no such unit type` | |
| `ARMROY is not in the unit's build list` | |
| `ARMLLT does not move: the game carries no building` | |
| `the unit is no builder: its unit file has no Builder=1` | |
| `the piece is taken` | A build or a carried unit is on it. |
| `a unit is built on one of the model's first 127 pieces` | As for `Attach`. |
| `a unit builds 32 units at once at most` | |
| `the unit is not finished itself`, `a unit that is carried builds nothing on itself` | |
| `the game made no ARMPT: the player has no room for another unit` | The player's unit limit. |
| `this game builds nothing on a unit's pieces` | TADR could not put its calls in, because the game's code there is not the stock one. |
| `another machine decides for this unit` | On another player's machine. |

## Hardpoints

A hardpoint is a piece of a unit that takes an extension: another unit, built there and kept there. A turret, a radar, a generator. The extension is a unit type like any other, with its own unit file, model, weapons and script, so a hull with six turrets on it has six units' guns.

```lua
local script = TA.UnitScript{}
local mast = TA.Pieces("mast")
script.hardpoints = {
	turret1 = { "HULLGUN", "HULLAA" },          -- a piece's name = the types it takes
	turret2 = { "HULLGUN", "HULLAA" },
	mast    = "HULLRADAR",
}

function script:ExtensionBuilt(hardpoint, unit)
	if unit.name == "HULLRADAR" then self:Spin(mast, "y", 60) end
end

function script:ExtensionLost(hardpoint, name)
	if name == "HULLRADAR" then self:StopSpin(mast, "y") end
end

return script
```

| Function or callback | Gives or does |
|---|---|
| `script.hardpoints = { piece = "TYPE" or { "TYPE", ..., targetable = , healthBar = } }` | The unit's hardpoints, read once when the file loads. A hardpoint has its piece's name. The two settings are [below](#shot-at-by-itself). The table can also be given in `TA.UnitScript{ hardpoints = ... }`. |
| `script:ChooseHardpoint(name)` | The player's queue has an extension of that type next. Answer a hardpoint, at once, or nothing to let it wait. Without this callback: the first free hardpoint that takes the type, in the order of the model's pieces. |
| `script:ExtensionBuilt(hardpoint, unit)` | The extension on that hardpoint is finished. `BuildStarted` and `BuildDone` come for an extension too. |
| `script:ExtensionLost(hardpoint, name)` | A finished extension is gone: taken off, or destroyed. `name` is its type. |
| `self:Extension(hardpoint) --> unit`, or nothing | What is on a hardpoint, also while it is under construction. |
| `self:Extensions() --> { hardpoint = unit }` | All of them, by their hardpoints' names. |
| `self:BuildExtension(name, hardpoint) --> job`, or nothing and why | Starts one without the queue. The [job](#building-on-the-units-pieces) is a build's, with `job.hardpoint` beside `job.piece`. |
| `self:RemoveExtension(hardpoint) --> true`, or `false` and why | Takes it out of the game. |
| `self:SetExtension(hardpoint, { targetable = , healthBar = }) --> true`, or `false` and why | Changes a hardpoint's settings. See [Shot at by itself](#shot-at-by-itself). |
| `self:Host() --> unit, hardpoint` | In an extension's script: the unit it sits on, and the hardpoint's name. Nothing for a unit that stands free. |
| `script:Mounted(host, hardpoint)` | In an extension's script: it is finished and in place. |

- **A hardpoint is named or given as a piece**, wherever a function takes one: `self:Extension("turret1")` and `self:Extension(turret1)` are the same. Capitals do not matter. The callbacks get the name, as the model has it.
- **The unit file** makes the host a builder, as for [building on pieces](#building-on-the-units-pieces): `Builder=1` and a `WorkerTime`, and the extensions in its build list. An extension costs what its unit file says, takes its `BuildTime`, and each one under construction gets the host's whole `WorkerTime`.
- **An extension counts toward the player's unit limit.**
- **The player** finds the extensions in the host's build menu. A click on one queues it, and it is built on the hardpoint `ChooseHardpoint` gives, or on the first free one that takes it. While none is free it waits in the queue, and the game tries again every second. A type no hardpoint takes goes to [`ChooseBay`](#the-players-queue) when the script has one, and to the engine's own queue when it has not.
- A wrong answer from `ChooseHardpoint` (no hardpoint, or one that does not take the type) and an error in it are logged, and the extension waits.

### How an extension lives

- **It follows its piece and turns with it.** `self:Turn` of the hardpoint's piece turns the extension, and its own heading with it. It moves with the host.
- **It fights by itself.** Its weapons pick targets, aim and fire as any unit's do, with its own script's `Aim` and `Fire`, from where its piece holds it.
- **A host without an `Aim` of its own is as armed as its extensions.** Until a finished one has a weapon, the host's Attack button is grey, the pointer offers no attack and the unit takes no attack order. With the first gun it can attack, and with the last one gone it no longer can. The host's unit file still needs `canattack=1` and a `Weapon1`: the game gives a type without them no attack order at all. A host whose script has an `Aim` keeps its own say, guns or not.
- **The host's fire state and move state are its own.** A host told to hold its fire has extensions that hold theirs.
- **The host's script can steer a Lua extension's weapons.** `unit.weapons` of a finished extension is that extension's own `self.weapons`, and each [weapon](#what-a-weapon-offers) in it works from the host's script: `self:Extension("turret1").weapons[1]:SetTarget(enemy)`. An extension on a COB script has no `weapons` here.
- **It has no orders, and is not selected.** A click on it selects the host, and a box drawn over both takes the host alone.
- **Its ranges show with its host's.** With `+showranges` on and Shift held, the game draws the weapon ranges of a selected unit's finished extensions, each named after the extension. The game itself would not: an extension is never selected, and it draws no ranges at all for an aircraft. The game's big map does not show them.
- **It is in its host's shadow.** The shadow of a unit that moves has the shape of the unit and of the finished units on it. The game draws no shadow for a unit that moves and whose file says `Floater=1` or `canhover=1`, so neither for what it carries.
- **It is a part of its host, or a target of its own**, as its [hardpoint says](#shot-at-by-itself).
- **It dies with its host.** The host's `Killed` runs first, and still finds its extensions with `self:Extension`; then each extension's own `Killed` runs. The engine kills what a dying unit carries with 30,000 damage: an extension with more health than that comes down alive.
- **Host and extension talk through [messages](#sending)**, as any two units of a player: `self:Send(host, "ready")`.
- **The same type can stand free.** Built by a plant, it is an ordinary unit and `self:Host()` gives nothing.
- An extension builds nothing on itself, and no building is an extension: the engine carries no building, and what is carried carries nothing.

### Shot at by itself

```lua
script.hardpoints = {
	turret1 = { "HULLGUN", "HULLAA", targetable = true },
	mast    = { "HULLRADAR", healthBar = false },
}
```

| Setting | `true` | `false` |
|---|---|---|
| `targetable` | A shot that reaches the extension hurts the extension, and not its host. A blast hurts both, each by its own distance from it. | **The default.** The extension is a part of its host: the host takes the shot, and a blast hurts the host alone. |
| `healthBar` | **The default.** The game draws its health bar, as it does for any unit of the player's. | No bar. |

`self:SetExtension(hardpoint, settings) --> true, or false and why`

Changes the settings while the unit lives: `self:SetExtension("turret1", { targetable = false })`, for a turret that folds into its hull. A setting the table leaves out stays as it is.

- **The settings are the hardpoint's.** They hold for the next extension on it too, and `SetExtension` works on an empty hardpoint.
- **A targetable extension is one from the moment its frame is begun**, so it can be shot off before it is finished.
- **A shot fired at a targetable extension passes over its host** and is stopped by the extension. One fired at the host can still hit an extension that is in its way.
- **Destroyed by itself**, the extension runs its own `Killed`, the host gets `ExtensionLost`, and the hardpoint is free. It blows up as its unit file's `ExplodeAs` says, and that blast hurts the host as any other: give a turret a small one, or none.
- **A builder can repair a targetable extension**: with one selected, the pointer finds the hurt extension and not its host. For the enemy the pointer always finds it.
- **Enemies aim at extensions either way.** The game picks its targets among all units it sees, those a unit carries too. What the setting decides is who is hurt.
- **An extension takes no squares of the map**, so what drives by goes under a turret that stands out from its hull.
- `self:SetHealthBar` in the extension's own script changes the same bar. The later of the two calls counts.
- The settings are the same on every machine and are kept in a [saved game](#saved-games). `SetExtension` counts as one of the unit's ten [sends](#sending) a second.
- `SetExtension` refuses with `another machine decides for this unit` on another player's machine, and with `a unit sends ten times a second`. A name that is no hardpoint, a setting of another name and a value that is not `true` or `false` are errors.

### Taking one off

`self:RemoveExtension(hardpoint)` removes the unit from the game:

- **A finished extension** goes without a wreck or a blast, and nothing is given back. Its script's `Killed` does not run: the engine removes it as it removes a cancelled build. The host gets `ExtensionLost`.
- **One under construction** is a cancelled build: the metal it took comes back, the host gets `BuildStopped`, and no `ExtensionLost`.

`self:Release` and `self:Detach` refuse an extension: `"it is an extension: RemoveExtension takes it off"`.

| `BuildExtension` and `RemoveExtension` refuse with | When |
|---|---|
| `the hardpoint turret2 takes no HULLRADAR` | The type is not in that hardpoint's list. |
| `the piece is taken` | The hardpoint has an extension, a build or a carried unit on it. |
| any reason of [`self:Build`](#setting-a-unit-down) | An extension is begun as a build is. |
| `there is no extension on it` | |
| `another machine decides for this unit` | On another player's machine. See [Network games](#network-games). |

A name or a piece that is no hardpoint of the unit is an error, not a refusal: `"the unit's script names no such hardpoint in script.hardpoints"`.

**A file is refused** when `script.hardpoints` is no table, a key is no piece of the model or one past its first 127, a piece is named twice, a hardpoint has no type or more than 16, or the unit has more than 32 hardpoints.

## Drones

A **mothership** is a unit whose script names drone types. A unit of one of them that she builds on a piece of hers is a **drone** of hers from then on: a whole unit with its own health and weapons, which enemies aim at and destroy like any other, and which only her script gives orders.

```lua
local script = TA.UnitScript{}
script.drones = { "HULLBUG", range = 600 }
script.repairPads = { deck = "drones" }
local deck = TA.Pieces("deck")

function script:Create()
	while self:BuildLeft() > 0 do TA.Sleep(0.5) end
	self:Build("HULLBUG", deck)
end

function script:BuildDone(job)                      -- it stays on its piece until it is told something
	job.unit:Guard(self)
end

function script:DroneIdle(drone)                    -- it has nothing left to do
	if drone.health < drone.maxHealth / 2 then drone:Repair() else drone:Dock(deck) end
end

function script:DroneLost(drone, name)
	self:Build(name, deck)
end

return script
```

| In the script | What it says |
|---|---|
| `script.drones = { "TYPE", ..., range = , orphans = }` | The drone types, 1 to 16, read once when the file loads. |
| `range` | How far from her place on the map her drones go, 1 to 65535 map pixels. Without it, a drone goes as far as its own longest weapon reaches. |
| `orphans` | What becomes of the drones that are out when she is gone: `"die"`, **the default**, or `"stay"`: they become ordinary units of the player's. |
| `script.repairPads = { piece = "drones", "aircraft" or "both" }` | Which pieces repair whom. See [Repair pads](#repair-pads). |

**The unit file** makes her a builder, as for [building on pieces](#building-on-the-units-pieces). A drone costs what its unit file says, and it counts toward the player's unit limit.

### Orders for a drone

Each gives `true`, or `false` and why. A new order takes the place of the last one, and a docked drone leaves its piece for it.

| Order | What the drone does |
|---|---|
| `drone:GoTo(x, z)` | Goes there. |
| `drone:Attack(unit)`, `drone:Attack(x, z)` | Attacks a unit it can see, or the ground at a point. |
| `drone:Guard(unit)` | Stays with a unit that is no enemy, its mothership too, and defends it. |
| `drone:Patrol({ {x, z}, ... })` | Goes round 1 to 16 points without end. With one point: between it and where the drone is. |
| `drone:Halt()` | Stops, and has nothing to do. |
| `drone:Dock(piece)` | Comes back onto a free piece, also while she moves. The piece is kept for it meanwhile. |
| `drone:Repair()` | Goes to a repair pad for drones; while none is free it waits in line, near her. |
| `drone:Reclaim()`, `drone:Reclaim(false)` | Takes a docked drone apart, in the time an engine's builder with her `WorkerTime` takes, and gives its metal back. `false` stops that; the drone lives on with the health it has left. |

| It tells | What |
|---|---|
| `self:Drones() --> { unit, ... }`, `self:Drones(name)` | Her drones, all or of one type. One under construction is among them. |
| `drone:Layer() --> "air"`, `"ground"` or `"carried"` | Where a drone of hers is. |
| `drone:Order() --> { kind, x, z, target }`, or nothing | What a drone of hers does, as [`self:Order`](#sending-the-unit). |
| `self:Mothership() --> unit`, or nothing | In a drone's own script: its mothership. |
| `script:DroneIdle(drone)` | It has done what it was told, or can no longer: its target is gone or out of reach. A patrol and a guard have no end. |
| `script:DroneDocked(drone, piece)` | It is back on a piece of hers. A new drone gets [`BuildDone`](#building-on-the-units-pieces) instead. |
| `script:DroneRepaired(drone, piece)` | It is whole again, on a pad. |
| `script:DroneLost(drone, name)` | It is gone: destroyed, captured or given away. `name` is its type. One she reclaimed was not lost, and gets no call. |

- **`self:Attack`, `self:Guard` and `self:Patrol`** give the unit itself the same three orders.
- **The player cannot reach a drone.** The pointer passes through it to what is under it, and no click, box, group or select-all takes it. The enemy's pointer finds it.
- **Her fire state and move state are her drones' too.** Told to hold her fire, she has drones that hold theirs.
- **No drone goes to an air base by itself.** The game sends a damaged aircraft on a patrol or an attack to any pad of its player's; a drone is mended where its mothership says.
- **She may be an aircraft, and her drones may be ground units.** Those are set down beside her, where they can stand.

### The area

A drone stays within `range` of its mothership. At the edge it turns back.

- **It may pass the edge a little**: by the way it needs to turn, or when she moves off. Then it comes back inside before it does anything else, and goes on with its order.
- **An order to a place outside is refused**: `"out of the drones' range"`. Attack takes a target as far outside as the drone's weapon reaches, because the drone need not go there.
- **When she moves**, an order whose place is no longer inside is over, and `DroneIdle` comes. A patrol goes on between the points that are still inside. A guard waits at the edge until what it guards is back.
- **With `+showranges` on and Shift held**, a selected mothership shows her area, and the weapon ranges of her drones that are out.

### Repair pads

`script.repairPads` names pieces: `"drones"` for her drones, `"aircraft"` for the player's damaged aircraft, `"both"`.

- **A docked drone on a pad for drones is repaired at once**, with no order, at the speed of her `WorkerTime` and for the energy the game takes for a repair. A piece that is no pad for drones repairs none, also on a unit with `IsAirBase=1`.
- **`drone:Repair()` waits its turn**: the first in line gets the first pad that is free. A drone that sits on a pad, whole and with nothing to do, makes room.
- **Pads for aircraft** are what `script:LandingPads` answers when the script has none of its own. The unit file still needs `IsAirBase=1`.

### When she is gone

| What happens to her | Drones on her pieces | Drones that are out |
|---|---|---|
| She is destroyed | They die with her. | `"die"`: they are destroyed. `"stay"`: they live on, and the player can select them. |
| She is captured or given away | They are no one's drones any more. | They stay with their player, as ordinary units. |
| [`self:Become`](#one-unit-two-types) | They are the new unit's drones when its script names their type. | The same. |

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

A point off the map, a patrol of no points or of more than 16, and a piece that does not come from `TA.Pieces` are errors.

## A menu for the unit

A script gives values to a menu that a mod's widget draws for the unit while it is selected, and is told what the player did there.

`self:SetMenu(name, value) --> true`, or `false` and why

Sets one: `value` is `true`, `false`, a number or a text of up to 32 bytes; nothing takes the value away. A name has 1 to 31 bytes, and a unit has 64 values: `"a unit's menu has 64 values"`.

`script:Menu(name, value)`

The player did something: `value` is `true`, `false`, a number or a text. The script decides what it means, and sets the value the menu is to show.

```lua
function script:Create()
	self:SetMenu("rebuild", true)
end

function script:Menu(name, value)
	if name == "rebuild" then
		self.rebuild = value
		self:SetMenu("rebuild", value)
	end
end
```

- The values are for the machine that owns the unit: a menu shows for no other player.
- **Check what comes.** The widget is another file, and it can send any name and value.

## Movement

The game moves a unit: it finds the way, turns the unit, and stops it at what is in the way. A script takes part in three ways. It limits the unit, it steers it along the game's path, and it sends it somewhere. All of this is for the owner's machine: on another machine each function gives `false, "another machine decides for this unit"`.

### Limits

| Function | Does |
|---|---|
| `self:SetSpeedLimit(part)` | Holds the unit's speed to a part of the unit file's `MaxVelocity`: 0 to 1, and anything else is an error. With 0 the unit stays where it is and its order waits. |
| `self:SetTurnLimit(part)` | The same for its `TurnRate`. |
| `self:SetAltitude(height)` | An aircraft flies at this height, in map pixels, in place of the unit file's `cruisealt`. A height over `cruisealt` is `cruisealt`. Below 0 or over 10,000 is an error. |

- Each gives `true`, or `false` and why. Called with nothing it lifts the limit: `self:SetSpeedLimit()`.
- A limit holds until the script changes it, and a [saved game](#saved-games) keeps it.
- **A limit of 1 is no limit**: the unit moves as its unit file says, to the last digit.
- An aircraft's speed limit holds its acceleration by the same part, so that it comes to the lower speed within a second.
- An aircraft's height counts from the highest ground around it, as `cruisealt` does. It changes height at 30 map pixels a second.
- A type whose unit file has no `canmove` is refused: `ARMRAD does not move`. `SetAltitude` on a unit that does not fly: `ARMFAV is no aircraft`.

```lua
function script:Deploy()
	self:SetSpeedLimit(0.3)         -- a walker that slows while its guns are out
	self:Turn(guns, "x", -40, 60)
end
```

### Steering

`script:Steer(goal) --> heading, speed`

The game asks at every tick a unit of the ground or the water moves along its path, about 30 times a second, and the script answers at once: it cannot sleep or wait here. An aircraft is not asked.

| `goal` | |
|---|---|
| `goal.x`, `goal.z` | The next point of the game's path, in map pixels. |
| `goal.last` | `true` when that point is the end of the path. |
| `goal.heading` | The heading the game would take, in degrees, as `self:Heading()` counts. |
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
| `self:Halt()` | Ends the script's own `GoTo` or `TakeOff`. The player's orders are not touched. |
| `self:Land()` | An aircraft sets down where it is, or as near as it finds room. It takes the place of the unit's orders, as the player's stop does. |
| `self:TakeOff()` | A landed aircraft lifts off and stays over its place. |

Each gives `true` when the game took it, or `false` and why: `the unit is not finished itself`, `a unit that is carried goes nowhere by itself`, `ARMRAD does not move`, `the point is not on the map`, `ARMFAV is no aircraft`, `the unit has landed`, `the unit is in the air`.

- The game carries it out at the end of the unit's tick. Of several asked for in one tick, the last one counts.
- `true` says the order is given, not that the unit has arrived. Watch `self:Position()`, `self:Layer()`, or [`script:OrderChanged`](#what-the-game-calls).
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

A landed aircraft does not move, on land or on water. To sail, it becomes a ship.

### One unit, two types

`self:Become(name, ...) --> unit`, or nothing and why

A finished unit of the type `name` is made where the unit stands and takes over from it; the old unit leaves the game without a wreck. The values after the name go to the new unit's `script:Became(old, ...)`, as a [message's](#sending) do: up to 8, of the kinds a message carries.

The new unit has the old one's place and heading, its health in proportion, its kills, its standing orders, and the player's selection. It takes over:

- **what the old unit carried**, each on the piece of the same name in the new model, hidden or shown as it was. The new script gets `Landed` for each aircraft among them;
- **its builds**, which go on, and the player's queue, as far as the new script has a `ChooseBay` or a hardpoint for it: what it has neither for leaves the queue. A build under way is in the new unit's `self:Jobs()`, and its `BuildDone` comes to the new script;
- **its extensions**, where the new type's script names a [hardpoint](#hardpoints) on the piece of the same name. The new script gets `ExtensionBuilt` for each and the extension's own script `Mounted` again, with its new host; the old script gets no `ExtensionLost`. On a piece the new script names no hardpoint for, an extension is carried as a passenger is;
- the list of what it has built.

It does not take over the old unit's orders, its limits or its script's `self`: hand on what matters as values.

| `Become` refuses with | When |
|---|---|
| `there is no such unit type` | |
| `the unit is not finished itself`, `a unit that is carried stays what it is` | |
| `the unit is paralysed` | Try again when it is not. |
| `the unit is in the air: it becomes another on the ground or the water` | Land first. |
| `ARMTSHIP has no piece arm3 among its first 127, for what the unit carries there` | The new model needs a piece of that name. |
| `ARMTSHIP runs no Lua script: it cannot take what the unit carries` | Or `what the unit builds`. A type with a COB script takes over a unit that carries and builds nothing. |
| `the game made no ARMTSHIP: the player has no room for another unit` | For a moment both units are in the game. |
| `another unit has taken its place already` | |
| `the unit is its player's commander: the game would take it for dead` | The game ends for a player whose commander leaves it, whatever took its place. |
| `a unit is being made in another's place just now` | In the `Create` of a unit that `Become` is making. Do it in `Became`, and begin builds there too: `self:Build` and `self:BuildExtension` are refused as well. |
| `a unit that carries more than 64 units stays what it is` | |
| `the values are too long to send: 200 bytes in all` | |
| `another machine decides for this unit` | On another player's machine. See [Network games](#network-games). |

A carrier that flies and sails is an aircraft type and a ship type with one model:

```lua
-- scripts/CARRIER.lua, the aircraft
function script:SetDown()
	self:Land()
	while self:Flying() do TA.Sleep(0.1) end
	self:Become("CARRIERS", "from the air")     -- the ship takes its place, with the builds on its pads
end

-- scripts/CARRIERS.lua, the ship
function script:LiftOff()
	self:Become("CARRIER")
end

-- scripts/CARRIER.lua again
function script:Became(old)
	self:TakeOff()
end
```

In a [saved game](#saved-games) the new unit is a unit like any other. In a network game this has been tried only as far as the message that tells the other machines.

## Messages and shared values

A unit can tell other units of its player something, and a player's units share a set of named values. A message reaches the units alive now. A shared value is also there for the units built later, which is what an upgrade for all of a player's units needs.

### Finding units

`self:Units(filter) --> list of units`

The units of the unit's player that pass the filter, as [unit values](#other-units): those with a Lua script and those without. `self:Units()` and `self:Units{}` list them all.

| Filter field | Passes |
|---|---|
| `name = "ARMPW"` | Units of that type. |
| `category = "KBOT"` | Units whose unit file has that word in its `Category`. |
| `near = 300` | Units within that distance of this one, in map pixels, 0 to 65535. |
| `builtBy = self` | Units this unit built on its pieces, set down since or not. It takes the unit's own `self` and nothing else. |

Fields combine: `{ category = "KBOT", near = 300 }`. Any other field is an error.

### Sending

`self:Send(to, name, ...) --> true, or false and why`

`self:Tell(name, ...) --> true, or false and why`

`Tell` is `Send` to the unit itself: from the copy on its owner's machine to every machine's copy.

| `to` | Reaches |
|---|---|
| a unit value, or `self` | That unit. |
| a list the game gave: `self:Units(...)`, `self:Carried()` | Each unit in it. An empty list reaches no one, and one of more than 32 units is an error: a filter reaches more. |
| a filter | Every unit of the player that passes it, where the message arrives: each machine works the filter out itself. `{}` is every unit of the player. |

`script:Message(name, from, ...)`

What a unit that was sent to is called with: the name, the sender as a unit value, and the values. It runs as a thread of the receiver, at the receiver's next tick, on every machine, so it can wait.

- **A name** of 1 to 31 bytes, and **up to 8 values**: `nil`, `true`, `false`, numbers, texts of up to 32 bytes, unit values and pieces. A whole number arrives as it was; any other as Lua's own number. A piece arrives as the receiver's piece of the same number, so it is meant for units of one model. A table is an error, but for the unit's own `self`, which goes as the unit.
- **200 bytes a message**, with its name, its values and whom it is for. A longer one is refused: `false` and why.
- **10 a second** for each unit, `Tell`, `Send` and `SetShared` together. The eleventh is refused: `a unit sends ten times a second`.
- **Own player only.** A message never reaches a unit of another player, and a unit that changed hands is no longer reached by its old player's.
- **Only from the owner's machine.** On another machine's copy of a unit, `Send` and `Tell` send nothing and give `false, "another machine decides for this unit"`: so nothing arrives twice. Test `self.mine` where a script sends from a callback that runs everywhere.
- **No answer comes back.** The receiver has `from` and can send its own message.
- A unit that is gone is skipped. A unit with no Lua script hears nothing. A receiver with 64 threads loses the message, and the log says so.
- A send to a list or a filter is one message between machines, however many units hear it.

```lua
function script:Activate()
	if self.mine then self:Send({ name = "ARMFIG", near = 600 }, "scramble", self) end
end

function script:Message(name, from, carrier)
	if name == "scramble" then self:Start(self.TakeOffFrom, carrier) end
end
```

### Shared values

| Function or callback | Gives or does |
|---|---|
| `self:Shared(name) --> value, or nothing` | A value of the unit's player, as this machine has it now. |
| `self:SetShared(name, value) --> true, or false and why` | Sets it for every unit of the player, on every machine. `nil`, or no value, takes the name away. |
| `script:SharedChanged(name, value)` | Called for every unit of the player with a script, on every machine, as a thread at the unit's next tick. Not called when the value set is the one it had. |

- A value is `true`, `false`, a number or a text of up to 32 bytes. A name has 1 to 31 bytes, and a player has up to 256 names. One more is refused: `a player has 256 shared values`.
- `SetShared` works on the machine of the unit's owner, as `Send` does, and counts in its 10 a second.
- `SharedChanged` is given the value as it was set. `self:Shared` reads what the machine has when it is asked: where a value is set and set again within a tick, the handlers on the owner's machine read the last one, and those on another machine may still read the first.
- A unit made later reads the values with `self:Shared`: it is not called for what was set before it was made.
- A [saved game](#saved-games) keeps them.

## Network games

TA's machines do not compute the same game side by side. Each one decides for the units of its own player and tells the others what happened. A Lua script therefore runs on every machine, for every copy of its unit, and has one rule to keep: **decide on the owner's machine, show on all**.

| | On the owner's machine | On every other machine |
|---|---|---|
| `Create`, the script's threads, the animation, `Fire`, `Rock`, hits, `Activate`, `StartMoving` | run | run, at the copy's own ticks |
| `Aim`, `StartBuilding`, `StopBuilding`, `BeginTransport` | run when the game decides | run when the owner's message arrives |
| Targets, shots, damage, builds, movement, death | decided | applied from what the owner sent |
| `self:Send`, `self:Tell`, `self:SetShared`, `self:Attach`, `self:Detach`, `weapon:SetTarget`, `weapon:ClearTarget` | work | do nothing: `false, "another machine decides for this unit"` |
| `self:Build`, `job:Speed`, `job:Pause`, `job:Cancel`, `self:Release` | work | do nothing, with the same reason; `self:Build` gives nothing and the reason |
| `self:BuildExtension`, `self:RemoveExtension` | work | do nothing, with the same reason |
| `self:SetExtension` | works, and tells the others | does nothing, with the same reason |
| `self:SetSpeedLimit`, `self:SetTurnLimit`, `self:SetAltitude`, `self:GoTo`, `self:Halt`, `self:Land`, `self:TakeOff` | work | do nothing, with the same reason |
| `self:SetHealthBar` | works | works: it changes the drawing on that machine only |
| `self:Become` | works, and tells the others | gives nothing and the same reason |
| `Became` | run | run when the owner's message arrives |
| `Steer`, `OrderChanged` | asked, called | never |
| `ChooseTarget`, `CanFire`, `ChooseBay`, `ChooseHardpoint`, `CallIn` | asked | never asked |
| `ExtensionBuilt`, `ExtensionLost`, `Mounted`, `self:Extension`, `self:Extensions`, `self:Host` | tell what is on the hardpoints | tell the same, from what the owner's machine sent |
| `BuildStarted`, `BuildDone`, `BuildStopped`, `self:Jobs`, `job:Progress`, `self:Units{ builtBy = self }` | tell what the unit builds | tell the same, from what the owner's machine sent |
| `self:Queue` | the player's queue | empty: the queue is not sent |
| `self:SetOn`, `self:SetArmored`, `self:Set` of the same two | work, and the game tells the others | do nothing |
| `self:BuildStance`, `self:SetBusy`, `self:SetYardOpen`, `self:BuggerOff` | work on this machine alone | work on this machine alone |

- `self.mine` tells a script which side it is on.
- The last row is the engine's: no message of the game carries those four, so every copy's script sets them for itself, as every copy's COB script does.
- A copy's clock is its own. The two machines' copies of a unit do the same things in the same order, a few ticks apart, and `TA.Random` draws other numbers on each. What must be the same everywhere goes through `self:Tell`.
- A type with no `.cob` works as any other: the copy on another machine is started by the name the owner's machine sends.

**Archives only.** In a network game a unit's Lua file, and every file it includes, is read from the mod's archives and never from a loose file. A loose `scripts\NAME.lua` beside an archived one is not read; one with no archived twin leaves the type on its COB script.

**The Lua files are part of the game's unit check.** When players meet in the battle room, the game compares every unit type's files between them and leaves out of the game, for everyone, a type that differs. With Lua unit scripts on:

- a type's own `scripts\NAME.lua` counts for that type: where it differs on one machine, that type is left out for all;
- every other `.lua` file the archives hold under `scripts\`, in any folder down to four deep, counts for every type that has a Lua script: where one of them differs, all those types are left out, and the types with a `.cob` alone stay.

The game says nothing when it leaves a type out. So do the players' builds: a player whose TADR has the switch off, or an older one, counts no Lua file, and every type with a Lua script is left out of a game with that player.

**`+units reload` is for single-player games.** A network game refuses it: one machine alone would start its units' scripts again. Script errors go to the log there, not to the chat.

**Recordings.** A recording is played as a network game in which no unit is this machine's, with the messages and shared values that were sent in the game. The viewer needs the script files and the build the game had. This has not been tested yet: see [What this version does not do](#what-this-version-does-not-do).

## Units of measure

| What | Unit |
|---|---|
| Angles | degrees |
| Turn speeds | degrees a second |
| Times | seconds of game time |
| `Move`'s distances, `PieceOffset`, and `BeginTransport`'s height | a script's unit of length: what a `.bos` writes as `[1]`, which is 2.5 map pixels |
| `Move`'s speeds | script units a second |
| `PiecePosition`, `Position`, `Order`'s point, `Drop`'s place, `TA.GroundHeight`, `TA.WaterLevel` | map pixels, as unit positions and weapon ranges are |
| `Velocity`, a type's `speed`, and `Steer`'s speeds | map pixels a second |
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
| `sleep 250;` | `TA.Sleep(0.25)` |
| `start-script Smoke();` | `self:Start(self.Smoke)` |
| `call-script Recoil();` | `self:Call(self.Recoil)`, or `self:Recoil()` where the tick does not matter |
| `signal SIG_AIM; set-signal-mask SIG_AIM;` | `self:Restart("aim")` |
| `set-signal-mask 0;` | `self:Unlisten()` |
| `set-signal-mask SIG_MOVE;` where the script already has a mask | `self:Unlisten()` then `self:Listen("move")` |
| `emit-sfx 257 from flare;` | `self:Emit(flare, "smoke")` |
| `get HEALTH` (0 to 100) | `self:Health()` (0 to 1) |
| `get BUILD_PERCENT_LEFT` (100 to 0) | `self:BuildLeft()` (1 to 0) |
| `set ACTIVATION to 1;` | `self:SetOn(true)` |
| `set INBUILDSTANCE to 1;` | `self:SetBuildStance(true)` |
| `set BUSY to 1;`, `set ARMORED to 1;` | `self:SetBusy(true)`, `self:SetArmored(true)` |
| `set YARD_OPEN to 1;`, `set BUGGER_OFF to 1;` | `self:SetYardOpen(true)`, `self:SetBuggerOff(true)` |
| `get STANDINGFIREORDERS` (0, 1, 2) | `self:FireState()` (`"hold"`, `"return"`, `"atwill"`) |
| `get PIECE_XZ(piece)`, `get PIECE_Y(piece)` | `self:PiecePosition(piece)` |
| `get UNIT_XZ(unitid)`, `get UNIT_Y(unitid)` | `unit:Position()` |
| `get GROUND_HEIGHT(xz)` | `TA.GroundHeight(x, z)` |
| `get ATAN(dx, dz)`, `get HYPOT(dx, dz)` | `TA.Angle(dx, dz)`, `TA.Distance(dx, dz)` |
| any other `get` or `set` | `self:Get(id, ...)`, `self:Set(id, value)` |
| `attach-unit unitid to link;` | `self:Attach(unit, link)` |
| `attach-unit unitid to 0 - 1;` | `self:Attach(unit, link, true)` |
| `drop-unit unitid;` | `self:Detach(unit)` |
| `TransportDrop(unitid, position)` | `script:Drop(unit, x, z)` |
| `rand(1, 6)` | `TA.Random(1, 6)` |
| a static variable | a field of `self` |

A port that uses `self:Call` for each `call-script` and keeps each `sleep` does at every tick what its `.cob` does. Sleeps count the same way: `sleep 30;` and `TA.Sleep(0.03)` are both less than one tick, and both wait for the unit's next turn.

Six things behave differently:

- **`self:Signal` never ends its caller.** COB's `signal` also ends the script that sent it when its own mask matches. Write `return` after the `Signal` where a script relies on that.
- **An explosion at a piece the model lacks is not made.** COB still makes one that has `BITMAPONLY`, at the unit's own place. It matters only for a `.cob` that names more pieces than its model has.
- **`self:Attach` takes only a unit the game gave this one to carry.** COB's `attach-unit` takes any unit of the map by its number.
- **`unit:Position()` gives nothing for a unit the owner does not see.** COB's `UNIT_XZ` tells where any unit is. `self:Get(9, unit)` is COB's, for a port.
- **`self:SetYardOpen` does nothing on a type with no yard map.** COB's `set YARD_OPEN` crashes the game there.
- **A script without `Killed` leaves the first wreck.**

## Saved games

A saved game keeps each unit's `self`. When the game is loaded:

1. Each unit's script starts again at `Create`, on a new `self` with the five fields it starts with. Threads are not kept: whatever ran when the game was saved is gone.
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
| **Never kept** | `self.id`, `self.name`, `self.mine` and `self.info`: the game says them anew |

- `self.weapons` is kept, with what the script put in each weapon's table. A target set with `weapon:SetTarget` is not: set it again in `Loaded`.
- A table held in two places is one table after the load, and `self` inside itself is `self`.
- A piece the model no longer has comes back as `nil`.
- A unit value comes back as the unit of the same number. A saved game keeps every unit's number.
- **256 KB a unit.** A table that takes more in the save is not kept at all, and the log says so.
- **Tables 48 deep.** A table further down is left out, and the log says so.
- A unit whose table was not kept still gets `Loaded`, with what `Create` set.
- **Each player's [shared values](#shared-values) are kept**, also while none of the player's units runs a Lua script, and are back before any `Loaded` runs. No `SharedChanged` is called for them.
- **What a unit [builds on its pieces](#building-on-the-units-pieces) is kept**: each build with its speed and whether it is paused, the player's queue, and which units it has built. `BuildStarted` comes again for each build under way. A job the script put in `self` comes back as a plain table without its functions: take the jobs from `self:Jobs()` in `Loaded`.
- **The [limits](#limits) a script set are in force again**: speed, turn and altitude.
- **What `self:GoTo` or `self:TakeOff` began goes on**, and `self:Halt` still ends it.
- **Aircraft on the unit** are not told of again: no `Landed` comes for one that was there.
- **Extensions are on their [hardpoints](#hardpoints) again**, and no `ExtensionBuilt` or `Mounted` comes for them a second time. A script reads them in `Loaded`, with `self:Extensions()` or `self:Host()`. What `self:SetExtension` changed is in force, as long as the script has as many hardpoints as when the game was saved.

The engine puts a loaded unit's pieces back as the save had them, after `Create` has started. So what `Create` does to a piece before its first wait is replaced, and what it does after one stays. A timed move that was under way does not go on: its piece stays where the save had it.

## Errors, limits and reloading

A script's mistake does not stop the game, and a script cannot hold it for long.

| What goes wrong | What happens |
|---|---|
| The file does not compile, or fails while loading | Logged. Units of the type run their COB script, or stand still when the type has no `.cob`. |
| An error in a callback or a thread | Logged with its line. That thread ends; the unit's other threads go on. |
| A call that runs 1,000,000 Lua instructions without waiting | Ended as an error: "ran too long without waiting and was stopped". |
| A call that stays inside that count and still takes over a second, with instructions that each work on megabytes | Ended with the same error, and the script is switched off: its units stand as they are and are asked nothing more, and new units of the type run their COB script. `+units reload` switches it on again. |
| One text or one table over 8 MB (a text of 8 million bytes, a table of 524,288 values in a row or 262,144 keys) | An error: "not enough memory". |
| The same error again | Counted, not logged again. `+units errors` shows each with its count. |
| 100 errors of one unit type in a game | Logged once more as broken. After that only the errors already seen are counted; new ones are not logged. |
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
| Lines `print` and `TA.Log` write in one call | 200 |
| Files that include one another | 16 deep |
| Units `self:Carried` lists | 64 |
| Builds of one unit at once, and types in its queue | 32 each; 9,999 units of a type |
| The piece a unit is built on | one of the model's first 127 |
| Hardpoints of one unit type, and types one hardpoint takes | 32, and 16 |
| Weapons of one unit | 16, with `EXTRA_WEAPONS_ENABLE`; 3 without |
| Units `self:Enemies` lists, and targets `ChooseTarget` is given | 64, the nearest |
| Aircraft on one unit that `Landed` and `TookOff` tell of | 16 |
| Aircraft `CallIn` is asked about in one second | 16, the nearest |
| Lua memory of all unit scripts together | 128 MB. Past it: "not enough memory" |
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

After a reload, each living unit of the type:

- with a `script:Reload`: keeps `self` and its pieces as they are. Its threads are ended and `Reload` is called.
- without one: has its pieces put back as the model has them, gets a `self` with only the five fields it starts with, and starts at `Create`.

In both cases the [limits](#limits) the script set, a hidden [health bar](#the-health-bar) and the player's [shared values](#shared-values) stay as they were.

A file that does not compile changes nothing: the units go on with what they had. A unit that ran its COB script because the file was broken passes to Lua once the file is corrected and reloaded.

## What Lua has

The standard `string`, `table` and `math` libraries, LuaJIT's `bit`, and the basic functions. `print` writes to the log.

Not there: `io`, `os`, `debug`, `ffi`, `jit`, `package`, `require`, `dofile`, `loadfile`, `load`, `loadstring`, `module`, `collectgarbage`, `string.dump`. A script reads other files only through `TA.Include`, and only under `scripts/`.

Three things differ from plain Lua:

- `TA.Sleep`, `self:WaitTurn`, `self:WaitMove` and `self:Call` cannot be called inside a function that `string.gsub`, `table.sort` or the like calls. It is an error there.
- `xpcall` calls its handler after the error is caught, not at the place it was raised. With no `debug` library a script cannot tell the difference.
- `coroutine.resume` refuses a unit's own threads. Coroutines a script makes for itself work as usual, but cannot sleep.

Matching a pattern counts too: each step `string.find`, `string.match`, `string.gmatch` or `string.gsub` takes counts as one instruction, so a pattern that backtracks without end is stopped like a loop that never ends. An ordinary pattern on a short text takes a few dozen steps. So does sorting: each comparison `table.sort` makes counts as six instructions, which leaves room for a table of about ten thousand in one call.

The count is the same on every machine, and the second is not. The second is only reached by a script that makes instructions slow on purpose, or by accident with texts of megabytes.

All unit scripts share one Lua state, but each file has its own globals: a global set in one file is not seen in another.

## For TADR's developers

- The host is plain C in [`src/units/host.c`](../src/units/host.c), with its interface to the game in `host.h`. `src/DDraw/LuaUnits.cpp` binds it to the engine, and `CobInterpreter.cpp` hands a unit to it when its type has a Lua file. `CobInterpreter.cpp` also makes the script of a type that has no `.cob`, and keeps a unit's table in a saved game (an item `LuaSelfNNNN` a unit, and one `LuaSharNNNN` a player with what its units share, beside the player's first unit).
- **A type's file is found where the engine loads the type's script, and run once every type is read** (`0x42D926`): the engine reads the types one after the other by name, so `TA.UnitInfo` would know nothing of the later ones before.
- The guards on what a script may do (memory, the count of instructions, the second, depth, lines written, the libraries it gets) are not the host's own: they are in [`src/lua/core.c`](../src/lua/core.c), which the [widgets](lua-widgets.md) run on too, so that a guard added for one is there for the other. It is in the build when either `LUA_UNIT_SCRIPTS_ENABLE` or `LUA_WIDGETS_ENABLE` is 1.
- What a script is told of players, units and unit types is shared the same way: the tables are made in [`src/lua/facts.c`](../src/lua/facts.c) and filled from the game in `src/DDraw/LuaFacts.cpp`, under one set of names and one set of rules about what a player may see.
- The host is tested without the game by `python3 src/units/test/host_test.py`.
- **`src/units/test/ingame/abtest.py` tests it in a running game**: it makes pairs of unit types from stock units, one on a `.cob` and one on the same script in Lua, and compares what the engine saw of each, tick by tick. The scripts are small ones it writes both ways, and the stock units' own, read back from their `.cob` and written in Lua. It also runs Lua check files, the reload steps, a saved game and a network game. Run it after every change to the host. Its [README](../src/units/test/ingame/README.md) says how.
- **In a network game** a message or a shared value goes between machines in the engine's chat message, as TADR's other additions do (`ChatHijackId::LuaUnitMessage`, up to four packets a message), and is taken only from the machine that owns the sending unit. The Lua files enter the engine's unit check at `0x42A816`, where it stores a type's value. A script the engine starts by its number in the `.cob`, which a type with a Lua script alone has not, gets a number past the `.cob`'s own (`NameToIndex` in `CobInterpreter.cpp`), so the engine's own message starts it on the other machines.
- **A script's say over its weapons** is two calls out of the engine's aim loop and one at its target setter (`LuaUnits::MayFire`, `LuaUnits::Target`). `CanFire` is asked at `0x49E419`, where a slot has passed every test and is about to be fired, and from `ExtraWeapons.cpp`'s own loop for a unit with more than three weapons. `ChooseTarget` and a target the script set stand at the setter `0x48A060`, which every order and the weapon scan go through: `ExtraWeapons.cpp`'s wrapper asks when that module is installed, and a hook of `LuaUnits.cpp`'s own when it is not. A slot the script leaves empty is given back to the weapon scan, because an order that holds a slot (a tower's standing guard does) waits for its own target and would never fill it again. The engine map has the sites in `weapons.md`.
- **Building on pieces** is TADR's own queue and the engine's own functions: `LuaUnits.cpp` keeps each unit's builds and queue, and every tick, on the owner's machine, does for each build what the factory's order `0x402640` does for its one: makes the unit, puts it on the piece, gives it `GETBUILT`, and calls the build step `0x41BA60`, which charges, raises and finishes it and sends the other machines what they need. Five calls of the engine are pointed at this module, each checked against the stock bytes first: the finish's detach at `0x41B9A1` (a unit stays on its piece), the build menu's click at `0x41AC3C` and its two counts at `0x419A14` and `0x419A39` (the queue), and the pointer's unit at `0x499278` (a click finds the carrier). With one of the first four not stock, nothing is built on pieces and the log says so. The engine map has the order and the step in [orders.md](engine-map/orders.md).
- **A hardpoint** is a build on a piece that is never set down, and two things more. The engine keeps a carried unit from fighting by its BeCarried order alone, whose first step takes the unit's weapon slots off the target scan (`0x4898B0`); its aim function runs for a carried unit like any other (`0x48ADDA`). So `LuaUnits.cpp` gives a finished extension's slots back each tick (`0x489800`) and copies the host's move and fire states to it, on the owner's machine; nothing of TADR's aims or fires. `RemoveExtension` deals a finished extension the damage a plant deals a cancelled frame (30,000 of kind 9). See `docs/engine-map/cob.md`.
- **What hits an extension** is `src/DDraw/LuaExtensions.cpp`'s. The engine finds what a shot or a blast hits by the map's squares, and a carried unit takes the free ones under it, so by itself it hurts an extension only where that one stands out from its host. An extension therefore takes no squares (the stamp, at `0x47CD31`), and each shot is tried against the extensions' boxes along its last step before the engine's own test (the call at `0x49BD88`, which goes on to where `OffMapAircraft.cpp` sends it). What is not targetable gives the hit to its host. A shot fired at a targetable extension passes the host's squares until it is past the extension. A blast reaches the targetable ones after the engine's walk (`0x49A664`), by the engine's own falloff. All of it runs on the machine of whoever fired, as the engine's does, so `SetExtension` is sent; and so is the number of each unit begun on a piece, because a quick build is finished before the other machines see its frame.
- **Movement** is the engine's own, with a script's limits put in where the mover reads the unit file: the ground step's top speed (`0x43CCD3`) and turn (`0x43CFCD`, `0x43D014`), the air step's speed and turn (`0x43D2FB`, `0x43D542`), and `Steer`'s heading and speed at `0x43CF12` and `0x43D0BA`. Each hook leaves a unit with no Lua script, and a Lua unit with no limit, what the engine computed: `movecmp` in the test's README compares ten stock units' moves with and without them, tick for tick. `GoTo` and `TakeOff` are a move order put first, `Land` the engine's own landing order. Three more places serve a unit that carries others: the landing test (`0x47E2D0`, at its two calls) and the movement step's test of the square a unit moves to (`0x47DB70` at `0x43D912`) leave out of the map's squares what the unit itself carries, for a Lua unit only, because the engine files a carried unit in the squares under it and both tests then find the place taken; and the landing order's height over water (`0x40F490`) is a floating Lua unit's waterline, not the sea bed. `Become` is `UNITS_CreateUnit`, the engine's attach for each carried unit, and the damage that removes a unit with no wreck. The engine map has each under [orders](engine-map/orders.md), *An aircraft's landing* and *The mover's places*.
- **A builder that guards** a unit which builds on its pieces finds no build order at the head of that unit's orders, which is what the engine's guard looks for (`0x40654B`, and `0x40FEDC` for an aircraft). There `LuaUnits.cpp`'s `Assist` gives the guard the engine's own HelpBuild on one of the unit's frames: one that is not paused, chosen by the guard's own number so that several guards spread over several builds.
- The feature is on only where a mod's `config_*.h` says so: Total Mayhem's alone. The test above builds from a copy of the sources in which it sets the switch to 1, so no config in the repository changes for it.
