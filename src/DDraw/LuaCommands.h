#pragma once
#include "config.h"

// The chat commands of what runs Lua: +hud (HudSettings.h) and +units (LuaUnits.h), each in a build
// that has its part.
#if LUA_CORE
namespace LuaCommands
{
	void Install();
}
#endif
