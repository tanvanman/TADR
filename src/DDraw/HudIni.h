#pragma once

// hud.ini beside the exe: the player's HUD choices and what widgets save. Never part of a mod.
namespace HudIni
{
	bool Read(const char* section, const char* key, char* out, unsigned size);  // false = not there
	void Write(const char* section, const char* key, const char* value);
}
