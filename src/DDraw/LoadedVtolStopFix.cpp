#include "LoadedVtolStopFix.h"

#if LOADED_VTOL_STOP_FIX_ENABLE

#include <windows.h>

#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"

namespace
{
	const DWORD kStopLandCheckAddr = 0x00401C55u;
	const DWORD kStopReturnCompleteAddr = 0x00401CB2u;

	// 00401C55: mov ecx, [esi+0x92] (inside STOP @0x00401C20, right after `(UnitStateMask & 3) == 2`)
	const BYTE kExpectedStopLandBytes[6] = {
		0x8B, 0x8E, 0x92, 0x00, 0x00, 0x00
	};

	std::unique_ptr<InlineSingleHook> g_stopLandHook;
	bool g_installed = false;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[LoadedVtolStopFix] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	int __stdcall StopLandCheckProc(PInlineX86StackBuffer buf)
	{
		// At 0x00401C55: Esi = UnitStruct* unit, stack has only saved Esi (matching 0x00401CB2).
		const UnitStruct* unit = reinterpret_cast<const UnitStruct*>(buf->Esi);
		if (!LoadedVtolStopFix::ShouldSkipStopLanding(unit))
			return 0;

		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kStopReturnCompleteAddr);
		return X86STRACKBUFFERCHANGE;
	}
}

namespace LoadedVtolStopFix
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kStopLandCheckAddr, kExpectedStopLandBytes, sizeof(kExpectedStopLandBytes)))
			return;

		g_stopLandHook.reset(new InlineSingleHook(
			kStopLandCheckAddr,
			static_cast<int>(sizeof(kExpectedStopLandBytes)),
			INLINE_5BYTESLAGGERJMP,
			StopLandCheckProc));
		g_installed = true;
	}

	void Shutdown()
	{
		if (!g_installed)
			return;

		g_stopLandHook.reset();
		g_installed = false;
	}
}

#endif
