#pragma once

// What Lua is told of the game's players, units and unit types (../lua/facts.h): read from the
// engine in one place, under one set of rules, for every Lua host in the DLL. A host says who is
// looking; these say what that player is shown, as TA's own screens would.
#include "config.h"

#if LUA_ENABLE

#include "../lua/facts.h"

struct PlayerStruct;
struct UnitStruct;
struct UnitDefStruct;
struct UnitWeaponSlot;
struct WeaponStruct;
typedef struct _COBHandle COBHandle;
typedef struct _Position_Dword Position_Dword;

namespace LuaFacts
{
	// Everyone who plays or has played; how many. A player's relation is to the viewed player, 0..9
	// (-1: the one whose sight the screen has), and its economy is there for that one and its allies only.
	// screen: as the player's own screen shows it: the rates TADR's resource bars know of the players of
	// other machines too, and everyone's economy to who watches.
	int Players(LcPlayer* out, int most, int viewed = -1, bool screen = false);
	bool Player(int slot, LcPlayer* out, int viewed = -1);      // slot: 0..9

	// What `viewer` is shown of the unit; false for one it does not see.
	bool Unit(UnitStruct* unit, PlayerStruct* viewer, LcUnit* out);

	// The first unit type of that name, as the engine finds it; and its facts.
	const UnitDefStruct* Type(const char* name);
	int UnitInfo(const UnitDefStruct* def, LcUnitInfo* out);
	// For LcUnitInfoCall: every type; builds is null: the build menus are not read here.
	const LcFacts* Facts();

	// ---- a unit in play, told by its number in the game (LC_..., ../lua/facts.h). Whether a player may
	// know it is the host's to ask first (Unit, above).
	UnitStruct* UnitAt(int id);                 // null for a slot that holds none
	void Place(const UnitStruct* unit, double xyz[3], double* heading, double velocity[3]);     // heading, velocity: may be null
	int LayerOf(const UnitStruct* unit);
	bool Paralysed(const UnitStruct* unit);
	int AboutOf(const UnitStruct* unit);        // the unit its order is about, 0 for none
	// The first unit it carries, or the next one after `c`: a list from the carrier's +0x8A through each
	// one's +0x8E. Null at its end, and where it leaves the units or the carrier.
	UnitStruct* NextCarried(const UnitStruct* carrier, const UnitStruct* c);
	int OrderOf(const UnitStruct* unit, LcOrder* out);
	const COBHandle* HandleOf(int action);      // what the engine knows of an order's action; null: no such one
	int CobGet(const UnitStruct* unit, int id, int* value);     // COB's GET; 0: it has no script
	bool OnMap(const double xz[2]);             // a point in map pixels
	void PointOf(const double xz[2], int out[3]);       // the engine's: 65536 a map pixel, on the ground or the water
	void PointOf(const Position_Dword& at, int out[3]);  // its three 16.16 words, x, height and z
	double Apart(const UnitStruct* a, const UnitStruct* b);     // on the map, in map pixels, squared
	// Its weapons. i from 0: the one its type gives slot i, the slot, and what is in it; null for none.
	const WeaponStruct* TypeWeapon(const UnitStruct* unit, int i);
	UnitWeaponSlot* SlotAt(UnitStruct* unit, int i);
	const WeaponStruct* WeaponAt(UnitStruct* unit, int i);
	// slot from 1. The name, in capitals; what it aims at: 0 nothing, 1 the unit *other, 2 the point;
	// the game ticks until it may fire, -1 without a weapon, and what its stockpile holds, -1 without one.
	int WeaponName(const UnitStruct* unit, int slot, char name[32]);
	int WeaponTarget(UnitStruct* unit, int slot, int* other, double xyz[3]);
	int WeaponReload(UnitStruct* unit, int slot, int* stock);

	// ---- which units: a filter as a player, 0..9, asks it. screen: for what is shown on its screen, where
	// a unit that hides its type (a commander, a decoy) must not be told by it, nor an ally's out of sight.
	int OwnerBit(int mine, int theirs);         // LC_OWNER_...: what a player's units are to another's; 0: no player's
	void StretchOf(const PlayerStruct& player, int* first, int* last);      // its own part of the unit array
	class Which
	{
	public:
		Which(int player, const LcFilter* f, bool screen);
		bool Passes(const UnitStruct* unit) const;      // seen or not
	private:
		int player;
		bool screen;
		const LcFilter* f;
		const UnitStruct* near_;
		const unsigned* mask;                           // of the category: one bit a unit type
		unsigned types;
	};
	// The numbers of those that pass and that the player sees, or that are its own or an ally's; in the
	// order of their numbers, or with a `near` the nearest first. How many.
	int Units(int player, const LcFilter* f, bool screen, int* ids, int room);

	// A file of the game from TA's archives only, never a loose one: what every player of a network
	// game has the same, once the engine's checks have passed. The engine's own block, freed as a
	// file it read is (0x4D85A0); null when no archive has the file.
	void* ReadArchived(const char* path, unsigned* size);
	bool InArchives(const char* path);
	// Every file the archives hold in a folder of the game (scripts) and in the folders in it, down
	// to `deep` of them, by its path (scripts\common\smoke.lua) and how many folders deep it lies. A
	// path two archives have is told twice; one of 160 characters or more is not told.
	void EachArchived(const char* folder, int deep, void (*each)(const char* path, int depth));
}

#endif
