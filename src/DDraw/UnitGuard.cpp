#include "config.h"

#if TDF_GUARD_ENABLE

#include "UnitGuard.h"

#include <cstring>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x0042AA58u, 0x031u, 0x4B13A931u, "the count of the unit files" },
		{ 0x0042AC68u, 0x016u, 0xD7F5D5AEu, "the first reading of a unit" },
		{ 0x0042B168u, 0x054u, 0x102E71DBu, "the end of a unit's first reading" },
		{ 0x0042CF65u, 0x10Eu, 0x23BDCD61u, "the reading of a yard map" },
		{ 0x0042D16Cu, 0x078u, 0x991BD1D8u, "the letters of a yard map" },
		{ 0x0042D263u, 0x00Bu, 0x799DBDEBu, "the reading of a unit again" },
		{ 0x0042D394u, 0x00Cu, 0x8BBE62EDu, "the movement classes" },
		{ 0x0042D71Cu, 0x00Bu, 0xB9139925u, "the reading of a unit" },
		{ 0x0042D971u, 0x01Cu, 0x993E5F40u, "the room for a build list" },
		{ 0x0042DA46u, 0x01Bu, 0x23BAF79Du, "the reading of a build list" },
		{ 0x00440340u, 0x0DEu, 0xF3049E47u, "the reading of a movement class" },
		{ 0x00488E3Du, 0x001u, 0xBF0BEEEDu, "the size of a mask of units" },
		{ 0x00488E42u, 0x00Fu, 0x5F7C9159u, "the loop over a mask of units" },
		{ 0x004918CAu, 0x005u, 0x751205A4u, "the loading of the units" },
		{ 0x004D8E50u, 0x010u, 0x788F1600u, "the handler of missing memory" },
	};

	typedef void (__stdcall *LoadUnitFn)(const char* path, UnitDefStruct* unit);
	typedef void (__cdecl *LoadUnitsFn)();
	typedef void* (__cdecl *NoMemoryFn)(void* handler);                  // the one before it
	typedef int (__thiscall *LoadClassFn)(MovementClassStruct* movement, void* tdf);
	const LoadUnitFn EngineLoadUnit = reinterpret_cast<LoadUnitFn>(0x0042BF40u);
	const LoadUnitsFn EngineLoadUnits = reinterpret_cast<LoadUnitsFn>(0x0042D2E0u);
	const NoMemoryFn EngineNoMemory = reinterpret_cast<NoMemoryFn>(0x004D8E50u);
	const LoadClassFn EngineLoadClass = reinterpret_cast<LoadClassFn>(0x00440340u);
	typedef void (__cdecl *ProtectFn)(void* block);
	const ProtectFn EngineProtect = reinterpret_cast<ProtectFn>(0x004D8710u);       // read only: the units
	const ProtectFn EngineUnprotect = reinterpret_cast<ProtectFn>(0x004D8780u);     // between their loads

	const char kOccupied = 0x2F;               // what 'o' is in a yard map (0x42CFE8)

	SitePatches g_patches;

	void Changed(const UnitDefStruct& unit, const char* what)
	{
		IDDrawSurface::OutptFmtTxt("[UnitGuard] the unit %.32s %s", unit.UnitName, what);
	}

	// The room for a yard map, null when there is not that much memory: the engine's handler for that, which
	// ends the game with a box (0x49E700), is off for it, as the engine has it at 0x4B3B75.
	char* __stdcall YardMapRoom(UnitDefStruct* unit, DWORD cells)
	{
		void* const handler = EngineNoMemory(nullptr);
		char* const room = static_cast<char*>(malloc_SafeWay(cells));
		EngineNoMemory(handler);
		if (!room)
		{
			Changed(*unit, "has a footprint there is not enough memory for: it is 0");
			unit->FootX = unit->FootY = 0;
		}
		return room;
	}
	__declspec(naked) void YardMapRoomStub()   // for 0x42CF75, (tag, cells) on the stack; ebp the unit
	{
		__asm
		{
			push  dword ptr [esp + 8]
			push  ebp
			call  YardMapRoom
			ret
		}
	}

	// What the rest of the game relies on in every unit, and the loader can leave otherwise.
	void Complete(UnitDefStruct& unit)
	{
		// A divisor, and half of one for a capture (0x4043C7).
		DWORD& health = reinterpret_cast<DWORD&>(unit.nMaxHP);
		if ((health & 0x7FFFFFFFu) == 0)
		{
			Changed(unit, "has no maxdamage: it is 1");
			health = 1;
		}
		// Never null in a unit the loader has read, where a name that is no weapon's is weapon 0. A unit
		// whose unitname is not its file's name is not read at all (0x42D71A).
		WeaponStruct** const weapons[] = { &unit.weapon1, &unit.weapon2, &unit.weapon3, &unit.ExplodeAs, &unit.SelfeDestructAs };
		bool unread = false;
		for (WeaponStruct** const weapon : weapons)
			if (!*weapon)
			{
				*weapon = (*TAmainStruct_PtrPtr)->Weapons;
				unread = true;
			}
		if (unread)
			Changed(unit, "has no file of its own name: it has no weapons");
		// An index into the sounds read from gamedata.
		if (unit.SoundClassIndex && unit.SoundClassIndex >= (*TAmainStruct_PtrPtr)->SoundCategoryCount)
		{
			Changed(unit, "has a soundcategory that is not there: it is the first");
			unit.SoundClassIndex = 0;
		}
		// A building's is read unchecked wherever its footprint is (0x47C817 and five more).
		if (unit.bmcode == 0 && !unit.YardMap && unit.FootX > 0 && unit.FootY > 0)
		{
			const DWORD cells = static_cast<DWORD>(unit.FootX) * static_cast<DWORD>(unit.FootY);
			Changed(unit, "is a building without a YardMap: it occupies all of its footprint");
			unit.YardMap = YardMapRoom(&unit, cells);
			if (unit.YardMap)
				std::memset(unit.YardMap, kOccupied, cells);
		}
	}

	void __cdecl LoadUnits()
	{
		EngineLoadUnits();
		EngineUnprotect((*TAmainStruct_PtrPtr)->UnitDef);
		for (DWORD i = 1; i < (*TAmainStruct_PtrPtr)->UNITINFOCount; ++i)      // 0 is no unit
			Complete((*TAmainStruct_PtrPtr)->UnitDef[i]);
		EngineProtect((*TAmainStruct_PtrPtr)->UnitDef);
	}

	void __stdcall LoadUnitAgain(const char* path, UnitDefStruct* unit)
	{
		EngineLoadUnit(path, unit);
		Complete(*unit);
	}

	// A class's footprint sizes two arrays, and the entry before its end is read (0x440509, 0x4405CC):
	// from -2 down that is outside them.
	int __fastcall LoadClass(MovementClassStruct* movement, int, void* tdf)
	{
		const int result = EngineLoadClass(movement, tdf);
		for (short* const side : { &movement->FootprintX, &movement->FootprintZ })
			if (*side <= -2)
			{
				IDDrawSurface::OutptFmtTxt("[UnitGuard] a movement class has a footprint of %d: it is 0", *side);
				*side = 0;
			}
		return result;
	}

	// ---- the files ----

	void __stdcall NoUnitInfo(const char* path)
	{
		IDDrawSurface::OutptFmtTxt("[UnitGuard] %.200s is left out: it has no [UNITINFO]", path);
	}
	const DWORD g_nextFile = 0x0042B168u;
	__declspec(naked) void NoUnitInfoStub()    // for the je at 0x42AC78, whose own target gives up on the rest
	{
		__asm
		{
			lea   eax, [esp + 0x70]
			push  eax
			call  NoUnitInfo
			mov   dword ptr [esp + 0x34], 1    // left out without the "Incompatible units" box, as 0x42B155
			jmp   dword ptr [g_nextFile]
		}
	}

	// The masks of unit types have a bit for each: as many as LimitCrack gave them, or stock. The count is
	// the one of 0x488E3D's loop over a mask, in DWORDs, which LimitCrack writes in place. The loops over
	// the units count in 16 bits (0x42D64B).
	DWORD MostUnits()
	{
		const DWORD bits = *reinterpret_cast<const DWORD*>(0x00488E3Eu) * 32;
		return bits < 0xFFFF ? bits : 0xFFFF;
	}
	DWORD __stdcall CountUnits(DWORD files)
	{
		const DWORD most = MostUnits();
		if (files + 1 <= most)
			return files + 1;                  // and the one that is none
		IDDrawSurface::OutptFmtTxt("[UnitGuard] %u unit files, and the game holds %u: the rest are left out. The .ini's "
			"UnitType sets how many it holds; at 512 or less it holds the stock 511", files, most - 1);
		return most;
	}
	const DWORD g_counted = 0x0042AA6Cu;
	__declspec(naked) void CountStub()         // for 0x42AA65: ebx the files
	{
		__asm
		{
			push  ebx
			call  CountUnits
			mov   ebx, eax
			mov   edx, dword ptr ds:[0x511DE8]
			jmp   dword ptr [g_counted]
		}
	}

	// ---- one unit ----

	// The last letter of a yard map stands for the cells after it; but the engine finds the end only
	// next to a letter it knows (0x42D045), and past any other, reads on up the stack. For 0x42CFAC: esi
	// the text, eax the cell, edi its column, ebp the unit.
	const DWORD g_letter = 0x0042CFB2u, g_nextCell = 0x0042D04Au;
	__declspec(naked) void YardMapStub()
	{
		__asm
		{
			movsx ecx, byte ptr [esi]
			test  ecx, ecx
			jz    ended
			add   ecx, -0x2E
			jmp   dword ptr [g_letter]
		ended:
			mov   edx, [ebp + 0x14E]
			mov   cl, kOccupied
			test  eax, eax
			jz    fill
			mov   cl, [edx + eax - 1]
		fill:
			mov   [edx + eax], cl
			inc   edi
			inc   eax
			jmp   dword ptr [g_nextCell]
		}
	}

	// A unit's build list holds 36 (CanBuildArrayBufferOverrunFix), read into a block of 30: here of 36
	// too. For 0x42DA58: ax the unit built, ebp its place, ebx how many there are.
	const DWORD g_nextBuilt = 0x0042DA60u;
	__declspec(naked) void CanBuildStub()
	{
		__asm
		{
			cmp   ebx, 36
			jae   full
			mov   [ebp], ax
			inc   ebx
			add   ebp, 2
		full:
			jmp   dword ptr [g_nextBuilt]
		}
	}
}

namespace UnitGuard
{
	void Install()
	{
		if (!g_patches.Ready("[UnitGuard]", kRelied, "a damaged unit"))
			return;
		g_patches.Call(0x004918CAu, &LoadUnits);
		g_patches.Call(0x0042D269u, &LoadUnitAgain);
		g_patches.Call(0x0042D39Bu, &LoadClass);
		const DWORD noUnitInfo = reinterpret_cast<DWORD>(&NoUnitInfoStub) - 0x0042AC7Eu;
		g_patches.Write(0x0042AC7Au, reinterpret_cast<const BYTE*>(&noUnitInfo), sizeof(noUnitInfo));   // je's
		g_patches.Jump(0x0042AA65u, &CountStub);
		g_patches.Call(0x0042CF75u, &YardMapRoomStub);
		g_patches.Jump(0x0042CFACu, &YardMapStub);
		const BYTE room = 36 * 2;
		g_patches.Write(0x0042D972u, &room, sizeof(room));   // push 3Ch
		g_patches.Jump(0x0042DA58u, &CanBuildStub);
		if (!g_patches.Placed("[UnitGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[UnitGuard] installed: a damaged unit is left out or does no harm (0x42A8D0, 0x42D2E0)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
