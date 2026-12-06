#pragma once

#include "config.h"
#include "tamem.h"

// TransportUnloadOrientationFix — clears inherited carrier pitch/roll tilt when a carried unit is
// detached onto the ground or water surface.
//
// Root cause in stock TotalA.exe:
//   - While a unit is transported, FUN_0043D6D0 copies the carrier's full 3D orientation
//     (Turn.X pitch @+0x64, Turn.Y yaw @+0x66, Turn.Z roll @+0x68) onto the carried unit every tick.
//   - When unloaded onto the ground (AttachUnit_Apply @0x0048AB70 with carrier == NULL and layer == 1),
//     the engine updates the unit's altitude on the next tick in SnapUnitToTerrain (0x0048A870), but:
//       * Upright=1 units (Kbots, Commanders; UnitTypeMask_0 bit 20) and Floater=1 units (bit 19)
//         take early returns that update altitude only and never zero Turn.X / Turn.Z, leaving the
//         unit permanently tipped over at the carrier's release pitch/bank angle.
//       * Non-upright vehicles whose drop cell fails the passability check on the detach tick also
//         skip FUN_0048A490 and keep the carrier's bank angle until moved.
//
// Fix:
//   - Hook the detach-only branch of AttachUnit_Apply at 0x0048ACAF (6 bytes, reached only when
//     carrier == NULL, before TransporterUnit_p is cleared at 0x0048ACD2; disjoint from
//     UnitActions.pas at 0x0048A8B9 and attach-side hooks at 0x0048AC88 / 0x0048AD25).
//   - When a currently carried unit (`cargo->TransporterUnit_p != nullptr`) is detached to ground /
//     surface (`(packet[6] & 3) == 1`), zero `cargo->Turn.X` and `cargo->Turn.Z` while preserving
//     `cargo->Turn.Y` (yaw). Non-upright vehicles dropped on slopes still recompute terrain pitch/roll
//     in FUN_0048A490 on the next tick, while Upright=1 / Floater=1 units stand straight upright.
//   - Air repair pad takeoffs pass `layer == 2` (airborne) and are left untouched.

namespace TransportUnloadOrientationFix
{
	const unsigned char kMovementLayerGround = 1u;
	const unsigned char kMovementLayerMask = 3u;

	inline bool ShouldResetTiltOnDetach(const UnitStruct* cargo, unsigned char detachLayerFlags)
	{
		if (!cargo || cargo->TransporterUnit_p == nullptr)
			return false;
		return (detachLayerFlags & kMovementLayerMask) == kMovementLayerGround;
	}

	inline void ResetPitchAndRollOnDetach(UnitStruct* cargo, unsigned char detachLayerFlags)
	{
		if (!ShouldResetTiltOnDetach(cargo, detachLayerFlags))
			return;
		cargo->Turn.X = 0;
		cargo->Turn.Z = 0;
	}

#if TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE
	void Install();
	void Shutdown();
#else
	inline void Install() {}
	inline void Shutdown() {}
#endif
}
