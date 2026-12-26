#pragma once

// The battle room's lists of unit limits (SAVEGAME\*.LST, "Load List" on the restriction screen). The engine
// reads one (0x44B140) without a look at whether it opened, how long it is or what fread gave back: a file it
// cannot open crashes the game, a short one applies values it never read, and a count of two billion keeps it
// searching the units for minutes.
//
// - The list is read by ours instead, with the same result for a whole file: each entry in order sets the
//   limit of the first unit (from the second) with its key, in the first row for that unit; a later entry
//   for the same unit wins. Every limit goes through: the engine takes any.
// - Only whole entries are applied; a file that cannot be opened, or has no count, changes nothing. Either is
//   logged.
// - The list's path is made in its 0x100 bytes (0x44B46F): one too long for them opens nothing, where the
//   engine wrote past them.
//
// Units are found through a table made once a list, not by searching them for each entry.

namespace ListGuard
{
	void Install();
	void Shutdown();
}
