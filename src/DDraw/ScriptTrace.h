#pragma once
// What each unit's script is asked and what it does, tick by tick, written to a file in the game
// folder: the test that runs a unit type on its COB program beside the same type on a Lua script
// (src/units/test/ingame) compares the two units' lines. Only in the debug-pipe build, and only
// while the pipe's script_trace command has it on; otherwise SCRIPT_TRACE compiles to nothing.
//
// A line is `tick unit what...`, the unit by its index in the engine's array:
//   U name                the unit's type, before its first line
//   C name now a0 a1..    the engine starts a script, with its words
//   Q name a0 a1 a2 a3    the engine asks one for its words
//   R result [a0..a3]     what that call gave back (a query's words after it)
//   D where value         a started script's answer to the engine's waiter; where: the waiter's place in the unit's record, -1 outside it
//   E piece type          a particle emitter (the object's entry 0x30)
//   X piece flags         a piece thrown off (0x34)
//   S id value            one of the unit's values set (0x40)
//   A unit piece          a unit taken onto a piece (0x38); unit: 1, or 0 when the number named none
//   O unit                a carried unit set down (0x3C); unit as above
//   P piece x z y xt zt yt flags    a piece that is not as it was at the unit's last tick
//   Z                     the unit's script object is gone
#include "config.h"
#if defined(TADR_DEBUG_PIPE) && COB_INTERPRETER_ENABLE
#include <string>

namespace ScriptTrace
{
	extern bool g_on;

	// The pipe's command: `start FILE` (a name inside the game folder), `stop`. Its reply.
	std::string Command(const std::string& verb, const std::string& file);

	void Line(const unsigned char* cob, const char* format, ...);
	void Pose(const unsigned char* cob);    // after the unit's script tick: its changed pieces
	void Gone(const unsigned char* cob);
	void Done(const unsigned char* cob, unsigned callback, int value);     // a start's answer, and whose it is
}
#define SCRIPT_TRACE(call) do { if (ScriptTrace::g_on) ScriptTrace::call; } while (0)
#else
#define SCRIPT_TRACE(call) ((void)0)
#endif
