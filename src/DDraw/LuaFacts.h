#pragma once

// What Lua is told of the game's players, units and unit types (../lua/facts.h): read from the
// engine in one place, under one set of rules, for every Lua host in the DLL. A host says who is
// looking; these say what that player is shown, as TA's own screens would.
#if LUA_CORE

#include "../lua/facts.h"

struct PlayerStruct;
struct UnitStruct;
struct UnitDefStruct;

namespace LuaFacts
{
	// Everyone who plays or has played; how many. A player's relation is to the viewed player, 0..9
	// (-1: the one whose sight the screen has), and its economy is there for that one and its allies only.
	int Players(LcPlayer* out, int most, int viewed = -1);
	bool Player(int slot, LcPlayer* out, int viewed = -1);      // slot: 0..9

	// What `viewer` is shown of the unit; false for one it does not see.
	bool Unit(UnitStruct* unit, PlayerStruct* viewer, LcUnit* out);

	// The first unit type of that name, as the engine finds it; and its facts.
	const UnitDefStruct* Type(const char* name);
	int UnitInfo(const UnitDefStruct* def, LcUnitInfo* out);
	// For LcUnitInfoCall: every type; builds is null: the build menus are not read here.
	const LcFacts* Facts();

	// A file of the game from TA's archives only, never a loose one: what every player of a network
	// game has the same, once the engine's checks have passed. The engine's own block, freed as a
	// file it read is (0x4D85A0); null when no archive has the file.
	void* ReadArchived(const char* path, unsigned* size);
	// Every file the archives hold in a folder of the game (scripts) and in the folders in it, down
	// to `deep` of them, by its path (scripts\common\smoke.lua) and how many folders deep it lies. A
	// path two archives have is told twice; one of 160 characters or more is not told.
	void EachArchived(const char* folder, int deep, void (*each)(const char* path, int depth));
}

#endif
