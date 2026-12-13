#pragma once

#include "config.h"

#if COB_STATICS_ZERO_ENABLE

// A new unit's COB statics start at zero.
//
// THE BUG. The unit's script setup 0x485D40 attaches the loaded script file to the unit's COB object
// with 0x4B0720 (thiscall(object, file), ret 4), from its one call at 0x485DAC. 0x4B0720 takes the
// statics -- file+0x10 words (0x4B0759) -- from the heap's realloc 0x4D84A0 (0x4B0769) into *(object+0x10)
// and writes nothing into them; its `rep stos` (0x4B078A..0x4B0791) clears the piece-state block (+0x14) only,
// and the realloc does not zero. So a script starts on whatever the heap block held, often a dead
// unit's statics, and a script that reads a static before writing it branches on that: differently
// from one machine, session or build to the next. Measured on Escalation: ARMNUKEBOMBER's and
// ARMFSCAR's first SmokeUnit pass took its water test, and so opened their wings, by such a leftover.
// Script authors write for zero. DISASSEMBLED from the stock exe; 0x485DAC is 0x4B0720's only caller,
// and no stored address names it.
//
// WHAT THIS DOES. Install() redirects the call at 0x485DAC to Attach(), which runs 0x4B0720 and then
// zeroes the statics, before the setup runs the script's Create (0x485DE6). A unit's statics change
// only where a script read a static before writing it, so a game whose scripts never do is unchanged.
// A saved game's units are made through the same setup and then take their statics from the save:
// the unit loader 0x487080 creates the unit (0x48718E) and then loads its script object (0x487600 ->
// 0x4B2040), which reads the saved statics over these zeros (0x4B2112..0x4B2126) once the record's
// size matches (0x4B207E); a record that does not match leaves them at zero.
// It changes what such a script does, so it is a config switch (COB_STATICS_ZERO_ENABLE).
//
// SAFE ACROSS BUILDS AND MODS. The call is placed only when the five bytes at 0x485DAC are still the
// stock call to 0x4B0720 and 0x4B0720 up to its statics' store (0x4B0720..0x4B0770) is the stock code, and
// is read back after; otherwise nothing is installed and one line is logged.
namespace CobStatics
{
	void Install();
	void Shutdown();
}

#endif // COB_STATICS_ZERO_ENABLE
