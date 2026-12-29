#pragma once
#include "config.h"

// The chat commands of what runs Lua: +units (LuaUnits.h), in a build that has it.
#if LUA_ENABLE
namespace LuaCommands
{
	void Install();
}
#endif
