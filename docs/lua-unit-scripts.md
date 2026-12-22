# Lua unit scripts: the reference

A unit can run a Lua file in place of its COB script. This page lists every function and callback such a file has: what it takes, what it gives back, and where it differs from COB.

| | |
|---|---|
| **A unit script is** | `scripts\NAME.lua`, beside the unit's `NAME.cob`, in one of the mod's archives or loose in the game's folder |
| **Language** | Lua 5.1, run by LuaJIT with its compiler off |
| **It runs in** | skirmish and campaign games. In a network game every unit runs its COB script |
| **The build switch** | `LUA_UNIT_SCRIPTS_ENABLE` in the mod's `config_*.h`. It is 0 in every mod for now |
| **A broken script** | never stops the game: the error goes to the log and the unit carries on, or stands still |

- [A first script](#a-first-script)
- [What this version does not do](#what-this-version-does-not-do)
- [The file](#the-file)
- [What the game calls](#what-the-game-calls)
- [Pieces](#pieces)
- [Threads and waiting](#threads-and-waiting)
- [The unit and the game](#the-unit-and-the-game)
- [Units of measure](#units-of-measure)
- [Coming from COB](#coming-from-cob)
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

## What this version does not do

- **The unit still needs its `.cob`.** The engine asks for scripts by their COB names, and it asks only for the ones the `.cob` has. `script:Fire` is called only if the `.cob` has `FirePrimary`. A `.cob` whose scripts are all empty is enough.
- **Three weapons**, as the engine has.
- **Saved games** do not keep `self`. A loaded game starts each unit's script again at `Create`. The engine then puts the unit's pieces back as the save had them, so what `Create` does to a piece before its first sleep is replaced.
- **Replays and network games** run the COB scripts. In a network game no Lua file is even read.
- **It runs on TADR's COB interpreter.** A build without it, or a game where the recorder's `IncScriptSlotsLimit` option is on, runs every unit's COB script.
- **No builder, transport or movement callbacks** yet, and no messages between units.

## The file

### TA.UnitScript

`TA.UnitScript{ ... } --> script`

Called once, while the file loads. It gives back the table it was given, and the callbacks are written in that table. A `weapons` list in it is the start of each unit's `self.weapons`:

```lua
local script = TA.UnitScript{ weapons = { { reloading = false }, {} } }
```

### self

Every callback is a method: `self` is the unit, and it is a table of the unit's own. Keep what the unit must remember in it. What `self` does not have, it reads from the script's table, so `self.TurnBack` is the script's function.

It starts with three fields: `self.id`, the unit's number in the game; `self.name`, its type's name; and `self.weapons`.

`self.weapons[n]` is the unit's own entry for weapon `n`, with `index = n` and a copy of what the script's `weapons` list has for it. The weapon callbacks get this entry as `weapon`, so a script can keep a weapon's state in it. Two fields are read by the game when the script has no `FireFrom` or `AimFrom`:

| Field | Meaning |
|---|---|
| `weapon.flares` | A list of pieces. Shots leave them in turn. |
| `weapon.turret` | The piece the weapon aims from. |

### TA.Pieces

`TA.Pieces("turret", "gun", ...) --> turret, gun, ...`

The model's pieces by name, in any letter case. A name the model does not have is an error when the file loads, so the unit keeps its COB script.

### TA.PieceList

`TA.PieceList("barrel%d", 4) --> { barrel1, barrel2, barrel3, barrel4 }`

### TA.Include

`TA.Include("scripts/common/smoke.lua") --> what the file returns`

Runs another file under `scripts/` with this file's globals. It can be called only while the file loads. Files can include one another 16 deep.

## What the game calls

A callback the script does not have is simply not called. All of them but the four that answer at once run as [threads](#threads-and-waiting): they can sleep and wait.

| Callback | When | COB's name |
|---|---|---|
| `script:Create()` | The unit is made, as a frame under construction too. | `Create` |
| `script:Activate()`, `script:Deactivate()` | The unit is turned on or off. | the same |
| `script:StartMoving()`, `script:StopMoving()` | The unit sets off or stops. | the same |
| `script:Aim(weapon, heading, pitch)` | A weapon wants to fire. Return `true` when it is aimed. | `AimPrimary`, `AimSecondary`, `AimTertiary` |
| `script:Fire(weapon)` | The weapon fired. | `FirePrimary`, ... |
| `script:TargetCleared(weapon)` | The weapon lost its target. | `TargetCleared` |
| `script:Rock(direction, x, z)` | The unit's own weapon pushed it. | `RockUnit` |
| `script:HitByWeapon(direction, x, z)` | A shot hit the unit. | `HitByWeapon` |
| `script:SetMaxReloadTime(seconds)` | Once, with the longest reload of the unit's weapons. | `SetMaxReloadTime` |

`heading` and `pitch` are degrees, `heading` from -180 to 180. `direction` is the compass angle of the push or the hit, and `x` and `z` are the two tilts COB's script gets.

An `Aim` that returns `false`, or fails, is not asked again while the target stands still. To hold fire for a while, wait inside `Aim` and then return `true`.

Four callbacks answer at once. They cannot sleep or wait, and calling a waiting function in one is an error.

| Callback | Gives back | COB's name |
|---|---|---|
| `script:FireFrom(weapon)` | The piece the shot leaves. | `QueryPrimary`, ... |
| `script:AimFrom(weapon)` | The piece the weapon aims from. | `AimFromPrimary`, ... |
| `script:SweetSpot()` | The piece enemies aim at. | `SweetSpot` |
| `script:Killed(severity)` | The wreck: `1`, `2`, `3` or `"none"`. `severity` is 0 to 100 and more. | `Killed` |

When one of these gives something that is not a piece of the unit, the model's first piece is used and the error is logged.

A script may also define a callback under COB's own name, such as `script:AimPrimary(heading, pitch)` or `script:RockUnit(x, z)`. It is used when the Lua name is missing, and gets what COB's script gets, in degrees.

### script:Reload

`script:Reload()`

Called on each living unit after `+units reload`, in place of `Create`, with `self` kept. See [Reloading](#reloading).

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
- `ease` is `"linear"`, `"in"`, `"out"`, `"inout"`, or a function that takes 0 to 1 and gives 0 to 1. The move always ends on its target exactly.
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

Waits until the piece has arrived, on one axis or on all three. It always waits to the next tick at least, as COB's `wait-for-turn` does. A spin never arrives.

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

### self:Explode

```lua
self:Explode(piece, "shatter")
self:Explode(piece, { "fall", "smoke", "fire", bitmap = 2 })
```

The words are `"shatter"`, `"explode"`, `"fall"`, `"smoke"`, `"fire"` and `"bitmap"`. `bitmap = 1` to `5` picks the look of the debris.

### self:Emit

`self:Emit(piece, kind)`

`kind` is `"smoke"`, `"blacksmoke"`, `"vtol"`, `"thrust"`, `"wake"` or `"bubbles"`.

## Threads and waiting

A thread is a function that can wait while the game goes on. Every callback that does not answer at once is one. A unit can have 64 at a time.

| Function | What it does |
|---|---|
| `TA.Sleep(seconds)` | Waits. Always to the next game tick at least, so `TA.Sleep(0)` is one tick. |
| `TA.WaitUntil(test [, seconds])` | Calls `test()` each tick until it gives a true value. Gives `false` if the seconds ran out first. |
| `self:Start(fn, ...)` | Starts `fn(self, ...)` as a thread and gives the thread back. The call returns at once; the thread runs when its turn comes, as a script started by COB's `start-script` does. The thread is the game's to run: `coroutine.resume` refuses it. |
| `self:Stop(thread)` | Ends a thread. |
| `self:Running(thread)` | Whether it is still there. |

### Tags

A tag marks threads so that one call can end them. A tag is any value but `nil`: a text such as `"aim"` reads well.

| Function | What it does |
|---|---|
| `self:Listen(tag)` | This thread now ends when the tag is signalled. |
| `self:Unlisten(tag)` | This thread no longer ends when the tag is signalled. `self:Unlisten()`, with no tag, is for every tag. |
| `self:Signal(tag)` | Ends every *other* thread of the unit that listens for the tag. |
| `self:Restart(tag)` | Both: ends the older threads with the tag, then listens for it. |

A thread started with `self:Start` listens for what its starter listens for at that moment. What either does with its tags afterwards is its own.

## The unit and the game

| Function | Gives back |
|---|---|
| `self:Health()` | 0 to 1. |
| `self:BuildLeft()` | 1 for a frame just begun, 0 for a finished unit. |
| `TA.GameTime()` | Seconds of play. |
| `TA.Random(low, high)` | A whole number from `low` to `high`, from the game's own draw. |
| `TA.Log(...)` | Writes a line to the log, after `[Units] NAME:`. `print` does the same. |

Use `TA.Random`, not `math.random`: it is the game's own draw, the one COB's `rand` takes from. It is called in a callback or a thread, not while the file loads.

## Units of measure

| What | Unit |
|---|---|
| Angles | degrees |
| Turn speeds | degrees a second |
| Times | seconds of game time |
| `Move`'s distances, and `PieceOffset` | a script's unit of length: what a `.bos` writes as `[1]`, which is 2.5 map pixels |
| `Move`'s speeds | script units a second |
| `PiecePosition` | map pixels, as unit positions and weapon ranges are |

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
| `call-script Recoil();` | `self:Recoil()` |
| `signal SIG_AIM; set-signal-mask SIG_AIM;` | `self:Restart("aim")` |
| `set-signal-mask 0;` | `self:Unlisten()` |
| `set-signal-mask SIG_MOVE;` where the script already has a mask | `self:Unlisten()` then `self:Listen("move")` |
| `get HEALTH` (0 to 100) | `self:Health()` (0 to 1) |
| `rand(1, 6)` | `TA.Random(1, 6)` |
| a static variable | a field of `self` |

Three things behave differently:

- **A called function returns at once.** COB's `call-script` gives the called script a turn of its own, and the caller goes on at the next tick. Write `TA.Sleep(0)` after the call where the tick matters.
- **`self:Signal` never ends its caller.** COB's `signal` also ends the script that sent it when its own mask matches. Write `return` after the `Signal` where a script relies on that.
- **An explosion at a piece the model lacks is not made.** COB still makes one that has `BITMAPONLY`, at the unit's own place. It matters only for a `.cob` that names more pieces than its model has.

## Errors, limits and reloading

A script's mistake does not stop the game, and a script cannot hold it for long.

| What goes wrong | What happens |
|---|---|
| The file does not compile, or fails while loading | Logged. Units of the type run their COB script. |
| An error in a callback or a thread | Logged with its line. That thread ends; the unit's other threads go on. |
| A call that runs 1,000,000 Lua instructions without waiting | Ended as an error: "ran too long without waiting and was stopped". |
| A call that stays inside that count and still takes over a second, with instructions that each work on megabytes | Ended with the same error, and the script is switched off: its units stand as they are and are asked nothing more, and new units of the type run their COB script. `+units reload` switches it on again. |
| One text or one table over 8 MB (a text of 8 million bytes, a table of 524,288 values in a row or 262,144 keys) | An error: "not enough memory". |
| The same error again | Counted, not logged again. `+units errors` shows each with its count. |
| 100 errors of one unit type in a game | Logged once more as broken. After that only the errors already seen are counted; new ones are not logged. |
| Functions that call one another without end through `string.gsub`, `table.sort` or coroutines | Ended as an error: "functions call one another too deep". Plain Lua recursion ends as Lua's own "stack overflow". |

Every line goes to TADR's log as `[Units] NAME: text`, and the newest are shown in chat in a single-player game.

| Limit | Value |
|---|---|
| Threads of one unit | 64 |
| Timed moves of one unit at once | 256 |
| A move's distance | 13,000 script units |
| A sleep | 86,400 seconds |
| Lines `print` and `TA.Log` write in one call | 200 |
| Files that include one another | 16 deep |

### Reloading

Scripts are read when a game loads. In a skirmish or campaign game, three chat commands help while writing one, without leaving the game:

| Command | What it does |
|---|---|
| `+units reload` | Reads every unit's Lua file again. `+units reload NAME` reads one. |
| `+units errors` | The newest errors, each once with its count. |
| `+units time` | How many scripts, units and threads there are, and the time they take a game tick. |

After a reload, each living unit of the type:

- with a `script:Reload`: keeps `self` and its pieces as they are. Its threads are ended and `Reload` is called.
- without one: has its pieces put back as the model has them, gets a `self` with only its three first fields, and starts at `Create`.

A file that does not compile changes nothing: the units go on with what they had. A unit that ran its COB script because the file was broken passes to Lua once the file is corrected and reloaded.

## What Lua has

The standard `string`, `table` and `math` libraries, and the basic functions. `print` writes to the log.

Not there: `io`, `os`, `debug`, `ffi`, `package`, `require`, `dofile`, `loadfile`, `load`, `loadstring`, `module`, `collectgarbage`, `string.dump`. A script reads other files only through `TA.Include`, and only under `scripts/`.

Three things differ from plain Lua:

- `TA.Sleep`, `self:WaitTurn` and `self:WaitMove` cannot be called inside a function that `string.gsub`, `table.sort` or the like calls. It is an error there.
- `xpcall` calls its handler after the error is caught, not at the place it was raised. With no `debug` library a script cannot tell the difference.
- `coroutine.resume` refuses a unit's own threads. Coroutines a script makes for itself work as usual, but cannot sleep.

Matching a pattern counts too: each step `string.find`, `string.match`, `string.gmatch` or `string.gsub` takes counts as one instruction, so a pattern that backtracks without end is stopped like a loop that never ends. An ordinary pattern on a short text takes a few dozen steps. So does sorting: each comparison `table.sort` makes counts as six instructions, which leaves room for a table of about ten thousand in one call.

The count is the same on every machine, and the second is not. The second is only reached by a script that makes instructions slow on purpose, or by accident with texts of megabytes.

All unit scripts share one Lua state, but each file has its own globals: a global set in one file is not seen in another.

## For TADR's developers

- The host is plain C in [`src/units/host.c`](../src/units/host.c), with its interface to the game in `host.h`. `src/DDraw/LuaUnits.cpp` binds it to the engine, and `CobInterpreter.cpp` hands a unit to it when its type has a Lua file.
- The guards on what a script may do (memory, the count of instructions, the second, depth, lines written, the libraries it gets) are not the host's own: they are in [`src/lua/core.c`](../src/lua/core.c), which the [widgets](lua-widgets.md) run on too, so that a guard added for one is there for the other. It is in the build when either `LUA_UNIT_SCRIPTS_ENABLE` or `LUA_WIDGETS_ENABLE` is 1.
- The host is tested without the game by `python3 src/units/test/host_test.py`.
- **`src/units/test/ingame/abtest.py` tests it in a running game**: it makes pairs of unit types from stock units, one with a generated `.cob` and one with the same script in Lua, and compares what the engine saw of each, tick by tick. It also runs Lua check files and the reload steps. Run it after every change to the host. Its [README](../src/units/test/ingame/README.md) says how.
- The feature is on only where a mod's `config_*.h` says so. The test above builds from a copy of the sources in which it sets the switch to 1, so no config in the repository changes for it.
