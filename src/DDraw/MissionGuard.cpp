#include "config.h"

#if TDF_GUARD_ENABLE

#include "MissionGuard.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "PathGuard.h"
#include "SitePatches.h"
#include "WordWrap.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x004AC4C0u, 0x145u, 0x30D3CC71u, "the wrapping of a text" },
		{ 0x00476CD0u, 0x0A9u, 0x9E7A739Cu, "a briefing's highlights" },
		{ 0x00476E20u, 0x036u, 0x6F8CD2B8u, "the opening of a briefing" },
		{ 0x00477069u, 0x2EBu, 0x4C7B8500u, "a page of a briefing" },
		{ 0x0041DC60u, 0x03Eu, 0xFA79B742u, "a mission's result" },
		{ 0x0041EAA0u, 0x0C0u, 0x74B6CF8Du, "the results of a campaign" },
		{ 0x00476A60u, 0x20Fu, 0xF5D05187u, "the list of campaigns" },
		{ 0x00435110u, 0x191u, 0x04B71D5Bu, "the choice of a campaign" },
		{ 0x004AF320u, 0x240u, 0x34E35B9Cu, "a list of files" },
		{ 0x004AEFA0u, 0x0B3u, 0x9E7DA4CFu, "the sorting of a list" },
	};

	typedef int (__stdcall *MeasureFn)(const char* text);
	typedef void (__stdcall *TakeFontFn)(void* controls, int gadget);
	const MeasureFn EngineMeasure = reinterpret_cast<MeasureFn>(0x004A5030u);
	const TakeFontFn EngineTakeFont = reinterpret_cast<TakeFontFn>(0x004A1810u);

	// Zeros kept after a text: the page steps one on for each of its empty rows (0x477335), and a colour
	// that is missing at the end is read past it (0x477250).
	const size_t kAfter = 0x200;
	const DWORD kMostMissions = _countof(TAdynmemStruct::MissionResults);

	SitePatches g_patches;

	char* Block(const std::string& text)
	{
		char* const block = static_cast<char*>(malloc_SafeWay(static_cast<int>(text.size() + kAfter)));
		std::memset(block, 0, text.size() + kAfter);
		std::memcpy(block, text.data(), text.size());
		return block;
	}

	// For 0x4AC4C0. gadget -1: the menus' own font, otherwise the gadget's.
	char* __stdcall WrapText(const GUIInfo* gui, const char* text, int width, int gadget)
	{
		if (gadget != -1)
			EngineTakeFont(gui->TheActive_GUIMEM->ControlsAry, gadget);
		return Block(WordWrap::Wrap(text, [&](const char* line)
			{
				return width > (gadget == -1 ? EngineMeasure(line) : GetTextExtent((*TAProgramStruct_PtrPtr)->fontHandle, line));
			}));
	}

	// For 0x476CD0, which frees the text it is given.
	char* __stdcall Highlights(char* text)
	{
		char* const block = Block(WordWrap::SplitHighlights(text));
		free_SafeWay(text);
		return block;
	}

	// For 0x477313: a character of a briefing's line. eax where it goes, esi the line's 128 bytes, cleared.
	const DWORD g_nextCharacter = 0x0047731Bu;
	__declspec(naked) void CharacterStub()
	{
		__asm
		{
			lea   edx, [esi + 127]
			cmp   eax, edx
			jae   full
			mov   [eax], cl
			inc   eax
		full:
			inc   ebp
			mov   [esp + 0x10], eax
			jmp   dword ptr [g_nextCharacter]
		}
	}

	// For 0x41DC97: ecx the mission, dl its result, eax the game.
	static_assert(kMostMissions == 25, "ResultStub's");
	const DWORD g_afterResult = 0x0041DC9Eu;
	__declspec(naked) void ResultStub()
	{
		__asm
		{
			cmp   ecx, 25
			jae   none
			mov   [ecx + eax + 0x391CF], dl
		none:
			jmp   dword ptr [g_afterResult]
		}
	}

	// For 0x41EAA0: the missions' names, each after the sign of its result. Frees `names`.
	char* __stdcall Results(char* names, const char* results, int count)
	{
		std::string out;
		const char* name = names;
		for (int i = 0; i < count; ++i, name += std::strlen(name) + 1)
		{
			const char result = static_cast<DWORD>(i) < kMostMissions ? results[i] : 0;
			if (result == 'L') out += "\xFF ";
			if (result == 'W') out += "\xFE ";
			if (result == 'U') out += "\xFD ";
			out.append(name, std::strlen(name) + 1);
		}
		free_SafeWay(names);
		return Block(out);
	}

	// The campaigns' list: the engine's 256 bytes for each file there is, and for one more, which stays empty.
	__declspec(naked) void ListSizeStub()     // for 0x476AA7: edi how many, esi the blocks' size
	{
		__asm
		{
			lea   esi, [edi + 1]
			shl   esi, 8
			ret
		}
	}
	void* __cdecl ZeroAlloc(const char*, DWORD bytes)
	{
		return std::memset(malloc_SafeWay(bytes), 0, bytes);
	}

	// For the finds of the next folder and the next file in 0x4AF320, (handle, what is found) on the stack
	// over its frame: when its blocks are full there is none. After the folders there is always one file
	// more, if there is any (0x4AF450).
	static_assert(PathGuard::kSortedNames == 3000 && PathGuard::kSortedBytes == 0x17700, "the stubs'");
	const DWORD g_findNext = 0x004BC640u;
	__declspec(naked) void NextFileStub()
	{
		__asm
		{
			cmp   dword ptr [esp + 0x1C], 3000     // +10h, how many
			jae   full
			mov   eax, ebp                         // where the next name goes
			sub   eax, [esp + 0x28]                // +1Ch, where the first went
			cmp   eax, 0x17700 - 260
			ja    full
			jmp   dword ptr [g_findNext]
		full:
			or    eax, 0xFFFFFFFF
			ret   8
		}
	}
	__declspec(naked) void NextFolderStub()
	{
		__asm
		{
			cmp   dword ptr [esp + 0x1C], 2999
			jae   full
			jmp   NextFileStub
		full:
			or    eax, 0xFFFFFFFF
			ret   8
		}
	}
}

namespace MissionGuard
{
	void Install()
	{
		if (!g_patches.Ready("[MissionGuard]", kRelied, "a damaged briefing or campaign"))
			return;
		g_patches.Jump(0x004AC4C0u, &WrapText);
		g_patches.Jump(0x00476CD0u, &Highlights);
		g_patches.Jump(0x00477313u, &CharacterStub);
		g_patches.Jump(0x0041DC97u, &ResultStub);
		g_patches.Jump(0x0041EAA0u, &Results);
		g_patches.Call(0x0043523Eu, &PrintInto<128>, 6);      // the box for a campaign that is not there
		g_patches.Call(0x00476AA7u, &ListSizeStub);
		g_patches.Call(0x00476AC6u, &ZeroAlloc);
		const BYTE next[] = { 0x0F, 0x84, 0xEF, 0x00, 0x00, 0x00 };   // je 0x476C21, "not for this side"
		g_patches.Write(0x00476B2Cu, next, sizeof(next));
		g_patches.Call(0x004AF41Eu, &NextFolderStub);
		g_patches.Call(0x004AF53Au, &NextFileStub);
		if (!g_patches.Placed("[MissionGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[MissionGuard] installed: a damaged briefing or campaign does no harm (0x4AC4C0, 0x476A60)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
