# More than three weapons a unit

https://github.com/user-attachments/assets/c4df59a4-0c18-489d-a78a-868914774f5f

*A tank with nine weapons, made for the film and part of no mod, in a build with
`EXTRA_WEAPONS_ENABLE 1`, drawn by the Vulkan renderer. The feature is off in every
mod's build for now. Besides `Weapon4=` a weapon needs its functions in the unit's script:
[below](#in-the-units-script).*

Total Annihilation gives a unit three weapons. With `EXTRA_WEAPONS_ENABLE` a unit can have sixteen.
The switch is 0 in every mod's `config_<mod>.h`; a mod that wants it sets it to 1 in its own file.
It needs `FAST_SIMULATION_ENABLE` and `COB_INTERPRETER_ENABLE`, which every mod has on.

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

The four functions of a fourth weapon on a turret of its own, in BOS, for a model with the pieces
`turret2`, `sleeve2` and `flare2` (and `hide flare2;` in the unit's `Create`):

```c
#define SIG_AIM4  16        // a signal of its own: each weapon needs one

// Turn the second turret to the target, and answer 1 once it is there.
AimWeapon4(heading, pitch)
{
    signal SIG_AIM4;            // a newer aim ends the one before
    set-signal-mask SIG_AIM4;
    turn turret2 to y-axis heading speed <180>;
    turn sleeve2 to x-axis (0 - pitch) speed <90>;
    wait-for-turn turret2 around y-axis;
    wait-for-turn sleeve2 around x-axis;
    return (1);
}

// Runs at each shot. Keep it short: it holds a thread, and while it runs over the
// weapon's reload time the next shot's holds another.
FireWeapon4()
{
    show flare2;
    sleep 100;
    hide flare2;
}

// The piece the shot leaves from.
QueryWeapon4(piecenum)
{
    piecenum = flare2;
}

// The piece the aim is measured from.
AimFromWeapon4(piecenum)
{
    piecenum = turret2;
}
```

A weapon that does not turn answers `return (1);` at once.

**A unit's script has ten threads, and two more for each weapon past the third**: twelve with four
weapons, thirty-six with sixteen. (The engine gives every unit eight.) A weapon written as above
takes two: one while it aims, or waits to turn the gun back, and one while its fire script runs. The
other four are for everything else, such as smoke and walking, and for the third a weapon has for a
moment at each shot, until its new aim has ended the one before. The number comes from the
script file, by the highest N it has an `AimWeaponN` or a `FireWeaponN` for, so name them for the
weapons the unit has.

A script can still use them all, with fire scripts longer than the reload time or loops of its own.
While no thread is free no weapon of the unit aims or fires: it is put off to the next tick. A
different weapon goes first each tick, so every weapon gets its turn, but the unit fires more slowly
than its reload times say.

Measured with light lasers, the damage a second of sixteen on one unit, in towers of one laser:

| unit | with the engine's eight threads | as it is |
|---|---|---|
| sixteen lasers on one turret, the stock scripts copied | 12.5 | 16.0 |
| sixteen guns that each turn a part of their own | 3.4 | 15.9 |

A script made by copying one weapon's functions for each new weapon also copies what they share:
Escalation's light laser tower holds a flag for 800 ms in `FirePrimary` that `AimPrimary` waits on,
and eight copies of it take turns at one shot every 800 ms, however many threads there are.

## How the weapons pick targets

As the second and third always did:

- An order to attack a unit names the target to weapon 1. The others pick their own, which may be
  the same one, when the unit fires at will; on hold fire they stay idle.
- An order to attack the ground gives the point to weapons 1 and 2 and to every weapon from 4.
  Weapon 3 does not get it: that is the engine's rule for the third slot, kept.
- An aircraft's attack orders give their target, a unit or the ground, to weapon 1 alone. Its others
  only fire at what they pick themselves.
- How near the unit goes for that is up to the first two. A shorter weapon from 4 on shoots
  when it can reach the point, and stays silent when it cannot.
- A weapon with `wN_badTargetCategory` picks a unit of that category only when nothing else is in
  its reach.
- A unit that is hit turns its idle weapons on the attacker: the first three as the engine has it. A
  weapon from 4 on picks its own target when the unit fires at will, and takes the attacker when
  there is no other; on return fire it takes the attacker. So a unit with many weapons, hit from
  all sides, does not spend them all on one enemy.
- Hold fire, stop and paralysis take the target from all of them.

## Limits

- **Sixteen weapons a unit.**
- **A unit needs one of its first three weapons.** The engine marks a type whose `Weapon1` to
  `Weapon3` are all empty as unable to attack, whatever `Weapon4` and later name.
- **The HUD shows the first three weapons**: their reload bars, the range rings of a selected unit
  and a stockpile's progress.
- **A saved game keeps three weapons a unit.** When it is loaded the others start as a new unit's
  do: no target, no reload under way. They pick targets again by themselves; a unit that was
  attacking the ground on hold fire may need its order again. Its scripts go on where they were, in
  every thread.
- **A weapon that waits for its own order** (`commandfire=1`, a D-gun) belongs in the third slot,
  the one that order fires. Past it, it never fires for a person's units; the computer player's
  units fire it at will, as they do in the first three.
- **A stockpile weapon** (`stockpile=1`) belongs in one of the first three slots. The order that
  builds its ammunition knows three, and this was not tried past them.
- **A dropped weapon** (`dropped=1`, a bomb) belongs on a unit that moves. The engine crashes when a
  building drops one, from any slot, the first three included. It never picks a target of its own, so
  a bomber's bomb belongs in `Weapon1`, the one its orders aim.
- **TADR's other features that read a unit's weapons read the first three**: `ReloadBars`,
  `UnitStatusCounters`, `UnitMinimap`, `ChallengeResponse`, `ExternQuickKey` (which aircraft count as
  armed), `FactoryPrequeue` (Escalation; a factory with a stockpile weapon can't be selected while it is
  built), and `GuardStandingOrders` (ProTA, TA Zero), which aims the first three.
- **Another DLL's patches of the engine's aim code.** For a unit with more than three weapons the
  module runs the aim loop itself. At the menu, and each time a game loads its units, it checks
  whether another DLL has patched that loop, the lob solver or the slot setup's calls. If one has,
  it says so in the log and every unit has three weapons until the game is closed; in a network
  game the types with more are then left out for everyone. The recorder DLLs TADR ships patch none
  of these; some plugins in the recorders' sources would.

## In a network game

- **Every player needs the same build with the switch on.** A type that names `Weapon4` or later
  has a different checksum in a game without the switch, and the engine leaves such a type out of
  the game on every machine before it starts. The game is played without that unit. It can still
  fall out of step: a script of any other unit that needs a ninth thread gets one only where the
  switch is on.
- A shot of weapon 4 or later is told to the other players in a message of its own
  (`ChatHijackId::ExtraWeaponFired`), never in the engine's fired-weapon packet, which a game
  without the switch would read wrongly. The handler is registered to run in a
  recording's playback and for a watcher, as TADR's other fired-weapon message is; playing a
  recording back was not tried.

## Testing it

`src/DDraw/test/extra_weapons/ingame.py` builds the DLL with the switch on from a copy of the
sources and plays up to twelve games with `tadr-cli`, six in a skirmish and six between two
machines. The situations are scenario files that can be played by hand as well:
[its README](../src/DDraw/test/extra_weapons/README.md).
