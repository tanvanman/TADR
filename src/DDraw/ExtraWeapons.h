#pragma once

// MORE THAN THREE WEAPONS A UNIT. A unit type's FBI may name `Weapon4=` to `Weapon16=`, each with
// its own `wN_badTargetCategory=`, and the unit's script answers `AimWeaponN`, `FireWeaponN`,
// `QueryWeaponN` and `AimFromWeaponN` for them (N from 4). Weapons 1 to 3 keep the engine's keys
// and script names. Everything else a weapon does comes from its own TDF, so it holds for every
// slot. docs/extra-weapons.md is the page for the author of a unit.
//
// HOW. The engine keeps three 28-byte weapon slots inside the unit record (+0x04) and three weapon
// pointers inside the type record (+0x1EE); neither record can grow. The extra slots and the
// extra pointers live in tables of this module, and the engine code that finds a slot by its
// number, or a number by its slot, is taught to look there for a number past 2:
//   - the functions that loop over "the three weapons" (the slot setup 0x49E070, the aim-and-fire
//     loop 0x49E1A0, retaliation 0x406F80, the three script-name helpers) are replaced by C for a
//     type that has more than three, and run the engine's own code for every other type;
//   - the weapon scan 0x4089A0 is left as it is, in whichever of its two forms the exe or the
//     mod's loader has: TargetCandidates.cpp, which already stands at its two calls, hands each
//     scan's units to AfterScan() here for their slots past the third;
//   - the functions that take a slot number (reach 0x49AA80, can-engage 0x49ABB0, the target
//     finder 0x40B7B0 and the helpers that set, clear and read a slot's target) get a slot past 2
//     from the table, at the one place each fetches it, so TADR's hooks inside them still run;
//   - the fire functions, which read the number back out of two bits of the slot, get it from the
//     slot's address;
//   - the FBI loader reads the new keys, and the type's weapon checksum takes them in.
// The engine's own fire functions launch the shot.
//
// A STOCK TYPE RUNS THE ENGINE'S CODE. A type with no `Weapon4` or later has no record here; each
// replaced function then jumps straight to the engine's, and each spliced site computes the value
// the engine computed.
//
// A UNIT WITH MORE THAN THREE has all its slots run by the C loop, the first three too. A unit's
// script gets two threads more for each weapon past the third (CobInterpreter.h, MORE THREADS), but
// one can use them all, and the engine's loop never asks again for an aim script that could not
// start: that leaves weapons waiting for good. The C loop asks again at the next tick, and lets a
// different slot go first each tick.
//
// ALL OR NOTHING. Install() compares every site with the bytes of the stock TotalA.exe and builds
// every stub before it writes anything. If a site differs (another exe, or another patch already
// there), or a write does not read back, nothing stays patched and one log line says which site.
// It needs TABugFix's interceptor search (0x49D120), TargetCandidates' scan calls and
// WeaponFiredExt's message in place.
//
// ANOTHER DLL'S PATCHES. The recorder patches after every DllMain, so after Install(). Before the
// checksum of a type with a fourth weapon is made, and each time a game loads its unit types, the
// sites are compared again, and with them the code this module's C stands in for or calls (the aim
// loop, the lob solver, the interceptor search's call, the slot setup's calls). If any has changed,
// no type gets a fourth weapon or the checksum of one until the game is closed, and one log line
// says why. The recorders' sources have plugins that would change them (g_watched names them), the
// recorder DLLs TADR ships do not.
//
// The tables are pages allocated as types and units come. A page that cannot be had is this
// machine's alone: the type then keeps three weapons here (logged), or the unit's extra slots
// answer as slot 0 (logged, counted as violations), and the game can part from the others'.
//
// NETWORK. The engine's fired-weapon packet (0x0D) is in the frozen .tad format, and a game
// without this module would read a slot past 2 in it as memory past the unit's slots. So a shot
// of weapon 4 or later never travels as that packet: WeaponFiredExt.cpp sends it as a chat-hijack
// message of its own (ChatHijackId::ExtraWeaponFired), which a game without the module ignores.
// A peer whose game lacks the module also computes a different checksum for exactly the types
// that name `Weapon4` or later, and the engine removes those types from the game on both sides
// before it starts.
//
// A SAVED GAME keeps three slots a unit. The others start in a loaded game as a new unit's do.
//
// Ported from the Impure Patch (tagpu_weapons.c), where it was measured in skirmish and in
// two-machine games. What differs here: weapons 4 and up aim exactly as 1 to 3 do (the aim
// script's own answer says the barrel has arrived; the Impure Patch tested the barrel itself, and
// a walking unit's arm weapons never passed); their pieces are asked of the script each time, as
// the engine asks for 1 to 3; and the scan, the packet and TADR's own hooks are met as above.
//
// docs/engine-map/weapons.md has the slot layout and every site. The test is
// src/DDraw/test/extra_weapons/ingame.py.

#include "config.h"

#if EXTRA_WEAPONS_ENABLE

#include <string>

struct UnitStruct;
struct UnitWeaponSlot;
struct WeaponStruct;

namespace ExtraWeapons
{
	const int kCapacity = 16;   // weapons a unit: Weapon1 to Weapon16

	// Compares every site, then patches all of them or none. Logs one line either way.
	void Install();

	// Puts the engine's bytes back, but where another DLL has patched since, and frees the tables.
	// Safe when nothing was installed.
	void Shutdown();

	// Whether its patches are in place: it then stands at the engine's target setter 0x48A060.
	bool Installed();

	// How many weapon slots `unit` has: 3 for a stock type.
	int Count(const UnitStruct* unit);

	// Slot `index` of `unit`, or null past the unit's count. Slots 0 to 2 are the unit record's
	// own.
	UnitWeaponSlot* Slot(UnitStruct* unit, int index);

	// The weapon the unit's type gives slot `index`, the engine's first weapon type for none: what
	// the slot holds once the engine has filled it, known before (the engine starts a unit's
	// Create script while it makes the unit).
	const WeaponStruct* TypeWeaponOf(const UnitStruct* unit, int index);

	// For TargetCandidates.cpp, which stands at the weapon scan's two calls. ScanCursor() before
	// a scan, then AfterScan() with its answer once the engine's scan (0x4089A0) has returned:
	// the units that scan passed get targets for their weapons past the third. `scanKind` is
	// TargetCandidates::ScanKind().
	void* ScanCursor(void* scanner);
	void AfterScan(void* scanner, void* cursorBefore, int commandFireToo, int scanKind);

#ifdef TADR_DEBUG_PIPE
	// The debug pipe's `weapons` command: the counters, then every slot of the units asked for
	// ("all", or unit indices separated by spaces; none without either), as one line of JSON.
	// Game thread only.
	std::string Describe(const std::string& which);

	// For the pipe's `fake_patch` command: changes the aim loop as another DLL's patch would, to the
	// same instruction in its other encoding.
	bool PatchAsAnotherDll();
#endif
}

#else

#include "tamem.h"

// Without the module every unit has the engine's three slots.
namespace ExtraWeapons
{
	inline int Count(const UnitStruct*) { return 3; }
	inline UnitWeaponSlot* Slot(UnitStruct* unit, int index) { return static_cast<unsigned>(index) < 3u ? &unit->WeaponSlots[index] : nullptr; }
}

#endif
