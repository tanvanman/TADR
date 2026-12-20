#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

// A damaged map does not end the game: the menus show it greyed out, and say "Invalid map" when it is
// selected.
//
// THE BUG. A map's .ota is read when the map is only listed, and the code that reads it trusts it.
// DISASSEMBLED from the stock exe:
//   * a file with no [GlobalHeader], or one the parser cannot read, ends the game with a box (0x4369F4,
//     0x4B6290) while the list is built, so one bad file in Maps closes the game for every other map;
//   * the list's line "memory  Players: numplayers" is put into 100 bytes of stack (0x444AA8) from two
//     values of up to 127 characters each, the names of the files a map points to into 256 with their
//     directory (0x4354E9, 0x4355D6), and the units its objectives name into blocks of 0x2C to 0x40
//     bytes (0x48E010), all with no bound: selecting the map is enough;
//   * an objective that does not start with a letter leaves the buffer its name is read into as the
//     stack had it, and that is copied (0x48E2CC, 0x48E38A, 0x48E496, 0x48E57F);
//   * a feature placed outside the map is written through a null cell (0x423254).
// A map whose .tnt is missing or damaged is listed too, and ends the game when a level loads it; so does
// one that names a feature no feature file has (0x422522), and in a skirmish one that leaves out the
// number of a player's start position (0x497021). Its name is copied with no bound where it is translated
// (0x435AAD) and where a host tells the others (0x444E17, 0x44A51A); a mission's `maxunits` of 6554 or
// more gives a table too small for it (0x4854EA), and a unit with no name is compared through a null.
//
// WHAT THIS DOES. The one function that builds the list, 0x434BF0, asks this module about each map. One
// that cannot be used is left out of the engine's own list -- which the default map and the recorder's
// random map come from -- and kept here with the reason. The two menus that choose a map (SELMAP.GUI, for
// a skirmish and for a battle room's host) then show these too, with the list's own greyed rows.
// Selecting one shows why in place of the map's description and does not load it; choosing one is
// refused with a box, and the menu stays. The .tnt is only looked at (there, and its header) for the
// list, and read whole when the map is chosen.
// Every other way to a map (the saved one, a lobby's, Start, a campaign's mission) goes through
// 0x435DA0, which now answers "not loaded" for a damaged one, as it does for one that is not there.
//
// What a map may hold is what the engine's own blocks hold, OtaFile.h; nothing else is refused. What can
// be cut or left out without changing a game is, in place of being refused: the text of the menu's line,
// a briefing or sound whose path is too long to open, a feature outside the map, what a unit's order
// has past 255 characters.
//
// Needs TdfGuard, whose parser is the one that can be asked to report an error. Where the engine is not
// the code this was written against, nothing is installed; one line is logged either way.
namespace MapGuard
{
	void Install();
	void Shutdown();
}

#endif
