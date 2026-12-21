#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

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
//   1. Maintain a slot-indexed reverse list (AttackerTracker) of which units currently point to
//      each attacker in UnitStruct::Attacker_p (+0xF0), updated in O(1) at the two non-null
//      writers for surviving units: ApplyUnitDamage (0x00489DBA, 6 bytes) and LoadUnit save-game
//      restore (0x00487212, 6 bytes).
//   2. Hook ApplyUnitDeath at 0x00486D7A (6 bytes, immediately after ClearUnitRefs at 0x00486D75
//      and after the dying unit's own reads of victim->Attacker_p for cargo damage, kill
//      attribution, and reclaim refund): walk only the reverse list for the dying unit and null
//      each referencing unit's Attacker_p, bounding mass wipeouts (such as KillAllForPlayer) to
//      O(active Attacker_p edges) instead of O(N^2) full-array scans.
//      Note on death-packet killer slot: UNITS_Send_UnitDeath (0x0048662E) reads victim->Attacker_p
//      to populate the 0x0C packet's killer slot. If the killer's own ApplyUnitDeath runs between
//      a victim taking fatal damage and its 0x0C packet being sent, victim->Attacker_p is already
//      nulled and the 0x0C packet carries killer slot 0. Receivers then skip incrementing the dead
//      killer's unit kill count and any reclaim refund for that death; player-level kill credit
//      (+0xF4) is unaffected, and every client processes the same 0x0C packet so this cannot desync.
//   3. Hook FollowGroundOrder at 0x00406381 (6 bytes) and VtolFollowOrder at 0x0040FD29 (6 bytes):
//      require Attacker_p to be non-null, alive (UnitStateMask bit 28 / 0x10000000), and typed
//      (UnitID != 0). If Attacker_p is non-null but dead/untyped, clear both Attacker_p and the
//      stale 0x10 bit in order->mask. In either non-live case (null or stale), skip directly to
//      the repair/assist/follow branch (0x004064C2 / 0x0040FE68); when Attacker_p is already null,
//      order->mask is left untouched so Follow_Ground / VTOL_Follow keep stock's wake timing.
//
// Other readers & mixed-version impact:
//   - Clearing Attacker_p on death also affects other readers of UnitStruct::Attacker_p:
//       * The recorder's COB extension ATTACKER_ID (134, src/Recorder/plugins/COB_extensions.pas:576
//         -> TA_MemUnits.pas:294) returns 0 instead of a dead or recycled attacker's ID.
//       * The recorder's death statistics read the killer slot from the 0x0C packet, so they log
//         killer 0 when a killer dies before the victim's 0x0C packet is sent.
//   - Changes simulation/order behaviour and COB ATTACKER_ID results, so every mod chooses it
//     explicitly via STALE_ATTACKER_GUARD_ENABLE in config_*.h. Because a unit script querying
//     ATTACKER_ID can observe a different value than on the previous release, all players in a
//     multiplayer game must use the same build when this switch is enabled.

namespace StaleAttackerGuard
{
	inline bool IsLiveAttacker(const UnitStruct* attacker)
	{
		return attacker != nullptr
			&& (attacker->UnitSelected & 0x10000000u) != 0
			&& attacker->UnitID != 0;
	}

	// Slot-indexed reverse index: attacker slot -> doubly-linked list of victim slots whose
	// Attacker_p points to that attacker. Zero per-hit heap allocations and O(1) link/unlink.
	class AttackerTracker
	{
	public:
		static const int kMaxTrackedSlots = 1 << 20;

		void Reset()
		{
			m_begin = nullptr;
			m_count = 0;
			m_head.clear();
			m_prev.clear();
			m_next.clear();
			m_attacker.clear();
		}

		void OnSetAttacker(
			TAdynmemStruct* taPtr,
			const UnitStruct* victim,
			const UnitStruct* attacker)
		{
			if (!EnsureSynced(taPtr))
				return;

			const int victimIdx = SlotIndex(victim);
			if (victimIdx < 0)
				return;

			const int attackerIdx = (attacker != nullptr) ? SlotIndex(attacker) : -1;
			if (m_attacker[victimIdx] == attackerIdx)
				return;

			UnlinkVictim(victimIdx);
			if (attackerIdx >= 0)
				LinkVictim(victimIdx, attackerIdx);
		}

		unsigned ClearAttackerReferences(TAdynmemStruct* taPtr, const UnitStruct* victim)
		{
			if (victim == nullptr || !EnsureSynced(taPtr))
				return 0;

			const int victimIdx = SlotIndex(victim);
			if (victimIdx < 0)
				return 0;

			// The dying unit no longer needs to remain in its own attacker's list.
			UnlinkVictim(victimIdx);

			unsigned cleared = 0;
			if (m_begin[victimIdx].Attacker_p == victim)
			{
				m_begin[victimIdx].Attacker_p = nullptr;
				++cleared;
			}

			int cur = m_head[victimIdx];
			m_head[victimIdx] = -1;
			while (cur != -1)
			{
				const int next = m_next[cur];
				m_prev[cur] = -1;
				m_next[cur] = -1;
				m_attacker[cur] = -1;

				if (m_begin[cur].Attacker_p == victim)
				{
					m_begin[cur].Attacker_p = nullptr;
					++cleared;
				}
				cur = next;
			}
			return cleared;
		}

	private:
		bool EnsureSynced(TAdynmemStruct* taPtr)
		{
			if (taPtr == nullptr)
				return false;

			UnitStruct* const begin = taPtr->BeginUnitsArray_p;
			UnitStruct* const end = taPtr->EndOfUnitsArray_p;
			if (begin == nullptr || end == nullptr || begin > end)
				return false;

			const std::ptrdiff_t countDiff = (end - begin) + 1;
			if (countDiff <= 0 || countDiff > kMaxTrackedSlots)
				return false;

			const int count = static_cast<int>(countDiff);
			if (m_begin == begin && m_count == count)
				return true;

			m_begin = begin;
			m_count = count;
			m_head.assign(static_cast<std::size_t>(count), -1);
			m_prev.assign(static_cast<std::size_t>(count), -1);
			m_next.assign(static_cast<std::size_t>(count), -1);
			m_attacker.assign(static_cast<std::size_t>(count), -1);

			// One-time bootstrap scan when the unit array is first observed or reallocated.
			for (int i = 0; i < count; ++i)
			{
				const UnitStruct* const att = begin[i].Attacker_p;
				if (att != nullptr)
				{
					const int attackerIdx = SlotIndex(att);
					if (attackerIdx >= 0)
						LinkVictim(i, attackerIdx);
				}
			}
			return true;
		}

		int SlotIndex(const UnitStruct* ptr) const
		{
			if (ptr == nullptr || m_begin == nullptr || m_count <= 0)
				return -1;

			const std::uintptr_t baseAddr = reinterpret_cast<std::uintptr_t>(m_begin);
			const std::uintptr_t ptrAddr = reinterpret_cast<std::uintptr_t>(ptr);
			if (ptrAddr < baseAddr)
				return -1;

			const std::uintptr_t byteOffset = ptrAddr - baseAddr;
			if ((byteOffset % sizeof(UnitStruct)) != 0)
				return -1;

			const std::uintptr_t index = byteOffset / sizeof(UnitStruct);
			if (index >= static_cast<std::uintptr_t>(m_count))
				return -1;

			return static_cast<int>(index);
		}

		void UnlinkVictim(int victimIdx)
		{
			const int oldAttacker = m_attacker[victimIdx];
			if (oldAttacker < 0)
				return;

			const int prev = m_prev[victimIdx];
			const int next = m_next[victimIdx];
			if (prev != -1)
				m_next[prev] = next;
			else
				m_head[oldAttacker] = next;

			if (next != -1)
				m_prev[next] = prev;

			m_prev[victimIdx] = -1;
			m_next[victimIdx] = -1;
			m_attacker[victimIdx] = -1;
		}

		void LinkVictim(int victimIdx, int attackerIdx)
		{
			const int oldHead = m_head[attackerIdx];
			m_prev[victimIdx] = -1;
			m_next[victimIdx] = oldHead;
			if (oldHead != -1)
				m_prev[oldHead] = victimIdx;
			m_head[attackerIdx] = victimIdx;
			m_attacker[victimIdx] = attackerIdx;
		}

		UnitStruct* m_begin = nullptr;
		int m_count = 0;
		std::vector<int> m_head;
		std::vector<int> m_prev;
		std::vector<int> m_next;
		std::vector<int> m_attacker;
	};

	inline bool SanitizeGuardAttacker(UnitStruct* guardedUnit, UnitOrdersStruct* guardOrder)
	{
		if (guardedUnit == nullptr)
			return false;

		UnitStruct* const attacker = guardedUnit->Attacker_p;
		if (IsLiveAttacker(attacker))
			return true;

		if (attacker != nullptr)
		{
			guardedUnit->Attacker_p = nullptr;
			if (guardOrder != nullptr)
				guardOrder->mask &= ~0x10u;
		}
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
