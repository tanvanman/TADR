#pragma once

// The game's palette and colour tables (palettes\PALETTE.PAL, .ALP, .SHD, .LHT) and the menus' palette
// (palettes\GUIPAL.PAL), read when the game starts (0x4264EF) and again by each battle's loading screen
// (0x49812E). The engine reads each whole and copies the size it expects from it (0x400, 0x10000, 0x2000,
// 0x2000 bytes) with no look at how much was read: a short file makes it read past the block, and the menus'
// palette missing when a battle loads crashes it.
//
// - A whole file is taken as the engine takes it: its first bytes, the rest left alone.
// - A short one is mended: the bytes it lacks are the game's own. For a table, the one the engine makes from
//   the palette when there is no file (0x4BA750, 0x4BADF0, 0x4BABD0); for the game's palette, TADR's copy of the
//   original; for the menus' one, the one in use, and 0 when the game starts, before there is one.
//   A table that cannot be read is the engine's own whole. A palette that cannot be read still ends the game,
//   as it did, with its name in a box (0x4B6290).
// - Each is logged once.
//
// palettes\*.PCX are PictureGuard's.

namespace PaletteGuard
{
	void Install();
	void Shutdown();
}
