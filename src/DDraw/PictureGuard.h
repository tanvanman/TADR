#pragma once

// A damaged PCX picture cannot crash or hang the game, or run code.
//
// The engine makes room for the size its header gives, negative or not, and unpacks it until that is
// full, even past the end of the file, where it can go on for ever (0x4CAF30, 0x4CAA40). Both it and the
// reader of a palette (0x4CB080) are replaced by ones that stop there (PcxFile.h). A picture cut short
// is drawn as far as it goes. One with no readable size is as a missing one, which a unit's picture
// can be; a screen of the menus cannot, and is black. A palette that cannot be read is the game's own.
// A missing screen or palette still ends the game. A whole picture is as before.
//
// The sparks of the main menu are drawn as if the menu and the picture behind it were of 640 by 480
// (0x425B80), past the end of a smaller one: there are none on such a menu.

namespace PictureGuard
{
	void Install();
	void Shutdown();
}
