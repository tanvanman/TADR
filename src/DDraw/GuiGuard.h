#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

// A menu's layout, guis\*.gui: what the parser (TdfGuard.h) read from it is safe as text, and here as a
// menu. DISASSEMBLED, GUI_Load 0x4AA8F0, whose reader is 0x4AEAC0:
//   * a screen has room for 200 gadgets, its sliders' arrows (two each) among them, and nothing counts;
//   * a file that is missing, is empty or has no section leaves the caller an unset or freed screen;
//   * a panel wider or higher than the display gives its screen back while it is still the top one. Build
//     menus of real mods are 640 high, so this is reached by any of them on a lower display;
//   * a button's stages, a slider's text, a text field's maxchars, a list's attribs and a list's place are
//     used as they are;
//   * 121 of the 181 callers that look a gadget up by name use the answer "there is none", -1, as an index.
//
// WHAT THIS DOES. A value the engine can take is left as it is, at load and in use. Past that: gadgets that
// do not fit are left out, a layout that cannot be read is an empty panel, and what a panel has outside
// the display is not drawn. A screen's block is larger than the engine's: there is a gadget at -1 that holds
// only the screen's name (GUIMEMSTRUCT.GUIName is inside it), and room after the last for the arrows and
// for a build menu's BUTTON (a byte, 0x41AE57).
// A briefing adds a row gadget for each line its TextRegion is high (0x476FDD), with no limit: no more are
// added than the block has room for.
// A gadget the engine does insist on still ends the game with its "Error in GUI layout".
namespace GuiGuard
{
	void Install();
	void Shutdown();
}

#endif
