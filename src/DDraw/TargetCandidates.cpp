#include "config.h"

// A developer's check build, asked for on the compiler's command line (/DTDRAW_TARGET_CANDIDATES_VERIFY=1).
// Not a config switch: no config_*.h names it.
#ifndef TDRAW_TARGET_CANDIDATES_VERIFY
#define TDRAW_TARGET_CANDIDATES_VERIFY 0
#endif

#if FAST_SIMULATION_ENABLE

#include "TargetCandidates.h"

#include <cstring>
#include <emmintrin.h>
#include <intrin.h>
#include <memory>
#include <new>

#include "FunctionPatch.h"
#include "ExtraWeapons.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"

#if TDRAW_TARGET_CANDIDATES_VERIFY
#include "tafunctions.h"
#endif

namespace
{
	const DWORD kFunctionAddr = 0x0040AD80u;

	// The whole function, 0x40AD80 through `ret 0x14` at 0x40B0BF, as the stock TotalA.exe has it.
	const BYTE kFunctionBytes[] = {
		0x83, 0xEC, 0x18, 0x8B, 0x44, 0x24, 0x24, 0x53, 0x0F, 0xAF, 0xC0, 0x89, 0x44, 0x24, 0x04, 0x8B,
		0x44, 0x24, 0x20, 0x55, 0x56, 0x8B, 0x0C, 0x85, 0xC0, 0x19, 0x51, 0x00, 0x8B, 0x41, 0x09, 0x8B,
		0x74, 0x24, 0x38, 0x83, 0xC1, 0x05, 0x57, 0x89, 0x4C, 0x24, 0x14, 0x8B, 0x51, 0x08, 0x89, 0x44,
		0x24, 0x34, 0x3B, 0xC2, 0x0F, 0x84, 0xAD, 0x00, 0x00, 0x00, 0x8B, 0x38, 0x8B, 0x5C, 0x24, 0x30,
		0x89, 0x7C, 0x24, 0x3C, 0x8B, 0x4B, 0x08, 0x8B, 0x47, 0x72, 0x8B, 0x6F, 0x6A, 0x2B, 0xC8, 0x8B,
		0x03, 0x2B, 0xC5, 0x99, 0x8B, 0xE8, 0x8B, 0xC1, 0x89, 0x54, 0x24, 0x24, 0x99, 0x89, 0x44, 0x24,
		0x18, 0x8B, 0x44, 0x24, 0x24, 0x50, 0x55, 0x50, 0x55, 0x89, 0x54, 0x24, 0x2C, 0xE8, 0x0E, 0x96,
		0x0D, 0x00, 0xB9, 0x20, 0x00, 0x00, 0x00, 0xE8, 0xD4, 0x95, 0x0D, 0x00, 0x8B, 0x4C, 0x24, 0x1C,
		0x8B, 0xE8, 0x8B, 0x44, 0x24, 0x18, 0x51, 0x50, 0x51, 0x50, 0xE8, 0xF1, 0x95, 0x0D, 0x00, 0xB9,
		0x20, 0x00, 0x00, 0x00, 0xE8, 0xB7, 0x95, 0x0D, 0x00, 0x03, 0xE8, 0x8B, 0x44, 0x24, 0x10, 0x3B,
		0xE8, 0x7F, 0x28, 0x8B, 0xBF, 0x10, 0x01, 0x00, 0x00, 0xF7, 0xC7, 0x00, 0x00, 0x00, 0x10, 0x74,
		0x1A, 0xF7, 0xC7, 0x00, 0x40, 0x00, 0x00, 0x75, 0x12, 0x8B, 0x56, 0x08, 0x8D, 0x4C, 0x24, 0x3C,
		0x51, 0x6A, 0x01, 0x52, 0x8B, 0xCE, 0xE8, 0xE5, 0xE0, 0xFF, 0xFF, 0x8B, 0x4C, 0x24, 0x14, 0x8B,
		0x44, 0x24, 0x34, 0x83, 0xC0, 0x04, 0x8B, 0x51, 0x08, 0x89, 0x44, 0x24, 0x34, 0x3B, 0xC2, 0x0F,
		0x85, 0x55, 0xFF, 0xFF, 0xFF, 0xEB, 0x04, 0x8B, 0x5C, 0x24, 0x30, 0x8B, 0x54, 0x24, 0x2C, 0x8B,
		0x3C, 0x95, 0xC0, 0x19, 0x51, 0x00, 0x89, 0x7C, 0x24, 0x14, 0x8B, 0x47, 0x79, 0x85, 0xC0, 0x0F,
		0x84, 0x33, 0x02, 0x00, 0x00, 0x8B, 0x4E, 0x04, 0x85, 0xC9, 0x75, 0x04, 0x33, 0xC0, 0xEB, 0x08,
		0x8B, 0x46, 0x08, 0x2B, 0xC1, 0xC1, 0xF8, 0x02, 0x33, 0xC9, 0x85, 0xC0, 0x0F, 0x94, 0xC1, 0x84,
		0xC9, 0x0F, 0x84, 0x11, 0x02, 0x00, 0x00, 0x8B, 0x47, 0x19, 0x8B, 0x4F, 0x1D, 0x3B, 0xC1, 0x89,
		0x44, 0x24, 0x34, 0x0F, 0x84, 0xFF, 0x01, 0x00, 0x00, 0xEB, 0x08, 0x8B, 0x44, 0x24, 0x34, 0x8B,
		0x5C, 0x24, 0x30, 0x8B, 0x38, 0x8B, 0x03, 0x8B, 0x4B, 0x08, 0x89, 0x7C, 0x24, 0x2C, 0x8B, 0x57,
		0x6A, 0x8B, 0x6F, 0x72, 0x2B, 0xC2, 0x2B, 0xCD, 0x99, 0x8B, 0xD8, 0x8B, 0xEA, 0x8B, 0xC1, 0x55,
		0x99, 0x53, 0x55, 0x53, 0x89, 0x44, 0x24, 0x30, 0x89, 0x54, 0x24, 0x34, 0xE8, 0x0F, 0x95, 0x0D,
		0x00, 0xB9, 0x20, 0x00, 0x00, 0x00, 0xE8, 0xD5, 0x94, 0x0D, 0x00, 0x8B, 0x4C, 0x24, 0x24, 0x8B,
		0xD8, 0x8B, 0x44, 0x24, 0x20, 0x51, 0x50, 0x51, 0x50, 0xE8, 0xF2, 0x94, 0x0D, 0x00, 0xB9, 0x20,
		0x00, 0x00, 0x00, 0xE8, 0xB8, 0x94, 0x0D, 0x00, 0x03, 0xD8, 0x8B, 0x44, 0x24, 0x10, 0x3B, 0xD8,
		0x0F, 0x8F, 0x78, 0x01, 0x00, 0x00, 0x8B, 0xBF, 0x10, 0x01, 0x00, 0x00, 0xF7, 0xC7, 0x00, 0x00,
		0x00, 0x10, 0x0F, 0x84, 0x66, 0x01, 0x00, 0x00, 0xF7, 0xC7, 0x00, 0x40, 0x00, 0x00, 0x0F, 0x85,
		0x5A, 0x01, 0x00, 0x00, 0x8B, 0x46, 0x08, 0x8B, 0x56, 0x0C, 0x2B, 0xD0, 0x8B, 0xF8, 0xC1, 0xFA,
		0x02, 0x83, 0xFA, 0x01, 0x0F, 0x83, 0xB2, 0x00, 0x00, 0x00, 0x8B, 0x56, 0x04, 0x85, 0xD2, 0x75,
		0x04, 0x33, 0xC9, 0xEB, 0x07, 0x8B, 0xC8, 0x2B, 0xCA, 0xC1, 0xF9, 0x02, 0x83, 0xF9, 0x01, 0x76,
		0x11, 0x85, 0xD2, 0x75, 0x04, 0x33, 0xC9, 0xEB, 0x0E, 0x8B, 0xC8, 0x2B, 0xCA, 0xC1, 0xF9, 0x02,
		0xEB, 0x05, 0xB9, 0x01, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x75, 0x04, 0x33, 0xC0, 0xEB, 0x05, 0x2B,
		0xC2, 0xC1, 0xF8, 0x02, 0x03, 0xC1, 0x85, 0xC0, 0x89, 0x44, 0x24, 0x3C, 0x7D, 0x02, 0x33, 0xC0,
		0xC1, 0xE0, 0x02, 0x50, 0xE8, 0x67, 0x9F, 0x0A, 0x00, 0x8B, 0x4E, 0x04, 0x83, 0xC4, 0x04, 0x8B,
		0xD8, 0x53, 0x57, 0x51, 0x8B, 0xCE, 0xE8, 0x55, 0xBC, 0xFF, 0xFF, 0x8D, 0x54, 0x24, 0x2C, 0x8B,
		0xE8, 0x52, 0x6A, 0x01, 0x55, 0x8B, 0xCE, 0xE8, 0x74, 0xBC, 0xFF, 0xFF, 0x8B, 0x46, 0x08, 0x83,
		0xC5, 0x04, 0x55, 0x50, 0x57, 0x8B, 0xCE, 0xE8, 0x34, 0xBC, 0xFF, 0xFF, 0x8B, 0x46, 0x04, 0x50,
		0x89, 0x44, 0x24, 0x1C, 0xE8, 0x37, 0x9F, 0x0A, 0x00, 0x8B, 0x4C, 0x24, 0x40, 0x83, 0xC4, 0x04,
		0x8D, 0x14, 0x8B, 0x8B, 0xCE, 0x89, 0x56, 0x0C, 0xE8, 0x63, 0x15, 0x00, 0x00, 0x8D, 0x44, 0x83,
		0x04, 0x89, 0x5E, 0x04, 0x89, 0x46, 0x08, 0xE9, 0x92, 0x00, 0x00, 0x00, 0x8B, 0xC8, 0x2B, 0xCF,
		0xC1, 0xF9, 0x02, 0x83, 0xF9, 0x01, 0x73, 0x42, 0x8D, 0x4F, 0x04, 0x51, 0x50, 0x57, 0x8B, 0xCE,
		0xE8, 0xEB, 0xBB, 0xFF, 0xFF, 0x8B, 0x46, 0x08, 0x8D, 0x54, 0x24, 0x2C, 0x8B, 0xC8, 0x52, 0x2B,
		0xCF, 0xBA, 0x01, 0x00, 0x00, 0x00, 0xC1, 0xF9, 0x02, 0x2B, 0xD1, 0x8B, 0xCE, 0x52, 0x50, 0xE8,
		0xFC, 0xBB, 0xFF, 0xFF, 0x8B, 0x46, 0x08, 0x3B, 0xF8, 0x74, 0x4F, 0x8B, 0x4C, 0x24, 0x2C, 0x89,
		0x0F, 0x83, 0xC7, 0x04, 0x3B, 0xF8, 0x75, 0xF3, 0xEB, 0x40, 0x8D, 0x48, 0xFC, 0x50, 0x50, 0x89,
		0x4C, 0x24, 0x44, 0x51, 0x8B, 0xCE, 0xE8, 0xA5, 0xBB, 0xFF, 0xFF, 0x8B, 0x4E, 0x08, 0x8D, 0x41,
		0xFC, 0x3B, 0xF8, 0x74, 0x0F, 0x8B, 0x50, 0xFC, 0x83, 0xE8, 0x04, 0x83, 0xE9, 0x04, 0x3B, 0xC7,
		0x89, 0x11, 0x75, 0xF1, 0x8D, 0x4F, 0x04, 0x8B, 0xC7, 0x3B, 0xF9, 0x74, 0x0D, 0x8B, 0x54, 0x24,
		0x2C, 0x89, 0x10, 0x83, 0xC0, 0x04, 0x3B, 0xC1, 0x75, 0xF3, 0x83, 0x46, 0x08, 0x04, 0x8B, 0x4C,
		0x24, 0x14, 0x8B, 0x44, 0x24, 0x34, 0x83, 0xC0, 0x04, 0x8B, 0x51, 0x1D, 0x89, 0x44, 0x24, 0x34,
		0x3B, 0xC2, 0x0F, 0x85, 0x03, 0xFE, 0xFF, 0xFF, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x18, 0xC2,
		0x14, 0x00,
	};

	const DWORD kAnyAddr       = 0x0040B0D0u;
	const DWORD kRadarPassAddr = 0x00467440u;   // DrawOtherPlayer_MAPPEDMEM, 0-arg
	const DWORD kRadarCallSite = 0x0046556Du;   // sole simulation call to 0x467440, in 0x464F80
	const DWORD kCloakPassAddr = 0x00467672u;   // cloak loop (4th of 5 loops) inside 0x467440 calling 0x40B0D0
	const DWORD kCloakCallRet  = 0x004676CDu;   // return address of `call 0x40B0D0` at 0x4676C8 inside that loop

	// The whole boolean proximity check, 0x40B0D0 through `ret 0x0C` at 0x40B1B2 (229 bytes),
	// as the stock TotalA.exe has it.
	const BYTE kAnyBytes[] = {
		0x83, 0xEC, 0x10, 0x8B, 0x44, 0x24, 0x1C, 0x53, 0x0F, 0xAF, 0xC0, 0x89, 0x44, 0x24, 0x04, 0x8B,
		0x44, 0x24, 0x18, 0x55, 0x56, 0x8B, 0x0C, 0x85, 0xC0, 0x19, 0x51, 0x00, 0x8B, 0x41, 0x09, 0x83,
		0xC1, 0x05, 0x57, 0x89, 0x44, 0x24, 0x2C, 0x8B, 0x49, 0x08, 0x3B, 0xC1, 0x89, 0x4C, 0x24, 0x14,
		0x0F, 0x84, 0xA3, 0x00, 0x00, 0x00, 0x8B, 0x4C, 0x24, 0x28, 0x8B, 0x51, 0x08, 0x8B, 0x09, 0x89,
		0x54, 0x24, 0x24, 0x89, 0x4C, 0x24, 0x28, 0x8B, 0x30, 0x8B, 0x44, 0x24, 0x28, 0x8B, 0x4C, 0x24,
		0x24, 0x8B, 0x7E, 0x6A, 0x8B, 0x5E, 0x72, 0x2B, 0xC7, 0x2B, 0xCB, 0x99, 0x8B, 0xF8, 0x8B, 0xDA,
		0x8B, 0xC1, 0x53, 0x99, 0x57, 0x53, 0x57, 0x8B, 0xE8, 0x89, 0x54, 0x24, 0x2C, 0xE8, 0xBE, 0x92,
		0x0D, 0x00, 0xB9, 0x20, 0x00, 0x00, 0x00, 0xE8, 0x84, 0x92, 0x0D, 0x00, 0x8B, 0xF8, 0x8B, 0x44,
		0x24, 0x1C, 0x50, 0x55, 0x50, 0x55, 0xE8, 0xA5, 0x92, 0x0D, 0x00, 0xB9, 0x20, 0x00, 0x00, 0x00,
		0xE8, 0x6B, 0x92, 0x0D, 0x00, 0x03, 0xF8, 0x8B, 0x44, 0x24, 0x10, 0x3B, 0xF8, 0x7F, 0x16, 0x8B,
		0xB6, 0x10, 0x01, 0x00, 0x00, 0xF7, 0xC6, 0x00, 0x00, 0x00, 0x10, 0x74, 0x08, 0xF7, 0xC6, 0x00,
		0x40, 0x00, 0x00, 0x74, 0x18, 0x8B, 0x44, 0x24, 0x2C, 0x8B, 0x4C, 0x24, 0x14, 0x83, 0xC0, 0x04,
		0x3B, 0xC1, 0x89, 0x44, 0x24, 0x2C, 0x74, 0x11, 0xE9, 0x7A, 0xFF, 0xFF, 0xFF, 0xB0, 0x01, 0x5F,
		0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x10, 0xC2, 0x0C, 0x00, 0x5F, 0x5E, 0x5D, 0x32, 0xC0, 0x5B, 0x83,
		0xC4, 0x10, 0xC2, 0x0C, 0x00,
	};

	// Cloak loop (4th of 5 unit loops) of DrawOtherPlayer_MAPPEDMEM (0x467672..0x4676FE, 141 bytes):
	// walks all units, tests cloakable units via 0x40B0D0 (at 0x4676C8, returning to 0x4676CD), and
	// writes only the tested unit's +0xB0 timer and +0x110 |= 0x1000 flag. Calls nothing else and
	// never writes unit positions or player seen vectors.
	const BYTE kCloakPassBytes[] = {
		0x8B, 0x7C, 0x24, 0x14, 0x8B, 0xC1, 0x3B, 0xF8, 0x0F, 0x87, 0xAF, 0x01, 0x00, 0x00, 0x8D, 0xB7,
		0x92, 0x00, 0x00, 0x00, 0xBB, 0x00, 0x20, 0x00, 0x00, 0xBF, 0x00, 0x10, 0x00, 0x00, 0xF7, 0x46,
		0x7E, 0x00, 0x00, 0x00, 0x10, 0x74, 0x52, 0x8B, 0x46, 0x04, 0x83, 0x38, 0x00, 0x74, 0x4A, 0x8A,
		0x40, 0x73, 0x3C, 0x01, 0x74, 0x04, 0x3C, 0x02, 0x75, 0x3F, 0x8B, 0x06, 0x85, 0x98, 0x45, 0x02,
		0x00, 0x00, 0x74, 0x35, 0x0F, 0xBF, 0x88, 0x08, 0x02, 0x00, 0x00, 0x33, 0xC0, 0x8D, 0x56, 0xD8,
		0x8A, 0x46, 0x6D, 0x51, 0x52, 0x50, 0xE8, 0x03, 0x3A, 0xFA, 0xFF, 0x84, 0xC0, 0x74, 0x1A, 0x8B,
		0x0D, 0xE8, 0x1D, 0x51, 0x00, 0x8B, 0x91, 0x47, 0x8A, 0x03, 0x00, 0x83, 0xC2, 0x5A, 0x89, 0x56,
		0x1E, 0x8B, 0x46, 0x7E, 0x0B, 0xC7, 0x89, 0x46, 0x7E, 0x8B, 0x4C, 0x24, 0x10, 0x81, 0xC6, 0x18,
		0x01, 0x00, 0x00, 0x8D, 0x86, 0x6E, 0xFF, 0xFF, 0xFF, 0x3B, 0xC1, 0x76, 0x91,
	};

	const DWORD kPlayerRecordTable = 0x005119C0u;  // one record pointer a player, PLAYERNUM of them
	const DWORD kVectorInsert      = 0x00408F30u;  // thiscall(vec, at, count, const value*), `ret 0xC`

	const unsigned kSeenBegin   = 0x09;   // begin pointer of the seen vector at +0x05; end follows
	const unsigned kRadarBegin  = 0x19;   // begin pointer of the radar vector at +0x15; end follows
	const unsigned kRadarWalked = 0x79;   // non-zero: walk the radar vector when nothing was seen

	const DWORD kAlive = 0x10000000u;
	const DWORD kDying = 0x00004000u;

	// The engine's vector of unit pointers, as `out` points at it.
	struct UnitVector
	{
		DWORD        unused;
		UnitStruct** begin;
		UnitStruct** end;
		UnitStruct** capacity;
	};

	typedef void (__thiscall *VectorInsertFn)(UnitVector*, UnitStruct**, unsigned, UnitStruct* const*);
	typedef void (__cdecl    *RadarPassFn)();

	FunctionPatch g_patch("[TargetCandidates]", kFunctionAddr, kFunctionBytes, sizeof(kFunctionBytes));
	FunctionPatch g_anyPatch("[TargetCandidates]", kAnyAddr, kAnyBytes, sizeof(kAnyBytes));

	__forceinline bool IsEmpty(const UnitVector* v)
	{
		return !v->begin || v->end == v->begin;
	}

	// One unit at the end of `out`. With room left, 0x408F30 (at == end, count 1) only stores the
	// value and steps `end`, so that is done here; a full or unallocated vector goes to the engine,
	// which grows it exactly as the engine's own appends do. That holds for a well-formed vector,
	// which every caller passes: each zeroes its own before the call.
	__forceinline void Append(UnitVector* out, UnitStruct* unit)
	{
		if (out->end != out->capacity)
			*out->end++ = unit;
		else
			reinterpret_cast<VectorInsertFn>(kVectorInsert)(out, out->end, 1, &unit);
	}

	// One unit tested as the engine tests it in both 0x40AD80 and 0x40B0D0.
	__forceinline bool InRange(const UnitStruct* unit, const int* point, int radiusSquared)
	{
		const int dx = static_cast<int>(static_cast<DWORD>(point[0]) - *reinterpret_cast<const DWORD*>(&unit->XPos__));
		const int dz = static_cast<int>(static_cast<DWORD>(point[2]) - *reinterpret_cast<const DWORD*>(&unit->YPos__));
		const int distanceSquared = static_cast<int>(
			static_cast<DWORD>(__emul(dx, dx) >> 32) + static_cast<DWORD>(__emul(dz, dz) >> 32));
		if (distanceSquared > radiusSquared)
			return false;
		const DWORD state = unit->UnitSelected;
		return (state & kAlive) && !(state & kDying);
	}

	// One unit tested as the engine tests it, and appended when it passes.
	__forceinline void Try(UnitStruct* unit, const int* point, int radiusSquared, UnitVector* out)
	{
		if (InRange(unit, point, radiusSquared))
			Append(out, unit);
	}

	// Each unit in the vector whose begin is at record+beginOffset, its end read on every turn as
	// the engine's loop reads it.
	__forceinline void Walk(const char* record, unsigned beginOffset, const int* point, int radiusSquared, UnitVector* out)
	{
		UnitStruct** const* begin = reinterpret_cast<UnitStruct** const*>(record + beginOffset);
		UnitStruct** const* end   = begin + 1;
		for (UnitStruct** it = *begin; it != *end; ++it)
			Try(*it, point, radiusSquared, out);
	}

	// Boolean counterpart for 0x40B0D0: returns 1 on the first alive, non-dying unit in the seen
	// vector within radiusSquared, else 0.
	__forceinline BYTE WalkAny(const char* record, const int* point, int radiusSquared)
	{
		UnitStruct** const begin = *reinterpret_cast<UnitStruct** const*>(record + kSeenBegin);
		UnitStruct** const end   = *reinterpret_cast<UnitStruct** const*>(record + kSeenBegin + 4);
		if (end < begin)
			return 0;
		for (UnitStruct** it = begin; it != end; ++it)
			if (InRange(*it, point, radiusSquared))
				return 1;
		return 0;
	}

	// -- the weapon scan's columns ------------------------------------------------------------------
	//
	// What the columns are and when they are used: TargetCandidates.h, THE WEAPON SCAN'S COLUMNS.
	// What they save depends on line of sight, which sets how many enemies a seen vector holds.
	// MEASURED 2026-12-06, Total Mayhem, ten players' 13 500 units, outside sampler at normal speed:
	// under permanent line of sight (every seat sees every enemy, seen vectors of 11 400 falling to
	// 6 500) the search took 2.8 ms of the game thread a tick without the columns and 1.0 ms with
	// them; under true line of sight (seen vectors of 1 000 falling to 50 - 200), 0.08 and 0.06 ms.
	// The check build counted 1 914 511 requests in 9 000 ticks of the true-sight battle, inside
	// 90 380 scans, listing 1.6 units each on average.
	//
	// WHAT THE COLUMNS RULE OUT. With R the radius and d the difference of the two high words, in 16
	// bits: a unit is passed over when |d| > R + 1 on either axis. The engine's difference dx is the
	// 32-bit one, and its high word is d or d - 1 (the low words' borrow). In range means
	// hi(dx^2) + hi(dz^2) <= R^2 with no wrap, so dx^2 < (R^2 + 1) * 2^32, |dx| < (R + 1) * 2^16,
	// dx >> 16 within [-(R + 1), R], and d within [-(R + 1), R + 1]: never passed over. The sum wraps
	// only at dx = dz = -2^31, where d is -32768 on both axes: its magnitude does not fit 16 bits and
	// stays -32768, which is not above R + 1, so that unit goes to Try() too. The argument needs
	// R + 2 to fit 16 bits and R^2 not to wrap: a radius outside 0..kMaxColumnRadius walks the records.
	//
	// WHAT THIS RESTS ON: NOTHING THE SCAN REACHES STORES A UNIT'S POSITION OR A PLAYER'S VECTOR, so
	// the columns hold what the records hold until the scan returns. Every direct call, jump and jump
	// table followed from 0x4089A0 in the stock exe: the finder 0x40B7B0 (with 0x4800C0, can-engage
	// 0x49ABB0 and its 0x49A890, the range 0x49ADF0, the random stream 0x4B6C30), 0x40AD80 and its
	// vector helpers (0x406C10, 0x406C40, 0x408F30, 0x40C560), the setters and queries 0x48A060,
	// 0x48A0A0, 0x48A0F0, 0x48A190 and 0x49D120, the script start 0x4B07C0, 0x4B0A70, 0x4B0B00,
	// 0x4B08C0, the allocator 0x4B4F10 and its release 0x4B4F20, the CRT's 64-bit multiply 0x4E4400
	// and shift 0x4E43D0 (from the finder, can-engage and 0x49A890), and under 0x49A890 the CRT's
	// 0x4FB440, 0x4E67F0 and 0x4E43A0. None writes a byte of +0x6A..+0x6D or +0x72..+0x75 (the x
	// and z dwords) of anything; the four `lea` of +0x6A among them (0x40B816, 0x40B845, 0x49AD2E,
	// 0x49AD3E) pass a point to read. The vectors are written by the players' scan 0x40AA40 alone,
	// which is not among them. The one script start, ClearTarget's at 0x48A149, pushes 0 for `now`:
	// 0x4B0B00 then jumps past both of its run loops (0x4B0B84), so no script runs inside the scan;
	// under COB_INTERPRETER_ENABLE 0x4B0B00 is CobInterpreter's, whose start with `now` 0 likewise
	// runs no script and writes no unit's position.
	// (DISASSEMBLED.) Only the game thread runs the scan or 0x40AD80: the pathfinder's helper threads
	// search the grid in their own code and share nothing with them.
	// TADR's own code in that reach decides or reads and stores nothing there: SurfaceFire
	// (0x49AC0F, 0x49AC20, 0x49AC47, 0x49AB18) and NotToAir (0x49AD07) redirect can-engage's
	// rejections, TABugFix's anti-nuke search mirrors 0x49D120 and reads. So does the recorder's:
	// WeaponAimNTrajectory.pas redirects 0x49AA50 and 0x49AD07 and, with InterceptsOnlyList,
	// retargets the call at 0x408B48 to its own anti-nuke search, which reads; MaxScriptSlots.pas
	// enlarges the script object (0x485D74) and patches 0x4B08C0's slot code (0x4B08E5, 0x4B0923),
	// which the script start runs inside the scan, and those stores stay in that script object.
	// With EXTRA_WEAPONS_ENABLE, ExtraWeapons is there too (0x40B965, 0x40B9FD, 0x49ABC6, 0x49ADF0,
	// 0x48A060, 0x48A0A0, 0x48A0F0, 0x48A190), and AfterScan() does the slots past the third while the
	// columns are still in use. They write weapon slots and PendingEvents, and start scripts with
	// `now` 0 only.
	// Four mods rewrite the scan's weapon loop ("Eliminate targetlocking"): Total Mayhem 11.3 and
	// ProTA 4.8 in the patch lists their dplayx.dll loaders write before tdraw loads, TA Zero and
	// Escalation in their exes. The rewrite calls the same 0x48A190 and 0x49ABB0, and its one store
	// clears the first word of the weapon slot it tests (unit+0x04, +0x20 or +0x3C). Nothing else in
	// the reach above differs from the stock exe in any of them, or in Modern OTA's list, but for
	// Escalation's exe choosing the other of two paths at 0x49AA53 in 0x49A890, a branch. BTA's and
	// Twilight's exes are the stock one over the whole reach, and the DLLs beside them (the recorder;
	// cnc-ddraw, aqrit's ddraw helper and Twilight's dsound.dll) name no address in it.
	// Every scan first compares its own bytes with the image accepted at install and its call at
	// 0x408B48 with a target that was read (ScanUnchanged), since the recorder writes code after
	// tdraw loads (the loaders' patch lists are written before); the functions it calls are covered by the reading above, not by a check at
	// run time.
	const DWORD kScanAddr = 0x004089A0u;   // __thiscall(obj, int), `ret 4`
	const DWORD kScanCallSites[2] = { 0x00408C9Au, 0x00408CA7u };   // its only callers, both in 0x408C40
	const DWORD kScanVariableCall   = 0x00408B48u;   // the call whose target the recorder may change
	const DWORD kScanVariableTarget = 0x0049D120u;   // its stock target

	// The whole scan, 0x4089A0 through `ret 4` at 0x408BDF, as the stock TotalA.exe has it. The
	// columns are taken only over this code or the targetlocking rewrite of it (above): any other
	// code here was not read, and the reasoning does not cover it.
	const BYTE kScanBytes[] = {
		0x83, 0xEC, 0x10, 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x55, 0x8B, 0xE9, 0xC7, 0x44, 0x24, 0x10, 0x00,
		0x00, 0x00, 0x00, 0x33, 0xC9, 0x89, 0x6C, 0x24, 0x04, 0x66, 0x8B, 0x88, 0xE6, 0x7E, 0x03, 0x00,
		0xB8, 0x89, 0x88, 0x88, 0x88, 0xF7, 0xE9, 0x03, 0xD1, 0xC1, 0xFA, 0x04, 0x8B, 0xCA, 0xC1, 0xE9,
		0x1F, 0x03, 0xD1, 0x0F, 0x88, 0x02, 0x02, 0x00, 0x00, 0x57, 0x56, 0x53, 0x8B, 0x45, 0x39, 0x85,
		0xC0, 0x74, 0x12, 0x8B, 0x55, 0x00, 0x3B, 0x42, 0x6B, 0x74, 0x0A, 0x05, 0x18, 0x01, 0x00, 0x00,
		0x89, 0x45, 0x39, 0xEB, 0x09, 0x8B, 0x45, 0x00, 0x8B, 0x48, 0x67, 0x89, 0x4D, 0x39, 0x8B, 0x4D,
		0x39, 0x66, 0x83, 0xB9, 0xA6, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x84, 0x97, 0x01, 0x00, 0x00, 0xD9,
		0x81, 0x04, 0x01, 0x00, 0x00, 0xD8, 0x1D, 0x68, 0xC9, 0x4F, 0x00, 0xDF, 0xE0, 0xF6, 0xC4, 0x40,
		0x0F, 0x84, 0x80, 0x01, 0x00, 0x00, 0x8B, 0x81, 0x10, 0x01, 0x00, 0x00, 0xA9, 0x00, 0x00, 0x00,
		0x80, 0x0F, 0x84, 0x6F, 0x01, 0x00, 0x00, 0x25, 0x00, 0x00, 0x30, 0x00, 0x3D, 0x00, 0x00, 0x20,
		0x00, 0x0F, 0x85, 0x5F, 0x01, 0x00, 0x00, 0x33, 0xFF, 0x33, 0xDB, 0x89, 0x5C, 0x24, 0x14, 0xC7,
		0x44, 0x24, 0x18, 0x03, 0x00, 0x00, 0x00, 0x8B, 0x45, 0x39, 0x8A, 0x4C, 0x03, 0x1F, 0xF6, 0xC1,
		0x02, 0x0F, 0x84, 0x28, 0x01, 0x00, 0x00, 0xF6, 0xC1, 0x10, 0x0F, 0x84, 0x1F, 0x01, 0x00, 0x00,
		0x8B, 0x54, 0x03, 0x10, 0x8B, 0x8A, 0x11, 0x01, 0x00, 0x00, 0x8B, 0xD1, 0xC1, 0xEA, 0x08, 0xF6,
		0xC2, 0x01, 0x0F, 0x85, 0x07, 0x01, 0x00, 0x00, 0x8B, 0x54, 0x24, 0x24, 0x85, 0xD2, 0x75, 0x0C,
		0xF7, 0xC1, 0x00, 0x00, 0x00, 0x04, 0x0F, 0x85, 0xF3, 0x00, 0x00, 0x00, 0x57, 0x50, 0xE8, 0xED,
		0x16, 0x08, 0x00, 0x85, 0xC0, 0x0F, 0x84, 0x86, 0x00, 0x00, 0x00, 0x8B, 0x88, 0x96, 0x00, 0x00,
		0x00, 0x33, 0xD2, 0x8A, 0x91, 0x46, 0x01, 0x00, 0x00, 0x8B, 0x4D, 0x00, 0x80, 0xBC, 0x0A, 0x08,
		0x01, 0x00, 0x00, 0x00, 0x75, 0x5F, 0x66, 0x8B, 0x88, 0xA6, 0x00, 0x00, 0x00, 0x8B, 0x55, 0x39,
		0x81, 0xE1, 0xFF, 0xFF, 0x00, 0x00, 0xBD, 0x01, 0x00, 0x00, 0x00, 0x8B, 0xB2, 0x92, 0x00, 0x00,
		0x00, 0x8B, 0xD9, 0x83, 0xE1, 0x1F, 0x8B, 0xB4, 0xBE, 0x31, 0x02, 0x00, 0x00, 0xC1, 0xEB, 0x05,
		0xD3, 0xE5, 0x85, 0x2C, 0x9E, 0x75, 0x22, 0x8B, 0x5C, 0x24, 0x14, 0x8B, 0x54, 0x13, 0x10, 0xF6,
		0x82, 0x11, 0x01, 0x00, 0x00, 0x80, 0x74, 0x21, 0xF6, 0x80, 0x0E, 0x01, 0x00, 0x00, 0x10, 0x74,
		0x18, 0x8B, 0x6C, 0x24, 0x10, 0x33, 0xC0, 0xEB, 0x14, 0x8B, 0x6C, 0x24, 0x10, 0x8B, 0x5C, 0x24,
		0x14, 0x33, 0xC0, 0xEB, 0x08, 0x33, 0xC0, 0xEB, 0x04, 0x8B, 0x6C, 0x24, 0x10, 0x85, 0xC0, 0x75,
		0x5E, 0x8B, 0x75, 0x39, 0x8B, 0x44, 0x1E, 0x10, 0x8B, 0x88, 0x11, 0x01, 0x00, 0x00, 0xC1, 0xE9,
		0x1E, 0xF6, 0xC1, 0x01, 0x74, 0x18, 0x57, 0x56, 0xE8, 0xD3, 0x45, 0x09, 0x00, 0x85, 0xC0, 0x57,
		0x74, 0x37, 0x83, 0xC0, 0x04, 0x50, 0x56, 0xE8, 0x44, 0x15, 0x08, 0x00, 0xEB, 0x31, 0x8B, 0x96,
		0x10, 0x01, 0x00, 0x00, 0x81, 0xE2, 0x00, 0x00, 0x30, 0x00, 0x81, 0xFA, 0x00, 0x00, 0x20, 0x00,
		0x75, 0x1D, 0x6A, 0x01, 0x57, 0x56, 0xE8, 0x35, 0x2C, 0x00, 0x00, 0x85, 0xC0, 0x57, 0x74, 0x09,
		0x50, 0x56, 0xE8, 0xD9, 0x14, 0x08, 0x00, 0xEB, 0x06, 0x56, 0xE8, 0x61, 0x15, 0x08, 0x00, 0x8B,
		0x44, 0x24, 0x18, 0x47, 0x83, 0xC3, 0x1C, 0x48, 0x89, 0x5C, 0x24, 0x14, 0x89, 0x44, 0x24, 0x18,
		0x0F, 0x85, 0xB1, 0xFE, 0xFF, 0xFF, 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x33, 0xC9, 0x8B, 0x74, 0x24,
		0x1C, 0x66, 0x8B, 0x88, 0xE6, 0x7E, 0x03, 0x00, 0xB8, 0x89, 0x88, 0x88, 0x88, 0xF7, 0xE9, 0x03,
		0xD1, 0x46, 0xC1, 0xFA, 0x04, 0x8B, 0xCA, 0x89, 0x74, 0x24, 0x1C, 0xC1, 0xE9, 0x1F, 0x03, 0xD1,
		0x3B, 0xF2, 0x0F, 0x8E, 0x04, 0xFE, 0xFF, 0xFF, 0x5B, 0x5E, 0x5F, 0x5D, 0x83, 0xC4, 0x10, 0xC2,
		0x04, 0x00,
	};

	// The targetlocking rewrite: these bytes from 0x408A28, and the loop's jump at 0x408BA2 retargeted.
	const DWORD kLockingAddr = 0x00408A28u;
	const BYTE kLockingBytes[] = {
		0x12, 0x01, 0x00, 0x00, 0x66, 0x25, 0x20, 0x80, 0x66, 0x3D, 0x20, 0x80, 0x0F, 0x85, 0x6C, 0x01,
		0x00, 0x00, 0x33, 0xFF, 0x33, 0xDB, 0x89, 0x5C, 0x24, 0x14, 0xC7, 0x44, 0x24, 0x18, 0x03, 0x00,
		0x00, 0x00, 0x8B, 0x75, 0x39, 0x8A, 0x4C, 0x33, 0x1F, 0x80, 0xE1, 0x12, 0x80, 0xF9, 0x12, 0x0F,
		0x85, 0x32, 0x01, 0x00, 0x00, 0x8B, 0x54, 0x33, 0x10, 0x8B, 0x8A, 0x12, 0x01, 0x00, 0x00, 0xF6,
		0xC1, 0x01, 0x0F, 0x85, 0x1F, 0x01, 0x00, 0x00, 0xF6, 0x44, 0x24, 0x24, 0x01, 0x75, 0x0C, 0xC1,
		0xE9, 0x03, 0xF6, 0xC5, 0x80, 0x0F, 0x85, 0x0C, 0x01, 0x00, 0x00, 0x57, 0x56, 0xE8, 0x06, 0x17,
		0x08, 0x00, 0x85, 0xC0, 0x0F, 0x84, 0x9F, 0x00, 0x00, 0x00, 0x57, 0x50, 0x56, 0x8B, 0xF0, 0xE8,
		0x14, 0x21, 0x09, 0x00, 0x85, 0xC0, 0x8B, 0xC6, 0x8B, 0x75, 0x39, 0x75, 0x07, 0x66, 0xC7, 0x44,
		0x33, 0x04, 0x00, 0x00, 0x8B, 0x88, 0x96, 0x00, 0x00, 0x00, 0x33, 0xD2, 0x8A, 0x91, 0x46, 0x01,
		0x00, 0x00, 0x8B, 0x4D, 0x00, 0x80, 0xBC, 0x0A, 0x08, 0x01, 0x00, 0x00, 0x00, 0x75, 0x5E, 0x66,
		0x8B, 0x88, 0xA6, 0x00, 0x00, 0x00, 0x8B, 0xD6
	};
	const DWORD kLockingJumpAddr = 0x00408BA2u;
	const BYTE  kLockingJumpByte = 0xA4u;

	typedef int (__thiscall *ScanFn)(void*, int);

	const int kMaxColumnRadius = 32765;   // the columns' rule needs R + 2 to fit 16 bits (above)

	// One vector's columns, read by the first request of a scan that asks for it.
	struct Columns
	{
		const char*  record;     // the record whose vector they hold; null: none yet in this scan
		UnitStruct** begin;      // that vector's units, n of them
		unsigned     n;
		short*       x;          // each unit's whole-unit x and z, capacity words each: a multiple
		short*       z;          // of eight, so a step of eight never reads past them
		unsigned     capacity;
	};

	bool    g_inScan;
	bool    g_inCloakPass;
	Columns g_columns[2];     // the seen vector's, the radar vector's

	// The columns of vector `which` (0 seen, 1 radar) of `record`, read now unless this scan has read
	// them; null when there is no room or the vector's end lies before its begin, and the caller
	// walks the records.
	const Columns* ReadColumns(const char* record, unsigned which)
	{
		Columns& c = g_columns[which];
		if (c.record == record)
			return &c;
		const unsigned beginOffset = which ? kRadarBegin : kSeenBegin;
		UnitStruct** const begin = *reinterpret_cast<UnitStruct** const*>(record + beginOffset);
		UnitStruct** const end   = *reinterpret_cast<UnitStruct** const*>(record + beginOffset + 4);
		if (end < begin)
			return nullptr;
		const unsigned n = static_cast<unsigned>(end - begin);
		if (n > c.capacity)
		{
			const unsigned capacity = (n + 1023u) & ~1023u;
			delete[] c.x;
			c.record = nullptr;
			c.z = nullptr;
			c.n = c.capacity = 0;
			c.x = new (std::nothrow) short[static_cast<size_t>(capacity) * 2];
			if (!c.x)
				return nullptr;
			c.z = c.x + capacity;
			c.capacity = capacity;
		}
		for (unsigned k = 0; k < n; ++k)
		{
			c.x[k] = static_cast<short>(begin[k]->XPos);
			c.z[k] = static_cast<short>(begin[k]->YPos);
		}
		c.record = record;
		c.begin  = begin;
		c.n      = n;
		return &c;
	}

	// Walk() with the columns' rule (above): eight units a step, and Try() for each one not ruled
	// out, in the vector's order.
	void WalkColumns(const Columns& c, const int* point, int radius, int radiusSquared, UnitVector* out)
	{
		const __m128i px    = _mm_set1_epi16(static_cast<short>(point[0] >> 16));
		const __m128i pz    = _mm_set1_epi16(static_cast<short>(point[2] >> 16));
		const __m128i reach = _mm_set1_epi16(static_cast<short>(radius + 1));
		const __m128i zero  = _mm_setzero_si128();
		for (unsigned k = 0; k < c.n; k += 8)
		{
			const __m128i dx = _mm_sub_epi16(px, _mm_loadu_si128(reinterpret_cast<const __m128i*>(c.x + k)));
			const __m128i dz = _mm_sub_epi16(pz, _mm_loadu_si128(reinterpret_cast<const __m128i*>(c.z + k)));
			const __m128i past = _mm_or_si128(
				_mm_cmpgt_epi16(_mm_max_epi16(dx, _mm_sub_epi16(zero, dx)), reach),
				_mm_cmpgt_epi16(_mm_max_epi16(dz, _mm_sub_epi16(zero, dz)), reach));
			unsigned left = ~static_cast<unsigned>(_mm_movemask_epi8(_mm_packs_epi16(past, past))) & 0xFFu;   // a bit a unit
			if (c.n - k < 8)
				left &= (1u << (c.n - k)) - 1u;   // the last step's words past n are not units
			while (left)
			{
				unsigned long j;
				_BitScanForward(&j, left);
				left &= left - 1u;
				Try(c.begin[k + j], point, radiusSquared, out);
			}
		}
	}

	// WalkAny() with the columns' rule (above): eight units a step, stopping at the first unit in
	// range.
	BYTE WalkColumnsAny(const Columns& c, const int* point, int radius, int radiusSquared)
	{
		const __m128i px    = _mm_set1_epi16(static_cast<short>(point[0] >> 16));
		const __m128i pz    = _mm_set1_epi16(static_cast<short>(point[2] >> 16));
		const __m128i reach = _mm_set1_epi16(static_cast<short>(radius + 1));
		const __m128i zero  = _mm_setzero_si128();
		for (unsigned k = 0; k < c.n; k += 8)
		{
			const __m128i dx = _mm_sub_epi16(px, _mm_loadu_si128(reinterpret_cast<const __m128i*>(c.x + k)));
			const __m128i dz = _mm_sub_epi16(pz, _mm_loadu_si128(reinterpret_cast<const __m128i*>(c.z + k)));
			const __m128i past = _mm_or_si128(
				_mm_cmpgt_epi16(_mm_max_epi16(dx, _mm_sub_epi16(zero, dx)), reach),
				_mm_cmpgt_epi16(_mm_max_epi16(dz, _mm_sub_epi16(zero, dz)), reach));
			unsigned left = ~static_cast<unsigned>(_mm_movemask_epi8(_mm_packs_epi16(past, past))) & 0xFFu;   // a bit a unit
			if (c.n - k < 8)
				left &= (1u << (c.n - k)) - 1u;   // the last step's words past n are not units
			while (left)
			{
				unsigned long j;
				_BitScanForward(&j, left);
				left &= left - 1u;
				if (InRange(c.begin[k + j], point, radiusSquared))
					return 1;
			}
		}
		return 0;
	}

	// One of the two vectors: through the columns when `columns`, from the records otherwise.
	__forceinline void WalkVector(const char* record, unsigned which, bool columns, const int* point, int radius,
		int radiusSquared, UnitVector* out)
	{
		const Columns* const c = columns ? ReadColumns(record, which) : nullptr;
		if (c)
			WalkColumns(*c, point, radius, radiusSquared, out);
		else
			Walk(record, which ? kRadarBegin : kSeenBegin, point, radiusSquared, out);
	}

#if TDRAW_TARGET_CANDIDATES_VERIFY
	bool g_countRadar;          // set only around the caller's own List(), so each call counts once
	unsigned g_radarWalks;
#endif

	// Stock never asks for a seat without a record (a remote human's seat has none, and asking
	// would crash every multiplayer game), so reaching this is a new caller's bug. Logged, so that
	// what would have been the engine's crash is not a silent difference between peers.
	__declspec(noinline) void NoRecord(unsigned player)
	{
		static bool logged;
		if (logged)
			return;
		logged = true;
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] asked for seat %u, which has no record; returning empty", player);
	}

	__forceinline void List(unsigned player, const int* point, int radius, UnitVector* out)
	{
		const char* const* table = reinterpret_cast<const char* const*>(kPlayerRecordTable);
		if (player >= PLAYERNUM || !table[player])
		{
			NoRecord(player);
			return;
		}
		const int radiusSquared = static_cast<int>(static_cast<DWORD>(radius) * static_cast<DWORD>(radius));
		const bool columns = g_inScan && radius >= 0 && radius <= kMaxColumnRadius;
		WalkVector(table[player], 0, columns, point, radius, radiusSquared, out);
		// The engine reads the record pointer again before the radar walk.
		const char* const record = table[player];
		if (*reinterpret_cast<const DWORD*>(record + kRadarWalked) && IsEmpty(out))
		{
#if TDRAW_TARGET_CANDIDATES_VERIFY
			if (g_countRadar)
				++g_radarWalks;
#endif
			WalkVector(record, 1, columns, point, radius, radiusSquared, out);
		}
	}

	__forceinline BYTE Any(unsigned player, const int* point, int radius, bool fromCloakLoop)
	{
		const char* const* table = reinterpret_cast<const char* const*>(kPlayerRecordTable);
		if (player >= PLAYERNUM || !table[player])
		{
			NoRecord(player);
			return 0;
		}
		const int radiusSquared = static_cast<int>(static_cast<DWORD>(radius) * static_cast<DWORD>(radius));
		const char* const record = table[player];
		const bool columns = g_inCloakPass && fromCloakLoop && radius >= 0 && radius <= kMaxColumnRadius;
		const Columns* const c = columns ? ReadColumns(record, 0) : nullptr;
		if (c)
			return WalkColumnsAny(*c, point, radius, radiusSquared);
		return WalkAny(record, point, radiusSquared);
	}

#if TDRAW_TARGET_CANDIDATES_VERIFY
	typedef void (__stdcall *FindCandidatesFn)(unsigned, const int*, int, int, UnitVector*);
	typedef BYTE (__stdcall *AnyEnemyFn)(unsigned, const int*, int);

	const unsigned kProgressEvery = 1u << 17;
	const DWORD kPrologueLen      = 7u;   // sub esp,18h; mov eax,[esp+24h]: position-independent
	const DWORD kAnyPrologueLen   = 7u;   // sub esp,10h; mov eax,[esp+1Ch]: position-independent

	unsigned g_calls, g_differ;
	unsigned __int64 g_engineCycles, g_mineCycles, g_listed;
	unsigned g_scans, g_scansChanged;   // the scan's calls, and those inside which the columns' sources changed
	unsigned g_anyCalls, g_anyDiffer;
	unsigned __int64 g_anyEngineCycles, g_anyMineCycles;
	unsigned g_cloakPasses, g_cloakPassesChanged;

	size_t Size(const UnitVector* v)
	{
		return IsEmpty(v) ? 0 : static_cast<size_t>(v->end - v->begin);
	}

	bool Same(const UnitVector* a, const UnitVector* b)
	{
		const size_t n = Size(a);
		return n == Size(b) && (!n || std::memcmp(a->begin, b->begin, n * sizeof(UnitStruct*)) == 0);
	}

	unsigned __int64 Cycles()
	{
		_mm_lfence();
		const unsigned __int64 t = __rdtsc();
		_mm_lfence();
		return t;
	}

	template <typename F>
	unsigned __int64 Timed(F f)
	{
		const unsigned __int64 t = Cycles();
		f();
		return Cycles() - t;
	}

	void LogTimes(const char* when)
	{
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY %s: %u calls compared, %u differed, %u radar walks, %llu units listed; "
			"engine %llu cycles, this %llu cycles, %.2fx faster",
			when, g_calls, g_differ, g_radarWalks, g_listed, g_engineCycles, g_mineCycles,
			g_mineCycles ? static_cast<double>(g_engineCycles) / static_cast<double>(g_mineCycles) : 0.0);
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY %s: %u weapon scans, %u inside which a position or a vector changed",
			when, g_scans, g_scansChanged);
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY %s: %u cloak checks compared, %u differed; engine %llu cycles, this %llu cycles, %.2fx faster; %u cloak passes (%u changed)",
			when, g_anyCalls, g_anyDiffer, g_anyEngineCycles, g_anyMineCycles,
			g_anyMineCycles ? static_cast<double>(g_anyEngineCycles) / static_cast<double>(g_anyMineCycles) : 0.0,
			g_cloakPasses, g_cloakPassesChanged);
	}

	// What the columns are read from: every player's two vectors, their bounds and each listed unit's
	// x and z, hashed (FNV-1a).
	unsigned __int64 ColumnSources()
	{
		unsigned __int64 h = 14695981039346656037ull;
		auto mix = [&h](DWORD v) { h = (h ^ v) * 1099511628211ull; };
		const char* const* table = reinterpret_cast<const char* const*>(kPlayerRecordTable);
		for (unsigned player = 0; player < PLAYERNUM; ++player)
		{
			const char* const record = table[player];
			mix(reinterpret_cast<DWORD>(record));
			if (!record)
				continue;
			for (unsigned beginOffset : { kSeenBegin, kRadarBegin })
			{
				UnitStruct** const begin = *reinterpret_cast<UnitStruct** const*>(record + beginOffset);
				UnitStruct** const end   = *reinterpret_cast<UnitStruct** const*>(record + beginOffset + 4);
				mix(reinterpret_cast<DWORD>(begin));
				mix(reinterpret_cast<DWORD>(end));
				for (UnitStruct** it = begin; it != end; ++it)
				{
					mix(*reinterpret_cast<const DWORD*>(&(*it)->XPos__));
					mix(*reinterpret_cast<const DWORD*>(&(*it)->YPos__));
				}
			}
		}
		return h;
	}

	void __stdcall FindAndCompare(unsigned player, const int* point, int radius, int unused, UnitVector* out)
	{
		// The radar walk depends on `out` being empty, so only a call that starts with an empty
		// list can be compared with the engine's run into an empty vector of its own.
		if (!IsEmpty(out))
		{
			List(player, point, radius, out);
			return;
		}
		++g_calls;

		// Both are timed into a fresh vector, so both allocate alike whatever capacity the
		// caller's vector already has; the order alternates so that neither always finds the
		// unit records warm in the cache. The caller's list is filled afterwards, untimed.
		UnitVector ref = { 0, 0, 0, 0 };
		UnitVector timed = { 0, 0, 0, 0 };
		const FindCandidatesFn engineFn = reinterpret_cast<FindCandidatesFn>(g_patch.Engine());
		auto engine = [&] { engineFn(player, point, radius, unused, &ref); };
		auto mine   = [&] { List(player, point, radius, &timed); };
		if (g_calls & 1)
		{
			g_engineCycles += Timed(engine);
			g_mineCycles   += Timed(mine);
		}
		else
		{
			g_mineCycles   += Timed(mine);
			g_engineCycles += Timed(engine);
		}
		g_countRadar = true;
		List(player, point, radius, out);
		g_countRadar = false;

		g_listed += Size(&ref);
		if ((!Same(out, &ref) || !Same(&timed, &ref)) && g_differ++ < 8)
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY: lists differ: player %u radius %d, %u here against the engine's %u",
				player, radius, static_cast<unsigned>(Size(out)), static_cast<unsigned>(Size(&ref)));
		if (ref.begin)
			free_SafeWay(ref.begin);
		if (timed.begin)
			free_SafeWay(timed.begin);
		if (g_calls % kProgressEvery == 0)
			LogTimes("so far");
	}

	BYTE __stdcall AnyAndCompare(unsigned player, const int* point, int radius)
	{
		const bool fromCloakLoop = _ReturnAddress() == reinterpret_cast<void*>(kCloakCallRet);
		++g_anyCalls;
		BYTE ref = 0, mine = 0;
		const AnyEnemyFn engineFn = reinterpret_cast<AnyEnemyFn>(g_anyPatch.Engine());
		auto engine = [&] { ref  = engineFn(player, point, radius); };
		auto ours   = [&] { mine = Any(player, point, radius, fromCloakLoop); };
		if (g_anyCalls & 1)
		{
			g_anyEngineCycles += Timed(engine);
			g_anyMineCycles   += Timed(ours);
		}
		else
		{
			g_anyMineCycles   += Timed(ours);
			g_anyEngineCycles += Timed(engine);
		}
		if ((ref != 0) != (mine != 0) && g_anyDiffer++ < 8)
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY: cloak check differs: player %u radius %d, %u here against the engine's %u",
				player, radius, static_cast<unsigned>(mine != 0), static_cast<unsigned>(ref != 0));
		return mine;
	}
#endif

	BYTE  g_scanImage[sizeof(kScanBytes)];   // the scan as accepted at install: stock, or the rewrite
	DWORD g_scanOperand;                     // the operand of the call at kScanVariableCall last accepted

	// The scan as the stock exe has it, or with the targetlocking rewrite laid over it.
	void BuildScanImage(bool locking)
	{
		std::memcpy(g_scanImage, kScanBytes, sizeof(kScanBytes));
		if (!locking)
			return;
		std::memcpy(g_scanImage + (kLockingAddr - kScanAddr), kLockingBytes, sizeof(kLockingBytes));
		g_scanImage[kLockingJumpAddr - kScanAddr] = kLockingJumpByte;
	}

	// The scan's code is g_scanImage, but for the operand of the call at kScanVariableCall.
	bool ScanMatchesImage()
	{
		const BYTE* const code = reinterpret_cast<const BYTE*>(kScanAddr);
		const DWORD operand = kScanVariableCall + 1 - kScanAddr;
		return std::memcmp(code, g_scanImage, operand) == 0
			&& std::memcmp(code + operand + 4, g_scanImage + operand + 4, sizeof(kScanBytes) - operand - 4) == 0;
	}

	// The call at kScanVariableCall goes to the engine's search or into a DirectPlay wrapper, which
	// TADR takes for the recorder or a patch loader in front of it (ChallengeResponse.cpp: a module
	// whose name ends in "playx.dll"): the recorder's InterceptsOnlyList search reads only (above).
	bool VariableCallIsKnown()
	{
		const DWORD target = kScanVariableCall + 5 + *reinterpret_cast<const DWORD*>(kScanVariableCall + 1);
		if (target == kScanVariableTarget)
			return true;
		HMODULE module = nullptr;
		char path[MAX_PATH];
		if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCSTR>(target), &module))
			return false;
		const DWORD length = GetModuleFileNameA(module, path, MAX_PATH);   // MAX_PATH: truncated, unterminated on XP
		if (!length || length >= MAX_PATH)
			return false;
		return length >= 9 && _stricmp(path + length - 9, "playx.dll") == 0;
	}

	// The scan is still the code accepted at install, and its variable call goes to code that was
	// read: a few hundred bytes compared a scan, about ten scans a tick. Once either fails, the scan's
	// requests walk the records for the rest of the process.
	bool g_scanRefused;
	int g_scanKind;   // the image ScanIsKnown() accepted: 1 stock, 2 the targetlocking rewrite

	bool ScanUnchanged()
	{
		if (g_scanRefused)
			return false;
		const DWORD operand = *reinterpret_cast<const DWORD*>(kScanVariableCall + 1);
		if (ScanMatchesImage() && (operand == g_scanOperand || VariableCallIsKnown()))
		{
			g_scanOperand = operand;
			return true;
		}
		g_scanRefused = true;
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] the weapon scan's code changed after install; its requests walk the records");
		return false;
	}

	// The scan is the stock one or the targetlocking rewrite, the call at kScanVariableCall goes where
	// it was read to, and both call sites are the stock calls to the scan. Logs which.
	bool ScanIsKnown()
	{
		const char* which = "stock";
		g_scanKind = 1;
		BuildScanImage(false);
		if (!ScanMatchesImage())
		{
			which = "targetlocking";
			g_scanKind = 2;
			BuildScanImage(true);
		}
		if (!ScanMatchesImage())
		{
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] the weapon scan at 0x%08X is neither the stock one nor the targetlocking rewrite; no columns",
				kScanAddr);
			return false;
		}
		g_scanOperand = *reinterpret_cast<const DWORD*>(kScanVariableCall + 1);
		if (!VariableCallIsKnown())
		{
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] the weapon scan's call at 0x%08X goes to code that was not read; no columns",
				kScanVariableCall);
			return false;
		}
		for (DWORD site : kScanCallSites)
		{
			const BYTE* const call = reinterpret_cast<const BYTE*>(site);
			if (call[0] != 0xE8 || site + 5 + *reinterpret_cast<const DWORD*>(call + 1) != kScanAddr)
			{
				IDDrawSurface::OutptFmtTxt("[TargetCandidates] 0x%08X is not the stock call of the weapon scan; no columns", site);
				return false;
			}
		}
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] the weapon scan is the %s one", which);
		return true;
	}

	// Takes the scan's two call sites: the columns live from the scan's entry to its return, over
	// the code that was read, and through what ExtraWeapons adds to it.
	int __fastcall ScanCall(void* scanner, void* /*edx*/, int param)
	{
#if TDRAW_TARGET_CANDIDATES_VERIFY
		const unsigned __int64 before = ColumnSources();
#endif
#if EXTRA_WEAPONS_ENABLE
		void* const cursor = ExtraWeapons::ScanCursor(scanner);
#endif
		g_inScan = ScanUnchanged();
		g_columns[0].record = g_columns[1].record = nullptr;
		const int result = reinterpret_cast<ScanFn>(kScanAddr)(scanner, param);
#if EXTRA_WEAPONS_ENABLE
		// The scan gave targets to three weapons a unit; the others of the units it passed, here, with
		// its columns: this moves no unit either.
		ExtraWeapons::AfterScan(scanner, cursor, param, g_scanKind);
#endif
		g_inScan = false;
		g_columns[0].record = g_columns[1].record = nullptr;
#if TDRAW_TARGET_CANDIDATES_VERIFY
		++g_scans;
		if (ColumnSources() != before && g_scansChanged++ < 8)
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY: a position or a vector changed inside a weapon scan");
#endif
		return result;
	}

	bool g_cloakRefused;

	bool CloakPassUnchanged()
	{
		if (g_cloakRefused)
			return false;
		if (std::memcmp(reinterpret_cast<const BYTE*>(kCloakPassAddr), kCloakPassBytes, sizeof(kCloakPassBytes)) == 0)
			return true;
		g_cloakRefused = true;
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] the cloak pass at 0x%08X changed after install; its checks walk the records", kCloakPassAddr);
		return false;
	}

	// Wraps the simulation's call to DrawOtherPlayer_MAPPEDMEM (0x467440) at 0x46556D so that its
	// cloak loop (0x467672..0x4676FE, call at 0x4676C8 returning to 0x4676CD) reuses seen-vector
	// columns across units.
	void __cdecl RadarCall()
	{
#if TDRAW_TARGET_CANDIDATES_VERIFY
		const unsigned __int64 before = ColumnSources();
#endif
		const bool prev = g_inCloakPass;
		g_inCloakPass = CloakPassUnchanged();
		g_columns[0].record = nullptr;
		reinterpret_cast<RadarPassFn>(kRadarPassAddr)();
		g_inCloakPass = prev;
		g_columns[0].record = nullptr;
#if TDRAW_TARGET_CANDIDATES_VERIFY
		++g_cloakPasses;
		if (ColumnSources() != before && g_cloakPassesChanged++ < 8)
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] VERIFY: a position or a vector changed inside a cloak pass");
#endif
	}

	// SingleHook keeps the pointer to its replacement bytes, so the operands live here.
	DWORD g_scanCallOperands[2];
	std::unique_ptr<SingleHook> g_scanHooks[2];
	DWORD g_radarCallOperand;
	std::unique_ptr<SingleHook> g_radarHook;

	void FreeColumns()
	{
		for (Columns& c : g_columns)
		{
			delete[] c.x;
			c = Columns();
		}
	}

	void RemoveScan()
	{
		for (int i = 0; i < 2; ++i)
		{
			if (!g_scanHooks[i])
				continue;
			g_scanHooks[i].reset();   // restores the stock operand
			FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(kScanCallSites[i]), 5);
		}
	}

	void RemoveRadar()
	{
		if (!g_radarHook)
			return;
		g_radarHook.reset();
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(kRadarCallSite), 5);
	}

	// Retargets the scan's two calls to ScanCall().
	void InstallScan()
	{
		if (g_scanHooks[0] || !ScanIsKnown())
			return;
		for (int i = 0; i < 2; ++i)
		{
			const DWORD site = kScanCallSites[i];
			g_scanCallOperands[i] = reinterpret_cast<DWORD>(&ScanCall) - (site + 5);
			g_scanHooks[i] = std::make_unique<SingleHook>(site + 1, 4, INLINE_UNPROTECTEVINMENT,
				reinterpret_cast<LPBYTE>(&g_scanCallOperands[i]));
			FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(site), 5);
			// SingleHook reports nothing: check the operand it meant to write is the one there.
			if (*reinterpret_cast<const DWORD*>(site + 1) != g_scanCallOperands[i])
			{
				RemoveScan();
				IDDrawSurface::OutptFmtTxt("[TargetCandidates] 0x%08X did not read back; no columns", site);
				return;
			}
		}
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] installed: the weapon scan's columns (the calls to 0x4089A0 at 0x408C9A and 0x408CA7, in 0x408C40)");
	}

	// Retargets 0x46556D (the simulation's call to 0x467440) to RadarCall().
	void InstallRadar()
	{
		if (g_radarHook)
			return;
		if (std::memcmp(reinterpret_cast<const BYTE*>(kCloakPassAddr), kCloakPassBytes, sizeof(kCloakPassBytes)) != 0)
		{
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] cloak loop of 0x467440 at 0x%08X does not match stock bytes; no cloak columns", kCloakPassAddr);
			return;
		}
		const BYTE* const call = reinterpret_cast<const BYTE*>(kRadarCallSite);
		if (call[0] != 0xE8 || kRadarCallSite + 5 + *reinterpret_cast<const DWORD*>(call + 1) != kRadarPassAddr)
		{
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] 0x%08X is not the stock call of 0x467440; no cloak columns", kRadarCallSite);
			return;
		}
		g_radarCallOperand = reinterpret_cast<DWORD>(&RadarCall) - (kRadarCallSite + 5);
		g_radarHook = std::make_unique<SingleHook>(kRadarCallSite + 1, 4, INLINE_UNPROTECTEVINMENT,
			reinterpret_cast<LPBYTE>(&g_radarCallOperand));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(kRadarCallSite), 5);
		if (*reinterpret_cast<const DWORD*>(kRadarCallSite + 1) != g_radarCallOperand)
		{
			RemoveRadar();
			IDDrawSurface::OutptFmtTxt("[TargetCandidates] 0x%08X did not read back; no cloak columns", kRadarCallSite);
			return;
		}
		IDDrawSurface::OutptFmtTxt("[TargetCandidates] installed: cloak pass columns (call to 0x467440 at 0x46556D, cloak loop at 0x467672)");
	}
}

namespace TargetCandidates
{
	// External linkage so that the link map lists them.
	void __stdcall FindCandidates(unsigned player, const int* point, int radius, int /*unused*/, UnitVector* out)
	{
		List(player, point, radius, out);
	}

	BYTE __stdcall AnyEnemyInRange(unsigned player, const int* point, int radius)
	{
		const bool fromCloakLoop = _ReturnAddress() == reinterpret_cast<void*>(kCloakCallRet);
		return Any(player, point, radius, fromCloakLoop);
	}

	void Install()
	{
#if TDRAW_TARGET_CANDIDATES_VERIFY
		g_patch.Install(&FindAndCompare, "installed with VERIFY: every call is compared against the engine's function", kPrologueLen);
		g_anyPatch.Install(&AnyAndCompare, "installed with VERIFY: every cloak check is compared against 0x40B0D0", kAnyPrologueLen);
#else
		g_patch.Install(&FindCandidates, "installed: enemies-in-range search at 0x40AD80");
		g_anyPatch.Install(&AnyEnemyInRange, "installed: cloak proximity check at 0x40B0D0");
#endif
		if (g_patch.Installed())
			InstallScan();
		if (g_anyPatch.Installed())
			InstallRadar();
	}

	int ScanKind()
	{
		return g_scanHooks[0] && g_scanHooks[1] ? g_scanKind : 0;
	}

	void Shutdown()
	{
		const bool anyInstalled = g_patch.Installed() || g_anyPatch.Installed();
		if (!anyInstalled)
			return;
		RemoveScan();
		RemoveRadar();
		FreeColumns();
		if (g_patch.Installed())
			g_patch.Remove();
		if (g_anyPatch.Installed())
			g_anyPatch.Remove();
#if TDRAW_TARGET_CANDIDATES_VERIFY
		LogTimes("total");
#endif
	}
}

#endif // FAST_SIMULATION_ENABLE
