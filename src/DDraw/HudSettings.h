#pragma once
#include "oddraw.h"

// The player's HUD panel, opened and closed with Ctrl+F3 or +hud: which of TA's parts are shown,
// replaced by a widget or off, and which Lua widgets run. All positions are screen pixels.
namespace HudSettings
{
	// A skirmish or a campaign mission. In a network game, and in the recording of one, the HUD is as
	// the archives have it: no panel, none of the player's choices, and no widgets from loose files.
	// Any archive TA loads counts, also one a player added.
	bool Allowed();
	bool Open(RECT* area = NULL);                           // never while not allowed
	void Toggle();
	void Draw(BYTE* bits, int pitch, int width, int height);
	bool Mouse(UINT msg, WPARAM wParam, int x, int y);      // true: taken
	bool Key(UINT msg, WPARAM wParam);
	void __stdcall Command(char* argv[]);                   // +hud, added by LuaCommands.cpp
}
