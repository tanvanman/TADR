#include "config.h"

#if TDF_GUARD_ENABLE

#include "FeatureGuard.h"

#include <cstring>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x004224B0u, 0x0EEu, 0xAA7A48A0u, "the start of a feature's definition" },
		{ 0x00422D99u, 0x029u, 0x382CEE84u, "the end of a feature's definition" },
		{ 0x00405164u, 0x031u, 0xFFDEFE5Bu, "the wreck a unit is made from" },
	};

	const size_t kName = offsetof(FeatureDefStruct, Description);
	static_assert(sizeof(FeatureDefStruct) == 0x100 && kName == 0x80, "the engine's definition");

	SitePatches g_patches;

	// For the strncpy of the new definition's name, its first bytes. The memory is a realloc's, and a 3-D
	// feature with `animating` has fields the loader uses and never sets (+ACh, +B0h at 0x422D75).
	char* __cdecl StartDefinition(char* definition, const char* name, size_t)
	{
		std::memset(definition, 0, sizeof(FeatureDefStruct));
		strncpy_s(definition, kName, name, _TRUNCATE);
		return definition;
	}

	// What cannot be a feature. From 0xFFFB on, a number in a cell of the map means something else (0xFFFF
	// none, 0xFFFE part of one). A name of 128 characters or more is cut in the definition, and then is no
	// section's: the engine reads its section through a null pointer (0x422F1E).
	int __stdcall Refused(const char* name)
	{
		if (static_cast<unsigned>((*TAmainStruct_PtrPtr)->NumFeatureDefs) >= 0xFFFB)
		{
			static bool said;
			if (!said)
				IDDrawSurface::OutptFmtTxt("[FeatureGuard] more features than the game can number: the rest are left out");
			said = true;
			return 1;
		}
		if (std::strlen(name) < kName)
			return 0;
		IDDrawSurface::OutptFmtTxt("[FeatureGuard] a feature is left out: its name is longer than %u characters: %.100s",
			static_cast<unsigned>(kName - 1), name);
		return 1;
	}

	// For 0x4224B0, __stdcall with the name: the answer 0xFFFF is no feature.
	const DWORD g_load = 0x004224B5u;
	__declspec(naked) void LoadStub()
	{
		__asm
		{
			push  dword ptr [esp + 4]
			call  Refused
			test  eax, eax
			jnz   refuse
			mov   eax, TAFeatureFiles_PtrPtr
			mov   eax, [eax]
			jmp   dword ptr [g_load]
		refuse:
			or    eax, 0xFFFFFFFF
			ret   4
		}
	}

	// The unit made from a feature faces as the wreck did. For 0x40516C: edi the map's cell, eax 0, ecx
	// the game.
	const DWORD g_wreck = 0x00405176u, g_noWreck = 0x00405195u;
	__declspec(naked) void WreckStub()
	{
		__asm
		{
			mov   ax, [edi + 0x0A]
			cmp   eax, 0x800
			jae   none
			mov   edx, [ecx + 0x1420B]
			jmp   dword ptr [g_wreck]
		none:
			jmp   dword ptr [g_noWreck]
		}
	}
	static_assert(FeatureGuard::kWrecks == 0x800 && offsetof(FeatureStruct, FeatureDefDy) == 0x0A, "WreckStub's");   // of a wreck, +0Ah is its number
}

namespace FeatureGuard
{
	void Install()
	{
		if (!g_patches.Ready("[FeatureGuard]", kRelied, "a damaged feature"))
			return;
		g_patches.Jump(0x004224B0u, &LoadStub);
		g_patches.Call(0x0042257Bu, &StartDefinition);
		g_patches.Jump(0x0040516Cu, &WreckStub);
		if (!g_patches.Placed("[FeatureGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[FeatureGuard] installed: a damaged feature does no harm (0x4224B0)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
