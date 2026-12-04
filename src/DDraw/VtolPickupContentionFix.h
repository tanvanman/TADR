#pragma once

#include "config.h"

#if VTOL_PICKUP_CONTENTION_FIX_ENABLE

#include "tamem.h"

// VtolPickupContentionFix -- resolves the stock VTOL_Pickup competing-transport lock-up.
//
// In stock TotalA.exe:
//   1. VTOL_Pickup (0x004111B0) never checks target->TransporterUnit_p (+0x86), unlike
//      Ground_Pickup (0x0040686F). A second transport converging on a unit already picked up
//      by another transport can stall indefinitely in alignment (Phase 3) or steal the unit
//      out from under the first transport via AttachUnit (0x0048AB70).
//   2. AttachUnit_Apply (0x0048AB70) never notifies cargo->TargetObserverList_p (+0xA2), so
//      competing transports sleeping in VTOL_Pickup / Ground_Pickup (WakeMask bit 0x08) keep
//      chasing a carried target instead of aborting and advancing to their next queued order.
//
// Two byte-verified inline hooks (disjoint from Recorder Transporters.pas at 0x411224 /
// 0x41125F / 0x406789 and ScriptCallsExtend.pas at 0x4114A0):
//   - 0x004111C5 (10 bytes, VTOL_Pickup prologue before event mask test): if target is already
//     carried (by another transport, or before State 5 completion), call EndTransport() when
//     State == 4 and return 8 (pop order cleanly at 0x0041152B).
//   - 0x0048AC88 (6 bytes, AttachUnit_Apply attach-only path after pointer links): wake active
//     head VTOL_Pickup / Ground_Pickup orders on other units observing cargo whose WakeMask
//     includes bit 0x08.

namespace VtolPickupContentionFix
{
	struct TargetObserverNode
	{
		void* vtable;                  // +0x00
		UnitStruct* targetUnit;        // +0x04
		TargetObserverNode* next;      // +0x08
		UnitOrdersStruct* ownerOrder;  // +0x0C (nullptr for mover observers)
	};

	static_assert(sizeof(TargetObserverNode) == 0x10, "TargetObserverNode size");
	static_assert(offsetof(TargetObserverNode, targetUnit) == 0x04, "TargetObserverNode::targetUnit");
	static_assert(offsetof(TargetObserverNode, next) == 0x08, "TargetObserverNode::next");
	static_assert(offsetof(TargetObserverNode, ownerOrder) == 0x0C, "TargetObserverNode::ownerOrder");

	const unsigned int kObserverTargetEventBit = 0x08u;
	const unsigned int kMaxObserverWalk = 4096u;

	inline bool ShouldAbortVtolPickup(
		const UnitStruct* carrier,
		const UnitOrdersStruct* order,
		const UnitStruct* target)
	{
		if (!carrier || !order || !target)
			return false;
		if (!target->TransporterUnit_p)
			return false;
		// State 5 is the post-attach completion step for the carrier that just picked up target.
		if (target->TransporterUnit_p == carrier && order->State >= 5)
			return false;
		return true;
	}

	inline bool NeedsEndTransportOnAbort(const UnitOrdersStruct* order)
	{
		return order != nullptr && order->State == 4;
	}

	inline unsigned int WakeCompetingPickupOrders(
		UnitStruct* cargo,
		const UnitStruct* carrier,
		unsigned char vtolPickupIdx,
		unsigned char groundPickupIdx)
	{
		if (!cargo || !carrier)
			return 0;
		if (vtolPickupIdx == 0 && groundPickupIdx == 0)
			return 0;

		unsigned int woken = 0;
		TargetObserverNode* node = reinterpret_cast<TargetObserverNode*>(cargo->TargetObserverList_p);
		for (unsigned int visited = 0; node != nullptr && visited < kMaxObserverWalk; ++visited)
		{
			if (node->targetUnit != cargo)
				break;

			UnitOrdersStruct* ord = node->ownerOrder;
			if (ord != nullptr && ord->Unit_ptr != nullptr && ord->Unit_ptr != carrier)
			{
				const unsigned char idx = ord->COBHandler_index;
				const bool isPickup =
					(vtolPickupIdx != 0 && idx == vtolPickupIdx)
					|| (groundPickupIdx != 0 && idx == groundPickupIdx);
				// Wake only an actively executing head order whose WakeMask listens for 0x08;
				// later queued pickup orders (e.g. a transport relay) stay untouched until active.
				if (isPickup
					&& ord->Unit_ptr->UnitOrders == ord
					&& (ord->WakeMask & kObserverTargetEventBit) != 0)
				{
					ord->mask |= kObserverTargetEventBit;
					++woken;
				}
			}

			node = node->next;
		}
		return woken;
	}

	void Install();
	void Shutdown();
}

#endif // VTOL_PICKUP_CONTENTION_FIX_ENABLE
