# More than three weapons a unit

Total Annihilation gives a unit three weapons. With `EXTRA_WEAPONS_ENABLE` a unit can have sixteen.
The switch is 0 in every mod's `config_<mod>.h`; a mod that wants it sets it to 1 in its own file.
It needs `FAST_SIMULATION_ENABLE`, which every mod has on.

The code is `src/DDraw/ExtraWeapons.cpp`, a port of the
[[Impure GitHub] extra-weapons module](https://github.com/Code-Herder/ta-impure-patch). Its header
says how it works; this page is for the author of a unit.

## In the unit's FBI

```
Weapon1=ARM_LIGHTLASER;
Weapon2=ARM_LIGHTLASER;
Weapon3=ARM_LIGHTLASER;
Weapon4=ARM_LIGHTLASER;
Weapon5=ARMTRUCK_ROCKET;
w5_badTargetCategory=VTOL;
```

- `Weapon4=` to `Weapon16=` name weapons as `Weapon1=` to `Weapon3=` do. A number may be left out:
  `Weapon5` alone makes a unit of five slots, the fourth empty.
- `wN_badTargetCategory=` is weapon N's own, for N from 4. The first three keep the engine's keys
  (`wpri_`, `wsec_`, `wspe_badTargetCategory`).
- Everything else about a weapon is in its own TDF and holds for any slot.

## In the unit's script

A weapon past the third is asked what the first three are asked, under these names:

| weapon | aim | fire | where the shot leaves | where it aims from |
|---|---|---|---|---|
| 1 | `AimPrimary` | `FirePrimary` | `QueryPrimary` | `AimFromPrimary` |
| 2 | `AimSecondary` | `FireSecondary` | `QuerySecondary` | `AimFromSecondary` |
| 3 | `AimTertiary` | `FireTertiary` | `QueryTertiary` | `AimFromTertiary` |
| N, from 4 | `AimWeaponN` | `FireWeaponN` | `QueryWeaponN` | `AimFromWeaponN` |

Write the names exactly as here, letter case included: the engine matches a script's name byte
for byte. They take and give what the first three do: `AimWeapon4(heading, pitch)` returns 1 when the barrel
is there, and the weapon fires once it has. `TargetCleared` and `SetMaxReloadTime` are the unit's,
as before.

**A unit's script has eight threads**, for everything it runs. Each weapon needs one while it aims
and one while its fire script runs, so a unit with many weapons must keep those scripts short and
must not hold a thread for each weapon. When no thread is free an aim script cannot start; the
weapon is asked again at the next tick, and a different weapon goes first each tick, so every
weapon gets its turn, but the unit fires more slowly than its reload times say. A script made by
copying one weapon's functions for each new weapon also copies what they share: Escalation's light
laser tower holds a flag for 800 ms in `FirePrimary` that `AimPrimary` waits on, and eight copies
of it take turns at one shot every 800 ms.

## How the weapons pick targets

As the second and third always did:

- An order to attack a unit names the target to weapon 1. The others pick their own, which may be
  the same one, when the unit fires at will; on hold fire they stay idle.
- An order to attack the ground gives the point to weapons 1 and 2 and to every weapon from 4.
  Weapon 3 does not get it: that is the engine's rule for the third slot, kept.
- A weapon with `wN_badTargetCategory` never picks a unit of that category itself.

## Limits

- **Sixteen weapons a unit.**
- **A unit needs one of its first three weapons.** The engine marks a type whose `Weapon1` to
  `Weapon3` are all empty as unable to attack, whatever `Weapon4` and later name.
- **The HUD shows the first three weapons**: their reload bars, the range rings of a selected unit
  and a stockpile's progress.
- **A saved game keeps three weapons a unit.** When it is loaded the others start as a new unit's
  do: no target, no reload under way. They pick targets again by themselves; a unit that was
  attacking the ground on hold fire may need its order again.
- **A stockpile weapon** (`stockpile=1`) belongs in one of the first three slots. The order that
  builds its ammunition knows three, and this was not tried past them.
- **TADR's other features that read a unit's weapons read the first three**: `ReloadBars`,
  `UnitStatusCounters`, `UnitMinimap`, `ChallengeResponse`, and `GuardStandingOrders` (ProTA,
  TA Zero), which aims the first three.
- **Another DLL's patches of the engine's aim code.** For a unit with more than three weapons the
  module runs the aim loop itself, so it does not install where another DLL has patched that
  loop, the lob solver or the slot setup's calls, and says so in the log; every unit then has
  three weapons. The recorder DLLs TADR ships patch none of these; some plugins in the recorder's
  source would.

## In a network game

- **Every player needs the same build with the switch on.** A type that names `Weapon4` or later
  has a different checksum in a game without the switch, and the engine leaves such a type out of
  the game on every machine before it starts. The game is played without that unit, and stays in
  step.
- A shot of weapon 4 or later is told to the other players in a message of its own
  (`ChatHijackId::ExtraWeaponFired`), never in the engine's fired-weapon packet, which a game
  without the switch would read wrongly. The handler is registered to run in a
  recording's playback and for a watcher, as TADR's other fired-weapon message is; playing a
  recording back was not tried.

## Testing it

`src/DDraw/test/extra_weapons/ingame.py` builds the DLL with the switch on from a copy of the
sources and plays up to five games with `tadr-cli`:
[its README](../src/DDraw/test/extra_weapons/README.md).
