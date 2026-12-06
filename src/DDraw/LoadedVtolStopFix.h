#pragma once

#include "config.h"
#include "tamem.h"

// LoadedVtolStopFix — prevents airborne air transports carrying cargo from landing when Stop is issued.
//
// Root cause in stock TotalA.exe:
//   - VTOL_STANDBY (0x0040F7D0) explicitly checks UnitStruct::FirstTransportedUnit_p (+0x8A) and
//     keeps a loaded air transport hovering at cruise altitude instead of queueing VTOL_LANDIFCAN.
//   - STOP (0x00401C20) checks only `(UnitStateMask & 3) == 2` (airborne) and `UnitTypeMask_0 & 0x800`
//     (VTOL), omitting the `+0x8A == 0` guard. Pressing Stop on a loaded air transport therefore
//     pushes VTOL_LANDIFCAN (0x0040F2A0), which calls COB EndTransport and lands the transport on
//     the ground while its cargo is still attached.
//
// Fix:
//   - Hook STOP at 0x00401C55 (6 bytes, right after the airborne check passes and before allocating
//     VTOL_LANDIFCAN). If `unit->FirstTransportedUnit_p != nullptr`, redirect to STOP's normal
//     completion epilogue (0x00401CB2, returning 5) so the transport transitions cleanly to its
//     DefaultMissionType (VTOL_STANDBY hovers at cruise altitude while loaded).
//
// Simulation impact:
//   - Changes order execution on Stop for loaded air transports; every mod opts in explicitly via
//     LOADED_VTOL_STOP_FIX_ENABLE in config_*.h.

namespace LoadedVtolStopFix
{
	inline bool ShouldSkipStopLanding(const UnitStruct* unit)
	{
		return unit != nullptr && unit->FirstTransportedUnit_p != nullptr;
	}

#if LOADED_VTOL_STOP_FIX_ENABLE
	void Install();
	void Shutdown();
#else
	inline void Install() {}
	inline void Shutdown() {}
#endif
}
