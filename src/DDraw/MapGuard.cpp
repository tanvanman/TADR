#include "config.h"

#if TDF_GUARD_ENABLE

#include "MapGuard.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "OtaFile.h"
#include "PathGuard.h"
#include "SitePatches.h"
#include "TdfGuard.h"
#include "TntGuard.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "Gaf.h"
#include "tamem.h"
#include "tafunctions.h"
#include "taHPI.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x00436E2Bu, 0x006u, 0xA20FF660u, "a mission's unit without a name" },
		{ 0x00434BF0u, 0x376u, 0x58D41A2Du, "the map list" },
		{ 0x00435430u, 0x28Cu, 0x441D708Fu, "the path of a file a map names" },
		{ 0x00435A20u, 0x1D1u, 0x566DB071u, "the choice of a map" },
		{ 0x00435DA0u, 0xAA4u, 0xE382FF2Eu, "the reader of a map's .ota" },
		{ 0x00436860u, 0x3BCu, 0x3F650802u, "the choice of a map's schema" },
		{ 0x00444A20u, 0x174u, 0x31C75D20u, "what a menu shows of a map" },
		{ 0x00444C40u, 0x4C8u, 0x456CE794u, "the battle room's map menu" },
		{ 0x0047A910u, 0x1D6u, 0x54DE7F5Bu, "the skirmish's map menu" },
		{ 0x0047AAF0u, 0x1B0u, 0x8684D239u, "the skirmish's map menu, its opening" },
		{ 0x0047AF5Fu, 0x032u, 0xA5C473B6u, "the skirmish's start" },
		{ 0x0048E0F4u, 0x110u, 0x23CD5293u, "a map's objectives" },
		{ 0x0048E2B5u, 0x01Fu, 0xC8A049DEu, "KillUnitType" },
		{ 0x0048E369u, 0x029u, 0xF1815177u, "MoveUnitToRadius" },
		{ 0x0048E47Fu, 0x01Fu, 0x4AEEA592u, "UnitTypePassesX" },
		{ 0x0048E568u, 0x01Fu, 0x51E39994u, "UnitTypePassesZ" },
		{ 0x00487C3Du, 0x040u, 0xD8294DC8u, "a unit's InitialMission" },
		{ 0x004231F1u, 0x06Du, 0x9F150DEEu, "the placing of a map's features" },
		{ 0x004222E0u, 0x17Fu, 0xEDEEAD31u, "the features' files" },
		{ 0x00437320u, 0x074u, 0xF2020CB4u, "a start position" },
		{ 0x00496F9Du, 0x013u, 0xDF76226Bu, "a skirmish player's start position" },
		{ 0x0048838Cu, 0x026u, 0xA7A746A2u, "a mission's units" },
		{ 0x004854CEu, 0x04Cu, 0x67B3F673u, "the size of the units' table" },
		{ 0x0044A4F6u, 0x030u, 0xF8257173u, "the battle room's map, as it opens" },
		{ 0x004A1DDAu, 0x19Cu, 0x9E9FB5AEu, "a list's greyed rows" },
		{ 0x004A32A0u, 0x127u, 0xD22E82AFu, "a list's contents" },
		{ 0x004AEFA0u, 0x0B3u, 0x9E7DA4CFu, "the sorting of the map list" },
		{ 0x004B6AF0u, 0x030u, 0xD43E1ED0u, "a list's n-th row" },
		{ 0x004A0BF0u, 0x074u, 0x9F2851C0u, "a gadget's text" },
		{ 0x004AB0A0u, 0x00Eu, 0xB50D15B7u, "a menu's command, dropped" },
	};

	typedef int (__stdcall *ListFn)(char** out, int onlyOne, int cached);
	typedef int (__thiscall *UsableFn)(void* list, int mode, void* tdf, char* schema);
	typedef int (__thiscall *LoadFn)(void* list, const char* name);
	typedef void (__stdcall *SetRowsFn)(void* gui, const char* gadget, char* rows, int count, const BYTE* greyed);
	typedef const char* (__stdcall *RowFn)(const char* rows, int n);
	typedef void (__stdcall *RedrawFn)(void* gui);
	typedef _GUI0IDControl* (__stdcall *GadgetFn)(_GUI0IDControl* controls, const char* name);
	typedef void (__stdcall *BoxFn)(void* gui, const char* text, int width, int, int);
	typedef char* (__stdcall *WrapFn)(void* gui, const char* text, int width, int gadget);
	typedef void (__cdecl *MemFreeFn)(void* block);
	typedef int (__cdecl *ScanFn)(const char* text, const char* format, ...);
	typedef GAFFrame* (__stdcall *NewFrameFn)(const char* tag, DWORD width, DWORD height);
	typedef int (__stdcall *PlaceFn)(void* cell, int feature, int, int, int);

	const ListFn EngineList = reinterpret_cast<ListFn>(0x00434BF0u);
	const UsableFn EngineUsable = reinterpret_cast<UsableFn>(0x00436860u);
	const LoadFn EngineLoad = reinterpret_cast<LoadFn>(0x00435A20u);
	const SetRowsFn EngineSetRows = reinterpret_cast<SetRowsFn>(0x004A32A0u);
	const RowFn EngineRow = reinterpret_cast<RowFn>(0x004B6AF0u);
	const RedrawFn EngineRedraw = reinterpret_cast<RedrawFn>(0x0049FA90u);
	const GadgetFn EngineGadget = reinterpret_cast<GadgetFn>(0x004A0280u);
	const BoxFn EngineBox = reinterpret_cast<BoxFn>(0x004ABD90u);
	const WrapFn EngineWrap = reinterpret_cast<WrapFn>(0x004AC4C0u);
	const MemFreeFn EngineMemFree = reinterpret_cast<MemFreeFn>(0x004D85A0u);
	const ScanFn EngineScan = reinterpret_cast<ScanFn>(0x004E6680u);
	const NewFrameFn EngineNewFrame = reinterpret_cast<NewFrameFn>(0x004B8DA0u);
	const PlaceFn EnginePlace = reinterpret_cast<PlaceFn>(0x00423C50u);
	typedef const char* (__thiscall *NameFn)(void* list);
	typedef void (__cdecl *FeaturesFn)();
	const NameFn EngineName = reinterpret_cast<NameFn>(0x00435C30u);
	const FeaturesFn EngineReadFeatures = reinterpret_cast<FeaturesFn>(0x004222E0u);
	const FeaturesFn EngineFreeFeatures = reinterpret_cast<FeaturesFn>(0x004223E0u);

	using PathGuard::kPath;
	const size_t kMostNetworkName = offsetof(PlayerInfoStruct, screenWidth) - 1;   // what is before it (0x4462E2)
	const size_t kLocalName = 200;            // the stack the name's translation has (0x435AAD)
	const int kMostUnits = 6553;              // of each of 10 players, their sum and one in 16 bits (0x4854EA)

	struct NoCase { bool operator()(const std::string& a, const std::string& b) const { return _stricmp(a.c_str(), b.c_str()) < 0; } };
	std::map<std::string, std::string, NoCase> g_damaged;   // name -> why
	std::vector<BYTE> g_greyed;               // a byte for each row of the menu's list: the gadget keeps the pointer
	std::string g_listed;                     // the map the list is looking at
	std::string g_why;                        // why the last one was not loaded; empty when it was

	const char* Damaged(const char* name)
	{
		const auto at = g_damaged.find(name);
		return at == g_damaged.end() ? nullptr : at->second.c_str();
	}

	void SetDamaged(const std::string& name, const std::string& why)
	{
		std::string& kept = g_damaged[name];
		if (kept != why)
			IDDrawSurface::OutptFmtTxt("[MapGuard] %.200s cannot be used: %.300s", name.c_str(), why.c_str());
		kept = why;
	}

	// ---- paths ----

	// Empty when the name is too long to be opened.
	void FindPath(char (&out)[kPath], const char* dir, const char* name, const char* ext)
	{
		if (!PathGuard::Find(out, dir, name, ext))
			out[0] = 0;
	}

	// For 0x4290F0, at its calls for a map.
	char* __stdcall MapPath(char* out, const char* dir, const char* name, const char* ext)
	{
		FindPath(*reinterpret_cast<char (*)[kPath]>(out), dir, name, ext);
		return out;
	}

	// For 0x435430: the path of one of the files a map names, kept in the list's object, and for its
	// .tnt the size too. One whose path does not fit is as one the map does not name.
	int __fastcall SetMapFile(GameingState* list, int, int slot, const char* dir, const char* name, const char* ext)
	{
		char path[kPath] = "";
		if (*name)
			FindPath(path, dir, name, ext);
		char* const kept = list->MapFile0 + slot * kPath;
		strcpy_s(kept, kPath, path);
		if (kept == list->TNTFile)
			list->TNTFileSize = *path ? filelength_HPI(path) : 0;
		return 0;
	}

	// ---- reading a map ----

	const TdfParse::Section* Root(void* tdf) { return *static_cast<const TdfParse::Section**>(tdf); }

	// For the list's read of a map. The answer 0 leaves it out, as for a file that does not open.
	int __fastcall ReadListed(void* tdf, int, const char* path)
	{
		g_listed.clear();
		if (!*path)
		{
			IDDrawSurface::OutptFmtTxt("[MapGuard] a map whose name is too long is not listed");
			return 0;
		}
		const char* const slash = std::strrchr(path, '\\');
		const char* const name = slash ? slash + 1 : path;
		const char* const dot = std::strrchr(name, '.');
		const std::string listed(name, dot ? dot - name : std::strlen(name));
		std::string why;
		if (!TdfGuard::ReadFile(tdf, path, why))
			SetDamaged(listed, why.empty() ? std::string("its .ota is empty or cannot be read") : "its .ota is damaged (" + why + ")");
		else if (!OtaFile::Child(*Root(tdf), "GlobalHeader"))   // 0x436860 would end the game
			SetDamaged(listed, OtaFile::kNoHeader);
		else
		{
			g_listed = listed;
			return 1;
		}
		return 0;
	}

	// For the list's test of whether a map can be played by several players. One that cannot, a mission's,
	// is no damaged map, and is left out without a word as it always was.
	int __fastcall UsableListed(void* list, int, int mode, void* tdf, char* schema)
	{
		const int usable = EngineUsable(list, mode, tdf, schema);
		if (!usable)
			return usable;
		const char* why = OtaFile::Check(*Root(tdf), false);
#if TNT_GUARD_ENABLE
		if (!why)
		{
			char path[kPath];
			FindPath(path, "Maps", g_listed.c_str(), "TNT");
			// Whole for one already known: what is wrong with it may be deeper than its header.
			why = TntGuard::Problem(path, Damaged(g_listed.c_str()) != nullptr);
		}
#endif
		if (why)
		{
			SetDamaged(g_listed, why);
			return 0;
		}
		g_damaged.erase(g_listed);
		return usable;
	}

	// For the reads of the chosen map. 0: the caller gives up, as for a file that is not there.
	int Read(void* tdf, const char* path, bool campaign)
	{
		g_why.clear();
		if (!*path)
		{
			g_why = "its name is too long";
			return 0;
		}
		if (!TdfGuard::ReadFile(tdf, path, g_why))
		{
			if (!g_why.empty())
				g_why = "its .ota is damaged (" + g_why + ")";
			return 0;
		}
		// With no header the caller says so itself, and gives up too (0x4361B5, 0x436067).
		const char* const why = OtaFile::Check(*Root(tdf), campaign);
		if (!why)
			return 1;
		g_why = why;
		IDDrawSurface::OutptFmtTxt("[MapGuard] %.200s is not loaded: %s", path, why);
		return 0;
	}
	int __fastcall ReadMap(void* tdf, int, const char* path) { return Read(tdf, path, false); }
	int __fastcall ReadMission(void* tdf, int, const char* path) { return Read(tdf, path, true); }

	// ---- the menus ----

	// For the menus' two calls for the list: first only the count (no `out`), then the list. The engine's
	// and after it the damaged ones; the menu sorts them. What the sorting cannot hold is left out.
	int __stdcall ListWithDamaged(char** out, int onlyOne, int cached)
	{
		const int count = EngineList(out, onlyOne, cached);
		const char* const rows = out ? *out : *TAMapNames_PtrPtr;
		if (!rows)
			return count;
		std::string all;
		int n = 0;
		const auto add = [&](const char* name)
		{
			const size_t length = std::strlen(name) + 1;
			if (n >= PathGuard::kSortedNames || all.size() + length > PathGuard::kSortedBytes)
				return;
			all.append(name, length);
			++n;
		};
		const char* row = rows;
		std::set<std::string, NoCase> listed;      // a map found out when it was chosen is in the engine's list
		for (int i = 0; i < count; ++i, row += std::strlen(row) + 1)
		{
			add(row);
			if (Damaged(row))
				listed.insert(row);
		}
		const int sound = n;
		for (const auto& each : g_damaged)
			if (!listed.count(each.first) && each.first.find('\n') == std::string::npos)   // a row's end too (0x4B6B0D)
				add(each.first.c_str());
		if (sound == count && n == sound)
			return count;
		if (out)
		{
			char* const block = static_cast<char*>(malloc_SafeWay(static_cast<int>(all.size() + 1)));
			if (!block)
				return count;
			std::memcpy(block, all.c_str(), all.size() + 1);
			free_SafeWay(*out);
			*out = block;
		}
		return n;
	}

	// For the menus' filling of the gadget, the rows sorted by now.
	void __stdcall SetRows(void* gui, const char* gadget, char* rows, int count, const BYTE*)
	{
		g_greyed.assign(count > 0 ? count : 0, 0);
		bool any = false;
		for (int i = 0; i < count; ++i)
			if (Damaged(EngineRow(rows, i)))
				any = g_greyed[i] = 1;
		// Given even when none is greyed: choosing a map can find one out.
		EngineSetRows(gui, gadget, rows, count, count > 0 ? g_greyed.data() : nullptr);
	}

	_GUI0IDControl* Controls() { return (*TAmainStruct_PtrPtr)->desktopGUI.TheActive_GUIMEM->ControlsAry; }

	// A reason can quote the file's own text: a section's name keeps its line breaks, and a feature's
	// name is any bytes. On screen they become spaces; the log has them as they are (SetDamaged). A box
	// grows 25 pixels a line (0x4ABEEE..0x4ABF02), and one taller than the display is left without its
	// picture (0x4A8354) and its OK button below the screen.
	std::string OnOneLine(std::string text)
	{
		for (char& c : text)
			if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
				c = ' ';
		return text;
	}

	// In place of 0x444A20, for a map that is not loaded.
	void ShowDamaged(const char* name, const char* why)
	{
		GUIInfo* const gui = &(*TAmainStruct_PtrPtr)->desktopGUI;
		char text[128];
		_snprintf_s(text, sizeof(text), _TRUNCATE, "%s", name);
		SetValue_GUI5ID(gui, "MAPNAME", text, 0);
		SetValue_GUI5ID(gui, "SIZE", "", 0);        // its place is the last line of a long reason
		_snprintf_s(text, sizeof(text), _TRUNCATE, "Invalid map: %s", OnOneLine(why).c_str());
		SetValue_GUI5ID(gui, "DESCRIPTION", text, 0);
		GUI6IDControl* const box = reinterpret_cast<GUI6IDControl*>(EngineGadget(Controls(), "MAPPIC"));
		if (box->picture)
			free_SafeWay(box->picture);
		box->picture = nullptr;
		if (box->width > 0 && box->height > 0)   // black: with no picture at all the box is left a bright grey
			if (GAFFrame* const black = EngineNewFrame("RADARPIC", box->width, box->height))
			{
				std::memset(black->PtrFrameBits, 0, box->width * box->height);
				box->picture = black;
			}
		EngineRedraw(gui);
	}

	// The list draws no selection on a greyed row: for ours it is lit as any selected row is (0x4A1F8F,
	// 0x4A1FC2), before the last of the greying.
	int __stdcall GreyRow(PInlineX86StackBuffer at)
	{
		const _GUI2IDControl* const list = reinterpret_cast<const _GUI2IDControl*>(at->Edi);
		const int row = list->top_i + *reinterpret_cast<const int*>(at->Esp + 0x10);
		// Only a row we flagged: the engine also greys one whose text starts with "&G" (0x4A1E17), in any
		// list and in ours where its flag is 0. A list without flags has none, and an empty g_greyed no data.
		if (list->itemflags && list->itemflags == g_greyed.data() && row == list->selected_i
			&& row >= 0 && static_cast<size_t>(row) < g_greyed.size() && g_greyed[row] == 1)
			TADrawTransparentBox(reinterpret_cast<OFFSCREEN*>(at->Eax), reinterpret_cast<RECT*>(at->Esp + 0x18), 30);
		return 0;
	}

	// For the menus' loading of the row that has been selected. 0: they show nothing of it.
	int __fastcall Select(void* list, int, const char* name)
	{
		if (!Damaged(name))
		{
			const int loaded = EngineLoad(list, name);
			if (loaded || g_why.empty())
				return loaded;
			SetDamaged(name, g_why);
		}
		ShowDamaged(name, Damaged(name));
		return 0;
	}

	// The features there are, read once as a level reads them (0x4222E0): a level that meets a name that
	// is none of them ends the game (0x422522).
	bool IsFeature(const std::string& name)
	{
		static std::set<std::string, NoCase> features;
		static bool read;
		if (!read && !*TAFeatureFiles_PtrPtr)
		{
			read = true;
			EngineReadFeatures();
			if (const EngineVector<void*>* const files = *TAFeatureFiles_PtrPtr)
			{
				for (void** f = files->first; f != files->end; ++f)
				{
					const TdfParse::Section* const root = Root(*f);
					for (TdfParse::Section** s = root->sections; s != root->sectionsEnd; ++s)
						features.insert((*s)->name);
				}
				EngineFreeFeatures();
			}
		}
		return !read || features.empty() || features.count(name) != 0;
	}

	// Of the map `list` has loaded: why a level cannot be made of it, or empty.
	std::string LevelProblem(const GameingState* list)
	{
		std::vector<std::string> features;
#if TNT_GUARD_ENABLE
		if (const char* const why = TntGuard::Problem(list->TNTFile, true, &features))
			return why;
#endif
		const MapFeatureStruct* const placed = list->mapFeatures;
		for (int i = 0; placed && i < list->mapFeatureCount; ++i)
			if (*placed[i].Name)   // one with no name is passed over (0x42318D)
				features.push_back(placed[i].Name);
		for (const std::string& each : features)
			if (!IsFeature(each))
				return "it uses a feature this game does not have, '" + each.substr(0, 64) + "'";
		return std::string();
	}

	// The message box 0x4ABD90 copies its text whole into 256 bytes of its stack (0x4ABDD3), wraps it
	// to its width, and copies the lines into another 256 with strncpy(0xFE) and no terminator
	// (0x4ABE12), which strtok then splits (0x4ABE3B). Both stay sound up to 253 characters.
	const size_t kMostBoxText = 0xFE - 1;
	const int kBoxWidth = 0x1E0;

	// Whether the box shows `text` whole, measured with its own wrap and the same arguments (0x4ABDFF).
	bool FitsBox(void* gui, const std::string& text)
	{
		if (text.size() > kMostBoxText)
			return false;
		char* const lines = EngineWrap(gui, text.c_str(), kBoxWidth, -1);
		if (!lines)
			return true;
		const bool fits = std::strlen(lines) <= kMostBoxText;
		EngineMemFree(lines);                    // as the box does (0x4AC03F)
		return fits;
	}

	// The box's text for a map that cannot be played: the reason is cut to what the box holds, and the
	// log has it whole (SetDamaged); the box gets no line break of the file's (OnOneLine).
	std::string Refusal(void* gui, const std::string& name, const char* why)
	{
		const std::string head = "Invalid map. " + OnOneLine(name.substr(0, 100)) + " cannot be played: ";
		std::string reason = OnOneLine(std::string(why, (std::min)(std::strlen(why), kMostBoxText)));
		for (;;)
		{
			const bool cut = std::strlen(why) > reason.size();
			const std::string text = head + reason + (cut ? "..." : ".");
			if (reason.empty() || FitsBox(gui, text))
				return text;
			reason.pop_back();
		}
	}

	// A menu's Load, or a double click on a row. True when the map is refused. The .tnt is read whole
	// here and not when a row is selected, so that going through the list stays quick.
	bool RefuseChosen(void* gui, bool network)
	{
		TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		_GUI2IDControl* const rows = reinterpret_cast<_GUI2IDControl*>(EngineGadget(Controls(), "MAPNAMES"));
		if (!rows->itemtext || rows->selected_i < 0 || rows->selected_i >= rows->count)
			return false;
		const std::string name = EngineRow(rows->itemtext, rows->selected_i);
		char text[512];
		if (network && name.size() > kMostNetworkName)   // a skirmish can have it
		{
			_snprintf_s(text, sizeof(text), _TRUNCATE, "Invalid map. %.100s... cannot be played by several players: "
				"its name is too long.", OnOneLine(name.substr(0, 100)).c_str());
			EngineBox(gui, text, kBoxWidth, 1, 1);
			return true;
		}
		if (!Damaged(name.c_str()))
		{
			const std::string why = LevelProblem(ta->GameingState_Ptr);   // of the selected row: Select() loaded it
			if (why.empty())
				return false;
			SetDamaged(name, why);
			if (static_cast<size_t>(rows->selected_i) < g_greyed.size())
				g_greyed[rows->selected_i] = 1;
			ShowDamaged(name.c_str(), why.c_str());
		}
		EngineBox(gui, Refusal(gui, name, Damaged(name.c_str())).c_str(), kBoxWidth, 1, 1);
		return true;
	}

	int __stdcall SkirmishChosen(PInlineX86StackBuffer at)
	{
		if (!RefuseChosen(reinterpret_cast<void*>(at->Esi), false))
			return 0;
		at->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x0047A9CDu);   // where the handler drops a command
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall BattleRoomChosen(PInlineX86StackBuffer at)
	{
		if (!RefuseChosen(reinterpret_cast<void*>(at->Esi), true))
			return 0;
		at->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x00444D8Du);
		return X86STRACKBUFFERCHANGE;
	}

	// The skirmish's Start, with the saved map. When it answers 0 the engine shows the text at 0x47AF87.
	char g_startText[512];
	int __fastcall LoadForStart(GameingState* list, int, const char* name)
	{
		strcpy_s(g_startText, reinterpret_cast<const char*>(0x0050842Cu));   // the engine's
		int loaded = EngineLoad(list, name);
		if (loaded)
		{
			g_why = LevelProblem(list);
			loaded = g_why.empty();
		}
		if (loaded || g_why.empty())
			return loaded;
		SetDamaged(name, g_why);
		const std::string text = Refusal(&(*TAmainStruct_PtrPtr)->desktopGUI, name, g_why.c_str());   // the box's gui (0x47B0CB)
		strcpy_s(g_startText, text.c_str());
		return 0;
	}

	// ---- loading a level ----

	// The objectives' "%[a-zA-Z],%i" with its results cleared: a value that does not match leaves them.
	int __cdecl ScanUnit(const char* text, const char* format, char* unit, int* a)
	{
		*unit = 0;
		*a = 0;
		return EngineScan(text, format, unit, a);
	}
	int __cdecl ScanUnitAndPlace(const char* text, const char* format, char* unit, int* a, int* b, int* c)
	{
		*unit = 0;
		*a = *b = *c = 0;
		return EngineScan(text, format, unit, a, b, c);
	}

	// The cell is null for a feature outside the map (0x481590).
	int __stdcall PlaceFeature(void* cell, int feature, int x, int y, int z)
	{
		if (cell)
			return EnginePlace(cell, feature, x, y, z);
		IDDrawSurface::OutptFmtTxt("[MapGuard] a feature the map places outside itself is left out");
		return 0;
	}

	// The map's name for the other players of a network game, copied into their PlayerInfo with no bound.
	const char* __fastcall NetworkName(void* list)
	{
		const char* const name = EngineName(list);
		static char cut[kMostNetworkName + 1];
		if (std::strlen(name) <= kMostNetworkName)
			return name;
		strncpy_s(cut, name, _TRUNCATE);
		return cut;
	}

	// For 0x435A6B, which then looks for the name's translation: null is for none, the name as it is.
	const char* __stdcall LanguageFor(const char* name)
	{
		return std::strlen(name) < kLocalName ? TA_Language() : nullptr;
	}
	__declspec(naked) void LanguageStub()
	{
		__asm
		{
			push  ebx
			call  LanguageFor
			ret
		}
	}

	// A skirmish player's start position. The menu only counts them (0x47AFE4), and the game ends at a
	// number the map leaves out: it gets one of those numbered past the players instead. A network game
	// takes a position at random there (0x497751), and must do so for every player alike.
	int __fastcall FindStart(const GameingState* list, int, int* out, unsigned number)
	{
		const MapStartPosStruct* const all = list->mapStartPosAry_;
		const int count = static_cast<int>(list->mapStartPosCount);
		std::map<unsigned, const MapStartPosStruct*> byNumber;
		std::vector<const MapStartPosStruct*> spare;
		unsigned valid = 0;
		for (int i = 0; i < count; ++i)
			if (all[i].validStartMapPos == 1)
				++valid;
		for (int i = 0; i < count; ++i)
			if (all[i].validStartMapPos == 1 && !byNumber.emplace(all[i].playerId, &all[i]).second)
				spare.push_back(&all[i]);
		for (const auto& each : byNumber)
			if (each.first >= valid)
				spare.push_back(each.second);
		const MapStartPosStruct* found = nullptr;
		const auto exact = byNumber.find(number);
		if (exact != byNumber.end())
			found = exact->second;
		else if (number < valid)
		{
			size_t missing = 0;
			for (unsigned n = 0; n < number; ++n)
				missing += !byNumber.count(n);
			found = spare[missing];            // as many as the numbers missing below `valid`
			IDDrawSurface::OutptFmtTxt("[MapGuard] the map has no StartPos%u: StartPos%u is used", number + 1, found->playerId + 1);
		}
		if (!found)
			return 0;
		out[0] = found->X_Pos << 16;
		out[1] = 0;
		out[2] = found->Y_Pos << 16;
		return 1;
	}

	// A unit's InitialMission is cut at its commas, and each order copied into 0x100 bytes of stack with its
	// end marked after it (0x487C56, 0x487C64). For the strcspn at 0x487C43.
	size_t __cdecl OrderLength(const char* text, const char* comma)
	{
		return (std::min)(std::strcspn(text, comma), static_cast<size_t>(255));
	}
	// What is left of a longer one is no order: on to the next. For 0x487C6F, the step over the comma: ebp
	// the end of what was copied.
	const char* __stdcall NextOrder(const char* end)
	{
		const size_t left = std::strcspn(end, ",");
		if (left)
			IDDrawSurface::OutptFmtTxt("[MapGuard] an order of a unit's InitialMission is cut by %u characters", static_cast<unsigned>(left));
		return end + left + (end[left] ? 1 : 0);
	}
	const DWORD g_order = 0x00487C7Du;
	__declspec(naked) void NextOrderStub()
	{
		__asm
		{
			push  ebp
			call  NextOrder
			mov   ebp, eax
			mov   [esp + 0x158], ebp
			jmp   dword ptr [g_order]
		}
	}

	// A mission's maxunits, of which the low 16 bits count.
	int __fastcall MissionMaxUnits(void* header, int, const char* key, int missing)
	{
		const int asked = TdfGetInt(header, key, missing) & 0xFFFF;
		if (asked == 0)
		{
			// Nobody has a unit to look at then, and tplayx.dll does not ask (0x46556D).
			IDDrawSurface::OutptFmtTxt("[MapGuard] the mission's maxunits is 0: it is 1");
			return 1;
		}
		if (asked <= kMostUnits)
			return asked;
		IDDrawSurface::OutptFmtTxt("[MapGuard] the mission's maxunits %d is more than the game can number: %d", asked, kMostUnits);
		return kMostUnits;
	}

	// ---- patches ----

	struct Call { DWORD at; const void* to; };
	const Call kCalls[] = {
		{ 0x00434D40u, &MapPath }, { 0x00435F91u, &MapPath }, { 0x00436103u, &MapPath }, { 0x00436163u, &MapPath },
		{ 0x00434D5Au, &ReadListed }, { 0x00434D7Au, &UsableListed },
		{ 0x00436114u, &ReadMap }, { 0x00436174u, &ReadMap }, { 0x00435FA2u, &ReadMission },
		{ 0x00444AA8u, &PrintInto<100> },
		{ 0x00444F47u, &ListWithDamaged }, { 0x00444FCCu, &ListWithDamaged },
		{ 0x0047AAF7u, &ListWithDamaged }, { 0x0047AB7Cu, &ListWithDamaged },
		{ 0x00444FF4u, &SetRows }, { 0x0047ABA6u, &SetRows },
		{ 0x00444C77u, &Select }, { 0x004450B2u, &Select }, { 0x0047AAD5u, &Select }, { 0x0047AC6Au, &Select },
		{ 0x0047AF77u, &LoadForStart },
		{ 0x0048E2CCu, &ScanUnit }, { 0x0048E38Au, &ScanUnitAndPlace }, { 0x0048E496u, &ScanUnit }, { 0x0048E57Fu, &ScanUnit },
		{ 0x00423254u, &PlaceFeature },
		{ 0x00435A6Bu, &LanguageStub }, { 0x00444DFEu, &NetworkName }, { 0x0044A502u, &NetworkName },
		{ 0x00496FA9u, &FindStart }, { 0x0043602Cu, &MissionMaxUnits }, { 0x00487C43u, &OrderLength },
	};
	const DWORD VA_START_TEXT = 0x0047AF87u;       // push 0x50842C
	const DWORD VA_SET_MAP_FILE = 0x00435430u;
	const DWORD VA_SKIRMISH_CHOSEN = 0x0047A9DFu;  // push 0x5026C4, 5 bytes
	const DWORD VA_GREY_ROW = 0x004A1F67u;         // lea edx, [esp+18h]; push -22, 6
	const DWORD VA_BATTLE_ROOM_CHOSEN = 0x00444D99u;   // push 0; push 0x505974, 7
	const DWORD VA_NO_UNIT_NAME = 0x00436E2Du;     // the 0 of mov dword ptr [esi], 0

	SitePatches g_patches;
	std::vector<std::unique_ptr<SingleHook>> g_hooks;
}

namespace MapGuard
{
	void Install()
	{
		if (!TdfGuard::Installed())
		{
			IDDrawSurface::OutptFmtTxt("[MapGuard] DISABLED: it needs TdfGuard; a damaged map can still crash the game");
			return;
		}
		if (!g_patches.Ready("[MapGuard]", kRelied, "a damaged map"))
			return;
		for (const Call& call : kCalls)
			g_patches.Call(call.at, call.to);
		g_patches.Jump(0x00487C6Fu, &NextOrderStub);
		g_patches.Jump(VA_SET_MAP_FILE, &SetMapFile);
		BYTE push[5] = { 0x68 };
		// A mission's unit without a Unitname has a null one, which is compared with every unit's.
		const DWORD noName = 0x005119B8u;              // the engine's empty string
		g_patches.Write(VA_NO_UNIT_NAME, reinterpret_cast<const BYTE*>(&noName), sizeof(noName));
		const DWORD text = reinterpret_cast<DWORD>(g_startText);
		std::memcpy(push + 1, &text, sizeof(text));
		g_patches.Write(VA_START_TEXT, push, sizeof(push));
		if (!g_patches.Placed("[MapGuard]"))
			return;
		g_hooks.push_back(std::make_unique<InlineSingleHook>(VA_SKIRMISH_CHOSEN, 5, INLINE_5BYTESLAGGERJMP, SkirmishChosen));
		g_hooks.push_back(std::make_unique<InlineSingleHook>(VA_BATTLE_ROOM_CHOSEN, 7, INLINE_5BYTESLAGGERJMP, BattleRoomChosen));
		g_hooks.push_back(std::make_unique<InlineSingleHook>(VA_GREY_ROW, 6, INLINE_5BYTESLAGGERJMP, GreyRow));
		IDDrawSurface::OutptFmtTxt("[MapGuard] installed: a damaged map is greyed out in the menus and not loaded (0x434BF0, 0x435DA0)");
	}

	void Shutdown()
	{
		g_hooks.clear();
		g_patches.Remove();
	}
}

#endif
