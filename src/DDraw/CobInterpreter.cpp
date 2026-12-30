#include "config.h"

// A developer's check build, asked for on the compiler's command line (/DTDRAW_COB_VERIFY=1).
// Not a config switch: no config_*.h names it.
#ifndef TDRAW_COB_VERIFY
#define TDRAW_COB_VERIFY 0
#endif

#if COB_INTERPRETER_ENABLE

#include "CobInterpreter.h"

#include "CobVm.h"
#include "LuaUnits.h"
#include "ScriptTrace.h"
#include "FunctionPatch.h"
#include "StockCode.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "ModelFile.h"
#include "tafunctions.h"

#include <cstring>
#include <memory>
#include <new>
#include <unordered_map>

#if TDRAW_COB_VERIFY
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <intrin.h>
#include <vector>
#include <algorithm>
#include <utility>
#endif

using namespace CobVm;
using namespace StockCode;

namespace
{
	// ---- the engine's ----------------------------------------------------------------------------

	const DWORD VA_BY_NAME  = 0x004B0940u;      // thiscall(cob, name, cb, now), ret 0xC
	const DWORD VA_BY_INDEX = 0x004B0B00u;      // thiscall(cob, idx, cb, now, argc, a0..a3), ret 0x20
	const DWORD VA_BY_INDEX_BARE = 0x004B0A10u; // thiscall(cob, idx, cb, now), ret 0xC; no caller in the exe
	const DWORD VA_QUERY    = 0x004B0C40u;      // thiscall(cob, idx, p0..p3), ret 0x14
	const DWORD VA_TICK     = 0x004B0D60u;      // thiscall(cob, dt), ret 4
	const DWORD VA_WITH_WORDS  = 0x004B0A70u;   // thiscall(cob, name, cb, now, argc, a0..a3), ret 0x20: the name's index, then VA_BY_INDEX
	const DWORD VA_QUERY_NAMED = 0x004B0BC0u;   // thiscall(cob, name, p0..p3), ret 0x14: the name's index, then VA_QUERY
	const DWORD VA_NAME_TO_INDEX = 0x004B07C0u; // thiscall(cob, name), ret 4: the name's index among the file's scripts, or -1

	const DWORD VA_SIZE      = 0x00485D74u;     // the object's size: the push at 0x485D73 for MEM_Alloc 0x4B4F10
	const DWORD VA_CTOR_CALL = 0x00485D88u;     // the constructor 0x4B0610, its one caller
	const DWORD VA_CTOR      = 0x004B0610u;
	const DWORD VA_DTOR_CALL = 0x00485E33u;     // the destructor's body 0x4B06F0, in the deleting destructor 0x485E30
	const DWORD VA_DTOR      = 0x004B06F0u;
	const DWORD VA_SCRIPTS   = 0x00503740u;     // "scripts", the folder of the units' scripts
	const DWORD VA_READ_CALL = 0x004B245Cu;     // the script's read 0x4BBE50(path, 0), in its load 0x4B2450
	const DWORD VA_READ      = 0x004BBE50u;
	const DWORD VA_FREE_CALL = 0x004B26D5u;     // the script's MEM_Free 0x4D85A0, the last call of its release 0x4B2540
	const DWORD VA_FREE      = 0x004D85A0u;
#if LUA_ENABLE
	const DWORD VA_ALLOC       = 0x004D83B0u;   // cdecl(name, bytes): the read's own allocation (0x4BBF37), freed by VA_FREE
	const DWORD VA_LENGTH_CALL = 0x004B2470u;   // the file's length for its checksum, 0x4BBC40(path), in the load 0x4B2450
	const DWORD VA_LENGTH      = 0x004BBC40u;   // stdcall(path), ret 4
#endif
	const DWORD VA_SAVE_CALL = 0x0048773Du;     // the saved game's save of the object 0x4B1EC0, its one caller
	const DWORD VA_SAVE      = 0x004B1EC0u;
	const DWORD VA_SCRIPT_LOAD = 0x004B2450u;   // the script file's load (stdcall: path), for a type's
	const DWORD VA_LOAD_CALL = 0x00487600u;     // and its load 0x4B2040
	const DWORD VA_LOAD      = 0x004B2040u;
	const DWORD VA_SECTION_FIND  = 0x004B4A80u; // thiscall(saved, name, make): the section's index, -1 for none
	const DWORD VA_SECTION_SEEK  = 0x004B4C10u; // thiscall(saved, position), in the open section
	const DWORD VA_SECTION_READ  = 0x004B4C80u; // thiscall(saved, to, bytes): the bytes read
	const DWORD VA_SECTION_WRITE = 0x004B4CF0u; // thiscall(saved, from, bytes): the bytes written
	const DWORD VA_CREATE_GATE    = 0x00485FA0u;    // the create 0x485F50's availability test: test [eax+0x241], 0x800000
	const DWORD VA_CREATE_REFUSED = 0x004861BDu;    // where its je goes: the create returns null
	const DWORD VA_CREATE        = 0x00485F50u;
	const DWORD VA_UNTESTED_CREATE = 0x004653D9u;   // 0x464F80's call of the create, which tests no result (CreateGate())
	// The create past its first five bytes through the test's je, 0x5B bytes: CreateGate() relies on
	// the test's registers (eax the def, si the type) and on the five pushes before it, which put the
	// create's return address at Esp+0x14. The first five, `push ecx; mov eax,[esp+8]`, are CUnitRotate's
	// entry hook (unitrotate.cpp), which runs them and resumes at 0x485F55; on the creates it arms
	// (give, resurrect, a saved game's 0x48718E) Esp+0x14 holds its return thunk, never 0x4653DE.
	const BYTE kCreate[] = {
		/* 0x485F50 push ecx; mov eax,[esp+8]: not compared */
		                              0x53, 0x25, 0xFF, 0x00, 0x00, 0x00, 0x55, 0x8B, 0xC8, 0x56, 0x8B,
		0x74, 0x24, 0x18, 0x57, 0xC1, 0xE1, 0x05, 0x03, 0xC8, 0x8B, 0x3D, 0xE8, 0x1D, 0x51, 0x00, 0x66,
		0x85, 0xF6, 0x8D, 0x0C, 0x89, 0x8D, 0x14, 0x48, 0x89, 0x54, 0x24, 0x10, 0x0F, 0x84, 0x3B, 0x02,
		0x00, 0x00, 0x8B, 0xCE, 0x81, 0xE1, 0xFF, 0xFF, 0x00, 0x00, 0x8B, 0xC1, 0xC1, 0xE0, 0x06, 0x03,
		0xC1, 0x8B, 0x8F, 0x9B, 0x43, 0x01, 0x00, 0x8D, 0x04, 0xC0, 0x03, 0xC1, 0x89, 0x44, 0x24, 0x18,
		0xF7, 0x80, 0x41, 0x02, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x0F, 0x84, 0x0D, 0x02, 0x00, 0x00,
	};
	const DWORD VA_CREATE_COMPARED = VA_CREATE + 5;
	static_assert(VA_CREATE_COMPARED + sizeof kCreate == VA_CREATE_GATE + 0x10, "kCreate ends with the test's je");
	const DWORD VA_RAND      = 0x004B6C30u;     // the sim's RNG, stdcall(n)
	const DWORD VA_RAND_CALL = 0x004B15E0u;     // RAND's draw in the runner
	const DWORD VA_RETURN    = 0x004B19D0u;     // RETURN's handler in the runner
	const DWORD VA_VTABLE    = 0x004FD698u;     // the COB object's vtable, stored at 0x485D8D

	// The vtable's 21 slots as the stock exe has them: the piece slots 0x00..0x2C, which CobVm.cpp
	// follows (0x480C30.. in kMirrored), the effects and reads 0x30..0x4C it calls through, and the
	// deleting destructor 0x485E30 at 0x50, whose body's call this redirects.
	const DWORD kVtable[21] = {
		0x480C50u, 0x480CE0u, 0x480D50u, 0x480DB0u, 0x480DF0u, 0x480C30u, 0x480CB0u, 0x480E30u,
		0x480E50u, 0x480E70u, 0x480E90u, 0x480EA0u, 0x480EB0u, 0x481140u, 0x481340u, 0x4813B0u,
		0x480B20u, 0x480770u, 0x481430u, 0x481470u, 0x485E30u,
	};
	const BYTE kVtableStore[6] = { 0xC7, 0x07, 0x98, 0xD6, 0x4F, 0x00 };   // 0x485D8D: mov [edi], 0x4FD698
	const BYTE kReturn[5] = { 0x8B, 0x4E, 0x20, 0x85, 0xC9 };              // 0x4B19D0: mov ecx, [esi+0x20]; test ecx, ecx

	// The stock bytes of the five entries, whole: FunctionPatch places its JMP only over these.
	const BYTE kByName[] = {    // 0x4B0940, 0xC2 bytes
		0x51, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF9, 0x33, 0xED, 0x89, 0x7C, 0x24, 0x10, 0x8B, 0x47, 0x08,
		0x8B, 0x50, 0x04, 0x85, 0xD2, 0x7E, 0x42, 0x8B, 0x78, 0x1C, 0x8B, 0x37, 0x8B, 0x44, 0x24, 0x18,
		0x8A, 0x18, 0x8A, 0xCB, 0x3A, 0x1E, 0x75, 0x1C, 0x84, 0xC9, 0x74, 0x14, 0x8A, 0x58, 0x01, 0x8A,
		0xCB, 0x3A, 0x5E, 0x01, 0x75, 0x0E, 0x83, 0xC0, 0x02, 0x83, 0xC6, 0x02, 0x84, 0xC9, 0x75, 0xE0,
		0x33, 0xC0, 0xEB, 0x05, 0x1B, 0xC0, 0x83, 0xD8, 0xFF, 0x85, 0xC0, 0x74, 0x6D, 0x45, 0x83, 0xC7,
		0x04, 0x3B, 0xEA, 0x7C, 0xC5, 0x8B, 0x7C, 0x24, 0x10, 0x83, 0xC8, 0xFF, 0x50, 0x8B, 0xCF, 0xE8,
		0x1C, 0xFF, 0xFF, 0xFF, 0x85, 0xC0, 0x7D, 0x0A, 0x33, 0xC0, 0x5F, 0x5E, 0x5D, 0x5B, 0x59, 0xC2,
		0x0C, 0x00, 0x8D, 0x0C, 0x80, 0x8D, 0x14, 0xC8, 0x8B, 0x44, 0x24, 0x1C, 0x89, 0x44, 0x97, 0x3C,
		0x8B, 0x44, 0x24, 0x20, 0x85, 0xC0, 0x74, 0x25, 0x8B, 0x87, 0x3C, 0x05, 0x00, 0x00, 0x85, 0xC0,
		0x74, 0x12, 0x33, 0xF6, 0x6A, 0x00, 0x56, 0x8B, 0xCF, 0xE8, 0xC2, 0x03, 0x00, 0x00, 0x46, 0x83,
		0xFE, 0x08, 0x7C, 0xF0, 0x6A, 0x00, 0x8B, 0xCF, 0xE8, 0x13, 0x12, 0x00, 0x00, 0x5F, 0x5E, 0x5D,
		0xB8, 0x01, 0x00, 0x00, 0x00, 0x5B, 0x59, 0xC2, 0x0C, 0x00, 0x8B, 0x7C, 0x24, 0x10, 0x8B, 0xC5,
		0xEB, 0x9A,
	};
	const BYTE kByIndex[] = {   // 0x4B0B00, 0xB5 bytes
		0x8B, 0x44, 0x24, 0x04, 0x57, 0x8B, 0xF9, 0x50, 0xE8, 0xB3, 0xFD, 0xFF, 0xFF, 0x85, 0xC0, 0x7D,
		0x14, 0x8B, 0x4C, 0x24, 0x0C, 0x85, 0xC9, 0x74, 0x06, 0x8B, 0x11, 0x6A, 0x00, 0xFF, 0x12, 0x33,
		0xC0, 0x5F, 0xC2, 0x20, 0x00, 0x8D, 0x0C, 0x80, 0x56, 0x8D, 0x14, 0xC8, 0x8B, 0x4C, 0x24, 0x10,
		0x8D, 0x04, 0x97, 0x8B, 0x54, 0x24, 0x1C, 0x89, 0x48, 0x3C, 0x8B, 0x48, 0x24, 0x41, 0x89, 0x48,
		0x24, 0x89, 0x54, 0x88, 0x40, 0x8B, 0x70, 0x24, 0x8B, 0x54, 0x24, 0x20, 0x46, 0x8B, 0xCE, 0x89,
		0x70, 0x24, 0x89, 0x54, 0x88, 0x40, 0x8B, 0x50, 0x24, 0x42, 0x89, 0x50, 0x24, 0x8B, 0xCA, 0x8B,
		0x54, 0x24, 0x24, 0x89, 0x54, 0x88, 0x40, 0x8B, 0x48, 0x24, 0x8B, 0x54, 0x24, 0x28, 0x41, 0x89,
		0x48, 0x24, 0x89, 0x54, 0x88, 0x40, 0x8B, 0x4C, 0x24, 0x18, 0x49, 0x89, 0x48, 0x24, 0x8B, 0x44,
		0x24, 0x14, 0x85, 0xC0, 0x74, 0x25, 0x8B, 0x87, 0x3C, 0x05, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x12,
		0x33, 0xF6, 0x6A, 0x00, 0x56, 0x8B, 0xCF, 0xE8, 0x04, 0x02, 0x00, 0x00, 0x46, 0x83, 0xFE, 0x08,
		0x7C, 0xF0, 0x6A, 0x00, 0x8B, 0xCF, 0xE8, 0x55, 0x10, 0x00, 0x00, 0x5E, 0xB8, 0x01, 0x00, 0x00,
		0x00, 0x5F, 0xC2, 0x20, 0x00,
	};
	const BYTE kByIndexBare[] = {    // 0x4B0A10, 0x5D bytes
		0x8B, 0x44, 0x24, 0x04, 0x57, 0x8B, 0xF9, 0x50, 0xE8, 0xA3, 0xFE, 0xFF, 0xFF, 0x85, 0xC0, 0x7D,
		0x06, 0x33, 0xC0, 0x5F, 0xC2, 0x0C, 0x00, 0x8D, 0x0C, 0x80, 0x8D, 0x14, 0xC8, 0x8B, 0x44, 0x24,
		0x0C, 0x89, 0x44, 0x97, 0x3C, 0x8B, 0x44, 0x24, 0x10, 0x85, 0xC0, 0x74, 0x27, 0x8B, 0x87, 0x3C,
		0x05, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x14, 0x56, 0x33, 0xF6, 0x6A, 0x00, 0x56, 0x8B, 0xCF, 0xE8,
		0x4C, 0x03, 0x00, 0x00, 0x46, 0x83, 0xFE, 0x08, 0x7C, 0xF0, 0x5E, 0x6A, 0x00, 0x8B, 0xCF, 0xE8,
		0x9C, 0x11, 0x00, 0x00, 0xB8, 0x01, 0x00, 0x00, 0x00, 0x5F, 0xC2, 0x0C, 0x00,
	};
	const BYTE kQuery[] = {     // 0x4B0C40, 0xDF bytes
		0x8B, 0x44, 0x24, 0x04, 0x57, 0x8B, 0xF9, 0x50, 0xE8, 0x73, 0xFC, 0xFF, 0xFF, 0x85, 0xC0, 0x7D,
		0x06, 0x33, 0xC0, 0x5F, 0xC2, 0x14, 0x00, 0x8D, 0x0C, 0x80, 0x56, 0x55, 0x8B, 0x6C, 0x24, 0x14,
		0x8D, 0x14, 0xC8, 0x53, 0x85, 0xED, 0x8D, 0x34, 0x97, 0xC7, 0x46, 0x3C, 0x00, 0x00, 0x00, 0x00,
		0x74, 0x05, 0x8B, 0x55, 0x00, 0xEB, 0x02, 0x33, 0xD2, 0x8B, 0x5E, 0x24, 0x43, 0x8B, 0xCB, 0x89,
		0x5E, 0x24, 0x89, 0x54, 0x8E, 0x40, 0x8B, 0x4C, 0x24, 0x1C, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x11,
		0xEB, 0x02, 0x33, 0xD2, 0x8B, 0x5E, 0x24, 0x43, 0x8B, 0xCB, 0x89, 0x5E, 0x24, 0x89, 0x54, 0x8E,
		0x40, 0x8B, 0x4C, 0x24, 0x20, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x11, 0xEB, 0x02, 0x33, 0xD2, 0x8B,
		0x5E, 0x24, 0x43, 0x89, 0x5E, 0x24, 0x8B, 0xCB, 0x8B, 0x5C, 0x24, 0x24, 0x85, 0xDB, 0x89, 0x54,
		0x8E, 0x40, 0x74, 0x04, 0x8B, 0x13, 0xEB, 0x02, 0x33, 0xD2, 0x8B, 0x4E, 0x24, 0x6A, 0x00, 0x41,
		0x50, 0x89, 0x4E, 0x24, 0x89, 0x54, 0x8E, 0x40, 0x8B, 0xCF, 0xC7, 0x46, 0x24, 0x03, 0x00, 0x00,
		0x00, 0xE8, 0xBA, 0x00, 0x00, 0x00, 0x85, 0xED, 0x74, 0x06, 0x8B, 0x46, 0x40, 0x89, 0x45, 0x00,
		0x8B, 0x44, 0x24, 0x1C, 0x85, 0xC0, 0x74, 0x05, 0x8B, 0x4E, 0x44, 0x89, 0x08, 0x8B, 0x44, 0x24,
		0x20, 0x85, 0xC0, 0x74, 0x05, 0x8B, 0x56, 0x48, 0x89, 0x10, 0x85, 0xDB, 0x74, 0x05, 0x8B, 0x46,
		0x4C, 0x89, 0x03, 0x5B, 0x5D, 0x5E, 0xB8, 0x01, 0x00, 0x00, 0x00, 0x5F, 0xC2, 0x14, 0x00,
	};
	const BYTE kTick[] = {      // 0x4B0D60, 0x32 bytes
		0x53, 0x8B, 0x5C, 0x24, 0x08, 0x57, 0x8B, 0xF9, 0x8B, 0x87, 0x3C, 0x05, 0x00, 0x00, 0x85, 0xC0,
		0x74, 0x13, 0x56, 0x33, 0xF6, 0x53, 0x56, 0x8B, 0xCF, 0xE8, 0x22, 0x00, 0x00, 0x00, 0x46, 0x83,
		0xFE, 0x08, 0x7C, 0xF1, 0x5E, 0x53, 0x8B, 0xCF, 0xE8, 0x73, 0x0E, 0x00, 0x00, 0x5F, 0x5B, 0xC2,
		0x04, 0x00,
	};
#if LUA_ENABLE
	// The name's index among the file's scripts, -1 for a name it has not: whole, as the others. Not
	// replaced: ours runs it and answers for the names of kEngineNames a Lua unit's file has not.
	const BYTE kNameToIndex[] = {    // 0x4B07C0, 0x6B bytes
		0x8B, 0x49, 0x08, 0x53, 0x55, 0x33, 0xED, 0x8B, 0x41, 0x04, 0x56, 0x85, 0xC0, 0x57, 0x7E, 0x51,
		0x8B, 0x79, 0x1C, 0x8B, 0x37, 0x8B, 0x4C, 0x24, 0x14, 0x8A, 0x19, 0x8A, 0xD3, 0x3A, 0x1E, 0x75,
		0x1C, 0x84, 0xD2, 0x74, 0x14, 0x8A, 0x59, 0x01, 0x8A, 0xD3, 0x3A, 0x5E, 0x01, 0x75, 0x0E, 0x83,
		0xC1, 0x02, 0x83, 0xC6, 0x02, 0x84, 0xD2, 0x75, 0xE0, 0x33, 0xC9, 0xEB, 0x05, 0x1B, 0xC9, 0x83,
		0xD9, 0xFF, 0x85, 0xC9, 0x74, 0x12, 0x45, 0x83, 0xC7, 0x04, 0x3B, 0xE8, 0x7C, 0xC5, 0x83, 0xC8,
		0xFF, 0x5F, 0x5E, 0x5D, 0x5B, 0xC2, 0x04, 0x00, 0x8B, 0xC5, 0x5F, 0x5E, 0x5D, 0x5B, 0xC2, 0x04,
		0x00, 0x5F, 0x5E, 0x5D, 0x83, 0xC8, 0xFF, 0x5B, 0xC2, 0x04, 0x00,
	};
	// The two helpers that look a name up in the script's file and call the entry by index with what
	// they find, -1 for a name the file has not (0x4B0AC3, 0x4B0C13): whole, for the same reason. They
	// are not replaced: ours note the name and run them (WithWords(), QueryNamed()).
	const BYTE kByNameWords[] = {    // 0x4B0A70, 0x8F bytes: the start by name with words
		0x51, 0x8B, 0x41, 0x08, 0x53, 0x55, 0x33, 0xED, 0x8B, 0x58, 0x04, 0x56, 0x85, 0xDB, 0x57, 0x89,
		0x4C, 0x24, 0x10, 0x7E, 0x3E, 0x8B, 0x78, 0x1C, 0x8B, 0x37, 0x8B, 0x44, 0x24, 0x18, 0x8A, 0x08,
		0x8A, 0xD1, 0x3A, 0x0E, 0x75, 0x1C, 0x84, 0xD2, 0x74, 0x14, 0x8A, 0x48, 0x01, 0x8A, 0xD1, 0x3A,
		0x4E, 0x01, 0x75, 0x0E, 0x83, 0xC0, 0x02, 0x83, 0xC6, 0x02, 0x84, 0xD2, 0x75, 0xE0, 0x33, 0xC0,
		0xEB, 0x05, 0x1B, 0xC0, 0x83, 0xD8, 0xFF, 0x85, 0xC0, 0x74, 0x40, 0x45, 0x83, 0xC7, 0x04, 0x3B,
		0xEB, 0x7C, 0xC5, 0x83, 0xC8, 0xFF, 0x8B, 0x54, 0x24, 0x34, 0x8B, 0x4C, 0x24, 0x30, 0x52, 0x8B,
		0x54, 0x24, 0x30, 0x51, 0x8B, 0x4C, 0x24, 0x30, 0x52, 0x8B, 0x54, 0x24, 0x30, 0x51, 0x8B, 0x4C,
		0x24, 0x30, 0x52, 0x8B, 0x54, 0x24, 0x30, 0x51, 0x8B, 0x4C, 0x24, 0x28, 0x52, 0x50, 0xE8, 0x0D,
		0x00, 0x00, 0x00, 0x5F, 0x5E, 0x5D, 0x5B, 0x59, 0xC2, 0x20, 0x00, 0x8B, 0xC5, 0xEB, 0xC7,
	};
	const BYTE kQueryByName[] = {    // 0x4B0BC0, 0x80 bytes: the query by name
		0x51, 0x8B, 0x41, 0x08, 0x53, 0x55, 0x33, 0xED, 0x8B, 0x58, 0x04, 0x56, 0x85, 0xDB, 0x57, 0x89,
		0x4C, 0x24, 0x10, 0x7E, 0x3E, 0x8B, 0x78, 0x1C, 0x8B, 0x37, 0x8B, 0x44, 0x24, 0x18, 0x8A, 0x08,
		0x8A, 0xD1, 0x3A, 0x0E, 0x75, 0x1C, 0x84, 0xD2, 0x74, 0x14, 0x8A, 0x48, 0x01, 0x8A, 0xD1, 0x3A,
		0x4E, 0x01, 0x75, 0x0E, 0x83, 0xC0, 0x02, 0x83, 0xC6, 0x02, 0x84, 0xD2, 0x75, 0xE0, 0x33, 0xC0,
		0xEB, 0x05, 0x1B, 0xC0, 0x83, 0xD8, 0xFF, 0x85, 0xC0, 0x74, 0x31, 0x45, 0x83, 0xC7, 0x04, 0x3B,
		0xEB, 0x7C, 0xC5, 0x83, 0xC8, 0xFF, 0x8B, 0x54, 0x24, 0x28, 0x8B, 0x4C, 0x24, 0x24, 0x52, 0x8B,
		0x54, 0x24, 0x24, 0x51, 0x8B, 0x4C, 0x24, 0x24, 0x52, 0x51, 0x8B, 0x4C, 0x24, 0x20, 0x50, 0xE8,
		0x0C, 0x00, 0x00, 0x00, 0x5F, 0x5E, 0x5D, 0x5B, 0x59, 0xC2, 0x14, 0x00, 0x8B, 0xC5, 0xEB, 0xD6,
	};
#endif

	// The rest of the engine code CobVm.cpp follows or relies on, each range fingerprinted (FNV-1a) as
	// the stock exe has it, through each function's last instruction. RAND's draw 0x4B15E0 and RETURN's first five
	// bytes 0x4B19D0 are left out: the check build takes them (THE CHECK), and NotStock() compares them
	// on their own.
	const StockRange kMirrored[] = {
		{ 0x004B0610u, 0x038u, 0x8F643C86u, "the constructor" },
		{ 0x004B08C0u, 0x074u, 0x5D4B1F8Au, "the allocator" },
		{ 0x004B0DA0u, 0x0EFu, 0x871CFAE5u, "the runner's head and its dispatch" },
		{ 0x004B0E8Fu, 0x751u, 0x8B08FFA1u, "the runner's handlers to RAND's draw" },
		{ 0x004B15E5u, 0x3EBu, 0x6788B127u, "the runner's handlers to RETURN" },
		{ 0x004B19D5u, 0x21Du, 0x480BFBC5u, "the runner's handlers from RETURN" },
		{ 0x004B1C00u, 0x24Au, 0xE1E30932u, "the piece stepper" },
		{ 0x00480C30u, 0x273u, 0x78F8914Bu, "the piece slots of the vtable" },
		{ 0x00481140u, 0x1FCu, 0x54E072EBu, "the vtable's explode, made at any piece with BITMAPONLY" },
		{ 0x0043DEF0u, 0x167u, 0x39D78964u, "the explode's piece bound" },
		{ 0x0043E060u, 0x04Au, 0xCFFE8331u, "the explode's piece position" },
	};

	// ---- what an object carries --------------------------------------------------------------------

	// A script file as read: its program, the objects bound to it, and
	// whether the engine has released the file. Lives until both: released, and no object bound; a
	// file the engine releases while an object is bound to it is freed with it (ReleaseScript()). The
	// engine reads and releases script files at the level's load (0x42D8EF) and teardown (0x42DC3C),
	// with no unit alive, and in a console reload of one type (0x42D294, 0x42D275), on the game thread
	// that runs every entry [INFERRED]: never while an entry runs, so ProgramOf() reads `released`
	// without the lock.
	struct Script
	{
		Program* program;
		void* file;         // the engine's file, held past its release for the objects bound to it
		unsigned refs;
		bool released;
		bool stopped;       // EXACT stopped a thread of it, logged once
		char path[64];
#if LUA_ENABLE
		int lua;            // the type's Lua script (LuaUnits.h): its kind, 0 for none
		bool adopt;         // it began to run in play (ReloadLua()): the type's COB units pass to it
#endif
	};

	// Whether objects get records past the engine's eight. The check build compares every call with the
	// engine's interpreter, which has eight.
#if EXTRA_WEAPONS_ENABLE && !TDRAW_COB_VERIFY
#define COB_MORE_THREADS 1
	const unsigned kTailRecords = kSpareThreads;
#else
#define COB_MORE_THREADS 0
	const unsigned kTailRecords = 0;
#endif

	// After the object's engine bytes, 0x544, which VA_SIZE's push makes kObjectBytes + sizeof(Tail).
	struct Tail
	{
		Script* script;     // bound at the first entry, and counted in its refs
		uint16_t depth;     // entries on the object in progress, one inside another's call out
		uint8_t cover;      // made, or its records written by other code: covered again at the next entry
		uint8_t bound;      // the first entry looked its script up (Bind(), once): BOUND_RUNS or BOUND_IDLE
		Schedule schedule;
		int32_t* deep;      // a deep program's extension (CobVm::DeepBytes), from the first entry on
		Record* more;       // the records past the eighth, from the first entry on: `spare`, or in `block`
		uint32_t* block;    // an object with more than `spare` holds: their Vm::waits, then the records
		uint32_t threads;   // all the object's records, the engine's eight with them; 0 before the first entry
#if LUA_ENABLE
		LuaUnits::Unit* lua;    // the unit's Lua script, which then runs in place of the program
#endif
#if COB_MORE_THREADS
		Record spare[kTailRecords];
#endif
	};
	static_assert(sizeof(Tail) == 88 + 4 * LUA_ENABLE + kTailRecords * sizeof(Record), "a unit's tail grew: every unit pays for it");

	DWORD s_bytes;                              // the object with its tail: VA_SIZE's push
	__forceinline Tail* TailOf(unsigned char* cob) { return reinterpret_cast<Tail*>(cob + s_bytes - sizeof(Tail)); }

	// LAYOUT: whether the code CobVm follows is still the stock exe's at the first object made, as it was
	// at Install(); a DLL that patches after this one could change it. When it is not, every entry is
	// the engine's own.
	enum Layout { LAYOUT_UNKNOWN, LAYOUT_OURS, LAYOUT_ENGINE };
	volatile LONG s_layout = LAYOUT_UNKNOWN;

	CRITICAL_SECTION s_lock;                     // the scripts' map and refs: the loader and game threads
	std::unordered_map<const void*, Script*>* s_scripts;
	unsigned s_read, s_fast, s_logged;

	FunctionPatch g_byName("[CobInterpreter]", VA_BY_NAME, kByName, sizeof kByName);
	FunctionPatch g_byIndex("[CobInterpreter]", VA_BY_INDEX, kByIndex, sizeof kByIndex);
	FunctionPatch g_byIndexBare("[CobInterpreter]", VA_BY_INDEX_BARE, kByIndexBare, sizeof kByIndexBare);
	FunctionPatch g_query("[CobInterpreter]", VA_QUERY, kQuery, sizeof kQuery);
	FunctionPatch g_tick("[CobInterpreter]", VA_TICK, kTick, sizeof kTick);
#if LUA_ENABLE
	FunctionPatch g_withWords("[CobInterpreter]", VA_WITH_WORDS, kByNameWords, sizeof kByNameWords);
	FunctionPatch g_queryNamed("[CobInterpreter]", VA_QUERY_NAMED, kQueryByName, sizeof kQueryByName);
	FunctionPatch g_nameToIndex("[CobInterpreter]", VA_NAME_TO_INDEX, kNameToIndex, sizeof kNameToIndex);
	// The names the engine turns into an index before it starts the script (0x4B07C0 at 0x4385A2,
	// 0x43860F, 0x43A235 and in the start it tells the other machines of, 0x456213) and sends as
	// that index (the 0x10 message, 0x456190, 0x456200, 0x456290). A Lua unit's file that has not
	// the name gives it the index of the name here, after its own scripts: so the start reaches the
	// Lua script on this machine and, through the engine's own message, on every other. The order
	// is on the wire: add at the end only.
	const char* const kEngineNames[] = { "StartBuilding", "StopBuilding", "BeginTransport", "AimPrimary", "AimSecondary", "AimTertiary",
		// ExtraWeapons.cpp sends the aim of a weapon past the third by its name too
		"AimWeapon4", "AimWeapon5", "AimWeapon6", "AimWeapon7", "AimWeapon8", "AimWeapon9", "AimWeapon10", "AimWeapon11", "AimWeapon12",
		"AimWeapon13", "AimWeapon14", "AimWeapon15", "AimWeapon16" };
	// The name the engine is looking up, until the entry by index that follows at once takes it: a
	// name the .cob has not comes there as -1, and a Lua script may still have a function for it.
	const char* s_asked;
#endif

	std::unique_ptr<SingleHook> s_size, s_ctor, s_dtor, s_read_call, s_free_call, s_save, s_load;
	std::unique_ptr<InlineSingleHook> s_create_gate;
	BYTE s_size_bytes[4], s_ctor_rel[4], s_dtor_rel[4], s_read_rel[4], s_free_rel[4], s_save_rel[4], s_load_rel[4];

	typedef int  (__thiscall *ByNameFn)(void* cob, const char* name, uint32_t cb, int now);
	typedef int  (__thiscall *ByIndexFn)(void* cob, int idx, uint32_t cb, int now, int argc, int32_t a0, int32_t a1, int32_t a2,
		int32_t a3);
	typedef int  (__thiscall *ByIndexBareFn)(void* cob, int idx, uint32_t cb, int now);
	typedef int  (__thiscall *QueryFn)(void* cob, int idx, int32_t* p0, int32_t* p1, int32_t* p2, int32_t* p3);
	typedef void (__thiscall *TickFn)(void* cob, int32_t dt);
	typedef int  (__thiscall *WithWordsFn)(void* cob, const char* name, uint32_t cb, int now, int argc, int32_t a0, int32_t a1,
		int32_t a2, int32_t a3);
	typedef int  (__thiscall *QueryNamedFn)(void* cob, const char* name, int32_t* p0, int32_t* p1, int32_t* p2, int32_t* p3);
	typedef int  (__thiscall *NameToIndexFn)(void* cob, const char* name);
	typedef void* (__thiscall *CtorFn)(void* cob);
	typedef void (__thiscall *DtorFn)(void* cob);
	typedef void* (__stdcall *ReadFn)(const char* path, unsigned* size);
	typedef void (__cdecl *FreeFn)(void* block);
	typedef void* (__cdecl *AllocFn)(const char* name, unsigned bytes);
	typedef unsigned (__stdcall *LengthFn)(const char* path);
	typedef int  (__thiscall *StreamFn)(void* cob, SavedGameReader* saved);
	typedef int32_t (__stdcall *RandFn)(int32_t n);

	// ---- the engine's vtable, as the runner calls it -----------------------------------------------

	typedef int32_t (__thiscall *GetFn)(void* cob, int32_t id, int32_t a, int32_t b, int32_t c, int32_t d);
	typedef int32_t (__thiscall *Read1Fn)(void* cob, int32_t a);
	typedef int32_t (__thiscall *Read0Fn)(void* cob);
	typedef void (__thiscall *Effect1Fn)(void* cob, int32_t a);
	typedef void (__thiscall *Effect2Fn)(void* cob, int32_t a, int32_t b);
	typedef void (__thiscall *Effect3Fn)(void* cob, int32_t a, int32_t b, int32_t c);
	typedef void (__thiscall *DoneFn)(void* object, int32_t value);

	__forceinline void* Slot(const void* object, unsigned offset)
	{
		return (*static_cast<void* const* const*>(object))[offset / 4];
	}

	// Every effect through a vtable slot, as the runner calls it (0x4B12D8, 0x4B1B3A, 0x4B1B8D,
	// 0x4B1BB4, 0x4B1BD2), operands in the same order: whatever the slots do -- SET's state setter,
	// which starts scripts on this object run-later; TADR's recorder's getters and setters past index
	// 20 -- they do here. `fn` is the slot's function.
	void Commit(void* fn, void* cob, unsigned slot, int32_t a, int32_t b, int32_t c)
	{
		switch (slot)
		{
		case VT_ATTACH: reinterpret_cast<Effect3Fn>(fn)(cob, a, b, c); break;       // unit piece word
		case VT_DROP:   reinterpret_cast<Effect1Fn>(fn)(cob, a); break;             // unit
		default:        reinterpret_cast<Effect2Fn>(fn)(cob, a, b); break;          // SET id value; the emits piece type/flags
		}
	}

	// The one place a game on this build differs from the engine's, so it is said, once a script.
	void LogStopped(Script* s, uint32_t pc)
	{
		if (!s || s->stopped)
			return;
		s->stopped = true;
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: stopped a thread at word %u, where the engine's interpreter "
			"would reach memory that is not the unit's, call through a word a script wrote or never return", s->path, pc);
	}

	// THE UNIT BOUND. The engine's calls out take a script's unit id as an index into the unit
	// array with no bound: GET's UNIT_XZ, UNIT_Y and UNIT_HEIGHT (ids 9..11; 0x480875, 0x4808CF,
	// 0x48091C), ATTACH (0x48134E) and DROP (0x4813BE) scale its low 16 bits by 0x118 and read the slot,
	// and ATTACH and DROP go on to write the unit they found and send it to the other players (0x48AAC0).
	// The array is UnitArraySlots records (the count stored at 0x4854EF, the allocation sized from it at
	// 0x485515), so an id whose low 16 bits reach it is given as 0, which each reads as no unit
	// (0x480871, 0x48134A, 0x4813BA): the engine's own result for a unit that is not there.
	int32_t UnitId(int32_t id)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return ((uint32_t)id & 0xFFFFu) < ta->UnitArraySlots ? id : 0;
	}

	class GameHost : public Host
	{
	public:
		explicit GameHost(void* cob) : m_cob(cob) {}
		int32_t Get(int32_t id, int32_t a, int32_t b, int32_t c, int32_t d) override
		{
			if (id >= 9 && id <= 11)
				a = UnitId(a);
			return reinterpret_cast<GetFn>(Slot(m_cob, VT_GET))(m_cob, id, a, b, c, d);
		}
		int32_t Rand(int32_t n) override { return reinterpret_cast<RandFn>(VA_RAND)(n); }
		int32_t Cargo(int32_t id) override { return reinterpret_cast<Read1Fn>(Slot(m_cob, 0x48))(m_cob, id); }
		int32_t Carrier() override { return reinterpret_cast<Read0Fn>(Slot(m_cob, 0x4C))(m_cob); }
		void Done(uint32_t callback, int32_t value) override
		{
			SCRIPT_TRACE(Done(static_cast<unsigned char*>(m_cob), callback, value));
			void* object = reinterpret_cast<void*>(callback);
			reinterpret_cast<DoneFn>(Slot(object, 0))(object, value);
		}
		void Effect(unsigned slot, int32_t a, int32_t b, int32_t c) override
		{
			if (slot == VT_ATTACH || slot == VT_DROP)
				a = UnitId(a);
			if (slot == VT_EMIT_SFX || slot == VT_EXPLODE)
				SCRIPT_TRACE(Line(static_cast<unsigned char*>(m_cob), "%c %d %d", slot == VT_EMIT_SFX ? 'E' : 'X', a, b));
			else if (slot == VT_SET)
				SCRIPT_TRACE(Line(static_cast<unsigned char*>(m_cob), "S %d %d", a, b));
			else if (slot == VT_ATTACH)             // not the unit's number: a twin carries another
				SCRIPT_TRACE(Line(static_cast<unsigned char*>(m_cob), "A %d %d", a ? 1 : 0, b));
			else if (slot == VT_DROP)
				SCRIPT_TRACE(Line(static_cast<unsigned char*>(m_cob), "O %d", a ? 1 : 0));
			Commit(Slot(m_cob, slot), m_cob, slot, a, b, c);
		}
		void Stopped(uint32_t pc) override { LogStopped(TailOf(static_cast<unsigned char*>(m_cob))->script, pc); }
	private:
		void* m_cob;
	};

	// ---- the scripts ---------------------------------------------------------------------------------

	// The first few scripts whose objects run EXACT for good, and why.
	void LogExact(const char* path, const char* why)
	{
		if (s_logged >= 20)
			return;
		s_logged++;
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s runs EXACT: %s", path, why);
	}

	// The script mapped at `blob`, null when none. Under s_lock.
	Script* Find(const void* blob)
	{
		auto it = s_scripts->find(blob);
		return it == s_scripts->end() ? nullptr : it->second;
	}

	void Drop(Script* s)
	{
		if (s->released && !s->refs)
		{
			if (s->file)
				reinterpret_cast<FreeFn>(VA_FREE)(s->file);
			Free(s->program);
#if LUA_ENABLE
			if (s->lua)
				LuaUnits::DropKind(s->lua);
#endif
			delete s;
		}
	}

	// The script mapped at `blob`, if any, unmapped and released: freed now, or by the last object
	// bound to it. Under s_lock.
	void Retire(const void* blob)
	{
		Script* s = Find(blob);
		if (!s)
			return;
		s_scripts->erase(blob);
		s->released = true;
		Drop(s);
	}

	// ---- a refused script's unit type -------------------------------------------------------------
	// A unit made without a script has no COB object (0x485D6C skips the setup), and the engine reads
	// through that null pointer without a test as the unit is made (0x49E070 at 0x4860AC, which calls
	// 0x43E2E0 at 0x49E0F6, which calls 0x4B0BC0 at 0x43E32C, into 0x4B0BC1), at its first weapon start
	// (0x406823 into 0x4B0A71) and at its death (0x4865B8 into 0x4B0BC1). So the type of a script
	// ReadScript() refuses is disabled: the create 0x485F50 refuses it at its availability test (CreateGate()), for every
	// caller but one. Its eleven callers: the four builders (0x4028EA, 0x403D5B, 0x405104, 0x41409B) hand
	// the null to 0x489690, which stores it, and test what it stored, and say "Unable to create any more
	// units." (0x501310, through 0x47F780): the mobile builders retry after 300 ticks (0x40290C), the
	// factory keeps the order (0x4140BD), so the type stays in the build menus and a build of it stalls.
	// The saved game, the map's placed units and the capture test it (0x48718E, 0x488462, 0x488700);
	// 0x41794F, 0x497002 and 0x4977BB keep no result; TADR's and the recorder's own creates test it. The
	// one that does not: 0x4653D9 in 0x464F80, which places the local player's units, reads
	// [result+0xEC] at 0x465414; for it the type is made as the engine makes it, with no COB object, and
	// that unit crashes the game as it does on the engine's interpreter. The mark is ours, not that bit:
	// without it the console reload passes the type by (0x42D224), so a repaired script could not be read
	// again, and the create could not let that one caller through.
	// The network's create 0x4861D0 makes a unit without the test: a peer on this build never sends one
	// of a disabled type. A type is a 16-bit index (0x485F82), so s_disabled bounds every index. Every
	// read of a type's script clears its mark first (ReadScript()), and a level load reads every type's
	// (0x42D6C2..0x42D917), as a console reload reads its one type's (0x42D294): so a mark tells only
	// how the current game's read went.
	volatile BYTE s_disabled[0x10000];
	struct Notice { unsigned type; char file[64]; const char* why; };   // the file's name and why, as the chat shows them
	Notice s_notices[16];                   // the types disabled since the last notice, under s_lock
	unsigned s_noticed, s_unlisted;
	volatile LONG s_unannounced;

	const char* FileName(const char* path)
	{
		const char* name = path;
		for (const char* c = path; *c; c++)
			if (*c == '\\' || *c == '/')
				name = c + 1;
		return name;
	}

	const unsigned kNoType = ~0u;

	// Whether the path is in the unit scripts' folder, as 0x4290F0 builds it for the level load (0x42D8E5)
	// and the console reload (0x42D28A): scripts\, or scripts-<language>\ where the game has a language
	// and that file exists (0x503378, "%s-%s\%s"). The folder's name is the exe's own string, which both
	// push and a mod can rename, as Escalation does units. The recorder loads a map's mission script, the
	// map's path with .cob, through the same 0x4B2450 (MapExtensions.pas, InitMapMissions): no type's.
	bool InScripts(const char* path)
	{
		const char* folder = reinterpret_cast<const char*>(VA_SCRIPTS);
		const size_t len = strlen(folder);
		return !_strnicmp(path, folder, len) && (path[len] == '\\' || path[len] == '-');
	}

	// The unit loader reads scripts\<UnitName>.cob for each type in turn (0x42D8D2..0x42D8EF), with that
	// type's definition already read: the type is the one whose UnitName the path's file name is. A file
	// outside that folder is no type's, whatever its name (a map can have a unit's).
	unsigned TypeOf(const char* path)
	{
		if (!InScripts(path))
			return kNoType;
		const char* name = FileName(path);
		const char* dot = strrchr(name, '.');
		const size_t len = dot ? (size_t)(dot - name) : strlen(name);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const unsigned count = ta && ta->UnitDef ? ta->UNITINFOCount : 0;
		for (unsigned i = 0; i < count && i < _countof(s_disabled); i++)
		{
			const char* unit = ta->UnitDef[i].UnitName;
			if (len < sizeof ta->UnitDef[i].UnitName && !_strnicmp(unit, name, len) && !unit[len])
				return i;
		}
		return kNoType;
	}

	void Disable(unsigned type, const char* path, const char* why)
	{
		if (type == kNoType)
		{
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: not the script of a unit type; none disabled", path);
			return;
		}
		s_disabled[type] = 1;
		EnterCriticalSection(&s_lock);
		if (s_noticed < _countof(s_notices))
		{
			s_notices[s_noticed].type = type;
			strncpy_s(s_notices[s_noticed].file, FileName(path), _TRUNCATE);
			s_notices[s_noticed].why = why;
			s_noticed++;
		}
		else
			s_unlisted++;
		LeaveCriticalSection(&s_lock);
		InterlockedExchange(&s_unannounced, 1);
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: unit type %u (%.32s) disabled", path, type,
			(*TAmainStruct_PtrPtr)->UnitDef[type].UnitName);
	}

	// At 0x485FA0, eax the type's definition and si the type (0x485F82..0x485F9A), and the create's
	// return address past its five pushes (0x485F50..0x485F63).
	int __stdcall CreateGate(PInlineX86StackBuffer b)
	{
		const DWORD kUntestedReturn = VA_UNTESTED_CREATE + 5;
		const UnitDefStruct* def = reinterpret_cast<const UnitDefStruct*>(b->Eax);
		if (s_disabled[b->Esi & 0xFFFFu] && !def->cobDataPtr && *reinterpret_cast<const DWORD*>(b->Esp + 0x14) != kUntestedReturn)
		{
			b->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_CREATE_REFUSED);
			return X86STRACKBUFFERCHANGE;
		}
		return 0;
	}

	// The types disabled since the last notice, in the chat of this machine alone (NewChatText's system
	// line, as PlayerMute's notices), from the first unit tick of the game: the game thread, in play.
	void Announce()
	{
		if (!InterlockedExchange(&s_unannounced, 0))
			return;
		Notice notices[_countof(s_notices)];
		EnterCriticalSection(&s_lock);
		const unsigned noticed = s_noticed, unlisted = s_unlisted;
		memcpy(notices, s_notices, noticed * sizeof *notices);
		s_noticed = s_unlisted = 0;
		LeaveCriticalSection(&s_lock);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		char line[64];                      // NewChatText keeps 63 characters a line
		for (unsigned i = 0; i < noticed; i++)
		{
			if (!ta || !ta->UnitDef || notices[i].type >= ta->UNITINFOCount)
				continue;
			const UnitDefStruct& d = ta->UnitDef[notices[i].type];
			_snprintf_s(line, _TRUNCATE, "%.24s (%.24s) disabled:", d.Name, d.UnitName);
			NewChatText(line, 1, 0, 10);
			_snprintf_s(line, _TRUNCATE, "its script %.32s %s", notices[i].file, notices[i].why);
			NewChatText(line, 1, 0, 10);
		}
		if (unlisted)
		{
			_snprintf_s(line, _TRUNCATE, "and %u more unit types (see tdrawlog.txt)", unlisted);
			NewChatText(line, 1, 0, 10);
		}
	}

#if LUA_ENABLE
	// ---- a unit type with a Lua script and no .cob ---------------------------------------------------
	// A unit of a type without a script has no COB object, and the engine reads through that null at
	// the unit's first weapon start and at its death (above). So a type with scripts\NAME.lua and no
	// .cob is given a script made here, as a file of its own would be read: the model's pieces under
	// their names, and one function, Killed, that leaves the first wreck (the engine stores no answer
	// of its own for a script without it: 0x4865B5 reads back what its stack held). The type's Lua
	// script is then loaded as any other's, and runs every unit; where it does not run (a file with a
	// mistake, a network game) the units stand still, and die as other units do.
	const unsigned kMadePieces = 1024;
	bool s_sharing;                             // the read is of a second copy of a script, for ShareLua()
	unsigned s_madeBytes;                       // the made script's size, for the length the load asks next (0x4B2470)
	std::unique_ptr<SingleHook> s_length;
	BYTE s_length_rel[4];

	uint32_t FileWord(const unsigned char* at) { uint32_t v; memcpy(&v, at, 4); return v; }
	template <class T> T FileOffset(uint32_t at) { return reinterpret_cast<T>(static_cast<uintptr_t>(at)); }     // a pointer of a file not yet loaded

	// The pieces of a model's file by where their names are in it: the tree from the file's first
	// object, an object's name, its next and its first child each an offset in the file, where the
	// loaded model has its Model3DONode's pointers (the load makes the file's objects into them in
	// place). 0 for a file that is not such a tree, or has more than `room` pieces.
	const uint32_t kNodeName = ModelFile::kOffName, kNodeNext = ModelFile::kOffSibling, kNodeChild = ModelFile::kOffChild;
	static_assert(ModelFile::kOffName == offsetof(Model3DONode, pNameStr) && ModelFile::kOffSibling == offsetof(Model3DONode, pSibling)
		&& ModelFile::kOffChild == offsetof(Model3DONode, pChild), "the loaded model's pieces are its file's, made in place");
	unsigned ModelNames(const unsigned char* model, unsigned size, uint32_t* at, unsigned room)
	{
		uint32_t todo[64];
		unsigned depth = 0, count = 0;
		todo[depth++] = 0;
		while (depth)
		{
			const uint32_t object = todo[--depth];
			if (object > size || size - object < kNodeChild + 4 || count == room)     // a loop in the file ends here too
				return 0;
			const uint32_t name = FileWord(model + object + kNodeName), next = FileWord(model + object + kNodeNext),
				child = FileWord(model + object + kNodeChild);
			if (name >= size || !memchr(model + name, 0, size - name) || depth + 2 > _countof(todo))
				return 0;
			at[count++] = name;
			if (next)
				todo[depth++] = next;
			if (child)
				todo[depth++] = child;      // an object's pieces before its next
		}
		return count;
	}

	void* MakeScript(unsigned type, const char* path, unsigned* size)
	{
		static const uint32_t kKilled[] = {     // Killed(severity, corpsetype) { corpsetype = 1; }
			0x10022000u, 0x10022000u, 0x10021001u, 1, 0x10023002u, 1, 0x10021001u, 0, 0x10065000u };
		static const char kName[] = "Killed";
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const char* dot = strrchr(path, '.');
		char file[128];
		if (type == kNoType || !dot || s_layout == LAYOUT_ENGINE || !s_length)
			return nullptr;
		if (_snprintf_s(file, _TRUNCATE, "%.*s.lua", (int)(dot - path), path) < 0)
			return nullptr;
		void* lua = LuaUnits::ReadScript(file, nullptr);
		if (!lua)
			return nullptr;
		reinterpret_cast<FreeFn>(VA_FREE)(lua);
		const UnitDefStruct& def = ta->UnitDef[type];
		unsigned modelSize = 0;
		_snprintf_s(file, _TRUNCATE, "objects3d\\%.*s.3do", (int)sizeof def.ObjectName, def.ObjectName);
		unsigned char* model = static_cast<unsigned char*>(reinterpret_cast<ReadFn>(VA_READ)(file, &modelSize));
		uint32_t* at = model ? new (std::nothrow) uint32_t[kMadePieces] : nullptr;
		const unsigned pieces = at ? ModelNames(model, modelSize, at, kMadePieces) : 0;
		unsigned char* blob = nullptr;
		if (pieces)
		{
			// objects of a file can share one name, however long: a sum past 32 bits would make the block too small
			const unsigned kMostText = 16u << 20;
			unsigned text = sizeof kName;
			for (unsigned i = 0; i < pieces && text <= kMostText; i++)
				text += (unsigned)strlen(reinterpret_cast<const char*>(model + at[i])) + 1;
			// Scriptor's order: the header, the code, the entries, the script names, the piece names, the texts
			const unsigned code = sizeof(CobHeader), entries = code + sizeof kKilled, names = entries + 4, pieceNames = names + 4,
				texts = pieceNames + 4 * pieces, bytes = (texts + text + 3) & ~3u;
			blob = text <= kMostText ? static_cast<unsigned char*>(reinterpret_cast<AllocFn>(VA_ALLOC)(path, bytes)) : nullptr;
			if (blob)
			{
				memset(blob, 0, bytes);
				// The file's header is the loaded one's (CobHeader) but for its pointers, offsets from the file's
				// first byte until the load adds the block's address to each (0x4B24A7..0x4B250D).
				CobHeader header = {};
				header.Version = 4;
				header.MethodCount = 1;
				header.PieceCount = (int)pieces;
				header.BytecodeLength = _countof(kKilled);
				header.MethodEntryPoints = FileOffset<unsigned*>(entries);
				header.MethodNameOffsets = FileOffset<char**>(names);
				header.PieceNameOffsets = FileOffset<char**>(pieceNames);
				header.ByteCodeStart = FileOffset<unsigned char*>(code);
				header.Sounds = FileOffset<unsigned*>(texts);
				memcpy(blob, &header, sizeof header);
				memcpy(blob + code, kKilled, sizeof kKilled);
				uint32_t where = texts;
				memcpy(blob + names, &where, 4);
				memcpy(blob + where, kName, sizeof kName);
				where += sizeof kName;
				for (unsigned i = 0; i < pieces; i++)
				{
					const char* name = reinterpret_cast<const char*>(model + at[i]);
					memcpy(blob + pieceNames + 4 * i, &where, 4);
					memcpy(blob + where, name, strlen(name) + 1);
					where += (unsigned)strlen(name) + 1;
				}
				*size = s_madeBytes = bytes;
			}
		}
		delete[] at;
		if (model)
			reinterpret_cast<FreeFn>(VA_FREE)(model);
		if (blob)
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: no such file, and the type has a Lua script: a script with the %u pieces of %s is made for it",
				path, pieces, file);
		else
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: no such file, and the type has a Lua script, but %s gives no pieces: the type has no script",
				path, file);
		return blob;
	}

	// The load's question after its read: the made script's length, which no file has.
	unsigned __stdcall ScriptLength(const char* path)
	{
		const unsigned made = s_madeBytes;
		s_madeBytes = 0;
		return made ? made : reinterpret_cast<LengthFn>(VA_LENGTH)(path);
	}
#endif

	// 0x4B2450's read, made with the size the engine reads past: the file is validated before the load
	// relocates it.
	void* __stdcall ReadScript(const char* path, unsigned* unused)
	{
		(void)unused;
		const unsigned type = TypeOf(path);
		if (type != kNoType)
			s_disabled[type] = 0;
		unsigned size = 0;
		void* blob = reinterpret_cast<ReadFn>(VA_READ)(path, &size);
#if LUA_ENABLE
		s_madeBytes = 0;
		if (!blob)
			blob = MakeScript(type, path, &size);
#endif
		if (!blob)
		{
			// No file: the engine's unit has no script either, and the game crashes as it is made. MEASURED
			// 2026-12-21 with a kbot, a solar collector, a metal store, a mine and a factory, all at
			// 0x4B0BC1. Mods ship such types on purpose, for what is bought and never made, so only the
			// log tells.
			if (type != kNoType)
			{
				s_disabled[type] = 1;
				IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s is not there: unit type %u cannot be made", path, type);
			}
			return blob;
		}
		EnterCriticalSection(&s_lock);
		Retire(blob);                       // a script still mapped here is another file's, freed unreleased
		LeaveCriticalSection(&s_lock);
		// A file Loadable() refuses is not handed to the load: null is what a missing file gives
		// (0x4B2463), so its unit type has no script, and is disabled (Disable()).
		if (!Loadable(blob, size))
		{
			reinterpret_cast<FreeFn>(VA_FREE)(blob);
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: its tables or code lie outside the file, over its "
				"header or misaligned, a name lies outside it or under a relocated word, a relocated word is shared, "
				"or it counts past the limits (CobVm.h, Loadable()); not loaded", path);
			Disable(type, path, "is invalid");
			return nullptr;
		}
		char why[96];
		Program* p = Load(blob, size, why, sizeof why);      // past Loadable(), null only without memory
		Script* s = p ? new (std::nothrow) Script() : nullptr;
		bool mapped = false;
		if (s)
		{
			s->program = p;
			strncpy_s(s->path, sizeof s->path, path, _TRUNCATE);
			EnterCriticalSection(&s_lock);
			try                             // the map's node: no exception leaves the engine's call
			{
				(*s_scripts)[blob] = s;
				mapped = true;
				s_read++;
				if (p->fast)
					s_fast++;
			}
			catch (const std::bad_alloc&) {}
			LeaveCriticalSection(&s_lock);
		}
		// Unmapped, the file could not be held for its objects past the engine's release (ReleaseScript()),
		// so it is refused as an invalid one is.
		if (!mapped)
		{
			delete s;
			Free(p);
			reinterpret_cast<FreeFn>(VA_FREE)(blob);
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: no memory to load it; not loaded", path);
			Disable(type, path, "found no memory");
			return nullptr;
		}
		if (!p->fast)
			LogExact(path, why);
#if LUA_ENABLE
		if (type != kNoType && s_layout != LAYOUT_ENGINE && !s_sharing)       // the engine's interpreter gives no unit a Lua script
			s->lua = LuaUnits::LoadKind(path, blob, p->pieces, false);
#endif
		return blob;
	}

	// 0x4B2540's free of the file. An object still bound to it (a console reload of its type) runs no
	// thread from its next entry, and the file lives until the last such object is destroyed: the engine's
	// own helpers 0x4B0A70 and 0x4B0BC0 read the object's file (+0x08) for its names (0x4B0A71, 0x4B0A85),
	// at a weapon start or a death, where the engine's interpreter reads the freed file. A file read while
	// the layout is the engine's is bound to no object (Cover()) and freed here, as the engine frees it.
	void __cdecl ReleaseScript(void* blob)
	{
		EnterCriticalSection(&s_lock);
		Script* s = Find(blob);
		const bool held = s && s->refs;     // decided here: Retire() can delete s
		if (held)
			s->file = blob;
		Retire(blob);
		LeaveCriticalSection(&s_lock);
		if (!held)
			reinterpret_cast<FreeFn>(VA_FREE)(blob);
	}

	// ---- the objects ---------------------------------------------------------------------------------

	// The first mirrored range, entry (past its JMP) or site that is not the stock one, null when all
	// are. Run at Install() and at the first object made, before any entry: the check build's own
	// sites (PlaceSites()) are never in place then.
	const char* NotStock()
	{
		if (const StockRange* changed = FirstNotStock(kMirrored, _countof(kMirrored)))
			return changed->what;
		const struct { DWORD at; const BYTE* stock; DWORD len; const char* what; } entries[] = {
			{ VA_BY_NAME, kByName, sizeof kByName, "the start by name" },
			{ VA_BY_INDEX, kByIndex, sizeof kByIndex, "the start by index" },
			{ VA_BY_INDEX_BARE, kByIndexBare, sizeof kByIndexBare, "the start by index without words" },
			{ VA_QUERY, kQuery, sizeof kQuery, "the query" },
			{ VA_TICK, kTick, sizeof kTick, "DoScriptsNow" },
		};
		for (const auto& e : entries)
			if (std::memcmp(reinterpret_cast<const BYTE*>(e.at) + 5, e.stock + 5, e.len - 5))
				return e.what;
		if (std::memcmp(reinterpret_cast<const void*>(0x00485D8Du), kVtableStore, sizeof kVtableStore))
			return "the vtable's store";
		if (std::memcmp(reinterpret_cast<const void*>(VA_VTABLE), kVtable, sizeof kVtable))
			return "the COB vtable";
		if (!CallsTo(VA_RAND_CALL, VA_RAND) || std::memcmp(reinterpret_cast<const void*>(VA_RETURN), kReturn, sizeof kReturn))
			return "RAND's draw or RETURN";
		return nullptr;
	}

	// The constructor's call: the engine's constructor, then the tail.
	void* __fastcall Construct(unsigned char* cob, void*)
	{
		void* r = reinterpret_cast<CtorFn>(VA_CTOR)(cob);
		if (s_layout == LAYOUT_UNKNOWN)
		{
			const char* changed = NotStock();
			if (!changed && *reinterpret_cast<const DWORD*>(VA_SIZE) != s_bytes)
				changed = "the object's size";
			InterlockedExchange(&s_layout, changed ? LAYOUT_ENGINE : LAYOUT_OURS);
			if (changed)
			{
				IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s is no longer the stock code; the engine's interpreter runs every "
					"script", changed);
			}
		}
		if (s_layout == LAYOUT_OURS)
		{
			Tail* t = TailOf(cob);
			*t = Tail();
			t->cover = 1;
		}
		return r;
	}

	// The deleting destructor's body: the object's ref on its script let go first.
	void __fastcall Destruct(unsigned char* cob, void*)
	{
		SCRIPT_TRACE(Gone(cob));
		if (s_layout == LAYOUT_OURS)
		{
			Tail* t = TailOf(cob);
#if LUA_ENABLE
			if (t->lua)                     // before its script, whose last ref lets the Lua kind go
				LuaUnits::Destroy(t->lua);
			t->lua = nullptr;
			LuaUnits::Gone(CobInterpreter::UnitOf(cob));
#endif
			if (t->script)
			{
				EnterCriticalSection(&s_lock);
				t->script->refs--;
				Drop(t->script);
				LeaveCriticalSection(&s_lock);
				t->script = nullptr;
			}
			free(t->deep);
			t->deep = nullptr;
			free(t->block);
			t->block = nullptr;
			t->more = nullptr;
		}
		reinterpret_cast<DtorFn>(VA_DTOR)(cob);
	}

	// Whether the engine made the object's statics and animation blocks: 0x4B0720 takes them from the
	// heap (0x4B074E, 0x4B0769) and stores what it got, null when the heap had none. The engine's
	// interpreter runs such an object until an instruction reaches the missing block.
	bool HasBlocks(const unsigned char* cob, const Program* p)
	{
		return !p || ((!p->statics || *reinterpret_cast<void* const*>(cob + kStatics)) &&
			(!p->pieces || *reinterpret_cast<void* const*>(cob + kAnim)));
	}

	// At the object's first entry, once: its script, by the file the engine loaded for it -- the file
	// 0x4B0720 attached, since the unit's setup 0x485D40 makes that first entry (Create, 0x485DE6) in
	// straight-line code after the attach (0x485DAC), with only the model's build between; the
	// recorder's splice at 0x485DE1 resumes at 0x485DE6. Every object bound holds its file
	// (ReleaseScript()); one without the blocks its file counts runs no thread of it, since every bound
	// here takes the file's counts.
	enum Bound : uint8_t { BOUND_NOT, BOUND_RUNS, BOUND_IDLE };   // IDLE: no script, or without its blocks
	void Bind(unsigned char* cob, Tail* t)
	{
		const void* blob = *reinterpret_cast<void* const*>(cob + kFile);
		EnterCriticalSection(&s_lock);
		Script* s = Find(blob);
		t->bound = s && HasBlocks(cob, s->program) ? BOUND_RUNS : BOUND_IDLE;
		if (s)
		{
			s->refs++;
			t->script = s;
		}
		LeaveCriticalSection(&s_lock);
#if LUA_ENABLE
		if (t->bound == BOUND_RUNS && s->lua)
			t->lua = LuaUnits::Create(s->lua, cob, s->program->pieces);
#endif
	}

	// The program the object runs; null when the object has no script or lacks its blocks (Bind()), or
	// the engine released the file, whose objects then run no thread.
	__forceinline const Program* ProgramOf(const Tail* t)
	{
		return t->bound == BOUND_RUNS && !t->script->released ? t->script->program : nullptr;
	}

	// The object's records past the eighth, made once, zeroed (free). Where the heap has no room for the
	// block the object keeps the tail's two: like every allocation that fails here, that machine then
	// runs differently from its peers.
	void MakeThreads(Tail* t, const Program* p)
	{
		t->threads = kThreads;
#if COB_MORE_THREADS
		t->more = t->spare;
		t->threads = kThreads + kTailRecords;
		const unsigned past = p->threads - kThreads;
		if (past <= kTailRecords)
			return;
		t->block = static_cast<uint32_t*>(calloc(past, sizeof(uint32_t) + sizeof(Record)));
		if (!t->block)
			return;
		t->more = reinterpret_cast<Record*>(t->block + past);
		t->threads = p->threads;
#else
		(void)p;
#endif
	}

	__forceinline Vm VmOf(unsigned char* cob, Tail* t, const Program* p, Host* host)
	{
		Vm vm = { cob, p, &t->schedule, host, t->deep, t->more, t->block, t->threads };
		return vm;
	}

	// FAST when the program runs on the object as it is (CobVm::Uncovered), EXACT otherwise. A deep
	// program's extension is made here, once, zeroed, so a word read before it is written reads the same
	// on every machine. Without one the object runs EXACT and stops a thread at its 33rd word: a machine
	// whose heap is exhausted runs differently from its peers here, as it does at Load()'s proof and
	// ReadScript()'s map, and wherever the engine's own allocations fail.
	void Cover(unsigned char* cob, Tail* t)
	{
		t->cover = 0;
		if (t->bound == BOUND_NOT)
			Bind(cob, t);
		const Program* p = ProgramOf(t);
		if (p && !t->threads)
			MakeThreads(t, p);
		if (p && p->deep && !t->deep)
			t->deep = static_cast<int32_t*>(calloc(1, DeepBytes(*p, t->threads)));
		const Vm vm = VmOf(cob, t, p, nullptr);
		const char* why = p ? Uncovered(vm) : "no program";
		if (why && !t->schedule.exact)
			HandOver(vm);
		t->schedule.exact = why ? 1 : 0;
	}

	// ---- the entries -------------------------------------------------------------------------------

	enum EntryPoint : char { BY_NAME = 'n', BY_INDEX = 'i', BY_INDEX_BARE = 'b', QUERY = 'q', TICK = 't' };

	// One entry call, as the engine's entry takes it.
	struct Call
	{
		EntryPoint kind;
		const char* name;
		int idx;
		uint32_t cb;
		int now, argc;
		int32_t args[4];
		int32_t* p[4];      // the query's words
		int32_t dt;
	};

	int Engine(unsigned char* cob, const Call& k)
	{
		switch (k.kind)
		{
		case BY_NAME: return reinterpret_cast<ByNameFn>(g_byName.Engine())(cob, k.name, k.cb, k.now);
		case BY_INDEX: return reinterpret_cast<ByIndexFn>(g_byIndex.Engine())(cob, k.idx, k.cb, k.now, k.argc, k.args[0], k.args[1],
			k.args[2], k.args[3]);
		case BY_INDEX_BARE: return reinterpret_cast<ByIndexBareFn>(g_byIndexBare.Engine())(cob, k.idx, k.cb, k.now);
		case QUERY: return reinterpret_cast<QueryFn>(g_query.Engine())(cob, k.idx, k.p[0], k.p[1], k.p[2], k.p[3]);
		default: reinterpret_cast<TickFn>(g_tick.Engine())(cob, k.dt); return 0;
		}
	}

	// The words a query passes: 0 for a null pointer (0x4B0C64..)
	void QueryIn(const Call& k, int32_t io[4])
	{
		for (int i = 0; i < 4; i++)
			io[i] = k.p[i] ? *k.p[i] : 0;
	}

	// The call on CobVm; a query's four words in and out through io. For a tick, 1 when it rested.
	int Core(const Vm& vm, const Call& k, int32_t io[4])
	{
		switch (k.kind)
		{
		case BY_NAME: return Start(vm, Index(*vm.program, k.name), k.cb, k.now, 0, nullptr);
		case BY_INDEX: return Start(vm, k.idx, k.cb, k.now, k.argc, k.args);
		case BY_INDEX_BARE: return Start(vm, k.idx, k.cb, k.now, 0, nullptr);
		case QUERY: return Query(vm, k.idx, io);
		default: return Tick(vm, k.dt);
		}
	}

	// An entry made from inside a call out of one of the object's records (SET's state setter 0x480B20
	// starts scripts through 0x4B0940; a recorder getter) may run that record again from the instruction
	// in progress, as the engine's interpreter does, with words the proof did not count: the object runs
	// EXACT from then on, the record in progress included, and is covered again at its next outermost
	// entry. So is one that runs EXACT, to go back to FAST as soon as the proof covers it again.
	__forceinline Tail* Enter(unsigned char* cob)
	{
		Tail* t = TailOf(cob);
		if (t->depth++)
		{
			t->cover = 1;
			t->schedule.exact = 1;
		}
		else if (t->cover | t->schedule.exact)
			Cover(cob, t);
		return t;
	}

	__forceinline void Leave(Tail* t)
	{
		t->depth--;
	}

	// The call on this interpreter; with no program, refused as a full pool refuses it (0x4B0B11).
	int OnCore(unsigned char* cob, Tail* t, const Call& k)
	{
		GameHost host(cob);
		const Program* p = ProgramOf(t);
		if (!p)
		{
			if (k.kind == BY_INDEX && k.cb)
				host.Done(k.cb, 0);
			return 0;
		}
		int32_t io[4];
		if (k.kind == QUERY)
			QueryIn(k, io);
		const int r = Core(VmOf(cob, t, p, &host), k, io);
		if (k.kind == QUERY && r)
			for (int i = 0; i < 4; i++)
				if (k.p[i])
					*k.p[i] = io[i];
		return r;
	}

#if TDRAW_COB_VERIFY
	int Checked(unsigned char* cob, Tail* t, const Call& k);
#endif

#if LUA_ENABLE
	// The call on the unit's Lua script (LuaUnits.h), by the name the .cob has at the index. A start
	// the script has nothing for is refused as a full pool refuses it (CobVm::Start): 0x4B0B00's
	// reports 0 at once, the others call nothing.
	int OnLua(unsigned char* cob, Tail* t, const Call& k)
	{
		const Program* p = t->script->program;
		// A name the .cob has not reaches the Lua script too, when the engine asked by name (s_asked).
		const char* name = k.kind == BY_NAME ? k.name : (uint32_t)k.idx < p->scripts ? p->names[k.idx]
			: (uint32_t)k.idx - p->scripts < _countof(kEngineNames) ? kEngineNames[(uint32_t)k.idx - p->scripts] : k.name;
		if (k.kind == TICK)
		{
			LuaUnits::Tick(t->lua);
			return 0;
		}
		if (k.kind == QUERY)
		{
			int32_t io[4];
			QueryIn(k, io);
			const int r = name ? LuaUnits::Query(t->lua, name, io) : 0;
			for (int i = 0; r && i < 4; i++)
				if (k.p[i])
					*k.p[i] = io[i];
			return r;
		}
		const int r = name ? LuaUnits::Start(t->lua, name, k.kind == BY_INDEX ? k.argc : 0, k.args, k.cb, k.now) : 0;
		if (!r && k.kind == BY_INDEX && k.cb)
			GameHost(cob).Done(k.cb, 0);
		return r;
	}

	// A unit that runs its type's COB program, at a tick after the type's Lua script began to run in
	// play: its threads end where they are, without their answers, as a signal ends them; its pieces
	// go to rest, and the Lua script starts through Create.
	void Adopt(unsigned char* cob, Tail* t)
	{
		const Script* s = t->script;
		if (t->depth != 1 || t->bound != BOUND_RUNS || s->released)
			return;
		t->lua = LuaUnits::Create(s->lua, cob, s->program->pieces);
		if (!t->lua)
			return;
		memset(cob + kRecords, 0, kThreads * kRecordBytes);
		*reinterpret_cast<uint32_t*>(cob + kCount) = 0;
		t->schedule = Schedule();
		t->cover = 1;
		LuaUnits::Restart(t->lua);
	}
#endif

#if defined(TADR_DEBUG_PIPE)
	// The call and its result, for the test's trace (ScriptTrace.h).
	void Asked(unsigned char* cob, const Tail* t, const Call& k)
	{
		if (!ScriptTrace::g_on || k.kind == TICK)
			return;
		const Program* p = t->script ? t->script->program : nullptr;
		const char* name = k.kind == BY_NAME ? k.name : p && (uint32_t)k.idx < p->scripts ? p->names[k.idx] :
			k.name ? k.name : "-";              // a script the file has not: its name if the engine gave one, or -
		if (k.kind == QUERY)
			ScriptTrace::Line(cob, "Q %s %d %d %d %d", name, k.p[0] ? *k.p[0] : 0, k.p[1] ? *k.p[1] : 0, k.p[2] ? *k.p[2] : 0,
				k.p[3] ? *k.p[3] : 0);
		else
			ScriptTrace::Line(cob, "C %s %d %d %d %d %d", name, k.now, k.argc > 0 ? k.args[0] : 0, k.argc > 1 ? k.args[1] : 0,
				k.argc > 2 ? k.args[2] : 0, k.argc > 3 ? k.args[3] : 0);
	}

	void Answered(unsigned char* cob, const Call& k, int r)
	{
		if (!ScriptTrace::g_on)
			return;
		if (k.kind == TICK)
			ScriptTrace::Pose(cob);
		else if (k.kind == QUERY)
			ScriptTrace::Line(cob, "R %d %d %d %d %d", r, k.p[0] ? *k.p[0] : 0, k.p[1] ? *k.p[1] : 0, k.p[2] ? *k.p[2] : 0,
				k.p[3] ? *k.p[3] : 0);
		else
			ScriptTrace::Line(cob, "R %d", r);
	}
#else
	__forceinline void Asked(unsigned char*, const Tail*, const Call&) {}
	__forceinline void Answered(unsigned char*, const Call&, int) {}
#endif

	int Dispatch(unsigned char* cob, const Call& k)
	{
		if (s_layout != LAYOUT_OURS)
#if TDRAW_COB_VERIFY
			return Checked(cob, nullptr, k);
#else
			return Engine(cob, k);
#endif
		Tail* t = Enter(cob);
		Asked(cob, t, k);
#if LUA_ENABLE
		if (t->lua)
		{
			const int r = OnLua(cob, t, k);
			Answered(cob, k, r);
			Leave(t);
			return r;
		}
#endif
#if TDRAW_COB_VERIFY
		const int r = Checked(cob, t, k);
#else
		const int r = OnCore(cob, t, k);
#endif
		Answered(cob, k, r);
		Leave(t);
		return r;
	}

	int __fastcall ByName(unsigned char* cob, void*, const char* name, uint32_t cb, int now)
	{
		Call k = {};
		k.kind = BY_NAME; k.name = name; k.cb = cb; k.now = now;
		return Dispatch(cob, k);
	}

	int __fastcall ByIndex(unsigned char* cob, void*, int idx, uint32_t cb, int now, int argc, int32_t a0, int32_t a1, int32_t a2,
		int32_t a3)
	{
		Call k = {};
		k.kind = BY_INDEX; k.idx = idx; k.cb = cb; k.now = now; k.argc = argc;
		k.args[0] = a0; k.args[1] = a1; k.args[2] = a2; k.args[3] = a3;
#if LUA_ENABLE
		k.name = s_asked;
		s_asked = nullptr;
#endif
		return Dispatch(cob, k);
	}

	int __fastcall ByIndexBare(unsigned char* cob, void*, int idx, uint32_t cb, int now)
	{
		Call k = {};
		k.kind = BY_INDEX_BARE; k.idx = idx; k.cb = cb; k.now = now;
		return Dispatch(cob, k);
	}

	int __fastcall QueryScript(unsigned char* cob, void*, int idx, int32_t* p0, int32_t* p1, int32_t* p2, int32_t* p3)
	{
		Call k = {};
		k.kind = QUERY; k.idx = idx; k.p[0] = p0; k.p[1] = p1; k.p[2] = p2; k.p[3] = p3;
#if LUA_ENABLE
		k.name = s_asked;
		s_asked = nullptr;
#endif
		return Dispatch(cob, k);
	}

#if LUA_ENABLE
	// The engine's own answer, and for a unit on its Lua script an index past the file's for one of
	// the engine's names the file has not (kEngineNames).
	int __fastcall NameToIndex(unsigned char* cob, void*, const char* name)
	{
		const int idx = reinterpret_cast<NameToIndexFn>(g_nameToIndex.Engine())(cob, name);
		if (idx >= 0 || s_layout != LAYOUT_OURS || !name)
			return idx;
		const Tail* t = TailOf(cob);
		if (!t->lua || !t->script || !t->script->program)
			return idx;
		for (unsigned i = 0; i < _countof(kEngineNames); i++)
			if (!strcmp(name, kEngineNames[i]))
				return (int)(t->script->program->scripts + i);
		return idx;
	}

	// The engine's two lookups by name, run as they are, with the name kept for the entry they call.
	int __fastcall WithWords(unsigned char* cob, void*, const char* name, uint32_t cb, int now, int argc, int32_t a0, int32_t a1,
		int32_t a2, int32_t a3)
	{
		s_asked = name;
		const int r = reinterpret_cast<WithWordsFn>(g_withWords.Engine())(cob, name, cb, now, argc, a0, a1, a2, a3);
		s_asked = nullptr;
		return r;
	}

	int __fastcall QueryNamed(unsigned char* cob, void*, const char* name, int32_t* p0, int32_t* p1, int32_t* p2, int32_t* p3)
	{
		s_asked = name;
		const int r = reinterpret_cast<QueryNamedFn>(g_queryNamed.Engine())(cob, name, p0, p1, p2, p3);
		s_asked = nullptr;
		return r;
	}
#endif

	// The unit tick's entry, once a tick per unit: the release build skips building a Call for it.
	void __fastcall TickScripts(unsigned char* cob, void*, int32_t dt)
	{
		if (s_unannounced)
			Announce();
#if LUA_ENABLE
		if (LuaUnits::g_news)
			LuaUnits::Announce();
#endif
#if !TDRAW_COB_VERIFY
		if (s_layout == LAYOUT_OURS)
		{
			Tail* t = Enter(cob);
#if LUA_ENABLE
			if (!t->lua && t->script && t->script->adopt)
				Adopt(cob, t);
			if (t->lua)
			{
				LuaUnits::Tick(t->lua);
				SCRIPT_TRACE(Pose(cob));
				Leave(t);
				return;
			}
#endif
			if (const Program* p = ProgramOf(t))
			{
				GameHost host(cob);
				Tick(VmOf(cob, t, p, &host), dt);
			}
			SCRIPT_TRACE(Pose(cob));
			Leave(t);
			return;
		}
#endif
		Call k = {};
		k.kind = TICK; k.dt = dt;
		Dispatch(cob, k);
	}

	// ---- the saved game ------------------------------------------------------------------------------

	//
	// THE SAVED GAME. The engine writes an object in a section "Script%i" (0x48771F): the file's checksum,
	// the eight records, the count, the statics and the pieces, in exactly the bytes its load wants
	// (0x4B207E), or it leaves the unit as its Create made it. So that section stays the engine's, its
	// count that of the eight and none of them waiting on a record past them. Those go in a section of
	// their own, "Script%i threads", which a build without them never asks for: SavedThreads, then the
	// records, their completions 0 as the engine saves its own (0x4B1F05). It is written only while one
	// of them is busy.

	struct SavedThreads
	{
		uint32_t version;           // 1
		uint32_t records;           // how many follow
		uint32_t callers;           // FreeCallers(): the eight's that wait on one of these
	};

	typedef int (__thiscall *SectionFindFn)(SavedGameReader* saved, const char* name, int make);
	typedef void (__thiscall *SectionSeekFn)(SavedGameReader* saved, int position);
	typedef int (__thiscall *SectionMoveFn)(SavedGameReader* saved, void* data, int bytes);

	// Opens the section beside the open one, "<its name> threads", and opens that one again at the end.
	class ThreadsSection
	{
	public:
		ThreadsSection(SavedGameReader* saved, bool make)
			: m_account(&saved->Bank->Accounts[saved->Bank->OpenAccount]), m_before(m_account->OpenSection), m_open(false)
		{
			char name[64];
			if (m_before < 0 || _snprintf_s(name, _TRUNCATE, "%s threads", m_account->Sections[m_before].Name) < 0)
				return;
			const int at = reinterpret_cast<SectionFindFn>(VA_SECTION_FIND)(saved, name, make ? 1 : 0);
			if (at < 0)
				return;
			m_account->OpenSection = at;
			m_open = true;
			reinterpret_cast<SectionSeekFn>(VA_SECTION_SEEK)(saved, 0);
		}
		~ThreadsSection() { m_account->OpenSection = m_before; }
		bool Open() const { return m_open; }

	private:
		ThreadsSection(const ThreadsSection&) = delete;
		ThreadsSection& operator=(const ThreadsSection&) = delete;
		SavedGameAccount* m_account;
		int m_before;
		bool m_open;
	};

#if LUA_ENABLE
	// A Lua unit in the saved game: its own table, and more (LuaUnits::Part). The engine's load takes a unit's Script%i section at the
	// one size its .cob gives and no other (0x4B2072..0x4B207F), so each part is a section of its own
	// beside it: LuaSelf, say, and the unit's number, which a load keeps (0x487080 makes each unit of a save
	// at its saved number, and the sections of its orders are found by it: u%04xm%04x, 0x487553). The
	// engine asks for every section by its name, so a build without Lua units never meets this one.
	SavedGameAccount* AccountOf(SavedGameReader* file)
	{
		SavedGameBank* bank = file ? file->Bank : nullptr;
		return bank && bank->Accounts && bank->OpenAccount >= 0 ? &bank->Accounts[bank->OpenAccount] : nullptr;
	}

	// LuaShar: what a player's units share, beside one unit of the player.
	bool SectionName(const unsigned char* cob, const char* what, char (&name)[16])
	{
		const UnitStruct* unit = CobInterpreter::UnitOf(cob);
		return unit && _snprintf_s(name, _TRUNCATE, "%s%04x", what, (unsigned)(unsigned short)unit->UnitInGameIndex) > 0;
	}

	// After the engine has written the unit's Script section, which stays the current one: the engine
	// writes the unit's next sections by their own names, and this is not to rely on it.
	void KeepSection(unsigned char* cob, SavedGameReader* file, const char* what, const void* bytes, size_t size)
	{
		char name[16];
		SavedGameAccount* account = AccountOf(file);
		if (!bytes || !account || !SectionName(cob, what, name))
			return;
		const int script = account->OpenSection;
		const int at = reinterpret_cast<SectionFindFn>(VA_SECTION_FIND)(file, name, 1);
		if (at >= 0)
		{
			account->OpenSection = at;
			reinterpret_cast<SectionSeekFn>(VA_SECTION_SEEK)(file, 0);
			reinterpret_cast<SectionMoveFn>(VA_SECTION_WRITE)(file, const_cast<void*>(bytes), (int)size);
		}
		account->OpenSection = script;
	}

	void KeepSelf(unsigned char* cob, SavedGameReader* file)
	{
		size_t size = 0;
		if (LuaUnits::Unit* lua = TailOf(cob)->lua)
		{
			for (int part = 0; part < LuaUnits::PARTS; part++)
			{
				const void* bytes = LuaUnits::Keep(lua, (LuaUnits::Part)part, &size);
				KeepSection(cob, file, LuaUnits::PartName((LuaUnits::Part)part), bytes, size);
			}
		}
		const void* shared = LuaUnits::KeepShared(CobInterpreter::UnitOf(cob), &size);
		KeepSection(cob, file, "LuaShar", shared, size);
	}

	// The section is read where the file holds it. Null: the file has none.
	const SavedGameSection* KeptSection(unsigned char* cob, SavedGameReader* file, const char* what)
	{
		char name[16];
		const SavedGameAccount* account = AccountOf(file);
		const int at = account && SectionName(cob, what, name) ? reinterpret_cast<SectionFindFn>(VA_SECTION_FIND)(file, name, 0) : -1;
		const SavedGameSection* kept = at >= 0 && at < account->SectionCount ? &account->Sections[at] : nullptr;
		return kept && kept->Data && kept->Size > 0 ? kept : nullptr;
	}

	// After the engine's load of the unit's Script section.
	void RestoreSelf(unsigned char* cob, SavedGameReader* file)
	{
		if (const SavedGameSection* shared = KeptSection(cob, file, "LuaShar"))
			LuaUnits::RestoreShared(CobInterpreter::UnitOf(cob), shared->Data, (size_t)shared->Size);
		if (LuaUnits::Unit* lua = TailOf(cob)->lua)
		{
			for (int part = 0; part < LuaUnits::PARTS; part++)
			{
				const SavedGameSection* kept = KeptSection(cob, file, LuaUnits::PartName((LuaUnits::Part)part));
				LuaUnits::Restore(lua, (LuaUnits::Part)part, kept ? kept->Data : nullptr, kept ? (size_t)kept->Size : 0);
			}
		}
	}
#endif

	// The saved game reads the records: the sleeps the skipped turns owe, taken off first.
	int __fastcall SaveScripts(unsigned char* cob, void*, SavedGameReader* saved)
	{
		if (s_layout != LAYOUT_OURS)
			return reinterpret_cast<StreamFn>(VA_SAVE)(cob, saved);
		Tail* t = TailOf(cob);
		const Vm vm = VmOf(cob, t, nullptr, nullptr);
		Settle(vm);
		const unsigned busy = BusyMore(vm);
		uint32_t& count = *reinterpret_cast<uint32_t*>(cob + kCount);
		const uint32_t callers = t->threads > kThreads ? FreeCallers(vm) : 0;
		count -= busy;
		const int r = reinterpret_cast<StreamFn>(VA_SAVE)(cob, saved);
		count += busy;
		RejoinCallers(vm, callers);
		if (busy)
		{
			ThreadsSection section(saved, true);
			if (section.Open())
			{
				const SectionMoveFn write = reinterpret_cast<SectionMoveFn>(VA_SECTION_WRITE);
				SavedThreads head = { 1, t->threads - kThreads, callers };
				write(saved, &head, sizeof head);
				for (unsigned k = 0; k < head.records; k++)
				{
					Record rec = t->more[k];
					rec.callback = 0;
					write(saved, &rec, sizeof rec);
				}
			}
		}
#if LUA_ENABLE
		KeepSelf(cob, saved);
#endif
		return r;
	}

	// The records past the eight as the saved game has them: none of them busy without its section, or
	// with one this does not know. One a file has more of than the object is dropped.
	// Returns the callers among the eight.
	uint32_t LoadThreads(Tail* t, SavedGameReader* saved)
	{
		const unsigned past = t->threads - kThreads;
		std::memset(t->more, 0, past * sizeof(Record));
		ThreadsSection section(saved, false);
		SavedThreads head;
		const SectionMoveFn read = reinterpret_cast<SectionMoveFn>(VA_SECTION_READ);
		if (!section.Open() || read(saved, &head, sizeof head) != sizeof head || head.version != 1)
			return 0;
		for (unsigned k = 0; k < past && k < head.records; k++)
		{
			Record rec;
			if (read(saved, &rec, sizeof rec) != sizeof rec)
				break;
			rec.callback = 0;
			t->more[k] = rec;
		}
		return head.callers;
	}

	// A saved game wrote the records: covered again at the next entry. Where the engine refuses the
	// section (0), the unit keeps the scripts its Create started, in every record.
	int __fastcall LoadScripts(unsigned char* cob, void*, SavedGameReader* saved)
	{
		const int r = reinterpret_cast<StreamFn>(VA_LOAD)(cob, saved);
		if (s_layout == LAYOUT_OURS)
		{
			Tail* t = TailOf(cob);
			t->schedule = Schedule();
			t->cover = 1;
			if (r && t->more)
			{
				const uint32_t callers = LoadThreads(t, saved);
				const Vm vm = VmOf(cob, t, nullptr, nullptr);
				*reinterpret_cast<uint32_t*>(cob + kCount) += BusyMore(vm);
				RejoinCallers(vm, callers);
			}
#if LUA_ENABLE
			RestoreSelf(cob, saved);
#endif
		}
		return r;
	}

#if TDRAW_COB_VERIFY
	// ---- THE CHECK ----------------------------------------------------------------------------------
	//
	// Blocks of kBlock ticks in turn, by GameTime: the engine's interpreter, ours, and the check. Every
	// entry call of the first two is timed (the outermost, on the game thread, rdtsc against the
	// performance counter). In the check the engine's interpreter runs the game: around each entry call
	// on an object of ours, the object, its statics, its animation and its posed model are copied, and
	// what the engine's interpreter asks and does outside the object is logged in order -- each GET and
	// effect (the vtable's slots 0x30..0x4C, sent through the thunks below), each draw (the call at
	// 0x4B15E0), each completion (RETURN at 0x4B19D0; a refused 0x4B0B00's when that call returns), and
	// each entry on the same object made from inside one of those, with its answer, followed by what its
	// own run logs. What a call out of the interpreter writes into the posed model (EXPLODE hides its
	// piece, EMIT_SFX's repose) is taken with its entry. Then CobVm runs the same call on the copy over a
	// host that answers from the log, each question checked against the logged one, and the copy, its
	// owed dt taken off, must equal the object byte for byte. The first difference is logged with the
	// unit, the call and the field. The thunks, the draw's redirect and RETURN's observer are in place
	// only in the check's blocks, so the two timed blocks run the stock code. An object the engine's
	// interpreter ran is covered again (CobVm::Uncovered) at its next outermost entry, as after a saved
	// game's load: FAST or EXACT, the check compares either. It runs with the engine's eight records.
	//
	// WHAT IT DOES NOT SEE: an object of a deep program (CobVm.h, THE DEEP STACK), whose results are
	// not the engine's, runs ours in every block and is counted. An entry on another object made inside
	// a logged call is checked on its own, not as part of that call; a call on a thread other than the
	// one whose check is in progress, or past kDepth, runs unchecked and is counted. A refused
	// 0x4B0B00's completion is logged when that call returns, after anything its completion object
	// logs: such a call would be reported DIFFERENT. So is an effect this interpreter does not make, an
	// emit, an explode or an ATTACH at a piece the model lacks, or on a unit with no model (OP_EMIT_SFX,
	// OP_ATTACH, CobVm.cpp): there the results differ by design.

	const unsigned kBlock = 300u;
	const unsigned kDepth = 8u;         // checked calls in progress, one inside another's call out
	const unsigned kLog   = 1024u;      // entries one call may log before it is not compared
	const unsigned kDelta = 4096u;      // model words the calls out of one call may change

	enum Phase { PHASE_ENGINE, PHASE_OURS, PHASE_CHECK, PHASES };
	enum Full { FULL_NONE, FULL_LOG, FULL_MODEL, FULLS };
	enum Kind : unsigned char { K_GET, K_RAND, K_CARGO, K_CARRIER, K_DONE, K_NESTED, K_EFFECT, KINDS };
	const char kKindLetters[] = "GRYZBNE";

	struct Entry
	{
		Kind kind;
		unsigned char sub;              // E: the vtable offset
		Call call;                      // N: the entry; a query's four words in, in args
		char name[64];                  // N: a start by name's name
		int32_t a[5];                   // the question's words
		int32_t ret;
		int32_t out[4];                 // N: a query's four words back
		unsigned d0, nd;                // the model's words the call out changed, in the pool
	};

	struct Ctx
	{
		unsigned char* cob;
		unsigned modelBytes;
		int in_host;                    // inside a call the interpreter made out of the object
		Full full;
		bool stopped;                   // ours stopped a thread by the EXACT rule
		unsigned n, at, nd;
		unsigned short doff[kDelta];
		uint32_t dval[kDelta];
		char why[200];
		Entry log[kLog];
	};

	struct Figures
	{
		Phase phase;
		unsigned ticks, calls;
		unsigned turns, rested, exact;  // ours: the ticks' turns on its objects, those that visited no record, the EXACT ones
		unsigned long long cycles;
	};

	struct Check
	{
		Ctx ctx[kDepth];
		unsigned depth;
		volatile LONG owner;            // the thread whose outermost checked call is in progress
		unsigned calls, equal, differ, stopped, reported, full[FULLS], foreign, deep;
		unsigned seen[KINDS], effects[5];
		// the timing: the block in hand, the outermost call's depth, the counter's calibration
		Figures now;
		unsigned block, last_tick, timing_depth;
		LARGE_INTEGER qpc0;
		unsigned long long tsc0;
		unsigned blocks_logged;
	};
	Check* s_check;
	std::vector<Figures>* s_blocks;
	void* s_vt[0x50 / 4];               // the stock slots the thunks call
	std::unique_ptr<SingleHook> s_vt_hooks[8], s_rand_call;
	std::unique_ptr<InlineSingleHook> s_return_hook;
	BYTE s_vt_bytes[8][4], s_rand_rel[4];
	bool s_check_sites;                 // PlaceSites() has put them in

	bool PlaceSites();
	void RemoveSites();

	unsigned GameTime()
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return ta ? (unsigned)ta->GameTime : 0;
	}

	// ---- the timing --------------------------------------------------------------------------------

	double CyclesPerUs()
	{
		LARGE_INTEGER q, f;
		QueryPerformanceCounter(&q);
		QueryPerformanceFrequency(&f);
		const double us = double(q.QuadPart - s_check->qpc0.QuadPart) * 1e6 / double(f.QuadPart);
		return us > 0 ? double(__rdtsc() - s_check->tsc0) / us : 0;
	}

	void LogFigures(const char* when)
	{
		const Check& c = *s_check;
		const double cpu = CyclesPerUs();
		Figures total[PHASES] = {};
		unsigned faster = 0, pairs = 0;
		const std::vector<Figures>& b = *s_blocks;
		for (size_t i = 0; i < b.size(); i++)
		{
			total[b[i].phase].ticks += b[i].ticks;
			total[b[i].phase].calls += b[i].calls;
			total[b[i].phase].cycles += b[i].cycles;
			total[b[i].phase].turns += b[i].turns;
			total[b[i].phase].rested += b[i].rested;
			total[b[i].phase].exact += b[i].exact;
			// each of our blocks against the engine's blocks either side of it, a tick each
			if (b[i].phase != PHASE_OURS || i < 1 || i + 2 >= b.size() || b[i - 1].phase != PHASE_ENGINE ||
				b[i + 2].phase != PHASE_ENGINE || !b[i].ticks || !b[i - 1].ticks || !b[i + 2].ticks)
				continue;
			pairs++;
			if (double(b[i].cycles) / b[i].ticks < (double(b[i - 1].cycles) / b[i - 1].ticks + double(b[i + 2].cycles) / b[i + 2].ticks) / 2)
				faster++;
		}
		const Figures& e = total[PHASE_ENGINE];
		const Figures& o = total[PHASE_OURS];
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] VERIFY %s: the engine's interpreter %.1f us a tick over %u ticks (%.0f entry calls "
			"a tick); ours %.1f us a tick over %u ticks (%.0f calls a tick, %.0f turns a tick of which %.1f%% visited no record); ours "
			"faster than the engine's blocks either side in %u of %u; %.2f%% of its turns EXACT",
			when, e.ticks && cpu ? e.cycles / cpu / e.ticks : 0.0, e.ticks, e.ticks ? double(e.calls) / e.ticks : 0.0,
			o.ticks && cpu ? o.cycles / cpu / o.ticks : 0.0, o.ticks, o.ticks ? double(o.calls) / o.ticks : 0.0,
			o.ticks ? double(o.turns) / o.ticks : 0.0, o.turns ? 100.0 * o.rested / o.turns : 0.0, faster, pairs,
			o.turns ? 100.0 * o.exact / o.turns : 0.0);
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] VERIFY %s: the engine's calls with ours beside them on a copy: %u compared, %u equal, "
			"%u DIFFERENT (%u where ours stopped a thread by the EXACT rule); %u not compared (%u past %u entries, %u past %u model words), %u unchecked (another thread's, or past the "
			"depth), %u on a deep stack (ours in every block); the equal calls carried %u GETs, %u draws, %u cargo and %u carrier reads, "
			"%u completions and %u entries made inside them; effects EMIT_SFX %u, EXPLODE %u, ATTACH %u, DROP %u, SET %u",
			when, c.calls, c.equal, c.differ, c.stopped, c.full[FULL_LOG] + c.full[FULL_MODEL], c.full[FULL_LOG], kLog, c.full[FULL_MODEL], kDelta,
			c.foreign, c.deep, c.seen[K_GET], c.seen[K_RAND], c.seen[K_CARGO], c.seen[K_CARRIER], c.seen[K_DONE], c.seen[K_NESTED],
			c.effects[0], c.effects[1], c.effects[2], c.effects[3], c.effects[4]);
	}

	// The block an outermost call on the game's tick belongs to, closed when the tick leaves it.
	Phase Block()
	{
		Check& c = *s_check;
		const unsigned tick = GameTime();
		const unsigned block = tick / kBlock;
		if (block != c.block)
		{
			if (c.now.ticks)
				s_blocks->push_back(c.now);
			c.block = block;
			c.now = Figures();
			c.now.phase = Phase(block % PHASES);
			if (c.now.phase != PHASE_CHECK)
				RemoveSites();
			else if (!PlaceSites())
			{
				RemoveSites();
				c.now.phase = PHASE_ENGINE;     // timed as the engine's: nothing to compare without the log
			}
			if (c.now.phase == PHASE_ENGINE && s_blocks->size() >= c.blocks_logged + PHASES)
			{
				c.blocks_logged = (unsigned)s_blocks->size();
				LogFigures("so far");
			}
		}
		if (tick != c.last_tick)
		{
			c.last_tick = tick;
			c.now.ticks++;
		}
		return c.now.phase;
	}

	// ---- the engine's side: the log ----------------------------------------------------------------

	Ctx* Top()
	{
		Check& c = *s_check;
		return c.owner == (LONG)GetCurrentThreadId() && c.depth ? &c.ctx[c.depth - 1] : nullptr;
	}

	// the call in progress on `cob`, while its own interpreter is the code running
	Ctx* Logging(const void* cob)
	{
		Ctx* c = Top();
		return c && c->cob == cob && !c->in_host && !c->full ? c : nullptr;
	}

	Entry* Add(Ctx* c, Kind kind)
	{
		if (c->n >= kLog)
		{
			c->full = FULL_LOG;
			return nullptr;
		}
		Entry* e = &c->log[c->n++];
		std::memset(e, 0, sizeof *e);
		e->kind = kind;
		return e;
	}

	// A call out of the interpreter on `cob`, logged: the posed model before it, then the words it changed.
	struct Out
	{
		Ctx* c;
		unsigned at;
		unsigned char* before;
		Out(void* cob, Kind kind) : c(Logging(cob)), at(0), before(nullptr)
		{
			if (!c)
				return;
			Entry* e = Add(c, kind);
			if (!e)
			{
				c = nullptr;
				return;
			}
			at = (unsigned)(e - c->log);
			before = static_cast<unsigned char*>(malloc(c->modelBytes));
			if (before)
				std::memcpy(before, *reinterpret_cast<unsigned char* const*>(c->cob + kModel), c->modelBytes);
			else
				c->full = FULL_MODEL;
			c->in_host++;
		}
		Entry* entry() { return c ? &c->log[at] : nullptr; }
		~Out()
		{
			if (!c)
				return;
			c->in_host--;
			Entry* e = &c->log[at];
			const unsigned char* now = *reinterpret_cast<unsigned char* const*>(c->cob + kModel);
			e->d0 = c->nd;
			for (unsigned i = 0; before && i + 4 <= c->modelBytes; i += 4)
			{
				uint32_t was, is;
				std::memcpy(&was, before + i, 4);
				std::memcpy(&is, now + i, 4);
				if (was == is)
					continue;
				if (c->nd == kDelta)
				{
					c->full = FULL_MODEL;
					break;
				}
				c->doff[c->nd] = (unsigned short)i;
				c->dval[c->nd++] = is;
				e->nd++;
			}
			free(before);
		}
	};

	void LogEffect(void* cob, unsigned slot, int32_t a, int32_t b, int32_t d)
	{
		Out out(cob, K_EFFECT);
		if (Entry* e = out.entry())
		{
			e->sub = (unsigned char)slot;
			e->a[0] = a; e->a[1] = b; e->a[2] = d;
		}
		Commit(s_vt[slot / 4], cob, slot, a, b, d);
	}

	void __fastcall Vt30(void* cob, void*, int32_t a, int32_t b) { LogEffect(cob, 0x30, a, b, 0); }
	void __fastcall Vt34(void* cob, void*, int32_t a, int32_t b) { LogEffect(cob, 0x34, a, b, 0); }
	void __fastcall Vt38(void* cob, void*, int32_t a, int32_t b, int32_t d) { LogEffect(cob, 0x38, a, b, d); }
	void __fastcall Vt3C(void* cob, void*, int32_t a) { LogEffect(cob, 0x3C, a, 0, 0); }
	void __fastcall Vt40(void* cob, void*, int32_t a, int32_t b) { LogEffect(cob, 0x40, a, b, 0); }

	int32_t __fastcall Vt44(void* cob, void*, int32_t id, int32_t a, int32_t b, int32_t c, int32_t d)
	{
		Out out(cob, K_GET);
		const int32_t r = reinterpret_cast<GetFn>(s_vt[0x44 / 4])(cob, id, a, b, c, d);
		if (Entry* e = out.entry())
		{
			e->a[0] = id; e->a[1] = a; e->a[2] = b; e->a[3] = c; e->a[4] = d;
			e->ret = r;
		}
		return r;
	}

	int32_t __fastcall Vt48(void* cob, void*, int32_t id)
	{
		Out out(cob, K_CARGO);
		const int32_t r = reinterpret_cast<Read1Fn>(s_vt[0x48 / 4])(cob, id);
		if (Entry* e = out.entry())
		{
			e->a[0] = id;
			e->ret = r;
		}
		return r;
	}

	int32_t __fastcall Vt4C(void* cob, void*)
	{
		Out out(cob, K_CARRIER);
		const int32_t r = reinterpret_cast<Read0Fn>(s_vt[0x4C / 4])(cob);
		if (Entry* e = out.entry())
			e->ret = r;
		return r;
	}

	// RAND's draw, 0x4B15E0: only the running interpreter's RAND makes it
	int32_t __stdcall CheckRand(int32_t n)
	{
		const int32_t r = reinterpret_cast<RandFn>(VA_RAND)(n);
		Ctx* c = Top();
		Entry* e = c && !c->in_host && !c->full ? Add(c, K_RAND) : nullptr;
		if (e)
		{
			e->a[0] = n;
			e->ret = r;
		}
		return r;
	}

	// RETURN, 0x4B19D0: ESI the record, EDI the object; with a completion it pops stack[sp] -- the
	// completion word itself at sp -1 -- and calls the completion's slot 0 with it
	int __stdcall BeforeReturn(PInlineX86StackBuffer regs)
	{
		Ctx* c = Logging(reinterpret_cast<void*>(regs->Edi));
		const Record* rec = reinterpret_cast<const Record*>(regs->Esi);
		if (!c || !rec->callback)
			return 0;
		Entry* e = Add(c, K_DONE);
		if (e)
		{
			e->a[0] = (int32_t)rec->callback;
			e->a[1] = *(rec->stack + rec->sp);       // the engine's word at sp, past the record for a deep stack
		}
		return 0;
	}

	// 0x4B0B11: a refused start by index calls its completion with 0 at once
	void Refused(Ctx* c, const Call& k, int r)
	{
		if (k.kind != BY_INDEX || r || !k.cb || c->full)
			return;
		if (Entry* e = Add(c, K_DONE))
			e->a[0] = (int32_t)k.cb;
	}

	// An entry on the object whose call is in progress, from inside a call out of its interpreter:
	// logged in that call, with what its own run logs after it.
	int NestedEngine(Ctx* c, unsigned char* cob, const Call& k)
	{
		Entry* e = c->full ? nullptr : Add(c, K_NESTED);
		const unsigned at = e ? (unsigned)(e - c->log) : 0;
		if (e)
		{
			e->call = k;
			if (k.kind == QUERY)
				QueryIn(k, e->call.args);
			if (k.kind == BY_NAME && strcpy_s(e->name, sizeof e->name, k.name))
				c->full = FULL_LOG;
		}
		const int saved = c->in_host;
		c->in_host = 0;
		const int r = Engine(cob, k);
		Refused(c, k, r);
		c->in_host = saved;
		if (e)
		{
			e = &c->log[at];
			e->ret = r;
			for (int i = 0; i < 4; i++)
				e->out[i] = k.p[i] ? *k.p[i] : 0;
		}
		return r;
	}

	// ---- our side: the replay ----------------------------------------------------------------------

	class ReplayHost : public Host
	{
	public:
		ReplayHost(Ctx* c) : m_c(c), m_bad(false) {}
		Vm vm;

		bool Bad() const { return m_bad; }

		void Fail(const char* format, ...)
		{
			if (m_bad)
				return;
			m_bad = true;
			va_list ap;
			va_start(ap, format);
			_vsnprintf_s(m_c->why, sizeof m_c->why, _TRUNCATE, format, ap);
			va_end(ap);
		}

		Entry* Take(Kind kind)
		{
			if (m_bad)
				return nullptr;
			if (m_c->at >= m_c->n)
			{
				Fail("ours asked %c after the engine's last entry (%u)", kKindLetters[kind], m_c->n);
				return nullptr;
			}
			Entry* e = &m_c->log[m_c->at];
			if (e->kind != kind)
			{
				Fail("ours asked %c where the engine's entry %u is %c", kKindLetters[kind], m_c->at, kKindLetters[e->kind]);
				return nullptr;
			}
			m_c->at++;
			return e;
		}

		// After an answered call out: the model's words it wrote, then the entries the engine made on
		// this object inside it, run on the copy as ours runs them -- inside that call, on the same VM.
		void After()
		{
			const Entry* done = &m_c->log[m_c->at - 1];
			unsigned char* model = *reinterpret_cast<unsigned char* const*>(vm.object + kModel);
			for (unsigned i = done->d0; i < done->d0 + done->nd; i++)
				std::memcpy(model + m_c->doff[i], &m_c->dval[i], 4);
			while (!m_bad && m_c->at < m_c->n && m_c->log[m_c->at].kind == K_NESTED)
			{
				const Entry& n = m_c->log[m_c->at++];
				Call call = n.call;
				call.name = n.name;
				int32_t in[4];
				std::memcpy(in, n.call.args, sizeof in);
				const int r = Core(vm, call, in);
				if (m_bad)
					return;
				if (n.call.kind != TICK && r != n.ret)
					return Fail("the nested %c call answered %d, the engine's %d", n.call.kind, r, n.ret);
				if (n.call.kind == QUERY && r)
					for (int i = 0; i < 4; i++)
						if (n.call.p[i] && in[i] != n.out[i])
							return Fail("the nested query gave word %d %d, the engine's %d", i, in[i], n.out[i]);
			}
		}

		int32_t Get(int32_t id, int32_t a, int32_t b, int32_t c, int32_t d) override
		{
			Entry* e = Take(K_GET);
			if (!e)
				return 0;
			if (e->a[0] != id || e->a[1] != a || e->a[2] != b || e->a[3] != c || e->a[4] != d)
			{
				Fail("GET %d(%d,%d,%d,%d) where the engine's was GET %d(%d,%d,%d,%d)", id, a, b, c, d, e->a[0], e->a[1], e->a[2],
					e->a[3], e->a[4]);
				return 0;
			}
			After();
			return e->ret;
		}

		int32_t Rand(int32_t n) override
		{
			Entry* e = Take(K_RAND);
			if (!e)
				return 0;
			if (e->a[0] != n)
				Fail("RAND of %d where the engine's drew of %d", n, e->a[0]);
			return e->ret;
		}

		int32_t Cargo(int32_t id) override
		{
			Entry* e = Take(K_CARGO);
			if (!e)
				return 0;
			if (e->a[0] != id)
				Fail("cargo %d where the engine's asked %d", id, e->a[0]);
			After();
			return e->ret;
		}

		int32_t Carrier() override
		{
			Entry* e = Take(K_CARRIER);
			if (!e)
				return 0;
			After();
			return e->ret;
		}

		// where the engine's interpreter goes on into memory that is not the unit's: a difference by design,
		// named as one
		void Stopped(uint32_t pc) override
		{
			m_c->stopped = true;
			Fail("ours stopped a thread at word %u by the EXACT rule, where the engine's interpreter reaches memory "
				"that is not the unit's", pc);
		}

		void Done(uint32_t callback, int32_t value) override
		{
			Entry* e = Take(K_DONE);
			if (!e)
				return;
			if ((uint32_t)e->a[0] != callback || e->a[1] != value)
				return Fail("a completion %08X(%d) where the engine's was %08X(%d)", callback, value, (uint32_t)e->a[0], e->a[1]);
			After();
		}

		void Effect(unsigned slot, int32_t a, int32_t b, int32_t c) override
		{
			Entry* e = Take(K_EFFECT);
			if (!e)
				return;
			if (e->sub != slot || e->a[0] != a || e->a[1] != b || e->a[2] != c)
				return Fail("vt+0x%02X(%d,%d,%d) where the engine's was vt+0x%02X(%d,%d,%d)", slot, a, b, c, e->sub, e->a[0], e->a[1],
					e->a[2]);
			After();
		}

	private:
		Ctx* m_c;
		bool m_bad;
	};

	int First(const unsigned char* a, const unsigned char* b, unsigned n)
	{
		for (unsigned i = 0; i < n; i++)
			if (a[i] != b[i])
				return (int)i;
		return -1;
	}

	// The copy ours ran against the object the engine ran: the rate, the flag, the records and the
	// count, the statics, the animation, the posed model.
	void Compare(ReplayHost& rh, const unsigned char* cob, const unsigned char* copy, unsigned stat, unsigned anim, unsigned model)
	{
		const unsigned ob = kObjectBytes;
		// ours, the engine's, the length and the name of each part, the object's header line aside
		const struct { const unsigned char* mine; const unsigned char* live; unsigned len; const char* what; } parts[] = {
			{ copy + kRate, cob + kRate, 4, nullptr },                  // the object's parts: named below
			{ copy + kAnimating, cob + kAnimating, kModel - kAnimating, nullptr },
			{ copy + ob, *reinterpret_cast<const unsigned char* const*>(cob + kStatics), stat, "the statics" },
			{ copy + ob + stat, *reinterpret_cast<const unsigned char* const*>(cob + kAnim), anim, "the animation" },
			{ copy + ob + stat + anim, *reinterpret_cast<const unsigned char* const*>(cob + kModel), model, "the posed model" },
		};
		for (const auto& part : parts)
		{
			const int d = First(part.mine, part.live, part.len);
			if (d < 0)
				continue;
			const unsigned off = (unsigned)d & ~3u;
			const unsigned n = off + 4 <= part.len ? 4 : part.len - off;
			uint32_t x = 0, y = 0;
			std::memcpy(&x, part.mine + off, n);
			std::memcpy(&y, part.live + off, n);
			const unsigned at = (unsigned)(part.mine - copy) + off;     // the object's offset, for its own parts
			if (part.mine == copy + kAnimating && at >= kRecords && at < kCount)
				return rh.Fail("record %u +0x%X: ours 0x%08X, the engine's 0x%08X", (at - kRecords) / kRecordBytes,
					(at - kRecords) % kRecordBytes, x, y);
			if (part.mine <= copy + kAnimating)
				return rh.Fail("the object +0x%X: ours 0x%08X, the engine's 0x%08X", at, x, y);
			return rh.Fail("%s +0x%X: ours 0x%08X, the engine's 0x%08X", part.what, off, x, y);
		}
	}

	void Report(const unsigned char* cob, const Call& k, const Program& p, const Ctx* c, bool bad)
	{
		Check& s = *s_check;
		s.calls++;
		if (c->full)
		{
			s.full[c->full]++;
			return;
		}
		if (bad)
		{
			s.differ++;
			s.stopped += c->stopped;
			if (s.reported < 40)
			{
				s.reported++;
				const UnitStruct* unit = CobInterpreter::UnitOf(cob);
				const char* script = k.kind == TICK ? "a turn" : k.kind == BY_NAME ? k.name :
					k.idx >= 0 && (unsigned)k.idx < p.scripts ? p.names[k.idx] : "no script";
				char kinds[33];
				unsigned i;
				for (i = 0; i < c->n && i < sizeof kinds - 1; i++)
					kinds[i] = kKindLetters[c->log[i].kind];
				kinds[i] = 0;
				const Script* file = TailOf(const_cast<unsigned char*>(cob))->script;
				IDDrawSurface::OutptFmtTxt("[CobInterpreter] VERIFY DIFFERENT at tick %u, unit %d, %s, %c call (%.40s), %u entries (%s): %s",
					GameTime(), unit ? (int)unit->UnitInGameIndex : -1, file ? file->path : "no file",
					k.kind, script, c->n, kinds, c->why);
			}
			return;
		}
		s.equal++;
		for (unsigned i = 0; i < c->n; i++)
		{
			s.seen[c->log[i].kind]++;
			if (c->log[i].kind == K_EFFECT)
				s.effects[(c->log[i].sub - VT_EMIT_SFX) / 4u]++;      // EMIT_SFX, EXPLODE, ATTACH, DROP, SET
		}
	}

	// One entry call in the check: the engine's on the object, ours on a copy of it.
	int Verified(unsigned char* cob, Tail* t, const Call& k)
	{
		Check& s = *s_check;
		const Vm own = VmOf(cob, t, nullptr, nullptr);
		Settle(own);                        // the engine's records are the settled ones
		Ctx* outer = Top();
		if (outer && outer->cob == cob)
			return NestedEngine(outer, cob, k);
		if (!ProgramOf(t))                  // ours runs no thread of it: nothing to compare
		{
			s.foreign++;
			return Engine(cob, k);
		}
		const Program& p = *ProgramOf(t);
		// The contexts belong to one thread from its outermost checked call's claim to the end of that
		// call's replay; any other thread's calls run unchecked.
		const LONG me = (LONG)GetCurrentThreadId();
		bool claimed = false;
		if (s.owner != me)
		{
			if (InterlockedCompareExchange(&s.owner, me, 0) != 0)
			{
				InterlockedIncrement(reinterpret_cast<volatile LONG*>(&s.foreign));
				HandOver(own);
				return Engine(cob, k);
			}
			claimed = true;
		}
		const Object3doStruct* posed = *reinterpret_cast<const Object3doStruct* const*>(cob + kModel);
		const unsigned ob = kObjectBytes, stat = p.statics * 4u, anim = p.pieces * kAnimWords * 4u;
		const unsigned model = posed ? ModelBytes((unsigned)posed->NumParts) : 0;
		unsigned char* copy = s.depth < kDepth ? static_cast<unsigned char*>(malloc(ob + stat + anim + model)) : nullptr;
		if (!copy)
		{
			if (claimed)
				InterlockedExchange(&s.owner, 0);
			s.foreign++;
			HandOver(own);
			return Engine(cob, k);
		}
		std::memcpy(copy, cob, ob);
		if (stat)
			std::memcpy(copy + ob, *reinterpret_cast<void* const*>(cob + kStatics), stat);
		if (anim)
			std::memcpy(copy + ob + stat, *reinterpret_cast<void* const*>(cob + kAnim), anim);
		if (model)
			std::memcpy(copy + ob + stat + anim, posed, model);
		*reinterpret_cast<unsigned char**>(copy + kStatics) = copy + ob;
		*reinterpret_cast<unsigned char**>(copy + kAnim) = copy + ob + stat;
		*reinterpret_cast<unsigned char**>(copy + kModel) = posed ? copy + ob + stat + anim : nullptr;
		Ctx* c = &s.ctx[s.depth++];
		c->cob = cob;
		c->modelBytes = model;
		c->in_host = 0;
		c->full = FULL_NONE;
		c->stopped = false;
		c->n = c->at = c->nd = 0;
		c->why[0] = 0;
		int32_t in[4];
		QueryIn(k, in);
		const int r = Engine(cob, k);
		Refused(c, k, r);
		s.depth--;
		ReplayHost rh(c);
		if (!c->full)
		{
			Schedule sched = t->schedule;
			rh.vm.object = copy;
			rh.vm.program = &p;
			rh.vm.schedule = &sched;
			rh.vm.host = &rh;
			rh.vm.deep = nullptr;           // a deep program is not checked (Checked())
			rh.vm.more = nullptr;           // the check build has the engine's eight records
			const int cr = Core(rh.vm, k, in);
			if (k.kind != TICK && cr != r)
				rh.Fail("ours answered %d, the engine's %d", cr, r);
			if (k.kind == QUERY && r)
				for (int i = 0; i < 4; i++)
					if (k.p[i] && in[i] != *k.p[i])
					{
						rh.Fail("the query's word %d: ours %d, the engine's %d", i, in[i], *k.p[i]);
						break;
					}
			if (c->at != c->n)
				rh.Fail("the engine logged %u entries ours never asked (the next %c)", c->n - c->at, kKindLetters[c->log[c->at].kind]);
			Settle(rh.vm);
			if (!rh.Bad())
				Compare(rh, cob, copy, stat, anim, model);
			t->schedule = sched;
			if (rh.Bad())
				t->schedule.quiet = 0;
		}
		else
			HandOver(own);
		Report(cob, k, p, c, rh.Bad());
		free(copy);
		if (claimed)
			InterlockedExchange(&s.owner, 0);
		return r;
	}

	// The entries in the check build: each block's own way, every outermost call timed.
	int Checked(unsigned char* cob, Tail* t, const Call& k)
	{
		Check& s = *s_check;
		const bool outermost = !s.timing_depth;
		const Phase phase = outermost ? Block() : s.now.phase;
		const unsigned long long t0 = outermost ? __rdtsc() : 0;
		s.timing_depth++;
		int r;
		const Program* p = t ? ProgramOf(t) : nullptr;
		if (p && p->deep && phase != PHASE_OURS)
		{
			// THE DEEP STACK is not the engine's: such an object runs here in every block, so the engine's
			// interpreter never writes its next records with the words past 32, and is not compared
			r = OnCore(cob, t, k);
			s.deep++;
		}
		else if (t && phase == PHASE_OURS)
		{
			const bool exact = t->schedule.exact != 0;
			r = OnCore(cob, t, k);
			if (k.kind == TICK)
			{
				s.now.turns++;
				s.now.rested += r;
				s.now.exact += exact;
			}
		}
		else
		{
			if (t && phase == PHASE_CHECK)
				r = Verified(cob, t, k);
			else
			{
				if (t)
					HandOver(VmOf(cob, t, nullptr, nullptr));
				r = Engine(cob, k);
			}
			if (t)
				t->cover = 1;               // the engine's interpreter wrote the records
		}
		s.timing_depth--;
		if (outermost)
		{
			s.now.cycles += __rdtsc() - t0;
			s.now.calls++;
		}
		return r;
	}
#endif

	// ---- install -----------------------------------------------------------------------------------

#if TDRAW_COB_VERIFY
	// The check's thunks in the vtable's slots 0x30..0x4C, its draw at 0x4B15E0 and its observer at
	// 0x4B19D0; called between two entry calls, when no interpreter is running.
	bool PlaceSites()
	{
		if (s_check_sites)
			return true;
		const void* thunks[8] = { reinterpret_cast<const void*>(&Vt30), reinterpret_cast<const void*>(&Vt34),
			reinterpret_cast<const void*>(&Vt38), reinterpret_cast<const void*>(&Vt3C), reinterpret_cast<const void*>(&Vt40),
			reinterpret_cast<const void*>(&Vt44), reinterpret_cast<const void*>(&Vt48), reinterpret_cast<const void*>(&Vt4C) };
		DWORD* const vt = reinterpret_cast<DWORD*>(VA_VTABLE);
		s_check_sites = true;
		for (unsigned i = 0; i < 8; i++)
		{
			*reinterpret_cast<const void**>(s_vt_bytes[i]) = thunks[i];
			s_vt_hooks[i].reset(new SingleHook(reinterpret_cast<unsigned int>(&vt[0x30 / 4 + i]), 4, INLINE_UNPROTECTEVINMENT, s_vt_bytes[i]));
			if (!Placed(s_vt_hooks[i].get(), 4))
				return false;
		}
		return Redirect(s_rand_call, s_rand_rel, VA_RAND_CALL, reinterpret_cast<const void*>(&CheckRand)) &&
			Observe(s_return_hook, VA_RETURN, sizeof kReturn, BeforeReturn);
	}

	void RemoveSites()
	{
		for (auto& h : s_vt_hooks)
			h.reset();
		s_rand_call.reset();
		s_return_hook.reset();
		s_check_sites = false;
	}
#endif

	void RemoveAll()
	{
#if TDRAW_COB_VERIFY
		RemoveSites();
#endif
		g_byName.Remove();
		g_byIndex.Remove();
		g_byIndexBare.Remove();
		g_query.Remove();
		g_tick.Remove();
#if LUA_ENABLE
		g_withWords.Remove();
		g_queryNamed.Remove();
		g_nameToIndex.Remove();
		LuaUnits::Uninstall();
		s_length.reset();
#endif
		s_save.reset();
		s_load.reset();
		s_ctor.reset();
		s_dtor.reset();
		s_size.reset();
		s_read_call.reset();
		s_create_gate.reset();
		s_free_call.reset();
	}
}

namespace CobInterpreter
{
	UnitStruct* UnitOf(const void* cob)
	{
		const Object3doStruct* model = *reinterpret_cast<Object3doStruct* const*>(static_cast<const unsigned char*>(cob) + kModel);
		return model ? model->ThisUnit : nullptr;
	}

	void Install()
	{
		if (g_tick.Installed())
			return;
		const char* changed = NotStock();
		if (!changed && *reinterpret_cast<const DWORD*>(VA_SIZE) != kObjectBytes)
			changed = "the object's size";
		if (!changed && std::memcmp(reinterpret_cast<const void*>(VA_CREATE_COMPARED), kCreate, sizeof kCreate))
			changed = "the create up to its availability test";
		if (!changed && (!CallsTo(VA_CTOR_CALL, VA_CTOR) || !CallsTo(VA_DTOR_CALL, VA_DTOR) || !CallsTo(VA_READ_CALL, VA_READ) ||
			!CallsTo(VA_FREE_CALL, VA_FREE) || !CallsTo(VA_SAVE_CALL, VA_SAVE) || !CallsTo(VA_LOAD_CALL, VA_LOAD)))
			changed = "a call it redirects";
		if (!changed && !CallsTo(VA_UNTESTED_CREATE, VA_CREATE))
			changed = "the create's caller that tests no result (0x4653D9)";
		if (changed)
		{
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s is not the stock code; not installed, the engine's interpreter runs", changed);
			return;
		}
		if (!s_scripts)                     // once, whatever an earlier attempt left
		{
			s_scripts = new (std::nothrow) std::unordered_map<const void*, Script*>();
			if (!s_scripts)
				return;
			InitializeCriticalSection(&s_lock);
		}
#if TDRAW_COB_VERIFY
		if (!s_check)
			s_check = new (std::nothrow) Check();
		if (s_check && !s_blocks)
			s_blocks = new (std::nothrow) std::vector<Figures>();
		if (!s_blocks)
		{
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] VERIFY: no memory for the check; not installed");
			return;
		}
		s_check->block = ~0u;
		QueryPerformanceCounter(&s_check->qpc0);
		s_check->tsc0 = __rdtsc();
		for (unsigned i = 0; i < 8; i++)
			s_vt[0x30 / 4 + i] = reinterpret_cast<void*>(kVtable[0x30 / 4 + i]);
#endif
		s_bytes = kObjectBytes + sizeof(Tail);
		*reinterpret_cast<DWORD*>(s_size_bytes) = s_bytes;
		s_size.reset(new SingleHook(VA_SIZE, 4, INLINE_UNPROTECTEVINMENT, s_size_bytes));
		// the scripts first, the objects next, the entries last
		bool placed = Redirect(s_read_call, s_read_rel, VA_READ_CALL, reinterpret_cast<const void*>(&ReadScript)) &&
			Redirect(s_free_call, s_free_rel, VA_FREE_CALL, reinterpret_cast<const void*>(&ReleaseScript)) &&
			Observe(s_create_gate, VA_CREATE_GATE, 10, CreateGate) &&
			Placed(s_size.get(), 4) &&
			Redirect(s_ctor, s_ctor_rel, VA_CTOR_CALL, reinterpret_cast<const void*>(&Construct)) &&
			Redirect(s_dtor, s_dtor_rel, VA_DTOR_CALL, reinterpret_cast<const void*>(&Destruct)) &&
			Redirect(s_save, s_save_rel, VA_SAVE_CALL, reinterpret_cast<const void*>(&SaveScripts)) &&
			Redirect(s_load, s_load_rel, VA_LOAD_CALL, reinterpret_cast<const void*>(&LoadScripts)) &&
			g_byName.Install(reinterpret_cast<const void*>(&ByName), "start by name", 5) &&
			g_byIndex.Install(reinterpret_cast<const void*>(&ByIndex), "start by index", 5) &&
			g_byIndexBare.Install(reinterpret_cast<const void*>(&ByIndexBare), "start by index without words", 5) &&
			g_query.Install(reinterpret_cast<const void*>(&QueryScript), "query", 5) &&
			g_tick.Install(reinterpret_cast<const void*>(&TickScripts), "DoScriptsNow", 5);
		if (!placed)
		{
			RemoveAll();
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] a site did not take; not installed, the engine's interpreter runs");
			return;
		}
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] installed%s: the COB entries 0x4B0940, 0x4B0B00, 0x4B0A10, 0x4B0C40 and 0x4B0D60 run "
			"every script",
#if TDRAW_COB_VERIFY
			" with VERIFY (blocks of the engine's interpreter, ours, and the check, in turn)"
#else
			""
#endif
			);
#if LUA_ENABLE
		// Without these two a Lua script is still called, for the names its .cob has.
		if (!g_withWords.Install(reinterpret_cast<const void*>(&WithWords), "start by name with words, for the names a .cob has not", 5) ||
			!g_queryNamed.Install(reinterpret_cast<const void*>(&QueryNamed), "query by name, for the names a .cob has not", 5))
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] a Lua unit script is called only by the names its .cob has");
		LuaUnits::Install();
		if (!g_nameToIndex.Install(reinterpret_cast<const void*>(&NameToIndex), "name to index, for the names a .cob has not", 5))
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] a Lua unit script is started for building, carrying and aiming only where its .cob has the name");
		if (!CallsTo(VA_LENGTH_CALL, VA_LENGTH) || !Redirect(s_length, s_length_rel, VA_LENGTH_CALL, reinterpret_cast<const void*>(&ScriptLength)))
		{
			s_length.reset();
			IDDrawSurface::OutptFmtTxt("[CobInterpreter] a unit type with a Lua script and no .cob has no script, as in the engine");
		}
#endif
	}

	bool ThreadFree(const void* cob)
	{
		unsigned char* const object = static_cast<unsigned char*>(const_cast<void*>(cob));
		for (unsigned k = 0; k < kThreads; k++)
			if (!RecordAt(object, k)->status)
				return true;
		if (s_layout != LAYOUT_OURS)
			return false;
		const Tail* t = TailOf(object);
		for (unsigned k = kThreads; k < t->threads; k++)
			if (!t->more[k - kThreads].status)
				return true;
		return false;
	}

	unsigned Threads(const void* cob, unsigned* busy)
	{
		unsigned char* const object = static_cast<unsigned char*>(const_cast<void*>(cob));
		const Tail* t = s_layout == LAYOUT_OURS ? TailOf(object) : nullptr;
		const unsigned threads = t && t->more ? t->threads : kThreads;
		*busy = 0;
		for (unsigned k = 0; k < threads; k++)
			if ((k < kThreads ? RecordAt(object, k) : t->more + (k - kThreads))->status)
				++*busy;
		return threads;
	}

#if LUA_ENABLE
	void* ReadFile(const char* path, unsigned* size) { return reinterpret_cast<ReadFn>(VA_READ)(path, size); }
	void FreeFile(void* blob) { reinterpret_cast<FreeFn>(VA_FREE)(blob); }
	int Random(int n) { return reinterpret_cast<int (__stdcall *)(int)>(VA_RAND)(n); }
	int Get(void* cob, int id, int a, int b, int c, int d) { return GameHost(cob).Get(id, a, b, c, d); }
	void Effect(void* cob, unsigned slot, int a, int b, int c) { GameHost(cob).Effect(slot, a, b, c); }
	// Null too before the object's first entry, where its script is looked up (Bind), and where the
	// objects have no tail of ours (Construct).
	LuaUnits::Unit* LuaOf(void* cob) { return s_layout == LAYOUT_OURS && cob ? TailOf(static_cast<unsigned char*>(cob))->lua : nullptr; }

	// On the game thread, in play, where no file is read or released (Script): the map does not change
	// under the walk, and a script's own calls back into an entry take the lock again on this thread.
	void ReloadLua(const char* name, int* loaded, int* failed)
	{
		if (s_layout != LAYOUT_OURS || !s_scripts)
			return;
		EnterCriticalSection(&s_lock);
		// A reload can read a script for a form of the unit (ShareLua()), which the map then has too.
		std::vector<std::pair<const void*, Script*>> all(s_scripts->begin(), s_scripts->end());
		std::vector<int> done;                  // a unit's forms run its one script
		for (auto& entry : all)
		{
			Script* s = entry.second;
			const unsigned type = TypeOf(s->path);
			if (type == kNoType || (name && _stricmp(name, (*TAmainStruct_PtrPtr)->UnitDef[type].UnitName)))
				continue;
			if (s->lua && std::find(done.begin(), done.end(), s->lua) != done.end())
				continue;
			const bool ran = s->lua && LuaUnits::KindRuns(s->lua);
			bool good;
			if (s->lua)
				good = LuaUnits::ReloadKind(s->lua);
			else
			{   // a file added since the level's load
				s->lua = LuaUnits::LoadKind(s->path, entry.first, s->program->pieces, true);
				if (!s->lua)
					continue;
				good = LuaUnits::KindRuns(s->lua);
			}
			done.push_back(s->lua);
			++*(good ? loaded : failed);
			if (good && !ran)
				s->adopt = true;
		}
		LeaveCriticalSection(&s_lock);
	}

	// The type's script in its unit file. The game keeps those read-only in play (0x4D8710), where a
	// reload can name a form; while a level loads they are not.
	bool SetScript(UnitDefStruct* def, void* blob)
	{
		DWORD was;
		if (!VirtualProtect(&def->cobDataPtr, sizeof def->cobDataPtr, PAGE_READWRITE, &was))
			return false;
		def->cobDataPtr = static_cast<CobHeader*>(blob);
		VirtualProtect(&def->cobDataPtr, sizeof def->cobDataPtr, was, &was);
		return true;
	}

	const char* ShareLua(unsigned main, unsigned form, int kind)
	{
		UnitDefStruct* defs = (*TAmainStruct_PtrPtr)->UnitDef;
		const char* no = nullptr;
		EnterCriticalSection(&s_lock);
		const Script* own = Find(defs[main].cobDataPtr);
		if (!own)
			no = "the unit's own script file is gone";
		else if (!defs[form].cobDataPtr)
		{   // as the level's load reads one (0x42D8EF), and the level's end releases it with the type (0x42DC3C)
			char path[sizeof own->path];
			strncpy_s(path, own->path, _TRUNCATE);
			s_sharing = true;
			void* blob = reinterpret_cast<void* (__stdcall*)(const char*)>(VA_SCRIPT_LOAD)(path);
			s_sharing = false;
			if (Script* made = blob && SetScript(&defs[form], blob) ? Find(blob) : nullptr)
			{
				s_disabled[form] = 0;
				const char* file = FileName(path);
				_snprintf_s(made->path, _TRUNCATE, "%.*s%.31s.cob", (int)(file - path), path, defs[form].UnitName);
				IDDrawSurface::OutptFmtTxt("[CobInterpreter] %s: %s is read for it, whose Lua script names it as a form of its unit", made->path, path);
			}
			else
				no = "its unit's script file could not be read for it";
		}
		Script* s = no ? nullptr : Find(defs[form].cobDataPtr);
		own = Find(defs[main].cobDataPtr);
		if (!no && (!s || !own))
			no = "it has no script file that runs";
		else if (s && s->lua && s->lua != kind)
			no = "it has a Lua script of its own, or is a form of another unit";
		else if (s && !s->lua)
		{   // both files are past the engine's load: their tables are pointers
			const CobHeader *a = defs[main].cobDataPtr, *b = defs[form].cobDataPtr;
			bool same = own->program->pieces == s->program->pieces;
			for (uint32_t i = 0; same && i < own->program->pieces; i++)
				same = !_stricmp(reinterpret_cast<const char* const*>(a->PieceNameOffsets)[i], reinterpret_cast<const char* const*>(b->PieceNameOffsets)[i]);
			if (!same)
				no = "its .cob lists other pieces, or in another order: leave it out, and the form uses its unit's";
			else
			{
				LuaUnits::HoldKind(kind);
				s->lua = kind;
				s->adopt = true;                // units of it that are on the map already
			}
		}
		LeaveCriticalSection(&s_lock);
		return no;
	}
#endif

	void Shutdown()
	{
		if (!g_tick.Installed())
			return;
		RemoveAll();
		IDDrawSurface::OutptFmtTxt("[CobInterpreter] %u script files read, %u of them FAST on the objects their proof covers, the "
			"rest EXACT", s_read, s_fast);
#if TDRAW_COB_VERIFY
		LogFigures("total");
#endif
	}
}

#endif
