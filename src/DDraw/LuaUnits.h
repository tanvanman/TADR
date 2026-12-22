#pragma once
#include "config.h"

// The units' scripts in Lua (../units/host.h), beside COB: a unit type whose scripts folder has
// NAME.lua next to NAME.cob runs the Lua file, on the engine's own COB object. CobInterpreter.cpp
// makes every call here, where it would run the type's COB program: the engine asks a Lua unit what
// it asks a COB one, by the names its .cob has, and gets the answers there.
//
//   * A unit type needs its .cob still: the engine finds a script by its name in that file
//     (0x4B0A70, 0x4B0BC0) before it calls it, and a unit made without one has no COB object
//     (CobInterpreter.cpp, a refused script's unit type). So a Lua callback is called when the .cob
//     has the script of that name, and the pieces are the .cob's, in its order.
//   * A file that does not load, for a mistake in it or a piece the model lacks, leaves the type on
//     its COB program, with the reason in the log and in the chat.
//   * Skirmish and campaign games only (Enabled()). The engine reads the types' scripts at each
//     level's load (0x42D8EF) and releases them at its teardown: the Lua files are read then too,
//     in such a game, whose type is known by then, and in no other. A unit is given its Lua script
//     at its first entry, in play. In a network game, and in the recording of one, no Lua file is
//     read and every unit runs its COB program: nothing of this is sent, and a Lua script that did
//     not do exactly what the COB one does would desync the game.
//   * It runs on TADR's COB interpreter (COB_INTERPRETER_ENABLE). Where the recorder's
//     IncScriptSlotsLimit has the engine's interpreter run the scripts, no unit runs a Lua one.
//   * The pieces are written where COB writes them (CobVm.h, THE PIECES), and the effects go through
//     the object's vtable as the runner calls it, so the engine's readers, the picture and a saved
//     game find a Lua unit as they find a COB one. A unit's own values are not saved: loaded from a
//     saved game, a unit starts through Create again, its pieces where they were.
//   * One thread at a time. The engine reads the script files on its loader thread, with no unit
//     alive, and runs every entry on the game thread (CobInterpreter.cpp, Script); so do these.
//
// +units reload [NAME] reads the Lua files again in a running game, +units errors lists what went
// wrong, +units time what the scripts cost (LuaCommands.cpp).
#if LUA_UNIT_SCRIPTS_ENABLE

#include <cstdint>

namespace LuaUnits
{
	struct Unit;

	// A skirmish or a campaign mission.
	bool Enabled();

	// At the read of a unit type's script: its Lua file, the .cob's path with .lua, read and run.
	// blob is the .cob; relocated: the engine's load has made its tables pointers. The kind's number
	// for Create(); 0 when there is no Lua file.
	int LoadKind(const char* cobPath, const void* blob, uint32_t pieces, bool relocated);
	bool ReloadKind(int kind);              // false: the new file failed, and the units keep the old
	void DropKind(int kind);                // with the Lua host itself, when it was the last
	bool KindRuns(int kind);

	// A unit on the COB object `cob`, whose animation block has `pieces` pieces. Null: it runs COB,
	// as every unit does in a game that is not Enabled().
	Unit* Create(int kind, unsigned char* cob, uint32_t pieces);
	void Destroy(Unit* u);
	void Restart(Unit* u);                  // pieces at rest, then Create: a unit taken over from COB

	// The engine's entries, by the script's name in the .cob (host.h, UgHostCall and UgHostQuery).
	int Start(Unit* u, const char* name, int argc, const int32_t* args, uint32_t callback, int now);
	int Query(Unit* u, const char* name, int32_t io[4]);
	void Tick(Unit* u);

	// Errors the player has not been shown: said in the chat, from the game thread, in play.
	extern volatile long g_news;
	void Announce();

	void __stdcall Command(char* argv[]);   // +units
}

#endif
