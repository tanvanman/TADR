#pragma once

#include "config.h"

// The units' COB scripts on our interpreter (CobVm.h), on the engine's own COB objects. The same
// results as the engine's interpreter, call for call, but where the engine's interpreter reads or
// writes memory its thread does not own, calls through a word a script wrote, or ends the game
// (WHAT CHANGES), and where a script has MORE THREADS than the engine's eight. A unit whose scripts
// all sleep is not visited until one wakes, which keeps the cost of the checks at the engine's.
//
// THE ENGINE'S. Each unit with a script owns a COB object (unit+0x9A, 0x544 bytes, made by 0x485D40):
// eight thread records of 0xA4 bytes from +0x1C, the running count at +0x53C. The unit tick calls
// DoScriptsNow 0x4B0D60(cob, 1) once a tick per unit (0x48ADEB), which runs each of the eight records
// through the runner 0x4B0DA0 -- a sleeping record is visited only to take 1 off its sleep -- and then
// the piece stepper 0x4B1C00. Scripts start through 0x4B0940 (by name, no words), 0x4B0B00 (by index,
// four words) and 0x4B0A10 (by index, no words; no caller in the exe) and are queried through
// 0x4B0C40; 0x4B0A70 and 0x4B0BC0 find a name and call 0x4B0B00 and 0x4B0C40.
//
// OURS. The five entries jump here (FunctionPatch: each whole function is compared with the stock
// bytes first), and CobVm runs every script. An object runs FAST while its script's program is proven
// to stay inside its records and the object as it is -- every record -- is covered by that proof
// (CobVm::Uncovered); EXACT otherwise, every access the engine's at the engine's address (CobVm.h).
// CobVm keeps every word of the object where the engine keeps it, so the engine's own readers (the
// vtable's piece slots, the saved game) read it as theirs.
//   * MORE THREADS: with EXTRA_WEAPONS_ENABLE each object has ten thread records, and two more for each
//     weapon past the third its script file has functions for (CobVm::ThreadsOf). The engine's eight
//     stay where they are; the ninth and tenth are in the tail, and an object with more gets all past
//     the eighth in one block, at its first entry. Nothing is allocated after that. The count at
//     +0x53C counts them all. The saved game's own section of the object keeps the engine's layout and
//     its eight records, with their count, and none of them waiting on one of the others, so that a
//     build without this loads it and goes on with those eight; the others go in a
//     section of their own beside it, only while one is busy ("Script%i threads", THE SAVED GAME in
//     CobInterpreter.cpp).
//   * THE TAIL: each object carries, after the engine's 0x544 bytes, a Tail of its own: its script, the
//     entries in progress on it, whether it is to be covered again, its turn schedule, the extension of
//     a deep program (CobVm.h, THE DEEP STACK), allocated at its first entry, its records past the
//     eighth, and with LUA_UNIT_SCRIPTS_ENABLE the unit's Lua script (LuaUnits.h). The size is the push at 0x485D73, its operand at 0x485D74. The constructor's call
//     0x485D88 writes the tail and zeroes the rest, the destructor body's call 0x485E33 lets go of
//     the script and frees the extension.
//     An object is covered at its first entry, and again at the first outermost entry after other
//     code wrote its records -- a saved game's load (0x487600), an entry made from inside a call
//     out of the object -- and at every outermost entry while it runs EXACT.
//   * THE SCRIPTS: the file's read in its load 0x4B2450 (the call at 0x4B245C) is made with the size
//     the engine leaves out, and the file is validated and proven before the load relocates it. A file
//     CobVm.h's Loadable() refuses is freed and not loaded, where the engine's relocation writes
//     outside the file, its lookups read past it or its blocks wrap; its unit type is disabled, as a
//     type whose availability bit is clear: the create 0x485F50 refuses it at its test 0x485FA0, and
//     the game's chat says so on this machine. The type stays in the build menus, and a builder told
//     to make it says "Unable to create any more units." and keeps the order. Every other file runs,
//     FAST or EXACT. The file's free in its release 0x4B2540 (0x4B26D5) marks it released, and an
//     object still bound to it (a console reload of its type) runs no thread, where the engine's
//     would read the freed file; the file itself is freed with the last such object, since the
//     engine's own name lookups (0x4B0A70, 0x4B0BC0) still read it. A program lives until it is
//     released and no object is bound to it.
//   * THE TURN SCHEDULE: a FAST turn whose dt wakes none of an object's sleeping records, with every
//     other busy record waiting on a CALL or on an axis whose speed is not 0, visits no record: the dt
//     is owed to the sleepers and the stepper runs alone (CobVm::Tick). That is the engine's turn
//     exactly: the runner takes dt off each sleeper and makes none runnable above 0
//     (0x4B0DEF..0x4B0E01), wakes an axis's waiter only on a speed of 0 (0x4B0E03..0x4B0E35), which with
//     no record running only the previous turn's stepper can have written, and a CALL record wakes only
//     at its child's RETURN or a signal, which run inside a turn or an entry. Every entry takes the owed
//     dt off first, and so does the saved game's save (the call at 0x48773D); every entry schedules the
//     next turn from the records it leaves.
//   * EVERY EFFECT through the object's own vtable as the runner calls it, operands in its order:
//     SET's state setter, the emits, EXPLODE's draws, the transports, GET -- with TADR's recorder's
//     getters and setters past index 20, which may start or query scripts from inside a running one --
//     and RAND through 0x4B6C30 for every draw.
//
// WHAT CHANGES: nothing a script does, but that with MORE THREADS a start succeeds where the engine's
// eight would refuse it, and but where the engine's interpreter reads or writes memory its
// thread does not own, calls through a word a script wrote, or ends the game. A script whose stack passes 32 words, within the 128 and the waits CobVm.h's THE DEEP STACK
// bounds (Escalation's armcrawl, armvcar and cordeci, in Detect): the engine's interpreter writes the
// words past 32 over the unit's next records, and this one keeps them in the unit's own extension, so
// the unit's other threads go on as their scripts say; any other keeps the engine's layout. A divide
// by zero, where the engine's interpreter faults and the game ends, gives 1000 (CobVm.cpp, Div()). So
// a game with a player on a build without this interpreter can desync where a script reaches either.
// A unit is visited only when it has something due, which no state outside the object shows. And
// CobVm.h's EXACT rule: where the engine's interpreter would read or write memory outside the unit's
// own blocks, or call through a word a script wrote, this one stops that thread; a piece past the
// model reads as 0 and is written nowhere, and a move or turn on it arrives at once; a script file
// Loadable() refuses is not loaded, and its unit type is disabled (THE SCRIPTS).
// The calls a script makes out of its unit -- the effects, GET and SET -- take its words as the
// engine's do, but for the indexes the engine leaves unbounded there: a unit id past the unit array
// (GET's UNIT_XZ, UNIT_Y and UNIT_HEIGHT, ATTACH, DROP) is given as 0, the engine's "no unit"
// (CobInterpreter.cpp, THE UNIT BOUND); an emit, an explode or an ATTACH at a piece the model lacks
// is not made, where the engine reads or writes the model at that piece unbounded, but an ATTACH at
// -1 and an explode with BITMAPONLY on a unit with a model are (OP_EMIT_SFX, OP_ATTACH, CobVm.cpp).
// TADR's recorder's getters and setters past index 20 take its words as they are.
//
// SAFE ACROSS BUILDS AND MODS. Install() compares the five entries whole, fingerprints the rest of
// the code CobVm follows or relies on (the constructor, the allocator, the runner, the stepper, the
// vtable's piece slots, its explode and the explode's piece bound) and the create up to its
// availability test past CUnitRotate's entry hook, and compares the vtable's 21 slots and its store (0x485D8D), RAND's draw (0x4B15E0),
// RETURN (0x4B19D0) and every call it redirects with the stock exe's; on any mismatch nothing is
// installed. The first object made checks the code again, for a DLL that patches after this one; on a
// mismatch every entry is the engine's own.
//
// CHECK BUILD. TDRAW_COB_VERIFY=1 (see CobInterpreter.cpp, THE CHECK) runs, in blocks of kBlock
// ticks in turn: the engine's interpreter timed; ours timed; the engine's interpreter running the game
// with ours beside each call on a copy of the object, the two compared byte for byte. It runs with the
// engine's eight records. Developer measurements only; release builds leave it 0.
//
// Other code at these addresses: TADR's recorder jumps out of the getter 0x480776 and the setter
// 0x480B26, which run as the vtable calls them, and calls the entries, which are ours. Its
// MaxScriptSlots (IncScriptSlotsLimit in its ini) rewrites the object's size at 0x485D74 and sites in
// the entries, the constructor, the allocator, the runner, the explode, the save and the load; its SaveGame splices
// the save 0x4B1EC0 and the load 0x4B2040, which this does not check, but it applies only with
// IncScriptSlotsLimit, whose write at 0x485D74 this does. So either changes code this checks: before
// Install(), nothing is installed; after it, the first object made finds the change and every entry is the
// engine's own, so a script then runs on the engine's interpreter without this one's instruction
// checks, its deep stack or its divide; the file's validation at its read (Loadable()) still applies.

#if LUA_UNIT_SCRIPTS_ENABLE
namespace LuaUnits { struct Unit; }
#endif

struct UnitStruct;

namespace CobInterpreter
{
	// The unit a COB object is the script of; null for one that is going, or has no model yet.
	UnitStruct* UnitOf(const void* cob);
	// Checks every site and, only when all hold the stock code, installs. Idempotent.
	void Install();

	// Restores the engine's bytes.
	void Shutdown();

	// Whether a start on this COB object (UnitStruct::UnkPTR2) would find a thread free.
	bool ThreadFree(const void* cob);

	// How many threads it has, and how many of them are busy.
	unsigned Threads(const void* cob, unsigned* busy);

#if LUA_UNIT_SCRIPTS_ENABLE
	// For LuaUnits.cpp. A game file through the engine's reader, as the scripts' load reads the .cob
	// (0x4BBE50, with the size), and its free (0x4D85A0).
	void* ReadFile(const char* path, unsigned* size);
	void FreeFile(void* blob);
	// The simulation's own draw, 0..n-1, as RAND takes it (0x4B6C30).
	int Random(int n);
	// What a unit's program reaches of the engine, reached the same way and under the same bound on
	// a unit's number (CobInterpreter.cpp, THE UNIT BOUND): GET, and the effect at a vtable slot of
	// the COB object (CobVm.h, VT_SET, VT_ATTACH, VT_DROP).
	int Get(void* cob, int id, int a, int b, int c, int d);
	void Effect(void* cob, unsigned slot, int a, int b, int c);
	// The Lua unit on the COB object of a unit, null for a unit that runs its COB program or has no script.
	LuaUnits::Unit* LuaOf(void* cob);
	// +units reload: every unit type's Lua file read again, or NAME's alone, and a file added since
	// the level's load read for the first time; how many now run, and how many failed. The units of a
	// type whose Lua script begins to run here pass to it at their next tick.
	void ReloadLua(const char* name, int* loaded, int* failed);
	// The type `form` runs the Lua kind of the type `main`, whose script names it as a form of its unit
	// (LuaUnits.h). A type without a .cob is given a copy of the other's. Null; or why it cannot.
	const char* ShareLua(unsigned main, unsigned form, int kind);
#endif
}
