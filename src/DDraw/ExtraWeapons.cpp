#include "ExtraWeapons.h"

#if EXTRA_WEAPONS_ENABLE

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>

#include "CobInterpreter.h"
#include "CobVm.h"
#include "TargetCandidates.h"
#include "TerrainFireGate.h"
#include "VeterancyHack.h"
#include "WeaponFiredExt.h"

#include "hook/hook.h"
#include "iddrawsurface.h"
#include "PipeJson.h"
#include "tafunctions.h"
#include "tamem.h"

// Every address is the stock TotalA.exe 3.1's. Install() compares each patched site with that
// exe's bytes before it writes, so on another exe this module stays out.
//
// The C functions below that stand in for an engine function follow its instructions one for one
// (the order of its reads, writes and calls); where a line looks odd, the engine's does too.

namespace
{
	// ---- the engine's records (tamem.h) -----------------------------------------------------

	// Three objects tamem.h has no type for.
	const DWORD  kNoAnswer    = 0x004FD6F0u;    // what the create paths put in a slot's AimAnswer
	const size_t kScanPlayer  = 0x00u;          // the weapon scan's object: its PlayerStruct*,
	const size_t kScanCursor  = 0x39u;          //   and the last unit a scan passed
	const size_t kAiWakeTick  = 0x0Du;          // the AI object at PlayerStruct::AiConfig: the tick it waits for
	const size_t kTdfBytes    = 0x0Cu;          // a TDF reader,
	const size_t kTdfSection  = 0x04u;          //   the section its last TdfSection() found,
	const size_t kSectionSum  = 0x25u;          //   and that section's stored checksum

	// UnitStruct::UnitSelected, the unit's state bits
	const DWORD kStateRuns     = 0x80000000u;   // the scan passes only a unit with it

	const int kCap  = ExtraWeapons::kCapacity;
	static_assert(kCap == static_cast<int>(CobVm::kMostWeapons), "a unit's script has threads for every weapon");
	const int kSide = kCap - 3;                 // slots kept here, not in the unit record

	template <typename T> inline T& At(void* p, size_t off)
	{
		return *reinterpret_cast<T*>(static_cast<BYTE*>(p) + off);
	}
	template <typename T> inline const T& At(const void* p, size_t off)
	{
		return *reinterpret_cast<const T*>(static_cast<const BYTE*>(p) + off);
	}

	inline TAdynmemStruct* Main() { return *TAmainStruct_PtrPtr; }
	inline UnitDefStruct* DefOf(const UnitStruct* unit) { return unit->UnitType; }
	inline void* ScriptOf(const UnitStruct* unit) { return unit->UnkPTR2; }
	inline PlayerStruct* PlayerOf(const UnitStruct* unit) { return unit->Owner_PlayerPtr0; }
	inline DWORD FlagsOf(const WeaponStruct* weapon) { return weapon->WeaponTypeMask; }
	// The unit's place: three 16.16 dwords, x, height, z.
	inline int* PlaceOf(UnitStruct* unit) { return reinterpret_cast<int*>(&unit->XPos__); }

	// ---- the tables -------------------------------------------------------------------------

	// What a type's FBI names past weapon3. Only a type that names one has a record.
	struct TypeRecord
	{
		UnitDefStruct* def;                             // the type this describes; null: none
		int    count;                           // 4..kCap
		WeaponStruct* weapon[kSide];            // the null record where a key is absent
		DWORD* badMask[kSide];
	};

	// Both tables are pages that are allocated when first written and freed at Shutdown() only, so
	// a reader on another thread never meets a table that moves. A type's page is found by the
	// type's index in the engine's array, a unit's by the unit's.
	const unsigned kTypesPerPage = 64u;
	const unsigned kUnitsPerPage = 256u;
	TypeRecord* volatile g_typePages[0x10000u / kTypesPerPage];
	UnitWeaponSlot* volatile g_unitPages[0x10000u / kUnitsPerPage];   // [unit][kSide]

	// Set while any type of the loaded game has a record: without it every question is "three".
	volatile LONG g_anyExtended;

	enum Counter
	{
		C_START, C_AIM, C_NAMES, C_RETALIATE, C_SCAN, C_HELPERS, C_SPLICE, C_LOADER, C_GROUND,
		C_CHECKSUM, C_STOCK_SPLICE, C_REFUSED, C_NO_PIECE, C_VIOLATION, C_MISMATCH, C_COUNT
	};
	const char* const kCounterNames[C_COUNT] =
	{
		"start", "aim", "names", "retaliate", "scan", "helpers", "splice", "loader", "ground",
		"checksum", "stock_splice", "refused", "no_piece", "violation", "mismatch"
	};
	// How often each C path ran. The first nine count work for a type with extra weapons and stay
	// 0 without one. stock_splice counts spliced sites taken for slots 0 to 2, refused the
	// weapons put off for a tick because the unit's script had no thread free (AimLoop, StartAim), no_piece
	// the times it could not say where a shot leaves from all the same. violation (a slot
	// number past the unit's count) and mismatch (a slot's address and its two index bits
	// disagreeing on slots 0 to 2) must stay 0.
	unsigned g_counters[C_COUNT];
	unsigned g_fired[kCap];                     // shots launched, by slot
	inline void Hit(Counter c) { ++g_counters[c]; }

	void Log(const char* format, ...)
	{
		char text[400];
		va_list args;
		va_start(args, format);
		_vsnprintf_s(text, sizeof(text), _TRUNCATE, format, args);
		va_end(args);
		IDDrawSurface::OutptFmtTxt("[ExtraWeapons] %s", text);
	}

	// A violation is logged the first few times: a stream of them would bury the log.
	bool Violation()
	{
		Hit(C_VIOLATION);
		return g_counters[C_VIOLATION] <= 20u;
	}

	template <typename T> T* Page(T* volatile* slot, size_t bytes, bool make)
	{
		T* page = *slot;
		if (page || !make)
			return page;
		page = static_cast<T*>(std::calloc(1, bytes));
		if (!page)
			return nullptr;
		T* const first = static_cast<T*>(InterlockedCompareExchangePointer(
			reinterpret_cast<PVOID volatile*>(slot), page, nullptr));
		if (first)
		{
			std::free(page);
			return first;
		}
		return page;
	}

	// The record of type `def`, or null for a type with three weapons. With `make`, the record's
	// place, whatever it holds.
	TypeRecord* TypePlace(const UnitDefStruct* def, bool make)
	{
		const TAdynmemStruct* const main = Main();
		if (!main || !def)
			return nullptr;
		const UnitDefStruct* const first = main->UnitDef;
		if (!first || def < first)
			return nullptr;
		const size_t index = static_cast<size_t>(def - first);
		if (index >= 0x10000u)
			return nullptr;
		TypeRecord* const page = Page(&g_typePages[index / kTypesPerPage],
			kTypesPerPage * sizeof(TypeRecord), make);
		return page ? &page[index % kTypesPerPage] : nullptr;
	}

	inline TypeRecord* TypeOf(const UnitDefStruct* def)
	{
		if (!g_anyExtended)
			return nullptr;
		TypeRecord* const r = TypePlace(def, false);
		return r && r->def == def ? r : nullptr;
	}

	inline int CountOfType(const UnitDefStruct* def)
	{
		const TypeRecord* const r = TypeOf(def);
		return r ? r->count : 3;
	}

	inline int CountOf(const UnitStruct* unit) { return CountOfType(DefOf(unit)); }

	inline WeaponStruct* NullWeapon() { return &Main()->Weapons[0]; }

	// weapon1..3 and the three bad-target masks stand side by side in the type (tamem.h asserts it).
	WeaponStruct* TypeWeapon(const UnitDefStruct* def, int i)
	{
		if (i < 3)
			return (&def->weapon1)[i];
		const TypeRecord* const r = TypeOf(def);
		return r && i < r->count ? r->weapon[i - 3] : NullWeapon();
	}

	DWORD* TypeBadMask(const UnitDefStruct* def, int i)
	{
		if (i < 3)
			return (&def->wpri_badTargetCategory_MaskAryPtr)[i];
		const TypeRecord* const r = TypeOf(def);
		return r && i < r->count ? r->badMask[i - 3] : def->wpri_badTargetCategory_MaskAryPtr;
	}

	// The engine tests a type against a category mask without a bound; the type comes from a unit
	// record, so it is bounded here.
	inline bool InMask(const DWORD* mask, WORD type)
	{
		if (!mask || type >= Main()->UNITINFOCount)
			return false;
		return (mask[type >> 5] >> (type & 31)) & 1u;
	}

	// The kSide extra slots of `unit`, or null.
	UnitWeaponSlot* SideRow(const UnitStruct* unit, bool make)
	{
		const TAdynmemStruct* const main = Main();
		if (!main)
			return nullptr;
		const UnitStruct* const first = main->BeginUnitsArray_p;
		if (!first || unit < first)
			return nullptr;
		const size_t index = static_cast<size_t>(unit - first);
		if (index >= 0x10000u)
			return nullptr;
		UnitWeaponSlot* const page = Page(&g_unitPages[index / kUnitsPerPage],
			kUnitsPerPage * kSide * sizeof(UnitWeaponSlot), make);
		return page ? page + (index % kUnitsPerPage) * kSide : nullptr;
	}

	void ResetSideRow(const UnitStruct* unit)
	{
		UnitWeaponSlot* const row = SideRow(unit, true);
		if (!row)
			return;
		std::memset(row, 0, kSide * sizeof(UnitWeaponSlot));
		for (int k = 0; k < kSide; ++k)
		{
			row[k].TargetSpot = 0x8000u;              // no target, as the engine leaves an idle slot
			row[k].AimAnswer = reinterpret_cast<void*>(kNoAnswer);
		}
	}

	// ---- a slot from its number, and back ---------------------------------------------------

	inline UnitWeaponSlot* OwnSlot(UnitStruct* unit, int i)
	{
		return &unit->WeaponSlots[i];
	}

	// Exactly unit + 4 + i * 0x1C for i < 3. Past the unit's count it answers slot 0: the caller
	// is engine code that will read or write through the pointer whatever it is.
	UnitWeaponSlot* SlotOf(UnitStruct* unit, int i)
	{
		if (static_cast<unsigned>(i) < 3u)
			return OwnSlot(unit, i);
		UnitWeaponSlot* const row = i >= 0 && i < CountOf(unit) ? SideRow(unit, false) : nullptr;
		if (!row)
		{
			if (Violation())
				Log("slot %d asked of a %.12s, which has %d: slot 0 answered",
					i, DefOf(unit)->UnitName, CountOf(unit));
			return OwnSlot(unit, 0);
		}
		return row + (i - 3);
	}

	// From the addresses alone, never from the slot's two index bits.
	int IndexOf(UnitStruct* unit, UnitWeaponSlot* slot)
	{
		UnitWeaponSlot* const own = unit->WeaponSlots;
		if (slot >= own && slot < own + 3)
			return static_cast<int>(slot - own);
		UnitWeaponSlot* const row = g_anyExtended ? SideRow(unit, false) : nullptr;
		if (row && slot >= row && slot < row + kSide)
			return 3 + static_cast<int>(slot - row);
		if (Violation())
			Log("a slot at %p is not one of the unit at %p: slot 0 answered", slot, unit);
		return 0;
	}

	// ---- script names -----------------------------------------------------------------------

	// The engine's own strings for slots 0 to 2, so the script code sees the pointers it always
	// saw; AimWeapon4 and so on past them.
	const char* const* const kAimNames  = reinterpret_cast<const char* const*>(0x00509688u);
	const char* const* const kFireNames = reinterpret_cast<const char* const*>(0x00509678u);
	const char* const kQueryNames[3] =
	{
		reinterpret_cast<const char*>(0x00505284u), reinterpret_cast<const char*>(0x00505274u),
		reinterpret_cast<const char*>(0x00505264u)
	};
	const char* const kAimFromNames[3] =
	{
		reinterpret_cast<const char*>(0x005052B8u), reinterpret_cast<const char*>(0x005052A4u),
		reinterpret_cast<const char*>(0x00505294u)
	};
	const char* const kSetMaxReloadTime = reinterpret_cast<const char*>(0x00509704u);
	const char* const kTargetCleared    = reinterpret_cast<const char*>(0x00508D58u);
	const char* const kStartBuilding    = reinterpret_cast<const char*>(0x005050F4u);

	char g_aimNames[kCap][20], g_fireNames[kCap][20], g_queryNames[kCap][20], g_aimFromNames[kCap][20];

	void MakeNames()
	{
		for (int i = 3; i < kCap; ++i)
		{
			sprintf_s(g_aimNames[i], "AimWeapon%d", i + 1);
			sprintf_s(g_fireNames[i], "FireWeapon%d", i + 1);
			sprintf_s(g_queryNames[i], "QueryWeapon%d", i + 1);
			sprintf_s(g_aimFromNames[i], "AimFromWeapon%d", i + 1);
		}
	}

	inline const char* AimName(int i)     { return i < 3 ? kAimNames[i] : g_aimNames[i]; }
	inline const char* FireName(int i)    { return i < 3 ? kFireNames[i] : g_fireNames[i]; }
	inline const char* QueryName(int i)   { return i < 3 ? kQueryNames[i] : g_queryNames[i]; }
	inline const char* AimFromName(int i) { return i < 3 ? kAimFromNames[i] : g_aimFromNames[i]; }

	// ---- engine functions the C below calls -------------------------------------------------

	typedef int   (__thiscall *StartScriptFn)(void* script, const char* name, void* answer, int now, int argc,
		int a0, int a1, int a2, int a3);
	typedef int   (__thiscall *QueryScriptFn)(void* script, const char* name, int* p0, int* p1, int* p2, int* p3);
	typedef int   (__thiscall *ScriptIndexFn)(void* script, const char* name);
	typedef int*  (__stdcall  *PiecePosFn)(int* out, UnitStruct* unit, int piece);
	typedef WeaponStruct* (__stdcall *WeaponByNameFn)(const char* name);
	typedef void  (__thiscall *TdfStringFn)(void* tdf, char* out, const char* key, int room, const char* otherwise);
	typedef char* (__thiscall *TdfValueFn)(void* tdf, const char* key);
	typedef void  (__thiscall *TdfRewindFn)(void* tdf);
	typedef int   (__thiscall *TdfSectionFn)(void* tdf, const char* name);
	typedef DWORD* (__stdcall *CategoriesFn)(const char* names);
	typedef void  (__stdcall  *SendStartFn)(UnitStruct* unit, const char* name, int argc, int a0, int a1, int a2, int a3);
	typedef int   (__stdcall  *SolveFn)(UnitStruct* unit, WeaponStruct* weapon, short* heading, short* pitch, DWORD index, int* target);
	typedef int   (__cdecl    *HeadingFn)(int x, int z);
	typedef int   (__stdcall  *LobFn)(int dx, int dy, int dz, unsigned int velocity, float minBarrelAngle);
	typedef void  (__stdcall  *UnitFn)(UnitStruct* unit);
	typedef void  (__thiscall *ChargeFn)(void* resourceObject, float energy, float metal);
	typedef void  (__stdcall  *UnitIntFn)(UnitStruct* unit, int value);
	typedef void  (__stdcall  *AlertFn)(UnitStruct* unit, int kind, int unused);
	typedef int   (__stdcall  *RandomFn)(int below);
	typedef int   (__stdcall  *OrderFn)(UnitStruct* unit, UnitStruct* target, int unused);
	typedef DWORD (__stdcall  *UnitFlagsFn)(UnitStruct* unit);
	typedef int   (__stdcall  *FireFn)(UnitStruct* unit, UnitWeaponSlot* slot, UnitStruct* target, int* point);
	typedef int   (__stdcall  *TargetPointFn)(UnitStruct* unit, int* out, int index);
	typedef UnitStruct* (__stdcall *FindTargetFn)(UnitStruct* unit, DWORD index, int one);
	typedef int   (__stdcall  *CanEngageFn)(UnitStruct* unit, UnitStruct* target, DWORD index);
	typedef ProjectileStruct* (__stdcall *InterceptFn)(UnitStruct* unit, DWORD index);
	typedef int   (__stdcall  *ReachFn)(UnitStruct* unit, int* from, int* to, DWORD index);

	const StartScriptFn  StartScript  = reinterpret_cast<StartScriptFn>(0x004B0A70u);
	const QueryScriptFn  QueryScript  = reinterpret_cast<QueryScriptFn>(0x004B0BC0u);
	// 0x4B07C0 answers a script's index for its name. The engine's clear-target calls it and
	// drops the answer; kept call for call.
	const ScriptIndexFn  ScriptIndex  = reinterpret_cast<ScriptIndexFn>(0x004B07C0u);
	const PiecePosFn     PiecePos     = reinterpret_cast<PiecePosFn>(0x0043DEF0u);
	const WeaponByNameFn WeaponByName = reinterpret_cast<WeaponByNameFn>(0x0049E5B0u);
	const TdfStringFn    TdfString    = reinterpret_cast<TdfStringFn>(0x004C48C0u);
	const TdfValueFn     TdfValue     = reinterpret_cast<TdfValueFn>(0x004C4630u);
	const TdfRewindFn    TdfRewind    = reinterpret_cast<TdfRewindFn>(0x004C3E10u);
	const TdfSectionFn   TdfSection   = reinterpret_cast<TdfSectionFn>(0x004C3410u);
	const CategoriesFn   Categories   = reinterpret_cast<CategoriesFn>(0x00488C50u);
	const SendStartFn    SendStart    = reinterpret_cast<SendStartFn>(0x00456200u);
	const SolveFn        Solve        = reinterpret_cast<SolveFn>(0x0049D910u);
	const HeadingFn      Heading      = reinterpret_cast<HeadingFn>(0x004B715Au);
	const LobFn          Lob          = reinterpret_cast<LobFn>(0x0049A890u);
	const UnitFn         StockUsed    = reinterpret_cast<UnitFn>(0x0041C150u);
	const ChargeFn       Charge       = reinterpret_cast<ChargeFn>(0x004012A0u);
	const UnitIntFn      Notify       = reinterpret_cast<UnitIntFn>(0x004897B0u);
	const UnitIntFn      ClearBuild   = reinterpret_cast<UnitIntFn>(0x00439EB0u);
	const AlertFn        Alert        = reinterpret_cast<AlertFn>(0x0047F850u);
	const RandomFn       Random       = reinterpret_cast<RandomFn>(0x004B6C30u);
	const OrderFn        AttackOrder  = reinterpret_cast<OrderFn>(0x0043B1F0u);
	const UnitFlagsFn    UnitFlags    = reinterpret_cast<UnitFlagsFn>(0x00438BE0u);
	const TargetPointFn  TargetPoint  = reinterpret_cast<TargetPointFn>(0x0048A1E0u);   // spliced below
	const FindTargetFn   FindTarget   = reinterpret_cast<FindTargetFn>(0x0040B7B0u);    // spliced below
	const CanEngageFn    CanEngage    = reinterpret_cast<CanEngageFn>(0x0049ABB0u);     // spliced below

	const double* const kZOffsetScale = reinterpret_cast<const double*>(0x004FDA98u);   // 1.25
	// Engine code with the slot's weapon spliced in below, so it serves any slot. TADR's own
	// hooks inside them (SurfaceFire, NotToAir) then reach every weapon.
	const ReachFn        Reach        = reinterpret_cast<ReachFn>(0x0049AA80u);
	// TABugFix.cpp replaces this one whole (FindAntiNukeTargetCircular) and asks Slot() below.
	const InterceptFn    Intercept    = reinterpret_cast<InterceptFn>(0x0049D120u);

	const float* const  kBuilt        = reinterpret_cast<const float*>(0x004FC968u);    // 0.0

	// Every weapon TDF the game parsed: an array of 12-byte readers, whose +4 is the section the
	// last TdfSection() found and whose +0x25 is that section's stored checksum.
	inline BYTE* WeaponTdfs()    { return *reinterpret_cast<BYTE**>(0x005122A0u); }
	inline int WeaponTdfCount()  { return *reinterpret_cast<int*>(0x005122A4u); }

	// ---- the engine's own functions, for a stock type or a slot below 3 ----------------------

	typedef void  (__stdcall  *SetupFn)(UnitStruct* unit);
	typedef void  (__stdcall  *AimLoopFn)(UnitStruct* unit);
	typedef void  (__stdcall  *AimOriginFn)(UnitStruct* unit, int* out, DWORD index);
	typedef void  (__stdcall  *MuzzleFn)(UnitStruct* unit, int* out, DWORD index, int piece);
	typedef int   (__stdcall  *MuzzlePieceFn)(UnitStruct* unit, DWORD index);
	typedef void  (__stdcall  *RetaliateFn)(UnitStruct* attacker, UnitStruct* victim, int unused);
	typedef BYTE  (__fastcall *FirstWeaponFn)(UnitStruct* unit, void* edx);
	typedef void  (__thiscall *SlotNumberFn)(UnitStruct* unit, int n);
	typedef void  (__stdcall  *SetTargetFn)(UnitStruct* unit, UnitStruct* target, int index);
	typedef void  (__stdcall  *SetPointFn)(UnitStruct* unit, int* point, int index);
	typedef void  (__stdcall  *UnitIndexFn)(UnitStruct* unit, int index);
	typedef int   (__stdcall  *RangeFn)(UnitStruct* unit, DWORD index);
	typedef UnitStruct* (__stdcall *TargetUnitFn)(UnitStruct* unit, int index);
	typedef void  (__thiscall *CopyTypeFn)(UnitDefStruct* to, UnitDefStruct* from);

	SetupFn       EngineSetup;
	AimLoopFn     EngineAimLoop;
	AimOriginFn   EngineAimOrigin;
	MuzzleFn      EngineMuzzle;
	MuzzlePieceFn EngineMuzzlePiece;
	RetaliateFn   EngineRetaliate;
	FirstWeaponFn EngineFirstWeapon;
	SlotNumberFn  EngineHoldSlot, EngineFreeSlot;
	SetTargetFn   EngineSetTarget;
	SetPointFn    EngineSetPoint;
	UnitIndexFn   EngineClearTarget, EngineDropTarget;
	RangeFn       EngineRange;
	TargetUnitFn  EngineTargetUnit;
	CopyTypeFn    EngineCopyType;

	// ---- the three script-name helpers (0x43E2E0, 0x43E240, 0x43E1E0) ------------------------

	void AddPiece(UnitStruct* unit, int piece, int* out)
	{
		int scratch[3];
		const int* const p = PiecePos(scratch, unit, piece);
		const int* const place = PlaceOf(unit);
		out[0] = place[0] + p[0];
		out[1] = place[1] + p[1];
		out[2] = place[2] + p[2];
	}

	// QueryWeaponN's piece. Left as it was when the script has no such function, or no thread
	// free to run it (which AimLoop sees to).
	void AskPiece(UnitStruct* unit, int i, int* piece)
	{
		if (!QueryScript(ScriptOf(unit), QueryName(i), piece, nullptr, nullptr, nullptr))
			Hit(C_NO_PIECE);
	}

	// 0x43E2E0: where slot `index` aims from. AimFromWeaponN's piece, else QueryWeaponN's.
	void __stdcall AimOrigin(UnitStruct* unit, int* out, DWORD index)
	{
		const int i = static_cast<int>(index & 0xFFu);
		if (i < 3 || i >= CountOf(unit))
		{
			EngineAimOrigin(unit, out, index);
			return;
		}
		Hit(C_NAMES);
		int piece = -1;
		QueryScript(ScriptOf(unit), AimFromName(i), &piece, nullptr, nullptr, nullptr);
		if (piece == -1)
		{
			piece = 0;
			AskPiece(unit, i, &piece);
		}
		AddPiece(unit, piece, out);
	}

	// 0x43E240: where slot `index`'s shot leaves from; `piece` below 0 asks QueryWeaponN.
	void __stdcall Muzzle(UnitStruct* unit, int* out, DWORD index, int piece)
	{
		const int i = static_cast<int>(index & 0xFFu);
		if (i < 3 || i >= CountOf(unit))
		{
			EngineMuzzle(unit, out, index, piece);
			return;
		}
		Hit(C_NAMES);
		if (piece < 0)
		{
			piece = 0;
			AskPiece(unit, i, &piece);
		}
		AddPiece(unit, piece, out);
	}

	// 0x43E1E0: QueryWeaponN's piece.
	int __stdcall MuzzlePiece(UnitStruct* unit, DWORD index)
	{
		const int i = static_cast<int>(index & 0xFFu);
		if (i < 3 || i >= CountOf(unit))
			return EngineMuzzlePiece(unit, index);
		Hit(C_NAMES);
		int piece = 0;
		AskPiece(unit, i, &piece);
		return piece;
	}

	// ---- the functions that take a slot number ----------------------------------------------

	void __stdcall SetTarget(UnitStruct* unit, UnitStruct* target, int index)                  // 0x48A060
	{
		if (index < 3)
		{
			EngineSetTarget(unit, target, index);
			return;
		}
		Hit(C_HELPERS);
		UnitWeaponSlot* const s = SlotOf(unit, index);
		s->Target = static_cast<WORD>(target->UnitInGameIndex);
		s->TargetSpot = 0x8000u;
		unit->PendingEvents &= 0x83FFu;
	}

	void __stdcall SetPoint(UnitStruct* unit, int* point, int index)                     // 0x48A0A0
	{
		if (index < 3)
		{
			EngineSetPoint(unit, point, index);
			return;
		}
		Hit(C_HELPERS);
		UnitWeaponSlot* const s = SlotOf(unit, index);
		s->Target = static_cast<WORD>(static_cast<short>(point[0] >> 16));
		const short z = static_cast<short>(point[2] >> 16);
		s->TargetSpot = z == -0x8000 ? 0x8001u : static_cast<WORD>(z);
		unit->PendingEvents &= 0x83FFu;
	}

	void ClearTargetOf(UnitStruct* unit, int index)
	{
		UnitWeaponSlot* const s = SlotOf(unit, index);
		if (s->Target != 0 || s->TargetSpot != 0x8000u)
		{
			s->Target = 0;
			s->TargetSpot = 0x8000u;
			ScriptIndex(ScriptOf(unit), kStartBuilding);
			StartScript(ScriptOf(unit), kTargetCleared, nullptr, 0, 1, index, 0, 0, 0);
		}
	}

	void __stdcall ClearTarget(UnitStruct* unit, int index)                              // 0x48A0F0
	{
		if (index < 3)
		{
			EngineClearTarget(unit, index);
			return;
		}
		Hit(C_HELPERS);
		ClearTargetOf(unit, index);
	}

	// Four places take the targets of slots 0 to 2 away by hand, each of which now begins with one
	// of these for the slots past them: the fire order for hold and return fire (0x403135, only of
	// a slot that picks its own), the stop order (0x401C2E), paralysis (0x402D4F) and the end of
	// the orders on event 0x10000 (0x43B84B).
	void __cdecl OnClearPicked(UnitStruct* unit)
	{
		for (int i = 3, count = CountOf(unit); i < count; ++i)
			if (SlotOf(unit, i)->Flags & UWS_MayAcquire)
				ClearTargetOf(unit, i);
	}
	void __cdecl OnClearAll(UnitStruct* unit)
	{
		for (int i = 3, count = CountOf(unit); i < count; ++i)
			ClearTargetOf(unit, i);
	}

	void __stdcall DropTarget(UnitStruct* unit, int index)                               // 0x48A160
	{
		if (index < 3)
		{
			EngineDropTarget(unit, index);
			return;
		}
		Hit(C_HELPERS);
		UnitWeaponSlot* const s = SlotOf(unit, index);
		s->Target = 0;
		s->TargetSpot = 0x8000u;
	}

	int __stdcall Range(UnitStruct* unit, DWORD index)                                   // 0x49ADF0
	{
		if ((index & 0xFFu) < 3u)
			return EngineRange(unit, index);
		Hit(C_HELPERS);
		// The engine reads the range as a dword: Range and the word after it (0x49AE08).
		return *reinterpret_cast<const int*>(&SlotOf(unit, index & 0xFFu)->Weapon->Range);
	}

	UnitStruct* __stdcall TargetUnit(UnitStruct* unit, int index)                              // 0x48A190
	{
		if (index < 3)
			return EngineTargetUnit(unit, index);
		Hit(C_HELPERS);
		const UnitWeaponSlot* const s = SlotOf(unit, index);
		if (s->TargetSpot != 0x8000u)
			return nullptr;
		const short id = static_cast<short>(s->Target);
		if (id == 0)
			return nullptr;
		return Main()->BeginUnitsArray_p + id;
	}

	BYTE __fastcall FirstWeapon(UnitStruct* unit, void* edx)                              // 0x4897E0
	{
		const int count = CountOf(unit);
		if (count <= 3)
			return EngineFirstWeapon(unit, edx);
		Hit(C_HELPERS);
		for (int i = 0; i < count; ++i)
			if (SlotOf(unit, i)->Flags & UWS_Present)
				return static_cast<BYTE>(i);
		return 0;
	}

	// 0x4898B0: slot n stops picking targets and loses its own. The engine's callers say 3 for
	// "every slot", so slot 3 alone cannot be named; a number past 3 is that slot.
	void HoldSlotOf(UnitStruct* unit, int n)
	{
		UnitWeaponSlot* const s = SlotOf(unit, n);
		const BYTE state = s->Flags;
		if ((state & UWS_Present) && (state & UWS_MayAcquire))
		{
			s->Flags = state & ~UWS_MayAcquire;
			ClearTargetOf(unit, n);
		}
	}

	// 0x489800: slot n may pick targets again, and loses the one it has; n == 3 means every slot.
	void FreeSlotOf(UnitStruct* unit, int n)
	{
		UnitWeaponSlot* const s = SlotOf(unit, n);
		const BYTE state = s->Flags;
		if ((state & UWS_Present) && !(state & UWS_MayAcquire))
		{
			s->Flags = state | UWS_MayAcquire;
			ClearTargetOf(unit, n);
		}
	}

	// Either of the two for slot n, or for every slot with n == 3: the engine's own code does slots
	// 0 to 2, `one` does the rest.
	void ForSlots(UnitStruct* unit, int n, SlotNumberFn engine, void (*one)(UnitStruct*, int))
	{
		const int count = CountOf(unit);
		n &= 0xFF;
		if (count <= 3 || n < 3)
		{
			engine(unit, n);
			return;
		}
		Hit(C_HELPERS);
		if (n > 3)
		{
			one(unit, n);
			return;
		}
		engine(unit, 3);                        // slots 0, 1 and 2
		for (int i = 3; i < count; ++i)
			one(unit, i);
	}
	void __fastcall HoldSlot(UnitStruct* unit, void* /*edx*/, int n) { ForSlots(unit, n, EngineHoldSlot, HoldSlotOf); }
	void __fastcall FreeSlot(UnitStruct* unit, void* /*edx*/, int n) { ForSlots(unit, n, EngineFreeSlot, FreeSlotOf); }

	// ---- the slot setup (0x49E070) ----------------------------------------------------------

	void __stdcall Setup(UnitStruct* unit)
	{
		const int count = CountOf(unit);
		if (count <= 3)
		{
			EngineSetup(unit);
			return;
		}
		Hit(C_START);
		ResetSideRow(unit);
		DWORD longest = 0;
		for (int i = 0; i < count; ++i)
		{
			UnitWeaponSlot* const s = SlotOf(unit, i);
			const BYTE before = s->Flags;
			const BYTE indexBits = static_cast<BYTE>((i & 3) << 2);
			WeaponStruct* const w = TypeWeapon(DefOf(unit), i);
			s->Reload = 0;
			s->Flags = indexBits | (before & 0xF2u);
			s->Weapon = w;
			s->Stockpile = 0;
			s->Flags = (w->ID ? UWS_Present : 0) | UWS_MayAcquire | indexBits | (before & 0xF0u);   // only the null record has ID 0
			int muzzle[3], origin[3];
			Muzzle(unit, muzzle, i, -1);
			AimOrigin(unit, origin, i);
			s->ZOffset = static_cast<int>(static_cast<double>(muzzle[2] - origin[2]) * *kZOffsetScale);
			const DWORD reload = w->reloadtime;
			if (reload > longest)
				longest = reload;
		}
		StartScript(ScriptOf(unit), kSetMaxReloadTime, nullptr, 0, 1, static_cast<int>(longest * 1000u) / 30, 0, 0, 0);
	}

	// ---- the aim-and-fire loop (0x49E1A0), once a tick for a unit this machine runs ----------

	// Starts weapon `i`'s aim script, whose answer will set the slot's `aimed`, and tells the other
	// players' games to start it. The engine does both and calls the slot "aiming" whatever the
	// start answered, so a start that was refused (0: every thread of the unit's script is taken)
	// leaves the weapon waiting for an answer that never comes, until its target
	// is lost. A unit with many weapons runs into that where one with three does not: after a
	// volley each weapon's fire script holds a thread for a moment, and the aim scripts that
	// follow find none. So for a unit with more than three weapons a refused start is asked
	// again at the next tick, whichever the weapon.
	bool StartAim(UnitStruct* unit, int i, UnitWeaponSlot* s, int heading, int pitch)
	{
		if (!StartScript(ScriptOf(unit), AimName(i), &s->AimAnswer, 0, 2, heading, pitch, 0, 0))
		{
			Hit(C_REFUSED);
			return false;
		}
		SendStart(unit, AimName(i), 2, heading, pitch, 0, 0);
		return true;
	}

	// Whether the unit's script has a thread to spare. A Query script
	// needs one too, if only for the call: without it the answer is no piece at all, and the shot
	// would leave from the unit's first.
	bool ThreadFree(UnitStruct* unit)
	{
		return CobInterpreter::ThreadFree(ScriptOf(unit));
	}

	void __stdcall AimLoop(UnitStruct* unit)
	{
		const int count = CountOf(unit);
		if (count <= 3)
		{
			EngineAimLoop(unit);
			return;
		}
		// Every slot of a unit with more than three, the first three included: they share the
		// script's threads with the others, and StartAim() has to answer for them too. What TADR
		// hooks inside the engine's loop is asked here by name (TerrainFireGate, VeterancyHack);
		// no mod's exe changes the loop itself (compared, the five exes TADR runs in), and
		// Install() stays out when another DLL has (g_watched).
		//
		// A different slot goes first each tick. A unit's script has only so many threads for all its
		// weapons' aim and fire scripts and whatever else it runs, and in a fixed order the last
		// slots of a unit that runs short would never get one.
		Hit(C_AIM);
		const int first = static_cast<int>(static_cast<DWORD>(Main()->GameTime) % static_cast<DWORD>(count));
		for (int turn = 0; turn < count; ++turn)
		{
			const int i = (first + turn) % count;
			UnitWeaponSlot* const s = SlotOf(unit, i);
			WeaponStruct* const w = s->Weapon;
			if (!(s->Flags & UWS_Present))
				continue;
			if (s->Reload != 0)
				--s->Reload;
			if (TerrainFireGate::Blocks(w, unit))   // TADR's hook at 0x49E1D6 (notoverwater, notoverland)
				continue;
			int point[3];
			if (!TargetPoint(unit, point, i))
			{
				s->Flags &= ~UWS_Aiming;
				continue;
			}
			const FireFn fire = reinterpret_cast<FireFn>(w->FireCallback);
			if (!fire)
				continue;
			if (!ThreadFree(unit))                  // neither aimed nor fired in this tick
			{
				Hit(C_REFUSED);
				continue;
			}
			const DWORD wf = FlagsOf(w);

			if (wf & WTM_Turret)
			{
				if (!(s->Flags & UWS_Aiming))
				{
					int heading = 0, pitch = 0, solved = 0;
					if (wf & WTM_Ballistic)
					{
						int from[3];
						AimOrigin(unit, from, i);
						const int dx = from[0] - point[0], dy = from[1] - point[1], dz = from[2] - point[2];
						heading = (Heading(dx, dz) - static_cast<short>(unit->Turn.Y)) & 0xFFFF;
						pitch = Lob(dx, dy, dz, w->weaponvelocity, w->minbarrelangle);
						solved = static_cast<short>(pitch) != -0x8000;
					}
					else if (wf & WTM_LineOfSight)
					{
						short h = 0, p = 0;
						solved = Solve(unit, w, &h, &p, i, point);
						heading = static_cast<WORD>(h);
						pitch = static_cast<WORD>(p);
					}
					if (solved)
					{
						s->AimPitch = static_cast<short>(pitch);
						s->AimHeading = static_cast<short>(heading);
						s->AimComplete = 0;
						if (StartAim(unit, i, s, heading & 0xFFFF, pitch & 0xFFFF))
							s->Flags |= UWS_Aiming;
					}
				}
			}
			else if (wf & WTM_VLaunch)
			{
				if (!((wf & WTM_Stockpile) && s->Stockpile == 0) && !(s->Flags & UWS_Aiming))
				{
					s->AimComplete = 0;
					if (StartAim(unit, i, s, 0, 0))
						s->Flags |= UWS_Aiming;
				}
			}

			if (s->Reload != 0)
				continue;
			if (!Reach(unit, PlaceOf(unit), point, i))
			{
				// Out of reach: the order moves the unit closer, or ends. The first three say so, as
				// in any unit; a short weapon past them must not end what the others can do.
				if (i < 3)
					unit->BuildWorkFlags |= 0x10u;
				continue;
			}
			bool ready;
			if (wf & WTM_Stockpile)
				ready = s->Stockpile != 0;
			else
			{
				const PlayerResourcesStruct& stored = unit->Owner_PlayerPtr1->PlayerRes;
				ready = stored.fCurrentEnergy >= w->energypershot && stored.fCurrentMetal >= w->metalpershot;
			}
			if (!ready)
				continue;
			const DWORD outOfReach = unit->BuildWorkFlags & 0x10u;
			if (!fire(unit, s, TargetUnit(unit, i), point))
			{
				// The engine's fire function says out of reach itself, for a lob with no arc (0x49D664).
				if (i >= 3 && !outOfReach)
					unit->BuildWorkFlags &= ~0x10u;
				continue;
			}
			if (wf & WTM_Stockpile)
			{
				--s->Stockpile;
				StockUsed(unit);
			}
			else
			{
				// A veteran reloads faster, a damaged unit slower: 0x49E468..0x49E4EE. The level is
				// kills / 5, at most 5, in the engine; TADR's hook at 0x49E468 (VeterancyHack.cpp)
				// puts its own there, and so does this.
				const int level = static_cast<int>(VeterancyHack::GetInstance()->reloadLevel(unit));
				// The engine reads the type's health as a dword: nMaxHP and the word after it.
				const DWORD wear = static_cast<DWORD>(unit->Health * 20) / *reinterpret_cast<const DWORD*>(&DefOf(unit)->nMaxHP);
				const int a = 0x78 - static_cast<int>(wear);
				const int b = ((100 - 6 * level) * static_cast<int>(w->reloadtime)) / 100;
				s->Reload = static_cast<WORD>((a * b) / 100);
			}
			unit->PendingEvents |= (wf & WTM_CommandFire) ? 0x800u : 0x400u;
			if (!(wf & WTM_Stockpile))
				Charge(unit->ResourceObject, w->energypershot, w->metalpershot);
		}
	}

	// Whether slot i of a unit may be given a target: not when it is held, waits for its own order,
	// or has a target it can and may shoot already.
	bool TakesTarget(UnitStruct* unit, int i)
	{
		const UnitWeaponSlot* const s = SlotOf(unit, i);
		if (!(s->Flags & UWS_Present) || !(s->Flags & UWS_MayAcquire) || (FlagsOf(s->Weapon) & WTM_CommandFire))
			return false;
		UnitStruct* const now = TargetUnit(unit, i);
		return !now || !CanEngage(unit, now, i) || InMask(TypeBadMask(DefOf(unit), i), static_cast<WORD>(now->UnitID));
	}

	void Turn(UnitStruct* unit, UnitStruct* attacker, int i)
	{
		if (TakesTarget(unit, i))
			SetTarget(unit, attacker, i);
	}

	// Whom slot i turns on when its unit is hit. The engine gives the attacker to each of three.
	// With many weapons under steady fire that puts them all on one unit, again each time it dies,
	// and most of their shots are wasted. So a slot past the third looks for a target of its own,
	// as in the weapon scan (the finder draws by chance), and takes the attacker when there is no
	// other. Only at fire at will: on return fire the attacker is all it may shoot.
	UnitStruct* Answer(UnitStruct* unit, UnitStruct* attacker, int i)
	{
		if (i < 3 || (unit->UnitSelected & UnitFireMask_State) != UnitFireAtWill_State
			|| (FlagsOf(SlotOf(unit, i)->Weapon) & (WTM_Interceptor | WTM_Dropped)))
			return attacker;
		UnitStruct* const found = FindTarget(unit, i, 1);
		return found ? found : attacker;
	}

	void __cdecl OnGuardStruck(UnitStruct* guard, UnitStruct* attacker)
	{
		for (int i = 3, count = CountOf(guard); i < count; ++i)
			Turn(guard, attacker, i);
	}

	// ---- retaliation when hit (0x406F80) ----------------------------------------------------

	// The function's second block (0x406FB4: an AI's unit of a type with bit 12 of +0x245 drops
	// its build and waits) is jumped over wherever TADR runs: `test ch,0x10; je` is `jmp 0x406FF6`
	// in every exe but the unchanged 3.1, a mod's loader writes the same there, and so does TADR
	// (TABugFix.cpp, AI_COMMANDER_KEEPS_ORDERS_ENABLE). Read at each call, so whoever writes it,
	// and whenever, this does what the engine's own would.
	const BYTE* const kRetaliateFlee = reinterpret_cast<const BYTE*>(0x00406FB4u);
	const BYTE kFlees[3] = { 0xF6, 0xC5, 0x10 }, kNoFlee[2] = { 0xEB, 0x40 };

	void __stdcall Retaliate(UnitStruct* attacker, UnitStruct* victim, int unused)
	{
		const int count = CountOf(victim);
		if (count <= 3)
		{
			EngineRetaliate(attacker, victim, unused);
			return;
		}
		Hit(C_RETALIATE);
		Notify(victim, 0x10);
		if (attacker && attacker->UnitID == 0)
			attacker = nullptr;
		UnitDefStruct* const def = DefOf(victim);
		PlayerStruct* const player = PlayerOf(victim);
		if (kRetaliateFlee[0] != kNoFlee[0] && (def->UnitTypeMask_1 & 0x1000u) && player->PlayerActive != 0 && player->My_PlayerType == Player_LocalAI)
		{
			const int r = Random(300);
			At<int>(reinterpret_cast<void*>(player->AiConfig), kAiWakeTick) = r + 0x1E + Main()->GameTime;
			ClearBuild(victim, 0);
		}
		if (attacker && player->PlayerActive != 0
			&& (player->My_PlayerType == Player_LocalHuman || player->My_PlayerType == Player_LocalAI)
			&& (def->UnitTypeMask_0 & 0x10010000u)
			&& victim->Nanoframe == *kBuilt
			&& player->AllyFlagAry[static_cast<BYTE>(PlayerOf(attacker)->PlayerAryIndex)] == 0)
		{
			const UnitOrdersStruct* const order = victim->UnitOrders;
			const WORD type = static_cast<WORD>(attacker->UnitID);
			int ordered = 0;
			if ((!order || (order->Order_State & 0x20000u))
				&& !InMask(def->noChaseCategory_MaskAryPtr, type)
				&& !InMask(def->wpri_badTargetCategory_MaskAryPtr, type))
			{
				if (CanEngage(victim, attacker, 0))
					ordered = AttackOrder(victim, attacker, 0);
			}
			if (!ordered && (victim->UnitSelected & UnitFireMask_State))
			{
				for (int i = 0; i < count; ++i)
					if (CanEngage(victim, attacker, i) && TakesTarget(victim, i))
						SetTarget(victim, Answer(victim, attacker, i), i);
			}
		}
		if (!(UnitFlags(victim) & 0x80u)
			&& (victim->ThisPlayer_ID != victim->cOwnerID || victim->LastDamageType == 1))
			Alert(victim, 2, 0);
	}

	// ---- the weapon scan (0x4089A0) ---------------------------------------------------------
	// One call passes some units from the scanner's cursor (+0x39) and gives a target to each idle
	// weapon of each: three weapons, by a count in its code. Four of the seven mods run a rewrite
	// of it ("targetlocking", in the exe or written by the mod's loader), and TADR's
	// TargetCandidates.cpp already stands at its two call sites and knows which it is. So the scan
	// itself is left alone: after each call, TargetCandidates hands the units that call passed to
	// AfterScan() below, which does for their slots past the third what that scan does for the
	// first three.
	//
	// The two scans, a slot at a time (DISASSEMBLED, 0x408A47..0x408BA0 of the 3.1 exe and
	// 0x408A3A..0x408BA0 of Escalation's):
	//   stock          the unit must fire at will (+0x110 bits 20-21 == 2). A slot keeps a target
	//                  that is an enemy and not of its bad-target category, unless the weapon is a
	//                  paralyzer and the target has bit 4 of +0x10E; otherwise it gets a new one.
	//   targetlocking  the unit must have bit 21 set (2 or 3). The same, but first a target the
	//                  slot cannot engage (0x49ABB0) has its index zeroed in the slot, so the next
	//                  scan finds the slot without one.

	inline UnitStruct* ScanNext(const PlayerStruct* player, UnitStruct* at)
	{
		if (!at || at == player->UnitsAry_End)
			return player->Units;
		return at + 1;
	}

	void ScanExtraSlots(const PlayerStruct* player, UnitStruct* unit, int count, int commandFireToo, bool locking)
	{
		if (unit->Nanoframe != *kBuilt)
			return;
		const DWORD state = unit->UnitSelected;
		if (!(state & kStateRuns))
			return;
		if (locking ? !(state & UnitFireAtWill_State) : (state & UnitFireMask_State) != UnitFireAtWill_State)
			return;
		for (int i = 3; i < count; ++i)
		{
			UnitWeaponSlot* const s = SlotOf(unit, i);
			if (!(s->Flags & UWS_Present) || !(s->Flags & UWS_MayAcquire))
				continue;
			const DWORD wf = FlagsOf(s->Weapon);
			if (wf & WTM_Dropped)
				continue;
			if (!(commandFireToo & 1) && (wf & WTM_CommandFire))
				continue;
			UnitStruct* const now = TargetUnit(unit, i);
			if (now)
			{
				if (locking && !CanEngage(unit, now, i))
					s->Target = 0;
				if (player->AllyFlagAry[static_cast<BYTE>(PlayerOf(now)->PlayerAryIndex)] == 0
					&& !InMask(TypeBadMask(DefOf(unit), i), static_cast<WORD>(now->UnitID))
					&& !((wf & WTM_Paralyzer) && (now->cIsCloaked & 0x10u)))
					continue;                   // the target it has is still a good one
			}
			if (wf & WTM_Interceptor)
			{
				ProjectileStruct* const shot = Intercept(unit, i);
				if (shot)
					SetPoint(unit, reinterpret_cast<int*>(&shot->data0_1), i);    // its place: three 16.16 dwords
				else
					ClearTarget(unit, i);
			}
			else if ((unit->UnitSelected & UnitFireMask_State) == UnitFireAtWill_State)
			{
				UnitStruct* const found = FindTarget(unit, i, 1);
				if (found)
					SetTarget(unit, found, i);
				else
					ClearTarget(unit, i);
			}
		}
	}

	void AfterScanOf(void* scanner, UnitStruct* at, int commandFireToo, bool locking)
	{
		UnitStruct* const last = At<UnitStruct*>(scanner, kScanCursor);
		const PlayerStruct* const player = At<PlayerStruct*>(scanner, kScanPlayer);
		if (!last || !player)
			return;
		// No more turns than the player has unit records: the cursor is the engine's, and a
		// cursor that is not one of them must not hold the game here.
		const UnitStruct* const first = player->Units;
		const UnitStruct* const end = player->UnitsAry_End;
		if (!first || end < first)
			return;
		for (size_t turns = static_cast<size_t>(end - first) + 1; turns; --turns)
		{
			at = ScanNext(player, at);
			if (at->UnitID != 0 && DefOf(at))
			{
				const int count = CountOf(at);
				if (count > 3)
				{
					Hit(C_SCAN);
					ScanExtraSlots(player, at, count, commandFireToo, locking);
				}
			}
			if (at == last)
				break;
		}
	}

	// ---- the type copy (0x42B370): a record stays with the type it describes ----------------

	void __fastcall CopyType(UnitDefStruct* to, void* /*edx*/, UnitDefStruct* from)
	{
		EngineCopyType(to, from);
		if (!g_anyExtended)
			return;
		const TypeRecord* const source = TypeOf(from);
		TypeRecord* const place = TypePlace(to, source != nullptr);
		if (!place)
			return;
		if (source)
		{
			*place = *source;
			place->def = to;
		}
		else
			place->def = nullptr;
	}

	// ---- what the spliced sites call (cdecl) ------------------------------------------------

	int __cdecl SlotNumber(UnitStruct* unit, UnitWeaponSlot* slot)
	{
		const int i = IndexOf(unit, slot);
		if (i >= 3)
			Hit(C_SPLICE);
		else
		{
			Hit(C_STOCK_SPLICE);
			if (((slot->Flags >> 2) & 3) != i)
			{
				Hit(C_MISMATCH);
				if (g_counters[C_MISMATCH] <= 20u)
					Log("slot %d of a %.12s has state 0x%02X: its index bits say %d",
						i, DefOf(unit)->UnitName, slot->Flags, (slot->Flags >> 2) & 3);
			}
		}
		return i;
	}

	// A slot's projectile was made. The piece a burst's further rounds leave from is in it:
	// 0x49C740 looked for the weapon among slots 0 to 2 and took the fourth's piece when it was in
	// none (0x49C801..0x49C833). A slot past the third has its own. Returns the slot's number.
	int __cdecl OnLaunched(UnitStruct* unit, UnitWeaponSlot* slot, ProjectileStruct* projectile)
	{
		const int i = SlotNumber(unit, slot);
		if (i >= 3)
			projectile->MuzzlePiece = static_cast<WORD>(MuzzlePiece(unit, i));
		++g_fired[i];
		return i;
	}

	// The projectile launchers: the fire script's name, where they indexed the three-name table.
	const char* __cdecl OnFireName(UnitStruct* unit, UnitWeaponSlot* slot, ProjectileStruct* projectile)
	{
		return FireName(OnLaunched(unit, slot, projectile));
	}

	UnitWeaponSlot* __cdecl OnSlot(UnitStruct* unit, DWORD index)
	{
		Hit(index >= 3u ? C_SPLICE : C_STOCK_SPLICE);
		return SlotOf(unit, static_cast<int>(index));
	}

	WeaponStruct* __cdecl OnSlotWeapon(UnitStruct* unit, DWORD index)
	{
		return OnSlot(unit, index)->Weapon;
	}

	DWORD* __cdecl OnBadMask(UnitDefStruct* def, DWORD index)
	{
		Hit(index >= 3u ? C_SPLICE : C_STOCK_SPLICE);
		return TypeBadMask(def, static_cast<int>(index));
	}

	// The attack-ground order (0x4038A0, the branch at 0x40399C) gives the point to slots 0 and 1
	// by hand and to no other. This stands where it gave it to slot 1, does that, and gives it to
	// every extra slot on the same terms: the slot stops picking targets first. Not to a weapon
	// that waits for its own order (commandfire), which is the third slot's to have.
	void __cdecl OnGroundOrder(UnitStruct* unit, int* point)
	{
		SetPoint(unit, point, 1);
		const int count = CountOf(unit);
		if (count <= 3)
			return;
		Hit(C_GROUND);
		for (int i = 3; i < count; ++i)
		{
			if (FlagsOf(SlotOf(unit, i)->Weapon) & WTM_CommandFire)
				continue;
			HoldSlotOf(unit, i);
			SetPoint(unit, point, i);
		}
	}

	bool OthersPatched();

	// Whether units keep three weapons, as every unit does without the module: from the first time
	// another DLL's patch is seen until the game is closed.
	//
	// The recorder patches from the exe's entry point, after Install(). Its patches must be seen
	// before a type's checksum tells the other players that it has a fourth weapon here, and the
	// checksums are made at the menu, long before a level loads the types.
	bool g_threeOnly;
	bool ThreeOnly()
	{
		if (!g_threeOnly)
			g_threeOnly = OthersPatched();
		return g_threeOnly;
	}

	// The FBI loader (0x42BF40) has stored weapon1..3: read weapon4.. and their bad-target masks.
	// `tdf` is the reader the loader itself asks; `none` the null record it stores for an absent
	// weapon.
	void __cdecl OnLoadType(UnitDefStruct* def, void* tdf, WeaponStruct* none)
	{
		if (g_threeOnly)
			return;
		char key[32], value[132];
		int count = 3;
		WeaponStruct* weapon[kSide];
		for (int n = 4; n <= kCap; ++n)
		{
			weapon[n - 4] = none;
			sprintf_s(key, "weapon%d", n);
			value[0] = 0;
			TdfString(tdf, value, key, 0x80, "");
			if (!value[0])
				continue;
			WeaponStruct* const found = WeaponByName(value);
			if (found)
				weapon[n - 4] = found;
			else
				Log("%.12s: %s=%s names no weapon", def->UnitName, key, value);
			count = n;
		}
		TypeRecord* const r = TypePlace(def, count > 3);
		if (!r)
		{
			if (count > 3)
				Log("%.12s: no room for its %d weapons; it keeps three", def->UnitName, count);
			return;
		}
		if (count <= 3)
		{
			r->def = nullptr;
			return;
		}
		Hit(C_LOADER);
		r->def = nullptr;
		r->count = count;
		for (int n = 4; n <= kCap; ++n)
		{
			r->weapon[n - 4] = weapon[n - 4];
			sprintf_s(key, "w%d_badTargetCategory", n);
			value[0] = 0;
			TdfString(tdf, value, key, 100, "none");
			r->badMask[n - 4] = Categories(value);
		}
		r->def = def;
		InterlockedExchange(&g_anyExtended, 1);
		Log("%.12s has %d weapons", def->UnitName, count);
	}

	// The checksum of one weapon's TDF section, as the engine takes it for weapon1..3 (0x42AE29):
	// the stored checksum of the first loaded weapon TDF that has the section, 0 when none has.
	DWORD WeaponChecksum(const char* name)
	{
		BYTE* tdf = WeaponTdfs();
		if (!tdf)
			return 0;
		for (int i = 0, n = WeaponTdfCount(); i < n; ++i, tdf += kTdfBytes)
		{
			TdfRewind(tdf);
			if (TdfSection(tdf, name))
				return At<DWORD>(At<void*>(tdf, kTdfSection), kSectionSum);
		}
		return 0;
	}

	// The unit checksum (0x42A8D0) is about to read the weapons' checksum back for its last fold:
	// fold weapon4.. in first. This is what tells two games apart when only one of them has this
	// module: they then disagree on exactly the types that name extra weapons, and the engine
	// removes those types from the game on both sides.
	//
	// The slot number goes into each term. A plain XOR of weapon checksums, as the engine does for
	// its fixed five, would let two slots holding the same weapon cancel out, and a name no TDF
	// defines (checksum 0) vanish, while the unit has those slots here.
	void __cdecl OnChecksum(UnitDefStruct* def, void* tdf)
	{
		if (!def || !tdf)
			return;
		char key[16];
		for (int n = 4; n <= kCap; ++n)
		{
			sprintf_s(key, "weapon%d", n);
			const char* const value = TdfValue(tdf, key);
			if (!value || !*value)
				continue;
			if (ThreeOnly())                    // the checksum of a game without the module
				return;
			DWORD c = WeaponChecksum(value) ^ (static_cast<DWORD>(n) * 0x9E3779B9u);
			c = (c << n) | (c >> (32 - n));     // n is 4..16
			def->CRC_weapons ^= c;
			Hit(C_CHECKSUM);
		}
	}

	// A new game's unit data is about to load (0x42D2E0's entry, on the loader thread): no type
	// of the game before it keeps a record. The type array can come back at the same address, so
	// a record's own pointer would not tell the two games apart.
	void __cdecl OnUnitDataLoad()
	{
		ThreeOnly();                            // for OnLoadType()
		InterlockedExchange(&g_anyExtended, 0);
		for (TypeRecord* volatile& slot : g_typePages)
		{
			TypeRecord* const page = slot;
			if (page)
				for (unsigned i = 0; i < kTypesPerPage; ++i)
					page[i].def = nullptr;
		}
	}

	// A fired-weapon packet (0x49D270): its byte +0x23 names the slot. Past the unit's count the
	// engine's own arithmetic would land in the unit's orders; this answers slot 0.
	UnitWeaponSlot* __cdecl OnPacketSlot(UnitStruct* unit, const BYTE* packet)
	{
		return OnSlot(unit, packet[0x23]);
	}

	// ---- the sites --------------------------------------------------------------------------

	enum Register { R_EAX, R_ECX, R_EDX, R_EBX, R_ESP, R_EBP, R_ESI, R_EDI, R_NONE = -1 };

	// One argument of a spliced site's C function: a register as it was at the site, or the
	// dword at [esp + n] there.
	struct Argument
	{
		bool stack;
		int  value;
	};
	inline Argument Reg(Register r) { return { false, r }; }
	inline Argument Stack(int offset) { return { true, offset }; }

	// An engine function entered through ours. `engine` receives the engine's own: its first
	// `length` bytes (whole instructions, none relative to its address) and a jump past them.
	struct Hook
	{
		const char* name;
		DWORD at;
		BYTE length;
		BYTE stock[10];
		const void* ours;
		void* engine;
	};

	// A place inside an engine function where `length` bytes become a jump to a stub that saves
	// every register and the flags, calls `function` with `argc` arguments, puts its answer in
	// `result`, restores the rest, runs `after` (the instructions of the replaced bytes that are
	// still wanted) and jumps back past the replaced bytes.
	struct Splice
	{
		const char* name;
		DWORD at;
		BYTE length;
		BYTE stock[18];
		const void* function;
		int argc;
		Argument argv[3];
		Register result;
		BYTE afterLength;
		BYTE after[12];
	};

	// Bytes replaced by bytes.
	struct Patch
	{
		const char* name;
		DWORD at;
		BYTE length;
		BYTE stock[5];
		BYTE ours[5];
	};

	Hook g_hooks[] =
	{
		{ "slot setup",            0x0049E070u, 5,  { 0x83,0xEC,0x20,0x53,0x55 },                          &Setup,        &EngineSetup },
		{ "aim loop",              0x0049E1A0u, 5,  { 0x83,0xEC,0x30,0x53,0x55 },                          &AimLoop,      &EngineAimLoop },
		{ "aim origin",            0x0043E2E0u, 5,  { 0x83,0xEC,0x10,0x56,0x57 },                          &AimOrigin,    &EngineAimOrigin },
		{ "muzzle",                0x0043E240u, 7,  { 0x8B,0x44,0x24,0x10,0x83,0xEC,0x0C },                &Muzzle,       &EngineMuzzle },
		{ "muzzle piece",          0x0043E1E0u, 7,  { 0x83,0xEC,0x10,0x8B,0x4C,0x24,0x18 },                &MuzzlePiece,  &EngineMuzzlePiece },
		{ "retaliation",           0x00406F80u, 8,  { 0x51,0x53,0x55,0x56,0x8B,0x74,0x24,0x18 },           &Retaliate,    &EngineRetaliate },
		{ "first weapon",          0x004897E0u, 5,  { 0x8A,0x41,0x1F,0xB2,0x02 },                          &FirstWeapon,  &EngineFirstWeapon },
		{ "hold slot",             0x004898B0u, 6,  { 0x8A,0x44,0x24,0x04,0x56,0x57 },                     &HoldSlot,     &EngineHoldSlot },
		{ "free slot",             0x00489800u, 6,  { 0x8A,0x44,0x24,0x04,0x56,0x57 },                     &FreeSlot,     &EngineFreeSlot },
		{ "set target",            0x0048A060u, 8,  { 0x8B,0x44,0x24,0x0C,0x8B,0x54,0x24,0x08 },           &SetTarget,    &EngineSetTarget },
		{ "set ground target",     0x0048A0A0u, 8,  { 0x8B,0x44,0x24,0x0C,0x8B,0x54,0x24,0x04 },           &SetPoint,     &EngineSetPoint },
		{ "clear target",          0x0048A0F0u, 7,  { 0x56,0x8B,0x74,0x24,0x0C,0x8B,0xC6 },                &ClearTarget,  &EngineClearTarget },
		{ "drop target",           0x0048A160u, 8,  { 0x8B,0x44,0x24,0x08,0x8B,0x54,0x24,0x04 },           &DropTarget,   &EngineDropTarget },
		{ "range",                 0x0049ADF0u, 8,  { 0x8B,0x44,0x24,0x08,0x8B,0x54,0x24,0x04 },           &Range,        &EngineRange },
		{ "target unit",           0x0048A190u, 8,  { 0x8B,0x44,0x24,0x08,0x8B,0x54,0x24,0x04 },           &TargetUnit,   &EngineTargetUnit },
		{ "type copy",             0x0042B370u, 7,  { 0x8B,0xC1,0x53,0x8B,0x4C,0x24,0x08 },                &CopyType,     &EngineCopyType },
	};

	const Splice g_splices[] =
	{
		// The unit-data load's entry: `sub esp,0x610`.
		{ "unit data load", 0x0042D2E0u, 6, { 0x81,0xEC,0x10,0x06,0x00,0x00 },
			&OnUnitDataLoad, 0, {}, R_NONE, 6, { 0x81,0xEC,0x10,0x06,0x00,0x00 } },
		// The FBI loader, after it stored weapon3: ebp the type, [esp+0x14] its TDF reader, esi
		// the null weapon record. The replaced `mov eax,[ebp+0x1EE]; cmp eax,esi` runs after.
		{ "FBI loader", 0x0042CEF2u, 8, { 0x8B,0x85,0xEE,0x01,0x00,0x00,0x3B,0xC6 },
			&OnLoadType, 3, { Reg(R_EBP), Stack(0x14), Reg(R_ESI) }, R_NONE, 8, { 0x8B,0x85,0xEE,0x01,0x00,0x00,0x3B,0xC6 } },
		// The unit checksum: ebp the type, [esp+0x1C] its TDF reader. The replaced
		// `mov edx,[ebp+0x146]` then reads back what this folded in.
		{ "unit checksum", 0x0042B004u, 6, { 0x8B,0x95,0x46,0x01,0x00,0x00 },
			&OnChecksum, 2, { Reg(R_EBP), Stack(0x1C) }, R_NONE, 6, { 0x8B,0x95,0x46,0x01,0x00,0x00 } },
		// The fired-weapon packet: ebp the unit, eax the packet; ecx gets the slot, and the
		// engine's `edx = index * 7` is made again for the code after it.
		{ "fired packet", 0x0049D364u, 16, { 0x33,0xC9,0x8A,0x48,0x23,0x8B,0xD1,0xC1,0xE2,0x03,0x2B,0xD1,0x8D,0x4C,0x95,0x04 },
			&OnPacketSlot, 2, { Reg(R_EBP), Reg(R_EAX) }, R_ECX, 7, { 0x0F,0xB6,0x50,0x23,0x6B,0xD2,0x07 } },
		// The three projectile launchers: `mov reg,[index*4 + 0x509678]`, the fire script's name.
		{ "launch 0x49C9C0 name", 0x0049CB86u, 7, { 0x8B,0x14,0x8D,0x78,0x96,0x50,0x00 },
			&OnFireName, 3, { Reg(R_EBP), Reg(R_EDI), Reg(R_ESI) }, R_EDX, 0, {} },
		{ "launch 0x49CC20 name", 0x0049CD41u, 7, { 0x8B,0x0C,0x85,0x78,0x96,0x50,0x00 },
			&OnFireName, 3, { Reg(R_EBP), Reg(R_EDI), Reg(R_ESI) }, R_ECX, 0, {} },
		{ "launch 0x49CDE0 name", 0x0049CF65u, 7, { 0x8B,0x14,0x8D,0x78,0x96,0x50,0x00 },
			&OnFireName, 3, { Reg(R_EBX), Reg(R_ESI), Reg(R_EDI) }, R_EDX, 0, {} },
		// A dropped weapon has no launcher and no fire script: its fire function and the fired-weapon
		// packet's reader make the projectile themselves. Right after each call of 0x49C740:
		// `mov ax,[edi+0x66]; mov [esi+0x3A],ebp` and `mov cx,[ebp+0x66]; mov [esi+0x3A],edi`.
		{ "drop 0x49DD60", 0x0049DDE5u, 7, { 0x66,0x8B,0x47,0x66,0x89,0x6E,0x3A },
			&OnLaunched, 3, { Reg(R_EDI), Reg(R_EBX), Reg(R_ESI) }, R_NONE, 7, { 0x66,0x8B,0x47,0x66,0x89,0x6E,0x3A } },
		{ "drop 0x49D270", 0x0049D501u, 7, { 0x66,0x8B,0x4D,0x66,0x89,0x7E,0x3A },
			&OnLaunched, 3, { Reg(R_EBP), Stack(0x10), Reg(R_ESI) }, R_NONE, 7, { 0x66,0x8B,0x4D,0x66,0x89,0x7E,0x3A } },
		// The four fire functions: `shr reg,2; and reg,3` on the slot's state, the slot's number.
		{ "fire 0x49D580 a", 0x0049D5B9u, 5, { 0xC0,0xE8,0x02,0x24,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EAX, 0, {} },
		{ "fire 0x49D580 b", 0x0049D63Bu, 5, { 0xC0,0xE8,0x02,0x24,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EAX, 0, {} },
		{ "fire 0x49D580 c", 0x0049D6A3u, 5, { 0xC0,0xE8,0x02,0x24,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EAX, 0, {} },
		{ "fire 0x49D580 d", 0x0049D7D9u, 8, { 0xC0,0xE8,0x02,0xC6,0x44,0x24,0x30,0x0D },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EAX, 5, { 0xC6,0x44,0x24,0x30,0x0D } },
		{ "fire 0x49D9C0 a", 0x0049D9D4u, 5, { 0xC0,0xE8,0x02,0x24,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EAX, 0, {} },
		{ "fire 0x49D9C0 b", 0x0049DAD5u, 12, { 0xC0,0xEA,0x02,0x8A,0x88,0x0A,0x01,0x00,0x00,0x80,0xE2,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EDX, 6, { 0x8A,0x88,0x0A,0x01,0x00,0x00 } },
		{ "fire 0x49DB70 a", 0x0049DB8Du, 5, { 0xC0,0xE8,0x02,0x24,0x03 },
			&SlotNumber, 2, { Reg(R_EBX), Reg(R_ESI) }, R_EAX, 0, {} },
		{ "fire 0x49DB70 b", 0x0049DC27u, 6, { 0xC0,0xE9,0x02,0x80,0xE1,0x03 },
			&SlotNumber, 2, { Reg(R_EBX), Reg(R_ESI) }, R_ECX, 0, {} },
		{ "fire 0x49DB70 c", 0x0049DCA4u, 18, { 0xC0,0xEA,0x02,0x89,0x4C,0x24,0x29,0x8A,0x88,0x0A,0x01,0x00,0x00,0x33,0xFF,0x80,0xE2,0x03 },
			&SlotNumber, 2, { Reg(R_EBX), Reg(R_ESI) }, R_EDX, 12, { 0x89,0x4C,0x24,0x29,0x8A,0x88,0x0A,0x01,0x00,0x00,0x33,0xFF } },
		{ "fire 0x49DD60 a", 0x0049DD78u, 5, { 0xC0,0xE8,0x02,0x24,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_EBX) }, R_EAX, 0, {} },
		{ "fire 0x49DD60 b", 0x0049DE73u, 6, { 0xC0,0xEA,0x02,0x80,0xE2,0x03 },
			&SlotNumber, 2, { Reg(R_EDI), Reg(R_EBX) }, R_EDX, 0, {} },
		// The target finder 0x40B7B0: the slot's weapon (edi the unit, eax the number), and the
		// type's bad-target mask (edx the type, ebx the number).
		{ "finder weapon", 0x0040B965u, 13, { 0x8D,0x0C,0xC5,0x00,0x00,0x00,0x00,0x2B,0xC8,0x8B,0x54,0x8F,0x10 },
			&OnSlotWeapon, 2, { Reg(R_EDI), Reg(R_EAX) }, R_EDX, 0, {} },
		{ "finder mask", 0x0040B9FDu, 7, { 0x8B,0x94,0x9A,0x31,0x02,0x00,0x00 },
			&OnBadMask, 2, { Reg(R_EDX), Reg(R_EBX) }, R_EDX, 0, {} },
		// The reach check 0x49AA80 and the can-engage check 0x49ABB0 use the slot's number once, for
		// its weapon: `mov ebx,[edx+ecx*4+0x10]` (edx the unit, eax the number, after the replaced
		// `mov eax,[esi+8]`), and `shl ecx,3; sub ecx,eax; mov edi,[esi+ecx*4+0x10]` (esi the unit,
		// eax the number). TADR's hooks further in (SurfaceFire, NotToAir) then see every slot.
		{ "reach weapon", 0x0049AAA5u, 7, { 0x8B,0x46,0x08,0x8B,0x5C,0x8A,0x10 },
			&OnSlotWeapon, 2, { Reg(R_EDX), Reg(R_EAX) }, R_EBX, 3, { 0x8B,0x46,0x08 } },
		{ "can-engage weapon", 0x0049ABC6u, 9, { 0xC1,0xE1,0x03,0x2B,0xC8,0x8B,0x7C,0x8E,0x10 },
			&OnSlotWeapon, 2, { Reg(R_ESI), Reg(R_EAX) }, R_EDI, 5, { 0xC1,0xE1,0x03,0x2B,0xC8 } },
		// The target's position 0x48A1E0: the slot (edi the unit, esi the number) into ebx, then
		// the replaced `cmp word [slot+2],dx` on it.
		{ "target position", 0x0048A1F6u, 14, { 0xC1,0xE0,0x03,0x2B,0xC6,0x66,0x39,0x54,0x87,0x06,0x8D,0x5C,0x87,0x04 },
			&OnSlot, 2, { Reg(R_EDI), Reg(R_ESI) }, R_EBX, 4, { 0x66,0x39,0x53,0x02 } },
		// The orders that take targets away, in the engine's own order: the replaced instructions,
		// the start of its loop over three slots, run after.
		{ "fire order", 0x00403135u, 5, { 0x33,0xF6,0x8D,0x7D,0x1F },
			&OnClearPicked, 1, { Reg(R_EBP) }, R_NONE, 5, { 0x33,0xF6,0x8D,0x7D,0x1F } },
		{ "stop order", 0x00401C2Eu, 5, { 0x8B,0x74,0x24,0x0C,0x56 },
			&OnClearAll, 1, { Stack(0x0C) }, R_NONE, 5, { 0x8B,0x74,0x24,0x0C,0x56 } },
		{ "paralysis", 0x00402D4Fu, 7, { 0x33,0xF6,0xBB,0x03,0x00,0x00,0x00 },
			&OnClearAll, 1, { Reg(R_EDI) }, R_NONE, 7, { 0x33,0xF6,0xBB,0x03,0x00,0x00,0x00 } },
		{ "orders' end", 0x0043B84Bu, 5, { 0xBB,0x03,0x00,0x00,0x00 },
			&OnClearAll, 1, { Stack(0x18) }, R_NONE, 5, { 0xBB,0x03,0x00,0x00,0x00 } },
		// The two guard orders (0x406300, and the aircraft's 0x40FBE0) give who struck the
		// guarded unit to slots 0 to 2 of a guard that may not leave its place: the start of each loop.
		{ "guard struck", 0x00406424u, 8, { 0x8D,0x4F,0x1F,0xC6,0x44,0x24,0x10,0x00 },
			&OnGuardStruck, 2, { Reg(R_EDI), Stack(0x18) }, R_NONE, 8, { 0x8D,0x4F,0x1F,0xC6,0x44,0x24,0x10,0x00 } },
		{ "air guard struck", 0x0040FDCAu, 8, { 0x8D,0x4E,0x1F,0xC6,0x44,0x24,0x1C,0x00 },
			&OnGuardStruck, 2, { Reg(R_ESI), Stack(0x24) }, R_NONE, 8, { 0x8D,0x4E,0x1F,0xC6,0x44,0x24,0x1C,0x00 } },
		// The attack-ground order 0x4038A0: `push 1; push ebx; push edi; call 0x48A0A0`.
		{ "ground order", 0x004039BEu, 9, { 0x6A,0x01,0x53,0x57,0xE8,0xD9,0x66,0x08,0x00 },
			&OnGroundOrder, 2, { Reg(R_EDI), Reg(R_EBX) }, R_NONE, 0, {} },
	};

	const Patch g_patches[] =
	{
		// The launchers read the slot's heading as [unit + index * 0x1C + 0x1A]; the slot itself
		// is in a register, so they read [slot + 0x16].
		{ "launch 0x49C9C0 heading", 0x0049CBAEu, 5, { 0x66,0x8B,0x74,0x8D,0x1A }, { 0x66,0x8B,0x77,0x16,0x90 } },
		{ "launch 0x49CC20 heading", 0x0049CD69u, 5, { 0x66,0x8B,0x74,0x95,0x1A }, { 0x66,0x8B,0x77,0x16,0x90 } },
		{ "launch 0x49CDE0 heading", 0x0049CF8Du, 5, { 0x66,0x8B,0x7C,0x8B,0x1A }, { 0x66,0x8B,0x7E,0x16,0x90 } },
		// The `and al,3` that followed "fire 0x49D580 d" would cut the number to two bits.
		{ "fire 0x49D580 d mask", 0x0049D7EBu, 2, { 0x24,0x03 }, { 0x90,0x90 } },
	};

	const size_t kHooks = sizeof(g_hooks) / sizeof(g_hooks[0]);
	const size_t kSplices = sizeof(g_splices) / sizeof(g_splices[0]);
	const size_t kPatches = sizeof(g_patches) / sizeof(g_patches[0]);
	const size_t kSites = kHooks + kSplices + kPatches;

	// ---- the installer ----------------------------------------------------------------------

	const DWORD kPoolBytes = 0x1000u;
	BYTE* g_pool;                               // the hooks' engine entries and the splices' stubs
	DWORD g_poolUsed;
	std::unique_ptr<SingleHook> g_written[kSites];
	BYTE g_bytes[kSites][18];                   // what each site was given; SingleHook keeps the pointer
	bool g_installed;

	struct Emitter
	{
		BYTE* at;
		void Byte(BYTE b) { *at++ = b; }
		void Bytes(const BYTE* b, size_t n) { std::memcpy(at, b, n); at += n; }
		void Dword(DWORD d) { std::memcpy(at, &d, 4); at += 4; }
		void Relative(BYTE opcode, DWORD target)
		{
			Byte(opcode);
			Dword(target - (reinterpret_cast<DWORD>(at) + 4));
		}
		void PushStack(int offset)              // push dword [esp + offset]
		{
			Byte(0xFF);
			if (offset < 0x80)
			{
				Byte(0x74); Byte(0x24); Byte(static_cast<BYTE>(offset));
			}
			else
			{
				Byte(0xB4); Byte(0x24); Dword(static_cast<DWORD>(offset));
			}
		}
	};

	// After `pushad; pushfd` the flags are at [esp], then edi, esi, ebp, esp, ebx, edx, ecx, eax.
	inline int SavedRegister(int r) { return 0x20 - 4 * r; }
	inline int SavedStack(int offset) { return 0x24 + offset; }

	BYTE* Take(DWORD bytes)
	{
		bytes = (bytes + 15u) & ~15u;
		if (g_poolUsed + bytes > kPoolBytes)
			return nullptr;
		BYTE* const p = g_pool + g_poolUsed;
		g_poolUsed += bytes;
		return p;
	}

	bool MakeEngineEntry(Hook& h)
	{
		BYTE* const entry = Take(h.length + 5u);
		if (!entry)
			return false;
		Emitter e = { entry };
		e.Bytes(h.stock, h.length);
		e.Relative(0xE9, h.at + h.length);
		*static_cast<void**>(h.engine) = entry;
		return true;
	}

	BYTE* MakeStub(const Splice& s)
	{
		BYTE* const stub = Take(64u + s.afterLength);
		if (!stub)
			return nullptr;
		Emitter e = { stub };
		e.Byte(0x60);                           // pushad
		e.Byte(0x9C);                           // pushfd
		for (int i = s.argc - 1, pushed = 0; i >= 0; --i, ++pushed)
		{
			const Argument& a = s.argv[i];
			e.PushStack((a.stack ? SavedStack(a.value) : SavedRegister(a.value)) + 4 * pushed);
		}
		e.Relative(0xE8, reinterpret_cast<DWORD>(s.function));
		if (s.argc)
		{
			e.Byte(0x83); e.Byte(0xC4); e.Byte(static_cast<BYTE>(4 * s.argc));   // add esp, 4 * argc
		}
		if (s.result != R_NONE)
		{
			e.Byte(0x89); e.Byte(0x44); e.Byte(0x24); e.Byte(static_cast<BYTE>(SavedRegister(s.result)));   // mov [esp+n],eax
		}
		e.Byte(0x9D);                           // popfd
		e.Byte(0x61);                           // popad
		e.Bytes(s.after, s.afterLength);
		e.Relative(0xE9, s.at + s.length);
		return stub;
	}

	void JumpBytes(BYTE* out, DWORD at, BYTE length, const void* target)
	{
		std::memset(out, 0x90, length);
		out[0] = 0xE9;
		const DWORD relative = reinterpret_cast<DWORD>(target) - (at + 5u);
		std::memcpy(out + 1, &relative, 4);
	}

	// Calls f(number, name, address, the stock bytes, their count) for each site this module writes, in
	// the order of g_bytes and g_written, until one answers false. Whether none did.
	template <class F> bool EverySite(F f)
	{
		size_t k = 0;
		for (const Hook& h : g_hooks)
			if (!f(k++, h.name, h.at, h.stock, h.length))
				return false;
		for (const Splice& s : g_splices)
			if (!f(k++, s.name, s.at, s.stock, s.length))
				return false;
		for (const Patch& p : g_patches)
			if (!f(k++, p.name, p.at, p.stock, p.length))
				return false;
		return true;
	}

	bool IsStock(const char* name, DWORD at, const BYTE* stock, BYTE length)
	{
		const BYTE* const have = reinterpret_cast<const BYTE*>(at);
		if (std::memcmp(have, stock, length) == 0)
			return true;
		char haveText[3 * 18 + 1] = "", stockText[3 * 18 + 1] = "";
		for (BYTE i = 0; i < length; ++i)
		{
			sprintf_s(haveText + 3 * i, 4, "%02X ", have[i]);
			sprintf_s(stockText + 3 * i, 4, "%02X ", stock[i]);
		}
		Log("not installed: 0x%08X (%s) holds %s, the stock exe %s", at, name, haveText, stockText);
		return false;
	}

	void Unwrite()
	{
		for (size_t i = kSites; i-- > 0;)
			if (g_written[i])
			{
				const LPVOID at = g_written[i]->m_AddrToHook;
				const DWORD length = g_written[i]->m_LenToModify_Dw;
				g_written[i].reset();           // SingleHook puts the engine's bytes back
				FlushInstructionCache(GetCurrentProcess(), at, length);
			}
	}

	bool Write(size_t index, const char* name, DWORD at, BYTE length)
	{
		g_written[index] = std::make_unique<SingleHook>(at, length, INLINE_UNPROTECTEVINMENT, g_bytes[index]);
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at), length);
		if (std::memcmp(reinterpret_cast<const void*>(at), g_bytes[index], length) == 0)
			return true;
		Log("not installed: 0x%08X (%s) did not read back", at, name);
		return false;
	}

	void FreeTables()
	{
		for (TypeRecord* volatile& page : g_typePages)
		{
			std::free(page);
			page = nullptr;
		}
		for (UnitWeaponSlot* volatile& page : g_unitPages)
		{
			std::free(page);
			page = nullptr;
		}
	}

	// Places this module writes nothing to, but whose code its C stands in for or calls from a
	// return address of its own. Anything there but the engine's bytes is another DLL's patch that
	// the C would drop or mislead, so the module then stays out. The recorder's source has such
	// plugins (ScriptCallsExtend.pas in the aim loop, WeaponAimNTrajectory.pas in the lob solver
	// and at the interceptor's search, WeaponsExpand.pas at the slot setup's three calls); the
	// recorder DLLs TADR ships hold none of them.
	struct Watched
	{
		const char* name;
		DWORD       at;
		BYTE        length;
		BYTE        stock[5];
	};
	const Watched g_watched[] =
	{
		{ "the lob solver 0x49A890",            0x0049AA50u, 3, { 0xF6,0xC4,0x41 } },
		{ "the aim loop, the turret's script",  0x0049E21Eu, 5, { 0x8B,0x8D,0x11,0x01,0x00 } },
		{ "the aim loop, the script's start",   0x0049E2E8u, 5, { 0x6A,0x00,0x81,0xE1,0xFF } },
		{ "the aim loop, the plain aim script", 0x0049E35Du, 5, { 0x6A,0x00,0xC1,0xE8,0x02 } },
		{ "the aim loop, the reload",           0x0049E4ECu, 5, { 0x03,0xD0,0x66,0x89,0x56 } },
		{ "the interceptor's search, its call", 0x0049DC2Fu, 5, { 0xE8,0xEC,0xF4,0xFF,0xFF } },
		{ "the slot setup's call 0x485F04",     0x00485F04u, 5, { 0xE8,0x67,0x81,0x01,0x00 } },
		{ "the slot setup's call 0x4860AC",     0x004860ACu, 5, { 0xE8,0xBF,0x7F,0x01,0x00 } },
		{ "the slot setup's call 0x4862C4",     0x004862C4u, 5, { 0xE8,0xA7,0x7D,0x01,0x00 } },
	};

	// Whether another DLL has patched one of our sites, or code our C stands in for or calls,
	// since Install(). Logs the first it finds.
	bool OthersPatchedAt(const char* name, DWORD at, const BYTE* expected, BYTE length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(at), expected, length) == 0)
			return false;
		Log("another DLL has patched 0x%08X (%s): every unit keeps three weapons", at, name);
		return true;
	}

	bool OthersPatched()
	{
		if (!EverySite([](size_t k, const char* name, DWORD at, const BYTE*, BYTE length) { return !OthersPatchedAt(name, at, g_bytes[k], length); }))
			return true;
		for (const Watched& w : g_watched)
			if (OthersPatchedAt(w.name, w.at, w.stock, w.length))
				return true;
		return false;
	}
}

namespace ExtraWeapons
{
	void Install()
	{
		if (g_installed)
			return;

		// 1. Every site as the stock exe has it, before anything is made or written.
		if (!EverySite([](size_t, const char* name, DWORD at, const BYTE* stock, BYTE length) { return IsStock(name, at, stock, length); }))
			return;
		for (const Watched& w : g_watched)
			if (!IsStock(w.name, w.at, w.stock, w.length))
				return;

		// The retaliation function's second block: one of the two forms Retaliate() knows.
		if (std::memcmp(kRetaliateFlee, kFlees, sizeof(kFlees)) != 0 && std::memcmp(kRetaliateFlee, kNoFlee, sizeof(kNoFlee)) != 0)
		{
			Log("not installed: 0x00406FB4 (retaliation) holds %02X %02X %02X, neither form of its second block",
				kRetaliateFlee[0], kRetaliateFlee[1], kRetaliateFlee[2]);
			return;
		}
		// Two engine functions that take a slot's number are TADR's already, and serve any slot
		// there (g_watched has the search's call site, which the recorder's source can retarget):
		// the interceptor's search (TABugFix.cpp, a jump at 0x49D120) and the weapon scan
		// (TargetCandidates.cpp, which calls AfterScan()). Without either, a weapon past the
		// third would read past the unit, or never pick a target.
		if (*reinterpret_cast<const BYTE*>(0x0049D120u) != 0xE9u)
		{
			Log("not installed: TADR's interceptor search is not at 0x0049D120");
			return;
		}
		if (TargetCandidates::ScanKind() == 0)
		{
			Log("not installed: TADR does not stand at the weapon scan's calls (TargetCandidates)");
			return;
		}
		// And the hook that sends the shots of the weapons past the third in a message of their own:
		// without it they would leave as the engine's packet, which another game would read past the unit.
		if (!WeaponFiredExt::Installed())
		{
			Log("not installed: TADR does not stand at the sending of a message (WeaponFiredExt)");
			return;
		}

		// 2. Every engine entry and stub.
		g_pool = static_cast<BYTE*>(VirtualAlloc(nullptr, kPoolBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		if (!g_pool)
		{
			Log("not installed: no memory for the stubs");
			return;
		}
		g_poolUsed = 0;
		MakeNames();
		size_t k = 0;
		bool made = true;
		for (Hook& h : g_hooks)
		{
			made = made && MakeEngineEntry(h);
			JumpBytes(g_bytes[k++], h.at, h.length, h.ours);
		}
		for (const Splice& s : g_splices)
		{
			BYTE* const stub = made ? MakeStub(s) : nullptr;
			made = made && stub;
			if (stub)
				JumpBytes(g_bytes[k], s.at, s.length, stub);
			++k;
		}
		for (const Patch& p : g_patches)
			std::memcpy(g_bytes[k++], p.ours, p.length);
		DWORD old;
		if (!made || !VirtualProtect(g_pool, kPoolBytes, PAGE_EXECUTE_READ, &old))
		{
			Log("not installed: the stubs could not be made");
			VirtualFree(g_pool, 0, MEM_RELEASE);
			g_pool = nullptr;
			return;
		}
		FlushInstructionCache(GetCurrentProcess(), g_pool, kPoolBytes);

		// 3. Every site written, or none left written.
		if (!EverySite([](size_t i, const char* name, DWORD at, const BYTE*, BYTE length) { return Write(i, name, at, length); }))
		{
			Unwrite();
			VirtualFree(g_pool, 0, MEM_RELEASE);
			g_pool = nullptr;
			return;
		}
		g_installed = true;
		Log("installed: up to %d weapons a unit (%u hooks, %u splices, %u patches; the %s weapon scan)",
			kCap, static_cast<unsigned>(kHooks), static_cast<unsigned>(kSplices), static_cast<unsigned>(kPatches),
			TargetCandidates::ScanKind() == 2 ? "targetlocking" : "stock");
	}

	void Shutdown()
	{
		if (!g_installed)
			return;
		Unwrite();
		g_installed = false;
		InterlockedExchange(&g_anyExtended, 0);
		VirtualFree(g_pool, 0, MEM_RELEASE);
		g_pool = nullptr;
		FreeTables();
	}

	void* ScanCursor(void* scanner)
	{
		return At<void*>(scanner, kScanCursor);
	}

	void AfterScan(void* scanner, void* cursorBefore, int commandFireToo, int scanKind)
	{
		if (g_installed && g_anyExtended)
			AfterScanOf(scanner, static_cast<UnitStruct*>(cursorBefore), commandFireToo, scanKind == 2);
	}

	int Count(const UnitStruct* unit)
	{
		// A record with no type is an empty one.
		return g_installed && unit && unit->UnitID != 0 && DefOf(unit) ? CountOf(unit) : 3;
	}

	UnitWeaponSlot* Slot(UnitStruct* unit, int index)
	{
		if (!unit || index < 0 || index >= Count(unit))
			return nullptr;
		if (index < 3)
			return OwnSlot(unit, index);
		UnitWeaponSlot* const row = SideRow(unit, false);
		return row ? row + (index - 3) : nullptr;
	}

#ifdef TADR_DEBUG_PIPE
	namespace
	{
		void Name(std::string& out, const char* text, size_t most)
		{
			out += '"';
			for (size_t i = 0; i < most && text[i]; ++i)
			{
				const unsigned char c = static_cast<unsigned char>(text[i]);
				out += c >= 0x20 && c < 0x7F && c != '"' && c != '\\' ? static_cast<char>(c) : '?';
			}
			out += '"';
		}

		void DescribeUnit(std::string& out, UnitStruct* unit)
		{
			const UnitDefStruct* const def = DefOf(unit);
			const int count = Count(unit);
			jp(&out, "{\"index\":%d,\"type\":", unit->UnitInGameIndex);
			Name(out, def->UnitName, 32);
			jp(&out, ",\"owner\":%d,\"count\":%d,\"health\":%d", unit->cOwnerID, count, unit->Health);
			unsigned threads = 0, busy = 0;
			if (ScriptOf(unit))
				threads = CobInterpreter::Threads(ScriptOf(unit), &busy);
			jp(&out, ",\"threads\":%u,\"busy\":%u", threads, busy);
			jp(&out, ",\"checksum\":\"0x%08X\",\"slots\":[", def->CRC_weapons);
			for (int i = 0; i < count; ++i)
			{
				const UnitWeaponSlot* const s = Slot(unit, i);
				if (!s)
					break;
				jp(&out, "%s{\"i\":%d,\"state\":%u,\"weapon\":", i ? "," : "", i, s->Flags);
				if (s->Weapon && s->Weapon->ID)
					Name(out, s->Weapon->WeaponName, 32);
				else
					out += "null";
				jp(&out, ",\"target\":%u,\"spot\":%u,\"reload\":%u", s->Target, s->TargetSpot, s->Reload);
				jp(&out, ",\"heading\":%d,\"pitch\":%d,\"stock\":%u", static_cast<short>(s->AimHeading), static_cast<short>(s->AimPitch), s->Stockpile);
				jp(&out, ",\"aimed\":%d}", s->AimComplete);
			}
			out += "]}";
		}
	}

	bool PatchAsAnotherDll()
	{
		BYTE* const at = reinterpret_cast<BYTE*>(0x0049E4ECu);      // add edx,eax: 03 D0, or 01 C2
		DWORD old;
		if (at[0] != 0x03 || at[1] != 0xD0 || !VirtualProtect(at, 2, PAGE_EXECUTE_READWRITE, &old))
			return false;
		at[0] = 0x01;
		at[1] = 0xC2;
		VirtualProtect(at, 2, old, &old);
		FlushInstructionCache(GetCurrentProcess(), at, 2);
		return true;
	}

	std::string Describe(const std::string& which)
	{
		std::string out;
		TAdynmemStruct* const main = Main();
		jp(&out, "{\"installed\":%s,\"cap\":%d,\"tick\":%d,\"extended\":%s,\"counters\":{", g_installed ? "true" : "false", kCap,
			main ? main->GameTime : 0, g_anyExtended ? "true" : "false");
		for (int i = 0; i < C_COUNT; ++i)
			jp(&out, "%s\"%s\":%u", i ? "," : "", kCounterNames[i], g_counters[i]);
		out += "},\"fired\":[";
		for (int i = 0; i < kCap; ++i)
			jp(&out, "%s%u", i ? "," : "", g_fired[i]);
		unsigned sent = 0, dropped = 0, received = 0, refused = 0, stones = 0;
		WeaponFiredExt::ExtraShots(&sent, &dropped, &received, &refused, &stones);
		jp(&out, "],\"messages\":{\"sent\":%u,\"dropped\":%u,\"received\":%u,\"refused\":%u,\"stones\":%u},\"units\":[", sent, dropped, received, refused, stones);

		bool all = false;
		int wanted[64];
		size_t wantedCount = 0;
		std::istringstream words(which);
		for (std::string word; words >> word;)
		{
			if (word == "all")
				all = true;
			else if (wantedCount < 64)
				wanted[wantedCount++] = std::atoi(word.c_str());
		}
		UnitStruct* const first = main ? main->BeginUnitsArray_p : nullptr;
		UnitStruct* const end = main ? main->EndOfUnitsArray_p : nullptr;
		bool any = false;
		if (first && end > first && (all || wantedCount))
			for (UnitStruct* unit = first + 1; unit <= end; ++unit)    // the last one is a unit too
			{
				const DWORD state = unit->UnitSelected;
				if (!(state & UnitAlive_State) || (state & UnitDying_State) || !DefOf(unit))
					continue;
				bool want = all;
				for (size_t k = 0; k < wantedCount && !want; ++k)
					want = wanted[k] == unit->UnitInGameIndex;
				if (!want)
					continue;
				if (any)
					out += ',';
				any = true;
				DescribeUnit(out, unit);
			}
		out += "],\"shots\":[";
		any = false;
		// The shots in flight of units with more than three weapons: the piece a burst goes on from,
		// and how high above its unit the shot began, which is where the muzzle was.
		const int shots = main && main->Projectiles ? max(main->NumProjectiles, 0) : 0;
		for (int i = 0; i < shots; ++i)
		{
			ProjectileStruct* const shot = main->Projectiles + i;
			UnitStruct* const unit = shot->AttackerUnitPtr;
			if (shot->Inactive.Inactive || !shot->Weapon || !first || unit <= first || unit > end || Count(unit) <= 3)
				continue;
			jp(&out, "%s{\"unit\":%d,\"weapon\":", any ? "," : "", unit->UnitInGameIndex);
			any = true;
			Name(out, shot->Weapon->WeaponName, 32);
			jp(&out, ",\"piece\":%d,\"up\":%d}", shot->MuzzlePiece, (shot->ZPosStart - *reinterpret_cast<const int*>(&unit->ZPos__)) >> 16);
		}
		out += "]}";
		return out;
	}
#endif
}

#endif
