#include "TransportUnloadOrientationFix.h"

#if TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE

#include <windows.h>

#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"

namespace
{
	const DWORD kAttachUnitDetachAddr = 0x0048ACAFu;

	// 0048ACAF: mov ecx, [esi+0x110] (detach-only branch in AttachUnit_Apply @0x0048AB70,
	// reached only when carrier == NULL and before TransporterUnit_p is cleared at 0x0048ACD2)
	const BYTE kExpectedAttachDetachBytes[6] = {
		0x8B, 0x8E, 0x10, 0x01, 0x00, 0x00
	};

	std::unique_ptr<InlineSingleHook> g_attachDetachHook;
	bool g_installed = false;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[TransportUnloadOrientationFix] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	int __stdcall AttachUnitDetachProc(PInlineX86StackBuffer buf)
	{
		// At 0x0048ACAF: Esi = UnitStruct* cargo (alive, non-null), Ebp = const BYTE* packet
		// (packet[6] & 3 is target movement layer: 1 = ground/surface, 2 = airborne VTOL).
		UnitStruct* cargo = reinterpret_cast<UnitStruct*>(buf->Esi);
		const BYTE* packet = reinterpret_cast<const BYTE*>(buf->Ebp);
		if (packet != nullptr)
		{
			TransportUnloadOrientationFix::ResetPitchAndRollOnDetach(cargo, packet[6]);
		}
		return 0;
	}
}

namespace TransportUnloadOrientationFix
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kAttachUnitDetachAddr, kExpectedAttachDetachBytes, sizeof(kExpectedAttachDetachBytes)))
			return;

		g_attachDetachHook.reset(new InlineSingleHook(
			kAttachUnitDetachAddr,
			static_cast<int>(sizeof(kExpectedAttachDetachBytes)),
			INLINE_5BYTESLAGGERJMP,
			AttachUnitDetachProc));
		g_installed = true;
	}

	void Shutdown()
	{
		if (!g_installed)
			return;

		g_attachDetachHook.reset();
		g_installed = false;
	}
}

#endif
