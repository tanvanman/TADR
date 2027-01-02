#pragma once

#include "config.h"

#if LUA_ENABLE

#include <cstddef>
#include <vector>
#include "../units/host.h"

struct UnitStruct;
struct _OFFSCREEN;

// Drones (docs/lua-unit-scripts.md, Drones): units built on the hardpoints of a unit, the
// mothership, that hold "drone", and told what to do by it alone. A drone is a unit
// of its player's like any other, moved and armed by the engine's own orders, which are given here,
// on the machine that decides for the mothership. The others know which units are her drones, and no more.
namespace LuaDrones
{
	void Install();
	void Uninstall();

	void Begun(const UnitStruct* mother, const UnitStruct* drone);          // a frame of one of its drones' types was begun on it
	void Finished(const UnitStruct* mother, UnitStruct* drone);     // and it is finished, and stays on its piece
	void Reordered(const UnitStruct* drone);        // the engine's orders of the unit were made anew (a change of form); it may be no drone
	void Tick(UnitStruct* mother, UgUnit* host);    // each game tick of a unit that has drones; its script may run in it. Where this machine decides for her
	void Prune(const UnitStruct* mother);           // and where another does: those that left the game are forgotten
	bool Has(int mother);                           // the unit of that number has drones
	void MotherGone(int mother, const UgUnit* host, bool died);     // its script is let go
	void Passed(int from, int to, const UgUnit* heir);              // another unit has taken its place (self:Become)

	int Task(UnitStruct* mother, UgUnit* host, int drone, const UgTask& task, char* why);   // UgGame's task: 1; 0 and why
	int MotherOf(int drone);                        // 0: it is no drone
	bool Kept(int mother, int piece, int but = 0);  // a drone, other than that one, is on its way to that piece
	bool Height(const UnitStruct* unit, int* height);   // the height a drone that docks is to fly at, 65536 a map pixel

	// +showranges: the area of the mothership's drones, and the reach of each one that is out.
	void Ranges(const UnitStruct* mother, const UgUnit* host, _OFFSCREEN* ctx, void* view, int colour);

	// What a saved game keeps of the drones of a mothership.
	void Keep(int mother, std::vector<unsigned char>& out);
	void Restore(int mother, const unsigned char* bytes, size_t size);
}

#endif
