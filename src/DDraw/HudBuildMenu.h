#pragma once

// All of the selected builder's build pages as one list, for the Lua widgets, and the player's
// click on one of its entries. TA itself only ever holds the page it shows.
#include "config.h"

#if LUA_WIDGETS_ENABLE
#include "../widgets/host.h"

struct UnitDefStruct;

namespace HudBuildMenu
{
	// TA's arrows and tabs go by their name (0x41AA75), before any unit of that name: Core's Build
	// tab is called CORBUILD, and so is a unit.
	int Key(unsigned char quickkey);                // the capital letter or the sign that presses a button, or 0
	bool IsPageButton(const char* name);
	const UnitDefStruct* Type(const char* name);    // the unit type of that name, up to 32 letters, or NULL
	// How many types this one's pages offer. The engine's own list lacks some of Twilight's factories.
	int Count(const UnitDefStruct* def);
	bool Has(const UnitDefStruct* def, const UnitDefStruct* type);
	// In the order of the pages. Their ids are WG_MENU_ID + the unit type's. whole: TA's other
	// pages have nothing else that the page it shows does not have.
	int Buttons(WgButton* out, int max, bool* whole);
	// The .GAF in which TA's own menu finds its picture of the type, as the selected unit offers it.
	bool PictureFile(const char* type, char* path, size_t size);
	// What TA's own button does (0x41AA00): a building is taken on the pointer, a unit goes into
	// the factory's queue or out of it.
	void Press(int id, bool right);
	// Keeps TA's panel on its orders while a widget shows the builds. False if that would hide
	// something, or there is no such choice.
	bool HasOrdersPage();
	void KeepOrders(bool on);
	// What a Lua unit script shows of its unit there (self:SetMenu), and the player's press (script:Menu).
	int UnitMenu(WgUnitValue* out, int max);
	int UnitMenuPress(const WgUnitValue* pressed);
	void GameEnded();
}
#endif
