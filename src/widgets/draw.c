/* In the DLL only with LUA_ENABLE; host_test.py builds it alone, with WG_STANDALONE. */
#ifndef WG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(WG_STANDALONE) || LUA_ENABLE
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "draw.h"
#include "gaf.h"

/* ---------------------------------------------------------------------------------- colours */

static unsigned char s_pal[256][4];
static unsigned char s_near[32768];             /* 5 bits each of r, g, b -> the closest colour */
static unsigned s_generation;

static int Closest(int r, int g, int b)
{
	int i, best = 0, bestD = 0x7FFFFFFF;
	for (i = 0; i < 256; i++)
	{   /* weighted as the eye sees it: green most, blue least */
		const int dr = s_pal[i][0] - r, dg = s_pal[i][1] - g, db = s_pal[i][2] - b;
		const int d = dr * dr * 3 + dg * dg * 6 + db * db;
		if (d < bestD) { bestD = d; best = i; }
	}
	return best;
}

void WG WgSetPalette(const unsigned char *rgbx)
{
	int i, same = s_generation != 0;
	for (i = 0; i < 256 && same; i++)
		same = !memcmp(s_pal[i], rgbx + i * 4, 3);
	if (same) return;
	for (i = 0; i < 256; i++)
	{
		memcpy(s_pal[i], rgbx + i * 4, 3);
		s_pal[i][3] = 0;
	}
	for (i = 0; i < 32768; i++)
	{
		const int r = i >> 10 & 31, g = i >> 5 & 31, b = i & 31;
		s_near[i] = (unsigned char)Closest(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2);
	}
	s_generation++;
}

unsigned char WG WgNearest(int r, int g, int b) { return s_near[(r >> 3) << 10 | (g >> 3) << 5 | b >> 3]; }

/* One see-through colour over any of the 256 is a table of 256: boxes use few different ones. */
typedef struct Tint { WgColor color; unsigned generation, used; unsigned char map[256]; } Tint;
static Tint s_tints[32];
static unsigned s_tick;

static const unsigned char *TintMap(WgColor c)
{
	Tint *t = &s_tints[0];
	const int a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
	int i;
	for (i = 0; i < 32; i++)
	{
		if (s_tints[i].color == c && s_tints[i].generation == s_generation) { s_tints[i].used = ++s_tick; return s_tints[i].map; }
		if (s_tints[i].used < t->used) t = &s_tints[i];
	}
	t->color = c;
	t->generation = s_generation;
	t->used = ++s_tick;
	for (i = 0; i < 256; i++)
		t->map[i] = WgNearest((s_pal[i][0] * (255 - a) + r * a) / 255, (s_pal[i][1] * (255 - a) + g * a) / 255,
			(s_pal[i][2] * (255 - a) + b * a) / 255);
	return t->map;
}

/* ---------------------------------------------------------------------------------- shapes */

enum { LARGEST = 4096 };                        /* side of anything drawn from a picture */

/* From drawing's coordinates to the surface, cut to its clip. 0 = nothing left. */
static int Clip(const WgSurface *s, int *x, int *y, int *w, int *h, int *cutX, int *cutY)
{
	int l = *x + s->ox, t = *y + s->oy, r, b, cx = 0, cy = 0;
	if (!s->bits || *w <= 0 || *h <= 0 || *w > 32767 || *h > 32767 || abs(*x) > 32767 || abs(*y) > 32767) return 0;
	r = l + *w;
	b = t + *h;
	if (l < s->left) { cx = s->left - l; l = s->left; }
	if (t < s->top) { cy = s->top - t; t = s->top; }
	if (r > s->right) r = s->right;
	if (b > s->bottom) b = s->bottom;
	if (l >= r || t >= b) return 0;
	*x = l; *y = t; *w = r - l; *h = b - t;
	if (cutX) { *cutX = cx; *cutY = cy; }
	return 1;
}

/* Whether what is drawn here has to be told run by run. Wider than a row of runs, it is told whole. */
static int Watched(const WgSurface *s, int x, int y, int w, int h)
{
	if (!s->touch || !s->touch(s, x, y, w, h, WG_LOOK)) return 0;
	if (w <= LARGEST) return 1;
	s->touch(s, x, y, w, h, WG_MIX);
	return 0;
}

/* Of one row the runs of 1s in there[], w of them. */
static void TouchRow(const WgSurface *s, const unsigned char *there, int x, int y, int w, int how)
{
	int i = 0, from;
	while (i < w)
	{
		while (i < w && !there[i]) i++;
		from = i;
		while (i < w && there[i]) i++;
		if (i > from) s->touch(s, x + from, y, i - from, 1, how);
	}
}

/* Before a picture of cover values is drawn: each at alpha / 255, and nothing below 8 (DrawMask, Blit). */
static void TouchMask(const WgSurface *s, const unsigned char *cover, int pitch, int x, int y, int w, int h, int alpha)
{
	static unsigned char there[LARGEST];
	int i;
	if (!Watched(s, x, y, w, h)) return;
	for (; h--; y++, cover += pitch)
	{
		for (i = 0; i < w; i++) there[i] = cover[i] * alpha / 255 >= 8;
		TouchRow(s, there, x, y, w, WG_MIX);
	}
}

void WG WgBox(const WgSurface *s, int x, int y, int w, int h, WgColor c)
{
	unsigned char *row;
	if (!(c >> 24) || !Clip(s, &x, &y, &w, &h, NULL, NULL)) return;
	if (s->touch) s->touch(s, x, y, w, h, c >> 24 == 255 ? WG_COVER : WG_MIX);
	row = s->bits + y * s->pitch + x;
	if (c >> 24 == 255)
	{
		const int index = WgNearest(c >> 16 & 255, c >> 8 & 255, c & 255);
		for (; h--; row += s->pitch) memset(row, index, w);
	}
	else
	{
		const unsigned char *map = TintMap(c);
		int i;
		for (; h--; row += s->pitch)
			for (i = 0; i < w; i++) row[i] = map[row[i]];
	}
}

void WG WgFrame(const WgSurface *s, int x, int y, int w, int h, int thick, WgColor c)
{
	if (thick * 2 >= w || thick * 2 >= h) { WgBox(s, x, y, w, h, c); return; }
	WgBox(s, x, y, w, thick, c);
	WgBox(s, x, y + h - thick, w, thick, c);
	WgBox(s, x, y + thick, thick, h - 2 * thick, c);
	WgBox(s, x + w - thick, y + thick, thick, h - 2 * thick, c);
}

void WG WgLine(const WgSurface *s, int x1, int y1, int x2, int y2, WgColor c)
{
	const int dx = abs(x2 - x1), dy = -abs(y2 - y1), sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1;
	int e = dx + dy;
	if (dx > 32767 || -dy > 32767) return;
	if (!dx || !dy) { WgBox(s, min(x1, x2), min(y1, y2), dx + 1, 1 - dy, c); return; }
	for (;;)
	{
		const int twice = 2 * e;
		WgBox(s, x1, y1, 1, 1, c);
		if (x1 == x2 && y1 == y2) return;
		if (twice >= dy) { e += dy; x1 += sx; }
		if (twice <= dx) { e += dx; y1 += sy; }
	}
}

/* Row by row, each pixel once, so that a see-through one is even. */
void WG WgCircle(const WgSurface *s, int x, int y, int radius, int thick, WgColor c)
{
	const int left = s->left - s->ox, right = s->right - s->ox;     /* what is off the surface is not walked */
	const double in = thick > 0 && thick < radius ? radius - thick : -1;
	int row;
	for (row = max(y - radius, s->top - s->oy); row <= min(y + radius, s->bottom - s->oy - 1); row++)
	{
		const double up = row - y, r = radius + 0.5;
		const int half = (int)sqrt(r * r - up * up);
		const int hole = in >= 0 && fabs(up) < in + 0.5 ? (int)sqrt((in + 0.5) * (in + 0.5) - up * up) : -1;
		const int l = max(x - half, left), e = min(x + half + 1, right);
		if (hole < 0) { WgBox(s, l, row, e - l, 1, c); continue; }
		WgBox(s, l, row, min(x - hole, right) - l, 1, c);
		WgBox(s, max(x + hole + 1, left), row, e - max(x + hole + 1, left), 1, c);
	}
}

/* A picture of cover values in one colour: text. */
static void DrawMask(const WgSurface *s, const unsigned char *mask, int mw, int mh, int x, int y, WgColor c)
{
	int w = mw, h = mh, cx, cy, i;
	const int a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, solid = WgNearest(r, g, b);
	unsigned char *row;
	if (!Clip(s, &x, &y, &w, &h, &cx, &cy)) return;
	row = s->bits + y * s->pitch + x;
	mask += cy * mw + cx;
	TouchMask(s, mask, mw, x, y, w, h, a);
	for (; h--; row += s->pitch, mask += mw)
		for (i = 0; i < w; i++)
		{
			const int m = mask[i] * a / 255;
			if (m < 8) continue;
			if (m > 247) row[i] = (unsigned char)solid;
			else
			{
				const unsigned char *p = s_pal[row[i]];
				row[i] = WgNearest(p[0] + (r - p[0]) * m / 255, p[1] + (g - p[1]) * m / 255, p[2] + (b - p[2]) * m / 255);
			}
		}
}

/* ---------------------------------------------------------------------------------- sizes */

/* What one column or row of a resized picture covers of the source, in 1/256 of a source pixel. It
   reads nothing outside [lo, lo + len): the last pixel goes on there or, with wrap, the first comes
   again. */
typedef struct Span { int from, to, lo, len, wrap; } Span;

/* The way for one side, from what WgDrawImage is given. */
static int HowTo(int to, int from, int how)
{
	if (to == from) return WG_NEAREST;
	return to > from ? (how & 15 ? how & 15 : WG_SMOOTH) : how >> 4 ? how >> 4 : WG_AREA;
}

static void MakeSpans(Span *out, int n, int lo, int len, int wrap, int how)
{
	int i;
	how = HowTo(n, len, how);
	for (i = 0; i < n; i++)
	{
		const __int64 middle = (2 * i + 1) * (__int64)len;      /* of the pixel, in halves of 1/n */
		out[i].from = lo * 256 + (how == WG_NEAREST ? (int)(middle / (2 * n)) * 256
			: how == WG_SMOOTH ? (int)(middle * 128 / n) - 128 : (int)(i * (__int64)len * 256 / n));
		out[i].to = how == WG_AREA ? max(out[i].from + 1, lo * 256 + (int)((i + 1) * (__int64)len * 256 / n)) : out[i].from + 256;
		out[i].lo = lo;
		out[i].len = len;
		out[i].wrap = wrap;
	}
}

static int Source(const Span *s, int i)
{
	if (s->wrap) return s->lo + (i - s->lo + s->len) % s->len;
	return max(s->lo, min(i, s->lo + s->len - 1));
}

static Span s_columns[LARGEST], s_rows[LARGEST];

/* ---------------------------------------------------------------------------------- text */

typedef struct Font { char face[64]; int size, bold; HFONT font; const struct Fnt *fnt; int lineHeight; unsigned used; } Font;
typedef struct Run { char *text; int font, how, w, h; unsigned used; unsigned char *mask; } Run;

static Font s_fonts[48];                        /* the one drawn longest ago is replaced */
static int s_fontCount;
static Run s_runs[512];                         /* drawn strings, by hash, the oldest of 8 replaced */
static HDC s_dc;
static HBITMAP s_canvas;
static unsigned *s_canvasBits;
static int s_canvasW, s_canvasH;

/* TA's own letters, its .FNT files, as its blitter (0x4CCF60) reads them: the number of rows, 2 bytes
   about the place, the first character; the place of each letter from there on, 0 for none; there
   its width, then its bits row after row. */
typedef struct Fnt { unsigned char *data; size_t size; } Fnt;
static Fnt s_fnts[32];
static int s_fntCount;

static const unsigned char *Letter(const Fnt *f, int c)
{
	const int i = c - f->data[3];
	size_t at;
	if (i < 0 || (size_t)i * 2 + 6 > f->size) return NULL;
	at = f->data[4 + i * 2] | f->data[5 + i * 2] << 8;
	return at && at < f->size && f->data[at] && (size_t)(f->data[at] * f->data[0] + 7) / 8 < f->size - at ? f->data + at : NULL;
}

int WG WgAddFnt(const void *data, size_t size, char *face, size_t faceSize)
{
	Fnt f;
	int i, letters = 0;
	f.data = (unsigned char *)data;
	f.size = size;
	if (size < 6 || !f.data[0]) return 0;
	for (i = 0; i < 256; i++) letters += Letter(&f, i) != NULL;
	if (!letters) return 0;
	for (i = 0; i < s_fntCount && (s_fnts[i].size != size || memcmp(s_fnts[i].data, data, size)); i++) {}
	if (i == 32) return 0;
	if (i == s_fntCount)
	{
		if (!(s_fnts[i].data = (unsigned char *)malloc(size))) return 0;
		memcpy(s_fnts[i].data, data, size);
		s_fnts[i].size = size;
		s_fntCount++;
	}
	_snprintf(face, faceSize, "\1%d", i);       /* no system font is called that */
	return f.data[0];
}

static const Fnt *FntOf(const char *face)
{
	const int i = face[0] == 1 ? atoi(face + 1) : -1;
	return i >= 0 && i < s_fntCount ? &s_fnts[i] : NULL;
}

/* A line of them, size pixels high, with the room around it that RunFor's others have: 1 before, 3
   after. Letters the font lacks take no room, as in TA. */
static unsigned char *FntMask(const Fnt *f, const WCHAR *wide, int n, int size, int how, int *outW, int *outH)
{
	const int rows = f->data[0];
	char text[512];
	unsigned char *plain, *mask;
	int i, x, y, w = 0, to;
	n = WideCharToMultiByte(1252, 0, wide, n, text, sizeof text, NULL, NULL);
	for (i = 0; i < n; i++)
	{
		const unsigned char *l = Letter(f, (unsigned char)text[i]);
		if (l && w + *l > LARGEST) n = i;
		else if (l) w += *l;
	}
	to = w ? max(1, min((w * size + rows / 2) / rows, LARGEST - 4)) : 0;
	plain = (unsigned char *)calloc(max(1, w), rows);
	mask = (unsigned char *)calloc(to + 4, size);
	if (!plain || !mask) { free(plain); free(mask); return NULL; }
	for (i = 0, x = 0; i < n; i++)
	{
		const unsigned char *l = Letter(f, (unsigned char)text[i]);
		int bit;
		if (!l) continue;
		for (bit = 0; bit < *l * rows; bit++)
			if (l[1 + bit / 8] & 128 >> bit % 8) plain[bit / *l * w + x + bit % *l] = 255;
		x += *l;
	}
	MakeSpans(s_columns, to, 0, w, 0, how);
	MakeSpans(s_rows, size, 0, rows, 0, how);
	for (y = 0; y < size; y++)
		for (x = 0; x < to; x++)
		{
			const Span *sx = &s_columns[x], *sy = &s_rows[y];
			__int64 cover = 0, total = 0;
			int j;
			for (j = sy->from >> 8; j * 256 < sy->to; j++)
				for (i = sx->from >> 8; i * 256 < sx->to; i++)
				{
					const __int64 part = (__int64)(min(sx->to, i * 256 + 256) - max(sx->from, i * 256))
						* (min(sy->to, j * 256 + 256) - max(sy->from, j * 256));
					cover += part * plain[Source(sy, j) * w + Source(sx, i)];
					total += part;
				}
			mask[y * (to + 4) + 1 + x] = (unsigned char)(total ? cover / total : 0);
		}
	free(plain);
	*outW = to + 4;
	*outH = size;
	return mask;
}

static void FreeRun(Run *run)
{
	free(run->text);
	free(run->mask);
	memset(run, 0, sizeof *run);
}

static int FontFor(const WgTextStyle *style)
{
	const char *face = style->face && *style->face ? style->face : "Tahoma";
	const Fnt *fnt = FntOf(face);
	const int size = max(fnt ? 1 : 6, min(style->size, 400)), bold = !fnt && style->bold;
	int i, at;
	Font *f;
	HFONT font = NULL;
	HGDIOBJ old;
	TEXTMETRICW tm;
	for (i = 0; i < s_fontCount; i++)
		if (s_fonts[i].size == size && s_fonts[i].bold == bold && !strcmp(s_fonts[i].face, face)) { s_fonts[i].used = ++s_tick; return i; }
	if (!s_dc && !(s_dc = CreateCompatibleDC(NULL))) return -1;
	if (fnt) tm.tmHeight = size;
	else
	{
		font = CreateFontA(size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
		if (!font) return -1;
		old = SelectObject(s_dc, font);
		GetTextMetricsW(s_dc, &tm);
		SelectObject(s_dc, old);
	}
	at = s_fontCount;
	if (at < 48) s_fontCount++;
	else
	{
		for (at = 0, i = 1; i < 48; i++) if (s_fonts[i].used < s_fonts[at].used) at = i;
		for (i = 0; i < 512; i++)               /* what is drawn in it goes too */
			if (s_runs[i].text && s_runs[i].font == at)
				FreeRun(&s_runs[i]);
		if (s_fonts[at].font) DeleteObject(s_fonts[at].font);
	}
	f = &s_fonts[at];
	memset(f, 0, sizeof *f);
	f->font = font;
	f->fnt = fnt;
	f->used = ++s_tick;
	f->size = size;
	f->bold = bold;
	f->lineHeight = max(1, tm.tmHeight);
	strncpy(f->face, face, sizeof f->face - 1);
	return at;
}

static int Canvas(int w, int h)
{
	BITMAPINFO bi;
	if (w <= s_canvasW && h <= s_canvasH) return 1;
	w = max(w, s_canvasW);
	h = max(h, s_canvasH);
	if (s_canvas) { DeleteObject(s_canvas); s_canvas = NULL; s_canvasW = s_canvasH = 0; }
	memset(&bi, 0, sizeof bi);
	bi.bmiHeader.biSize = sizeof bi.bmiHeader;
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	s_canvas = CreateDIBSection(s_dc, &bi, DIB_RGB_COLORS, (void **)&s_canvasBits, NULL, 0);
	if (!s_canvas) return 0;
	s_canvasW = w;
	s_canvasH = h;
	return 1;
}

static Run *RunFor(const char *text, const WgTextStyle *style)
{
	const int font = FontFor(style);
	const int how = font >= 0 && s_fonts[font].fnt ? style->how : 0;
	const size_t len = strlen(text);
	unsigned hash = 2166136261u ^ (unsigned)font ^ (unsigned)how << 8;
	Run *run, *r;
	WCHAR wide[512];
	int n, i, x, y;
	SIZE size;
	HGDIOBJ oldFont, oldBitmap;

	if (font < 0 || !len || len > 500) return NULL;
	for (i = 0; i < (int)len; i++) hash = (hash ^ (unsigned char)text[i]) * 16777619u;
	run = r = &s_runs[(hash >> 8 ^ hash) % 64 * 8];
	for (i = 0; i < 8; i++)
	{
		if (r[i].text && r[i].font == font && r[i].how == how && !strcmp(r[i].text, text)) { r[i].used = ++s_tick; return &r[i]; }
		if (r[i].used < run->used) run = &r[i];
	}
	/* widget files are UTF-8; the game's own names are its code page */
	n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)len, wide, 512);
	if (!n) n = MultiByteToWideChar(1252, 0, text, (int)len, wide, 512);
	if (!n) return NULL;
	if (s_fonts[font].fnt)
	{
		FreeRun(run);
		run->text = _strdup(text);
		run->mask = run->text ? FntMask(s_fonts[font].fnt, wide, n, s_fonts[font].size, how, &run->w, &run->h) : NULL;
		if (!run->mask) { free(run->text); run->text = NULL; return NULL; }
		run->font = font;
		run->how = how;
		run->used = ++s_tick;
		return run;
	}
	oldFont = SelectObject(s_dc, s_fonts[font].font);
	GetTextExtentPoint32W(s_dc, wide, n, &size);
	size.cx = min(size.cx + 4, 4096);           /* a slanted last letter reaches past its advance */
	size.cy = min(size.cy, 256);
	FreeRun(run);
	if (Canvas(size.cx, size.cy))
	{
		RECT all = { 0, 0, size.cx, size.cy };
		run->text = (char *)malloc(len + 1);
		run->mask = (unsigned char *)malloc(size.cx * size.cy);
		if (run->text && run->mask)
		{
			memcpy(run->text, text, len + 1);
			oldBitmap = SelectObject(s_dc, s_canvas);
			SetTextColor(s_dc, RGB(255, 255, 255));
			SetBkColor(s_dc, RGB(0, 0, 0));
			ExtTextOutW(s_dc, 1, 0, ETO_OPAQUE, &all, wide, n, NULL);
			GdiFlush();
			for (y = 0; y < size.cy; y++)
				for (x = 0; x < size.cx; x++) run->mask[y * size.cx + x] = (unsigned char)(s_canvasBits[y * s_canvasW + x] >> 8);
			SelectObject(s_dc, oldBitmap);
			run->w = size.cx;
			run->h = size.cy;
			run->font = font;
			run->used = ++s_tick;
		}
		else FreeRun(run);
	}
	SelectObject(s_dc, oldFont);
	return run->text ? run : NULL;
}

void WG WgMeasureText(const char *text, const WgTextStyle *style, int *w, int *h)
{
	const Run *run = RunFor(text, style);
	const int font = run ? run->font : FontFor(style);
	*w = run ? run->w - 4 : 0;
	*h = font < 0 ? style->size : s_fonts[font].lineHeight;
}

void WG WgText(const WgSurface *s, const char *text, int x, int y, const WgTextStyle *style)
{
	const Run *run = RunFor(text, style);
	if (!run || !(style->color >> 24)) return;
	x -= 1;
	if (style->align == 1) x -= (run->w - 4) / 2;
	else if (style->align == 2) x -= run->w - 4;
	if (style->shadow) DrawMask(s, run->mask, run->w, run->h, x + 1, y + 1, (style->color >> 24) * 3 / 4 << 24);
	DrawMask(s, run->mask, run->w, run->h, x, y, style->color);
}

/* The family name out of a font file's name table, so CreateFont can ask for it. */
static int FamilyName(const unsigned char *d, size_t size, char *face, size_t faceSize)
{
	const size_t tables = size >= 12 ? (size_t)(d[4] << 8 | d[5]) : 0;
	size_t i, j, k;
	for (i = 0; i < tables && 12 + i * 16 + 16 <= size; i++)
	{
		const unsigned char *t = d + 12 + i * 16;
		const size_t off = (size_t)t[8] << 24 | t[9] << 16 | t[10] << 8 | t[11];
		size_t count, strings;
		if (memcmp(t, "name", 4) || off > size || size - off < 6) continue;
		count = d[off + 2] << 8 | d[off + 3];
		strings = off + (d[off + 4] << 8 | d[off + 5]);
		for (j = 0; j < count && off + 6 + j * 12 + 12 <= size; j++)
		{
			const unsigned char *n = d + off + 6 + j * 12;
			const size_t len = n[8] << 8 | n[9], at = strings + (n[10] << 8 | n[11]);
			if ((n[0] << 8 | n[1]) != 3 || (n[6] << 8 | n[7]) != 1 || at > size || size - at < len || !len) continue;
			for (k = 0; k < len / 2 && k + 1 < faceSize; k++) face[k] = d[at + k * 2] ? '?' : (char)d[at + k * 2 + 1];
			face[k] = 0;
			return 1;
		}
	}
	return 0;
}

int WG WgAddFont(const void *data, size_t size, char *face, size_t faceSize)
{
	DWORD count = 0;
	return FamilyName((const unsigned char *)data, size, face, faceSize)
		&& AddFontMemResourceEx((void *)data, (DWORD)size, NULL, &count) && count;
}

/* ---------------------------------------------------------------------------------- pictures */

struct WgImage
{
	int w, h;
	unsigned char *rgba;                        /* NULL for a picture in the game's own colours */
	unsigned char *index;
	unsigned char *cover;                       /* with index: 255 or 0 = see-through; NULL: all of it is there */
	const WgGaf *gaf;                           /* a sprite's file; index and cover are then only there while one is resized */
	WgGafFrame frame;
	struct WgImage *others;                     /* its frames after this one */
	int otherCount;
	int sw, sh, how;                            /* the size it was last drawn at, and how */
	unsigned generation;
	int solid;                                  /* no see-through pixel at that size */
	unsigned char *sIndex, *sAlpha;
};

void WG WgImageSize(const WgImage *m, int *w, int *h) { *w = m->w; *h = m->h; }
void WG WgImagePoint(const WgImage *m, int *x, int *y) { *x = m->frame.x; *y = m->frame.y; }
int WG WgImageFrames(const WgImage *m) { return m->otherCount + 1; }
WgImage *WG WgImageFrame(WgImage *m, int n) { return n > 0 && n <= m->otherCount ? &m->others[n - 1] : m; }
int WG WgImageFrameAt(const WgImage *m, double seconds, int loop)
{
	double at = max(0, seconds) * 30, all = 0;
	int i;
	for (i = 0; i <= m->otherCount; i++) all += max(1, i ? m->others[i - 1].frame.ticks : m->frame.ticks);
	if (at >= all && !loop) return -1;
	at = fmod(at, all);
	for (i = 0; i < m->otherCount; i++)
		if ((at -= max(1, i ? m->others[i - 1].frame.ticks : m->frame.ticks)) < 0) break;
	return i;
}
size_t WG WgImageMemory(const WgImage *m)
{
	return m->gaf ? (m->otherCount + 1) * sizeof *m : (size_t)m->w * m->h * (m->rgba ? 4 : 1);
}

/* Panels as they were last drawn. One picture serves many sizes, so each size is kept by itself. */
typedef struct Panel { const WgImage *image; int key[17]; unsigned generation, used; int solid; unsigned char *index, *alpha; } Panel;
static Panel s_panels[128];
static size_t s_panelMemory;

static void DropPanel(Panel *p)
{
	s_panelMemory -= p->image ? (size_t)p->key[0] * p->key[1] * 2 : 0;
	free(p->index);
	memset(p, 0, sizeof *p);
}

static void Empty(WgImage *m)
{
	int i;
	for (i = 0; i < 128; i++)
		if (s_panels[i].image == m) DropPanel(&s_panels[i]);
	free(m->rgba);
	free(m->index);
	free(m->sIndex);
	free(m->sAlpha);
}

void WG WgImageFree(WgImage *m)
{
	int i;
	if (!m) return;
	for (i = 0; i < m->otherCount; i++) Empty(&m->others[i]);
	free(m->others);
	Empty(m);
	free(m);
}

WgImage *WG WgImageFromGaf(const WgGaf *gaf, const char *name, const char **why)
{
	WgGafFrame *frames;
	const int n = WgGafFrames(gaf, name, &frames, why);
	WgImage *m = n ? (WgImage *)calloc(1, sizeof *m) : NULL;
	int i;
	if (m && n > 1 && (m->others = (WgImage *)calloc(n - 1, sizeof *m)) != NULL) m->otherCount = n - 1;
	for (i = 0; m && i <= m->otherCount; i++)
	{
		WgImage *to = WgImageFrame(m, i);
		to->gaf = gaf;
		to->frame = frames[i];
		to->w = frames[i].w;
		to->h = frames[i].h;
	}
	free(frames);
	return m;
}

WgImage *WG WgImageFromPng(const void *data, size_t size, const char **why)
{
	WgImage *m = (WgImage *)calloc(1, sizeof *m);
	if (m) m->rgba = WgDecodePng((const unsigned char *)data, size, &m->w, &m->h, why);
	if (m && m->rgba) return m;
	free(m);
	return NULL;
}

WgImage *WG WgImageFromPcx(const void *data, size_t size, int gamePalette, const char **why)
{
	const unsigned char *d = (const unsigned char *)data, *at = d + 128, *end = d + size, *pal;
	WgImage *m;
	int w, h, pitch, x, y;
	if (why) *why = "not a 256-colour PCX file";
	if (size < 128 + 769 || d[0] != 10 || d[3] != 8 || d[65] != 1) return NULL;
	w = (d[8] | d[9] << 8) - (d[4] | d[5] << 8) + 1;
	h = (d[10] | d[11] << 8) - (d[6] | d[7] << 8) + 1;
	pitch = d[66] | d[67] << 8;
	pal = end - 768;
	if (w < 1 || h < 1 || w > 4096 || h > 4096 || pitch < w || pal[-1] != 12) return NULL;
	end = pal - 1;
	m = (WgImage *)calloc(1, sizeof *m);
	if (!m || !(m->index = (unsigned char *)calloc(w, h))) { free(m); return NULL; }
	m->w = w;
	m->h = h;
	for (y = 0; y < h; y++)
		for (x = 0; x < pitch;)
		{
			int run = 1, v;
			if (at >= end) { y = h; break; }
			v = *at++;
			if (v >= 0xC0)
			{
				run = v & 63;
				if (at >= end) { y = h; break; }
				v = *at++;
			}
			for (; run-- && x < pitch; x++)
				if (x < w) m->index[y * w + x] = (unsigned char)v;
		}
	if (!gamePalette)
	{
		unsigned char *rgba = (unsigned char *)malloc((size_t)w * h * 4);
		if (!rgba) { WgImageFree(m); return NULL; }
		for (x = 0; x < w * h; x++)
		{
			memcpy(rgba + x * 4, pal + m->index[x] * 3, 3);
			rgba[x * 4 + 3] = 255;
		}
		free(m->index);
		m->index = NULL;
		m->rgba = rgba;
	}
	return m;
}

static void Sample(const WgImage *m, const unsigned char *live, int pitch, const Span *sx, const Span *sy, int out[4])
{
	double r = 0, g = 0, b = 0, a = 0, total = 0;
	int x, y;
	for (y = sy->from >> 8; y * 256 < sy->to; y++)
	{
		const int wy = min(sy->to, y * 256 + 256) - max(sy->from, y * 256), row = Source(sy, y);
		if (wy <= 0) continue;
		for (x = sx->from >> 8; x * 256 < sx->to; x++)
		{
			const int wx = min(sx->to, x * 256 + 256) - max(sx->from, x * 256), column = Source(sx, x);
			const unsigned char *p;
			double w, pa;
			if (wx <= 0) continue;
			w = (double)wx * wy;
			if (live) { p = s_pal[live[row * pitch + column]]; pa = 255; }
			else if (m->rgba) { p = m->rgba + (row * m->w + column) * 4; pa = p[3]; }
			else { p = s_pal[m->index[row * m->w + column]]; pa = m->cover ? m->cover[row * m->w + column] : 255; }
			r += p[0] * pa * w;
			g += p[1] * pa * w;
			b += p[2] * pa * w;
			a += pa * w;
			total += w;
		}
	}
	out[0] = a > 0 ? (int)(r / a + 0.5) : 0;
	out[1] = a > 0 ? (int)(g / a + 0.5) : 0;
	out[2] = a > 0 ? (int)(b / a + 0.5) : 0;
	out[3] = total > 0 ? (int)(a / total + 0.5) : 0;
}

static int Single(const Span *s) { return !(s->from & 255) && s->to - s->from == 256; }

/* The whole of a picture through its columns and rows. Returns whether nothing in it is see-through. */
static int SampleAll(const WgImage *m, const Span *columns, int w, const Span *rows, int h, unsigned char *index, unsigned char *alpha)
{
	int x, y, solid = 1, c[4];
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++)
		{
			if (m->index && Single(&columns[x]) && Single(&rows[y]))
			{   /* the game's own colour as it is */
				const int at = Source(&rows[y], rows[y].from >> 8) * m->w + Source(&columns[x], columns[x].from >> 8);
				*index++ = m->index[at];
				c[3] = m->cover ? m->cover[at] : 255;
			}
			else
			{
				Sample(m, NULL, 0, &columns[x], &rows[y], c);
				*index++ = WgNearest(c[0], c[1], c[2]);
			}
			*alpha++ = (unsigned char)c[3];
			if (c[3] < 248) solid = 0;
		}
	return solid;
}

static int Resize(WgImage *m, int w, int h, int how)
{
	if (m->sIndex && m->sw == w && m->sh == h && m->how == how && (m->generation == s_generation)) return 1;
	free(m->sIndex);
	free(m->sAlpha);
	m->sIndex = (unsigned char *)malloc((size_t)w * h);
	m->sAlpha = (unsigned char *)malloc((size_t)w * h);
	if (!m->sIndex || !m->sAlpha)
	{
		free(m->sIndex);
		free(m->sAlpha);
		m->sIndex = m->sAlpha = NULL;
		return 0;
	}
	m->sw = w;
	m->sh = h;
	m->how = how;
	m->generation = s_generation;
	MakeSpans(s_columns, w, 0, m->w, 0, how);
	MakeSpans(s_rows, h, 0, m->h, 0, how);
	m->solid = SampleAll(m, s_columns, w, s_rows, h, m->sIndex, m->sAlpha);
	return 1;
}

static void Blit(const WgSurface *s, const unsigned char *src, const unsigned char *a, int pitch, int solid, int x, int y, int w, int h, int alpha)
{
	unsigned char *row = s->bits + y * s->pitch + x;
	int i;
	if (solid && s->touch) s->touch(s, x, y, w, h, alpha > 247 ? WG_COVER : WG_MIX);
	else TouchMask(s, a, pitch, x, y, w, h, alpha);
	if (solid && alpha >= 255)
	{
		for (; h--; row += s->pitch, src += pitch) memcpy(row, src, w);
		return;
	}
	for (; h--; row += s->pitch, src += pitch, a += pitch)
		for (i = 0; i < w; i++)
		{
			const int m1 = (solid ? 255 : a[i]) * alpha / 255;
			if (m1 < 8) continue;
			if (m1 > 247) row[i] = src[i];
			else
			{
				const unsigned char *p = s_pal[row[i]], *q = s_pal[src[i]];
				row[i] = WgNearest(p[0] + (q[0] - p[0]) * m1 / 255, p[1] + (q[1] - p[1]) * m1 / 255, p[2] + (q[2] - p[2]) * m1 / 255);
			}
		}
}

/* A sprite straight from its file, without smoothing or a copy: at its own size, if that is asked
   for, or if nothing is and it is so large that a copy of each frame would cost more than it shows.
   0: it has to go the other way. */
static int DrawInPlace(const WgSurface *s, const WgImage *m, const int *part, int x, int y, int w, int h, int alpha, int how)
{
	const int all[4] = { 0, 0, m->w, m->h };
	const int dw = w, dh = h;
	const unsigned char *from;
	int clear, cx, cy, i, j, watched;
	if (!part) part = all;
	if (w < 1 || h < 1) return 1;
	if ((HowTo(w, part[2], how) != WG_NEAREST || HowTo(h, part[3], how) != WG_NEAREST) && (how || (size_t)w * h <= 1u << 20)) return 0;
	if (!(from = WgGafRaw(m->gaf, &m->frame, &clear))) return 0;
	if (part[0] < 0 || part[1] < 0 || part[2] < 1 || part[3] < 1 || part[0] > m->w - part[2] || part[1] > m->h - part[3]) return 1;
	if (!Clip(s, &x, &y, &w, &h, &cx, &cy)) return 1;
	watched = Watched(s, x, y, w, h);
	for (j = 0; j < h; j++)
	{
		const unsigned char *row = from + (size_t)(part[1] + (int)((2 * (cy + j) + 1) * (__int64)part[3] / (2 * dh))) * m->w + part[0];
		unsigned char *to = s->bits + (y + j) * s->pitch + x;
		const __int64 step = (((__int64)part[2] << 32) + dw - 1) / dw;  /* rounded up, so that it picks what MakeSpans does */
		__int64 at = cx * step + step / 2;
		if (watched)
		{
			static unsigned char there[LARGEST];
			for (i = 0; i < w; i++) there[i] = row[(at + i * step) >> 32] != clear;
			TouchRow(s, there, x, y + j, w, alpha >= 248 ? WG_COVER : WG_MIX);
		}
		for (i = 0; i < w; i++, at += step)
		{
			const int c = row[at >> 32];
			if (c == clear) continue;
			if (alpha >= 248) to[i] = (unsigned char)c;
			else
			{
				const unsigned char *p = s_pal[to[i]], *q = s_pal[c];
				to[i] = WgNearest(p[0] + (q[0] - p[0]) * alpha / 255, p[1] + (q[1] - p[1]) * alpha / 255, p[2] + (q[2] - p[2]) * alpha / 255);
			}
		}
	}
	return 1;
}

void WG WgDrawImage(const WgSurface *s, WgImage *m, const int *part, int x, int y, int w, int h, int alpha, int how)
{
	static const short none[4];
	const int dw = w, dh = h;
	int cx, cy;
	if (alpha < 8 || (m->gaf && DrawInPlace(s, m, part, x, y, w, h, alpha, how))) return;
	/* those share one store with a limit: an animation can have a hundred large frames */
	if (part || m->gaf) { WgDrawPanel(s, m, part, x, y, w, h, none, 1, 0, alpha, how); return; }
	if (dw < 1 || dh < 1 || dw > LARGEST || dh > LARGEST || !Clip(s, &x, &y, &w, &h, &cx, &cy) || !Resize(m, dw, dh, how)) return;
	Blit(s, m->sIndex + cy * dw + cx, m->sAlpha + cy * dw + cx, dw, m->solid, x, y, w, h, alpha);
}

static void PanelSpans(Span *out, int n, int start, int source, int first, int last, int dFirst, int dLast, int period, int how)
{
	const int middle = n - dFirst - dLast, len = source - first - last;
	int i;
	MakeSpans(out, dFirst, start, first, 0, how);
	MakeSpans(out + n - dLast, dLast, start + source - last, last, 0, how);
	out += dFirst;
	first += start;
	if (!period) { MakeSpans(out, middle, first, len, 0, how); return; }
	period = min(period, LARGEST);
	if (period <= middle) MakeSpans(out, period, first, len, 1, how);
	else
	{   /* less than one tile fits */
		static Span whole[LARGEST];
		MakeSpans(whole, period, first, len, 1, how);
		memcpy(out, whole, middle * sizeof *out);
	}
	for (i = period; i < middle; i++) out[i] = out[i - period];
}

static const Panel *PanelFor(WgImage *m, const int key[17])
{
	const size_t pixels = (size_t)key[0] * key[1];
	Panel *p = NULL;
	int i;
	for (i = 0; i < 128; i++)
		if (s_panels[i].image == m && s_panels[i].generation == s_generation && !memcmp(s_panels[i].key, key, sizeof s_panels[i].key))
		{
			s_panels[i].used = ++s_tick;
			return &s_panels[i];
		}
	for (;;)
	{   /* a free place, and no more than 48 MB of them: the oldest go */
		Panel *oldest = NULL;
		for (i = 0, p = NULL; i < 128; i++)
			if (!s_panels[i].image) p = &s_panels[i];
			else if (!oldest || s_panels[i].used < oldest->used) oldest = &s_panels[i];
		if (p && (!oldest || s_panelMemory + pixels * 2 <= 48u << 20)) break;
		DropPanel(oldest);
	}
	p->index = (unsigned char *)malloc(pixels * 2);
	if (!p->index) return NULL;
	if (m->gaf)
	{
		m->index = (unsigned char *)malloc((size_t)m->w * m->h * 2);
		if (!m->index || !WgGafPixels(m->gaf, &m->frame, m->index))
		{
			free(m->index);
			free(p->index);
			m->index = p->index = NULL;
			return NULL;
		}
		m->cover = m->index + (size_t)m->w * m->h;
	}
	p->alpha = p->index + pixels;
	p->image = m;
	memcpy(p->key, key, sizeof p->key);
	p->generation = s_generation;
	p->used = ++s_tick;
	s_panelMemory += pixels * 2;
	PanelSpans(s_columns, key[0], key[12], key[14], key[2], key[4], key[6], key[8], key[10], key[16]);
	PanelSpans(s_rows, key[1], key[13], key[15], key[3], key[5], key[7], key[9], key[11], key[16]);
	p->solid = SampleAll(m, s_columns, key[0], s_rows, key[1], p->index, p->alpha);
	if (m->gaf)
	{
		free(m->index);
		m->index = m->cover = NULL;
	}
	return p;
}

void WG WgDrawPanel(const WgSurface *s, WgImage *m, const int *part, int x, int y, int w, int h, const short border[4], double scale, int tile, int alpha, int how)
{
	const int all[4] = { 0, 0, m->w, m->h };
	int key[17], i, cx, cy;                     /* size, borders in the picture, borders on the screen, a tile's size, the part, how */
	const Panel *p;
	if (!part) part = all;
	if (w < 1 || h < 1 || w > LARGEST || h > LARGEST) return;
	if (part[0] < 0 || part[1] < 0 || part[2] < 1 || part[3] < 1 || part[0] > m->w - part[2] || part[1] > m->h - part[3]) return;
	if (border[0] < 0 || border[1] < 0 || border[2] < 0 || border[3] < 0
		|| border[0] + border[2] >= part[2] || border[1] + border[3] >= part[3]) return;
	key[0] = w;
	key[1] = h;
	memcpy(key + 12, part, sizeof all);
	key[16] = how;
	for (i = 0; i < 4; i++)
	{
		key[2 + i] = border[i];
		key[6 + i] = border[i] ? max(1, (int)(min(border[i] * scale, LARGEST) + 0.5)) : 0;
	}
	for (i = 0; i < 2; i++)
	{   /* too small for both borders: they share it */
		const int both = key[6 + i] + key[8 + i];
		if (both > key[i]) { key[6 + i] = key[6 + i] * key[i] / both; key[8 + i] = key[i] - key[6 + i]; }
	}
	key[10] = tile ? max(1, (int)(min((part[2] - border[0] - border[2]) * scale, LARGEST) + 0.5)) : 0;
	key[11] = tile ? max(1, (int)(min((part[3] - border[1] - border[3]) * scale, LARGEST) + 0.5)) : 0;
	if (!Clip(s, &x, &y, &w, &h, &cx, &cy) || !(p = PanelFor(m, key))) return;
	Blit(s, p->index + cy * key[0] + cx, p->alpha + cy * key[0] + cx, key[0], p->solid, x, y, w, h, alpha);
}

void WG WgDrawPixels(const WgSurface *s, const unsigned char *pixels, int pitch, int sw, int sh, int x, int y, int w, int h)
{
	const int dw = w, dh = h;
	int cx, cy, i, j;
	if (sw < 1 || sh < 1 || !Clip(s, &x, &y, &w, &h, &cx, &cy)) return;
	if (s->touch) s->touch(s, x, y, w, h, WG_COVER);
	for (j = 0; j < h; j++)
	{
		const unsigned char *from = pixels + (2 * (cy + j) + 1) * sh / (2 * dh) * pitch;
		unsigned char *to = s->bits + (y + j) * s->pitch + x;
		if (dw == sw) memcpy(to, from + cx, w);
		else for (i = 0; i < w; i++) to[i] = from[(2 * (cx + i) + 1) * sw / (2 * dw)];
	}
}

struct WgScaled { unsigned char *source, *out; int sw, sh, w, h, how; unsigned generation; };

WgScaled *WG WgScaledNew(void) { return (WgScaled *)calloc(1, sizeof(WgScaled)); }
void WG WgScaledFree(WgScaled *k)
{
	if (!k) return;
	free(k->source);
	free(k->out);
	free(k);
}

void WG WgDrawPixelsSmooth(const WgSurface *s, WgScaled *k, const unsigned char *pixels, int pitch, int sw, int sh, int x, int y, int w, int h, int how)
{
	WgImage shape;
	int i, j, full, c[4];
	if (!k || w < 1 || h < 1 || w > 2048 || h > 2048 || sw < 1 || sh < 1 || (HowTo(w, sw, how) == WG_NEAREST && HowTo(h, sh, how) == WG_NEAREST))
	{
		WgDrawPixels(s, pixels, pitch, sw, sh, x, y, w, h);
		return;
	}
	full = !k->out || k->sw != sw || k->sh != sh || k->w != w || k->h != h || k->how != how || k->generation != s_generation;
	if (full)
	{
		free(k->source);
		free(k->out);
		k->source = (unsigned char *)malloc((size_t)sw * sh);
		k->out = (unsigned char *)malloc((size_t)w * h);
		if (!k->source || !k->out) { free(k->source); free(k->out); memset(k, 0, sizeof *k); return; }
		k->sw = sw; k->sh = sh; k->w = w; k->h = h; k->how = how;
		k->generation = s_generation;
	}
	memset(&shape, 0, sizeof shape);
	shape.w = sw;
	shape.h = sh;
	/* only around the source pixels that changed: on a radar that is a few dots a frame */
	{
		short left[2048], right[2048];         /* of each row out, the columns to do again */
		int any = full;
		for (j = 0; j < h; j++) left[j] = full ? 0 : (short)w, right[j] = full ? (short)(w - 1) : -1;
		for (j = 0; j < sh; j++)
		{
			const unsigned char *from = pixels + j * pitch;
			unsigned char *was = k->source + j * sw;
			int a = 0, b = sw - 1, row;
			if (!full)
			{
				while (a < sw && was[a] == from[a]) a++;
				if (a == sw) continue;
				while (was[b] == from[b]) b--;
			}
			memcpy(was + a, from + a, b - a + 1);
			if (full) continue;
			any = 1;
			a = max(0, (a - 1) * w / sw - 1);
			b = min(w - 1, (b + 2) * w / sw + 1);
			for (row = max(0, (j - 1) * h / sh - 1); row <= min(h - 1, (j + 2) * h / sh + 1); row++)
			{
				if (a < left[row]) left[row] = (short)a;
				if (b > right[row]) right[row] = (short)b;
			}
		}
		if (any)
		{
			MakeSpans(s_columns, w, 0, sw, 0, how);
			MakeSpans(s_rows, h, 0, sh, 0, how);
		}
		for (j = 0; j < h && any; j++)
			for (i = left[j]; i <= right[j]; i++)
			{
				Sample(&shape, k->source, sw, &s_columns[i], &s_rows[j], c);
				k->out[j * w + i] = WgNearest(c[0], c[1], c[2]);
			}
	}
	WgDrawPixels(s, k->out, w, w, h, x, y, w, h);
}

void WG WgDrawShutdown(void)
{
	int i;
	for (i = 0; i < 512; i++) FreeRun(&s_runs[i]);
	for (i = 0; i < s_fontCount; i++) if (s_fonts[i].font) DeleteObject(s_fonts[i].font);
	s_fontCount = 0;
	for (i = 0; i < s_fntCount; i++) free(s_fnts[i].data);
	s_fntCount = 0;
	if (s_canvas) DeleteObject(s_canvas);
	s_canvas = NULL;
	s_canvasW = s_canvasH = 0;
	if (s_dc) DeleteDC(s_dc);
	s_dc = NULL;
}

#endif
