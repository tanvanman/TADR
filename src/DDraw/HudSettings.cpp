#include "config.h"
#include "HudSettings.h"

#if LUA_WIDGETS_ENABLE

#include <stdio.h>
#include <string.h>
#include <memory>
#include <vector>

#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "hook/etc.h"
#include "hook/hook.h"
#include "FloatingHud.h"
#include "HudWidgets.h"
#include "../widgets/draw.h"

namespace
{
	enum Action { ACT_NONE, ACT_CLOSE, ACT_FULL, ACT_PART, ACT_WIDGET, ACT_RELOAD, ACT_PAGE, ACT_SIZE };
	struct Button { RECT at; Action action; int a, b; };

	const int WIDTH = 600, ROW = 24, PAD = 16, PER_PAGE = 8;
	bool s_open;
	RECT s_at;
	int s_page;
	Button s_buttons[96];
	int s_buttonCount, s_hot = -1;

	WgSurface s_to;
	// Places are in the panel's own pixels, s_scale of the screen's to one. The player's widget size
	// is not in it: the buttons that change that must stay under the pointer.
	double s_scale = 1;
	bool s_largest;                                 // larger widgets would not fit the screen
	int s_x, s_y;                                   // the left side, and the row being drawn

	int Px(int v) { return (int)(v * s_scale + 0.5); }
	RECT Pixels(int x, int y, int w, int h)
	{
		const RECT r = { Px(x), Px(y), Px(x + w), Px(y + h) };
		return r;
	}
	void Box(int x, int y, int w, int h, WgColor color)
	{
		const RECT r = Pixels(x, y, w, h);
		WgBox(&s_to, r.left, r.top, r.right - r.left, r.bottom - r.top, color);
	}
	void Frame(int x, int y, int w, int h, WgColor color)
	{
		const RECT r = Pixels(x, y, w, h);
		WgFrame(&s_to, r.left, r.top, r.right - r.left, r.bottom - r.top, max(1, Px(1)), color);
	}

	void Text(const char* text, int x, int y, WgColor color = 0xFFD8DCE0, int size = 14, int bold = 0, int align = 0)
	{
		WgTextStyle style = { NULL, Px(size), bold, align, 0, color };
		WgText(&s_to, text, Px(x), Px(y), &style);
	}

	void Push(const char* label, int x, int y, int w, Action action, int a, int b, bool chosen, bool enabled = true)
	{
		const RECT r = Pixels(x, y, w, ROW - 4);
		const bool hot = enabled && s_hot == s_buttonCount;
		Box(x, y, w, ROW - 4, chosen ? 0xFF2F6FA8 : hot ? 0xFF4A525C : 0xFF30363E);
		Frame(x, y, w, ROW - 4, chosen ? 0xFF7FC0F0 : 0xFF59626C);
		Text(label, x + w / 2, y + 2, enabled || chosen ? 0xFFFFFFFF : 0xFF7A828C, 14, 0, 1);
		if (s_buttonCount < 96)
		{
			const Button n = { r, enabled ? action : ACT_NONE, a, b };
			s_buttons[s_buttonCount++] = n;
		}
	}

	// The parts of a row: one, or both of the left column.
	const struct Row { const char* label; int parts, indent; } ROWS[] = {
		{ "Left side", 1 << FloatingHud::PART_MINIMAP | 1 << FloatingHud::PART_PANEL, 0 },
		{ "Minimap", 1 << FloatingHud::PART_MINIMAP, 1 },
		{ "Build and order panel", 1 << FloatingHud::PART_PANEL, 1 },
		{ "Resource bar", 1 << FloatingHud::PART_TOPBAR, 0 },
		{ "Unit info bar", 1 << FloatingHud::PART_BOTTOMBAR, 0 } };

	// What is seen of a part now: 0 a widget, 1 the original, 2 nothing. 3 = the row's parts differ.
	int Seen(int parts)
	{
		int seen = -1;
		for (int p = 0; p < FloatingHud::PART_COUNT; p++)
		{
			if (!(parts & 1 << p))
				continue;
			const FloatingHud::Choice c = FloatingHud::GetChoice((FloatingHud::Part)p);
			const int now = c == FloatingHud::CHOICE_OFF ? 2
				: c == FloatingHud::CHOICE_WIDGET && (HudWidgets::Parts() & 1 << p) ? 0 : 1;
			seen = seen < 0 || seen == now ? now : 3;
		}
		return seen;
	}

	void DrawLayout()
	{
		Text("Minimalistic Left Sidebar", s_x, s_y + 2);
		if (!FloatingHud::CanFloat())
			Text("not available in this game", s_x + 250, s_y + 2, 0xFF9AA4AE);
		else
		{
			const bool on = FloatingHud::WantsMinimalSidebar();
			Push("On", s_x + 250, s_y, 70, ACT_FULL, 1, 0, on);
			Push("Off", s_x + 326, s_y, 70, ACT_FULL, 0, 0, !on);
			if (on != FloatingHud::Active())
				Text(on ? "from the next game, 800x600 or more" : "from the next game", s_x + 406, s_y + 2, 0xFFE8C060, 12);
		}
		s_y += ROW;
		if (!FloatingHud::Active())
		{
			Text("Turn it on to switch off or replace TA's own parts.", s_x, s_y + 2, 0xFF9AA4AE);
			s_y += ROW;
			return;
		}
		for (int i = 0; i < _countof(ROWS); i++)
		{
			const Row& r = ROWS[i];
			const int seen = Seen(r.parts);
			const bool can = (HudWidgets::PartsOffered() & r.parts) != 0;
			Text(r.label, s_x + r.indent * 18, s_y + 2, r.indent ? 0xFFB8C0C8 : 0xFFD8DCE0);
			Push("Original", s_x + 250, s_y, 86, ACT_PART, r.parts, FloatingHud::CHOICE_ORIGINAL, seen == 1);
			Push("Widget", s_x + 342, s_y, 86, ACT_PART, r.parts, FloatingHud::CHOICE_WIDGET, seen == 0, can);
			Push("Off", s_x + 434, s_y, 70, ACT_PART, r.parts, FloatingHud::CHOICE_OFF, seen == 2);
			s_y += ROW;
		}
	}

	// Cuts the text to the width it has, with an ellipsis.
	void Fitted(const char* text, int x, int y, int width, WgColor color, int size)
	{
		char cut[400];
		WgTextStyle style = { NULL, Px(size), 0, 0, 0, color };
		width = Px(width);
		strncpy_s(cut, sizeof cut, text, _TRUNCATE);
		int w, h;
		WgMeasureText(cut, &style, &w, &h);
		for (size_t n = strlen(cut); w > width && n > 4; n--)
		{
			strcpy_s(cut + n - 4, 4, "...");
			cut[n - 1] = 0;
			WgMeasureText(cut, &style, &w, &h);
		}
		WgText(&s_to, cut, Px(x), Px(y), &style);
	}

	// The row that keeps a widget's part from it: set to the original or off. NULL: none does.
	const Row* Keeps(int parts)
	{
		for (int i = 0; FloatingHud::Active() && i < _countof(ROWS); i++)
		{
			if ((ROWS[i].parts & parts) != ROWS[i].parts)
				continue;
			bool all = true;
			for (int p = 0; p < FloatingHud::PART_COUNT; p++)
				if (ROWS[i].parts & 1 << p && FloatingHud::GetChoice((FloatingHud::Part)p) == FloatingHud::CHOICE_WIDGET)
					all = false;
			if (all)
				return &ROWS[i];
		}
		return NULL;
	}

	int Pages() { return max(1, (HudWidgets::Count() + PER_PAGE - 1) / PER_PAGE); }

	void DrawWidgets()
	{
		const int count = HudWidgets::Count();
		char text[200];
		Text("Widgets", s_x, s_y + 2, 0xFFFFFFFF, 15, 1);
		Push("Read the files again", s_x + 250, s_y, 178, ACT_RELOAD, 0, 0, false);
		if (Pages() > 1)
		{
			s_page = min(s_page, Pages() - 1);
			Push("<", s_x + 440, s_y, 26, ACT_PAGE, -1, 0, false, s_page > 0);
			sprintf_s(text, "%d/%d", s_page + 1, Pages());
			Text(text, s_x + 492, s_y + 2, 0xFFD8DCE0, 14, 0, 1);
			Push(">", s_x + 518, s_y, 26, ACT_PAGE, 1, 0, false, s_page < Pages() - 1);
		}
		s_y += ROW;
		const int size = HudWidgets::Size();
		Text("Size", s_x, s_y + 2);
		Push("-", s_x + 250, s_y, 26, ACT_SIZE, -HudWidgets::SIZE_STEP, 0, false, size > HudWidgets::SIZE_LEAST);
		sprintf_s(text, "%d%%", size);
		Text(text, s_x + 303, s_y + 2, 0xFFFFFFFF, 14, 0, 1);
		Push("+", s_x + 330, s_y, 26, ACT_SIZE, HudWidgets::SIZE_STEP, 0, false, size < HudWidgets::SIZE_MOST && !s_largest);
		if (s_largest)
			Text("the largest that fits this screen", s_x + 366, s_y + 3, 0xFF9AA4AE, 12);
		s_y += ROW + 4;
		if (!count)
			Text("None yet: put .lua files in the widgets folder of the game.", s_x, s_y, 0xFF9AA4AE);
		for (int i = s_page * PER_PAGE; i < min(count, (s_page + 1) * PER_PAGE); i++)
		{
			HudWidgets::Info w;
			if (!HudWidgets::GetInfo(i, &w))
				continue;
			const WgColor lamp = w.failed ? 0xFFE05040 : !w.on ? 0xFF59626C : w.running ? 0xFF50C060 : 0xFFE8C060;
			Box(s_x, s_y + 5, 8, 8, lamp);
			Fitted(w.name, s_x + 16, s_y + 1, 300, 0xFFFFFFFF, 14);
			if (w.running)
			{
				sprintf_s(text, "%.2f ms a frame", w.milliseconds);
				Text(text, s_x + 424, s_y + 2, 0xFF9AA4AE, 12, 0, 2);
			}
			const Row* kept = w.on && !w.failed ? Keeps(w.parts) : NULL;
			Push("On", s_x + 434, s_y, 50, ACT_WIDGET, i, 1, w.on && !w.failed && !kept);
			Push("Off", s_x + 490, s_y, 50, ACT_WIDGET, i, 0, !w.on);
			if (kept)
			{
				const int seen = Seen(kept->parts);
				sprintf_s(text, "Hidden: %s is set to %s.", kept->label, seen == 1 ? "Original" : seen == 2 ? "Off" : "Original and Off");
			}
			Fitted(kept ? text : w.why[0] ? w.why : w.description, s_x + 16, s_y + 19, 540,
				w.failed ? 0xFFFF9080 : kept ? 0xFFE8C060 : 0xFF9AA4AE, 12);
			s_y += ROW + 14;
		}
	}

	void Do(const Button& b)
	{
		switch (b.action)
		{
		case ACT_CLOSE: s_open = false; break;
		case ACT_FULL: FloatingHud::SetWantsMinimalSidebar(b.a != 0); break;
		case ACT_PART:
			for (int p = 0; p < FloatingHud::PART_COUNT; p++)
				if (b.a & 1 << p)
					FloatingHud::SetChoice((FloatingHud::Part)p, (FloatingHud::Choice)b.b);
			break;
		case ACT_WIDGET:
			HudWidgets::Switch(b.a, b.b != 0);
			if (b.b)
			{   // the player turned it on to see it
				HudWidgets::Info w;
				if (HudWidgets::GetInfo(b.a, &w))
					for (int p = 0; p < FloatingHud::PART_COUNT; p++)
						if (w.parts & 1 << p && FloatingHud::GetChoice((FloatingHud::Part)p) != FloatingHud::CHOICE_WIDGET)
							FloatingHud::SetChoice((FloatingHud::Part)p, FloatingHud::CHOICE_WIDGET);
			}
			break;
		case ACT_RELOAD: HudWidgets::Reload(); break;
		case ACT_SIZE: HudWidgets::SetSize(HudWidgets::Size() + b.a); break;
		case ACT_PAGE: s_page = max(0, min(s_page + b.a, Pages() - 1)); break;
		default: break;
		}
	}

	bool Inside(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

	void __stdcall HudCommand(char* argv[])
	{
		const int count = *(const int*)(argv + 52);     // TA's token line: up to 52 texts, then how many
		if (!HudSettings::Allowed())
			SendText("The HUD settings are for single-player games.", 0);
		else if (count > 1 && !_stricmp(argv[1], "reload"))
			HudWidgets::Reload();
		else
			HudSettings::Toggle();
	}
	InternalCommandTableEntryStruct COMMANDS[] = {
		{ "hud", HudCommand, InternalCommandRunLevel::CMD_LEVEL_NORMAL },
		{ NULL, NULL, InternalCommandRunLevel::CMD_LEVEL_NULL } };
	unsigned int AddCommands(PInlineX86StackBuffer)
	{
		InitInternalCommand(COMMANDS);
		return 0;
	}
	std::unique_ptr<InlineSingleHook> s_commandHook;
}

// The registration routine's last table site, 0x4195DD (push 4; push 0x417890), which AutoTeam also
// hooks: this goes first (ddraw.cpp), and AutoTeam's hook then moves this one's jmp. On other bytes
// (another hook first, another exe) +hud is not added; Ctrl+F3 still opens the panel.
void HudSettings::InstallCommand()
{
	static const BYTE stock[] = { 0x6A, 0x04, 0x68, 0x90, 0x78, 0x41, 0x00 };
	if (memcmp((const void*)0x4195DD, stock, sizeof stock))
	{
		IDDrawSurface::OutptFmtTxt("[HudSettings] +hud not added: the bytes at 0x4195DD differ");
		return;
	}
	s_commandHook = std::make_unique<InlineSingleHook>(0x4195DD, 5, INLINE_5BYTESLAGGERJMP, AddCommands);
}

bool HudSettings::Allowed()
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	const GameingState* game = ta ? ta->GameingState_Ptr : NULL;
	return game && (game->State == gameingstate::SKIRMISH || game->State == gameingstate::CAMPAIGN);
}

bool HudSettings::Open(RECT* area)
{
	if (s_open && !Allowed())
		s_open = false;
	if (area)
		*area = s_at;
	return s_open;
}

void HudSettings::Toggle()
{
	if (!FloatingHud::OwnsPointer() || !Allowed())
		return;
	s_open = !s_open;
	s_hot = -1;
	SetRectEmpty(&s_at);                            // until it is drawn
}

void HudSettings::Draw(BYTE* bits, int pitch, int width, int height)
{
	if (!Open())
		return;
	const int shown = min(PER_PAGE, HudWidgets::Count() - s_page * PER_PAGE);
	const int h = 44 + ROW * (FloatingHud::Active() ? 6 : 2) + 12
		+ (HudWidgets::Available() ? 2 * ROW + 4 + (shown > 0 ? shown * (ROW + 14) : ROW) : 0) + 10;
	s_scale = HudWidgets::ScreenScale(width, height);
	s_largest = s_scale * HudWidgets::Size() / 100 >= HudWidgets::LargestScale(width, height);
	const int left = ((int)(width / s_scale) - WIDTH) / 2, top = max(0, ((int)(height / s_scale) - h) / 2);
	s_at = Pixels(left, top, WIDTH, h);
	s_at.bottom = min((LONG)height, s_at.bottom);
	s_to.bits = bits;
	s_to.pitch = pitch;
	s_to.left = s_at.left;
	s_to.top = s_at.top;
	s_to.right = s_at.right;
	s_to.bottom = s_at.bottom;
	s_to.ox = s_to.oy = 0;
	s_buttonCount = 0;

	Box(left, top, WIDTH, h, 0xFF1C2026);
	Frame(left, top, WIDTH, h, 0xFF7FC0F0);
	s_x = left + PAD;
	s_y = top + 10;
	Text("HUD", s_x, s_y, 0xFFFFFFFF, 18, 1);
	Text("Ctrl+F3", s_x + 52, s_y + 5, 0xFF9AA4AE, 12);
	Push("Close", left + WIDTH - PAD - 70, s_y, 70, ACT_CLOSE, 0, 0, false);
	s_y += 34;
	DrawLayout();
	s_y += 12;
	if (HudWidgets::Available())
		DrawWidgets();
}

bool HudSettings::Mouse(UINT msg, WPARAM wParam, int x, int y)
{
	if (!Open())
		return false;
	static bool pressed;
	const bool inside = Inside(s_at, x, y);
	if (msg == WM_MOUSEMOVE)
	{
		s_hot = -1;
		for (int i = 0; i < s_buttonCount; i++)
			if (Inside(s_buttons[i].at, x, y))
				s_hot = i;
		return pressed;
	}
	if (msg == WM_LBUTTONUP && pressed)
	{
		pressed = false;
		return true;
	}
	if (!inside)
		return false;
	if (msg == WM_MOUSEWHEEL)
		s_page = max(0, min(s_page + ((short)HIWORD(wParam) > 0 ? -1 : 1), Pages() - 1));
	if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
	{
		pressed = true;
		for (int i = 0; i < s_buttonCount; i++)
			if (Inside(s_buttons[i].at, x, y))
			{
				const Button b = s_buttons[i];
				Do(b);
				break;
			}
	}
	return true;
}

bool HudSettings::Key(UINT msg, WPARAM wParam)
{
	static bool eat;
	if (msg == WM_KEYDOWN && wParam == VK_F3 && GetKeyState(VK_CONTROL) < 0 && Allowed())
	{
		Toggle();
		return eat = true;
	}
	if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && Open())
	{
		s_open = false;
		return eat = true;
	}
	if (eat && (msg == WM_KEYUP || msg == WM_CHAR) && (wParam == VK_F3 || wParam == VK_ESCAPE))
	{
		if (msg == WM_KEYUP)
			eat = false;
		return true;
	}
	return false;
}

#endif
