#include "VtolPickupContentionFix.h"

#if VTOL_PICKUP_CONTENTION_FIX_ENABLE

#include <windows.h>

#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"
#if TRANSPORT_ANIMATIONS_ENABLE
#include "TransportAnimations.h"
#endif

namespace
{
	const DWORD kVtolPickupCheckAddr = 0x004111C5u;
	const DWORD kVtolPickupAbortEpilogue = 0x0041152Bu;
	const DWORD kAttachUnitAttachedAddr = 0x0048AC88u;
	const DWORD kMissionOrderTableBeginPtr = 0x00512344u;
	const DWORD kMissionOrderTableEndPtr = 0x00512348u;
	const DWORD kMissionOrderFindByNameAddr = 0x00438760u;
	const DWORD kCobStartScriptAddr = 0x004B0940u;

	// 004111C5: mov edx, [esp+0x30] / test edx, 0x10048
	const BYTE kExpectedVtolPickupBytes[10] = {
		0x8B, 0x54, 0x24, 0x30,
		0xF7, 0xC2, 0x48, 0x00, 0x01, 0x00
	};

	// 0048AC88: mov edx, [esi+0x110] (attach-only branch after TransporterUnit_p / FirstTransportedUnit_p writes)
	const BYTE kExpectedAttachUnitBytes[6] = {
		0x8B, 0x96, 0x10, 0x01, 0x00, 0x00
	};

	typedef unsigned char* (__thiscall* MissionOrderFindByNameFn)(unsigned char* outIndex, const char* name);
	typedef int (__thiscall* CobStartScriptFn)(void* cobHandle, const char* scriptName, int param, int runNow);

	std::unique_ptr<InlineSingleHook> g_vtolPickupHook;
	std::unique_ptr<InlineSingleHook> g_attachUnitHook;
	bool g_installed = false;

	DWORD g_cachedMissionTableBegin = 0;
	unsigned char g_vtolPickupIndex = 0;
	unsigned char g_groundPickupIndex = 0;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[VtolPickupContentionFix] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	void RefreshMissionOrderIndices()
	{
		const DWORD tableBegin = *reinterpret_cast<const DWORD*>(kMissionOrderTableBeginPtr);
		const DWORD tableEnd = *reinterpret_cast<const DWORD*>(kMissionOrderTableEndPtr);
		if (tableBegin == 0 || tableEnd <= tableBegin)
		{
			g_cachedMissionTableBegin = 0;
			g_vtolPickupIndex = 0;
			g_groundPickupIndex = 0;
			return;
		}
		if (tableBegin == g_cachedMissionTableBegin)
			return;

		MissionOrderFindByNameFn findByName =
			reinterpret_cast<MissionOrderFindByNameFn>(kMissionOrderFindByNameAddr);
		unsigned char vtolIdx = 0;
		unsigned char groundIdx = 0;
		findByName(&vtolIdx, "VTOL_PICKUP");
		findByName(&groundIdx, "GROUND_PICKUP");

		g_vtolPickupIndex = vtolIdx;
		g_groundPickupIndex = groundIdx;
		g_cachedMissionTableBegin = tableBegin;
	}

	int __stdcall VtolPickupCheckProc(PInlineX86StackBuffer buf)
	{
		// At 0x004111C5: Eax = target (non-null), Edi = order, [Esp+0x28] = carrier.
		const UnitStruct* target = reinterpret_cast<const UnitStruct*>(buf->Eax);
		const UnitOrdersStruct* order = reinterpret_cast<const UnitOrdersStruct*>(buf->Edi);
		const UnitStruct* carrier = *reinterpret_cast<UnitStruct* const*>(buf->Esp + 0x28u);

		if (!VtolPickupContentionFix::ShouldAbortVtolPickup(carrier, order, target))
			return 0;

		if (VtolPickupContentionFix::NeedsEndTransportOnAbort(order) && carrier->UnkPTR2 != nullptr)
		{
#if TRANSPORT_ANIMATIONS_ENABLE
			TransportAnimations::NotifyTransportScript(carrier);
#endif
			reinterpret_cast<CobStartScriptFn>(kCobStartScriptAddr)(
				carrier->UnkPTR2, "EndTransport", 0, 0);
		}

		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kVtolPickupAbortEpilogue);
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall AttachUnitWakeProc(PInlineX86StackBuffer buf)
	{
		// At 0x0048AC88: Esi = cargo, Edi = carrier (non-null, links already updated).
		UnitStruct* cargo = reinterpret_cast<UnitStruct*>(buf->Esi);
		const UnitStruct* carrier = reinterpret_cast<const UnitStruct*>(buf->Edi);

		RefreshMissionOrderIndices();
		VtolPickupContentionFix::WakeCompetingPickupOrders(
			cargo, carrier, g_vtolPickupIndex, g_groundPickupIndex);
		return 0;
	}
}

namespace VtolPickupContentionFix
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kVtolPickupCheckAddr, kExpectedVtolPickupBytes, sizeof(kExpectedVtolPickupBytes))
			|| !HasExpectedBytes(kAttachUnitAttachedAddr, kExpectedAttachUnitBytes, sizeof(kExpectedAttachUnitBytes)))
		{
			return;
		}

		g_vtolPickupHook.reset(new InlineSingleHook(
			kVtolPickupCheckAddr,
			sizeof(kExpectedVtolPickupBytes),
			INLINE_5BYTESLAGGERJMP,
			VtolPickupCheckProc));

		g_attachUnitHook.reset(new InlineSingleHook(
			kAttachUnitAttachedAddr,
			sizeof(kExpectedAttachUnitBytes),
			INLINE_5BYTESLAGGERJMP,
			AttachUnitWakeProc));

		g_installed = true;
	}

	void Shutdown()
	{
		g_attachUnitHook.reset();
		g_vtolPickupHook.reset();
		g_cachedMissionTableBegin = 0;
		g_vtolPickupIndex = 0;
		g_groundPickupIndex = 0;
		g_installed = false;
	}
}

#endif // VTOL_PICKUP_CONTENTION_FIX_ENABLE
