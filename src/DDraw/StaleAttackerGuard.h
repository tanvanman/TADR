#pragma once

#include "config.h"
#include "tamem.h"

// StaleAttackerGuard — prevents guarding units from chasing unrelated units whose slot recycled
// a dead attacker's UnitStruct address in UnitStruct::Attacker_p (+0xF0).
//
// Root cause in stock TotalA.exe:
//   - ApplyUnitDamage (0x00489CE0) stores a raw UnitStruct* in victim->Attacker_p (+0xF0). Unlike
//     UnitOrdersStruct::AttackTargat (+0x16), Attacker_p is not registered on TargetObserverList_p
//     (+0xA2), and ApplyUnitDeath (0x004866D0) never clears other units' Attacker_p pointers when
//     an attacker dies.
//   - When that attacker's freed UnitStruct slot is later reused by CreateUnit (0x00485F50) for a
//     new enemy unit anywhere on the map, any surviving unit's stale Attacker_p now points at the
//     new live enemy unit.
//   - Meanwhile, a Follow_Ground (0x00406300) or VTOL_Follow (0x0040FBE0) order suspended behind
//     HelpBuild / RepairUnit / Attack_Chase keeps its 0x10 attacked-event bit latched in
//     UnitOrdersStruct::mask (+0x4E) across timer wakeups (RunOrders 0x0043B7C0 only clears
//     `~pending`, leaving 0x10 set while WakeMask == 1). When the guard order later re-arms
//     WakeMask |= 0x18, the next tick fires retaliation against the recycled slot.
//
// Fix:
//   1. Hook ApplyUnitDeath at 0x00486D7A (6 bytes, immediately after ClearUnitRefs at 0x00486D75
//      and after all legitimate reads of victim->Attacker_p for cargo damage, kill attribution,
//      and reclaim refund): walk [BeginUnitsArray_p .. EndOfUnitsArray_p] (inclusive) and null
//      every Attacker_p that points to the dying unit.
//   2. Hook FollowGroundOrder at 0x00406381 (6 bytes) and VtolFollowOrder at 0x0040FD29 (6 bytes):
//      require Attacker_p to be non-null, alive (UnitStateMask bit 28 / 0x10000000), and typed
//      (UnitID != 0). Otherwise clear any stale Attacker_p and stale 0x10 bit in order->mask and
//      skip directly to the repair/assist/follow branch (0x004064C2 / 0x0040FE68).
//
// Simulation & mixed-version impact:
//   - Changes order execution when a stale/recycled attacker pointer would otherwise trigger
//     retaliation, so every mod chooses it explicitly via STALE_ATTACKER_GUARD_ENABLE in config_*.h.
//   - RunOrders (0x0043B7C0) only executes for locally owned/AI units (controller 1 or 2), and
//     ApplyUnitDeath receives the authoritative killer slot in packet 0x0C, so this is compatible
//     with mixed-version multiplayer games and existing recordings.

namespace StaleAttackerGuard
{
	inline bool IsLiveAttacker(const UnitStruct* attacker)
	{
		return attacker != nullptr
			&& (attacker->UnitSelected & 0x10000000u) != 0
			&& attacker->UnitID != 0;
	}

	inline unsigned ClearAttackerReferences(TAdynmemStruct* taPtr, const UnitStruct* victim)
	{
		if (taPtr == nullptr || victim == nullptr)
			return 0;

		UnitStruct* const begin = taPtr->BeginUnitsArray_p;
		UnitStruct* const end = taPtr->EndOfUnitsArray_p;
		if (begin == nullptr || end == nullptr || begin > end)
			return 0;

		unsigned cleared = 0;
		for (UnitStruct* u = begin; u <= end; ++u)
		{
			if (u->Attacker_p == victim)
			{
				u->Attacker_p = nullptr;
				++cleared;
			}
		}
		return cleared;
	}

	inline bool SanitizeGuardAttacker(UnitStruct* guardedUnit, UnitOrdersStruct* guardOrder)
	{
		if (guardedUnit == nullptr)
			return false;

		UnitStruct* const attacker = guardedUnit->Attacker_p;
		if (IsLiveAttacker(attacker))
			return true;

		if (attacker != nullptr)
			guardedUnit->Attacker_p = nullptr;
		if (guardOrder != nullptr)
			guardOrder->mask &= ~0x10u;
		return false;
	}

#if STALE_ATTACKER_GUARD_ENABLE
	void Install();
	void Shutdown();
#else
	inline void Install() {}
	inline void Shutdown() {}
#endif
}
