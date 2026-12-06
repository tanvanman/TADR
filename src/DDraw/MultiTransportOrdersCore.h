#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

// Pure, header-only decision logic for coordinated multi-transport Load/Unload assignment.
// Kept independent of Win32 and TotalA.exe headers so it can be unit-tested offline.

namespace MultiTransportOrdersCore
{
	const size_t kMaxTrackedSlots = 65536u;

	enum class SessionMode
	{
		None = 0,
		ExplicitLoad,
		ExplicitUnload,
		ImplicitLoad
	};

	struct CargoPickupEntry
	{
		bool valid = false;
		std::uintptr_t cargoToken = 0;
		short cargoDefId = 0;
		int carrierSlot = -1;
		std::uint64_t seq = 0;
	};

	struct PendingAssignEntry
	{
		bool valid = false;
		std::uintptr_t transportToken = 0;
		short transportDefId = 0;
		std::uint64_t seq = 0;
	};

	struct CarriedCargoInfo
	{
		int cargoSlot = -1;
		std::uintptr_t cargoToken = 0;
		short cargoDefId = 0;
	};

	class PickupHistoryTracker
	{
	public:
		void Reset()
		{
			m_cargoBySlot.clear();
			m_pendingAssignBySlot.clear();
			m_nextPickupSeq = 0;
			m_nextAssignSeq = 0;
		}

		void OnUnitAttached(
			int cargoSlot,
			std::uintptr_t cargoToken,
			short cargoDefId,
			int carrierSlot,
			bool preserveSameCarrierSeq)
		{
			if (cargoSlot < 0 || static_cast<size_t>(cargoSlot) >= kMaxTrackedSlots || carrierSlot < 0)
				return;

			const size_t idx = static_cast<size_t>(cargoSlot);
			if (m_cargoBySlot.size() <= idx)
				m_cargoBySlot.resize(idx + 1u);

			CargoPickupEntry& entry = m_cargoBySlot[idx];
			// Preserve the initial pickup sequence when a ground/naval transport script re-attaches
			// the same cargo unit from one piece (e.g. crane arm) to another (e.g. deck).
			if (preserveSameCarrierSeq
				&& entry.valid
				&& entry.cargoToken == cargoToken
				&& entry.cargoDefId == cargoDefId
				&& entry.carrierSlot == carrierSlot)
			{
				return;
			}

			entry.valid = true;
			entry.cargoToken = cargoToken;
			entry.cargoDefId = cargoDefId;
			entry.carrierSlot = carrierSlot;
			entry.seq = ++m_nextPickupSeq;
		}

		void OnUnitDetached(int cargoSlot)
		{
			if (cargoSlot < 0 || static_cast<size_t>(cargoSlot) >= m_cargoBySlot.size())
				return;
			m_cargoBySlot[static_cast<size_t>(cargoSlot)] = CargoPickupEntry{};
		}

		void OnLoadAssigned(int transportSlot, std::uintptr_t transportToken, short transportDefId, bool hadPriorPendingPickup)
		{
			if (transportSlot < 0 || static_cast<size_t>(transportSlot) >= kMaxTrackedSlots)
				return;

			const size_t idx = static_cast<size_t>(transportSlot);
			if (m_pendingAssignBySlot.size() <= idx)
				m_pendingAssignBySlot.resize(idx + 1u);

			PendingAssignEntry& entry = m_pendingAssignBySlot[idx];
			if (hadPriorPendingPickup
				&& entry.valid
				&& entry.transportToken == transportToken
				&& entry.transportDefId == transportDefId)
			{
				return;
			}

			entry.valid = true;
			entry.transportToken = transportToken;
			entry.transportDefId = transportDefId;
			entry.seq = ++m_nextAssignSeq;
		}

		void ClearPendingAssign(int transportSlot)
		{
			if (transportSlot < 0 || static_cast<size_t>(transportSlot) >= m_pendingAssignBySlot.size())
				return;
			m_pendingAssignBySlot[static_cast<size_t>(transportSlot)] = PendingAssignEntry{};
		}

		std::uint64_t QueryEarliestCargoPickupSeq(
			int carrierSlot,
			const std::vector<CarriedCargoInfo>& carried) const
		{
			std::uint64_t bestSeq = 0;
			for (size_t i = 0; i < carried.size(); ++i)
			{
				const CarriedCargoInfo& c = carried[i];
				if (c.cargoSlot < 0 || static_cast<size_t>(c.cargoSlot) >= m_cargoBySlot.size())
					continue;
				const CargoPickupEntry& entry = m_cargoBySlot[static_cast<size_t>(c.cargoSlot)];
				if (!entry.valid
					|| entry.cargoToken != c.cargoToken
					|| entry.cargoDefId != c.cargoDefId
					|| entry.carrierSlot != carrierSlot
					|| entry.seq == 0)
				{
					continue;
				}
				if (bestSeq == 0 || entry.seq < bestSeq)
					bestSeq = entry.seq;
			}
			return bestSeq;
		}

		bool QueryPendingAssignSeq(
			int transportSlot,
			std::uintptr_t transportToken,
			short transportDefId,
			std::uint64_t* outSeq) const
		{
			if (outSeq)
				*outSeq = 0;
			if (transportSlot < 0 || static_cast<size_t>(transportSlot) >= m_pendingAssignBySlot.size())
				return false;

			const PendingAssignEntry& entry = m_pendingAssignBySlot[static_cast<size_t>(transportSlot)];
			if (!entry.valid
				|| entry.transportToken != transportToken
				|| entry.transportDefId != transportDefId
				|| entry.seq == 0)
			{
				return false;
			}

			if (outSeq)
				*outSeq = entry.seq;
			return true;
		}

	private:
		std::vector<CargoPickupEntry> m_cargoBySlot;
		std::vector<PendingAssignEntry> m_pendingAssignBySlot;
		std::uint64_t m_nextPickupSeq = 0;
		std::uint64_t m_nextAssignSeq = 0;
	};

	class TransportSessionState
	{
	public:
		SessionMode Mode() const { return m_mode; }

		void Reset()
		{
			m_mode = SessionMode::None;
			m_selectionSlots.clear();
			m_assignedTransportSlots.clear();
			m_assignedTargetSlots.clear();
		}

		// Keeps session progress if selected transports shrink mid-command (e.g. a selected
		// transport dies while in Load/Unload mode), but resets whenever the mode changes,
		// selection clears, or any newly selected transport appears.
		void Sync(SessionMode newMode, const std::vector<int>& sortedSelectionSlots)
		{
			if (newMode == SessionMode::None || sortedSelectionSlots.empty())
			{
				Reset();
				return;
			}

			if (m_mode != newMode || !IsSubsetSorted(sortedSelectionSlots, m_selectionSlots))
			{
				m_mode = newMode;
				m_selectionSlots = sortedSelectionSlots;
				m_assignedTransportSlots.clear();
				m_assignedTargetSlots.clear();
				return;
			}

			if (sortedSelectionSlots.size() != m_selectionSlots.size())
			{
				m_selectionSlots = sortedSelectionSlots;
				PruneRemovedTransports(sortedSelectionSlots);
			}
		}

		bool IsTransportAssigned(int slot) const
		{
			return std::find(m_assignedTransportSlots.begin(), m_assignedTransportSlots.end(), slot)
				!= m_assignedTransportSlots.end();
		}

		bool IsTargetAssigned(int slot) const
		{
			return std::find(m_assignedTargetSlots.begin(), m_assignedTargetSlots.end(), slot)
				!= m_assignedTargetSlots.end();
		}

		void MarkTransportAssigned(int slot)
		{
			if (!IsTransportAssigned(slot))
				m_assignedTransportSlots.push_back(slot);
		}

		void MarkTargetAssigned(int slot)
		{
			if (slot >= 0 && !IsTargetAssigned(slot))
				m_assignedTargetSlots.push_back(slot);
		}

		// Starts the next assignment round (e.g. for multi-capacity transports that still have
		// open capacity after every transport received one order) while preserving assigned targets.
		void ClearAssignedTransports()
		{
			m_assignedTransportSlots.clear();
		}

	private:
		static bool IsSubsetSorted(const std::vector<int>& sub, const std::vector<int>& sup)
		{
			size_t i = 0;
			size_t j = 0;
			while (i < sub.size() && j < sup.size())
			{
				if (sub[i] == sup[j])
				{
					++i;
					++j;
				}
				else if (sub[i] > sup[j])
				{
					++j;
				}
				else
				{
					return false;
				}
			}
			return i == sub.size();
		}

		void PruneRemovedTransports(const std::vector<int>& liveSortedSlots)
		{
			std::vector<int> kept;
			kept.reserve(m_assignedTransportSlots.size());
			for (size_t i = 0; i < m_assignedTransportSlots.size(); ++i)
			{
				if (std::binary_search(liveSortedSlots.begin(), liveSortedSlots.end(), m_assignedTransportSlots[i]))
					kept.push_back(m_assignedTransportSlots[i]);
			}
			m_assignedTransportSlots.swap(kept);
		}

		SessionMode m_mode = SessionMode::None;
		std::vector<int> m_selectionSlots;
		std::vector<int> m_assignedTransportSlots;
		std::vector<int> m_assignedTargetSlots;
	};

	struct LoadCandidate
	{
		int slot = -1;
		// Coordinates scaled to 1/256 world unit (16.16 fixed-point >> 8), preventing sq overflow.
		std::int64_t effX = 0;
		std::int64_t effDepth = 0;
		bool canTransportTarget = false;
		bool hasRemainingCapacity = false;
		bool hasPendingPickup = false;
	};

	struct LoadSelectionResult
	{
		int chosenSlot = -1;
		bool targetBlocked = false;
		bool startedNewRound = false;
	};

	inline std::uint64_t SquaredDistance2D(
		std::int64_t ax, std::int64_t az,
		std::int64_t bx, std::int64_t bz)
	{
		const std::int64_t dx = ax - bx;
		const std::int64_t dz = az - bz;
		const std::uint64_t ux = static_cast<std::uint64_t>(dx < 0 ? -dx : dx);
		const std::uint64_t uz = static_cast<std::uint64_t>(dz < 0 ? -dz : dz);
		return ux * ux + uz * uz;
	}

	inline int FindNearestLoadCandidate(
		const std::vector<LoadCandidate>& candidates,
		int targetSlot,
		std::int64_t targetX,
		std::int64_t targetDepth,
		const TransportSessionState* respectSession,
		bool requireNoPendingPickup)
	{
		bool found = false;
		std::uint64_t bestDistSq = 0;
		int bestSlot = -1;

		for (size_t i = 0; i < candidates.size(); ++i)
		{
			const LoadCandidate& c = candidates[i];
			if (c.slot < 0 || c.slot == targetSlot)
				continue;
			if (respectSession && respectSession->IsTransportAssigned(c.slot))
				continue;
			if (!c.canTransportTarget || !c.hasRemainingCapacity)
				continue;
			if (requireNoPendingPickup && c.hasPendingPickup)
				continue;

			const std::uint64_t distSq = SquaredDistance2D(c.effX, c.effDepth, targetX, targetDepth);
			if (!found || distSq < bestDistSq || (distSq == bestDistSq && c.slot < bestSlot))
			{
				found = true;
				bestDistSq = distSq;
				bestSlot = c.slot;
			}
		}

		return bestSlot;
	}

	inline LoadSelectionResult SelectBestLoadTransport(
		const std::vector<LoadCandidate>& candidates,
		int targetSlot,
		std::int64_t targetX,
		std::int64_t targetDepth,
		bool targetExternallyBlocked,
		bool shiftHeld,
		const TransportSessionState& session)
	{
		LoadSelectionResult result;
		if (targetSlot < 0 || targetExternallyBlocked || session.IsTargetAssigned(targetSlot))
		{
			result.targetBlocked = true;
			return result;
		}

		if (shiftHeld)
		{
			// Current round: pick nearest eligible transport not yet assigned in this round.
			int slot = FindNearestLoadCandidate(
				candidates, targetSlot, targetX, targetDepth, &session, false);
			if (slot >= 0)
			{
				result.chosenSlot = slot;
				return result;
			}

			// Multi-capacity round cycling: if every transport in this round was assigned but
			// some still have remaining capacity, start a fresh round across those transports.
			slot = FindNearestLoadCandidate(
				candidates, targetSlot, targetX, targetDepth, nullptr, false);
			if (slot >= 0)
			{
				result.chosenSlot = slot;
				result.startedNewRound = true;
			}
			return result;
		}

		// Without Shift: prefer eligible transports that do not already have an unfinished
		// pickup queued so repeated no-Shift Load clicks spread across idle transports first,
		// falling back to any eligible transport once all are already picking up.
		int slot = FindNearestLoadCandidate(
			candidates, targetSlot, targetX, targetDepth, &session, true);
		if (slot < 0)
		{
			slot = FindNearestLoadCandidate(
				candidates, targetSlot, targetX, targetDepth, &session, false);
		}
		if (slot < 0)
		{
			slot = FindNearestLoadCandidate(
				candidates, targetSlot, targetX, targetDepth, nullptr, false);
			if (slot >= 0)
				result.startedNewRound = true;
		}
		result.chosenSlot = slot;
		return result;
	}

	inline unsigned int CountRemainingLoadTransports(
		const std::vector<LoadCandidate>& candidates,
		const TransportSessionState& session)
	{
		unsigned int count = 0;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			const LoadCandidate& c = candidates[i];
			if (c.slot >= 0 && !session.IsTransportAssigned(c.slot) && c.hasRemainingCapacity)
				++count;
		}
		return count;
	}

	inline unsigned int CountLoadTransportsWithCapacity(
		const std::vector<LoadCandidate>& candidates)
	{
		unsigned int count = 0;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			const LoadCandidate& c = candidates[i];
			if (c.slot >= 0 && c.hasRemainingCapacity)
				++count;
		}
		return count;
	}

	struct UnloadCandidate
	{
		int slot = -1;
		unsigned int actualCargo = 0;
		unsigned int projectedCargo = 0;
		bool hasPendingUnload = false;
		// Tier 0 (actualCargo > 0): earliest carried cargo pickup sequence (0 if untracked, e.g. savegame).
		std::uint64_t cargoPickupSeq = 0;
		// Tier 1 (actualCargo == 0, early queued unload): assignment sequence or fallback StartTime.
		bool hasAssignSeq = false;
		std::uint64_t pendingPickupSeq = 0;
	};

	struct UnloadSelectionResult
	{
		int chosenSlot = -1;
		bool startedNewRound = false;
	};

	inline bool IsUnloadCandidateEligible(
		const UnloadCandidate& c,
		bool shiftHeld,
		const TransportSessionState* respectSession,
		bool requireNoPendingUnload)
	{
		if (c.slot < 0)
			return false;
		if (respectSession && respectSession->IsTransportAssigned(c.slot))
			return false;
		if (shiftHeld)
			return c.projectedCargo > 0;
		if (c.actualCargo == 0)
			return false;
		if (requireNoPendingUnload && c.hasPendingUnload)
			return false;
		return true;
	}

	inline bool UnloadCandidatePrecedes(const UnloadCandidate& a, const UnloadCandidate& b)
	{
		// Tier 0: already carrying cargo (furthest along). Tier 1: en-route to pick up.
		const int tierA = (a.actualCargo > 0) ? 0 : 1;
		const int tierB = (b.actualCargo > 0) ? 0 : 1;
		if (tierA != tierB)
			return tierA < tierB;

		if (tierA == 0)
		{
			// Chronological successful pickup order; untracked (e.g. loaded savegame) sorts after tracked.
			const int untrackedA = (a.cargoPickupSeq != 0) ? 0 : 1;
			const int untrackedB = (b.cargoPickupSeq != 0) ? 0 : 1;
			if (untrackedA != untrackedB)
				return untrackedA < untrackedB;
			if (a.cargoPickupSeq != b.cargoPickupSeq)
				return a.cargoPickupSeq < b.cargoPickupSeq;
			return a.slot < b.slot;
		}

		// Tier 1: early unload before pickup completes -- prefer tracked assignment order, then StartTime.
		const int noAssignA = a.hasAssignSeq ? 0 : 1;
		const int noAssignB = b.hasAssignSeq ? 0 : 1;
		if (noAssignA != noAssignB)
			return noAssignA < noAssignB;
		if (a.pendingPickupSeq != b.pendingPickupSeq)
			return a.pendingPickupSeq < b.pendingPickupSeq;
		return a.slot < b.slot;
	}

	inline int FindBestUnloadCandidate(
		const std::vector<UnloadCandidate>& candidates,
		bool shiftHeld,
		const TransportSessionState* respectSession,
		bool requireNoPendingUnload)
	{
		const UnloadCandidate* best = nullptr;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			const UnloadCandidate& c = candidates[i];
			if (!IsUnloadCandidateEligible(c, shiftHeld, respectSession, requireNoPendingUnload))
				continue;
			if (!best || UnloadCandidatePrecedes(c, *best))
				best = &c;
		}
		return best ? best->slot : -1;
	}

	inline UnloadSelectionResult SelectBestUnloadTransport(
		const std::vector<UnloadCandidate>& candidates,
		bool shiftHeld,
		const TransportSessionState& session)
	{
		UnloadSelectionResult result;
		if (shiftHeld)
		{
			int slot = FindBestUnloadCandidate(candidates, true, &session, false);
			if (slot >= 0)
			{
				result.chosenSlot = slot;
				return result;
			}

			// Multi-capacity round cycling: if all transports got one unload in this round but
			// some still have projectedCargo > 0, start a fresh round across them.
			slot = FindBestUnloadCandidate(candidates, true, nullptr, false);
			if (slot >= 0)
			{
				result.chosenSlot = slot;
				result.startedNewRound = true;
			}
			return result;
		}

		// Without Shift: prefer loaded transports that do not already have an unfinished unload
		// order queued so repeated no-Shift Unload clicks progress through T1, T2, ... even across
		// the engine's auto-STOP reset or deselection/reselection. If every loaded transport
		// already has a pending unload, fall back so the player can still redirect.
		int slot = FindBestUnloadCandidate(candidates, false, &session, true);
		if (slot < 0)
			slot = FindBestUnloadCandidate(candidates, false, &session, false);
		if (slot < 0)
		{
			slot = FindBestUnloadCandidate(candidates, false, nullptr, false);
			if (slot >= 0)
				result.startedNewRound = true;
		}
		result.chosenSlot = slot;
		return result;
	}

	inline unsigned int CountRemainingUnloadTransports(
		const std::vector<UnloadCandidate>& candidates,
		bool shiftHeld,
		const TransportSessionState& session)
	{
		unsigned int count = 0;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			if (IsUnloadCandidateEligible(candidates[i], shiftHeld, &session, !shiftHeld))
				++count;
		}
		return count;
	}

	inline unsigned int CountUnloadTransportsWithCargo(
		const std::vector<UnloadCandidate>& candidates,
		bool shiftHeld)
	{
		unsigned int count = 0;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			if (IsUnloadCandidateEligible(candidates[i], shiftHeld, nullptr, false))
				++count;
		}
		return count;
	}
}
