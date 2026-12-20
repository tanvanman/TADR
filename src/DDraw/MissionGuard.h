#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

// A damaged briefing or campaign does not crash the game.
//
// THE BUG. DISASSEMBLED from the stock exe:
//   * a word as wide as the room for it is wrapped for ever, and written past its block (0x4AC5A9): in a
//     briefing, in any message box, and in the restart menu, which shows the mission's name;
//   * a briefing with more than 16 line ends inside its "&R..&" highlights is written past its block too
//     (0x476D49), and a line of 128 characters or more past its gadget (0x47730C);
//   * a campaign's results have room for 25 missions, with the pointer to the maps' object after them
//     (0x41DC97), and their names for 128 characters each, on average (0x41EAA0);
//   * a side with no campaign gets a list that was never written, and an empty file in camps hides every
//     campaign after it (0x476A60); a file list has room for 3000 (0x4AF320);
//   * a campaign that is not there is named in 128 bytes of stack (0x43523E).
//
// WHAT THIS DOES. Those functions, or the one instruction, are replaced: WordWrap.h says what a text
// becomes. A campaign of more than 25 missions is played whole, but the results past the 25th are not
// kept, as there is no place for them in a saved game either. What worked stays as it was.
//
// Where the engine is not the code this was written against, nothing is installed; one line is logged
// either way.
namespace MissionGuard
{
	void Install();
	void Shutdown();
}

#endif
