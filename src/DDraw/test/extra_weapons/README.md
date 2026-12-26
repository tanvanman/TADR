# More than three weapons a unit, tested in a running game

`ingame.py` plays the games below one after the other with `tadr-cli`
([tadr-drive](../../../../.agents/skills/tadr-drive/SKILL.md)) and prints one line a check.

```
python3 src/DDraw/test/extra_weapons/ingame.py --game <an OTA game folder>   # the first time: makes the instance xw-ota
python3 src/DDraw/test/extra_weapons/ingame.py                               # builds the DLL, plays the first two games
python3 src/DDraw/test/extra_weapons/ingame.py --join <a second instance>    # and the two network games
python3 src/DDraw/test/extra_weapons/ingame.py --only extended --no-build    # one game, the DLL as last built
python3 src/DDraw/test/extra_weapons/ingame.py --instance <an Escalation instance>
```

It exits with 0 when every check passed, 1 when one failed, 2 when the run itself broke. The
replies, the scenarios and the report are left in `extra_weapons/` in the instance's folder
(`--out` to change it). The two games without `--join` take about a minute and a half, all five
under three minutes.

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

**`extended`.** Three unit types are made on the fly from stock ones, their `.fbi` with more
weapons and their `.cob` with the first weapon's scripts copied for each (`cobclone.py`):

| type | made from | what it is |
|---|---|---|
| `ZXT8` | the light laser tower | eight lasers, `Weapon1` to `Weapon8` |
| `ZXK4` | the Peewee | a second gun in `Weapon4`: a weapon on the arm of a unit that walks |
| `ZXK4B` | the Peewee | the same with a `w4_badTargetCategory` |

They stand beside stock units with the same targets. The checks: each of the eight slots fires and
together they do the harm of eight towers; the Peewee's fourth weapon fires and two guns do the
harm of two; a weapon with a bad-target category leaves the building its unit is ordered to attack
and takes the one beside it; an order to attack reaches the slots as the engine's does; no slot
number past a unit's count, no slot at a wrong address.

**The saved game**, at the end of `extended`. The game is saved from its own menu, ended, and the
save loaded in a game started afresh. It must reach play with no crash, the tower must have its
eight slots, and weapons 4 and up must fire again: at will for the Peewee, and for the tower once
its order is given again.

**`network`, with `--join NAME`.** `NAME` is a second instance of the same game; a network game
needs DirectPlay, as [tadr-drive's multiplayer page](../../../../.agents/skills/tadr-drive/references/multiplayer.md)
says. Both machines run the DLL with the switch on. The eight lasers are the host's and their
target the joiner's: the joiner must have the tower with its eight slots and the same checksum for
the type, every shot of weapons 4 to 8 must leave the host as an `ExtraWeaponFired` message and be
played by the joiner, the joiner's building must take the harm of eight lasers, and the two games
must agree on every unit (`tadr-cli mp check`).

**`mismatch`, with `--join NAME`.** The host has the switch on and the joiner the same sources
with it off, both with `ZXT8` in their folders. The game must start, the type must be in neither
machine's game, stock units must be made on both, the two games must agree and neither may crash.

## In a mod

`--instance` may be an instance of any mod that keeps the stock units the test builds on (the
light laser tower, the Peewee, the fusion plant, the kbot lab, the A.K.). Each made type takes its
base unit's own first weapon. In Escalation the eight lasers must only outdo one tower: its tower
script holds a flag in `FirePrimary` that every `AimPrimary` waits on, and the copies share it.

## The pipe's `weapons` command

`tadr-cli pipe NAME weapons all` (debug-pipe builds with the switch on): one line of JSON with the
module's counters, the shots launched by slot, the `ExtraWeaponFired` messages sent, held back and
played, and every unit with each of its slots (state, weapon, target, reload, heading, pitch,
stock, aimed). `weapons 12 15` gives the units of those indices.
