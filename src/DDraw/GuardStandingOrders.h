#pragma once

#include "config.h"
#include "tamem.h"

// GuardStandingOrders — makes guard retaliation in Follow_Ground (0x00406300) and VTOL_Follow
// (0x0040FBE0) respect the guarding unit's standing fire and movement orders.
//
// Root cause in stock TotalA.exe:
//   - FollowGroundOrder (0x004063F1) and VtolFollowOrder (0x0040FD97) are the only two callers in
//     the executable that pass param_3 = 1 (`force`) to FUN_0043B1F0 (0x0043B1F0).
//   - param_3 = 1 bypasses Hold Fire (UnitStateMask bits 20-21 == 0), Hold Position (bits 18-19
//     == 0), and the Maneuver leash block (bits 18-19 == 1, nManeuverLeashLength at UnitDef+0x214).
//   - As a result, any live attacker hitting a guarded factory or unit (e.g., a nuke silo, Bertha,
//     retreating bomber, or raider) causes a guarding Commander or escort to ignore Hold Position,
//     Hold Fire, and Maneuver leash, chasing with radius = 0 across the entire map.
//
// Fix:
//   - Splice the 9-byte FUN_0043B1F0(unit, attacker, 1) call sites at 0x004063F1 (Follow_Ground)
//     and 0x0040FD97 (VTOL_Follow). All exit paths redirect past the displaced relative `call`
//     (to 0x004063FA/0x004064C2 and 0x0040FDA0/0x0040FE68):
//       * Hold Fire: do not chase and do not assign weapon targets.
//       * Hold Position (Return Fire / Fire At Will): do not chase; assign free non-commandfire
//         weapons that can reach `attacker` (matching ReactToAttack @0x00406F80).
//       * Maneuver (Return Fire / Fire At Will): issue the attack order via FUN_0043B1F0(unit,
//         attacker, 1) without inserting a redundant stationary Move_Ground(&unit->pos) detour,
//         then stamp OrderParam3 = unit->UnitType->nManeuverLeashLength and LeashOriginX/Z from
//         unit->XPos/YPos so Attack_Chase / VTOL attack orders abort at the leash limit and
//         immediately resume Follow_Ground / VTOL_Follow back to the guarded unit.
//       * Roam (Return Fire / Fire At Will): issue unleashed attack order as in stock.
//
// Simulation & mixed-version impact:
//   - Changes guard retaliation behaviour against live attackers, so every mod chooses it
//     explicitly via GUARD_STANDING_ORDERS_ENABLE in config_*.h.
//   - RunOrders (0x0043B7C0) executes only on locally owned/AI units (controller 1 or 2), so
//     mixed-version multiplayer games and existing recordings remain compatible.

namespace GuardStandingOrders
{
	enum class Action
	{
		SkipAll,
		AimWeaponsOnly,
		ChaseLeashed,
		ChaseUnleashed
	};

	inline Action ClassifyStandingOrders(unsigned int unitStateMask)
	{
		const unsigned int fireOrder = (unitStateMask & 0x00300000u) >> 20;
		if (fireOrder == 0)
			return Action::SkipAll;

		const unsigned int moveOrder = (unitStateMask & 0x000C0000u) >> 18;
		if (moveOrder == 0)
			return Action::AimWeaponsOnly;
		if (moveOrder == 1)
			return Action::ChaseLeashed;
		return Action::ChaseUnleashed;
	}

	inline bool ApplyManeuverLeash(
		const UnitStruct* unit,
		const UnitOrdersStruct* previousHead,
		UnitOrdersStruct* newHead)
	{
		if (unit == nullptr || unit->UnitType == nullptr || newHead == nullptr || newHead == previousHead)
			return false;

		newHead->OrderParam3 = static_cast<int>(unit->UnitType->nManeuverLeashLength);
		newHead->LeashOriginX = static_cast<short>(unit->XPos);
		newHead->LeashOriginZ = static_cast<short>(unit->YPos);
		return true;
	}

#if GUARD_STANDING_ORDERS_ENABLE
	void Install();
	void Shutdown();
#else
	inline void Install() {}
	inline void Shutdown() {}
#endif
}
