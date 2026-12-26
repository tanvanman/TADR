#include "config.h"

#if TDF_GUARD_ENABLE

#include "TranslationGuard.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include <intrin.h>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tafunctions.h"

namespace
{
	const DWORD kTranslate = 0x004C5740u, kPrint = 0x004E42B0u;
	const size_t kAny = 0xFF;

	struct Use { DWORD call; size_t most; bool format; };
	const Use kUses[] = {
		// A player's name, and the skirmish's.
		{ 0x004643E2u, 29, true }, { 0x00464474u, 29, true }, { 0x00464485u, 29, true },
		{ 0x0044BECAu, 19, true }, { 0x00468C1Du, 51, true },
		{ 0x0045386Au, kAny, true }, { 0x00454FD6u, kAny, true }, { 0x00486C4Bu, kAny, true },
		{ 0x0045B368u, kAny, true },
		// The warning of an old DirectX; a map's name.
		{ 0x004266C2u, kAny, true }, { 0x004364B5u, 127, false },
		// A gadget's text and help. 0x4A09C0 (0x4A09F7) sets any gadget's text, a text field's with no bound.
		{ 0x004A09F7u, 127, false },
		{ 0x004262E7u, 127, false }, { 0x0042631Au, 127, false }, { 0x004A0120u, 127, false },
		{ 0x004AA606u, 127, false }, { 0x004ADF5Fu, 127, false }, { 0x004AE1FEu, 127, false },
		{ 0x004AEC3Cu, 127, false }, { 0x004ADCC4u, 127, false }, { 0x00479EBBu, 127, false },
		{ 0x00479FA8u, 127, false }, { 0x0047A067u, 127, false }, { 0x0047A50Du, 127, false },
		{ 0x0047A587u, 127, false }, { 0x0047A601u, 127, false }, { 0x0047A691u, 127, false },
		{ 0x0047B88Bu, 127, false },
		// The scores, the speed, a unit's order, a missing map, the loading screen.
		{ 0x00494AC5u, 99, false }, { 0x00494B10u, 99, false }, { 0x00490E2Du, 99, false },
		{ 0x0046B3C0u, 199, false }, { 0x00448F6Cu, 150, false }, { 0x004986B7u, 127, false },
		// The columns of the list of internet games: 0xA00 bytes each, for 20 games (0x443D4C).
		{ 0x004417D3u, 127, false }, { 0x004417F2u, 127, false }, { 0x00441924u, 127, false },
		{ 0x00441964u, 127, false }, { 0x004419A3u, 127, false },
	};

	// The list of units with a limit (0x44C7E0): records of 0x62 bytes, a line of 0x52 with numbers after it,
	// which are written after the line. All lines are then copied end to end into a block of 32 bytes a unit
	// type (0x44CB95), which long names overrun: it gets the size of the records.
	const size_t kUnitLine = 0x52;
	const DWORD kUnitLines = 0x0044C927u;
	const BYTE kThirtyTwoEach[] = { 0xC1, 0xE1, 0x05, 0x51 };     // shl ecx, 5; push ecx
	const BYTE kRecordEach[] = { 0x6B, 0xC9, 0x62 };              // imul ecx, ecx, 62h

	// The line of a map (0x444AA8) is MapGuard's.
	struct Print { DWORD call; size_t size; };
	const Print kPrints[] = {
		{ 0x0047889Au, 52 }, { 0x0047891Au, 52 }, { 0x004492D0u, 52 },
		{ 0x0046B34Eu, 100 }, { 0x0046B377u, 100 }, { 0x00467D04u, 100 }, { 0x00467D28u, 100 },
		{ 0x00446160u, 100 }, { 0x0044726Eu, 100 }, { 0x00448030u, 100 },
		{ 0x00486C56u, 100 }, { 0x00490E7Du, 100 }, { 0x00497F01u, 128 },
		{ 0x004504B7u, 200 }, { 0x0047BDBDu, 200 }, { 0x00453875u, 200 },
		{ 0x00468B84u, 256 }, { 0x00468BE7u, 256 }, { 0x00468C67u, 240 }, { 0x0046A259u, 240 },
		{ 0x00455323u, 240 }, { 0x00454FE4u, 200 }, { 0x0046B724u, 240 }, { 0x0046B87Cu, 240 },
		{ 0x0044CAC0u, kUnitLine },
		// The nine texts of a unit's weapons, in 0xC0 bytes.
		{ 0x004893B8u, 21 }, { 0x0048940Eu, 21 }, { 0x00489463u, 21 },
		{ 0x00489486u, 21 }, { 0x004894AFu, 21 }, { 0x004894D8u, 21 },
	};

	SitePatches g_patches;

	std::string Conversions(const char* format)
	{
		std::string all;
		for (const char* at = format; (at = std::strchr(at, '%')) != nullptr;)
		{
			if (at[1] == '%')
			{
				at += 2;
				continue;
			}
			const size_t flags = std::strspn(at + 1, "-+ #0123456789.*lhI");
			all.append(at, 1 + flags + (at[1 + flags] ? 1 : 0));
			at += 1 + flags;
		}
		return all;
	}

	// The text itself, where there is no translation, is cut as well: a map's and a menu's are its file's.
	const char* __stdcall Translated(const char* text)
	{
		const DWORD call = reinterpret_cast<DWORD>(_ReturnAddress()) - 5;
		const char* translated = TA_Translate(text);
		if (!translated)
			return translated;
		for (const Use& use : kUses)
		{
			if (use.call != call)
				continue;
			if (use.format && Conversions(translated) != Conversions(text))
				translated = text;
			if (std::strlen(translated) <= use.most)
				break;
			static char cut[4][0x100];        // a caller may hold two
			static unsigned next;
			char* const out = cut[next++ % _countof(cut)];
			std::memcpy(out, translated, use.most);
			out[use.most] = 0;
			return out;
		}
		return translated;
	}

	int __cdecl PrintCut(char* out, const char* format, ...)
	{
		const DWORD call = reinterpret_cast<DWORD>(_ReturnAddress()) - 5;
		size_t size = 0;
		for (const Print& print : kPrints)
			if (print.call == call)
				size = print.size;
		va_list arguments;
		va_start(arguments, format);
		_vsnprintf_s(out, size, _TRUNCATE, format, arguments);
		va_end(arguments);
		return static_cast<int>(std::strlen(out));
	}

	bool Calls(DWORD at, DWORD to)
	{
		DWORD relative;
		std::memcpy(&relative, reinterpret_cast<const void*>(at + 1), sizeof(relative));
		return *reinterpret_cast<const BYTE*>(at) == 0xE8 && at + 5 + relative == to;
	}
}

namespace TranslationGuard
{
	void Install()
	{
		if (g_patches.Any())
			return;
		for (const Use& use : kUses)
			if (!Calls(use.call, kTranslate))
			{
				IDDrawSurface::OutptFmtTxt("[TranslationGuard] DISABLED: the call at 0x%X is not the stock one; a long "
					"translation can still crash the game", use.call);
				return;
			}
		for (const Print& print : kPrints)
			if (!Calls(print.call, kPrint))
			{
				IDDrawSurface::OutptFmtTxt("[TranslationGuard] DISABLED: the print at 0x%X is not the stock one; a long "
					"translation can still crash the game", print.call);
				return;
			}
		if (std::memcmp(reinterpret_cast<const void*>(kUnitLines), kThirtyTwoEach, sizeof(kThirtyTwoEach)) != 0)
		{
			IDDrawSurface::OutptFmtTxt("[TranslationGuard] DISABLED: the size at 0x%X is not the stock one; a long "
				"translation or unit name can still crash the game", kUnitLines);
			return;
		}
		for (const Use& use : kUses)
			g_patches.Call(use.call, &Translated);
		for (const Print& print : kPrints)
			g_patches.Call(print.call, &PrintCut);
		g_patches.Write(kUnitLines, kRecordEach, sizeof(kRecordEach));
		if (!g_patches.Placed("[TranslationGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[TranslationGuard] installed: a long translation does no harm");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
