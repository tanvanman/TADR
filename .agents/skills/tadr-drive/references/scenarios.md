# Scenarios and orders

A **scenario** is a JSON file, format `ta-scenario/1`, that describes a situation: which units
stand where, whose they are, what they are doing, which features lie about, where the camera
looks. `scripts/tadrdrive/scenario.py` compiles it (schema, names, group expansion) into a private
wire file, and TADR's debug pipe applies that wire by calling the engine's own creation and order
functions. Nothing in a file is addressed by numeric id: units, features and order targets are
named by **handles** the file gives them, and types by name.

A bare name is a file in `scenarios/` (`one-unit` is `scenarios/one-unit.json`); anything with a
path separator or ending `.json` is a path.

**Contents:** [The verbs](#the-verbs) · [The file](#the-file) ([`setup`](#setup),
[`units`, `groups`, `features`](#units-groups-features), [`camera`](#camera)) ·
[Orders in a scenario](#orders-in-a-scenario) · [`tadr-cli order`](#orders-to-live-units--tadr-cli-order-sel-and-index) ·
[Engine switches](#engine-switches) · [The unit limit](#the-unit-limit) ·
[Applying vs playing](#applying-vs-playing) · [Network refusals](#what-tadr-refuses-in-a-network-game) ·
[The example files](#the-example-files)

## The verbs

```bash
tadr-cli scenario validate cob-kbot              # schema + limits, no game
tadr-cli scenario validate cob-kbot --instance p1  # ...and every name against p1's catalogue
tadr-cli scenario expand 200v200                 # the flat unit/feature list after expansion
tadr-cli scenario expand one-unit --wire         # the wire the DLL would read
tadr-cli scenario play p1 commander-death        # launch p1 with the scenario's units on its map
tadr-cli scenario apply p1 one-unit              # add the situation to p1's running game
tadr-cli order p1 --unit 2 --expect ARMCOM move pos 1988 1716
```

- **`validate`** prints `ok`, the unit and feature counts, the seed, the map and every warning; it
  exits non-zero on the first error, naming the key (`units[3].type`, `groups[0].pattern.cols`)
  and the nearest known spelling. With no catalogue it says `(no catalogue: names unchecked)`.
- **`--instance NAME`** checks unit, feature and map names against the catalogue the instance has
  cached; `tadr-cli units p1`, `tadr-cli features p1` and `tadr-cli maps p1` fill that cache from a running
  game. `--catalogue FILE` reads the same lists (`units`, `features`, `maps`) from a JSON file.
- **`expand`** lists every unit (`u<n> TYPE own= pos= face= handle`), feature and the camera;
  `--json` gives the whole compiled document, `--wire` the wire (a private format that changes
  with the DLL; never write one by hand).
- **`apply`** and **`play`** are described under *Applying vs playing* below. `apply` checks names
  against the target instance's own cached catalogue when it has one.
- `validate`, `expand`, `apply` and `order` take `--json`.

## The file

```json
{
  "format": "ta-scenario/1",
  "description": "free text",
  "seed": 7,
  "on_error": "abort",
  "setup":    { "map": "Two Continents", "unit_limit": 500, "players": [ ... ] },
  "groups":   [ { "id": "arm_wave", "owner": 0, "at": [2200, 1200],
                  "pattern": {"kind": "grid", "cols": 20, "spacing": 40, "jitter": 6},
                  "composition": [{"type": "ARMPW", "count": 150}],
                  "orders": [{"cmd": "attack", "to": [3800, 1200]}] } ],
  "units":    [ { "id": "hero", "type": "ARMCOM", "owner": 0, "pos": [2000, 1200],
                  "facing": 90, "health": 60, "stance": "hold" } ],
  "features": [ { "id": "the_wreck", "type": "armlab_dead", "pos": [3000, 1200] } ],
  "camera":   { "center_on": "the_wreck" }
}
```

**Top-level keys:** `format` (required, exactly `ta-scenario/1`), `description`, `source` (a free
string), `seed`, `on_error`, `setup`, `groups`, `units`, `features`, `camera`.

- **Unknown keys are an error**, at every level, with a "did you mean" suggestion. `null` anywhere
  means unset: the engine's default.
- **Coordinates are world units**, `[x, y]` whole numbers in 0..65535, `y` being the map's depth
  axis. The DLL checks each against the live map's extents again.
- **`seed`** (0..4294967295) drives `random` patterns and `jitter`. Absent, it is a hash of the
  file's content without the seed, so an unseeded file still expands the same way every time.
  TADR seeds nothing with it: it is reported.
- **`on_error`**: `abort` (default) or `skip`. Under `abort` any entity or key that does not resolve
  in the live game means **nothing is created** (`N entities did not resolve and on_error is
  abort: nothing was created`). Under `skip` the DLL drops what does not resolve and applies the
  rest, and an unknown type name at `validate` is a warning instead of an error.
- **Handles** (`id`) are `[A-Za-z0-9][A-Za-z0-9_.-]{0,31}` and unique across groups, units and
  features. An entity without one gets a handle containing `#` (`#u3`, `#f0`), which an author's
  cannot contain; group members are `<group>#<n>`.
- **Type names** match the catalogue case-insensitively and reach the wire in the game's own
  spelling (units are `ARMPW`, wrecks `armlab_dead`); with no catalogue the file's spelling is
  passed through untouched.

### `setup`

| key | value | read by |
|---|---|---|
| `map` | a map name, checked against the catalogue's `maps` | `play` (required there) |
| `res` | `"1024x768"` | neither verb on TADR |
| `unit_limit` | 20..1500, the per-player cap | `play`; `validate` checks counts against it |
| `clear_existing` | default `true`: every unit alive is removed first | `apply` |
| `clear_features` | default `false`: every feature burned first | `apply` |
| `objective` | `"off"` disarms the level's end test, `"on"` re-arms it | `apply` |
| `switches` | `{name: true/false}`, below | `apply` |
| `los` | `permanent`, `true`, `circular` | `play` |
| `mapping` | `true`/`false` (`play` uses `true` when absent) | `play` |
| `difficulty` | `easy`, `medium`, `hard` | `play` |
| `starts` | `random` or `fixed` (`play` refuses `random`) | `play` |
| `commander_death` | `true`: a commander's death kills its side | `play` |
| `players` | list, below | both, different keys |

**`clear_existing`** kills silently (`UNITS_KillUnit` mode 0: no explosion, no wreck), over a
snapshot taken before the creates, with `ActiveCommanderDeath` (`main+0x37EF6`) parked at 0 so a
commander's kill does not take its side. In a network game it clears only the units this machine
runs (a local human or AI seat): their deaths reach every peer, through the engine's own death
message, and a unit of another machine's seat would die on this one alone. Those are kept, and
the result counts them as `kept_remote`. To clear a whole network game, apply on every peer. A seat left with no unit at all is a defeat: the game goes
to its end screen, the in-play callback stops, and the next `scenario apply` waits until it times
out. Keep a unit for every seat, or set `objective: "off"`.

**`players[]`**: `slot` (required, 0..9, the engine's `Players[]` index and `launch --player`'s
N), `controller` (`human`, `ai`, `off`; `ai` when absent), `side` (`arm`, `core`), `color` (0..9),
`metal` and `energy` (0..1000000), `ally_group` (0..4; a listed seat without one is written as 5,
the engine's "no group", so it never inherits an earlier launch's alliance), `share_metal` and
`share_energy` (-1..1000000, -1 turns sharing off), `ai` (`"off"`: the console's AI toggle on an AI
seat, which keeps its units' orders and runs no planner), `storage` (`{"metal": M, "energy": E}`,
both, 0 or more: the seat's base storage).

- With `players` present, every `owner` must be a listed slot. A unit for a slot whose controller
  is `off` is refused at `validate`: an off seat has no unit table and the create would crash in
  `UNITS_AllocateUnit`.
- `metal`/`energy` are a launch setting (`play` writes them as the starting level and storage).
  Under `apply` the economy pass clamps them to the seat's storage within a second; `validate`
  warns, and a `storage` beside them makes them hold.

### `units`, `groups`, `features`

- **`units[]`**: `type`, `pos` and `owner` required; `id` and the entity fields below optional.
- **`groups[]`**: `at` (the formation's **centre**), `owner`, `composition` (a list of
  `{"type", "count"}`) and `pattern` required; `id` and the entity fields optional, applied to
  every member. Members are laid out in composition order.
  - `{"kind": "grid", "cols": C, "spacing": S}`: rows of C (1..1000), S world units apart.
  - `{"kind": "line", "spacing": S, "angle": A}`: one line through `at`, `angle` a layout
    direction in degrees (0 = +x, 90 = +y), not a facing.
  - `{"kind": "random", "size": [W, H]}`: seeded points in a W x H rectangle centred on `at`.
  - Any pattern takes `jitter` (0..4096), a seeded offset per member. `spacing` is 1..4096; with a
    catalogue that carries footprints, a grid or line tighter than a member's footprint is a
    warning (the engine pushes them apart).
- **`features[]`**: `type`, `pos` required; `id`, `facing`, `height` optional. Only a feature type
  the level loaded exists in a running game.

**Entity fields** (units and groups):

| field | value | meaning |
|---|---|---|
| `facing` | -360..360 degrees, taken mod 360 | 0 is TA's default build facing (heading word `0x8000`) |
| `height` | 0..65535 | world height; absent, the engine's default |
| `health` | 1..100 | percent of full health |
| `nanoframe` | 0..100 | percent **built**: `40` is a 40 %-complete frame |
| `kills` | 0..65535 | the kill count veterancy reads |
| `stance` | `hold`, `manoeuvre`, `roam` (`maneuver` accepted) | movement stance; a `hold` unit still fires |
| `fire` | `hold`, `return`, `at_will` | fire state, `+0x110` bits 20-21 = 0, 1, 2 |
| `stock` | 0..200 | slot 0's stockpile count; only for a type whose slot 0 weapon stockpiles |
| `cloaked` | `true` | the order the CLOAK button gives (`CLOAK_ON`); the seat must hold the type's cloak cost in energy |
| `orders` | list | below |

**Limits after expansion**: at most 15000 units and features; a seat's units over `unit_limit` are
an error, and over 1500 with no `unit_limit` a warning.

### `camera`

`{"at": [x, y]}` or `{"center_on": "handle"}` (exactly one), plus `"pin": true`. Both mean the
**centre** of the view. A group handle compiles to the group's `at`; a unit or feature handle
centres on where that entity landed. `pin` holds the camera there afterwards (as `tadr-cli eye` does;
`tadr-cli eye p1 --release` frees it).

## Orders in a scenario

An order is `{"cmd": ..., "to": [x, y]}` or `{"cmd": ..., "target": "handle"}`, exactly one of the
two, except as noted. The names are the engine's own; the DLL hands each but `buildweapon` to
the order mapper `ScriptAction_Type2Index` `0x43F0E0` as its command type:

`stop`(10) `move`(2) `attack`(3) `blast`(4) `unload`(5) `load`(6) `defend`(7) `repair`(8)
`patrol`(9) `teleport`(11) `reclaim`(12) `capture`(13) `mobilebuild`(14) `buildweapon`

- `guard` is accepted for `defend`.
- **`stop`** takes no target: it is the STOP button's own order.
- **`buildweapon`** takes `"count": n` (1..200) and no target: the stockpile build of slot 0's
  weapon, as the MAKENUKE / MAKEANTI button queues it. Only `buildweapon` takes a `count`.
- **`blast`** is the commander's D-gun; **`teleport`** is the engine's own Teleport, which no stock
  button issues.
- **There is no attack-move in Total Annihilation**, and `attack-move` is refused by name. Use
  `{"cmd": "attack", "to": [x, y]}`: units advance on the spot and engage what they meet.
- A `target` names a unit or a feature handle (that is how a wreck is reclaimed), never a group
  and never the unit itself. Targets may be declared later in the file.
- **A list replaces**: each order is issued without Shift, so of plain orders only the last stands.
- **`"queue": true`** is Shift: the order joins the list instead of replacing it. Allowed only on
  an order that is not the list's first, whose `target` is a unit handle (no `to`, no `count`),
  and that names no target an earlier order of the list names (Shift on a matching order
  cancels it instead).
- **`"after": n`** (0..255) compiles, but **TADR refuses every `after` above 0**: `order N: after
  refused: TADR cannot tell a watched unit from one born in its slot`. TADR keeps no birth stamp
  per unit slot, so a delayed order could reach a unit created where its subject died. Under
  `on_error: abort` that refusal means nothing is created.

The mapper says "this unit cannot take that order" (`0x4401DC..0x4401E7`), and the apply reports
that order as failed by name. What the mapper accepts and the unit then ignores is counted as
issued; `tadr-cli roster` is the oracle. A skirmish orders units of any seat; a network game only
those of the seats this machine runs (*What TADR refuses in a network game*).

## Orders to live units — `tadr-cli order`, `sel` and `@index`

`tadr-cli order <name> [--sel | --unit IDX [--expect TYPE]] <cmd> [target]` gives one order to units
the game already has, through the same applier, with no screen, camera or selection involved.

```bash
tadr-cli order p1 --sel stop                                   # everything selected
tadr-cli order p1 --unit 2 --expect ARMCOM move pos 1988 1716  # one unit, type-guarded
tadr-cli order p1 --unit 2 --expect ARMCOM attack unit 251 --expect-target CORCOM
tadr-cli order p1 --unit 7 buildweapon count 5
```

- **Target**: `pos <x> <y>` in world units, `unit <engine_index>`, `count <n>` for `buildweapon`,
  nothing for `stop`. A feature is named by its position (`reclaim pos <x> <y>`): TA reclaims
  through the map cell, so it reaches the same engine path.
- **`--unit IDX`** is the unit's slot in the unit array (`UnitInGameIndex`), the `engine_index`
  `tadr-cli roster` reports. The engine reuses a dead unit's slot, so pass **`--expect TYPE`**, the type
  the roster showed beside it: the DLL compares it with the slot's unit definition name
  (case-insensitive) on TA's thread at the apply, and a recycled index is an error (`the slot holds
  a different unit than expected`) instead of an order to a stranger. `--expect-target` guards a
  `unit` target the same way. An empty or excluded (loaded, hidden) slot is refused by name.
- **`--sel`** orders every unit the watched player (`main+0x2A42`) has selected: alive, not
  excluded and selected, walked over that player's unit range. `nothing is selected` is a failure;
  a selection of 512 or more orders the first 512 and is counted as a failure.
- The verb prints `<cmd>: N issued, M failed` and exits 1 when any order failed or none was issued.

## Engine switches

`setup.switches` sets bits of `SoftwareDebugMode`, the u16 at `TAdynmemStruct+0x37F2F`, at the
apply; the result reports the word before and after. `tadr-cli switches p1 radar=on` sets the same bits
in any game.

In a network game each machine has its own word, and nothing sends it. `doubleshot`, `halfshot` and
`shootall` change only this machine's own units' shots: the shooter's machine works out the damage
and sends the amount (`0x499EB0` damages for a local owner's projectile only), so the peers stay in
step. `drop` stops this machine timing out a peer that went silent, so its player list can differ
from the others' if one does.

| name | bit | | name | bit |
|---|---|---|---|---|
| `drop` | `0x1` | | `clock` | `0x40` |
| `cheats` | `0x2` | | `doubleshot` | `0x80` |
| `selboxes` | `0x4` | | `halfshot` | `0x100` |
| `invulnfeatures` | `0x8` | | `radar` | `0x200` |
| `noshake` | `0x10` | | `shootall` | `0x400` |

- **`shootall` defaults to `true`** in every scenario: every `apply` sets it unless the file says
  `"shootall": false`. With it set, idle units engage an enemy building in range.
- **`invulnfeatures` works the reverse of its name**: features take damage only while it is set
  (the damage function `0x4244B0` returns at once without it), and a normal game has it set. So
  `"invulnfeatures": false` makes features invulnerable.
- `noshake` turns screen shake off, which keeps frames comparable.

## The unit limit

The engine reads `UnitLimit` as the per-player cap at `0x491653`, with a default (the operand at
`0x491640`), a ceiling of 500 (`0x491659`, `0x491666`) and a floor of 20. TADR reads `[Preferences]
UnitLimit` from the mod's options file (`references/mods.md`) when it loads and writes that value
over the default and both ceiling operands (and `0x44CAFE`, which TADR names the multiplayer
limit), so the cap is the options file's value. `scenario play` writes `setup.unit_limit` there
before the launch (`launch --unit-limit` does the same); `apply` changes no limit and reports the
live one (`limit` in its result). The schema bounds `unit_limit` to 20..1500.

At an apply the DLL counts, for each seat, the free slots of its unit block plus the ones the
apply's clear empties; a seat with more creates than that is refused by name (`player N: X units
to create and Y slots to take them`, with `raise UnitLimit before the game starts` when the block
itself is too small).

## Applying vs playing

**`tadr-cli scenario apply <name> <scenario>`** changes the game already running, past its loading
screen. The DLL applies the whole wire in one visit of TA's in-play frame callback (`GameTickHook`,
`0x4969CB`), between two simulation steps: switches, objective, the clear, the seat keys
(`metal`/`energy`, `share_*`, `ai`, `storage`), `clear_features`, the unit creates, features,
orders, cloaks, then the camera. It reads only those keys of `setup`: the map, resolution, unit
limit, `los`, `mapping`, `difficulty`, `starts`, `commander_death` and each seat's controller,
side, colour and alliance belong to the launch. The answer names each unit by its handle, with its
`engine_index` and where it landed, and lists every error; it exits 1 unless the result is `ok`.

**`tadr-cli scenario play <name> <scenario>`** plays the file from the start, the way TADR would: the
instance must not be running, and the file must name `setup.map` and `setup.players`.

- Its units become the `[units]` section of a copy of the map, `TADR Scenario`, inside each
  `[Schema]` block, and TADR's map-spawn feature spawns them for each seat at the level start in
  place of the commander. With fixed starts, seat N is the section's `Player=N+1`, so `play` starts
  the skirmish with fixed positions and refuses `starts: "random"`. A map whose schema already has
  a `[units]` section is refused, and so is one with fewer start positions than the seats.
- A unit carries its type, position and owner only: TADR takes the height from the map and spawns
  every unit complete at full health.
- It writes `NumSkirmishPlayers` (the highest slot plus one), all ten seats as `launch --player`
  flags (a listed seat's controller, side, colour, metal, energy and alliance; every other seat
  open, so no player is left over from an earlier game or, on Windows, from your own saved
  skirmish) and the unit limit, launches, and walks the
  SKIRMISH screen with `los`, `mapping`, `difficulty` and `commander_death` as `tadr-cli skirmish` does.
- Once in game it counts each seat's live units in the engine's unit array (the pipe's `roster`)
  and fails when a seat has fewer than the file gives it.
- It prints, for the file, everything it does not carry: `nanoframes (spawned complete)`,
  `facings`, `healths`, `kill counts`, `stances or fire orders`, `stockpiles`, `cloaks`, `order
  lists`, `features`, `objective`, `res`, `clear_features`, the `switches` the file sets by name
  (`shootall` is set unless the file says otherwise), each seat's `storage`, `share_*` and `ai`,
  and `camera`. Apply what is missing afterwards: `tadr-cli switches`, `tadr-cli order`, `tadr-cli eye`, or a
  second scenario with `clear_existing: false`.
- `--map-archive FILE` puts the archive holding the map into the game folder first. For a mod that
  lists only its own archives' maps (Escalation) the map copy goes into `tadr-scenario.ufo`, and for
  a mod with a renamed unit folder the section takes that folder's name (`references/mods.md`).
- Each unit is written as the game spells it, the `UnitName` of its `.fbi` (TA Zero's
  `CoreCommander`): TADR matches a `[units]` entry to the unit table exactly, case and all. A type
  the mod's unit folder does not have stops `play` before the launch.

## What TADR refuses in a network game

**In a network game the apply acts only on what this machine runs.** A seat is this machine's when
its record is active, a local human or AI (type 1 or 2), and its byte `+0x22` is zero. The engine
sends a unit's create, hits, death and shots only from such a seat (the sender `0x451DF0` tests
those three and refuses any other source), and
runs orders and movement only for its units. Anything the apply did to another machine's seat or
unit would stay on this machine alone. So in a network game (`main+0x2A44` bit 0) the apply
refuses each of these as an error that names it; `on_error: skip` applies the rest:

- **a unit whose `owner` is a seat another machine runs**: its create would exist here only;
- **every `features[]` entry**: the spawn sends nothing, and every peer makes its own features;
- **orders to a unit of another machine's seat**, in a scenario and from `tadr-cli order`
  (`--unit`, `--sel`), each by its index; the others of the order are still given;
- **a seat's `metal` and `energy`** when another machine runs it (its machine streams them);
- the keys whose writes the other peers would never see: `clear_features`, `objective`, a seat's
  `ai` and `storage`, `buildweapon` orders, an order's `after`, a unit's `at=` and `slot=`, and a
  unit's `fire`, `stock`, `health`, `nanoframe`, `facing` and `kills` (TADR announces a unit to
  the peers from inside its create, `0x456050`, before those are written).

`cloaked` and share levels on a seat this machine does not run are refused too (share levels with
a log line), and `clear_existing` keeps the units of seats another machine runs (`kept_remote`,
above). To set up both sides of a network game, apply each side's half on its own machine.

Other refusals in any game, by name: an unknown unit or feature type, a point outside the map, a
seat not in the game or not seated at the level start, `stock` on a type without a stockpile
weapon in slot 0, an `objective` on a level that has none, `ai: "off"` on a seat that is not an AI
seat or is the controlled one, and an apply from the menu (`apply needs a running game`).

## The example files

- `scenarios/one-unit.json`: one ARMCOM at a named spot, camera on it, nothing cleared; the
  smallest `apply`. Names no map, so `play` refuses it.
- `scenarios/cob-kbot.json`: an ARMPW walks 300 units east and stops, an AI unit far off keeps the
  level alive.
- `scenarios/200v200.json`: 200 ARM against 200 CORE in two grids, each attacking the other's
  position, a commander and a wreck between them, the camera on the wreck.
- `scenarios/mp-host.json` and `scenarios/mp-join.json`: the two halves of a network fight, 30
  ARMPW against 30 CORAK on Two Continents, each applied on its own peer
  (`references/multiplayer.md`); `scenarios/mp-1500-host.json` and `scenarios/mp-1500-join.json`:
  1499 units a side on Town & Country.
- `scenarios/air-war.json`: 200 aircraft over two flak-defended bases, the camera pinned between
  them, nothing cleared.
- `scenarios/commander-death.json`: a laser tower kills a 5 % commander; with `commander_death` its
  three distant CORAKs die with it. `commander_death` is read by `play`; the health, stances, fire
  states, the tower's order, `clear_features`, `objective` and `ai` only by `apply`.
- `scenarios/ghost-mask.json`: four finished structures whose `Create()` hides a piece, with a
  commander and two constructors beside them.
