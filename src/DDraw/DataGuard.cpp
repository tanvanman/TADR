#include "config.h"

#if TDF_GUARD_ENABLE

#include "DataGuard.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "Gaf.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x00429F2Bu, 0x0BBu, 0x109A6AE9u, "the pictures of the sides" },
		{ 0x0049134Du, 0x005u, 0xAE886462u, "the loading of the sides' pictures" },
		{ 0x00431AC8u, 0x01Fu, 0x10A45FA9u, "the reading of a side" },
		{ 0x0047A8FAu, 0x00Eu, 0x5BD2CB1Du, "the next side of a player" },
		{ 0x0047B1ECu, 0x00Cu, 0x7E558CC2u, "the next side of an opponent" },
		{ 0x00476830u, 0x0E5u, 0x96EC6E57u, "the names of the sides" },
		{ 0x00467C00u, 0x0AFu, 0x30846F5Au, "the logo of a player" },
		{ 0x00433130u, 0x150u, 0x29DBA4E3u, "the sight tables" },
		{ 0x00433380u, 0x194u, 0xF9D9A6D9u, "a sight table" },
		{ 0x004336F0u, 0x2B1u, 0x92030DCCu, "a line of a sight table" },
		{ 0x004340F0u, 0x01Eu, 0x12DF59EDu, "more sight tables" },
		{ 0x00483BAEu, 0x00Au, 0x6009C919u, "the loading of the sight tables" },
		{ 0x0047FD91u, 0x035u, 0x04AC406Bu, "the sound of a unit" },
		{ 0x0045F991u, 0x05Fu, 0x4C803A19u, "a line of the help" },
		{ 0x0042DDD8u, 0x018u, 0x4045F641u, "the units added to a menu" },
	};

	const int kMostSides = _countof(TAdynmemStruct::RaceSideDataAry);
	const int kMostRows = 800;
	const int kMostDownloads = 5;
	const int kMostLines = 8192;              // four of each are numbered in a short
	const size_t kHelpLine = 0x80;

	typedef EngineVector<void*> Table;        // of lines
	typedef EngineVector<Table> Tables;

	typedef int (__thiscall *SelectFn)(void* tdf, const char* name);
	typedef void (__cdecl *LoadFn)();
	typedef void (__thiscall *LoadTablesFn)(Tables* tables);
	typedef void (__thiscall *InsertTablesFn)(Tables* tables, Table* at, DWORD count, const Table* value);
	typedef int (__cdecl *AtoiFn)(const char* text);
	const SelectFn EngineSelect = reinterpret_cast<SelectFn>(0x004C3410u);
	const LoadFn EngineLoadPictures = reinterpret_cast<LoadFn>(0x00429870u);
	const LoadTablesFn EngineLoadTables = reinterpret_cast<LoadTablesFn>(0x00433130u);
	const InsertTablesFn EngineInsertTables = reinterpret_cast<InsertTablesFn>(0x004340F0u);
	const AtoiFn EngineAtoi = reinterpret_cast<AtoiFn>(0x004E4F70u);

	SitePatches g_patches;

	void Changed(const char* what) { IDDrawSurface::OutptFmtTxt("[DataGuard] %s", what); }

	// ---- sidedata.tdf ----

	int __fastcall SelectSide(void* tdf, int, const char* name)     // "SIDE%d"
	{
		if (std::atoi(name + 4) < kMostSides)
			return EngineSelect(tdf, name);
		if (EngineSelect(tdf, name))
			Changed("sidedata has more than five sides: the rest are left out");
		return 0;
	}

	BYTE g_clear;                             // what it is drawn with: the picture's own clear colour, 0
	GAFFrame g_blankFrame = { 1, 1, 0, 0, 0, 0, 0, 0, &g_clear, 0 };
	GAFSequence g_blank = { 1, 0, 0, {}, { { &g_blankFrame, 1 } } };

	void __cdecl LoadPictures()
	{
		EngineLoadPictures();
		TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		for (GAFSequence** const pictures : { ta->SideTopPictures, ta->SidePanelPictures, ta->SideBottomPictures })
			for (int side = 0; side < kMostSides; ++side)
			{
				const GAFSequence* const each = pictures[side];
				// A picture of no width would be laid side by side for ever (0x469055).
				if (!each || !each->Frames || !each->PtrFrameAry[0].PtrFrame || !each->PtrFrameAry[0].PtrFrame->Width)
					pictures[side] = &g_blank;
			}
	}

	// For idiv dword ptr [esi+37F39h].
	__declspec(naked) void NextSideStub()
	{
		__asm
		{
			cmp   dword ptr [esi + 37F39h], 0
			je    none
			idiv  dword ptr [esi + 37F39h]
			ret
		none:
			xor   edx, edx
			ret
		}
	}

	// All but the first letter of each name, one after the other.
	void __stdcall LowerNames(char* name)
	{
		for (int side = static_cast<int>((*TAmainStruct_PtrPtr)->RaceCounter); side > 0; --side)
		{
			if (*name)
				while (*++name)
					*name = static_cast<char>(*name + 0x20);
			++name;
		}
	}
	__declspec(naked) void LowerNamesStub()   // edx, the names
	{
		__asm
		{
			push  edx
			push  edx
			call  LowerNames
			pop   edx
			ret
		}
	}

	void __stdcall DrawLogo(OFFSCREEN* to, GAFFrame* frame, POINT* corners, POINT* from)
	{
		long long top = corners[0].y, bottom = corners[0].y;
		for (int i = 1; i < 4; ++i)
		{
			top = (std::min)(top, static_cast<long long>(corners[i].y));
			bottom = (std::max)(bottom, static_cast<long long>(corners[i].y));
		}
		if (bottom - top > 0x7FFFFFFF)
			return;
		const long long rows = (std::min)(bottom, static_cast<long long>(to->Height)) - (std::max)(top, 0ll);
		if (rows <= kMostRows)
			GAF_DrawTransformed(to, frame, corners, from);
	}

	// ---- los.tdf ----

	const Table g_noTable = {};

	int __fastcall TableCount(void* section, int, const char* key, int missing)
	{
		return (std::max)(0, static_cast<int>(static_cast<short>(TdfGetInt(section, key, missing))));
	}

	void __fastcall LoadTables(Tables* tables, int)
	{
		EngineLoadTables(tables);
		const int count = tables->first ? static_cast<int>(tables->end - tables->first) : 0;
		if (count >= 2)
			return;
		Changed("los has less than two tables: there are two, and no unit sees further than itself");
		EngineInsertTables(tables, tables->end, static_cast<DWORD>(2 - count), &g_noTable);
	}

	int __fastcall LineCount(void* section, int, const char* key, int missing)
	{
		const int lines = static_cast<short>(TdfGetInt(section, key, missing));
		if (lines >= 0 && lines <= kMostLines)
			return lines;
		Changed("los has a table with more lines than there can be, or less than none");
		return lines < 0 ? 0 : kMostLines;
	}

	int g_points;                             // the pairs of the line being read

	int __fastcall ReadLine(void* section, int, char* out, const char* key, DWORD size, const char* missing)
	{
		const int found = TdfGetText(section, out, key, size, missing);
		int numbers = 0;
		for (const char* at = out; found && *(at += std::strspn(at, ", ")); at += std::strcspn(at, ", "))
			++numbers;
		g_points = (std::max)(0, (numbers - 1) / 2);
		return found;
	}

	int __cdecl PointCount(const char* text)
	{
		const int points = static_cast<short>(EngineAtoi(text));
		if (points >= 0 && points <= g_points)
			return points;
		Changed("los has a line with fewer points than it says");
		return points < 0 ? 0 : g_points;
	}

	// For 0x433500. The index comes from a unit's sight, 1 for the first table.
	const Table* __fastcall SightTable(const Tables* tables, int, int index)
	{
		const short at = static_cast<short>(index - 1);
		if (at < 0 || !tables->first || at >= tables->end - tables->first)
			return &g_noTable;
		return tables->first + at;
	}

	// ---- sound.tdf ----

	BYTE g_noSounds[0x160];                   // a category; UnitGuard sees to it that a unit's is 0

	// For mov ebx,[ecx+37E13h].
	__declspec(naked) void SoundsStub()
	{
		__asm
		{
			mov   ebx, [ecx + 37E13h]
			test  ebx, ebx
			jne   there
			mov   ebx, offset g_noSounds
		there:
			ret
		}
	}

	// ---- help.tdf ----

	int __fastcall ReadHelp(void* section, int, char* out, const char* key, DWORD size, const char* missing)
	{
		const int found = TdfGetText(section, out, key, size, missing);
		if (found && *out != '|' && !(*out && std::strchr(out + 1, '|')))
		{
			const size_t end = (std::min)((std::max)(std::strlen(out), static_cast<size_t>(1)), kHelpLine - 2);
			out[end] = '|';
			out[end + 1] = 0;
		}
		return found;
	}

	// ---- download\*.tdf ----

	int __fastcall SelectDownload(void* tdf, int, int index)
	{
		if (index < kMostDownloads)
			return TdfSelectAt(tdf, index);
		if (TdfSelectAt(tdf, index))
			Changed("a download file has more than five units: the rest are left out");
		return 0;
	}
}

namespace DataGuard
{
	void Install()
	{
		if (!g_patches.Ready("[DataGuard]", kRelied, "damaged side, sight, sound, help or download data"))
			return;
		g_patches.Call(0x00429F50u, &SelectSide);
		g_patches.Call(0x00431ADAu, &SelectSide);
		g_patches.Call(0x0049134Du, &LoadPictures);
		for (const DWORD at : { 0x0047A8FEu, 0x0047B1F0u })
			g_patches.Call(at, &NextSideStub, 6);
		g_patches.Call(0x004768D6u, &LowerNamesStub);
		g_patches.Jump(0x004768DBu, reinterpret_cast<const void*>(0x0047690Bu));
		g_patches.Call(0x00467CA1u, &DrawLogo);
		g_patches.Call(0x00433195u, &TableCount);
		g_patches.Call(0x00483BB3u, &LoadTables);
		g_patches.Call(0x004333D9u, &LineCount);
		g_patches.Call(0x00433733u, &ReadLine);
		g_patches.Call(0x0043375Bu, &PointCount);
		g_patches.Jump(0x00433500u, &SightTable);
		g_patches.Call(0x0047FDA6u, &SoundsStub, 6);
		g_patches.Call(0x0045F9A1u, &ReadHelp);
		g_patches.Call(0x0042DDE3u, &SelectDownload);
		if (!g_patches.Placed("[DataGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[DataGuard] installed: damaged side, sight, sound, help or download data does no harm");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
