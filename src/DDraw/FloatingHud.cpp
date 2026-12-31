#include "config.h"
#include "FloatingHud.h"

#if LUA_ENABLE

#include "oddraw.h"

#include <stdio.h>
#include <string.h>
#include <vector>

#include "tamem.h"
#include "tafunctions.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "iddrawsurface.h"
#include "TAConfig.h"
#include "Dialog.h"
#include "cincome.h"
#include "fullscreenminimap.h"
#include "GUIExpand.h"
#include "ChatPosition.h"
#include "HudSettings.h"
#include "HardwareFrameBridge.h"
#include "HudWidgets.h"
#include "HudIni.h"
#include "../widgets/draw.h"

#ifdef TADR_DEBUG_PIPE
bool PipeInjectedPointer(POINT* p);
#endif

namespace
{
	const int LEFT = FloatingHud::MARGIN_LEFT, TOP = FloatingHud::MARGIN_TOP, BOTTOM = FloatingHud::MARGIN_BOTTOM;
	const int PANEL_TOP = FloatingHud::SIDE_PANEL_TOP, PANEL_HEIGHT = 352;
	const int HIGH_PANEL = 640;                     // and as several mods have it
	const int MIN_WIDTH = 800, MIN_HEIGHT = 600;    // the left column needs 512 rows

	bool s_installed, s_minimal, s_ownsPointer, s_active;
	bool s_modMinimal;                              // the same from the mod's .ini, not hud.ini
	int s_w, s_h;                                   // the display mode
	FloatingHud::Choice s_choice[FloatingHud::PART_COUNT];
	LPDIRECTDRAWSURFACE s_realBack;

	TAdynmemStruct* Main() { return *TAmainStruct_PtrPtr; }
	DWORD DesiredWidth() { return Main()->DesiredWidth; }
	DWORD DesiredHeight() { return Main()->DesiredHeight; }

	// ------------------------------------------------------------------------ areas
	//
	// What lies over the map, in screen pixels, the topmost first. The main thread writes the list
	// once a frame; TA's mouse thread reads it, so both hold the lock.

	enum Kind
	{
		AREA_PIECE,     // a part copied from src
		AREA_MAPPED,    // a widget's area that stands for a control of TA's at src
		AREA_COVER,     // nothing of TA's feels the pointer here
		AREA_MAP,       // TA's or TADR's own dialog, where the map also is
		AREA_SCREEN     // TA's dialog, copied from src, where the map is not
	};
	struct Area { Kind kind; RECT at, src; };
	const int MAX_AREAS = 320;

	CRITICAL_SECTION s_lock;
	Area s_areas[MAX_AREAS];
	int s_areaCount, s_firstWidget;                 // the widgets' areas are the last ones
	std::vector<RECT> s_idle;                       // or here, while a screen of TA's has the input: drawn, not felt
	int s_dragging;                                 // 0 no button is down, 1 pressed on the map, 2 on s_drag,
	                                                // 3 on a widget, which took the press
	Area s_drag;
	POINT s_coverSpot;                              // on TA's frame, with nothing on it: where a covered pointer goes
	POINT s_pointer = { -1, -1 };                   // in screen pixels
	CameraBounds::Margins s_margins;
	RECT s_partAt[FloatingHud::PART_COUNT];         // empty: not shown

	class Locked
	{
	public:
		Locked() { EnterCriticalSection(&s_lock); }
		~Locked() { LeaveCriticalSection(&s_lock); }
	};

	int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
	RECT Rect(int x, int y, int w, int h) { RECT r = { x, y, x + w, y + h }; return r; }
	bool Has(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
	bool Touch(const RECT& a, const RECT& b) { return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom; }

	// TADR's players' resources: a panel the player moves, drawn over the map and the widgets.
	bool OverIncome(int x, int y)
	{
		CIncome* income = (CIncome*)LocalShare->Income;
		return income && income->IsPointOver(x + (s_active ? LEFT : 0), y + (s_active ? TOP : 0));
	}

	const Area* AreaAt(int x, int y)
	{
		for (int i = 0; i < s_areaCount; i++)
			if (Has(s_areas[i].at, x, y))
				return i >= s_firstWidget && OverIncome(x, y) ? NULL : &s_areas[i];
		return NULL;
	}

	// What decides where TA has a point of the screen: the area a press began on while a button is
	// down, else the one there. NULL: the map. Holds s_lock.
	const Area* PointerArea(int x, int y)
	{
		static const Area cover = { AREA_COVER };
		return s_dragging == 1 ? NULL : s_dragging == 2 ? &s_drag : s_dragging == 3 ? &cover : AreaAt(x, y);
	}

	// A point of the screen as TA must see it. Holds s_lock.
	POINT ToFrame(int x, int y)
	{
		POINT p = { x, y };
		if (!s_active && !s_areaCount)
			return p;
		const Area* a = PointerArea(x, y);
		if (!a || a->kind == AREA_MAP)
		{
			if (s_active) { p.x += LEFT; p.y += TOP; }
		}
		else if (a->kind == AREA_COVER)
			p = s_coverSpot;
		else
		{
			const RECT& s = a->src;
			const int w = max(1, a->at.right - a->at.left), h = max(1, a->at.bottom - a->at.top);
			p.x = Clamp(s.left + MulDiv(x - a->at.left, s.right - s.left, w), s.left, s.right - 1);
			p.y = Clamp(s.top + MulDiv(y - a->at.top, s.bottom - s.top, h), s.top, s.bottom - 1);
		}
		return p;
	}

	void Add(Kind kind, const RECT& at, const RECT* src = NULL)
	{
		if (s_areaCount == MAX_AREAS || at.left >= at.right || at.top >= at.bottom)
			return;
		Area a = { kind, at, at };
		if (src)
			a.src = *src;
		s_areas[s_areaCount++] = a;
	}

	bool ScreenOwnsInput() { return Main() && (Main()->DesktopGUIState & 1); }

	// What the player has chosen, or the mod's default where that does not count: a widget for every
	// part that the mod has one for, and TA's own for the others.
	FloatingHud::Choice ChoiceOf(int part) { return HudSettings::Allowed() ? s_choice[part] : FloatingHud::CHOICE_WIDGET; }
	bool Minimal() { return HudSettings::Allowed() ? s_minimal : s_modMinimal; }

	bool PartShown(FloatingHud::Part part)
	{
		// The pause menu and the like open in the side panel's place, also while it is off.
		if (part == FloatingHud::PART_PANEL && ScreenOwnsInput())
			return true;
		return ChoiceOf(part) == FloatingHud::CHOICE_ORIGINAL
			|| (ChoiceOf(part) == FloatingHud::CHOICE_WIDGET && !(HudWidgets::Parts() & (1 << part)));
	}

	// The highest page in the side panel's place, at most what the screen shows below the minimap
	// unless whole. Several mods have pages of HIGH_PANEL, with the order buttons under six rows of builds.
	int PanelHeight(bool shown = true)
	{
		int height = PANEL_HEIGHT;
		const GUIMEMSTRUCT* page = Main() ? Main()->desktopGUI.TheActive_GUIMEM : NULL;
		for (int depth = 0; page && depth < 16; depth++, page = page->per_active)
		{
			const GUI0IDControl* g = page->ControlsAry;
			if (g && g->xpos == 0 && g->ypos == PANEL_TOP)
				height = max(height, (int)g->height);
		}
		return shown ? min(height, s_h - PANEL_TOP) : height;
	}

	// A spot of TA's frame with nothing on it: the bottom bar's left end, under the side panel, or
	// its right end when the panel's pages, of that height, reach down to it.
	POINT CoverSpot(int panel)
	{
		const int frameW = s_active ? s_w + LEFT : s_w, frameH = s_active ? s_h + TOP + BOTTOM : s_h;
		const POINT left = { 2, frameH - 2 }, right = { frameW - 2, frameH - 2 };
		return PANEL_TOP + panel < frameH - 2 ? left : right;
	}

	void AddPart(FloatingHud::Part part, const RECT& at, const RECT& src)
	{
		Add(AREA_PIECE, at, &src);
		s_partAt[part] = at;
	}

	// The size of what a widget has in the top left corner, such as a larger minimap.
	SIZE CornerWidget(const HudWidgets::Area* areas, int count)
	{
		SIZE corner = { 0, 0 };
		for (int i = 0; i < count; i++)
			if (areas[i].at.left <= 0 && areas[i].at.top <= 0 && areas[i].at.right <= s_w / 2)
			{
				corner.cx = max(corner.cx, areas[i].at.right);
				corner.cy = max(corner.cy, areas[i].at.bottom);
			}
		return corner;
	}

	void AddPieces(const SIZE& corner)
	{
		memset(s_partAt, 0, sizeof s_partAt);
		const int fw = s_w + LEFT, fh = s_h + TOP + BOTTOM;
		int y = 0;
		if (PartShown(FloatingHud::PART_TOPBAR))
		{
			// Over the minimap and the panel, or on a low screen beside them, as TA has it. Beside
			// a widget in that corner on any screen.
			const bool beside = s_h < TOP + PANEL_TOP + HIGH_PANEL && PartShown(FloatingHud::PART_MINIMAP);
			const int x = beside ? LEFT : corner.cx;
			const RECT src = { LEFT, 0, fw - x, TOP };
			AddPart(FloatingHud::PART_TOPBAR, Rect(x, 0, s_w - x, TOP), src);
			y = beside ? 0 : TOP;
		}
		if (PartShown(FloatingHud::PART_MINIMAP))
		{
			const RECT src = { 0, 0, LEFT, PANEL_TOP };
			AddPart(FloatingHud::PART_MINIMAP, Rect(0, y, LEFT, PANEL_TOP), src);
			y += PANEL_TOP;
		}
		if (PartShown(FloatingHud::PART_PANEL))
		{
			int x = 0;
			if (corner.cy > y)
			{   // under that widget, or beside it where the screen is too low
				if (corner.cy + PanelHeight() <= s_h)
					y = corner.cy;
				else
					x = corner.cx;
			}
			const int height = min(PanelHeight(), s_h - y);
			const RECT src = { 0, PANEL_TOP, LEFT, PANEL_TOP + height };
			AddPart(FloatingHud::PART_PANEL, Rect(x, y, LEFT, height), src);
		}
		if (PartShown(FloatingHud::PART_BOTTOMBAR))
		{
			const RECT src = { LEFT, fh - BOTTOM, fw, fh };
			AddPart(FloatingHud::PART_BOTTOMBAR, Rect(0, s_h - BOTTOM, s_w, BOTTOM), src);
		}
	}

	// TA's own screens other than the side panel, such as the chat line and the share screen, and
	// TADR's settings: drawn with the map, over the widgets.
	void AddDialogs()
	{
		const int dx = s_active ? LEFT : 0, dy = s_active ? TOP : 0;
		GUIMEMSTRUCT* page = Main()->desktopGUI.TheActive_GUIMEM;
		for (int depth = 0; page && depth < 16; depth++, page = page->per_active)
		{
			const GUI0IDControl* g = page->ControlsAry;
			if (!g || (g->xpos == 0 && g->ypos == PANEL_TOP) || g->width <= 0 || g->height <= 0)
				continue;
			RECT r = Rect(g->xpos - dx, g->ypos - dy, g->width, g->height);
			// The chat line lies where the bottom bar is on TA's frame. What is not on the visible
			// map is shown as near to its place as there is room.
			const int right = max(0, min((int)r.left, s_w - g->width)) - r.left, down = max(0, min((int)r.top, s_h - g->height)) - r.top;
			if (s_active && (right || down))
			{
				const RECT src = Rect(g->xpos, g->ypos, min((int)g->width, s_w), min((int)g->height, s_h));
				OffsetRect(&r, right, down);
				r.right = r.left + src.right - src.left;
				r.bottom = r.top + src.bottom - src.top;
				Add(AREA_SCREEN, r, &src);
				continue;
			}
			Add(AREA_MAP, r);
		}
		RECT r;
		if (LocalShare->Dialog && ((Dialog*)LocalShare->Dialog)->IsShow(&r))
		{
			OffsetRect(&r, -dx, -dy);
			Add(AREA_MAP, r);
		}
	}

	// An area at an edge of the screen hides map under it, so the camera may go that much further.
	// What a widget has in the top left corner counts at the left alone: the top bar is beside it.
	void Widen(CameraBounds::Margins* m, const RECT& r, const SIZE& corner)
	{
		if (r.right <= corner.cx && r.bottom <= corner.cy)
		{
			m->left = max(m->left, min((int)r.right, s_w / 3));
			return;
		}
		const int near_ = 24, right = s_w - r.right, bottom = s_h - r.bottom;
		const int depth[4] = { r.left <= near_ ? r.right : INT_MAX, r.top <= near_ ? r.bottom : INT_MAX,
			right <= near_ ? s_w - r.left : INT_MAX, bottom <= near_ ? s_h - r.top : INT_MAX };
		int* const margin[4] = { &m->left, &m->top, &m->right, &m->bottom };
		int best = 0;
		for (int i = 1; i < 4; i++)
			if (depth[i] < depth[best])
				best = i;
		if (depth[best] != INT_MAX)
			*margin[best] = max(*margin[best], min(depth[best], (best & 1 ? s_h : s_w) / 3));
	}

	// ------------------------------------------------------------------------ the pointer

	// TA's mouse thread polls the pointer at 0x4C2610. The main thread reads it to draw it at 0x4C28AA,
	// but only without that thread (0x4C2888): with it, the flip draws it. 0x4C24DE and 0x4C2318 are in
	// 0x4C24B0 and 0x4C2310, which nothing calls, and are redirected all the same. TA moves the pointer
	// in 0x4C22F0, for Interface Type 0's Ctrl + right drag scroll (0x41CC60, 0x41CD50). The scroll
	// poll's own read at 0x41CEE7 is left: it only moves back a pointer that has left the frame, which a
	// pointer on the display never does. The calls are redirected, not the import: cnc-ddraw takes the
	// import over after us, and its answer, in screen pixels, is the one to convert.
	typedef BOOL(WINAPI* PointerFn)(POINT*);
	typedef BOOL(WINAPI* SetPointerFn)(int, int);
	const DWORD POINTER_IMPORT = 0x4FC2E4, SET_POINTER_IMPORT = 0x4FC354;

	BOOL ReadPointer(POINT* p, bool drawing);
	BOOL WINAPI PolledPointer(POINT* p) { return ReadPointer(p, false); }

	POINT s_drawnAt;                                // where TA drew the pointer, in screen pixels
	bool s_drawn;                                   // and that it did this frame
	BOOL WINAPI DrawnPointer(POINT* p) { return ReadPointer(p, true); }

	// The drag scroll puts the pointer back at the middle of the frame after every move, and at the end
	// where the drag began. Both are points over the map, and a drag that began there reads as one all
	// along (PointerArea), so the way back to the screen is the margins alone.
	BOOL WINAPI SetPointer(int x, int y)
	{
		if (s_active) { x -= LEFT; y -= TOP; }
		return (*(SetPointerFn*)SET_POINTER_IMPORT)(x, y);
	}

	// TA's mouse thread (0x4C25E0) stores what 0x4C2610 answers as its record of the pointer, which the
	// game acts on, and draws the pointer there between flips. In the classic layout those are two points
	// over an area that moves it: this stores the record, in place of 0x4C2624, and answers the one to draw at.
	BOOL WINAPI ThreadPointer(POINT* p)
	{
		const BOOL ok = ReadPointer(p, false);
		Locked lock;
		POINT& record = (*TAProgramStruct_PtrPtr)->CursorPos_Buf[0];
		if (ok)
			record = *p;
		*p = s_active ? record : s_pointer;
		return ok;
	}

	const PointerFn s_polledSlot = PolledPointer, s_drawnSlot = DrawnPointer, s_threadSlot = ThreadPointer;
	const SetPointerFn s_setSlot = SetPointer;

	BOOL ReadPointer(POINT* p, bool drawing)
	{
		BOOL ok = TRUE;
#ifdef TADR_DEBUG_PIPE
		if (!PipeInjectedPointer(p))
#endif
			ok = (*(PointerFn*)POINTER_IMPORT)(p);
		if (!ok)
			return ok;
		Locked lock;
		s_pointer = *p;
		if (drawing)
		{
			s_drawnAt = *p;
			s_drawn = true;
			// The frame is the screen: TA draws it where the mouse is, as ThreadPointer and
			// DrawFlipPointer have it do with its mouse thread running. It also keeps this point as its
			// record of the pointer, which Present puts right after the frame when an area moves it.
			if (!s_active)
				return ok;
		}
		*p = ToFrame(p->x, p->y);
		return ok;
	}

	// The flip draws the pointer too (0x4C67C0), at TA's record of it. Its four reads of that are pointed
	// at this one, which in the classic layout is where the mouse is, whatever area moves it for the game.
	POINT s_flipAt;
	void __stdcall DrawFlipPointer(TAProgramStruct* program, void* surface)
	{
		{
			Locked lock;
			s_flipAt = !s_active && s_areaCount ? s_pointer : program->CursorPos_Buf[0];
		}
		((void(__stdcall*)(TAProgramStruct*, void*))0x4C67C0)(program, surface);
	}

	// The scroll poll 0x41CE90 scrolls while the pointer is on the frame's outermost pixels, which
	// the screen does not reach. It gets the screen's edges as the frame's.
	void __stdcall ScrollPointer(int* pos)
	{
		((void(__stdcall*)(int*))0x4C2340)(pos);
		Locked lock;
		if (!s_active && !s_areaCount)
			return;                                 // the frame is the screen, and the pointer TA's
		const POINT f = ToFrame(s_pointer.x, s_pointer.y);
		if (pos[0] != f.x || pos[1] != f.y)
			return;                                 // TA has not taken this pointer yet
		const int x = s_pointer.x, y = s_pointer.y;
		const int fw = s_active ? s_w + LEFT : s_w, fh = s_active ? s_h + TOP + BOTTOM : s_h;
		pos[0] = x <= 0 ? 0 : x >= s_w - 1 ? fw - 1 : Clamp(pos[0], 1, fw - 2);
		pos[1] = y <= 0 ? 0 : y >= s_h - 1 ? fh - 1 : Clamp(pos[1], 1, fh - 2);
	}

	// ------------------------------------------------------------------------ the game's start

	// In place of 0x4981A7..0x4981C8, where a level's load copies the player's display size to the
	// size of TA's frame.
	void __cdecl SetFrameSize()
	{
		TAdynmemStruct* ta = Main();
		const DWORD w = DesiredWidth(), h = DesiredHeight();
		const bool full = Minimal() && w >= (DWORD)MIN_WIDTH && h >= (DWORD)MIN_HEIGHT;
		ta->ScreenWidth = w + (full ? LEFT : 0);
		ta->ScreenHeight = h + (full ? TOP + BOTTOM : 0);
	}

	// 0x4A823E: a screen whose position is -1, "in the middle", takes the middle of the frame. The
	// middle of the map is 64 px further right; up and down both are the same.
	int __cdecl CentreWidth()
	{
		const int w = ((int(__cdecl*)())0x4B6700)();
		return s_active ? w + LEFT : w;
	}

	bool Same(DWORD at, const BYTE* was, int n)
	{
		if (!memcmp((void*)at, was, n))
			return true;
		IDDrawSurface::OutptFmtTxt("[FloatingHud] bytes differ at %08X", at);
		return false;
	}

	const DWORD DRAW_BPS = 0x468380;                // TA's +bps lines and bars

	// Every site this module wrote, with what it held before and what this module put there.
	struct Patch { DWORD at; int n; BYTE was[40], now[40]; };
	std::vector<Patch> s_patches;

	void Write(DWORD at, const void* now, int n)
	{
		DWORD old;
		VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old);
		memcpy((void*)at, now, n);
		VirtualProtect((void*)at, n, old, &old);
		FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
	}

	void Put(DWORD at, const void* now, int n)
	{
		Patch* p = NULL;
		for (Patch& q : s_patches)
			if (q.at == at && q.n == n)
				p = &q;
		if (!p)
		{
			s_patches.push_back(Patch());
			p = &s_patches.back();
			p->at = at;
			p->n = n;
			memcpy(p->was, (const void*)at, n);
		}
		memcpy(p->now, now, n);
		Write(at, now, n);
	}

	void CallBytes(BYTE* out, DWORD at, DWORD target)
	{
		out[0] = 0xE8;
		*(DWORD*)(out + 1) = target - (at + 5);
	}

	bool RedirectPointer()
	{
		static const struct { DWORD at; const PointerFn* slot; } calls[] = {
			{ 0x4C2318, &s_polledSlot }, { 0x4C24DE, &s_polledSlot }, { 0x4C2610, &s_threadSlot }, { 0x4C28AA, &s_drawnSlot } };
		static const BYTE was[] = { 0xFF,0x15,0xE4,0xC2,0x4F,0x00 };    // call ds:[0x4FC2E4]
		static const BYTE set[] = { 0xFF,0x15,0x54,0xC3,0x4F,0x00 };    // call ds:[0x4FC354]
		// mov [esi+196h],edi; mov [esi+19Ah],ebx: ThreadPointer has stored the record
		static const BYTE store[] = { 0x89,0xBE,0x96,0x01,0x00,0x00, 0x89,0x9E,0x9A,0x01,0x00,0x00 };
		// The flip's reads of the record: mov reg,[esi+196h] or [esi+19Ah], and mov reg,[s_flipAt] as long
		static const struct { DWORD at; BYTE was[6], now; const LONG* from; } reads[] = {
			{ 0x4C6830, { 0x8B,0x96,0x96,0x01,0x00,0x00 }, 0x15, &s_flipAt.x }, { 0x4C6846, { 0x8B,0x86,0x9A,0x01,0x00,0x00 }, 0x05, &s_flipAt.y },
			{ 0x4C6867, { 0x8B,0x8E,0x9A,0x01,0x00,0x00 }, 0x0D, &s_flipAt.y }, { 0x4C686D, { 0x8B,0x96,0x96,0x01,0x00,0x00 }, 0x15, &s_flipAt.x } };
		static const DWORD flips[] = { 0x4C641B, 0x4C6544 };            // the two calls of 0x4C67C0
		if (!Same(0x4C22FA, set, sizeof set) || !Same(0x4C2624, store, sizeof store))
			return false;
		for (int i = 0; i < 4; i++)
			if (!Same(calls[i].at, was, sizeof was) || !Same(reads[i].at, reads[i].was, 6))
				return false;
		BYTE call[5];
		for (const DWORD at : flips)
		{
			CallBytes(call, at, 0x4C67C0);
			if (!Same(at, call, 5))
				return false;
		}
		// the calls first: from then on s_flipAt is set before it is read
		for (const DWORD at : flips)
		{
			CallBytes(call, at, (DWORD)(void*)DrawFlipPointer);
			Put(at, call, 5);
		}
		for (const auto& read : reads)
		{
			BYTE now[6] = { 0x8B, read.now };
			memcpy(now + 2, &read.from, 4);
			Put(read.at, now, 6);
		}
		for (int i = 0; i < 4; i++)
			Put(calls[i].at + 2, &calls[i].slot, 4);
		BYTE none[sizeof store];
		memset(none, 0x90, sizeof none);
		Put(0x4C2624, none, sizeof none);
		const SetPointerFn* const slot = &s_setSlot;
		Put(0x4C22FA + 2, &slot, 4);
		return true;
	}

	// 0x46A29E: TA's +clock, a line at the map's bottom left corner.
	int __stdcall DrawClock(OFFSCREEN* surface, char* text, int x, int y, int length)
	{
		FloatingHud::ClearBottomLeft(&x, &y);
		return DrawTextInScreen(surface, text, x, y, length);
	}

	bool InstallFrame()
	{
		static const BYTE size[] = {                // mov [main+37E1F],[main+37F1B]; the same 4 bytes on
			0x8B,0x88,0x1B,0x7F,0x03,0x00, 0x89,0x88,0x1F,0x7E,0x03,0x00, 0xA1,0xE8,0x1D,0x51,0x00,
			0x8B,0x90,0x1F,0x7F,0x03,0x00, 0x89,0x90,0x23,0x7E,0x03,0x00, 0xA1,0xE8,0x1D,0x51,0x00 };
		BYTE now[sizeof size] = {
			0x60, 0xE8,0,0,0,0, 0x61,               // pushad; call SetFrameSize; popad
			0xA1,0xE8,0x1D,0x51,0x00,               // and the registers as the original leaves them
			0x8B,0x88,0x1F,0x7E,0x03,0x00, 0x8B,0x90,0x23,0x7E,0x03,0x00 };
		memset(now + 24, 0x90, sizeof now - 24);
		CallBytes(now + 1, 0x4981A7 + 1, (DWORD)(void*)SetFrameSize);

		// The mode switch after the load reads the player's size four times; it gets the frame's.
		// (The SetWindowPos between them, 0x4983B9 and 0x4983BF, keeps the display's.)
		static const BYTE dw[] = { 0x1B,0x7F,0x03,0x00 }, dh[] = { 0x1F,0x7F,0x03,0x00 };
		static const BYTE lw[] = { 0x1F,0x7E,0x03,0x00 }, lh[] = { 0x23,0x7E,0x03,0x00 };

		BYTE scroll[5], centre[5], scrollNow[5], centreNow[5], clock[5], clockNow[5], bps[5], bpsNow[5];
		CallBytes(clock, 0x46A29E, 0x4C14F0);
		CallBytes(clockNow, 0x46A29E, (DWORD)(void*)DrawClock);
		CallBytes(bps, 0x469FB8, DRAW_BPS);
		CallBytes(bpsNow, 0x469FB8, (DWORD)(void*)FloatingHud::DrawBps);
		CallBytes(scroll, 0x41CEC5, 0x4C2340);
		CallBytes(scrollNow, 0x41CEC5, (DWORD)(void*)ScrollPointer);
		CallBytes(centre, 0x4A823E, 0x4B6700);
		CallBytes(centreNow, 0x4A823E, (DWORD)(void*)CentreWidth);
		// mov dword [esp+1Ch],20h: the top of the Kills box
		static const BYTE kills[] = { 0xC7,0x44,0x24,0x1C,0x20,0x00,0x00,0x00 };

		if (!Same(0x4981A7, size, sizeof size) || !Same(0x49836F, dw, 4) || !Same(0x498382, dh, 4)
			|| !Same(0x4983DE, dh, 4) || !Same(0x4983E4, dw, 4) || !Same(0x41CEC5, scroll, 5)
			|| !Same(0x4A823E, centre, 5) || !Same(0x46A29E, clock, 5) || !Same(0x469FB8, bps, 5)
			|| !Same(0x494A6E, kills, sizeof kills))
			return false;
		Put(0x4981A7, now, sizeof now);
		Put(0x49836F, lw, 4);
		Put(0x498382, lh, 4);
		Put(0x4983DE, lh, 4);
		Put(0x4983E4, lw, 4);
		Put(0x41CEC5, scrollNow, 5);
		Put(0x4A823E, centreNow, 5);
		Put(0x46A29E, clockNow, 5);
		Put(0x469FB8, bpsNow, 5);
		return true;
	}

	void PlaceKillsBox()
	{
		static int top = TOP;
		const int now = TOP + (s_active ? FloatingHud::TextInsetTop() : 0);
		if (s_installed && now != top)
			Put(0x494A72, &now, 4);
		top = now;
	}

	// 0x46A303: TA has drawn the world and its own HUD, and draws its screens next, then the pointer.
	// Widgets go between, so that the chat line, the share screen and the like lie over them.
	void __stdcall DrawWidgetsThenScreens(GUIInfo* gui, OFFSCREEN* surface, RECT* area)
	{
		PALETTEENTRY colours[256];
		LPDIRECTDRAWPALETTE palette = NULL;
		LPDIRECTDRAWSURFACE front = (LPDIRECTDRAWSURFACE)LocalShare->TADirectDrawFrontSurface;
		if (front && front->GetPalette(&palette) == DD_OK && palette)
		{
			if (palette->GetEntries(0, 0, 256, colours) == DD_OK)
				WgSetPalette((const unsigned char*)colours);
			palette->Release();
		}
		HudWidgets::Frame(surface, s_active);
		FloatingHud::UpdateAreas();
		DrawUnitUI(gui, surface, area);
	}

	bool HookDrawing()
	{
		BYTE was[5], now[5];
		CallBytes(was, 0x46A303, 0x4AB170);
		CallBytes(now, 0x46A303, (DWORD)(void*)DrawWidgetsThenScreens);
		if (!Same(0x46A303, was, 5))
			return false;
		Put(0x46A303, now, 5);
		return true;
	}

	// ------------------------------------------------------------------------ composing

	struct Pixels
	{
		LPDIRECTDRAWSURFACE surface;
		BYTE* bits;
		int pitch;
		explicit Pixels(LPDIRECTDRAWSURFACE s) : surface(s), bits(NULL), pitch(0)
		{
			DDSURFACEDESC d;
			memset(&d, 0, sizeof d);
			d.dwSize = sizeof d;
			if (s && s->Lock(NULL, &d, DDLOCK_WAIT | DDLOCK_SURFACEMEMORYPTR, NULL) == DD_OK)
			{
				bits = (BYTE*)d.lpSurface;
				pitch = d.lPitch;
			}
		}
		~Pixels() { if (bits) surface->Unlock(NULL); }
	};

	bool MegamapShown()
	{
#if USEMEGAMAP
		return GUIExpander && GUIExpander->myMinimap && GUIExpander->myMinimap->IsBliting();
#else
		return false;
#endif
	}

	// The pointer is over something that hides the frame from TA, which then has it at s_coverSpot.
	// Holds s_lock.
	bool Covered()
	{
		const Area* a = PointerArea(s_pointer.x, s_pointer.y);
		return a && a->kind == AREA_COVER;
	}

	// TA drew its pointer on the frame, where a part copied over it, or an area's edge, can cut it.
	// Once more on the finished screen, wherever that may have happened.
	void DrawPointer(BYTE* bits, int pitch, bool always)
	{
		TAProgramStruct* program = *TAProgramStruct_PtrPtr;
		if (!program || !program->Cursor)
			return;
#if HARDWARE_RENDERER_ENABLE
		const volatile LONG* const byWindows = HardwareFrameBridge::HardwareCursorSkipGate();
		if (byWindows && *byWindows)
			return;                                 // Windows draws the pointer over the picture, and TA nowhere
#endif
		const bool byFlip = program->PointerByFlip == 1;   // else TA's frame draws it (0x4C2870)
		if (byFlip ? !program->PointerShown : !s_drawn)
			return;
		POINT p;
		{
			Locked lock;
			const POINT f = ToFrame(s_pointer.x, s_pointer.y), at = program->CursorPos_Buf[0];
			if (byFlip && !s_active)
				s_drawnAt = s_flipAt;
			else if (byFlip && f.x == at.x && f.y == at.y)
				s_drawnAt = s_pointer;              // else it has moved since, and was drawn at the last place
			p = s_drawnAt;
			const RECT around = Rect(p.x - 48, p.y - 48, 96, 96);
			bool hit = always || Covered();         // TA has it elsewhere
			for (int i = 0; i < s_areaCount && !hit; i++)
				hit = s_areas[i].kind != AREA_MAP && Touch(s_areas[i].at, around);
			if (!hit)
				return;
		}
		OFFSCREEN screen;
		memset(&screen, 0, sizeof screen);
		screen.Width = s_w;
		screen.Height = s_h;
		screen.lPitch = pitch;
		screen.lpSurface = bits;
		screen.ScreenRect.right = s_w - 1;
		screen.ScreenRect.bottom = s_h - 1;
		CopyGafToContext(&screen, program->Cursor, p.x, p.y);
	}

	void CopyRows(BYTE* to, int toPitch, const BYTE* from, int fromPitch, int w, int h)
	{
		for (; h > 0; h--, to += toPitch, from += fromPitch)
			memcpy(to, from, w);
	}
}

// ---------------------------------------------------------------------------- settings

// The player's in hud.ini, the mod's in its own .ini.
static char INI_KEY[] = "MinimalisticLeftSidebar";
static const char* const PART_KEYS[FloatingHud::PART_COUNT] = { "Minimap", "SidePanel", "TopBar", "BottomBar" };

FloatingHud::Choice FloatingHud::GetChoice(Part part) { return ChoiceOf(part); }
void FloatingHud::SetChoice(Part part, Choice choice)
{
	s_choice[part] = choice;
	HudIni::Write("Layout", PART_KEYS[part], choice == CHOICE_OFF ? "off" : choice == CHOICE_ORIGINAL ? "original" : "widget");
}
bool FloatingHud::PartArea(Part part, RECT* at)
{
	if (s_active)
		*at = s_partAt[part];
	else
	{
		const RECT classic[PART_COUNT] = { Rect(0, 0, LEFT, PANEL_TOP), Rect(0, PANEL_TOP, LEFT, PanelHeight()),
			Rect(LEFT, 0, s_w - LEFT, TOP), Rect(LEFT, s_h - BOTTOM, s_w - LEFT, BOTTOM) };
		*at = classic[part];
	}
	return at->right > at->left;
}
bool FloatingHud::WantsMinimalSidebar() { return Minimal(); }
void FloatingHud::SetWantsMinimalSidebar(bool on)
{
	s_minimal = on && s_installed;
	HudIni::Write("Layout", INI_KEY, on ? "1" : "0");
}
bool FloatingHud::CanFloat() { return s_installed; }

void FloatingHud::Shutdown()
{   // last written first; a site something else has rewritten since is left to it
	for (auto p = s_patches.rbegin(); p != s_patches.rend(); ++p)
		if (!memcmp((const void*)p->at, p->now, p->n))
			Write(p->at, p->was, p->n);
	s_patches.clear();
}

void FloatingHud::Install()
{
	InitializeCriticalSection(&s_lock);
	s_ownsPointer = RedirectPointer() && HookDrawing();
	s_installed = s_ownsPointer && InstallFrame();
	char text[16];
	s_modMinimal = s_installed && MyConfig->GetIniBool(INI_KEY, FALSE) != FALSE;
	s_minimal = s_installed && (HudIni::Read("Layout", INI_KEY, text, sizeof text) ? text[0] != '0' : s_modMinimal);
	for (int i = 0; i < PART_COUNT; i++)
		if (HudIni::Read("Layout", PART_KEYS[i], text, sizeof text))
			s_choice[i] = !strcmp(text, "off") ? CHOICE_OFF : !strcmp(text, "original") ? CHOICE_ORIGINAL : CHOICE_WIDGET;
	IDDrawSurface::OutptFmtTxt("[FloatingHud] %s", !s_installed ? "not installed" : s_minimal ? "minimalistic left sidebar" : "classic layout");
}

// ---------------------------------------------------------------------------- the frame

bool FloatingHud::Active() { return s_active; }
bool FloatingHud::FrameIsLarger() { return s_installed && Main() && (DWORD)Main()->ScreenWidth == DesiredWidth() + LEFT; }
POINT FloatingHud::Pointer() { Locked lock; return s_pointer; }
bool FloatingHud::FramePointer(POINT* p)
{
	if (!s_active)
		return DisplayFrontend::GetCursorPos(p) != 0;
	Locked lock;
	*p = ToFrame(s_pointer.x, s_pointer.y);
	return true;
}
bool FloatingHud::FrameToScreen(POINT* p)
{
	Locked lock;
	if (!s_active)
		return true;
	for (int i = 0; i <= s_areaCount; i++)
	{
		POINT q = { p->x - LEFT, p->y - TOP };      // after the areas, the map itself
		if (i < s_areaCount)
		{
			const Area& a = s_areas[i];
			const RECT& s = a.src;
			if ((a.kind != AREA_PIECE && a.kind != AREA_MAPPED && a.kind != AREA_SCREEN) || !Has(s, p->x, p->y))
				continue;
			// the middle of the pixels the point covers, so that ToFrame leads back to it
			q.x = a.at.left + (2 * (p->x - s.left) + 1) * (a.at.right - a.at.left) / (2 * (s.right - s.left));
			q.y = a.at.top + (2 * (p->y - s.top) + 1) * (a.at.bottom - a.at.top) / (2 * (s.bottom - s.top));
			q.x = min(q.x, a.at.right - 1);
			q.y = min(q.y, a.at.bottom - 1);
			if (AreaAt(q.x, q.y) != &a)
				continue;
		}
		else if (q.x < 0 || q.y < 0 || q.x >= s_w || q.y >= s_h)
			return false;
		else if (const Area* over = AreaAt(q.x, q.y))
			if (over->kind != AREA_MAP)
				return false;
		*p = q;
		return true;
	}
	return false;
}
int FloatingHud::DisplayWidth() { return s_w; }
int FloatingHud::DisplayHeight() { return s_h; }
LPDIRECTDRAWSURFACE FloatingHud::RealBack() { return s_realBack; }
bool FloatingHud::OwnsPointer() { return s_ownsPointer; }

namespace
{
	// What a game put over the map, and a drag begun on it. Holds s_lock.
	void ForgetAreas()
	{
		s_dragging = 0;
		s_areaCount = 0;
		s_idle.clear();
		s_margins = CameraBounds::Margins();
	}
}

bool FloatingHud::EnterMode(DWORD* width, DWORD* height)
{
	Locked lock;
	s_active = false;
	ForgetAreas();
	s_w = (int)*width;
	s_h = (int)*height;
	s_coverSpot = CoverSpot(HIGH_PANEL);            // the highest pages any mod has, until a game's frame measures them
	if (!s_installed || !Main() || *width != DesiredWidth() + LEFT || *height != DesiredHeight() + TOP + BOTTOM)
		return false;
	s_w -= LEFT;
	s_h -= TOP + BOTTOM;
	IDDrawSurface::OutptFmtTxt("[FloatingHud] frame %ux%u on display %dx%d", *width, *height, s_w, s_h);
	*width = s_w;
	*height = s_h;
	s_active = true;
	s_coverSpot = CoverSpot(HIGH_PANEL);
	// where the pointer is now, so that no edge is taken for touched
	if ((*(PointerFn*)POINTER_IMPORT)(&s_pointer))
	{
		s_pointer.x = Clamp(s_pointer.x, 1, s_w - 2);
		s_pointer.y = Clamp(s_pointer.y, 1, s_h - 2);
	}
	return true;
}

LPDIRECTDRAWSURFACE FloatingHud::MakeFrame(LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE realBack)
{
	DDSURFACEDESC d;
	memset(&d, 0, sizeof d);
	d.dwSize = sizeof d;
	d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
	d.dwWidth = s_w + LEFT;
	d.dwHeight = s_h + TOP + BOTTOM;
	d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
	LPDIRECTDRAWSURFACE frame = NULL;
	const HRESULT r = dd->CreateSurface(&d, &frame, NULL);
	if (r != DD_OK)
	{   // TA would draw its larger frame past the end of the display's buffer: it ignores an error
		// here. Nor can it go back to the classic layout now, with the level's buffers made at the
		// frame's size. Hence a stop, and the reason, rather than a crash.
		IDDrawSurface::OutptFmtTxt("[FloatingHud] no surface for the frame: %08X", r);
		FatalAppExitA(0, "Not enough memory for the Minimalistic Left Sidebar's frame. "
			"Lower the resolution, or turn the layout off.");
		return NULL;
	}
	DDBLTFX fx;
	memset(&fx, 0, sizeof fx);
	fx.dwSize = sizeof fx;
	frame->Blt(NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
	s_realBack = realBack;
	return frame;
}

void FloatingHud::ReleaseRealBack()
{
	if (s_realBack)
		s_realBack->Release();
	s_realBack = NULL;
	Locked lock;
	s_active = false;
	ForgetAreas();
}

void FloatingHud::Present(LPDIRECTDRAWSURFACE back)
{
	const bool inGame = DataShare->TAProgress == TAInGame;
	if (!inGame)
	{   // the game's areas would still move the pointer in the menus: only a game draws them anew
		HudWidgets::GameEnded();
		Locked lock;
		ForgetAreas();
	}
	const bool late = inGame && MegamapShown() && HudWidgets::Running();
	if (late)
	{   // the megamap covered the widgets, and it draws all of its area every frame
		Pixels to(back);
		if (to.bits)
			HudWidgets::DrawAgain(to.bits, to.pitch);
	}
	if (s_active)
	{
		Pixels from(back), to(s_realBack);
		if (from.bits && to.bits)
		{
#if HARDWARE_RENDERER_ENABLE
			// its units go where the map goes; the copied parts are pictures, all of them
			for (int i = 0; i < s_areaCount; i++)
				if (s_areas[i].kind == AREA_PIECE || s_areas[i].kind == AREA_SCREEN)
					HardwareFrameBridge::ObserveDisplayWrite(&s_areas[i].src);
			HardwareFrameBridge::ObserveDisplayCrop(from.bits, to.bits, s_w, s_h, to.pitch, LEFT, TOP);
#endif
			CopyRows(to.bits, to.pitch, from.bits + TOP * from.pitch + LEFT, from.pitch, s_w, s_h);
			for (int i = s_areaCount - 1; i >= 0; i--)
			{
				const Area& a = s_areas[i];
				if (a.kind != AREA_PIECE && a.kind != AREA_SCREEN)
					continue;
#if HARDWARE_RENDERER_ENABLE
				HardwareFrameBridge::ObserveDisplayOverwrite(a.at);
#endif
				CopyRows(to.bits + a.at.top * to.pitch + a.at.left, to.pitch, from.bits + a.src.top * from.pitch + a.src.left,
					from.pitch, a.at.right - a.at.left, a.at.bottom - a.at.top);
			}
			HudSettings::Draw(to.bits, to.pitch, s_w, s_h);
			DrawPointer(to.bits, to.pitch, late);
		}
		else
		{   // without the parts, but with the map
#if HARDWARE_RENDERER_ENABLE
			HardwareFrameBridge::FinalSurfaceUnavailable(DDERR_SURFACELOST);
#endif
			RECT src = { LEFT, TOP, LEFT + s_w, TOP + s_h }, dst = { 0, 0, s_w, s_h };
			s_realBack->Blt(&dst, back, &src, DDBLT_WAIT, NULL);
		}
	}
	else if (inGame && (HudSettings::Open() || late))
	{
		Pixels to(back);
		if (to.bits)
		{
			HudSettings::Draw(to.bits, to.pitch, s_w, s_h);
			DrawPointer(to.bits, to.pitch, late);
		}
	}
	TAProgramStruct* program = *TAProgramStruct_PtrPtr;
	if (!s_active && s_drawn && s_areaCount && program)
	{   // TA's record of the pointer (0x4C28C0), which its hover and the game read, is the point it acts on
		Locked lock;
		program->CursorPos_Buf[0] = ToFrame(s_drawnAt.x, s_drawnAt.y);
	}
	s_drawn = false;
}

void FloatingHud::UpdateAreas()
{
	TAdynmemStruct* ta = Main();
	if (!ta || !ta->desktopGUI.TheActive_GUIMEM)
		return;
	{
		Locked lock;
		s_areaCount = 0;
		s_idle.clear();
		s_coverSpot = CoverSpot(PanelHeight(false));
		RECT r;
		if (HudSettings::Open(&r))
			Add(AREA_COVER, r);
		HudWidgets::Area areas[256];
		const int count = HudWidgets::Areas(areas, 256);
		const SIZE corner = CornerWidget(areas, count);
		if (s_active)
			AddPieces(corner);
		AddDialogs();
		s_firstWidget = s_areaCount;
		for (int i = count - 1; i >= 0; i--)
			if (ScreenOwnsInput())
				s_idle.push_back(areas[i].at);
			else
				Add(areas[i].cover ? AREA_COVER : AREA_MAPPED, areas[i].at, &areas[i].src);
		CameraBounds::Margins m = CameraBounds::Margins();
		if (s_active && SmallMapCameraEnabled())
		{
			for (const RECT& at : s_idle)
				Widen(&m, at, corner);
			for (int i = 0; i < s_areaCount; i++)
				if (s_areas[i].kind == AREA_PIECE || s_areas[i].kind == AREA_MAPPED || (s_areas[i].kind == AREA_COVER && !HudSettings::Open()))
					Widen(&m, s_areas[i].at, corner);
		}
		s_margins = m;
	}
	PlaceKillsBox();
	ChatPosition::EnsureApplied();
}

CameraBounds::Margins FloatingHud::CameraMargins() { return s_margins; }

namespace
{
	// How far in from its side of the screen the parts over the map that touch probe reach, of those
	// that reach in no further than most: reach is that distance for one part.
	int Inset(const RECT& probe, int (*reach)(const RECT& at), int most)
	{
		if (!s_active)
			return 0;
		Locked lock;
		int inset = 0;
		for (int i = 0; i < s_areaCount; i++)
			if (s_areas[i].kind < AREA_MAP && Touch(s_areas[i].at, probe) && reach(s_areas[i].at) <= most)
				inset = max(inset, reach(s_areas[i].at));
		for (const RECT& at : s_idle)
			if (Touch(at, probe) && reach(at) <= most)
				inset = max(inset, reach(at));
		return inset;
	}
}

int FloatingHud::TextInsetLeft(int top, int bottom)
{
	const RECT rows = { 0, top - TOP, 24, bottom - TOP };
	return Inset(rows, [](const RECT& at) { return (int)at.right; }, s_w / 2);
}

int FloatingHud::TextInsetTop()
{
	const RECT middle = { s_w / 4, 0, s_w * 3 / 4, 8 };
	return Inset(middle, [](const RECT& at) { return (int)at.bottom; }, s_h / 4);
}

int FloatingHud::TextInsetBottom()
{
	const RECT middle = { s_w / 4, s_h - 8, s_w * 3 / 4, s_h };
	return Inset(middle, [](const RECT& at) { return s_h - (int)at.top; }, s_h / 4);
}

void FloatingHud::ClearBottomLeft(int* x, int* y, int lines, int more)
{
	const BYTE* font = (const BYTE*)(*TAProgramStruct_PtrPtr)->fontHandle;
	*y -= TextInsetBottom();
	*x += TextInsetLeft(*y, *y + (font ? font[0] : 0) * lines + more);
}

void __stdcall FloatingHud::DrawBps(OFFSCREEN* surface)
{
	// TA draws two lines, each with a bar below it, 0x5F above the bottom of the height it reads from its
	// record, at a constant x. So the height is another one while it draws, and the surface starts further
	// right. Not higher: UnicodeSupport copies whole rows from the surface's start.
	unsigned int& height = Main()->ScreenHeight;
	const unsigned int real = height;
	int x = 0, y = (int)real - 0x5F;
	ClearBottomLeft(&x, &y, 2, 18);
	OFFSCREEN moved = *surface;
	moved.lpSurface = (BYTE*)surface->lpSurface + x;
	OffsetRect(&moved.ScreenRect, -x, 0);
	height = y + 0x5F;
	((void(__stdcall*)(OFFSCREEN*))DRAW_BPS)(&moved);
	height = real;
}

bool FloatingHud::MapToScreen(int x, int y, int height, POINT* p)
{
	if (MegamapShown())
		return false;
	const RECT seen = VisibleFrame();
	p->x = x - Main()->EyeBallMapXPos + LEFT - seen.left;
	p->y = y - height / 2 - Main()->EyeBallMapYPos + TOP - seen.top;       // TA draws height as half as much up
	return true;
}

RECT FloatingHud::VisibleFrame()
{
	return s_active ? Rect(LEFT, TOP, s_w, s_h)
		: Rect(0, 0, (*TAProgramStruct_PtrPtr)->ScreenWidth, (*TAProgramStruct_PtrPtr)->ScreenHeight);
}

// ---------------------------------------------------------------------------- messages

bool FloatingHud::Message(HWND hwnd, UINT msg, WPARAM wParam, LPARAM* lParam)
{
	if (!s_ownsPointer)         // switched off in this build, or not the exe the hooks expect
		return false;
	const bool inGame = DataShare->TAProgress == TAInGame;
	if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_CHAR)
		return inGame && (HudSettings::Key(msg, wParam)
			|| (!ScreenOwnsInput() && HudWidgets::Key(msg, wParam)));
	if (msg < WM_MOUSEFIRST || msg > WM_MOUSELAST || (!s_active && !inGame))
		return false;

	POINT p = { (short)LOWORD(*lParam), (short)HIWORD(*lParam) };
	if (msg == WM_MOUSEWHEEL)
		DisplayFrontend::ScreenToClient(hwnd, &p);
	const bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN
		|| msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK || msg == WM_MBUTTONDBLCLK;
	const bool up = msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP;

	// The panel and the widgets get a press when no other button is down, and what follows theirs. Until
	// that button is let go another one is no one's: TA would take it, and they would miss the release.
	static UINT release;        // the message that ends the press they took
	const UINT ends = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK ? WM_LBUTTONUP
		: msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK ? WM_RBUTTONUP : WM_MBUTTONUP;
	if (inGame && s_dragging == 3)
	{
		if (up ? msg != release : down && ends != release)
			return true;
		if (down)
		{	// the same one again: its release never came here
			HudSettings::Mouse(release, 0, p.x, p.y) || HudWidgets::Mouse(release, 0, p.x, p.y, false);
			Locked lock;
			s_dragging = 0;
		}
	}
	if (inGame && (s_dragging == 0 || s_dragging == 3))
	{
		bool free_;
		{
			Locked lock;
			const Area* a = AreaAt(p.x, p.y);       // a part of TA's, or a screen over the widgets
			free_ = s_dragging == 0 && !ScreenOwnsInput() && !OverIncome(p.x, p.y) && (!a || (a->kind == AREA_MAPPED || a->kind == AREA_COVER));
		}
		if (HudSettings::Mouse(msg, wParam, p.x, p.y) || HudWidgets::Mouse(msg, wParam, p.x, p.y, free_))
		{
			Locked lock;
			s_pointer = p;
			if (down)
			{
				s_dragging = 3;
				release = ends;
			}
			if (up)
				s_dragging = 0;
			return true;
		}
	}
	Locked lock;
	if (down)
	{
		const Area* a = AreaAt(p.x, p.y);
		s_dragging = a && a->kind != AREA_MAP ? 2 : 1;
		if (s_dragging == 2)
			s_drag = *a;
	}
	s_pointer = p;
	const POINT f = ToFrame(p.x, p.y);
	if (up && !(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
		s_dragging = 0;
	p = f;
	if (msg == WM_MOUSEWHEEL)
		DisplayFrontend::ClientToScreen(hwnd, &p);
	*lParam = MAKELPARAM(p.x, p.y);
	return false;
}

#else

#include "tamem.h"
#include "tafunctions.h"
#include "DisplayBackend/FrontendWinApi.h"

// What is asked in every build: the classic layout, where TA's frame is the screen.
bool FloatingHud::Active() { return false; }
bool FloatingHud::CanFloat() { return false; }
bool FloatingHud::OwnsPointer() { return false; }
bool FloatingHud::FramePointer(POINT* p) { return DisplayFrontend::GetCursorPos(p) != FALSE; }
int FloatingHud::DisplayWidth() { return 0; }
int FloatingHud::DisplayHeight() { return 0; }
bool FloatingHud::FrameToScreen(POINT*) { return true; }
CameraBounds::Margins FloatingHud::CameraMargins() { return CameraBounds::Margins(); }
int FloatingHud::TextInsetLeft(int, int) { return 0; }
int FloatingHud::TextInsetTop() { return 0; }
int FloatingHud::TextInsetBottom() { return 0; }
RECT FloatingHud::VisibleFrame()
{
	const RECT whole = { 0, 0, (*TAProgramStruct_PtrPtr)->ScreenWidth, (*TAProgramStruct_PtrPtr)->ScreenHeight };
	return whole;
}

#endif
