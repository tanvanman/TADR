# More than three weapons a unit, tested in a running game

`ingame.py` plays the games below one after the other with `tadr-cli`
([tadr-drive](../../../../.agents/skills/tadr-drive/SKILL.md)) and prints one line a check.

```
python3 src/DDraw/test/extra_weapons/ingame.py --game <an OTA game folder>   # the first time: makes this checkout's instance
python3 src/DDraw/test/extra_weapons/ingame.py                               # builds the DLL, plays the six skirmish games
python3 src/DDraw/test/extra_weapons/ingame.py --join <a second instance>    # and the six network games
python3 src/DDraw/test/extra_weapons/ingame.py --only extended --no-build    # one game, the DLL as last built
python3 src/DDraw/test/extra_weapons/ingame.py --instance <an Escalation instance>
```

It exits with 0 when every check passed, 1 when one failed or a game broke off, 2 when it could
not be run. The replies, the scenarios and the report are left in `extra_weapons/` in the instance's folder
(`--out` to change it). The six games without `--join` take about four minutes, all twelve about
ten. `--only` with each game's name splits them, on an instance each, to run two at a time.

`EXTRA_WEAPONS_ENABLE` is 0 in every mod's config, and a switch is turned on in its config file
only. So the DLL is built from a copy of this checkout's `src/` that the run keeps beside the
instances (`xw-src/`), in which the mod's `config_<mod>.h` has the switch at 1, with the debug
pipe; the game against a machine without the module builds a second copy with the switch as the
checkout has it. A file is copied only when it changed, so a second run compiles what you edited
and no more. Nothing the run makes goes into the repository: the unit types are written into the
instance's game folder and replaced at the next run.

Run on Linux under Wine. The Windows build line is written and has not been run.

## The games

**`stock`.** No unit type with a fourth weapon is loaded. Stock units fight, and the module's
counters must show that none of its own code ran for them: every pass through a patched site was
for a slot of the first three, with the value the engine computes.

**`extended`.** Four unit types are made on the fly from stock ones, their `.fbi` with more
weapons and their `.cob` with the first weapon's scripts copied for each (`cobclone.py`):

| type | made from | what it is |
|---|---|---|
| `ZXT8` | the light laser tower | eight lasers, `Weapon1` to `Weapon8` |
| `ZXK4` | the Peewee | a second gun in `Weapon4`: a weapon on the arm of a unit that walks |
| `ZXK4B` | the Peewee | the same with a `w4_badTargetCategory` |
| `ZXT8H` | the light laser tower | eight lasers whose script starts sixteen threads that sleep, four of them for ten seconds only |

They stand beside stock units with the same targets. The checks: each of the eight slots fires and
together they do the harm of eight towers; the Peewee's fourth weapon fires and two guns do the
harm of two; a weapon with a bad-target category leaves the building its unit is ordered to attack
and takes the one beside it; an order to attack reaches the slots as the engine's does; no slot
number past a unit's count, no slot at a wrong address.

**The saved game**, at the end of `extended`. The game is saved from its own menu, ended, and the
save loaded in a game started afresh. It must reach play with no crash, the tower must have its
eight slots, and weapons 4 and up must fire again: at will for the Peewee, and for the tower once
its order is given again. `ZXT8H`'s script must have as many threads busy as at the save, more than
the engine has: a script begun anew would have four more.

**`patched`.** Once the game is at its menu the pipe's `fake_patch` changes an instruction of the aim
loop, as a recorder's plugin would, which patches after this DLL is loaded. The tower of eight
lasers must have three weapons and fire them, and the log must name the place.

**`threads`.** What a unit's script threads allow, each unit beside an enemy of its own that outlasts
the watch: the script of the stock tower must have ten threads and those of sixteen weapons
thirty-six; sixteen lasers with copied scripts, and sixteen guns that each turn a part of their own
(`ZXT16G`, on the Annihilator's model), must do the harm of sixteen towers; and sixteen lasers
whose script keeps 34 threads asleep (`ZXT16H`) must be put off, each still get its turn, and none
fire from the unit's foot.

**`scenes`.** Nine small situations, a scenario file each, applied one over the other in one game:
an array slot that had a unit with sixteen weapons gets one with four.

| file | what must happen |
|---|---|
| `towers` | with `Weapon2` and `Weapon3` left out the other eight fire and those two never; all sixteen of a full unit fire, from the barrel, and none is put off for want of a thread; a tower under construction fires none |
| `peewees` | six idle Peewees pick an enemy by themselves and fire both guns |
| `bad-target` | weapon 4 passes the nearer enemy, its bad target, for the one behind it, and turns to it when that one is dead |
| `return-fire` | on return fire, eight weapons answer the tower that hit theirs, and leave the idle building beside it alone; told to stop, all let go |
| `surrounded` | a tower hit from two sides by crowds of Fleas: weapons 4 to 8 shoot at different ones, not all at whoever hit it last (four fights, for one goes by chance) |
| `mixed` | a short weapon in slot 5 does not end an attack on ground that weapon 1 reaches; a `commandfire` weapon in slot 4 stays silent; a burst goes on from its own muzzle, with no `Weapon4` in the unit, a dropped weapon's too |
| `guard` | who shoots a guarded building gets both guns of its guard turned on it, a Peewee's and an aircraft's |
| `hold-fire` | told to hold fire (Ctrl+A, F), all eight weapons let their target go |
| `paralysis` | a paralysed tower lets the ground it was ordered to shoot go, with every weapon |

**`battle`.** A skirmish as it is played: both commanders, the computer's player at work, and two
armies of kbots, 24 of each side's with a fourth gun, walking into each other between towers of
eight and sixteen lasers. The kbots fire their fourth gun on the move, both sides lose some, the
computer builds, nothing crashes.

**`versus`, with `--join NAME`.** Two players who both have such units: each applies its half
(`mp-host`, `mp-join`) on its own machine and the armies fight. The shots of weapons 4 and up go
both ways, both sides lose units, and the two games agree on what is left. A burst of a dropped weapon leaves
from its own muzzle in both.

**`forged`, with `--join NAME`.** The host's game sends shots with wrong numbers, through the pipe's
`fake_shot`: four in the battle room, where there are no units yet, and ten in play with a wrong
unit, target, slot or weapon. The joiner must refuse each, play the right one that follows, and not crash:
without the check the first of them crashes it.

**`network`, with `--join NAME`.** `NAME` is a second instance of the same game; a network game
needs DirectPlay, as [tadr-drive's multiplayer page](../../../../.agents/skills/tadr-drive/references/multiplayer.md)
says. Both machines run the DLL with the switch on. The eight lasers are the host's and their
target the joiner's: the joiner must have the tower with its eight slots, the same checksum for the type and the
same number of script threads, every shot of weapons 4 to 8 must leave the host as an `ExtraWeaponFired` message and be
played by the joiner, the joiner's building must take the harm of eight lasers, and the two games
must agree on every unit (`tadr-cli mp check`).

**`mismatch`, with `--join NAME`.** The host has the switch on and the joiner the same sources
with it off, both with `ZXT8` in their folders. The game must start, the type must be in neither
machine's game, stock units must be made on both, the two games must agree and neither may crash.

**`late-patch`, with `--join NAME`.** Both machines have the switch on, but another DLL patches the
joiner's aim loop at its menu (`fake_patch`), as in `patched`. The joiner's units have three weapons
then, so its checksum must say so: the type with eight must be in neither machine's game.

**`meteors`, with `--join NAME`.** A map with hail. The engine's message for a falling stone leaves
the bytes of the shooter and the slot number unset: each game must know its stones for what they
are, send them, and hold none back.

## The scenario files, by hand

`scenarios/*.json` are files of `tadr-cli`
([its reference](../../../../.agents/skills/tadr-drive/references/scenarios.md)), on the map Two
Continents. Their `ZX` unit types are made by `ingame.py`, so run it once first: it leaves them in the instance's game folder,
and the DLL it built in `xw-src/`.

```
tadr-cli launch INSTANCE --map "Two Continents" --player 0:1:0:0 --player 1:2:1:1 --dll <xw-src/...>/tdraw.dll
tadr-cli skirmish INSTANCE --mapping mapped --los true
tadr-cli scenario apply INSTANCE src/DDraw/test/extra_weapons/scenarios/battle.json
```

`peewees`, `towers` and `bad-target` are the
[Impure Patch's](https://github.com/Code-Herder/ta-impure-patch) `wpn-peewee4`, `wpn-llt10` and
`wpn-badtgt`; `battle` is its `warlordex-vs-fleet` with units made from stock ones.

## In a mod

`--instance` may be an instance of any mod that keeps the stock units the test builds on (the
light laser tower, the Peewee, the fusion plant, the kbot lab, the A.K. and the others that
`scene_types()` names; the Annihilator's model needs 17 pieces or more). Each made type takes its
base unit's own first weapon. In Escalation the eight lasers must only outdo one tower: its tower
script holds a flag in `FirePrimary` that every `AimPrimary` waits on, and the copies share it.

## The pipe's `weapons`, `fake_shot` and `fake_patch` commands

`tadr-cli pipe NAME weapons all` (debug-pipe builds with the switch on): one line of JSON with the
module's counters, the shots launched by slot, the `ExtraWeaponFired` messages sent, held back,
played and refused, every shot in flight of a unit with more than three (the piece it left from, and how
high above the unit), and every unit with each of its slots (state, weapon, target, reload, heading, pitch,
stock, aimed) and its script's threads (how many, how many busy). `weapons 12 15` gives the units of those indices.

`tadr-cli pipe NAME fake_shot SHOOTER TARGET SLOT WEAPON_ID` sends the other players an
`ExtraWeaponFired` message with those numbers, right or wrong, in the battle room or in play.

`tadr-cli pipe NAME fake_patch` rewrites one instruction of the aim loop (`0x49E4EC`) in its other
encoding: the patch of another DLL, for the module to notice when the next game loads.
