#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#if HARDWARE_RENDERER_ENABLE
#include "HardwareFrameBridge.h"
#endif
#include "ChatFont.h"

#include "tamem.h"
#include "resource.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <vector>

extern HINSTANCE HInstance;

// Chat is drawn in Haettenschweiler, the face the game's own chat font
// (anims/hattfont12.gaf, sequence "Haettenschweiler (120)") was rasterised
// from, when the player's system has it installed. That font cannot be
// bundled, so otherwise this DLL's own ESCFONT (an original face made for
// TADR, SIL Open Font License, RCDATA CHATFONT_TTF), drawn to the same
// proportions, is registered privately for this process. If neither works,
// the native font is drawn.
#ifndef CHATFONT_FACE
#define CHATFONT_FACE "Haettenschweiler"
#endif
#ifndef CHATFONT_BUNDLED_FACE
#define CHATFONT_BUNDLED_FACE "ESCFONT"
#endif

namespace
{
	// A face and the weight it is drawn at: each face's own weight, so GDI
	// never emboldens one synthetically.
	struct Face
	{
		const char* name;
		int weight;
		const char* origin;   // for the log
	};
	const Face kInstalledFace = { CHATFONT_FACE, FW_NORMAL, "installed" };
	const Face kBundledFace   = { CHATFONT_BUNDLED_FACE, FW_NORMAL, "bundled" };

	const int  kFirstChar = 0x20;
	const int  kLastChar  = 0xFF;

	// A glyph's ink box, which may reach outside its advance (a 'j' hook to the
	// left of the pen, an accent wider than a narrow 'I') or above/below the
	// cell; all of it is kept.
	struct Glyph
	{
		int advance = 0;                 // pen advance in pixels
		int left = 0;                    // ink box left, relative to the pen
		int top = 0;                     // ink box top, relative to the cell top
		int w = 0;                       // ink box width  (0 = no ink)
		int h = 0;                       // ink box height
		std::vector<unsigned char> cover;// w*h, 1 = ink
	};

	Glyph g_glyphs[256];
	int   g_builtHeight = 0;             // pixelHeight the atlas was built for
	int   g_cellH       = 0;             // >0 once a usable atlas exists
	int   g_inkTop      = 0;             // topmost inked row across the atlas (cell-relative, may be < 0)
	int   g_asciiInk    = 0;             // rows from that row down to the top of the ASCII ink
	int   g_ascent      = 0;             // font ascent (for diagnostics)

	void ClearAtlas()
	{
		for (int i = 0; i < 256; ++i)
			g_glyphs[i] = Glyph();
		g_cellH = 0;
		g_asciiInk = 0;
	}

	char g_status[192] = "not built yet";

	// Private registration of the bundled TTF: tried once per process, and
	// only when the installed face is not there.
	enum { REG_NOT_TRIED, REG_OK, REG_FAILED } g_reg = REG_NOT_TRIED;

	bool RegisterBundledFont()
	{
		if (g_reg != REG_NOT_TRIED)
			return g_reg == REG_OK;
		g_reg = REG_FAILED;

		HRSRC res = FindResourceA(HInstance, MAKEINTRESOURCEA(CHATFONT_TTF), (LPCSTR)RT_RCDATA);
		const DWORD size = res ? SizeofResource(HInstance, res) : 0;
		HGLOBAL mem = res ? LoadResource(HInstance, res) : NULL;
		void* data = mem ? LockResource(mem) : NULL;
		if (!data || size == 0)
		{
			snprintf(g_status, sizeof(g_status),
				"%s not installed; bundled font resource %d missing - native font used",
				CHATFONT_FACE, CHATFONT_TTF);
			return false;
		}
		DWORD count = 0;
		// Never removed: the font stays registered for the process lifetime.
		HANDLE h = AddFontMemResourceEx(data, size, NULL, &count);
		if (!h || count == 0)
		{
			snprintf(g_status, sizeof(g_status),
				"%s not installed; AddFontMemResourceEx rejected the %lu-byte bundled font - native font used",
				CHATFONT_FACE, (unsigned long)size);
			return false;
		}
		g_reg = REG_OK;
		return true;
	}

	// GDI renders TrueType at whole-pixel em sizes, so for some sizes a face's
	// cell comes out 1-2 px under pixelHeight (Haettenschweiler: 15 -> 14).
	// CellHeight() reports the real one. NONANTIALIASED_QUALITY: hard-edged
	// glyphs, no grey fringe, simplest to map into an 8bpp palette.
	HFONT CreateFaceFont(const Face& f, int pixelHeight)
	{
		return DisplayFrontend::CreateFontA(
			pixelHeight, 0, 0, 0, f.weight, FALSE, FALSE, FALSE,
			DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			NONANTIALIASED_QUALITY, DEFAULT_PITCH, f.name);
	}

	// GDI silently substitutes another face for a name it cannot find: true
	// only if it gives this one.
	bool FaceAvailable(const Face& f, char (&gotFace)[LF_FACESIZE])
	{
		gotFace[0] = 0;
		HDC hdc = CreateCompatibleDC(NULL);
		if (!hdc)
			return false;
		HFONT font = CreateFaceFont(f, 16);
		if (font)
		{
			HFONT old = (HFONT)SelectObject(hdc, font);
			GetTextFaceA(hdc, LF_FACESIZE, gotFace);
			SelectObject(hdc, old);
			DeleteObject(font);
		}
		DeleteDC(hdc);
		return _stricmp(gotFace, f.name) == 0;
	}

	// The face chat is drawn in, decided once per process: the installed one,
	// else the bundled one. NULL, with the reason in g_status, if neither.
	const Face* g_face = NULL;
	bool g_faceDecided = false;

	const Face* SelectFace()
	{
		if (g_faceDecided)
			return g_face;
		g_faceDecided = true;

		char got[LF_FACESIZE];
		if (FaceAvailable(kInstalledFace, got))
			return g_face = &kInstalledFace;
		if (!RegisterBundledFont())
			return NULL;
		if (FaceAvailable(kBundledFace, got))
			return g_face = &kBundledFace;
		snprintf(g_status, sizeof(g_status),
			"%s not installed; GDI gave face '%s' instead of the bundled '%s' - native font used",
			CHATFONT_FACE, got, CHATFONT_BUNDLED_FACE);
		return NULL;
	}
}

const char* ChatFont::Status() { return g_status; }

static bool BuildAtlas(int pixelHeight);

bool ChatFont::Ensure(int pixelHeight)
{
	if (pixelHeight <= 0 || pixelHeight > 128)
		return false;
	if (g_builtHeight == pixelHeight)
		return g_cellH > 0;

	g_builtHeight = pixelHeight;   // remember the attempt even if it fails
	ClearAtlas();

	const bool ok = BuildAtlas(pixelHeight);
	static int s_logged = 0;
	if (s_logged < 16)
	{
		++s_logged;
		ChatFont::Log(g_status);
	}
	return ok;
}

static bool BuildAtlas(int pixelHeight)
{
	const Face* face = SelectFace();
	if (!face)
		return false;

	HDC screenDc = GetDC(NULL);
	HDC hdc = CreateCompatibleDC(screenDc);
	if (screenDc)
		ReleaseDC(NULL, screenDc);
	if (!hdc)
	{
		snprintf(g_status, sizeof(g_status), "CreateCompatibleDC failed - native font used");
		return false;
	}

	HFONT font = CreateFaceFont(*face, pixelHeight);
	if (!font)
	{
		snprintf(g_status, sizeof(g_status), "CreateFontA failed - native font used");
		DeleteDC(hdc);
		return false;
	}
	HFONT oldFont = (HFONT)SelectObject(hdc, font);

	// SelectFace checked the face at one size; drawing chat in a substitute
	// at this one would be wrong, so fall back to the native font.
	char gotFace[LF_FACESIZE] = "";
	GetTextFaceA(hdc, LF_FACESIZE, gotFace);
	if (_stricmp(gotFace, face->name) != 0)
	{
		snprintf(g_status, sizeof(g_status),
			"GDI gave face '%s' instead of '%s' - native font used", gotFace, face->name);
		SelectObject(hdc, oldFont);
		DeleteObject(font);
		DeleteDC(hdc);
		return false;
	}

	TEXTMETRICA tm;
	GetTextMetricsA(hdc, &tm);
	const int cellH = tm.tmHeight > 0 ? tm.tmHeight : pixelHeight;
	g_ascent = tm.tmAscent;
	// Scratch canvas with room on every side of the cell, so ink outside the
	// advance or the cell is captured, not cut.
	const int padX  = cellH + 8;
	const int padY  = cellH / 2 + 4;
	const int cellW = padX + cellH * 3 + 8;
	const int canvH = cellH + 2 * padY;

	BITMAPINFO bmi;
	ZeroMemory(&bmi, sizeof(bmi));
	bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth       = cellW;
	bmi.bmiHeader.biHeight      = -canvH;    // top-down
	bmi.bmiHeader.biPlanes      = 1;
	bmi.bmiHeader.biBitCount    = 32;
	bmi.bmiHeader.biCompression = BI_RGB;

	void* bits = NULL;
	HBITMAP dib = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
	bool ok = false;
	if (dib && bits)
	{
		HBITMAP oldBmp = (HBITMAP)SelectObject(hdc, dib);
		SetTextColor(hdc, RGB(255, 255, 255));
		SetBkColor(hdc, RGB(0, 0, 0));
		SetBkMode(hdc, OPAQUE);

		const unsigned int* px = (const unsigned int*)bits;
		RECT canvas = { 0, 0, cellW, canvH };

		bool anyInk = false;
		g_inkTop = 0;
		for (int c = kFirstChar; c <= kLastChar; ++c)
		{
			char ch = (char)c;
			SIZE sz;
			if (!GetTextExtentPoint32A(hdc, &ch, 1, &sz))
				continue;
			Glyph& g = g_glyphs[c];
			g.advance = sz.cx > 0 ? sz.cx : 0;

			// ETO_OPAQUE fills the canvas with the (black) background, then
			// draws the (white) glyph with its pen at (padX, padY).
			ExtTextOutA(hdc, padX, padY, ETO_OPAQUE, &canvas, &ch, 1, NULL);
			GdiFlush();

			int x0 = cellW, y0 = canvH, x1 = -1, y1 = -1;
			for (int y = 0; y < canvH; ++y)
				for (int x = 0; x < cellW; ++x)
					if ((px[y * cellW + x] & 0xFFFFFF) > 0x7F7F7F)
					{
						if (x < x0) x0 = x;
						if (x > x1) x1 = x;
						if (y < y0) y0 = y;
						if (y > y1) y1 = y;
					}
			if (x1 < 0)
				continue;   // no ink (e.g. space): advance only

			g.left = x0 - padX;
			g.top  = y0 - padY;
			g.w    = x1 - x0 + 1;
			g.h    = y1 - y0 + 1;
			g.cover.assign((size_t)g.w * g.h, 0);
			for (int y = 0; y < g.h; ++y)
				for (int x = 0; x < g.w; ++x)
					if ((px[(y0 + y) * cellW + x0 + x] & 0xFFFFFF) > 0x7F7F7F)
						g.cover[(size_t)y * g.w + x] = 1;

			// Atlas-wide top inked row, so DrawString can anchor the visible
			// ink (not the blank cell padding) to the requested position.
			if (!anyInk || g.top < g_inkTop)
				g_inkTop = g.top;
			anyInk = true;
		}

		// How far below that row the ASCII ink starts (accented capitals
		// reach higher), so a caller can place the letters it will see.
		int asciiTop = INT_MAX;
		for (int c = 0x21; c <= 0x7E; ++c)
			if (g_glyphs[c].w > 0 && g_glyphs[c].top < asciiTop)
				asciiTop = g_glyphs[c].top;
		g_asciiInk = asciiTop == INT_MAX ? 0 : asciiTop - g_inkTop;

		SelectObject(hdc, oldBmp);

		g_cellH = cellH;
		ok = true;
		if (face == &kInstalledFace)
			snprintf(g_status, sizeof(g_status),
				"%s at %d px (%s): cell %d px, ascent %d",
				face->name, pixelHeight, face->origin, cellH, g_ascent);
		else
			snprintf(g_status, sizeof(g_status),
				"%s at %d px (%s; %s not installed): cell %d px, ascent %d",
				face->name, pixelHeight, face->origin, CHATFONT_FACE, cellH, g_ascent);
	}

	if (dib)
		DeleteObject(dib);
	SelectObject(hdc, oldFont);
	DeleteObject(font);
	DeleteDC(hdc);
	return ok;
}

// The left bearing of the first glyph that has ink. DrawString moves the pen
// back by it so the text's ink starts at x (a 'j' hook included); Measure
// takes it off, so a width counts from x to where the pen ends. Leading
// spaces advance like any other character, as in the engine's own draw.
static int FirstInkLeft(const unsigned char* str)
{
	for (const unsigned char* p = str; *p; ++p)
	{
		if (*p < kFirstChar)
			continue;
		if (g_glyphs[*p].w > 0)
			return g_glyphs[*p].left;
	}
	return 0;
}

int ChatFont::Measure(const char* str)
{
	if (g_cellH <= 0 || !str)
		return 0;
	int w = 0;
	for (const unsigned char* p = (const unsigned char*)str; *p; ++p)
	{
		if (*p < kFirstChar)
			continue;
		w += g_glyphs[*p].advance;
	}
	return w - FirstInkLeft((const unsigned char*)str);
}

int ChatFont::CellHeight() { return g_cellH; }
int ChatFont::Ascent()     { return g_ascent; }
int ChatFont::InkTop()     { return g_inkTop; }
int ChatFont::AsciiInkOffset() { return g_cellH > 0 ? g_asciiInk : 0; }

void ChatFont::DrawString(_OFFSCREEN* offscreen, const char* str, int x, int y, int colorIndex)
{
	OFFSCREEN* s = (OFFSCREEN*)offscreen;
	if (!s || !s->lpSurface || g_cellH <= 0 || !str)
		return;

	unsigned char* base = (unsigned char*)s->lpSurface;
	const int pitch  = s->lPitch;
	int width = s->ScreenRect.right > 0 ? s->ScreenRect.right : pitch;
	if (width > pitch)
		width = pitch;   // never write past the end of a row
	const int height = s->Height;
	const unsigned char color = (unsigned char)colorIndex;

	// Anchor the visible ink to (x,y): skip the blank rows above the ink
	// (g_inkTop) and the first inked glyph's left bearing, so (x,y) is where
	// the text visually begins. Leading spaces still advance the pen.
	int cx = x - FirstInkLeft((const unsigned char*)str);
	for (const unsigned char* p = (const unsigned char*)str; *p; ++p)
	{
		if (*p < kFirstChar)
			continue;
		const Glyph& g = g_glyphs[*p];
		for (int gy = 0; gy < g.h; ++gy)
		{
			const int py = y + g.top - g_inkTop + gy;
			if ((unsigned)py >= (unsigned)height)
				continue;
			const unsigned char* row = &g.cover[(size_t)gy * g.w];
			unsigned char* dst = base + (size_t)py * pitch;
#if HARDWARE_RENDERER_ENABLE
			for (int gx = 0; gx < g.w;)
			{
				while (gx < g.w && !row[gx]) ++gx;
				int start = gx;
				while (gx < g.w && row[gx]) ++gx;
				int left = cx + g.left + start;
				int right = cx + g.left + gx;
				if (left < 0) left = 0;
				if (right > width) right = width;
				if (left >= right) continue;
				RECT ink = { left, py, right, py + 1 };
				HardwareFrameBridge::ObserveWrite(base, pitch, ink);
				memset(dst + left, color, right - left);
			}
#else
			for (int gx = 0; gx < g.w; ++gx)
			{
				if (row[gx])
				{
					const int px = cx + g.left + gx;
					if ((unsigned)px < (unsigned)width)
						dst[px] = color;
				}
			}
#endif
		}
		cx += g.advance;
	}
}
