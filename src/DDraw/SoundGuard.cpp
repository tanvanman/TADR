#include "config.h"

#if SOUND_GUARD_ENABLE

#include "SoundGuard.h"

#include <cstring>

#include "EngineFiles.h"
#include "SitePatches.h"
#include "TellOnce.h"
#include "WavFile.h"
#include "iddrawsurface.h"

namespace
{
	// What is patched, and the walks' stack, registers and exits the patches go by.
	const StockRange kRelied[] = {
		{ 0x004D02A0u, 0x37Fu, 0x081CF032u, "the load of a sound" },
		{ 0x004D0680u, 0x095u, 0xF2FC8D22u, "the start of a briefing's voice" },
		{ 0x0047F090u, 0x028u, 0xFD8B3101u, "the call of a briefing's voice" },
	};

	SitePatches g_patches;

	typedef int (__thiscall *VoiceFn)(void* sound, const char* path, int a, int b);
	const VoiceFn EngineVoice = reinterpret_cast<VoiceFn>(0x004D06C0u);

	// The two walks go on at their seek of the next header, or stop at their "not found".
	const DWORD kFmtNext = 0x004D035Fu, kFmtNotFound = 0x004D03AFu;
	const DWORD kDataNext = 0x004D0440u, kDataNotFound = 0x004D0490u;

	// A mission's string (0x4356C0), in place of the engine's 0x70 bytes at 0x51FF60.
	char g_voice[0x100];

	char g_loading[MAX_PATH];                         // the sound being loaded, for the log
	DWORD g_length;                                   // its length

	void Damaged(const char* path, const char* why)
	{
		static TellOnce told;
		if (told.First(path))
			IDDrawSurface::OutptFmtTxt("[SoundGuard] %s %s; it is not played", path, why);
	}

	// For the call at 0x4D02BA: the engine's open, the name and the length kept.
	POPENTAFILE __stdcall OpenSound(const char* path)
	{
		strncpy_s(g_loading, path, _TRUNCATE);
		const POPENTAFILE file = EngineOpen(path);
		g_length = file ? static_cast<DWORD>(filelen_HPI(file)) : 0;
		return file;
	}

	// For both walks: whether to read the header at `next`. `data` is where the one read last has its data.
	BOOL __stdcall Step(DWORD next, DWORD data, DWORD end)
	{
		if (next >= end)                              // the engine's own end, where it stops
			return TRUE;
		if (WavFile::Goes(data - 8, next, g_length))
			return TRUE;
		Damaged(g_loading, "has a chunk whose size leads back, or past the end of the file");
		return FALSE;
	}

	// At 0x4D0359 and 0x4D043A, the head of each walk: edi where the last header's data starts, [esp+0x38] its
	// size; the RIFF's end at [esp+0x14] for "fmt ", [esp+0x18] for "data".
	__declspec(naked) void FmtStep()
	{
		__asm
		{
			mov   edx, [esp + 0x38]
			add   edx, edi
			push  edx
			push  dword ptr [esp + 0x18]
			push  edi
			push  edx
			call  Step
			test  eax, eax
			pop   edx
			jz    notFound
			jmp   dword ptr [kFmtNext]
		notFound:
			jmp   dword ptr [kFmtNotFound]
		}
	}

	__declspec(naked) void DataStep()
	{
		__asm
		{
			mov   edx, [esp + 0x38]
			add   edx, edi
			push  edx
			push  dword ptr [esp + 0x1C]
			push  edi
			push  edx
			call  Step
			test  eax, eax
			pop   edx
			jz    notFound
			jmp   dword ptr [kDataNext]
		notFound:
			jmp   dword ptr [kDataNotFound]
		}
	}

	// For the call at 0x47F0B0. The engine copies the name into g_voice now.
	int __fastcall StartVoice(void* sound, int, const char* path, int a, int b)
	{
		if (strnlen(path, sizeof(g_voice)) == sizeof(g_voice))
		{
			Damaged("a briefing's voice", "has a name longer than a mission can hold");
			return 0;
		}
		return EngineVoice(sound, path, a, b);
	}
}

namespace SoundGuard
{
	void Install()
	{
		if (!g_patches.Ready("[SoundGuard]", kRelied, "a damaged sound or a briefing's long voice"))
			return;
		g_patches.Call(0x004D02BAu, &OpenSound);
		g_patches.Jump(0x004D0359u, &FmtStep);
		g_patches.Jump(0x004D043Au, &DataStep);
		g_patches.Call(0x0047F0B0u, &StartVoice);
		const DWORD voice = reinterpret_cast<DWORD>(g_voice);
		for (const DWORD at : { 0x004D06B2u, 0x004D06E2u })
			g_patches.Write(at, reinterpret_cast<const BYTE*>(&voice), sizeof(voice));
		if (!g_patches.Placed("[SoundGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[SoundGuard] installed: a sound's chunks are walked forward and inside the file, and a briefing's "
			"voice is kept in room for its name (0x4D02BA, 0x4D0359, 0x4D043A, 0x47F0B0, 0x4D06B2, 0x4D06E2)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
