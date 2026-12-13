#pragma once

#include "config.h"

#if BALLISTIC_DIVZERO_GUARD_ENABLE

// UnitScript_FireWeaponBallistic 0x49CDE0 computes the shell's horizontal speed
// h = MulCos(slot pitch, weaponvelocity) (0x49CE99) and, for a burnblow weapon, its end time
// GameTime + hypot(origin - target) / h (idiv ebp at 0x49CF19). MulCos 0x4B7123 reads a 512-step
// table whose entries 0 and 256 are 0, so every pitch in 0x3FE0-0x405F or 0xBFE0-0xC05F gives h = 0
// at any speed and the divide faults.
//
// One splice, at 0x49CE4F, before the function first reads the pitch (0x49CE57): when the weapon is
// burnblow and MulCos(pitch, weaponvelocity) is 0 -- exactly the shots that would fault -- the slot
// pitch is moved to the nearest angle whose table entry is not 0, on the side where h > 0: 0x3FDF
// for a pitch below 0x8000, 0xC060 otherwise. The function then runs unchanged on that pitch. Every
// other shot is bit-identical.
//
// The pitch is written back to the slot, not kept in a register, because the fire packet (0x0D) reads
// the slot's pitch after this function returns (0x49D822). Peers therefore receive a pitch they can
// fire, including peers without this module. Every receive path -- the engine's 0x49D44E and the
// recorder's ReceiveWeaponFiredPatched -- runs this same function, so a received in-band pitch is
// moved the same way.
//
// Not covered: a weapon whose stored speed is below 41 (TDF weaponvelocity below 0.019), where the
// replacement pitch's table entry (101) still rounds to h = 0; that shot faults as before.
//
// Install() patches nothing unless every checked span holds the expected bytes, and reads the splice
// back; on any mismatch it logs DISABLED and leaves the engine untouched.

namespace BallisticDivZeroGuard
{
	// Idempotent.
	void Install();
	void Shutdown();
}

#endif // BALLISTIC_DIVZERO_GUARD_ENABLE
