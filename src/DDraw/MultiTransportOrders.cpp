#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "MultiTransportOrders.h"

#if MULTI_TRANSPORT_ORDERS_ENABLE

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "MultiTransportOrdersCore.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "oddraw.h"
#include "tamem.h"

namespace
{
	using namespace MultiTransportOrdersCore;

	const DWORD kTADynMemPtrAddr = 0x00511DE8u;

	const DWORD kAttachPostApplyCallAddr = 0x0048AD25u;
	const DWORD kDeselectIfCarriedAddr = 0x0048C9B0u;

	const DWORD kMouseEventOrderEntryAddr = 0x0048CF30u;
	const DWORD kMouseEventOrderRetAddr = 0x0048D213u;   // ret 0x18

	const DWORD kResolveCursorEntryAddr = 0x0048D220u;
	const DWORD kResolveCursorRetAddr = 0x0048D410u;     // ret 4

	const DWORD kBattlefieldShiftLatchAddr = 0x00499092u;
	const DWORD kBattlefieldStopResetAddr = 0x004990A3u;

	const DWORD kCanTransportUnitAddr = 0x00489A90u;
	const DWORD kResolveMissionIntentAddr = 0x0043F0E0u;
	const DWORD kNewMainOrder2UnitAddr = 0x0043AFC0u;
	const DWORD kMissionOrderTableBeginPtr = 0x00512344u;
	const DWORD kMissionOrderTableEndPtr = 0x00512348u;
	const DWORD kMissionOrderFindByNameAddr = 0x00438760u;

	// 0048AD25: call 0x0048C9B0 (DeselectIfCarried, reached on every successful attach/detach)
	const BYTE kExpectedAttachCallBytes[5] = {
		0xE8, 0x86, 0x1C, 0x00, 0x00
	};

	// 0048CF30: sub esp, 0x34 / mov eax, [esp+0x38]
	const BYTE kExpectedMouseOrderBytes[7] = {
		0x83, 0xEC, 0x34, 0x8B, 0x44, 0x24, 0x38
	};

	// 0048D220: mov edx, [0x00511DE8]
	const BYTE kExpectedResolveCursorBytes[6] = {
		0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00
	};

	// 00499092: mov eax, [0x00511DE8] (Shift-held continuation right after MOUSE_EVENT_2UnitOrder_)
	const BYTE kExpectedShiftLatchBytes[5] = {
		0xA1, 0xE8, 0x1D, 0x51, 0x00
	};

	const unsigned int kUnitStateAlive = 0x10000000u;
	const unsigned int kUnitStateDying = 0x20000000u;
	const unsigned int kMouseEventShiftKey = 0x04u;         // MOUSEEVENT::fwKeys MK_SHIFT bit
	// UnitOrdersStruct::Order_State (+0x42) bit set when 0x43B7C0 spawns a unit's
	// DefaultMissionType (UnitDef+0x230), propagated by 0x43AC60/0x43ACB0/0x4384A0,
	// and stripped whenever a new player order is queued in 0x43ADC0.
	const unsigned int kOrderFlagDefaultMission = 0x4000u;
	const unsigned int kMaxTransportWalk = 4096u;
	const unsigned int kMaxOrderWalk = 4096u;
	const unsigned int kCursorUnavailable = 0x13u;

	typedef void (__stdcall* DeselectIfCarriedFn)(UnitStruct* cargo);
	typedef int (__thiscall* CanTransportUnitFn)(UnitStruct* transport, UnitStruct* target);
	typedef unsigned char* (__stdcall* ResolveMissionIntentFn)(
		unsigned char* outIndex,
		unsigned int orderIntent,
		UnitStruct* orderUnit,
		UnitStruct* targetUnit,
		Position_Dword* position);
	typedef void (__stdcall* NewMainOrder2UnitFn)(
		unsigned int actionIndex,
		int shiftKey,
		UnitStruct* orderUnit,
		UnitStruct* targetUnit,
		Position_Dword* position,
		int lPar1,
		int lPar2);
	typedef unsigned char* (__thiscall* MissionOrderFindByNameFn)(unsigned char* outIndex, const char* name);

	struct MissionOrderIds
	{
		unsigned char vtolPickup;
		unsigned char groundPickup;
		unsigned char vtolUnload;
		unsigned char groundUnload;
		unsigned char vtolLanding;
	};

	BYTE g_attachCallPatch[5] = {};
	std::unique_ptr<SingleHook> g_attachPostApplyHook;
	std::unique_ptr<InlineSingleHook> g_mouseOrderHook;
	std::unique_ptr<InlineSingleHook> g_resolveCursorHook;
	std::unique_ptr<InlineSingleHook> g_shiftLatchHook;
	bool g_installed = false;

	DWORD g_cachedMissionTableBegin = 0;
	MissionOrderIds g_missionIds = {};

	UnitStruct* g_lastUnitsBegin = nullptr;
	UnitStruct* g_lastUnitsEnd = nullptr;
	int g_lastGameTime = -1;

	PickupHistoryTracker g_pickupHistory;
	TransportSessionState g_session;
	bool g_terminateModeAfterDispatch = false;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[MultiTransportOrders] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	void ResetPerGameState()
	{
		g_pickupHistory.Reset();
		g_session.Reset();
		g_terminateModeAfterDispatch = false;
	}

	bool RefreshMissionOrderIds()
	{
		const DWORD tableBegin = *reinterpret_cast<const DWORD*>(kMissionOrderTableBeginPtr);
		const DWORD tableEnd = *reinterpret_cast<const DWORD*>(kMissionOrderTableEndPtr);
		if (tableBegin == 0 || tableEnd <= tableBegin)
		{
			g_cachedMissionTableBegin = 0;
			g_missionIds = {};
			return false;
		}
		if (tableBegin == g_cachedMissionTableBegin)
			return true;

		MissionOrderFindByNameFn findByName =
			reinterpret_cast<MissionOrderFindByNameFn>(kMissionOrderFindByNameAddr);
		MissionOrderIds ids = {};
		findByName(&ids.vtolPickup, "VTOL_PICKUP");
		findByName(&ids.groundPickup, "GROUND_PICKUP");
		findByName(&ids.vtolUnload, "VTOL_UNLOAD");
		findByName(&ids.groundUnload, "GROUND_UNLOAD");
		findByName(&ids.vtolLanding, "VTOL_LANDING");

		g_missionIds = ids;
		g_cachedMissionTableBegin = tableBegin;
		return true;
	}

	bool SyncGameSessionAndGetLocalPlayer(const TAdynmemStruct* ta, int* outLocalId)
	{
		if (!ta || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p
			|| ta->BeginUnitsArray_p > ta->EndOfUnitsArray_p)
		{
			if (g_lastUnitsBegin != nullptr || g_lastGameTime >= 0)
			{
				ResetPerGameState();
				g_lastUnitsBegin = nullptr;
				g_lastUnitsEnd = nullptr;
				g_lastGameTime = -1;
			}
			return false;
		}

		if (ta->BeginUnitsArray_p != g_lastUnitsBegin
			|| ta->EndOfUnitsArray_p != g_lastUnitsEnd
			|| ta->GameTime < g_lastGameTime)
		{
			ResetPerGameState();
			g_lastUnitsBegin = ta->BeginUnitsArray_p;
			g_lastUnitsEnd = ta->EndOfUnitsArray_p;
		}
		g_lastGameTime = ta->GameTime;

		if (DataShare && DataShare->PlayingDemo)
			return false;

		const int localId = static_cast<int>(ta->LocalHumanPlayer_PlayerID);
		if (localId < 0 || localId >= PLAYERNUM)
			return false;

		const PlayerStruct& localPlayer = ta->Players[localId];
		if (!localPlayer.PlayerActive || localPlayer.My_PlayerType != Player_LocalHuman)
			return false;
		if (localPlayer.PlayerInfo != nullptr && (localPlayer.PlayerInfo->PropertyMask & WATCH) != 0)
			return false;

		if (outLocalId)
			*outLocalId = localId;
		return true;
	}

	bool IsUnitInArray(const TAdynmemStruct* ta, const UnitStruct* unit)
	{
		if (!ta || !unit || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p)
			return false;
		// EndOfUnitsArray_p is inclusive (points AT the last valid UnitStruct slot).
		if (unit < ta->BeginUnitsArray_p || unit > ta->EndOfUnitsArray_p)
			return false;
		const std::uintptr_t diff =
			reinterpret_cast<std::uintptr_t>(unit) - reinterpret_cast<std::uintptr_t>(ta->BeginUnitsArray_p);
		return (diff % sizeof(UnitStruct)) == 0;
	}

	UnitStruct* ResolveUnitBySlot(const TAdynmemStruct* ta, unsigned short slot)
	{
		if (!ta || slot == 0 || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p)
			return nullptr;
		const size_t maxSlot = static_cast<size_t>(ta->EndOfUnitsArray_p - ta->BeginUnitsArray_p);
		if (static_cast<size_t>(slot) > maxSlot)
			return nullptr;
		return &ta->BeginUnitsArray_p[slot];
	}

	bool IsValidLiveTarget(const TAdynmemStruct* ta, const UnitStruct* target)
	{
		return target != nullptr
			&& IsUnitInArray(ta, target)
			&& target->UnitType != nullptr
			&& (target->UnitSelected & kUnitStateAlive) != 0
			&& (target->UnitSelected & kUnitStateDying) == 0;
	}

	bool IsLiveSelectedTransport(const UnitStruct* unit, int localId)
	{
		if (!unit || !unit->UnitType)
			return false;
		if ((unit->UnitSelected & UnitSelected_State) == 0)
			return false;
		if ((unit->UnitSelected & kUnitStateAlive) == 0 || (unit->UnitSelected & kUnitStateDying) != 0)
			return false;
		if (static_cast<int>(unit->cOwnerID) != localId)
			return false;
		if (unit->Nanoframe != 0.0f)
			return false;
		if ((unit->UnitType->UnitTypeMask_1 & UNITINFOMASK_1::canload) == 0)
			return false;
		return unit->UnitType->transportcapacity > 0;
	}

	bool IsPickupOrderIndex(unsigned char idx)
	{
		return (g_missionIds.vtolPickup != 0 && idx == g_missionIds.vtolPickup)
			|| (g_missionIds.groundPickup != 0 && idx == g_missionIds.groundPickup);
	}

	std::int64_t ScaledFixedX(const UnitStruct* u)
	{
		const std::uint32_t raw =
			(static_cast<std::uint32_t>(u->XPos) << 16) | static_cast<std::uint32_t>(u->XPos__);
		return static_cast<std::int64_t>(static_cast<std::int32_t>(raw) >> 8);
	}

	std::int64_t ScaledFixedDepth(const UnitStruct* u)
	{
		const std::uint32_t raw =
			(static_cast<std::uint32_t>(u->YPos) << 16) | static_cast<std::uint32_t>(u->YPos__);
		return static_cast<std::int64_t>(static_cast<std::int32_t>(raw) >> 8);
	}

	std::int64_t ScaledFixedPosX(const Position_Dword& pos)
	{
		const std::uint32_t raw =
			(static_cast<std::uint32_t>(pos.X) << 16) | static_cast<std::uint32_t>(pos.x_);
		return static_cast<std::int64_t>(static_cast<std::int32_t>(raw) >> 8);
	}

	std::int64_t ScaledFixedPosDepth(const Position_Dword& pos)
	{
		const std::uint32_t raw =
			(static_cast<std::uint32_t>(pos.Y) << 16) | static_cast<std::uint32_t>(pos.y_);
		return static_cast<std::int64_t>(static_cast<std::int32_t>(raw) >> 8);
	}

	void CollectCurrentCargo(
		const TAdynmemStruct* ta,
		const UnitStruct* transport,
		std::vector<CarriedCargoInfo>* outCargo)
	{
		outCargo->clear();
		if (!transport)
			return;
		const UnitStruct* cargo = transport->FirstTransportedUnit_p;
		for (unsigned int visited = 0; cargo != nullptr && visited < kMaxTransportWalk; ++visited)
		{
			if (!IsUnitInArray(ta, cargo))
				break;
			if (cargo->TransporterUnit_p == transport)
			{
				CarriedCargoInfo info;
				info.cargoSlot = static_cast<int>(cargo->UnitInGameIndex);
				info.cargoToken = reinterpret_cast<std::uintptr_t>(cargo);
				info.cargoDefId = cargo->UnitID;
				outCargo->push_back(info);
			}
			cargo = cargo->pNextUnitInSortBucket;
		}
	}

	struct QueueSummary
	{
		unsigned int projectedCargo = 0;
		bool hasPendingPickup = false;
		bool hasPendingUnload = false;
		std::uint64_t earliestPendingPickupStartTime = 0;
		bool hasEndPos = false;
		std::int64_t endX = 0;
		std::int64_t endDepth = 0;
	};

	QueueSummary AnalyzeTransportQueue(
		const TAdynmemStruct* ta,
		const UnitStruct* transport,
		unsigned int actualCargo)
	{
		QueueSummary summary;
		summary.projectedCargo = actualCargo;
		if (!transport || !transport->UnitType)
			return summary;

		const unsigned int capacity = static_cast<unsigned int>(transport->UnitType->transportcapacity);
		const UnitOrdersStruct* order = transport->UnitOrders;
		for (unsigned int visited = 0; order != nullptr && visited < kMaxOrderWalk; ++visited)
		{
			const unsigned char idx = order->COBHandler_index;
			if (IsPickupOrderIndex(idx))
			{
				if (order->AttackTargat != nullptr && order->AttackTargat->TransporterUnit_p != transport)
				{
					if (!summary.hasPendingPickup)
					{
						summary.hasPendingPickup = true;
						summary.earliestPendingPickupStartTime = static_cast<std::uint64_t>(order->StartTime);
					}
					if (summary.projectedCargo < capacity)
						++summary.projectedCargo;
				}
			}
			else if (g_missionIds.vtolUnload != 0 && idx == g_missionIds.vtolUnload)
			{
				if (order->State < 3)
				{
					summary.hasPendingUnload = true;
					if (summary.projectedCargo > 0)
						--summary.projectedCargo;
				}
			}
			else if (g_missionIds.groundUnload != 0 && idx == g_missionIds.groundUnload)
			{
				const bool alreadyDetached =
					order->State >= 2
					&& order->AttackTargat != nullptr
					&& order->AttackTargat->TransporterUnit_p != transport;
				if (!alreadyDetached)
				{
					summary.hasPendingUnload = true;
					if (summary.projectedCargo > 0)
						--summary.projectedCargo;
				}
			}
			else if (g_missionIds.vtolLanding != 0 && idx == g_missionIds.vtolLanding)
			{
				if (summary.projectedCargo > 0)
					--summary.projectedCargo;
			}

			if ((order->Order_State & kOrderFlagDefaultMission) == 0)
			{
				if (order->AttackTargat != nullptr && IsUnitInArray(ta, order->AttackTargat))
				{
					summary.hasEndPos = true;
					summary.endX = ScaledFixedX(order->AttackTargat);
					summary.endDepth = ScaledFixedDepth(order->AttackTargat);
				}
				else if (order->Pos.X != 0 || order->Pos.x_ != 0 || order->Pos.Y != 0 || order->Pos.y_ != 0)
				{
					summary.hasEndPos = true;
					summary.endX = ScaledFixedPosX(order->Pos);
					summary.endDepth = ScaledFixedPosDepth(order->Pos);
				}
			}

			order = order->NextOrder;
		}
		return summary;
	}

	bool IsTargetAlreadyQueuedForPickup(
		const std::vector<UnitStruct*>& selectedTransports,
		const UnitStruct* target)
	{
		if (!target)
			return false;
		for (size_t i = 0; i < selectedTransports.size(); ++i)
		{
			const UnitStruct* t = selectedTransports[i];
			const UnitOrdersStruct* order = t->UnitOrders;
			for (unsigned int visited = 0; order != nullptr && visited < kMaxOrderWalk; ++visited)
			{
				if (IsPickupOrderIndex(order->COBHandler_index) && order->AttackTargat == target)
					return true;
				order = order->NextOrder;
			}
		}
		return false;
	}

	void CollectSelectedLocalUnits(
		const TAdynmemStruct* ta,
		int localId,
		std::vector<UnitStruct*>* outTransports,
		std::vector<int>* outSortedTransportSlots,
		unsigned int* outNonTransportCount)
	{
		outTransports->clear();
		outSortedTransportSlots->clear();
		if (outNonTransportCount)
			*outNonTransportCount = 0;

		const PlayerStruct& player = ta->Players[localId];
		if (!player.Units || !player.UnitsAry_End || player.Units > player.UnitsAry_End)
			return;

		// UnitsAry_End is inclusive (points AT the last UnitStruct owned by this player).
		for (UnitStruct* u = player.Units; u <= player.UnitsAry_End; ++u)
		{
			if ((u->UnitSelected & UnitSelected_State) == 0)
				continue;
			if ((u->UnitSelected & kUnitStateAlive) == 0 || (u->UnitSelected & kUnitStateDying) != 0)
				continue;

			if (IsLiveSelectedTransport(u, localId))
			{
				outTransports->push_back(u);
				outSortedTransportSlots->push_back(static_cast<int>(u->UnitInGameIndex));
			}
			else if (outNonTransportCount)
			{
				++(*outNonTransportCount);
			}
		}

		std::sort(outSortedTransportSlots->begin(), outSortedTransportSlots->end());
	}

	void BuildLoadCandidates(
		const TAdynmemStruct* ta,
		const std::vector<UnitStruct*>& transports,
		UnitStruct* target,
		bool shiftHeld,
		std::vector<LoadCandidate>* outCandidates)
	{
		outCandidates->clear();
		outCandidates->reserve(transports.size());

		CanTransportUnitFn canTransportFn =
			reinterpret_cast<CanTransportUnitFn>(kCanTransportUnitAddr);
		std::vector<CarriedCargoInfo> carried;

		const bool targetValid = IsValidLiveTarget(ta, target);
		for (size_t i = 0; i < transports.size(); ++i)
		{
			UnitStruct* t = transports[i];
			CollectCurrentCargo(ta, t, &carried);
			const unsigned int actualCargo = static_cast<unsigned int>(carried.size());
			const QueueSummary queue = AnalyzeTransportQueue(ta, t, actualCargo);
			const unsigned int capacity = static_cast<unsigned int>(t->UnitType->transportcapacity);

			LoadCandidate cand;
			cand.slot = static_cast<int>(t->UnitInGameIndex);
			if (shiftHeld && queue.hasEndPos)
			{
				cand.effX = queue.endX;
				cand.effDepth = queue.endDepth;
			}
			else
			{
				cand.effX = ScaledFixedX(t);
				cand.effDepth = ScaledFixedDepth(t);
			}
			cand.canTransportTarget = (targetValid && target != t)
				? (canTransportFn(t, target) != 0)
				: false;
			const bool allowProjectedFromFull =
#if TRANSPORT_QUEUE_CAPACITY_ENABLE
				true;
#else
				cand.canTransportTarget;
#endif
			cand.hasRemainingCapacity = shiftHeld
				? (queue.projectedCargo < capacity && (actualCargo < capacity || allowProjectedFromFull))
				: (actualCargo < capacity);
			cand.hasPendingPickup = queue.hasPendingPickup;
			outCandidates->push_back(cand);
		}
	}

	void BuildUnloadCandidates(
		const TAdynmemStruct* ta,
		const std::vector<UnitStruct*>& transports,
		std::vector<UnloadCandidate>* outCandidates)
	{
		outCandidates->clear();
		outCandidates->reserve(transports.size());

		std::vector<CarriedCargoInfo> carried;
		for (size_t i = 0; i < transports.size(); ++i)
		{
			const UnitStruct* t = transports[i];
			const int slot = static_cast<int>(t->UnitInGameIndex);
			CollectCurrentCargo(ta, t, &carried);
			const unsigned int actualCargo = static_cast<unsigned int>(carried.size());
			const QueueSummary queue = AnalyzeTransportQueue(ta, t, actualCargo);
			if (!queue.hasPendingPickup)
				g_pickupHistory.ClearPendingAssign(slot);

			UnloadCandidate cand;
			cand.slot = slot;
			cand.actualCargo = actualCargo;
			cand.projectedCargo = queue.projectedCargo;
			cand.hasPendingUnload = queue.hasPendingUnload;
			if (actualCargo > 0)
			{
				cand.cargoPickupSeq = g_pickupHistory.QueryEarliestCargoPickupSeq(slot, carried);
			}
			else if (queue.hasPendingPickup)
			{
				std::uint64_t assignSeq = 0;
				if (g_pickupHistory.QueryPendingAssignSeq(
					slot,
					reinterpret_cast<std::uintptr_t>(t),
					t->UnitID,
					&assignSeq))
				{
					cand.hasAssignSeq = true;
					cand.pendingPickupSeq = assignSeq;
				}
				else
				{
					cand.hasAssignSeq = false;
					cand.pendingPickupSeq = queue.earliestPendingPickupStartTime;
				}
			}
			outCandidates->push_back(cand);
		}
	}

	UnitStruct* FindTransportBySlot(const std::vector<UnitStruct*>& transports, int slot)
	{
		for (size_t i = 0; i < transports.size(); ++i)
		{
			if (static_cast<int>(transports[i]->UnitInGameIndex) == slot)
				return transports[i];
		}
		return nullptr;
	}

	// Replaces CALL 0x0048C9B0 at 0x0048AD25 in AttachUnit_Apply.
	void __stdcall OnAttachUnitPostApply(UnitStruct* cargo)
	{
		reinterpret_cast<DeselectIfCarriedFn>(kDeselectIfCarriedAddr)(cargo);

		if (!cargo)
			return;
		const TAdynmemStruct* ta = *reinterpret_cast<TAdynmemStruct* const*>(kTADynMemPtrAddr);
		int localId = -1;
		if (!SyncGameSessionAndGetLocalPlayer(ta, &localId))
			return;
		if (!IsUnitInArray(ta, cargo))
			return;

		const int cargoSlot = static_cast<int>(cargo->UnitInGameIndex);
		UnitStruct* carrier = cargo->TransporterUnit_p;
		if (carrier == nullptr)
		{
			g_pickupHistory.OnUnitDetached(cargoSlot);
			return;
		}
		if (!IsUnitInArray(ta, carrier) || static_cast<int>(carrier->cOwnerID) != localId)
			return;

		// Only non-VTOL transports re-attach the same cargo across internal pieces (crane -> deck).
		const bool preserveSameCarrierSeq =
			(carrier->UnitType != nullptr && (carrier->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::canfly) == 0);
		g_pickupHistory.OnUnitAttached(
			cargoSlot,
			reinterpret_cast<std::uintptr_t>(cargo),
			cargo->UnitID,
			static_cast<int>(carrier->UnitInGameIndex),
			preserveSameCarrierSeq);
	}

	bool AnyTransportResolvesPickup(
		TAdynmemStruct* ta,
		const std::vector<UnitStruct*>& transports,
		unsigned int orderIntent,
		UnitStruct* target)
	{
		if (!IsValidLiveTarget(ta, target))
			return false;
		ResolveMissionIntentFn resolveFn =
			reinterpret_cast<ResolveMissionIntentFn>(kResolveMissionIntentAddr);
		for (size_t i = 0; i < transports.size(); ++i)
		{
			if (transports[i] == target)
				continue;
			unsigned char testIdx = 0;
			resolveFn(&testIdx, orderIntent, transports[i], target, &ta->MouseMapPos);
			if (IsPickupOrderIndex(testIdx))
				return true;
		}
		return false;
	}

	int __stdcall ResolveCursorProc(PInlineX86StackBuffer buf)
	{
		TAdynmemStruct* ta = *reinterpret_cast<TAdynmemStruct**>(kTADynMemPtrAddr);
		int localId = -1;
		if (!SyncGameSessionAndGetLocalPlayer(ta, &localId) || !RefreshMissionOrderIds())
			return 0;

		const unsigned char prepared = ta->PrepareOrder_Type;
		const bool isExplicitLoad = (prepared == static_cast<unsigned char>(ordertype::LOAD));
		const bool isExplicitUnload = (prepared == static_cast<unsigned char>(ordertype::UNLOAD));
		// Use message-queue synchronized GetKeyState to align cursor preview with MOUSEEVENT::fwKeys.
		const bool shiftHeld = (DisplayFrontend::GetKeyState(VK_SHIFT) & 0x8000) != 0;

		if (!isExplicitLoad && !isExplicitUnload)
		{
			if (g_session.Mode() == SessionMode::ExplicitLoad
				|| g_session.Mode() == SessionMode::ExplicitUnload)
			{
				g_session.Reset();
			}

			// Implicit Load cursor feedback ONLY when MOVE is prepared (case 2 of 0x43E490, where
			// vanilla displays the Load cursor over loadable units and TAMapClick never runs
			// DeselectAllUnits). Never override STOP (case 1), where vanilla returns 0x0F (select
			// unit) over friendly units in both interfaces and TAMapClick (0x499041-0x49905C) turns
			// cursor >= 0x11 into DeselectAllUnits in the right-click interface.
			if (prepared != static_cast<unsigned char>(ordertype::MOVE) || ta->MouseOverUnit == 0)
				return 0;

			std::vector<UnitStruct*> transports;
			std::vector<int> sortedSlots;
			unsigned int nonTransportCount = 0;
			CollectSelectedLocalUnits(ta, localId, &transports, &sortedSlots, &nonTransportCount);
			if (transports.size() < 2 || nonTransportCount != 0)
				return 0;

			UnitStruct* target = ResolveUnitBySlot(ta, ta->MouseOverUnit);
			if (!target || !AnyTransportResolvesPickup(ta, transports, prepared, target))
				return 0;

			const bool blocked =
				target->TransporterUnit_p != nullptr
				|| IsTargetAlreadyQueuedForPickup(transports, target);
			std::vector<LoadCandidate> candidates;
			BuildLoadCandidates(ta, transports, target, shiftHeld, &candidates);

			TransportSessionState previewSession;
			const TransportSessionState& activeSession =
				(shiftHeld && g_session.Mode() == SessionMode::ImplicitLoad) ? g_session : previewSession;
			const LoadSelectionResult sel = SelectBestLoadTransport(
				candidates,
				static_cast<int>(target->UnitInGameIndex),
				ScaledFixedX(target),
				ScaledFixedDepth(target),
				blocked,
				shiftHeld,
				activeSession);
			if (sel.chosenSlot < 0)
			{
				buf->Eax = kCursorUnavailable;
				buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kResolveCursorRetAddr);
				return X86STRACKBUFFERCHANGE;
			}
			return 0;
		}

		std::vector<UnitStruct*> transports;
		std::vector<int> sortedSlots;
		CollectSelectedLocalUnits(ta, localId, &transports, &sortedSlots, nullptr);
		if (transports.size() < 2)
			return 0;

		const SessionMode mode = isExplicitLoad ? SessionMode::ExplicitLoad : SessionMode::ExplicitUnload;
		g_session.Sync(mode, sortedSlots);

		if (isExplicitLoad)
		{
			UnitStruct* target = ResolveUnitBySlot(ta, ta->MouseOverUnit);
			if (!IsValidLiveTarget(ta, target))
				return 0;

			const bool blocked =
				target->TransporterUnit_p != nullptr
				|| IsTargetAlreadyQueuedForPickup(transports, target);
			std::vector<LoadCandidate> candidates;
			BuildLoadCandidates(ta, transports, target, shiftHeld, &candidates);
			const LoadSelectionResult sel = SelectBestLoadTransport(
				candidates,
				static_cast<int>(target->UnitInGameIndex),
				ScaledFixedX(target),
				ScaledFixedDepth(target),
				blocked,
				shiftHeld,
				g_session);
			if (sel.chosenSlot < 0)
			{
				buf->Eax = kCursorUnavailable;
				buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kResolveCursorRetAddr);
				return X86STRACKBUFFERCHANGE;
			}
			return 0;
		}

		// Explicit Unload cursor: show unavailable when zero eligible transports remain (e.g.
		// en-route empty transports before Shift is held, preventing accidental cancellation).
		std::vector<UnloadCandidate> candidates;
		BuildUnloadCandidates(ta, transports, &candidates);
		if (SelectBestUnloadTransport(candidates, shiftHeld, g_session).chosenSlot < 0)
		{
			buf->Eax = kCursorUnavailable;
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kResolveCursorRetAddr);
			return X86STRACKBUFFERCHANGE;
		}
		return 0;
	}

	bool HandleLoadDispatch(
		TAdynmemStruct* ta,
		const std::vector<UnitStruct*>& transports,
		const std::vector<int>& sortedSlots,
		SessionMode mode,
		unsigned int orderIntent,
		bool shiftFlag,
		Position_Dword* worldPos,
		int lPar1,
		int lPar2)
	{
		if (mode == SessionMode::ImplicitLoad && !shiftFlag)
			g_session.Reset();
		g_session.Sync(mode, sortedSlots);

		UnitStruct* target = ResolveUnitBySlot(ta, ta->MouseOverUnit);
		if (!IsValidLiveTarget(ta, target))
		{
			return mode == SessionMode::ExplicitLoad;
		}

		const bool targetBlocked =
			target->TransporterUnit_p != nullptr
			|| IsTargetAlreadyQueuedForPickup(transports, target);

		std::vector<LoadCandidate> candidates;
		BuildLoadCandidates(ta, transports, target, shiftFlag, &candidates);

		const LoadSelectionResult sel = SelectBestLoadTransport(
			candidates,
			static_cast<int>(target->UnitInGameIndex),
			ScaledFixedX(target),
			ScaledFixedDepth(target),
			targetBlocked,
			shiftFlag,
			g_session);

		if (sel.chosenSlot < 0)
		{
			// On battlefield/megamap TAMapClick, ResolveCursorProc's 0x13 cursor drops the click
			// before 0x48CF30 is reached; this guard remains for direct SendOrder callers.
			if (mode == SessionMode::ExplicitLoad
				&& CountLoadTransportsWithCapacity(candidates) == 0)
			{
				g_terminateModeAfterDispatch = true;
				g_session.Reset();
			}
			return true;
		}

		UnitStruct* chosen = FindTransportBySlot(transports, sel.chosenSlot);
		if (!chosen)
			return true;

		ResolveMissionIntentFn resolveFn =
			reinterpret_cast<ResolveMissionIntentFn>(kResolveMissionIntentAddr);
		unsigned char missionIdx = 0;
		resolveFn(&missionIdx, orderIntent, chosen, target, &ta->MouseMapPos);
		if (!IsPickupOrderIndex(missionIdx))
			return false;

		std::vector<CarriedCargoInfo> carried;
		CollectCurrentCargo(ta, chosen, &carried);
		const QueueSummary beforeQueue = AnalyzeTransportQueue(
			ta, chosen, static_cast<unsigned int>(carried.size()));

		NewMainOrder2UnitFn newOrderFn =
			reinterpret_cast<NewMainOrder2UnitFn>(kNewMainOrder2UnitAddr);
		newOrderFn(missionIdx, shiftFlag ? 1 : 0, chosen, target, worldPos, lPar1, lPar2);

		g_pickupHistory.OnLoadAssigned(
			sel.chosenSlot,
			reinterpret_cast<std::uintptr_t>(chosen),
			chosen->UnitID,
			shiftFlag && beforeQueue.hasPendingPickup);

		if (sel.startedNewRound)
			g_session.ClearAssignedTransports();
		g_session.MarkTransportAssigned(sel.chosenSlot);
		g_session.MarkTargetAssigned(static_cast<int>(target->UnitInGameIndex));

		// Re-check remaining transports after this assignment. For multi-capacity transports
		// (e.g. transport ships) in a Shift chain, once every transport has received one pickup
		// in this round we cycle into a fresh round if any transport still has open capacity;
		// once no transport has remaining capacity (e.g. capacity-1 transports after 1 click each),
		// explicit Load terminates cleanly.
		BuildLoadCandidates(ta, transports, target, shiftFlag, &candidates);
		if (CountRemainingLoadTransports(candidates, g_session) == 0)
		{
			if (shiftFlag && CountLoadTransportsWithCapacity(candidates) > 0)
			{
				g_session.ClearAssignedTransports();
			}
			else if (mode == SessionMode::ExplicitLoad)
			{
				g_terminateModeAfterDispatch = true;
				g_session.Reset();
			}
		}
		return true;
	}

	bool HandleUnloadDispatch(
		TAdynmemStruct* ta,
		const std::vector<UnitStruct*>& transports,
		const std::vector<int>& sortedSlots,
		bool shiftFlag,
		Position_Dword* worldPos,
		int lPar1,
		int lPar2)
	{
		g_session.Sync(SessionMode::ExplicitUnload, sortedSlots);

		std::vector<UnloadCandidate> candidates;
		BuildUnloadCandidates(ta, transports, &candidates);

		const UnloadSelectionResult sel = SelectBestUnloadTransport(candidates, shiftFlag, g_session);
		if (sel.chosenSlot < 0)
		{
			// On battlefield/megamap TAMapClick, ResolveCursorProc's 0x13 cursor drops the click
			// before 0x48CF30 is reached; this guard remains for direct SendOrder callers.
			if (CountUnloadTransportsWithCargo(candidates, shiftFlag) == 0)
			{
				g_terminateModeAfterDispatch = true;
				g_session.Reset();
			}
			return true;
		}

		UnitStruct* chosen = FindTransportBySlot(transports, sel.chosenSlot);
		if (!chosen)
			return true;

		ResolveMissionIntentFn resolveFn =
			reinterpret_cast<ResolveMissionIntentFn>(kResolveMissionIntentAddr);
		unsigned char missionIdx = 0;
		// Matches vanilla MOUSE_EVENT_2UnitOrder_ (FUN_0043E470(5) == 0 => targetUnit = nullptr).
		resolveFn(&missionIdx, static_cast<unsigned int>(ordertype::UNLOAD), chosen, nullptr, &ta->MouseMapPos);
		if (missionIdx != 0)
		{
			NewMainOrder2UnitFn newOrderFn =
				reinterpret_cast<NewMainOrder2UnitFn>(kNewMainOrder2UnitAddr);
			newOrderFn(missionIdx, shiftFlag ? 1 : 0, chosen, nullptr, worldPos, lPar1, lPar2);
			if (sel.startedNewRound)
				g_session.ClearAssignedTransports();
			g_session.MarkTransportAssigned(sel.chosenSlot);
		}

		BuildUnloadCandidates(ta, transports, &candidates);
		if (CountRemainingUnloadTransports(candidates, shiftFlag, g_session) == 0)
		{
			if (shiftFlag && CountUnloadTransportsWithCargo(candidates, true) > 0)
			{
				g_session.ClearAssignedTransports();
			}
			else
			{
				g_terminateModeAfterDispatch = true;
				g_session.Reset();
			}
		}
		return true;
	}

	int __stdcall MouseEventOrderProc(PInlineX86StackBuffer buf)
	{
		g_terminateModeAfterDispatch = false;

		TAdynmemStruct* ta = *reinterpret_cast<TAdynmemStruct**>(kTADynMemPtrAddr);
		int localId = -1;
		if (!SyncGameSessionAndGetLocalPlayer(ta, &localId) || !RefreshMissionOrderIds())
			return 0;

		// __stdcall stack at 0x0048CF30 entry:
		//   [Esp+0x04] const MOUSEEVENT* mouseEvent (fwKeys at +0x08, MK_SHIFT = 0x04)
		//   [Esp+0x08] unsigned int orderIntent (low byte)
		//   [Esp+0x0C] unsigned int explicitCobIndex
		//   [Esp+0x10] Position_Dword* worldPos
		//   [Esp+0x14] int lPar1
		//   [Esp+0x18] int lPar2
		const MOUSEEVENT* mouseEvent = *reinterpret_cast<const MOUSEEVENT* const*>(buf->Esp + 0x04u);
		const unsigned int orderIntent = (*reinterpret_cast<const DWORD*>(buf->Esp + 0x08u)) & 0xFFu;
		Position_Dword* worldPos = *reinterpret_cast<Position_Dword* const*>(buf->Esp + 0x10u);
		const int lPar1 = *reinterpret_cast<const int*>(buf->Esp + 0x14u);
		const int lPar2 = *reinterpret_cast<const int*>(buf->Esp + 0x18u);

		if (!mouseEvent || orderIntent == 0)
		{
			g_session.Reset();
			return 0;
		}

		const bool shiftFlag = (mouseEvent->fwKeys & kMouseEventShiftKey) != 0;

		std::vector<UnitStruct*> transports;
		std::vector<int> sortedSlots;
		unsigned int nonTransportCount = 0;
		CollectSelectedLocalUnits(ta, localId, &transports, &sortedSlots, &nonTransportCount);

		if (transports.size() < 2)
		{
			g_session.Reset();
			return 0;
		}

		bool handled = false;
		if (orderIntent == static_cast<unsigned int>(ordertype::LOAD))
		{
			handled = HandleLoadDispatch(
				ta, transports, sortedSlots, SessionMode::ExplicitLoad,
				orderIntent, shiftFlag, worldPos, lPar1, lPar2);
		}
		else if (orderIntent == static_cast<unsigned int>(ordertype::UNLOAD))
		{
			handled = HandleUnloadDispatch(
				ta, transports, sortedSlots, shiftFlag, worldPos, lPar1, lPar2);
		}
		else if ((orderIntent == static_cast<unsigned int>(ordertype::STOP)
				|| orderIntent == static_cast<unsigned int>(ordertype::MOVE))
			&& nonTransportCount == 0
			&& ta->MouseOverUnit != 0)
		{
			// Smart right-click / left-click Load on a friendly loadable unit with pure transports.
			UnitStruct* target = ResolveUnitBySlot(ta, ta->MouseOverUnit);
			if (target != nullptr && AnyTransportResolvesPickup(ta, transports, orderIntent, target))
			{
				handled = HandleLoadDispatch(
					ta, transports, sortedSlots, SessionMode::ImplicitLoad,
					orderIntent, shiftFlag, worldPos, lPar1, lPar2);
			}
			else
			{
				g_session.Reset();
			}
		}
		else
		{
			g_session.Reset();
		}

		if (!handled)
			return 0;

		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kMouseEventOrderRetAddr);
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall BattlefieldShiftLatchProc(PInlineX86StackBuffer buf)
	{
		if (!g_terminateModeAfterDispatch)
			return 0;

		g_terminateModeAfterDispatch = false;
		// Jump directly into TA's native STOP reset (PrepareOrder_Type=1, clears BuildSpotState
		// bit 0x20, unpresses sidebar order gadget via "STOP").
		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kBattlefieldStopResetAddr);
		return X86STRACKBUFFERCHANGE;
	}
}

namespace MultiTransportOrders
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kAttachPostApplyCallAddr, kExpectedAttachCallBytes, sizeof(kExpectedAttachCallBytes))
			|| !HasExpectedBytes(kMouseEventOrderEntryAddr, kExpectedMouseOrderBytes, sizeof(kExpectedMouseOrderBytes))
			|| !HasExpectedBytes(kResolveCursorEntryAddr, kExpectedResolveCursorBytes, sizeof(kExpectedResolveCursorBytes))
			|| !HasExpectedBytes(kBattlefieldShiftLatchAddr, kExpectedShiftLatchBytes, sizeof(kExpectedShiftLatchBytes)))
		{
			return;
		}

		g_attachCallPatch[0] = 0xE8;
		const int rel = static_cast<int>(
			reinterpret_cast<uintptr_t>(&OnAttachUnitPostApply)
			- (static_cast<uintptr_t>(kAttachPostApplyCallAddr) + 5u));
		std::memcpy(&g_attachCallPatch[1], &rel, sizeof(rel));
		g_attachPostApplyHook.reset(new SingleHook(
			kAttachPostApplyCallAddr,
			sizeof(g_attachCallPatch),
			INLINE_MODIFYCODE,
			g_attachCallPatch));

		g_mouseOrderHook.reset(new InlineSingleHook(
			kMouseEventOrderEntryAddr,
			sizeof(kExpectedMouseOrderBytes),
			INLINE_5BYTESLAGGERJMP,
			MouseEventOrderProc));

		g_resolveCursorHook.reset(new InlineSingleHook(
			kResolveCursorEntryAddr,
			sizeof(kExpectedResolveCursorBytes),
			INLINE_5BYTESLAGGERJMP,
			ResolveCursorProc));

		g_shiftLatchHook.reset(new InlineSingleHook(
			kBattlefieldShiftLatchAddr,
			sizeof(kExpectedShiftLatchBytes),
			INLINE_5BYTESLAGGERJMP,
			BattlefieldShiftLatchProc));

		g_installed = true;
	}

	void Shutdown()
	{
		g_shiftLatchHook.reset();
		g_resolveCursorHook.reset();
		g_mouseOrderHook.reset();
		g_attachPostApplyHook.reset();
		ResetPerGameState();
		g_cachedMissionTableBegin = 0;
		g_missionIds = {};
		g_lastUnitsBegin = nullptr;
		g_lastUnitsEnd = nullptr;
		g_lastGameTime = -1;
		g_installed = false;
	}
}

#endif // MULTI_TRANSPORT_ORDERS_ENABLE
