#include "config.h"

#if TDF_GUARD_ENABLE

#include "GuiGuard.h"

#include <algorithm>
#include <cstring>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x004AA8F0u, 0x6D7u, 0x7A59F773u, "the loading of a layout" },
		{ 0x004AEAC0u, 0x2B0u, 0xB90DBAFBu, "the reading of a layout" },
		{ 0x004A833Eu, 0x022u, 0x1271FAB3u, "the size of a panel" },
		{ 0x004A8DF8u, 0x0F6u, 0xDB6781EFu, "the texts of a button" },
		{ 0x004A0920u, 0x09Fu, 0xEBC49DC9u, "the translation of a button" },
		{ 0x004A0B30u, 0x0B1u, 0x42C9469Bu, "the change of a button's text" },
		{ 0x004A5E10u, 0x030u, 0xB3D26C7Eu, "the width of a text" },
		{ 0x004A1BB0u, 0x05Du, 0x6AFC710Du, "the background of a list" },
		{ 0x004A4E90u, 0x035u, 0x9AAFCD81u, "the background of a text field" },
		{ 0x004C6D20u, 0x035u, 0xED88ADC1u, "the copy of a picture" },
		{ 0x00477418u, 0x02Au, 0x18AD8861u, "the difficulty of a campaign" },
		{ 0x00478418u, 0x02Cu, 0x5982EC71u, "the difficulty of a new campaign" },
		{ 0x0047BC10u, 0x027u, 0x25F26DC6u, "the difficulty of a skirmish" },
		{ 0x0045BA98u, 0x029u, 0x552FDC09u, "the text of a gadget" },
		{ 0x00442259u, 0x03Fu, 0x3B7596D4u, "the address of a game" },
		{ 0x00441D1Au, 0x026u, 0xAB5D8C1Du, "the number of a game" },
		{ 0x0045D0CDu, 0x01Du, 0x7A9976E8u, "the number of a track" },
		{ 0x00476FD3u, 0x014u, 0x06518D5Fu, "the rows of a briefing" },
		{ 0x004A7992u, 0x014u, 0x303AA811u, "the count of the focus's table" },
	};

	typedef _GUI1IDControl Record;            // as the gadgets of each kind share its layout
	const DWORD kRecord = sizeof(Record);
	const DWORD kHeader = offsetof(GUIMEMSTRUCT, field_3F);   // of the screen, before its records
	static_assert(kRecord == 0x15B && kHeader == 0x3F, "FirstRecordStub's");
	static_assert(offsetof(GUIMEMSTRUCT, GUIName) == kHeader + offsetof(Record, name), "NamePanel's");
	static_assert(offsetof(_GUI3_4IDControl, text) == offsetof(Record, text)
		&& offsetof(_GUI0IDControl, totalgadgets) == offsetof(Record, text), "a text's place, and the panel's count");
	const int kMost = 200;                    // records: 0x4AAA68
	const int kFocusMost = 199;               // gadgets the table of 0x4A7960 has room for
	const int kAfter = 2 * kMost + 64;        // arrows until Fit() has counted them, BUTTON + 4

	enum Kind : char { kPanel = 0, kButton = 1, kList = 2, kField = 3, kSlider = 4, kNothing = -1 };

	typedef int (__stdcall *ReadLayoutFn)(Record* records, const char* path);
	typedef void (__stdcall *CopyFn)(OFFSCREEN* to, OFFSCREEN* from, const RECT* what, const RECT* where);
	typedef Record* (__stdcall *FindFn)(Record* records, const char* name);
	typedef char* (__stdcall *TextFn)(void* gi, const char* name, char* out);
	typedef char* (__cdecl *CopyNameFn)(char* to, const char* from, DWORD most);
	const ReadLayoutFn EngineReadLayout = reinterpret_cast<ReadLayoutFn>(0x004AEAC0u);
	const CopyFn EngineCopy = reinterpret_cast<CopyFn>(0x004C6D20u);
	const FindFn EngineFind = reinterpret_cast<FindFn>(0x0049FF10u);
	const TextFn EngineText = reinterpret_cast<TextFn>(0x004A0D00u);
	const CopyNameFn EngineCopyName = reinterpret_cast<CopyNameFn>(0x004E4760u);   // strncpy

	SitePatches g_patches;
	int g_room = kMost;                       // for the sections of the file being read
	bool g_over;                              // it has more
	Record g_none;                            // what a caller that does not ask writes to

	void Changed(const char* path, const char* what)
	{
		IDDrawSurface::OutptFmtTxt("[GuiGuard] '%.200s' %s", path, what);
	}

	// For GUI_Load's block, and the first record in it.
	void* __cdecl NewScreen(const char*, DWORD bytes)
	{
		const DWORD all = bytes + (1 + kAfter) * kRecord;
		void* const screen = malloc_SafeWay(all);
		if (screen)
			std::memset(screen, 0, all);
		return screen;
	}
	__declspec(naked) void FirstRecordStub()  // for add esp,8 / add ebp,3Fh
	{
		__asm
		{
			add   ebp, 3Fh + 15Bh
			ret   8
		}
	}

	// For the strncpy of the file's name into its panel's (0x4AACA6). The engine's first record is where the
	// blank one is now, so that name was also the screen's GUIName, which ChatLayout and GuiMouseWheel read.
	char* __cdecl NamePanel(char* name, const char* file, DWORD most)
	{
		EngineCopyName(name - kRecord, file, most);
		return EngineCopyName(name, file, most);
	}

	int __fastcall Section(void* tdf, int, int index)
	{
		if (index < g_room)
			return TdfSelectAt(tdf, index);
		g_over = TdfSelectAt(tdf, index) != 0;
		return 0;
	}

	int Sliders(const Record* records, int count)
	{
		return static_cast<int>(std::count_if(records, records + count, [](const Record& r) { return r.id == kSlider; }));
	}

	// How many of the file's `count` records there is room for with their arrows; `before` are the screen's
	// own, which get theirs again (0x4A81E0 goes over all).
	int Fit(Record* first, int before, const Record* records, int count)
	{
		const int own = before ? 1 : 0;       // the file's panel gives way to the screen's
		int arrows = 2 * Sliders(first, before);
		for (int i = before - 1; i > 0 && before + arrows > kMost; --i)
			if (first[i].id == kSlider)
			{
				first[i].id = kNothing;
				arrows -= 2;
			}
		int fits = 0;
		for (; fits < count; ++fits)
		{
			arrows += records[fits].id == kSlider ? 2 : 0;
			if (before - own + fits + 1 + arrows > kMost)
				break;
		}
		return (std::max)(fits, 1);
	}

	void Check(Record& record, const char* path)
	{
		switch (record.id)
		{
		case kButton:
			if (static_cast<BYTE>(record.stages) > sizeof(record.text))        // each has an end byte at least (0x4A8E63)
			{
				Changed(path, "has a button of more stages than there is text for");
				record.stages = static_cast<char>(sizeof(record.text));
			}
			break;
		case kList:                                          // the engine's own flags for lists it has filled
			if ((record.attribs & 0x20) || (record.attribs & 0x180) == 0x80)
			{
				Changed(path, "has a list said to be filled");
				record.attribs &= (record.attribs & 0x100) ? ~0x20u : ~0xA0u;
			}
			break;
		case kField:
		{
			// More than 127 the engine itself makes 127 (0x4A89EB).
			__int16& most = reinterpret_cast<_GUI3_4IDControl&>(record).maxchars;
			if (most < 1)
			{
				Changed(path, "has a text field of no characters: it has one");
				most = 1;
			}
			break;
		}
		case kSlider:
			if ((record.attribs & 4) && strnlen(record.text, sizeof(record.text)) > 47)    // 0x4A2A2C
			{
				Changed(path, "has a slider with too long a text: it is cut");
				record.text[47] = 0;
			}
			break;
		}
	}

	_GUI0IDControl& Panel(Record* records) { return *reinterpret_cast<_GUI0IDControl*>(records); }

	int __stdcall ReadLayout(GUIMEMSTRUCT* screen, Record* records, const char* path)
	{
		Record* const first = reinterpret_cast<Record*>(screen->field_3F) + 1;
		const int before = static_cast<int>(records - first);
		g_room = kMost - before + (before ? 1 : 0);
		g_over = false;
		int count = EngineReadLayout(records, path) ? Panel(records).totalgadgets + 1 : 0;   // 0x4AED48
		g_room = kMost;
		Record& panel = *records;
		if (count <= 0)
		{
			Changed(path, "is not there, is empty or cannot be read: there is nothing in this menu");
			std::memset(&panel, 0, sizeof(panel));
			panel.width = panel.height = 1;
			return 1;
		}
		if (panel.id != kPanel)
		{
			Changed(path, "does not start with a panel: it is one");
			panel.id = kPanel;
			std::memset(panel.text, 0, sizeof(panel) - offsetof(Record, text));
		}
		const int fits = Fit(first, before, records, count);
		if (fits < count || g_over)
			Changed(path, "has more gadgets than there is room for: the rest are left out");
		count = fits;
		Panel(records).totalgadgets = static_cast<short>(count - 1);
		// The copy of a panel counts its rows down from what it is given (0x4CBCC4): none is 2^32.
		const int width = (*TAProgramStruct_PtrPtr)->ScreenWidth, height = (*TAProgramStruct_PtrPtr)->ScreenHeight;
		if (panel.width < 1 || panel.height < 1 || panel.width > width || panel.height > height)
		{
			Changed(path, "has a panel larger than the display, or of no size: it is cut");
			panel.width = static_cast<short>((std::max)(1, (std::min)(static_cast<int>(panel.width), width)));
			panel.height = static_cast<short>((std::max)(1, (std::min)(static_cast<int>(panel.height), height)));
		}
		for (int i = 1; i < count; ++i)
			Check(records[i], path);
		return count;
	}
	// A briefing adds a gadget for each row its TextRegion holds, its height over the font's (0x476FDD), with
	// 0x4AB1B0, which has no limit: past the block's room they are not added. The text is not cut: the page
	// shows fewer rows, and MOREBAR pages on. More than kAfter would also read past the 0x200 bytes of
	// padding MissionGuard gives a briefing's text, a byte for each empty row (0x477335).
	int __stdcall BriefingRows(const Record* records, int rows)
	{
		const int room = (std::min)(kMost + kAfter - 1 - 4 - Panel(const_cast<Record*>(records)).totalgadgets, kAfter);
		if (rows <= room)
			return rows;
		IDDrawSurface::OutptFmtTxt("[GuiGuard] a briefing's TextRegion is %d rows high, more than its menu has room for: it has %d", rows, room);
		return room;
	}
	__declspec(naked) void BriefingRowsStub()  // 0x476FDF: eax the rows, ecx the font's height + 2, esi the records
	{
		__asm
		{
			mov   [esp + 38h + 4], ecx
			push  ecx
			push  eax
			push  esi
			call  BriefingRows
			pop   ecx
			mov   [esp + 18h + 4], eax
			ret
		}
	}

	// 0x4A7960 moves the focus among a screen's gadgets with a table on its stack, a dword for each gadget
	// (0x4A79C0..0x4A7A28), with no limit: its frame holds 199, and the 200th is its return address.
	// It counts no more than that; the gadgets past them cannot take the focus by the arrow keys. Its other
	// loops walk the records themselves.
	static_assert(kFocusMost + 1 == 200, "FocusCountStub's");   // in __asm a name is read as memory
	__declspec(naked) void FocusCountStub()  // 0x4A7998: the count of the screen at edx, + 1, in eax
	{
		__asm
		{
			movsx eax, word ptr [edx + 0B6h]
			inc   eax
			cmp   eax, 200
			jle   fits
			mov   eax, 200
		fits:
			ret
		}
	}

	__declspec(naked) void ReadLayoutStub()   // edi, the screen
	{
		__asm
		{
			push  dword ptr [esp + 8]
			push  dword ptr [esp + 8]
			push  edi
			call  ReadLayout
			ret   8
		}
	}

	// For the 10 bytes that free a screen that could not be made: [esp+10h] in the frame, `gi` in esi.
	void __stdcall DropScreen(GUIInfo* gi, GUIMEMSTRUCT* screen)
	{
		if (gi->TheActive_GUIMEM == screen)
			gi->TheActive_GUIMEM = screen->per_active;
		free_SafeWay(screen);
	}
	__declspec(naked) void DropScreenStub()
	{
		__asm
		{
			mov   edx, [esp + 10h + 4]
			push  edx
			push  esi
			call  DropScreen
			ret
		}
	}

	// A translation into what is left of the 128 bytes a button's texts are put together in, with an end
	// byte for each stage to come. The frame's own places, `key` and the return address above them.
	char g_stage[0x100];
	const char* __stdcall StageText(const char* key, const char* to, const char* start, int index, const Record* button)
	{
		const char* const text = TA_Translate(key);
		const int room = static_cast<int>(sizeof(button->text)) - static_cast<int>(to - start) - (static_cast<BYTE>(button->stages) - index);
		const size_t length = static_cast<size_t>((std::max)(0, (std::min)(room, 0xFF)));
		if (std::strlen(text) <= length)
			return text;
		std::memcpy(g_stage, text, length);
		g_stage[length] = 0;
		return g_stage;
	}
	__declspec(naked) void StageAtLoadStub()  // 0x4A8E68: +350h the bytes, +14h the index, +28h the button
	{
		__asm
		{
			push  dword ptr [esp + 28h + 8]
			push  dword ptr [esp + 14h + 12]
			lea   eax, [esp + 350h + 16]
			push  eax
			push  ebx
			push  dword ptr [esp + 4 + 16]
			call  StageText
			ret   4
		}
	}
	__declspec(naked) void StageStub()        // 0x4A094A, 0x4A0B59: +1Ch, +10h, +14h
	{
		__asm
		{
			push  dword ptr [esp + 14h + 8]
			push  dword ptr [esp + 10h + 12]
			lea   eax, [esp + 1Ch + 16]
			push  eax
			push  ebx
			push  dword ptr [esp + 4 + 16]
			call  StageText
			ret   4
		}
	}

	// For sub edx,6 / cmp eax,edx: a text is cut until it fits, and an empty one has to.
	__declspec(naked) void WidthStub()
	{
		__asm
		{
			sub   edx, 6
			jns   fits
			xor   edx, edx
		fits:
			cmp   eax, edx
			ret
		}
	}

	// The picture behind a list or a text field, which the engine copies unclipped.
	void __stdcall CopyClipped(OFFSCREEN* to, OFFSCREEN* from, const RECT* what, const RECT*)
	{
		RECT rect = *what;
		rect.left = (std::max)(rect.left, 0L);
		rect.top = (std::max)(rect.top, 0L);
		rect.right = (std::min)(rect.right, (std::min)(from->Width, to ? to->Width : (*TAProgramStruct_PtrPtr)->ScreenWidth) - 1L);
		rect.bottom = (std::min)(rect.bottom, (std::min)(from->Height, to ? to->Height : (*TAProgramStruct_PtrPtr)->ScreenHeight) - 1L);
		if (rect.left <= rect.right && rect.top <= rect.bottom)
			EngineCopy(to, from, &rect, &rect);
	}

	// For the callers that do not ask whether there is such a gadget.
	Record* __stdcall Find(Record* records, const char* name)
	{
		Record* const found = EngineFind(records, name);
		if (found)
			return found;
		std::memset(&g_none, 0, sizeof(g_none));
		return &g_none;
	}
	char* __stdcall Text(void* gi, const char* name, char* out)
	{
		char* const text = EngineText(gi, name, out);
		if (text)
			return text;
		if (out)
			*out = 0;
		std::memset(&g_none, 0, sizeof(g_none));
		return g_none.text;
	}
}

namespace GuiGuard
{
	void Install()
	{
		if (!g_patches.Ready("[GuiGuard]", kRelied, "a damaged menu layout"))
			return;
		static const BYTE kNever[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
		g_patches.Write(0x004AAA17u, kNever, 6);              // a missing file goes on to the reader
		g_patches.Call(0x004AAA6Eu, &NewScreen);
		g_patches.Call(0x004AAA92u, &FirstRecordStub, 6);
		g_patches.Call(0x004AAA9Eu, &ReadLayoutStub);
		g_patches.Call(0x004AACA6u, &NamePanel);
		g_patches.Call(0x004AEB28u, &Section);
		g_patches.Call(0x00476FDFu, &BriefingRowsStub, 8);
		g_patches.Call(0x004A7998u, &FocusCountStub, 8);
		g_patches.Call(0x004AAFABu, &DropScreenStub);
		g_patches.Jump(0x004AAFB0u, reinterpret_cast<const void*>(0x004AAFB8u));
		g_patches.Call(0x004A8E68u, &StageAtLoadStub);
		g_patches.Call(0x004A094Au, &StageStub);
		g_patches.Call(0x004A0B59u, &StageStub);
		g_patches.Call(0x004A5E14u, &WidthStub);
		g_patches.Call(0x004A1C08u, &CopyClipped);
		g_patches.Call(0x004A4EC0u, &CopyClipped);
		for (const DWORD at : { 0x00477425u, 0x00478428u, 0x0047BC19u, 0x0045BAA4u })
			g_patches.Call(at, &Find);
		for (const DWORD at : { 0x00442267u, 0x00441D30u, 0x0045D0DBu })
			g_patches.Call(at, &Text);
		if (!g_patches.Placed("[GuiGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[GuiGuard] installed: a damaged menu layout does no harm (0x4AA8F0)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
