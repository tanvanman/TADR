#include "config.h"
#include "HudWidgets.h"

#if LUA_WIDGETS_ENABLE

#include <stdio.h>
#include <string.h>
#include <map>
#include <string>

#include "tamem.h"
#include "tafunctions.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "taHPI.h"
#include "iddrawsurface.h"
#include "whiteboard.h"
#include "FloatingHud.h"
#include "EconomyPanels.h"
#include "HudBuildMenu.h"
#include "HudIni.h"
#include "HudSettings.h"
#include "GUIExpand.h"
#include "fullscreenminimap.h"
#include "LuaFacts.h"
#if LUA_UNIT_SCRIPTS_ENABLE
#include "LuaUnits.h"
#include "LuaDrones.h"
#include "../units/host.h"
#endif
#include "../widgets/host.h"
#include "../lua/core.h"

namespace
{
	static_assert(WG_MINIMAP == 1 << FloatingHud::PART_MINIMAP && WG_SIDEPANEL == 1 << FloatingHud::PART_PANEL
		&& WG_TOPBAR == 1 << FloatingHud::PART_TOPBAR && WG_BOTTOMBAR == 1 << FloatingHud::PART_BOTTOMBAR, "the same parts");

	const int PANEL_TOP = FloatingHud::SIDE_PANEL_TOP;
	bool s_running;
	RECT s_map;                                     // the visible map on TA's frame, or all of the frame

	TAdynmemStruct* Main() { return *TAmainStruct_PtrPtr; }
	int ViewedSlot() { return (unsigned char)Main()->LOS_Sight_PlayerID % 10; }
	PlayerStruct* Viewed() { return &Main()->Players[ViewedSlot()]; }

	// ------------------------------------------------------------------------ files

	void WG Log(const char* line)
	{
		char copy[1100];
		strncpy_s(copy, sizeof copy, line, _TRUNCATE);
		IDDrawSurface::OutptTxt(copy);
	}

	void Backslashes(char* to, size_t size, const char* from)
	{
		strncpy_s(to, size, from, _TRUNCATE);
		for (char* p = to; *p; p++)
			if (*p == '/')
				*p = '\\';
	}

	// From TA's archives only. 0x4BB2E0 gives the mode to fopen for a loose file alone, and fopen opens
	// nothing with an empty one.
	OPENTAFILE* OpenInArchives(const char* name) { return fopen_HPI((char*)name, (char*)""); }

	// A widget's path as TA's readers take it, or false where it leads out of the game. Every path a
	// widget gives goes through here before any of TA's readers sees it.
	bool GamePath(char* to, size_t size, const char* from)
	{
		Backslashes(to, size, from);
		return LcInsideGame(to) != 0;        // core.h: no drive, root, .., or device
	}

	// TA's own reader: a loose file first, then the archives in their order. Where only the mod's
	// defaults count, a widget and its files are not read loose: those are the player's.
	void* WG ReadFileOf(const char* path, size_t* size)
	{
		char name[MAX_PATH];
		unsigned length = 0;
		*size = 0;
		if (!GamePath(name, sizeof name, path))
			return NULL;
		if (!HudSettings::Allowed() && !_strnicmp(name, "widgets\\", 8))
		{
			typedef void*(__cdecl* AllocateFn)(const char* what, size_t size);
			OPENTAFILE* file = OpenInArchives(name);
			*size = file ? filelen_HPI(file) : 0;
			void* data = *size ? ((AllocateFn)0x4D83B0)("widget", *size) : NULL;
			if (data && read_HPI(file, data, (int)*size) != *size)
			{
				freeTAMem(data);
				data = NULL;
			}
			if (file)
				fclose_HPI(file);
			return data;
		}
		void* data = readfile_HPI(name, &length);
		*size = length;
		return data;
	}
	void WG ReleaseFile(void* data) { freeTAMem(data); }

	DWORD s_thread;                                 // the one the game draws on

	// The address of a .GAF that TA has in memory for as long as it runs, or NULL. 0x429700 lists the
	// ones of anims, and counts a new one only when it is loaded and its pointers are made; they are
	// freed in one place, 0x42A010, as the program ends. That list moves as it grows, which is on the
	// thread that loads a level or on the game's: hence no look at it from any other or during a load.
	const void* LoadedBank(const char* path)
	{
		const TAdynmemStruct* ta = Main();
		if (GetCurrentThreadId() != s_thread || ta->LoadFlags)
			return NULL;
		if (!_stricmp(path, "anims\\commongui.gaf"))
			return _stricmp(ta->desktopGUI.field_AB6, "anims\\") ? NULL : (const void*)ta->desktopGUI.commongui_GAF;
		if (!_stricmp(path, "textures\\logos.gaf"))
			return ta->logos_GAF;
		const char* name = path + 6;
		const size_t length = strlen(path) - 10;
		if (_strnicmp(path, "anims\\", 6) || strlen(path) < 11 || length >= 0x40)
			return NULL;
		const int count = ta->GafBankCount;
		const GafBank* banks = ta->GafBanks;
		for (int i = 0; banks && i < count; i++)
			if (!_strnicmp(banks[i].name, name, length) && !banks[i].name[length])
				return banks[i].data;
		return NULL;
	}

	bool Readable(const void* data, size_t size)
	{
		const BYTE* at = (const BYTE*)data;
		MEMORY_BASIC_INFORMATION m;
		while (VirtualQuery(at, &m, sizeof m) == sizeof m && m.State == MEM_COMMIT
			&& !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD | PAGE_EXECUTE)))
		{
			const size_t here = (const BYTE*)m.BaseAddress + m.RegionSize - at;
			if (here >= size)
				return true;
			size -= here;
			at += here;
		}
		return false;
	}

	struct Lent { const void* data; size_t size; };
	std::map<std::string, Lent> s_lent;             // the size of each block found, for one game

	const void* WG LoadedGaf(const char* path, size_t* size)
	{
		typedef void(__stdcall* PathFn)(char* out, const char* folder, const char* name, const char* extension);
		char name[MAX_PATH];
		*size = 0;
		if (!GamePath(name, sizeof name, path))
			return NULL;                            // 0x4BBC40 below would open it loose
		const void* data = LoadedBank(name);
		const std::map<std::string, Lent>::const_iterator known = s_lent.find(name);
		if (known != s_lent.end() && known->second.data == data)
		{
			*size = known->second.size;
			return data;
		}
		// TA's loader prefers a file of the player's language, such as anims-french
		char folder[MAX_PATH], file[1100] = "";
		strcpy_s(folder, name);
		char* stem = strrchr(folder, '\\');
		if (data && stem && _stricmp(name, "anims\\commongui.gaf"))
		{
			*stem++ = 0;
			if (char* dot = strrchr(stem, '.'))
				*dot = 0;
			((PathFn)0x4290F0)(file, folder, stem, "GAF");
		}
		const int length = (int)filelength_HPI(file[0] ? file : name);
		*size = max(0, length);
		if (data && !Readable(data, *size))
			data = NULL;
		if (data)
		{
			const Lent lent = { data, *size };
			s_lent[name] = lent;
		}
		return data;
	}

	struct TaFind { DWORD attributes, created, accessed, written, size; char name[260]; };
	typedef int(__stdcall* FindFirstFn)(const char* pattern, TaFind* found, int archive, int archivesToo);
	typedef int(__stdcall* FindNextFn)(int handle, TaFind* found);
	typedef void(__stdcall* FindEndFn)(int handle);

	void WG ListWidgets(void (WG *each)(void*, const char*), void* context)
	{
		TaFind found;
		memset(&found, 0, sizeof found);
		const int handle = ((FindFirstFn)0x4BC4B0)("widgets\\*.lua", &found, -1, 1);
		if (handle == -1)
			return;
		do
		{
			char path[300];
			found.name[259] = 0;
			_snprintf_s(path, sizeof path, _TRUNCATE, "widgets/%s", found.name);
			if (!HudSettings::Allowed())
			{
				char name[300];
				Backslashes(name, sizeof name, path);
				OPENTAFILE* file = OpenInArchives(name);
				if (!file)
					continue;
				fclose_HPI(file);
			}
			each(context, path);
		} while (((FindNextFn)0x4BC640)(handle, &found) == 0);
		((FindEndFn)0x4BC8D0)(handle);
	}

	int WG LoadSaved(const char* widget, const char* key, char* out, size_t size)
	{
		if (!HudSettings::Allowed() && !strcmp(key, "enabled"))
			return 0;                               // on or off as the file says
		return HudIni::Read(widget, key, out, (unsigned)size);
	}
	// A widget may save as often as it draws: the file is written only when the value changes.
	std::map<std::string, std::string> s_written;   // by widget and key, what this run wrote last

	void WG SaveValue(const char* widget, const char* key, const char* value)
	{
		const std::string at = std::string(widget) + '\n' + key;
		const std::map<std::string, std::string>::const_iterator last = s_written.find(at);
		if (last != s_written.end() && last->second == value)
			return;
		s_written[at] = value;
		HudIni::Write(widget, key, value);
	}

	// ------------------------------------------------------------------------ what the player sees

	double WG GameTime() { return Main()->GameTime / 30.0; }
	int WG Paused() { return Main()->IsGamePaused & 1; }

	double WG WaterLevel() { return Main()->SeaLevel; }

	void CopyText(char* to, size_t size, const char* from, size_t fromSize)
	{
		size_t n = 0;
		for (; n + 1 < size && n < fromSize && from[n]; n++)
			to[n] = from[n];
		to[n] = 0;
	}

	// Players and units: LuaFacts.cpp has the rules of what the player whose screen this is may know.
	using LuaFacts::UnitAt;
	int WG Players(LcPlayer* out, int max_) { return LuaFacts::Players(out, max_, -1, true); }
	int WG Unit(int id, LcUnit* out)
	{
		UnitStruct* unit = UnitAt(id);
		return unit && LuaFacts::Unit(unit, Viewed(), out);
	}
	int WG Units(const LcFilter* f, int* ids, int room) { return LuaFacts::Units(ViewedSlot(), f, true, ids, room); }
	int WG Passes(int id, const LcFilter* f) { return LuaFacts::Which(ViewedSlot(), f, true).Passes(UnitAt(id)); }

	bool IsViewed(int id)                           // it is of the player whose screen this is
	{
		const UnitStruct* unit = UnitAt(id);
		return unit && unit->cOwnerID == ViewedSlot();
	}

	// The host asks of no unit but one that Unit has just told of.
	void WG Place(int id, double xyz[3], double* heading, double velocity[3])
	{
		if (const UnitStruct* unit = UnitAt(id))
			LuaFacts::Place(unit, xyz, heading, velocity);
	}
	int WG Layer(int id) { return LuaFacts::LayerOf(UnitAt(id)); }
	int WG HostOf(int id)
	{
		const UnitStruct* unit = UnitAt(id);
		if (unit && unit->TransporterUnit_p)
			return unit->TransporterUnit_p->UnitInGameIndex;
#if LUA_UNIT_SCRIPTS_ENABLE
		if (IsViewed(id))
			return LuaDrones::MotherOf(id);
#endif
		return 0;
	}
	const char* WG RoleOf(int id, char hardpoint[32])
	{
		hardpoint[0] = 0;
#if LUA_UNIT_SCRIPTS_ENABLE
		return LuaUnits::RoleOf(id, IsViewed(id), hardpoint);
#else
		const UnitStruct* unit = UnitAt(id);
		return !unit || !unit->TransporterUnit_p ? NULL : unit->UnitType && (unit->UnitType->UnitTypeMask_0 & canfly) ? "aircraft" : "passenger";
#endif
	}
	int WG Order(int id, LcOrder* out) { return LuaFacts::OrderOf(UnitAt(id), out); }
	int WG Get(int id, int what, int* value) { return LuaFacts::CobGet(UnitAt(id), what, value); }
	int WG WeaponName(int id, int slot, char name[32]) { return LuaFacts::WeaponName(UnitAt(id), slot, name); }
	int WG WeaponTarget(int id, int slot, int* other, double xyz[3]) { return LuaFacts::WeaponTarget(UnitAt(id), slot, other, xyz); }
	int WG WeaponReload(int id, int slot, int* stock) { return LuaFacts::WeaponReload(UnitAt(id), slot, stock); }
	int WG Queue(int id, WgQueued* out, int max_)
	{
		const UnitStruct* unit = UnitAt(id);
		return unit && unit->UnitType ? HudBuildMenu::Queue(unit, out, max_) : 0;
	}

	// What a Lua unit script shows of its unit (self:SetMenu), and what its player sends it (script:Message).
#if LUA_UNIT_SCRIPTS_ENABLE
	static_assert((int)WG_VALUE_TEXT == (int)UG_MENU_WORD && (int)WG_VALUE_NUMBER == (int)UG_MENU_NUMBER && (int)WG_VALUE_TRUE == (int)UG_MENU_TRUE, "one set of kinds");
	void Tell(const UgMenuValue& v, WgUnitValue* out)
	{
		memset(out, 0, sizeof *out);
		strncpy_s(out->name, v.name, _TRUNCATE);
		out->is = v.is;
		out->number = v.number;
		strncpy_s(out->text, v.text, _TRUNCATE);
	}
	int WG UnitMenu(int id, WgUnitValue* out, int max_)
	{
		const UnitStruct* unit = UnitAt(id);
		const UgUnit* host = unit ? LuaUnits::HostOf(unit) : NULL;
		UgMenuValue v;
		int n = 0;
		for (; host && n < max_ && UgHostMenuValue(host, n, &v); n++)
			Tell(v, &out[n]);
		return n;
	}
	// To a unit of the player at this machine alone, and not from a replay or by who watches.
	int WG Send(int id, const WgUnitValue* value)
	{
		UnitStruct* unit = UnitAt(id);
		if (!unit || unit->cOwnerID != (unsigned char)Main()->LocalHumanPlayer_PlayerID || !IsViewed(id))
			return 0;
		UgMenuValue v = {};
		strncpy_s(v.name, value->name, _TRUNCATE);
		v.is = value->is;
		v.number = value->number;
		strncpy_s(v.text, value->text, _TRUNCATE);
		return LuaUnits::MenuPress(unit, v);
	}
	int WG Shared(const char* name, WgUnitValue* out)
	{
		UgMenuValue v;
		if (!LuaUnits::Shared(ViewedSlot() + 1, name, &v))
			return 0;
		Tell(v, out);
		return 1;
	}
#else
	int WG UnitMenu(int, WgUnitValue*, int) { return 0; }
	int WG Send(int, const WgUnitValue*) { return 0; }
	int WG Shared(const char*, WgUnitValue*) { return 0; }
#endif

	int WG UnitUnderMouse() { return Main()->MouseOverUnit; }

	// The ground it stands on, or flies over at its height.
	int WG UnitArea(int id, WgRect* at)
	{
		const UnitStruct* u = UnitAt(id);
		POINT middle;
		if (!u || !FloatingHud::MapToScreen((short)u->XPos, (short)u->YPos, (short)u->ZPos, &middle))
			return 0;
		at->w = u->SizeFootX * 16;
		at->h = u->SizeFootZ * 16;
		at->x = middle.x - at->w / 2;
		at->y = middle.y - at->h / 2;
		return 1;
	}

	// What TA's own bar (0x46B78C) would tell of it, under the same rules.
	int WG FeatureUnderMouse(WgFeature* out)
	{
		const TAdynmemStruct* ta = Main();
		const unsigned i = ta->MouseOverFeature;
		if (ta->MouseOverUnit || !ta->FeatureDef || i >= (unsigned)max(0, ta->NumFeatureDefs))
			return 0;
		const FeatureDefStruct& def = ta->FeatureDef[i];
		if ((def.FeatureMask & (int)FeatureMasks::nodisplayinfo) && !(ta->GameStateMask & 2))
			return 0;
		CopyText(out->name, sizeof out->name, def.Name, sizeof def.Name);
		CopyText(out->title, sizeof out->title, def.Description, sizeof def.Description);
		out->reclaimable = (def.FeatureMask & (int)FeatureMasks::reclaimable) != 0;
		out->hasValue = !(def.FeatureMask & (int)FeatureMasks::indestructible);
		out->metal = def.Metal;
		out->energy = def.Energy;
		return 1;
	}

	// Its menu tells, not whether it is a builder: some mods' reactors build their own upgrade
	int WG TypeBuilds(const char* builder, const char* type)
	{
		const UnitDefStruct* def = HudBuildMenu::Type(builder);
		if (!def)
			return 0;
		if (!type)
			return HudBuildMenu::Count(def);
		const UnitDefStruct* made = HudBuildMenu::Type(type);
		return made && HudBuildMenu::Has(def, made);
	}

	int WG UnitSprite(const char* type, char* path, size_t size) { return HudBuildMenu::PictureFile(type, path, size); }

	WgImage* WG UnitPicture(const char* name)
	{
		const UnitDefStruct* def = HudBuildMenu::Type(name);
		char path[80];
		if (!def)
			return NULL;
		// 0x505FE4: the folder's name, which some mods change in the exe
		_snprintf_s(path, sizeof path, _TRUNCATE, "%.20s\\%.32s.PCX", (const char*)0x505FE4, def->UnitName);
		unsigned size = 0;
		char* data = readfile_HPI(path, &size);
		if (!data)
			return NULL;
		const char* why;
		WgImage* image = WgImageFromPcx(data, size, 1, &why);
		freeTAMem(data);
		return image;
	}

	// ------------------------------------------------------------------------ TA's side panel

	// The build and order panel's page, also when another screen is open over it.
	GUI0IDControl* Panel()
	{
		TAdynmemStruct* ta = Main();
		if (ta->DesktopGUIState & 1)
			return NULL;                            // the pause menu or the like is in its place
		GUIMEMSTRUCT* page = ta->desktopGUI.TheActive_GUIMEM;
		for (int depth = 0; page && depth < 16; depth++, page = page->per_active)
		{
			GUI0IDControl* g = page->ControlsAry;
			if (g && g->xpos == 0 && g->ypos == PANEL_TOP && g->totalgadgets > 0 && g->totalgadgets < 512)
				return g;
		}
		return NULL;
	}

	GUI1IDControl* Button(int id, const char* name)
	{
		GUI0IDControl* panel = Panel();
		if (!panel || id < 1 || id > panel->totalgadgets)
			return NULL;
		GUI1IDControl* g = (GUI1IDControl*)(panel + id);
		return g->id == 1 && !strncmp(g->name, name, sizeof g->name) ? g : NULL;
	}

	int WG Buttons(WgButton* out, int max_, char* name, size_t nameSize)
	{
		GUI0IDControl* panel = Panel();
		if (!panel)
			return 0;
		CopyText(name, nameSize, panel->name, sizeof panel->name);
		int n = 0;
		for (int i = 1; i <= panel->totalgadgets && n < max_; i++)
		{
			const GUI1IDControl* g = (const GUI1IDControl*)(panel + i);
			// one that is not active, such as Unload for a unit that carries nothing, TA shows greyed
			if (g->id != 1 || g->width <= 0 || g->height <= 0)
				continue;
			WgButton* b = &out[n];
			memset(b, 0, sizeof *b);
			b->id = i;
			CopyText(b->name, sizeof b->name, g->name, sizeof g->name);
			if (!b->name[0])
				continue;
			n++;
			// TA builds what a button names, whatever its attributes
			const bool page = HudBuildMenu::IsPageButton(b->name);
			const bool build = !page && ((g->commonattribs & 4) != 0 || HudBuildMenu::Type(b->name) != NULL);
			b->kind = page ? WG_BUTTON_PAGE : build ? WG_BUTTON_BUILD : WG_BUTTON_ORDER;
			b->disabled = (g->grayedout & 1) || !g->active;
			b->held = g->status_curnt & 1;
			b->key = HudBuildMenu::Key(g->quickkey);
			b->x = g->xpos;
			b->y = g->ypos;
			b->w = g->width;
			b->h = g->height;
			CopyText(b->help, sizeof b->help, g->help, sizeof g->help);
			if (build)
			{
				CopyText(b->unit, sizeof b->unit, g->name, sizeof g->name);
				b->queued = atoi(g->text[0] == '+' ? g->text + 1 : g->text);
				continue;
			}
			// "Hold|Fire|..." on a button with stages: the one it is at
			const char* text = g->text;
			const char* const end = g->text + sizeof g->text;
			if (g->stages > 0)
			{
				b->held = 0;
				for (int stage = g->status_curnt; stage > 0 && text < end; text++)
					if (!*text || *text == '|')
					{
						if (!*text)
							break;
						stage--;
					}
			}
			char all[128];
			CopyText(all, sizeof all, text, end - text);
			if (g->stages > 0 && strchr(all, '|'))
				*strchr(all, '|') = 0;
			CopyText(b->text, sizeof b->text, all, sizeof all);
		}
		return n;
	}

	int WG ButtonPixels(int id, const char* name, WgPixels* pixels)
	{
		const GUI1IDControl* g = Button(id, name);
		const OFFSCREEN* from = g ? (const OFFSCREEN*)Panel()->OFFSCREEN_p : NULL;
		if (!from || !from->lpSurface || g->xpos < 0 || g->ypos < 0 || g->xpos + g->width > from->Width || g->ypos + g->height > from->Height)
			return 0;
		pixels->bits = (const unsigned char*)from->lpSurface + g->ypos * from->lPitch + g->xpos;
		pixels->pitch = from->lPitch;
		pixels->w = g->width;
		pixels->h = g->height;
		return 1;
	}

	RECT ButtonOnFrame(const GUI1IDControl* g)
	{
		const RECT r = { g->xpos, PANEL_TOP + g->ypos, g->xpos + g->width, PANEL_TOP + g->ypos + g->height };
		return r;
	}

	// The player's own press, handed to TA's button as the click it would be there. TA decides what
	// it does, and the panel it is on does not have to be in sight.
	void WG PressButton(int id, const char* name, int right)
	{
		const GUI1IDControl* g = Button(id, name);
		if (!g || (g->grayedout & 1) || !g->active || !LocalShare->TAWndProc)
			return;
		const RECT r = ButtonOnFrame(g);
		const LPARAM at = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
		const WPARAM keys = (DisplayFrontend::GetKeyState(VK_SHIFT) < 0 ? MK_SHIFT : 0) | (DisplayFrontend::GetKeyState(VK_CONTROL) < 0 ? MK_CONTROL : 0);
		HWND hwnd = (*TAProgramStruct_PtrPtr)->TAClass_Hwnd;
		LocalShare->TAWndProc(hwnd, right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, keys | (right ? MK_RBUTTON : MK_LBUTTON), at);
		LocalShare->TAWndProc(hwnd, right ? WM_RBUTTONUP : WM_LBUTTONUP, keys, at);
	}

	int WG HoveredButton(char* name, size_t size)
	{
		GUI0IDControl* panel = Panel();
		const int i = Main()->desktopGUI.HoveredGadgetIndex;
		if (!panel || Main()->desktopGUI.TheActive_GUIMEM->ControlsAry != panel || i < 1 || i > panel->totalgadgets || panel[i].id != 1)
			return 0;
		CopyText(name, size, panel[i].name, sizeof panel[i].name);
		return i;
	}

	// ------------------------------------------------------------------------ the minimap

	int WG MinimapPixels(WgPixels* pixels)
	{
		const RadarPicStruct* r = Main()->RadarFinal;
		if (!r || !r->PixelPTR || r->XSize <= 0 || r->YSize <= 0)
			return 0;
		pixels->bits = (const unsigned char*)r->PixelPTR;
		pixels->pitch = r->XSize;
		pixels->w = r->XSize;
		pixels->h = r->YSize;
		return 1;
	}

	int WG MegamapPixels(int w, int h, WgPixels* pixels)
	{
#if USEMEGAMAP
		FullScreenMinimap* megamap = GUIExpander ? GUIExpander->myMinimap : NULL;
		const BYTE* bits;
		int pitch, width, height;
		if (!megamap || GetCurrentThreadId() != s_thread || !megamap->WidgetPicture(w, h, &bits, &pitch, &width, &height))
			return 0;
		pixels->bits = bits;
		pixels->pitch = pitch;
		pixels->w = width;
		pixels->h = height;
		return 1;
#else
		return 0;
#endif
	}

	int WG CameraBox(double* left, double* top, double* right, double* bottom)
	{
		const TAdynmemStruct* ta = Main();
		if (ta->MapSizeX <= 0 || ta->MapSizeY <= 0)
			return 0;
		*left = max(0.0, (double)ta->EyeBallMapXPos / ta->MapSizeX);
		*top = max(0.0, (double)ta->EyeBallMapYPos / ta->MapSizeY);
		*right = min(1.0, ((double)ta->EyeBallMapXPos + ta->GameScreenWidth) / ta->MapSizeX);
		*bottom = min(1.0, ((double)ta->EyeBallMapYPos + ta->GameScreenHeight) / ta->MapSizeY);
		return 1;
	}

	void WG MousePosition(int* x, int* y)
	{
		const POINT p = FloatingHud::Pointer();
		*x = p.x;
		*y = p.y;
	}

	int WG OriginalArea(int part, WgRect* at)
	{
		for (int p = 0; p < FloatingHud::PART_COUNT; p++)
		{
			RECT r;
			if (part != 1 << p || !FloatingHud::PartArea((FloatingHud::Part)p, &r))
				continue;
			at->x = r.left;
			at->y = r.top;
			at->w = r.right - r.left;
			at->h = r.bottom - r.top;
			return 1;
		}
		return 0;
	}

	// ------------------------------------------------------------------------ the whole build menu

	int WG BuildMenu(WgButton* out, int max_, int* whole)
	{
		bool all = true;
		const int n = Panel() ? HudBuildMenu::Buttons(out, max_, &all) : 0;
		*whole = all;
		return n;
	}
	void WG PressMenu(int id, int right)
	{
		if (Panel())
			HudBuildMenu::Press(id, right != 0);
	}
	int WG HasOrders() { return Panel() && HudBuildMenu::HasOrdersPage(); }
	void WG KeepOrders(int on)
	{
		if (Panel() || !on)
			HudBuildMenu::KeepOrders(on != 0);
	}

	// facts: filled at the start, with TypeBuilds
	WgGame s_game = { Log, ReadFileOf, ReleaseFile, LoadedGaf, ListWidgets, LoadSaved, SaveValue, GameTime, Paused, WaterLevel, {},
		Players, Unit, Units, Passes, Place, Layer, HostOf, RoleOf, UnitArea, Order, Get, WeaponName, WeaponTarget, WeaponReload, Queue, UnitMenu, Send, Shared,
		UnitUnderMouse, FeatureUnderMouse, UnitSprite, UnitPicture, Buttons, ButtonPixels, PressButton, HoveredButton,
		MinimapPixels, MegamapPixels, CameraBox, MousePosition, OriginalArea,
		BuildMenu, PressMenu, HasOrders, KeepOrders };

	// ------------------------------------------------------------------------ keys

	// A name for the keys a widget may ask for; NULL for the others, which it never sees.
	const char* KeyName(WPARAM key, char* room)
	{
		if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
		{
			room[0] = (char)key;
			room[1] = 0;
			return room;
		}
		if (key >= VK_F1 && key <= VK_F12)
		{
			sprintf_s(room, 8, "F%d", (int)(key - VK_F1 + 1));
			return room;
		}
		if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
		{
			sprintf_s(room, 8, "Num%d", (int)(key - VK_NUMPAD0));
			return room;
		}
		switch (key)
		{
		case VK_SPACE: return "Space";
		case VK_TAB: return "Tab";
		case VK_BACK: return "Backspace";
		case VK_INSERT: return "Insert";
		case VK_DELETE: return "Delete";
		case VK_HOME: return "Home";
		case VK_END: return "End";
		case VK_PRIOR: return "PageUp";
		case VK_NEXT: return "PageDown";
		case VK_LEFT: return "Left";
		case VK_RIGHT: return "Right";
		case VK_UP: return "Up";
		case VK_DOWN: return "Down";
		}
		// The sign keys give what they type without Shift, on the player's own keyboard layout
		const unsigned sign = key >= VK_OEM_1 && key <= VK_OEM_102 ? MapVirtualKeyA((UINT)key, MAPVK_VK_TO_CHAR) : 0;
		room[0] = (char)sign;
		room[1] = 0;
		return sign > ' ' && sign < 127 ? room : NULL;
	}

	// The player is writing: in a text field of TA's, such as the chat line, or on the whiteboard.
	bool Typing()
	{
		const GUIInfo& gui = Main()->desktopGUI;
		const GUIMEMSTRUCT* page = gui.TheActive_GUIMEM;
		if (page && page->ControlsAry && gui.PressedGadgetIndex >= 0 && gui.PressedGadgetIndex <= page->ControlsAry->totalgadgets
			&& page->ControlsAry[gui.PressedGadgetIndex].id == 3)
			return true;
		return LocalShare->Whiteboard && ((AlliesWhiteboard*)LocalShare->Whiteboard)->IsTyping();
	}

	int s_size;                                     // 0: hud.ini not read yet

	double Seconds()
	{
		static LARGE_INTEGER frequency;
		LARGE_INTEGER t;
		if (!frequency.QuadPart)
			QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&t);
		return (double)t.QuadPart / (double)frequency.QuadPart;
	}

	WgSurface Surface(BYTE* bits, int pitch)
	{
		const WgSurface s = { bits, pitch, s_map.left, s_map.top, s_map.right, s_map.bottom, s_map.left, s_map.top };
		return s;
	}
}

double HudWidgets::ScreenScale(int width, int height)
{
	// by the width too, so that the parts side by side still fit a screen that is high and narrow
	return max(1.0, min(height / 1080.0, width / 1440.0));
}

double HudWidgets::LargestScale(int width, int height)
{
	return max(1.0, min(width / 1000.0, height / 640.0));
}

double HudWidgets::Scale(int width, int height)
{
	return min(ScreenScale(width, height) * Size() / 100, LargestScale(width, height));
}

int HudWidgets::Size()
{
	if (!HudSettings::Allowed())
		return 100;
	if (!s_size)
	{
		char text[16];
		const int saved = HudIni::Read("Layout", "WidgetSize", text, sizeof text) ? atoi(text) : 100;
		s_size = max((int)SIZE_LEAST, min(saved, (int)SIZE_MOST));
	}
	return s_size;
}

void HudWidgets::SetSize(int percent)
{
	char text[16];
	s_size = max((int)SIZE_LEAST, min(percent, (int)SIZE_MOST));
	sprintf_s(text, "%d", s_size);
	HudIni::Write("Layout", "WidgetSize", text);
}

bool HudWidgets::Available() { return DataShare->ehaOff != 1 || DataShare->PlayingDemo; }

void HudWidgets::Frame(OFFSCREEN* surface, bool floating)
{
	if (!Available() || !surface || !surface->lpSurface)
	{
		GameEnded();
		return;
	}
	if (Main()->LoadFlags)
		return;                                     // TA can draw a first frame before the load is over
	s_thread = GetCurrentThreadId();
	if (!s_running)
	{
		s_running = true;
		s_game.facts = *LuaFacts::Facts();
		s_game.facts.builds = TypeBuilds;
		WgHostStart(&s_game);
	}
	s_map = FloatingHud::VisibleFrame();
	const int w = s_map.right - s_map.left, h = s_map.bottom - s_map.top;
	int allowed = 0;
	for (int p = 0; p < FloatingHud::PART_COUNT && floating; p++)
		if (FloatingHud::GetChoice((FloatingHud::Part)p) == FloatingHud::CHOICE_WIDGET)
			allowed |= 1 << p;
	const WgSurface s = Surface((BYTE*)surface->lpSurface, surface->lPitch);
	WgHostFrame(&s, w, h, Scale(w, h), Seconds(), allowed);
}

void HudWidgets::DrawAgain(BYTE* bits, int pitch)
{
	const WgSurface s = Surface(bits, pitch);
	WgHostDrawAgain(&s);
}

void HudWidgets::GameEnded()
{
	if (!s_running)
		return;
	s_running = false;
	WgHostStop();
	s_lent.clear();
	HudBuildMenu::GameEnded();
}

bool HudWidgets::Running()
{
	for (int i = 0; s_running && i < WgHostCount(); i++)
	{
		WgInfo info;
		if (WgHostInfo(i, &info) && info.runs)
			return true;
	}
	return false;
}

int HudWidgets::Parts() { return s_running ? WgHostParts() : 0; }

int HudWidgets::PartsOffered()
{
	int parts = 0;
	for (int i = 0; s_running && i < WgHostCount(); i++)
	{
		WgInfo info;
		if (WgHostInfo(i, &info) && info.on && info.state != WG_FAILED)
			parts |= info.parts;
	}
	return parts;
}

int HudWidgets::Areas(Area* areas, int max_)
{
	static WgArea from[256];
	int n = 0;
	const int count = s_running ? WgHostAreas(from, min(max_, 256)) : 0;
	for (int i = 0; i < count; i++)
	{
		Area& a = areas[n];
		const RECT at = { from[i].x, from[i].y, from[i].x + from[i].w, from[i].y + from[i].h };
		a.at = at;
		a.src = at;
		a.cover = from[i].kind == WG_AREA_COVER;
		if (from[i].kind == WG_AREA_MINIMAP)
		{   // inclusive in TA
			a.src = Main()->MinimapClickRect;
			a.src.right++;
			a.src.bottom++;
		}
		else if (from[i].kind == WG_AREA_BUTTON)
		{
			const GUI1IDControl* g = Button(from[i].button, from[i].name);
			if (g)
				a.src = ButtonOnFrame(g);
			else
				a.cover = true;                     // the panel has changed since it was drawn
		}
		n++;
	}
	return n;
}

bool HudWidgets::Mouse(UINT msg, WPARAM wParam, int x, int y, bool fresh)
{
	if (!s_running)
		return false;
	switch (msg)
	{
	case WM_MOUSEMOVE: return WgHostMouse(WG_MOVE, x, y, 0) != 0;
	case WM_LBUTTONUP: return WgHostMouse(WG_UP, x, y, 0) != 0;
	case WM_RBUTTONUP: return WgHostMouse(WG_UP, x, y, 1) != 0;
	case WM_MBUTTONUP: return WgHostMouse(WG_UP, x, y, 2) != 0;
	}
	if (!fresh)
		return false;
	switch (msg)
	{
	case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return WgHostMouse(WG_DOWN, x, y, 0) != 0;
	case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return WgHostMouse(WG_DOWN, x, y, 1) != 0;
	case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return WgHostMouse(WG_DOWN, x, y, 2) != 0;
	case WM_MOUSEWHEEL: return WgHostMouse(WG_WHEEL, x, y, (short)HIWORD(wParam) / WHEEL_DELTA) != 0;
	}
	return false;
}

bool HudWidgets::Key(UINT msg, WPARAM wParam)
{
	// Windows makes a WM_CHAR of a key press; the press a widget took must not arrive that way
	static bool taken;
	if (!s_running)
		return false;
	if (msg == WM_CHAR)
		return taken;
	if (msg == WM_SYSKEYDOWN)
		return false;
	char room[8];
	const char* name = KeyName(wParam, room);
	if (msg == WM_KEYDOWN)
		taken = false;
	if (!name || Typing())
		return false;
	const bool result = WgHostKey(msg == WM_KEYDOWN, name, DisplayFrontend::GetKeyState(VK_SHIFT) < 0, DisplayFrontend::GetKeyState(VK_CONTROL) < 0, DisplayFrontend::GetKeyState(VK_MENU) < 0) != 0;
	if (msg == WM_KEYDOWN)
		taken = result;
	return result;
}

int HudWidgets::Count() { return s_running ? WgHostCount() : 0; }

bool HudWidgets::GetInfo(int i, Info* info)
{
	WgInfo w;
	if (!s_running || !WgHostInfo(i, &w))
		return false;
	info->name = w.name;
	info->description = w.description;
	info->why = w.why;
	info->on = w.on != 0;
	info->running = w.runs != 0;
	info->failed = w.state == WG_FAILED;
	info->parts = w.parts;
	info->milliseconds = w.milliseconds;
	return true;
}

void HudWidgets::Switch(int i, bool on) { if (s_running) WgHostSwitch(i, on); }
void HudWidgets::Reload()
{
	s_size = 0;
	if (s_running)
		WgHostReload();
}

#else

bool HudWidgets::Available() { return false; }
double HudWidgets::ScreenScale(int, int) { return 1; }
double HudWidgets::Scale(int, int) { return 1; }
double HudWidgets::LargestScale(int, int) { return 1; }
int HudWidgets::Size() { return 100; }
void HudWidgets::SetSize(int) {}
void HudWidgets::Frame(OFFSCREEN*, bool) {}
void HudWidgets::DrawAgain(BYTE*, int) {}
void HudWidgets::GameEnded() {}
bool HudWidgets::Running() { return false; }
int HudWidgets::Parts() { return 0; }
int HudWidgets::PartsOffered() { return 0; }
int HudWidgets::Areas(Area*, int) { return 0; }
bool HudWidgets::Mouse(UINT, WPARAM, int, int, bool) { return false; }
bool HudWidgets::Key(UINT, WPARAM) { return false; }
int HudWidgets::Count() { return 0; }
bool HudWidgets::GetInfo(int, Info*) { return false; }
void HudWidgets::Switch(int, bool) {}
void HudWidgets::Reload() {}

#endif
