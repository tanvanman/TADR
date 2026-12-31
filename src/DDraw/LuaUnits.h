#pragma once
#include "config.h"

// The units' scripts in Lua (../units/host.h), beside COB: a unit type whose scripts folder has
// NAME.lua runs the Lua file, on the engine's own COB object. CobInterpreter.cpp makes every call
// here, where it would run the type's COB program: the engine asks a Lua unit what it asks a COB
// one, by the names its .cob has, and gets the answers there.
//
//   * The engine finds a script by its name in the .cob (0x4B0A70, 0x4B0BC0) before it calls it,
//     and a unit made without one has no COB object. For a type with a Lua file and no .cob,
//     CobInterpreter.cpp makes the script from the model's pieces and the names the Lua file has.
//   * A file that does not load, for a mistake in it or a piece the model lacks, leaves the type on
//     its COB program, with the reason in the log and, in a single-player game, in the chat.
//   * Every kind of game (Enabled()). The engine reads the types' scripts at each level's load
//     (0x42D8EF) and releases them at its teardown: the Lua files are read then too. A unit is
//     given its Lua script at its first entry, in play.
//   * A network game, and the recording of one (Networked()): the files come from the archives
//     alone, they count in the engine's unit check (the hook at 0x42A816), every machine runs the
//     script of every copy of a unit, and what a script decides is decided on its owner's machine:
//     a message or a shared value is sent from there in a chat packet (ChatHijackId::
//     LuaUnitMessage) and taken from that player alone.
//   * It runs on TADR's COB interpreter (COB_INTERPRETER_ENABLE). Where the recorder's
//     IncScriptSlotsLimit has the engine's interpreter run the scripts, no unit runs a Lua one.
//   * The pieces are written where COB writes them (CobVm.h, THE PIECES), and the effects go through
//     the object's vtable as the runner calls it, so the engine's readers, the picture and a saved
//     game find a Lua unit as they find a COB one. A unit's table, and its player's shared values,
//     are kept in a saved game beside the unit's COB state (Keep, Restore).
//   * One thread at a time. The engine reads the script files on its loader thread, with no unit
//     alive, and runs every entry on the game thread (CobInterpreter.cpp, Script); so do these.
//
// +units reload [NAME] reads the Lua files again in a running game, +units errors lists what went
// wrong, +units time what the scripts cost (LuaCommands.cpp).
#if LUA_ENABLE

#include <cstdint>

struct UnitStruct;
struct UnitWeaponSlot;
struct WeaponStruct;
struct UgUnit;
struct LcValue;
struct UgTask;

namespace LuaUnits
{
	struct Unit;

	// A unit's weapons, where this machine decides for the unit. For the aim-and-fire loops (the
	// engine's, at 0x49E419, and ExtraWeapons.cpp's) and for whoever stands at the engine's target
	// setter 0x48A060 (ExtraWeapons.cpp when it is installed, else LuaUnits.cpp itself).
	//   MayFire: the slot is loaded and about to be fired. false: the unit's script holds the shot
	//     (script:CanFire). index from 0.
	//   Target: the engine is about to give the slot `target`. The unit to give it: the one the
	//     script set or chose while the weapon can hit it, else `target`; null: none now.
	bool MayFire(UnitStruct* unit, UnitWeaponSlot* slot, int index);
	UnitStruct* Target(UnitStruct* unit, UnitStruct* target, int index);

	// A game: a skirmish, a campaign mission, a network game or the recording of one.
	bool Enabled();
	// A network game or the recording of one: scripts come from the archives only, and are not reloaded.
	bool Networked();
	void* ReadScript(const char* path, unsigned* size);     // a .lua, from where this game reads them; freed as CobInterpreter::FreeFile

	// With CobInterpreter's: the units' messages between machines, and the Lua files in the engine's unit check.
	void Install();
	void Uninstall();

	// At the read of a unit type's script: its Lua file, the .cob's path with .lua, is read.
	// blob is the .cob; relocated: the engine's load has made its tables pointers. The kind's number
	// for Create(); 0 when there is no Lua file.
	int LoadKind(const char* cobPath, const void* blob, uint32_t pieces, bool relocated);
	bool ReloadKind(int kind);              // false: the new file failed, and the units keep the old
	void HoldKind(int kind);                // one more unit type runs it: a form of its unit (script.forms)
	void DropKind(int kind);                // one fewer; with the Lua host itself, when it was the last of all
	bool KindRuns(int kind);                // units of it can be made; a file still waiting to be run is run now

	// A unit on the COB object `cob`, whose animation block has `pieces` pieces. Null: it runs COB,
	// as every unit does in a game that is not Enabled().
	Unit* Create(int kind, unsigned char* cob, uint32_t pieces);
	void Destroy(Unit* u);
	void Gone(const UnitStruct* unit);      // a unit's script object is let go, Lua or not: its number is free for another
	void Restart(Unit* u);                  // pieces at rest, then Create: a unit taken over from COB

	// The engine's entries, by the script's name in the .cob (host.h, UgHostCall and UgHostQuery).
	int Start(Unit* u, const char* name, int argc, const int32_t* args, uint32_t callback, int now);
	int Query(Unit* u, const char* name, int32_t io[4]);
	void Tick(Unit* u);

	// A saved game: each part of the unit as bytes, null when there is nothing to keep, for a section of
	// its own; and back in this order, after the load has made the unit again. bytes null: a save without
	// that part. One that is not whole is left out alone.
	enum Part { PART_BAYS, PART_MOVES, PART_DRONES, PART_SELF, PARTS };     // SELF: its table (host.h, UgHostKeep and UgHostRestore)
	const char* PartName(Part part);
	const void* Keep(Unit* u, Part part, size_t* size);
	void Restore(Unit* u, Part part, const void* bytes, size_t size);
	// The same for what the units of the unit's player share: null for all but one unit of a player,
	// which need not run a Lua script.
	const void* KeepShared(const UnitStruct* unit, size_t* size);
	void RestoreShared(const UnitStruct* unit, const void* bytes, size_t size);

	// Errors the player has not been shown: said in the chat, from the game thread, in play.
	extern volatile long g_news;
	void Announce();

	// For LuaExtensions: whether `unit` is an extension, finished or not, and is hit by itself; and the
	// number of the unit a slot of `unit` with that weapon aims at, 0 for none.
	enum { EXTENSION_PART = 1, EXTENSION_TARGETABLE = 2 };
	int Extension(const UnitStruct* unit);
	int AimsAt(UnitStruct* unit, const WeaponStruct* weapon);

	// The player's press in the unit's menu: script:Menu is told at the unit's next tick.
	bool MenuPress(UnitStruct* unit, const LcValue& pressed);
	// What the unit of that number is to the one it is on or belongs to, and the hardpoint it is on;
	// null: nothing. own: it is of the player that asks.
	const char* RoleOf(int unit, bool own, char hardpoint[32]);
	bool Shared(int player, const char* name, LcValue* out);    // what a player's units share (self:SetShared); player: 1..

	// For LuaDrones:
	UgUnit* HostOf(const UnitStruct* unit);     // the unit's script; null: it runs no Lua
	// The build menu's queue, for a menu that is drawn by another: with what a unit keeps for its hardpoints.
	void QueueBuild(const char* name, UnitStruct* unit, int amount);
	int QueuedOf(UnitStruct* unit, int type);
	int BuiltBy(int unit);                      // the number of the Lua unit it was built on a piece of, 0 for none
	int SetDown(UnitStruct* unit, int other, const double* xz, char* why);  // as self:Detach does, at any distance
	bool HasPiece(const UnitStruct* unit, int piece);
	void Spray(UnitStruct* unit, const UnitStruct* on);     // the nano spray of one step of its work
	void OwnPoints(UnitStruct* unit);           // the patrol it was just given goes round the points given, and the engine adds none
	bool PointsHold(const UgTask& task);        // of a saved task: as many points as its kind has, all on the map
	int Step(const UnitStruct* unit, int axis);     // how far it came in the last tick, 65536 a map pixel: 0 x, 1 up, 2 z

	void __stdcall Command(char* argv[]);   // +units
}

#endif
