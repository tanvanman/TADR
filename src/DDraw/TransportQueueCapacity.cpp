#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "TransportQueueCapacity.h"

#if TRANSPORT_QUEUE_CAPACITY_ENABLE

#include <windows.h>

#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"
#include "oddraw.h"

namespace
{
	const DWORD kTADynMemPtrAddr = 0x00511DE8u;
	const DWORD kCanTransportCapacityAddr = 0x00489ACBu;
	const DWORD kCanTransportRejectTarget = 0x00489AF6u;
	const DWORD kCanTransportAcceptTarget = 0x00489AFEu;

	const DWORD kGroundPickupGuardAddr = 0x0040679Cu;
	const DWORD kGroundPickupRejectTarget = 0x004068DCu;

	const DWORD kMissionOrderTableBeginPtr = 0x00512344u;
	const DWORD kMissionOrderTableEndPtr = 0x00512348u;
	const DWORD kMissionOrderFindByNameAddr = 0x00438760u;

	// 00489ACB: mov eax, [ecx+0x8A]
	const BYTE kExpectedCanTransportBytes[6] = {
		0x8B, 0x81, 0x8A, 0x00, 0x00, 0x00
	};

	// 0040679C: xor ecx, ecx / mov cl, [esi+0x5] / cmp ecx, 0x5
	const BYTE kExpectedGroundPickupBytes[8] = {
		0x33, 0xC9, 0x8A, 0x4E, 0x05, 0x83, 0xF9, 0x05
	};

	typedef unsigned char* (__thiscall* MissionOrderFindByNameFn)(unsigned char* outIndex, const char* name);

	std::unique_ptr<InlineSingleHook> g_canTransportHook;
	std::unique_ptr<InlineSingleHook> g_groundPickupHook;
	bool g_installed = false;

	DWORD g_cachedMissionTableBegin = 0;
	TransportQueueCapacity::MissionOrderIds g_missionIds = {};

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[TransportQueueCapacity] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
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
		TransportQueueCapacity::MissionOrderIds ids = {};
		findByName(&ids.vtolPickup, "VTOL_PICKUP");
		findByName(&ids.groundPickup, "GROUND_PICKUP");
		findByName(&ids.vtolUnload, "VTOL_UNLOAD");
		findByName(&ids.groundUnload, "GROUND_UNLOAD");
		findByName(&ids.vtolLanding, "VTOL_LANDING");

		g_missionIds = ids;
		g_cachedMissionTableBegin = tableBegin;
		return true;
	}

	bool IsShiftQueueContextForLocalHuman(const TAdynmemStruct* ta, const UnitStruct* transport)
	{
		if (!ta || !transport)
			return false;
		if (DataShare && DataShare->PlayingDemo)
			return false;

		const int localId = static_cast<int>(ta->LocalHumanPlayer_PlayerID);
		if (localId < 0 || localId >= PLAYERNUM)
			return false;
		if (static_cast<int>(transport->cOwnerID) != localId)
			return false;

		const PlayerStruct& localPlayer = ta->Players[localId];
		if (localPlayer.My_PlayerType != Player_LocalHuman)
			return false;
		if (localPlayer.PlayerInfo != nullptr && (localPlayer.PlayerInfo->PropertyMask & WATCH) != 0)
			return false;

		return (DisplayFrontend::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
	}

	int __stdcall CanTransportCapacityProc(PInlineX86StackBuffer buf)
	{
		// At 0x00489ACB: Ecx = transport, Ebx = target, Edi = transport->UnitType, Esi = target->UnitType.
		// Live registers at 0x00489AFE are Ebx/Esi/Edi only; Eax/Ecx/Edx are dead on entry there.
		const UnitStruct* transport = reinterpret_cast<const UnitStruct*>(buf->Ecx);
		const UnitStruct* target = reinterpret_cast<const UnitStruct*>(buf->Ebx);
		const TAdynmemStruct* ta = *reinterpret_cast<TAdynmemStruct* const*>(kTADynMemPtrAddr);

		const bool shiftHeld = IsShiftQueueContextForLocalHuman(ta, transport);
		const bool idsReady = shiftHeld && RefreshMissionOrderIds();

		const bool hasClickPos = (ta != nullptr);
		const unsigned int clickX = hasClickPos ? TransportQueueCapacity::FixedPointX(ta->MouseMapPos) : 0u;
		const unsigned int clickDepth = hasClickPos ? TransportQueueCapacity::FixedPointDepth(ta->MouseMapPos) : 0u;

		const bool accept = TransportQueueCapacity::CanTransportAcceptLoad(
			transport,
			target,
			shiftHeld && idsReady,
			g_missionIds,
			hasClickPos,
			clickX,
			clickDepth);

		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(
			accept ? kCanTransportAcceptTarget : kCanTransportRejectTarget);
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall GroundPickupCapacityGuardProc(PInlineX86StackBuffer buf)
	{
		// At 0x0040679C: Eax = target (non-null), Esi = order, [Esp+0x0C] = carrier.
		const UnitStruct* target = reinterpret_cast<const UnitStruct*>(buf->Eax);
		const UnitStruct* carrier = *reinterpret_cast<UnitStruct* const*>(buf->Esp + 0x0Cu);

		if (!TransportQueueCapacity::ShouldRejectGroundPickupAtExecution(carrier, target))
			return 0;

		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kGroundPickupRejectTarget);
		return X86STRACKBUFFERCHANGE;
	}
}

namespace TransportQueueCapacity
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kCanTransportCapacityAddr, kExpectedCanTransportBytes, sizeof(kExpectedCanTransportBytes))
			|| !HasExpectedBytes(kGroundPickupGuardAddr, kExpectedGroundPickupBytes, sizeof(kExpectedGroundPickupBytes)))
		{
			return;
		}

		g_canTransportHook.reset(new InlineSingleHook(
			kCanTransportCapacityAddr,
			sizeof(kExpectedCanTransportBytes),
			INLINE_5BYTESLAGGERJMP,
			CanTransportCapacityProc));

		g_groundPickupHook.reset(new InlineSingleHook(
			kGroundPickupGuardAddr,
			sizeof(kExpectedGroundPickupBytes),
			INLINE_5BYTESLAGGERJMP,
			GroundPickupCapacityGuardProc));

		g_installed = true;
	}

	void Shutdown()
	{
		g_groundPickupHook.reset();
		g_canTransportHook.reset();
		g_cachedMissionTableBegin = 0;
		g_missionIds = {};
		g_installed = false;
	}
}

#endif // TRANSPORT_QUEUE_CAPACITY_ENABLE
