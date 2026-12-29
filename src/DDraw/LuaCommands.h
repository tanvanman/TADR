#pragma once
#include "config.h"

// The chat commands of what runs Lua: +hud (HudSettings.h) and +units (LuaUnits.h).
#if LUA_ENABLE
namespace LuaCommands
{
	void Install();
}
#endif
