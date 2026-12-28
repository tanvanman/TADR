#pragma once

// A damaged font (.FNT) cannot crash or hang the game, or run code.
//
// The engine reads a font whole (0x4BBE50) and draws from it whatever its table and glyphs say, past its
// end too (0x4CCF60, 0x4C14F0, 0x4C1480): a glyph of width 0 is drawn 256 pixels wide, one of height 0
// for ever, and every glyph as far above its line as the font says, off the place it tested. Each font
// it reads is mended when it is read (FntFile.h): COMIX and smlfont, read at the start by the engine or
// by the recorder (0x491378), a side's (0x431BF1), and a menu's (0x4A8F8F, 0x4A8FDC). A letter whose glyph is
// past the end has none, one cut short is blank past it, and a height of 0 is 1 row, blank. A font too
// short for its header is blank. The font of a menu that is closed is freed (0x4A95A7), and the default one is
// chosen in its place when it was the one in use, as a menu whose own is missing would draw with it.
// The engine's drawer is replaced by one that draws the same, but no row off the surface (FntFile.h).
// A whole font is as before.

namespace FontGuard
{
	void Install();
	void Shutdown();
}
