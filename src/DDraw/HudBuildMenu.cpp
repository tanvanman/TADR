#include "HudBuildMenu.h"

#if LUA_WIDGETS_ENABLE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "tamem.h"
#include "tafunctions.h"
#include "taHPI.h"
#include "Gaf.h"
#include "../widgets/gaf.h"
#include "../widgets/menu.h"
#include "LuaUnits.h"
#include "../units/host.h"

namespace
{
	const int PAGES = 8;                            // a unit's page is a number of three bits
	const int MOST_GADGETS = 512;

	enum { FROM_NONE, FROM_PAGE, FROM_COMMON };     // where TA's menu finds an entry's picture
	struct Entry { unsigned short type; int page; bool download; WgGadget at; char from; };
	struct Menu
	{
		std::vector<Entry> builds;
		bool whole, tabs, weapons, fitted;
	};
	std::map<unsigned, Menu> s_menus;               // by the builder's type, for one game
	std::set<unsigned> s_kept;                      // slots of the units taken off their build page

	TAdynmemStruct* Main() { return *TAmainStruct_PtrPtr; }
	typedef _GAFSequence*(__stdcall* FindGafFn)(int bank, const char* name);
	const FindGafFn FindGaf = (FindGafFn)0x4B8D40;  // a sprite of a GAF TA has loaded

	// The one unit TA's panel is for: ours, and selected.
	UnitStruct* Shown()
	{
		TAdynmemStruct* ta = Main();
		const unsigned i = ta->ShowRangeUnitIndex;
		if (!i || i >= ta->UnitArraySlots)
			return NULL;
		UnitStruct* u = &ta->BeginUnitsArray_p[i];
		return u->UnitID && u->UnitType && (u->UnitSelected & UnitSelected_State)
			&& u->cOwnerID == (unsigned char)ta->LocalHumanPlayer_PlayerID ? u : NULL;
	}

	// Whether TA's own button places the type on the map or queues it. The stock exe places a building
	// and queues a mobile unit (0x41AB7F tests the type's bmcode); Escalation's places whatever a
	// mobile builder builds and queues what a building builds (0x41AB83 tests the shown unit's).
	bool PlacedByBuilder()
	{
		static const BYTE builder[] = { 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x8B, 0x88, 0x9E, 0x7E, 0x03, 0x00 };   // mov eax,[main]; mov ecx,[eax+37E9E]
		static const bool is = !memcmp((const void*)0x41AB62, builder, sizeof builder);
		return is;
	}

	unsigned TypeOf(const char* name)
	{
		const UnitDefStruct* def = HudBuildMenu::Type(name);
		return def ? def->UnitTypeID : 0;
	}

	void ReadDownloads(unsigned builder, std::vector<DownloadEntry>* out)
	{
		const DownloadRecord* records = Main()->DownloadRecords;
		for (int r = 0; records && r < (int)Main()->DownloadRecordCount; r++)
		{
			const DownloadRecord& record = records[r];
			for (int i = 0; i < min(record.count, 5); i++)
				if (record.entries[i].builder == builder && record.entries[i].menu)
					out->push_back(record.entries[i]);
		}
	}

	// One page's file: the unit's own, else the download page of the player's side, as 0x41ACE0.
	int ReadPage(const UnitDefStruct* def, int page, std::vector<WgGadget>* out)
	{
		TAdynmemStruct* ta = Main();
		char path[300];
		unsigned size = 0;
		_snprintf_s(path, sizeof path, _TRUNCATE, "%.255s%.31s%d.GUI", ta->desktopGUI.BuildMenuDirectory, def->UnitName, page);
		char* data = readfile_HPI(path, &size);
		if ((!data || !size) && page)
		{
			if (data)
				freeTAMem(data);
			data = NULL;
			const PlayerInfoStruct* info = ta->Players[(unsigned char)ta->LocalHumanPlayer_PlayerID % 10].PlayerInfo;
			const unsigned side = info ? (unsigned char)info->RaceSide : 99;
			if (side >= ta->RaceCounter || side >= 5)
				return 0;
			_snprintf_s(path, sizeof path, _TRUNCATE, "%.255s%.3sDL.GUI", ta->desktopGUI.BuildMenuDirectory,
				ta->RaceSideDataAry[side].nameprefix);
			data = readfile_HPI(path, &size);
		}
		if (!data)
			return 0;
		out->resize(MOST_GADGETS);
		const int n = WgReadGui(data, size, &(*out)[0], MOST_GADGETS);
		freeTAMem(data);
		return n > MOST_GADGETS ? 0 : n;
	}

	bool Offers(const Menu& menu, unsigned type)
	{
		return std::any_of(menu.builds.begin(), menu.builds.end(), [type](const Entry& e) { return e.type == type; });
	}

	const Menu& MenuOf(const UnitDefStruct* def)
	{
		const std::map<unsigned, Menu>::const_iterator known = s_menus.find(def->UnitTypeID);
		if (known != s_menus.end())
			return known->second;

		Menu& menu = s_menus[def->UnitTypeID];
		menu.whole = true;
		menu.tabs = menu.weapons = menu.fitted = false;
		std::vector<DownloadEntry> downloads;
		std::vector<WgGadget> g;
		std::set<std::string> weapons;
		ReadDownloads(def->UnitTypeID, &downloads);
		bool first = true;
		for (int page = 0; page < min((int)def->GUINum, PAGES); page++)
		{
			if (!page && !(def->UnitTypeMask_0 & UNITINFOMASK_0::ownorderspage))
				continue;
			const int n = ReadPage(def, page, &g);
			if (n <= 0)
				continue;
			std::vector<unsigned> type(n);
			std::vector<bool> download(n);
			for (int i = 1; i < n; i++)
			{
				type[i] = TypeOf(g[i].name);
				// TA greys a page's build buttons by whether it has the unit, all but the last
				if (page && i < n - 1 && (g[i].attribs & 4))
					g[i].grey = type[i] == 0;
			}
			for (const DownloadEntry& d : downloads)
				if (d.menu - 1 == page && d.button + 4 < n)
				{
					char name[33] = {};
					memcpy(name, d.unit, sizeof d.unit);
					type[d.button + 4] = TypeOf(name);
					download[d.button + 4] = true;
					g[d.button + 4].grey = type[d.button + 4] == 0;
					strncpy_s(g[d.button + 4].name, sizeof g[0].name, name, _TRUNCATE);
				}
			std::set<std::string> here;
			for (int i = 1; i < n; i++)
			{
				if (g[i].id != 1 || !g[i].active)
					continue;
				if (HudBuildMenu::IsPageButton(g[i].name))
					menu.tabs |= strstr(g[i].name, "ORDERS") != NULL;
				else if (type[i])
				{
					if (!g[i].grey && !Offers(menu, type[i]))
						menu.builds.push_back({ (unsigned short)type[i], page, download[i], g[i], FROM_NONE });
				}
				else if (g[i].attribs & 8)
					here.insert(g[i].name);             // a weapon to stockpile
			}
			menu.weapons |= !here.empty();
			if (!first && here != weapons)
				menu.whole = false;
			weapons = here;
			first = false;
		}
		return menu;
	}

	// The first frame's size of a picture in a .GAF file. False: it is not in there.
	bool PictureSize(const char* gaf, unsigned size, const char* name, short* w, short* h)
	{
		const WgGaf file = { gaf, size, 0 };
		WgGafFrame* frames;
		const char* why;
		if (!gaf || !WgGafFrames(&file, name, &frames, &why))
			return false;
		*w = (short)frames[0].w;
		*h = (short)frames[0].h;
		free(frames);
		return true;
	}

	// The .GAF TA looks in first for an entry's picture: the unit's own for a download, else the page's.
	void PagePictures(const Entry& e, const UnitDefStruct* builder, char* path, size_t size)
	{
		const char* const folder = Main()->desktopGUI.field_AB6;
		if (e.download)
			_snprintf_s(path, size, _TRUNCATE, "%.200s%.31s_gadget.GAF", folder, e.at.name);
		else
			_snprintf_s(path, size, _TRUNCATE, "%.200s%.31s%d.GAF", folder, builder->UnitName, e.page);
	}

	// TA makes a button the size of its picture (0x4A8DCB), whatever the page's file says: one of the
	// page's own .GAF, else of commongui's (0x4A8BEA), or for a download the unit's.
	void FitToPictures(Menu* menu, const UnitDefStruct* def)
	{
		const int common = Main()->desktopGUI.commongui_GAF;
		char path[300], open[300] = "";
		char* data = NULL;
		unsigned size = 0;
		menu->fitted = true;
		for (Entry& e : menu->builds)
		{
			PagePictures(e, def, path, sizeof path);
			if (strcmp(path, open))
			{
				if (data)
					freeTAMem(data);
				size = 0;
				data = readfile_HPI(path, &size);
				strcpy_s(open, path);
			}
			if (PictureSize(data, size, e.at.name, &e.at.w, &e.at.h))
			{
				e.from = FROM_PAGE;
				continue;
			}
			if (e.download || !common)
				continue;
			_GAFSequence* const found = FindGaf(common, e.at.name);
			const _GAFFrame* const frame = found ? Index2Frame_InSequence(found, 0) : NULL;
			if (frame)
			{
				e.at.w = frame->Width;
				e.at.h = frame->Height;
				e.from = FROM_COMMON;
			}
		}
		if (data)
			freeTAMem(data);
	}
}

const UnitDefStruct* HudBuildMenu::Type(const char* name)
{
	char copy[33];
	strncpy_s(copy, sizeof copy, name, _TRUNCATE);
	const unsigned id = copy[0] ? UnitName2ID(copy) & 0xFFFF : 0;
	return id && id < Main()->UNITINFOCount ? &Main()->UnitDef[id] : NULL;
}

bool HudBuildMenu::IsPageButton(const char* name)
{
	return strstr(name, "PREV") || strstr(name, "NEXT") || strstr(name, "ORDERS") || strstr(name, "BUILD");
}

int HudBuildMenu::Count(const UnitDefStruct* def)
{
	return (int)MenuOf(def).builds.size();
}

bool HudBuildMenu::Has(const UnitDefStruct* def, const UnitDefStruct* type)
{
	return Offers(MenuOf(def), type->UnitTypeID);
}

int HudBuildMenu::Key(unsigned char quickkey)
{
	return quickkey >= 'a' && quickkey <= 'z' ? quickkey - 32 : quickkey > ' ' && quickkey < 127 ? quickkey : 0;
}

int HudBuildMenu::Buttons(WgButton* out, int max_, bool* whole)
{
	typedef int(__stdcall* QueuedFn)(const UnitStruct* unit, int type);
	const UnitStruct* u = Shown();
	*whole = true;
	if (!u)
		return 0;
	const Menu& menu = MenuOf(u->UnitType);
	if (!menu.fitted)
		FitToPictures(&s_menus[u->UnitType->UnitTypeID], u->UnitType);
	const TAdynmemStruct* ta = Main();
	*whole = menu.whole;
	int n = 0;
	for (; n < (int)menu.builds.size() && n < max_; n++)
	{
		const Entry& e = menu.builds[n];
		const UnitDefStruct* def = &ta->UnitDef[e.type];
		WgButton* b = &out[n];
		memset(b, 0, sizeof *b);
		b->id = WG_MENU_ID + e.type;
		b->kind = WG_BUTTON_BUILD;
		_snprintf_s(b->unit, sizeof b->unit, _TRUNCATE, "%.31s", def->UnitName);
		strncpy_s(b->name, sizeof b->name, b->unit, _TRUNCATE);
		b->queued = ((QueuedFn)0x439D80)(u, e.type);
		b->held = ta->PrepareOrder_Type == ordertype::BUILD && (unsigned short)ta->BuildUnitID == e.type;
		b->key = Key(e.at.key);
		b->page = e.page;
		b->x = e.at.x;
		b->y = e.at.y;
		b->w = e.at.w;
		b->h = e.at.h;
	}
	return n;
}

bool HudBuildMenu::PictureFile(const char* type, char* path, size_t size)
{
	const UnitStruct* u = Shown();
	if (!u)
		return false;
	const Menu& menu = MenuOf(u->UnitType);
	if (!menu.fitted)
		FitToPictures(&s_menus[u->UnitType->UnitTypeID], u->UnitType);
	const TAdynmemStruct* ta = Main();
	for (const Entry& e : menu.builds)
	{
		if (_strnicmp(ta->UnitDef[e.type].UnitName, type, 32))
			continue;
		if (e.from == FROM_PAGE)
			PagePictures(e, u->UnitType, path, size);
		else if (e.from == FROM_COMMON)
			_snprintf_s(path, size, _TRUNCATE, "%.200scommongui.GAF", ta->desktopGUI.field_AB6);
		return e.from != FROM_NONE;
	}
	return false;
}

void HudBuildMenu::Press(int id, bool right)
{
	typedef void(__stdcall* QueueFn)(const char* type, UnitStruct* unit, int amount);
	typedef void(__stdcall* RelabelFn)(UnitStruct* unit);
	UnitStruct* u = Shown();
	if (!u)
		return;
	const unsigned type = id - WG_MENU_ID;
	if (!Offers(MenuOf(u->UnitType), type))
		return;                                     // another unit is selected by now
	TAdynmemStruct* ta = Main();
	const UnitDefStruct* def = &ta->UnitDef[type];
	if (PlacedByBuilder() ? u->UnitType->bmcode != 0 : !def->bmcode)
	{
		ta->PrepareOrder_Type = ordertype::BUILD;
		ta->BuildUnitID = (short)type;
		PlaySound_Effect((char*)0x5026B8, 0);       // "addbuild"
		return;
	}
	// The bytes are the amounts for Shift in TA's own code; ExternQuickKey changes them for Ctrl
	const int amount = GetKeyState(VK_SHIFT) < 0 ? *(const signed char*)(right ? 0x41AC18 : 0x41AC14) : right ? -1 : 1;
	char name[33] = {};
	memcpy(name, def->UnitName, sizeof def->UnitName);
	((QueueFn)0x419B00)(name, u, amount);
	((RelabelFn)0x41C150)(u);                       // the numbers on TA's own buttons
}

int HudBuildMenu::UnitMenu(WgUnitValue* out, int max_)
{
	int n = 0;
#if LUA_UNIT_SCRIPTS_ENABLE
	static_assert((int)WG_VALUE_TEXT == (int)UG_MENU_WORD && (int)WG_VALUE_NUMBER == (int)UG_MENU_NUMBER && (int)WG_VALUE_TRUE == (int)UG_MENU_TRUE, "one set of kinds");
	const UnitStruct* u = Shown();
	const UgUnit* host = u ? LuaUnits::HostOf(u) : NULL;
	UgMenuValue v;
	for (; host && n < max_ && UgHostMenuValue(host, n, &v); n++)
	{
		WgUnitValue* o = &out[n];
		memset(o, 0, sizeof *o);
		strncpy_s(o->name, v.name, _TRUNCATE);
		o->is = v.is;
		o->number = v.number;
		strncpy_s(o->text, v.text, _TRUNCATE);
	}
#endif
	return n;
}

int HudBuildMenu::UnitMenuPress(const WgUnitValue* pressed)
{
#if LUA_UNIT_SCRIPTS_ENABLE
	UnitStruct* u = Shown();
	UgMenuValue v = {};
	strncpy_s(v.name, pressed->name, _TRUNCATE);
	v.is = pressed->is;
	v.number = pressed->number;
	strncpy_s(v.text, pressed->text, _TRUNCATE);
	return u && LuaUnits::MenuPress(u, v);
#else
	return 0;
#endif
}

bool HudBuildMenu::HasOrdersPage()
{
	const UnitStruct* u = Shown();
	if (!u)
		return false;
	const Menu& menu = MenuOf(u->UnitType);
	return menu.tabs && !menu.weapons && !menu.builds.empty();
}

void HudBuildMenu::KeepOrders(bool on)
{
	TAdynmemStruct* ta = Main();
	if (on)
	{
		UnitStruct* u = Shown();
		if (!u || !(u->UnitSelected & UnitOnBuildPage_State) || !HasOrdersPage())
			return;
		s_kept.insert(ta->ShowRangeUnitIndex);
		u->UnitSelected &= ~UnitOnBuildPage_State;
		ta->DesktopGUIState |= DesktopGUI_ShowPageAgain;
		return;
	}
	// A new unit in the slot of one that died: TA puts every unit with pages on one to begin with
	for (const unsigned i : s_kept)
	{
		UnitStruct* u = i < ta->UnitArraySlots ? &ta->BeginUnitsArray_p[i] : NULL;
		if (u && u->UnitID && u->UnitType && u->UnitType->GUINum > 1)
			u->UnitSelected |= UnitOnBuildPage_State;
	}
	if (!s_kept.empty())
		ta->DesktopGUIState |= DesktopGUI_ShowPageAgain;
	s_kept.clear();
}

void HudBuildMenu::GameEnded()
{
	s_menus.clear();
	s_kept.clear();
}

#endif
