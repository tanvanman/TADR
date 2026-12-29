#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

// A line of an AI profile (ai\*.txt) that the engine cannot take does no harm.
//
// THE BUG. A level loads the profile its map, or the menu, names (0x4648E0) and runs each line as a
// command of the console (0x4B7A30); so does a unit's own AI text in its .fbi (0x40A00E, 0x40A0CE).
// DISASSEMBLED from the stock exe:
//   * a line's words go into 126 bytes; a longer one is never finished, and its loop writes zeros up the
//     stack until that ends (0x4B74C9, 0x4B74D5). "//" is no comment for it, only "#" is;
//   * a first word it does not know is put into a path of 60 bytes of stack with no bound (0x4179CF): 47
//     characters reach the return address. Profiles in use do, with a line of "/////", "-----" or "=====";
//   * ReloadAIProfiles in a profile, or a file of debugdat that names itself, has no end, and DebugBreak
//     stops the game where its debug flags are on.
// All but the first need what a level registers after its profile has run, the console (0x4919C8,
// then 0x4919D7): so the first game of a session is safe, and the next, or a restart, is not.
//
// WHAT THIS DOES. A line is cut to the words that fit, a path to one no file has, and those three are
// passed over. Every other line does what it did, the console's other commands included.
//
// Where the engine is not the code this was written against, nothing is installed; one line is logged
// either way.
namespace AiProfileGuard
{
	void Install();
	void Shutdown();
}

#endif
