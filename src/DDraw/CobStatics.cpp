#include "config.h"

#if COB_STATICS_ZERO_ENABLE

#include "CobStatics.h"

#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"

#include <cstring>
#include <memory>

namespace
{
	const DWORD VA_ATTACH_CALL = 0x00485DACu;   // the setup 0x485D40's attach of the script file, the one call
	const DWORD VA_ATTACH      = 0x004B0720u;   // thiscall(object, file), ret 4; file is UnitDefStruct::cobDataPtr (0x485DA5)

	// call 0x4B0720, as the stock exe has it at 0x485DAC.
	const BYTE kStockCall[5] = { 0xE8, 0x6F, 0xA9, 0x02, 0x00 };

	// 0x4B0720..0x4B0770, 0x4B0720 from its entry to the statics' store, what the zeroing's bound rests
	// on: the object in esi (0x4B0726) and the file in edi (0x4B0722), the count read from the file's
	// +0x10 (0x4B0759), shifted to bytes, the realloc 0x4D84A0 (0x4B0769), its result stored at the
	// object's +0x10 (0x4B076E).
	const DWORD VA_ATTACH_STATICS = VA_ATTACH;
	const BYTE kStockStatics[0x51] = {
		0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x8B, 0xF1, 0x85, 0xFF, 0x89, 0x7E, 0x08, 0x74, 0x64, 0x57,
		0xE8, 0xBB, 0x1F, 0x00, 0x00, 0x89, 0x46, 0x0C, 0x8B, 0x47, 0x08, 0x8D, 0x0C, 0xC0, 0x8D, 0x14,
		0x48, 0x8B, 0x46, 0x14, 0xC1, 0xE2, 0x02, 0x52, 0x68, 0x84, 0x9C, 0x50, 0x00, 0x50, 0xE8, 0x4D,
		0x7D, 0x02, 0x00, 0x8B, 0x56, 0x10, 0x89, 0x46, 0x14, 0x8B, 0x4F, 0x10, 0x83, 0xC4, 0x0C, 0xC1,
		0xE1, 0x02, 0x51, 0x68, 0x74, 0x9C, 0x50, 0x00, 0x52, 0xE8, 0x32, 0x7D, 0x02, 0x00, 0x89, 0x46,
		0x10 };

	typedef void (__thiscall *AttachFn)(CobScriptObject* object, const CobHeader* file);

	bool g_installed = false;
	std::unique_ptr<SingleHook> g_hook;
	BYTE g_rel[4];

	// __fastcall stands in for the engine's thiscall: the object in ecx, edx unused, the file on the
	// stack, popped by the callee (ret 4).
	void __fastcall Attach(CobScriptObject* object, void*, const CobHeader* file)
	{
		reinterpret_cast<AttachFn>(VA_ATTACH)(object, file);
		// file is never NULL here (0x485D6A skips the setup without one); a failed allocation leaves
		// StaticVariables NULL. Both kept as a bound.
		if (file && object->StaticVariables)
			std::memset(object->StaticVariables, 0, static_cast<size_t>(file->StaticVariablesCount) * 4u);
	}

	bool ReadBytes(DWORD addr, BYTE* out, size_t len)
	{
		__try
		{
			std::memcpy(out, reinterpret_cast<const void*>(addr), len);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}
}

namespace CobStatics
{
	void Install()
	{
		if (g_installed)
			return;

		BYTE body[sizeof(kStockStatics)];
		if (!ReadBytes(VA_ATTACH_STATICS, body, sizeof(body)) || std::memcmp(body, kStockStatics, sizeof(body)) != 0)
		{
			IDDrawSurface::OutptTxt("[CobStatics] DISABLED: unexpected TotalA.exe bytes in 0x004B0720..0x004B0770; a new unit's "
				"statics start as the heap left them");
			return;
		}
		BYTE bytes[5];
		if (!ReadBytes(VA_ATTACH_CALL, bytes, sizeof(bytes)) || std::memcmp(bytes, kStockCall, sizeof(bytes)) != 0)
		{
			IDDrawSurface::OutptTxt("[CobStatics] DISABLED: unexpected TotalA.exe bytes at 0x00485DAC; a new unit's "
				"statics start as the heap left them");
			return;
		}

		// The call's rel32 rewritten to Attach.
		const LONG rel = static_cast<LONG>(reinterpret_cast<DWORD>(&Attach) - (VA_ATTACH_CALL + 5));
		std::memcpy(g_rel, &rel, sizeof(rel));
		g_hook.reset(new SingleHook(VA_ATTACH_CALL + 1, sizeof(g_rel), INLINE_UNPROTECTEVINMENT, g_rel));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(VA_ATTACH_CALL), sizeof(bytes));

		// SingleHook::Hook() reports nothing: compare memory with what was asked for.
		if (!ReadBytes(VA_ATTACH_CALL, bytes, sizeof(bytes)) || bytes[0] != 0xE8 ||
			std::memcmp(bytes + 1, g_rel, sizeof(g_rel)) != 0)
		{
			g_hook.reset();
			IDDrawSurface::OutptTxt("[CobStatics] DISABLED: the call at 0x00485DAC did not read back; restored");
			return;
		}

		g_installed = true;
		IDDrawSurface::OutptTxt("[CobStatics] installed: a new unit's COB statics start at zero (0x485DAC)");
	}

	void Shutdown()
	{
		g_hook.reset();
		g_installed = false;
	}
}

#endif
