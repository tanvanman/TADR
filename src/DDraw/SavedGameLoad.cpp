#include "SavedGameLoad.h"

#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"

#include <cstring>
#include <memory>

namespace
{
	// call 0x4917D0; mov eax,[0x511DE8]; mov ecx,[eax+0x391E9]
	const DWORD VA_LEVEL_LOAD_CALL = 0x00497581u;
	const DWORD VA_LEVEL_LOAD      = 0x004917D0u;   // no arguments
	const BYTE kStockSite[16] = {
		0xE8, 0x4A, 0xA2, 0xFF, 0xFF, 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x8B, 0x88, 0xE9, 0x91, 0x03, 0x00 };

	typedef void (__cdecl *LevelLoadFn)();

	std::unique_ptr<SingleHook> g_hook;
	BYTE g_rel[4];

	void __cdecl LevelLoad()
	{
		TAdynmemStruct* ta = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8);
		if (ta->GameingState_Ptr->State != gameingstate::MULTI)
			ta->ActualUnitLimit = ta->PlayerUnitsNumber_Skim;
		reinterpret_cast<LevelLoadFn>(VA_LEVEL_LOAD)();
	}

	bool BytesAre(DWORD addr, const BYTE* expected, size_t len)
	{
		__try
		{
			return std::memcmp(reinterpret_cast<const void*>(addr), expected, len) == 0;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}
}

namespace SavedGameLoad
{
	void Install()
	{
		if (g_hook)
			return;

		if (!BytesAre(VA_LEVEL_LOAD_CALL, kStockSite, sizeof(kStockSite)))
		{
			IDDrawSurface::OutptTxt("[SavedGameLoad] DISABLED: unexpected TotalA.exe bytes at 0x00497581; a saved game "
				"may crash when it loads");
			return;
		}

		// The call's rel32 rewritten to LevelLoad.
		const LONG rel = static_cast<LONG>(reinterpret_cast<DWORD>(&LevelLoad) - (VA_LEVEL_LOAD_CALL + 5));
		std::memcpy(g_rel, &rel, sizeof(g_rel));
		g_hook.reset(new SingleHook(VA_LEVEL_LOAD_CALL + 1, sizeof(g_rel), INLINE_UNPROTECTEVINMENT, g_rel));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(VA_LEVEL_LOAD_CALL), 5);

		// SingleHook::Hook() reports nothing: compare memory with what was asked for.
		if (!BytesAre(VA_LEVEL_LOAD_CALL + 1, g_rel, sizeof(g_rel)))
		{
			g_hook.reset();
			IDDrawSurface::OutptTxt("[SavedGameLoad] DISABLED: the call at 0x00497581 did not read back; restored");
			return;
		}

		IDDrawSurface::OutptTxt("[SavedGameLoad] installed: scripts read the "
			"real MAX_ID while a game loads (0x497581)");
	}

	void Shutdown()
	{
		g_hook.reset();
	}
}
