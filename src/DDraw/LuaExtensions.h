#pragma once

#include "config.h"

#if LUA_UNIT_SCRIPTS_ENABLE

struct UnitStruct;

// What a shot or a blast does to an extension: a unit on a hardpoint of its host's, finished or not
// (docs/lua-unit-scripts.md, Hardpoints). On a targetable hardpoint it is hit and hurt by itself; on
// any other it is a part of its host, which takes the hit. The engine goes by the map's squares, so on
// its own it hurts an extension only where that one stands out from its host. Decided where the
// engine decides damage: on the machine of whoever fired.
namespace LuaExtensions
{
	void Install();                         // after OffMapAircraft, whose call it goes on to
	void Uninstall();
	void Host(const UnitStruct* unit, bool has);    // each tick of a Lua unit: it has hardpoints
}

#endif
