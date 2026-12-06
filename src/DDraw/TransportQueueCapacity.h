#pragma once

#include "config.h"

#if TRANSPORT_QUEUE_CAPACITY_ENABLE

#include "tamem.h"

// TransportQueueCapacity -- evaluates projected transport occupancy along the existing order
// queue when Shift-queuing Load commands, without inflating FBI TransportCapacity values.
//
// In stock TotalA.exe, CanTransportUnit (0x00489A90) checks only actual currently carried
// cargo against UnitType->transportcapacity (+0x22B). With an accurate TransportCapacity=1,
// a loaded transport with a queued Unload cannot Shift-queue a subsequent Load -> Unload
// cycle. Conversely, an empty transport with a queued Load would accept additional impossible
// Loads without an intervening Unload.
//
// Two byte-verified inline hooks (disjoint from Recorder Transporters.pas at 0x406789):
//   - 0x00489ACB (6 bytes, CanTransportUnit capacity check): when Shift is held by the local
//     human player, walk transport->UnitOrders in execution order from actual cargo count to
//     project occupancy at the tail of the queue (preserving Shift-click toggle cancel and
//     non-Shift actual-cargo checks). UnitStatusCounters continues to display actual cargo.
//   - 0x0040679C (8 bytes, Ground_Pickup): execution-time capacity guard rejecting pickup if
//     actual carried cargo is already at transportcapacity (e.g. if a preceding queued Unload
//     failed). VTOL_Pickup already enforces carrier->FirstTransportedUnit_p != nullptr at
//     0x0041121E (and Recorder Transporters.pas enforces transportcapacity for multi-air).

namespace TransportQueueCapacity
{
	struct MissionOrderIds
	{
		unsigned char vtolPickup;
		unsigned char groundPickup;
		unsigned char vtolUnload;
		unsigned char groundUnload;
		unsigned char vtolLanding;
	};

	const unsigned int kMaxTransportWalk = 4096u;
	const unsigned int kMaxOrderWalk = 4096u;
	// Exact ±16 world-unit (0x100000 fixed-point) Shift-toggle box from 0x0043AFC0.
	const unsigned int kToggleHalfExtent = 0x100000u;
	const unsigned int kToggleFullSpan = 0x200001u;

	inline unsigned int FixedPointX(const Position_Dword& pos)
	{
		return (static_cast<unsigned int>(pos.X) << 16) | static_cast<unsigned int>(pos.x_);
	}

	inline unsigned int FixedPointDepth(const Position_Dword& pos)
	{
		return (static_cast<unsigned int>(pos.Y) << 16) | static_cast<unsigned int>(pos.y_);
	}

	inline unsigned int CountCurrentCargo(const UnitStruct* transport)
	{
		if (!transport)
			return 0;

		unsigned int count = 0;
		const UnitStruct* cargo = transport->FirstTransportedUnit_p;
		for (unsigned int visited = 0; cargo != nullptr && visited < kMaxTransportWalk; ++visited)
		{
			if (cargo->TransporterUnit_p == transport)
				++count;
			cargo = cargo->pNextUnitInSortBucket;
		}
		return count;
	}

	inline bool IsShiftToggleCancelMatch(
		const UnitOrdersStruct* order,
		const UnitStruct* queryTarget,
		bool hasClickPos,
		unsigned int clickFixedX,
		unsigned int clickFixedDepth)
	{
		if (!order || !queryTarget || order->AttackTargat != queryTarget)
			return false;
		if (!hasClickPos)
			return false;

		const unsigned int dx = (clickFixedX - FixedPointX(order->Pos)) + kToggleHalfExtent;
		const unsigned int dz = (clickFixedDepth - FixedPointDepth(order->Pos)) + kToggleHalfExtent;
		return dx < kToggleFullSpan && dz < kToggleFullSpan;
	}

	inline unsigned int EvaluateProjectedOccupancy(
		const UnitStruct* transport,
		unsigned int actualCargo,
		unsigned int capacity,
		const MissionOrderIds& ids,
		const UnitStruct* queryTarget,
		bool hasClickPos,
		unsigned int clickFixedX,
		unsigned int clickFixedDepth,
		bool* outMatchesToggleCancel)
	{
		if (outMatchesToggleCancel)
			*outMatchesToggleCancel = false;
		if (!transport)
			return actualCargo;

		unsigned int projected = actualCargo;
		const UnitOrdersStruct* order = transport->UnitOrders;
		for (unsigned int visited = 0; order != nullptr && visited < kMaxOrderWalk; ++visited)
		{
			const unsigned char idx = order->COBHandler_index;
			const bool isPickup =
				(ids.vtolPickup != 0 && idx == ids.vtolPickup)
				|| (ids.groundPickup != 0 && idx == ids.groundPickup);

			if (isPickup)
			{
				if (outMatchesToggleCancel && !(*outMatchesToggleCancel)
					&& IsShiftToggleCancelMatch(order, queryTarget, hasClickPos, clickFixedX, clickFixedDepth))
				{
					*outMatchesToggleCancel = true;
				}

				// Ignore null targets or cargo already attached to this transport (e.g. VTOL_Pickup
				// State 5 / Ground_Pickup post-attach), which actualCargo already counts.
				if (order->AttackTargat != nullptr && order->AttackTargat->TransporterUnit_p != transport)
				{
					if (projected < capacity)
						++projected;
				}
			}
			else if (ids.vtolUnload != 0 && idx == ids.vtolUnload)
			{
				// State 3 is the post-drop climb after AttachUnit(cargo, nullptr) already ran.
				if (order->State < 3 && projected > 0)
					--projected;
			}
			else if (ids.groundUnload != 0 && idx == ids.groundUnload)
			{
				const bool alreadyDetached =
					order->State >= 2
					&& order->AttackTargat != nullptr
					&& order->AttackTargat->TransporterUnit_p != transport;
				if (!alreadyDetached && projected > 0)
					--projected;
			}
			else if (ids.vtolLanding != 0 && idx == ids.vtolLanding)
			{
				// VTOL_Landing drops carried cargo onto a repair pad when carrying; if empty, it
				// simply lands for self-repair (projected stays 0).
				if (projected > 0)
					--projected;
			}

			order = order->NextOrder;
		}
		return projected;
	}

	inline bool CanTransportAcceptLoad(
		const UnitStruct* transport,
		const UnitStruct* target,
		bool shiftHeld,
		const MissionOrderIds& ids,
		bool hasClickPos,
		unsigned int clickFixedX,
		unsigned int clickFixedDepth)
	{
		if (!transport || !transport->UnitType)
			return false;

		const unsigned int capacity = static_cast<unsigned int>(transport->UnitType->transportcapacity);
		if (capacity == 0)
			return false;

		const unsigned int actualCargo = CountCurrentCargo(transport);
		if (!shiftHeld)
			return actualCargo < capacity;

		bool matchesToggleCancel = false;
		const unsigned int projected = EvaluateProjectedOccupancy(
			transport,
			actualCargo,
			capacity,
			ids,
			target,
			hasClickPos,
			clickFixedX,
			clickFixedDepth,
			&matchesToggleCancel);

		if (matchesToggleCancel)
			return true;

		return projected < capacity;
	}

	inline bool ShouldRejectGroundPickupAtExecution(
		const UnitStruct* carrier,
		const UnitStruct* target)
	{
		if (!carrier || !carrier->UnitType || !target)
			return false;
		// Already attached to this carrier (let Ground_Pickup State 3 finish with return 5).
		if (target->TransporterUnit_p == carrier)
			return false;

		const unsigned int capacity = static_cast<unsigned int>(carrier->UnitType->transportcapacity);
		if (capacity == 0)
			return true;

		return CountCurrentCargo(carrier) >= capacity;
	}

	void Install();
	void Shutdown();
}

#endif // TRANSPORT_QUEUE_CAPACITY_ENABLE
