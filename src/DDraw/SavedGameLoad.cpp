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

	// The saved game's reader, all thiscall on TAdynmemStruct::SavedGame.
	const DWORD VA_SELECT_SECTION = 0x004B4560u;   // (name)
	const DWORD VA_HAS_KEY        = 0x004B48F0u;   // (key)
	const DWORD VA_READ_INT       = 0x004B4800u;   // (key, default)

	typedef int (__thiscall *SelectSectionFn)(SavedGameReader* savedGame, const char* name);
	typedef int (__thiscall *HasKeyFn)(SavedGameReader* savedGame, const char* key);
	typedef int (__thiscall *ReadIntFn)(SavedGameReader* savedGame, const char* key, int fallback);

	const int LIMIT_MIN = 20;     // the process init's own floor (0x491678)
	const int LIMIT_MAX = 6553;   // the array's slot count 10 * limit + 1 is 16 bits (0x4854EA)

	std::unique_ptr<SingleHook> g_hook;
	BYTE g_rel[4];

	// The unit limit of the skirmish save about to be restored, 0 when there is none to apply. Selects
	// the section as the loader does before its own BetweenMissions test (0x497AF9..0x497B13).
	int SavedSkirmishLimit(const TAdynmemStruct* ta)
	{
		SavedGameReader* savedGame = ta->SavedGame;
		if (!savedGame || ta->GameingState_Ptr->State != gameingstate::SKIRMISH)
			return 0;
		reinterpret_cast<SelectSectionFn>(VA_SELECT_SECTION)(savedGame, "summary");
		if (reinterpret_cast<HasKeyFn>(VA_HAS_KEY)(savedGame, "BetweenMissions"))
			return 0;
		const int limit = reinterpret_cast<ReadIntFn>(VA_READ_INT)(savedGame, "maxunits", 0);
		return limit >= LIMIT_MIN && limit <= LIMIT_MAX ? limit : 0;
	}

	void __cdecl LevelLoad()
	{
		TAdynmemStruct* ta = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8);
		if (const int limit = SavedSkirmishLimit(ta))
		{
			if (limit != ta->PlayerUnitsNumber_Skim)
				IDDrawSurface::OutptFmtTxt("[SavedGameLoad] unit limit %d, the saved game's, in place of %d",
					limit, static_cast<int>(ta->PlayerUnitsNumber_Skim));
			ta->PlayerUnitsNumber_Skim = static_cast<unsigned short>(limit);
			ta->MaxUnitNumberPerPlayer = static_cast<unsigned short>(limit);
		}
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
				"may lose units when it loads");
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

		IDDrawSurface::OutptTxt("[SavedGameLoad] installed: a saved skirmish loads under its own unit limit (0x497581)");
	}

	void Shutdown()
	{
		// Restored only while the call is still ours: the stock rel32 written behind another patch's opcode
		// (the recorder source's Colors.pas jmps from here) would send its jmp astray. release() leaves the
		// bytes alone, where the hook's destructor writes them back.
		BYTE ours[5] = { 0xE8 };
		std::memcpy(ours + 1, g_rel, sizeof(g_rel));
		if (g_hook && !BytesAre(VA_LEVEL_LOAD_CALL, ours, sizeof(ours)))
			g_hook.release();
		g_hook.reset();
	}
}
