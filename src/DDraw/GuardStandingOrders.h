#pragma once

#include <cstdint>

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
//       * Maneuver (Return Fire / Fire At Will): anchor the leash at the guarded unit's position
//         (guardOrder->AttackTargat->XPos/YPos) with radius unit->UnitType->nManeuverLeashLength.
//         If the guard is already at or beyond the leash radius from the guarded unit, skip chasing
//         (aiming reachable weapons only) so Follow_Ground / VTOL_Follow returns it immediately and
//         repeated hits on the guarded unit can never ratchet the guard outward. Otherwise issue
//         the attack order via FUN_0043B1F0(unit, attacker, 1) (avoiding a stationary Move_Ground
//         detour behind a moving guarded unit), stamp OrderParam3 and LeashOriginX/Z from the
//         guarded unit, and clear any stale 0x10 bit on guardOrder->mask. If FUN_0043B1F0 returns
//         0, redirect to afterCallAddr with Eax = 0 to preserve stock fallback behaviour.
//       * Roam (Return Fire / Fire At Will): call FUN_0043B1F0(unit, attacker, 1) and redirect to
//         afterCallAddr with its return value in Eax, preserving stock behaviour on both success
//         and refusal.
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

	// Matches Attack_Chase (0x004034D2..0x0040351E): OrderParam3 == 0 means unleashed; otherwise
	// the unit is within leash iff floor(hypot(dx, dz)) < nManeuverLeashLength, which for integer
	// coordinates and positive integer leash is exact as dx*dx + dz*dz < leash*leash.
	inline bool IsWithinManeuverLeash(const UnitStruct* unit, const UnitStruct* anchor)
	{
		if (unit == nullptr || unit->UnitType == nullptr || anchor == nullptr)
			return false;

		const std::int64_t leash = static_cast<std::int64_t>(unit->UnitType->nManeuverLeashLength);
		if (leash <= 0)
			return true;

		const std::int64_t dx =
			static_cast<std::int64_t>(static_cast<short>(unit->XPos)) -
			static_cast<std::int64_t>(static_cast<short>(anchor->XPos));
		const std::int64_t dz =
			static_cast<std::int64_t>(static_cast<short>(unit->YPos)) -
			static_cast<std::int64_t>(static_cast<short>(anchor->YPos));
		return (dx * dx + dz * dz) < (leash * leash);
	}

	inline bool ApplyManeuverLeash(
		const UnitStruct* unit,
		const UnitStruct* anchor,
		const UnitOrdersStruct* previousHead,
		UnitOrdersStruct* newHead)
	{
		if (unit == nullptr || unit->UnitType == nullptr || anchor == nullptr
			|| newHead == nullptr || newHead == previousHead)
		{
			return false;
		}

		newHead->OrderParam3 = static_cast<int>(unit->UnitType->nManeuverLeashLength);
		newHead->LeashOriginX = static_cast<short>(anchor->XPos);
		newHead->LeashOriginZ = static_cast<short>(anchor->YPos);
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
