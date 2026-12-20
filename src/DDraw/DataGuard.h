#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

// What the engine reads from a game's data files other than its units, weapons, features and maps, in
// whichever folder a mod has them: the sides, the sight tables, the sounds, the help and the units added
// to build menus. Each is used as the file has it. DISASSEMBLED, with what is true of it:
//   * sidedata.tdf: five sides fit (0x429F50, 0x431ADA), none is a division by zero (0x47A8FE, 0x47B1F0),
//     an empty name is stepped over (0x4768E4), a side's panel pictures are drawn without a look
//     (0x467D70), a logo of more than 800 rows on the display overruns a table of them (0x4C7580);
//   * los.tdf: at least two tables (0x482363), 0 to 8192 lines each, no more points in a line than it has
//     numbers for (0x4336F0); and a unit's sight of less than one table's 32 is the one before the first;
//   * sound.tdf: one category at least (0x47FD99);
//   * help.tdf: a '|' in each line (0x45F9E4);
//   * download\*.tdf: five units a file (0x42DDDE).
// What fits is used as it is. Where the engine names what is missing and ends the game, it still does.
namespace DataGuard
{
	void Install();
	void Shutdown();
}

#endif
