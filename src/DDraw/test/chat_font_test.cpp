// Offline test of ChatFont.cpp: the real module source, real GDI, a real
// RCDATA resource linked into this executable. Built and run by
// chat_font_test.py in seven variants (CHAT_FONT_TEST_MODE):
//   0 installed:  Haettenschweiler installed on this machine is used and the
//                 bundled font is never registered (skipped where it is not
//                 installed)
//   5 preferred:  the same rule with an installed face every Windows has
//                 (Verdana) in its place, so it is checked on any machine
//   1 bundled:    preferred face installed nowhere -> the bundled ESCFONT
//   6 renamed:    the bundled TTF with its family renamed to a name installed
//                 nowhere, so success proves the resource ->
//                 AddFontMemResourceEx -> CreateFont path on any machine
//   2 substitute: bundled face name the resource does not provide -> GDI
//                 would substitute; ChatFont must refuse
//   3 missing:    no resource linked -> ChatFont must refuse
//   4 corrupt:    resource that is not a font -> registration fails -> refuse
// CHAT_FONT_TEST_EXPECT is the face the variant must draw in, and
// CHAT_FONT_TEST_ORIGIN the word its log line must give for it.
// No game, no DirectDraw: blind to the engine's chat draw, palette and
// cnc-ddraw. Those need a live run.
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include "../tamem.h"
#include "../ChatFont.h"

#ifndef CHAT_FONT_TEST_MODE
#error CHAT_FONT_TEST_MODE must be defined
#endif
#ifndef CHATFONT_FACE
#define CHATFONT_FACE "Haettenschweiler"
#endif
#ifndef CHAT_FONT_TEST_EXPECT
#define CHAT_FONT_TEST_EXPECT CHATFONT_FACE
#endif
#ifndef CHAT_FONT_TEST_ORIGIN
#define CHAT_FONT_TEST_ORIGIN "installed"
#endif
#ifndef CHATFONT_BUNDLED_FACE_FOR_TEST
#define CHATFONT_BUNDLED_FACE_FOR_TEST "ESCFONT"   // the bundled TTF's real family
#endif

HINSTANCE HInstance;   // ChatFont.cpp's extern (the DLL's own module in production)

static std::vector<std::string> g_log;
void ChatFont::Log(const char* line) { g_log.push_back(line); }

static int g_fail = 0, g_checks = 0;
#define CHECK(cond, ...) do { ++g_checks; if (!(cond)) { ++g_fail; \
	std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// ---------------------------------------------------------------------------
// An 8bpp surface with guard bytes all around, and an OFFSCREEN over it.
struct Surface
{
	int w, h, pitch, guard;
	std::vector<unsigned char> mem;
	OFFSCREEN off;
	Surface(int w_, int h_, int extraPitch = 0, int guard_ = 64)
		: w(w_), h(h_), pitch(w_ + extraPitch), guard(guard_),
		  mem((size_t)(h_ + 2 * guard_) * (w_ + extraPitch) + 2 * guard_, 0xAA)
	{
		std::memset(&off, 0, sizeof(off));
		off.Width = w; off.Height = h; off.lPitch = pitch;
		off.lpSurface = &mem[(size_t)guard * pitch + guard];
		off.ScreenRect.left = 0; off.ScreenRect.top = 0;
		off.ScreenRect.right = w; off.ScreenRect.bottom = h;
		Clear();
	}
	unsigned char* px(int x, int y) { return (unsigned char*)off.lpSurface + (size_t)y * pitch + x; }
	void Clear()
	{
		std::fill(mem.begin(), mem.end(), (unsigned char)0xAA);       // guard
		for (int y = 0; y < h; ++y) std::memset(px(0, y), 0, w);      // visible area
	}
	// Bytes outside the visible w x h area that are not 0xAA (written by mistake).
	int StrayWrites()
	{
		int n = 0;
		unsigned char* vis0 = (unsigned char*)off.lpSurface;
		for (size_t i = 0; i < mem.size(); ++i)
		{
			const long rel = (long)((unsigned char*)&mem[i] - vis0);
			const bool inside = rel >= 0 && rel / pitch < h && rel % pitch < w;
			if (!inside && mem[i] != 0xAA) ++n;
		}
		return n;
	}
	std::vector<std::pair<int, int>> Ink(unsigned char color)
	{
		std::vector<std::pair<int, int>> v;
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
				if (*px(x, y) == color) v.push_back({ x, y });
		return v;
	}
};

static std::vector<std::pair<int, int>> Normalise(std::vector<std::pair<int, int>> v)
{
	if (v.empty()) return v;
	int mx = v[0].first, my = v[0].second;
	for (auto& p : v) { mx = std::min(mx, p.first); my = std::min(my, p.second); }
	for (auto& p : v) { p.first -= mx; p.second -= my; }
	std::sort(v.begin(), v.end());
	return v;
}

// The font ChatFont must use at a size: exactly CreateFont(h) of the face.
// (Its cell can be 1-2 px under h: GDI uses whole-pixel em sizes.) FW_THIN
// picks the face's own weight and never a synthetic bold, so a ChatFont that
// asked GDI to embolden the face fails the pixel comparisons.
static HFONT SpecFont(HDC, int h)
{
	return CreateFontA(h, 0, 0, 0, FW_THIN, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, CHAT_FONT_TEST_EXPECT);
}

// Reference: GDI drawing the text itself with the spec font, into a canvas wide
// enough that no ink can be cut, origin far from every edge.
static std::vector<std::pair<int, int>> ReferenceInk(int pixelHeight, const char* text)
{
	const int n = (int)std::strlen(text);
	const int W = pixelHeight * (2 * n + 6) + 64, H = pixelHeight * 3 + 32;
	const int ox = pixelHeight * 2 + 16, oy = pixelHeight + 8;
	HDC dc = CreateCompatibleDC(NULL);
	BITMAPINFO bmi = {};
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = W; bmi.bmiHeader.biHeight = -H;
	bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
	void* bits = nullptr;
	HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
	HBITMAP oldBmp = (HBITMAP)SelectObject(dc, dib);
	HFONT f = SpecFont(dc, pixelHeight);
	HFONT oldF = (HFONT)SelectObject(dc, f);
	RECT r = { 0, 0, W, H };
	SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, RGB(0, 0, 0)); SetBkMode(dc, OPAQUE);
	ExtTextOutA(dc, ox, oy, ETO_OPAQUE, &r, text, n, NULL);
	GdiFlush();
	std::vector<std::pair<int, int>> v;
	const unsigned* p = (const unsigned*)bits;
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
			if ((p[y * W + x] & 0xFFFFFF) > 0x7F7F7F) v.push_back({ x, y });
	SelectObject(dc, oldF); DeleteObject(f);
	SelectObject(dc, oldBmp); DeleteObject(dib); DeleteDC(dc);
	return v;
}

static std::vector<std::pair<int, int>> ReferenceInk(int pixelHeight, unsigned char ch)
{
	const char t[2] = { (char)ch, 0 };
	return ReferenceInk(pixelHeight, t);
}

// Bytes the face has no glyph for: GDI draws its missing-glyph box for them,
// differently for different requested weights, so they are listed, not
// compared pixel for pixel.
static bool GlyphMissing(unsigned char c)
{
	HDC dc = CreateCompatibleDC(NULL);
	HFONT f = SpecFont(dc, 15);
	HFONT o = (HFONT)SelectObject(dc, f);
	char ch = (char)c; WORD gi = 0;
	const bool missing = GetGlyphIndicesA(dc, &ch, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS) == 1 && gi == 0xFFFF;
	SelectObject(dc, o); DeleteObject(f); DeleteDC(dc);
	return missing;
}

static int CellOfSpec(int h)
{
	HDC dc = CreateCompatibleDC(NULL);
	HFONT f = SpecFont(dc, h);
	HFONT o = (HFONT)SelectObject(dc, f);
	TEXTMETRICA t; GetTextMetricsA(dc, &t);
	SelectObject(dc, o); DeleteObject(f); DeleteDC(dc);
	return t.tmHeight;
}

static int LeftmostInk(Surface& s, unsigned char color)
{
	int m = s.w;
	for (auto& p : s.Ink(color)) m = std::min(m, p.first);
	return m;
}

static int RightmostInk(Surface& s, unsigned char color)
{
	int m = -1;
	for (auto& p : s.Ink(color)) m = std::max(m, p.first);
	return m;
}

static int TopmostInk(Surface& s, unsigned char color)
{
	int m = s.h;
	for (auto& p : s.Ink(color)) m = std::min(m, p.second);
	return m;
}

static int BottommostInk(Surface& s, unsigned char color)
{
	int m = -1;
	for (auto& p : s.Ink(color)) m = std::max(m, p.second);
	return m;
}

static bool FaceInstalled(const char* face)
{
	HDC dc = CreateCompatibleDC(NULL);
	HFONT f = CreateFontA(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, face);
	HFONT o = (HFONT)SelectObject(dc, f);
	char got[LF_FACESIZE] = "";
	GetTextFaceA(dc, LF_FACESIZE, got);
	SelectObject(dc, o); DeleteObject(f); DeleteDC(dc);
	return _stricmp(got, face) == 0;
}

static bool StartsWith(const char* s, const std::string& p) { return std::strncmp(s, p.c_str(), p.size()) == 0; }

// ---------------------------------------------------------------------------
static void TestRefusal(const char* expectInStatus)
{
	CHECK(!ChatFont::Ensure(15), "Ensure(15) must fail in this variant");
	CHECK(std::strstr(ChatFont::Status(), expectInStatus) != nullptr,
		"status '%s' lacks '%s'", ChatFont::Status(), expectInStatus);
	CHECK(ChatFont::CellHeight() == 0, "no atlas expected, CellHeight=%d", ChatFont::CellHeight());
	CHECK(ChatFont::Measure("abc") == 0, "Measure must be 0 without an atlas");
	Surface s(64, 32);
	ChatFont::DrawString((_OFFSCREEN*)&s.off, "abc", 4, 4, 7);
	CHECK(s.Ink(7).empty() && s.StrayWrites() == 0, "DrawString must draw nothing without an atlas");
	CHECK(!ChatFont::Ensure(16), "a second size must fail too");
	CHECK(g_log.size() == 2, "one log line per failed build expected, got %u", (unsigned)g_log.size());
	for (auto& l : g_log) std::printf("  log: [ChatFont] %s\n", l.c_str());
}

static void TestWorking()
{
	// --- every size the ini allows
	std::vector<int> failed, cellMismatch;
	for (int h = 1; h <= 128; ++h)
	{
		if (!ChatFont::Ensure(h)) { failed.push_back(h); continue; }
		if (ChatFont::CellHeight() != CellOfSpec(h)) cellMismatch.push_back(h);
	}
	std::printf("  sizes 1..128: %u failed, %u with cell height != spec\n",
		(unsigned)failed.size(), (unsigned)cellMismatch.size());
	for (int h : failed) std::printf("    Ensure(%d) failed: %s\n", h, ChatFont::Status());
	for (int h : cellMismatch) { ChatFont::Ensure(h); std::printf("    Ensure(%d): cell %d\n", h, ChatFont::CellHeight()); }
	CHECK(failed.empty(), "every size 1..128 must build");
	CHECK(cellMismatch.empty(), "cell height must follow the spec font");
	{
		std::string notExact;
		for (int h = 1; h <= 128; ++h)
			if (CellOfSpec(h) != h) { char b[24]; std::snprintf(b, sizeof b, " %d->%d", h, CellOfSpec(h)); notExact += b; }
		std::printf("  sizes whose cell cannot be exactly h:%s\n", notExact.empty() ? " none" : notExact.c_str());
	}
	CHECK(!ChatFont::Ensure(0) && !ChatFont::Ensure(129), "0 and 129 must be refused");

	// --- status and log
	ChatFont::Ensure(15);
	const std::string want = std::string(CHAT_FONT_TEST_EXPECT) + " at 15 px (" CHAT_FONT_TEST_ORIGIN;
	CHECK(StartsWith(ChatFont::Status(), want), "status '%s' must start with '%s'", ChatFont::Status(), want.c_str());
	std::printf("  status: %s\n", ChatFont::Status());
	CHECK(g_log.size() == 16, "log must be capped at 16 lines, got %u", (unsigned)g_log.size());
	const size_t before = g_log.size();
	ChatFont::Ensure(15);
	CHECK(g_log.size() == before, "a cached Ensure must not log");

	// --- atlas build cost (reported only; native timing on this machine)
	{
		LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f);
		std::string t;
		for (int h : { 14, 16, 48, 128 })
		{
			ChatFont::Ensure(h == 14 ? 15 : 14);   // force a rebuild
			QueryPerformanceCounter(&a); ChatFont::Ensure(h); QueryPerformanceCounter(&b);
			char buf[40]; std::snprintf(buf, sizeof buf, " %d px %.1f ms", h, 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart);
			t += buf;
		}
		std::printf("  atlas build time (one-off per size):%s\n", t.c_str());
	}

	// --- GDI handle leak over many rebuilds
	const DWORD g0 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
	for (int i = 0; i < 200; ++i) ChatFont::Ensure(14 + (i & 1));
	const DWORD g1 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
	CHECK(g1 == g0, "GDI objects %lu -> %lu over 200 rebuilds", (unsigned long)g0, (unsigned long)g1);

	// --- glyph fidelity: drawn ink == GDI reference ink, for every byte
	//     0x21..0xFF the face has a glyph for
	const int sizes[] = { 8, 10, 12, 14, 15, 16, 18, 20, 24, 32, 48, 64, 96, 128 };
	int totalLost = 0, glyphsCut = 0, shapeDiff = 0, outsideLine = 0, compared = 0;
	std::string cutList;
	for (int h : sizes)
	{
		ChatFont::Ensure(h);
		Surface s(h * 6 + 64, h * 3 + 32);
		for (int c = 0x21; c <= 0xFF; ++c)
		{
			if (GlyphMissing((unsigned char)c))
				continue;
			++compared;
			s.Clear();
			const char str[2] = { (char)c, 0 };
			ChatFont::DrawString((_OFFSCREEN*)&s.off, str, h * 2 + 16, h + 8, 7);
			for (auto& q : s.Ink(7))
				if (q.second < h + 8 || q.second >= h + 8 - ChatFont::InkTop() + ChatFont::CellHeight())
					++outsideLine;
			auto drawn = Normalise(s.Ink(7));
			auto ref = Normalise(ReferenceInk(h, (unsigned char)c));
			const int lost = (int)ref.size() - (int)drawn.size();
			if (lost != 0)
			{
				++glyphsCut; totalLost += lost;
				if (cutList.size() < 600)
				{
					char b[48]; std::snprintf(b, sizeof b, " %d:0x%02X(%+d)", h, c, -lost); cutList += b;
				}
			}
			else if (drawn != ref)
				++shapeDiff;
		}
	}
	std::printf("  glyph fidelity over %u sizes, %d glyphs: %d lose ink (%d px), %d same count but different shape\n",
		(unsigned)(sizeof sizes / sizeof sizes[0]), compared, glyphsCut, totalLost, shapeDiff);
	if (glyphsCut) std::printf("    size:byte(px):%s\n", cutList.c_str());
	CHECK(glyphsCut == 0, "glyphs must not lose ink against the GDI reference");
	CHECK(outsideLine == 0, "%d ink pixels outside the line (rows y .. y-InkTop+cell): would overlap the next chat line", outsideLine);
	CHECK(shapeDiff == 0, "drawn glyph shapes must equal the GDI reference");

	// --- cp1252 bytes the face has no glyph for: report what is drawn
	{
		ChatFont::Ensure(15);
		HDC dc = CreateCompatibleDC(NULL);
		HFONT f = CreateFontA(15, 0, 0, 0, FW_THIN, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, CHAT_FONT_TEST_EXPECT);
		HFONT o = (HFONT)SelectObject(dc, f);
		std::string missing;
		bool unexpectedMissing = false;
		for (int c = 0x20; c <= 0xFF; ++c)
		{
			char ch = (char)c; WORD gi = 0;
			if (GetGlyphIndicesA(dc, &ch, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS) == 1 && gi == 0xFFFF)
			{
				const char str[2] = { (char)c, 0 };
				Surface s(64, 48);
				ChatFont::DrawString((_OFFSCREEN*)&s.off, str, 20, 10, 7);
				char b[64]; std::snprintf(b, sizeof b, " 0x%02X(adv %d, ink %u px)", c, ChatFont::Measure(str), (unsigned)s.Ink(7).size());
				missing += b;
				// only DEL and the five bytes cp1252 leaves undefined may lack a glyph
				if (c != 0x7F && c != 0x81 && c != 0x8D && c != 0x8F && c != 0x90 && c != 0x9D)
					unexpectedMissing = true;
			}
		}
		SelectObject(dc, o); DeleteObject(f); DeleteDC(dc);
		std::printf("  bytes 0x20..0xFF with no glyph in the face:%s\n", missing.empty() ? " none" : missing.c_str());
		CHECK(!unexpectedMissing, "a defined cp1252 byte has no glyph in the face");
	}

	// --- whole strings: DrawString's composition equals GDI drawing the string
	{
		const char* texts[] = { "Player1: gg wp, Arm vs Core!", "jjj fifty-five \xCE\xCF\xEE\xEF" " Wolf {[(|)]}",
			"The quick brown fox jumps over the lazy dog 0123456789", "@#$%&*+=?~^_" };
		int bad = 0;
		for (int h : { 10, 12, 14, 15, 16, 20, 24, 32 })
		{
			ChatFont::Ensure(h);
			for (const char* t : texts)
			{
				Surface s(h * (2 * (int)std::strlen(t) + 6) + 64, h * 3 + 32);
				ChatFont::DrawString((_OFFSCREEN*)&s.off, t, h * 2 + 16, h + 8, 7);
				auto drawn = Normalise(s.Ink(7));
				auto ref = Normalise(ReferenceInk(h, t));
				if (drawn != ref)
				{
					++bad;
					std::printf("    size %d \"%s\": drawn %u px, GDI %u px\n", h, t, (unsigned)drawn.size(), (unsigned)ref.size());
				}
			}
		}
		CHECK(bad == 0, "%d strings differ from GDI's own rendering", bad);
	}

	// --- (x,y) is where the first inked glyph's ink starts; leading spaces
	//     advance the pen first, as in the engine's own draw
	{
		ChatFont::Ensure(15);
		const int space = ChatFont::Measure(" ");
		CHECK(space > 0, "a space must advance, Measure(\" \")=%d", space);
		Surface a(200, 60), b(200, 60);
		ChatFont::DrawString((_OFFSCREEN*)&a.off, "Arm", 40, 10, 7);
		ChatFont::DrawString((_OFFSCREEN*)&b.off, "  Arm", 40, 10, 7);
		CHECK(LeftmostInk(a, 7) == 40, "ink of \"Arm\" starts at x=%d, expected 40", LeftmostInk(a, 7));
		CHECK(LeftmostInk(b, 7) == 40 + 2 * space, "ink of \"  Arm\" starts at x=%d, expected %d (two spaces in)",
			LeftmostInk(b, 7), 40 + 2 * space);
		Surface j(200, 60);
		ChatFont::DrawString((_OFFSCREEN*)&j.off, "jab", 40, 10, 7);
		CHECK(LeftmostInk(j, 7) == 40, "ink of \"jab\" starts at x=%d, expected 40 (hook left of the pen)", LeftmostInk(j, 7));
	}

	// --- Measure ends where DrawString's pen ends: the backdrop box is sized
	//     with Measure, so whatever comes before the last glyph (spaces, a
	//     glyph with a bearing, control bytes) must not change the gap between
	//     the text's last ink and x + Measure.
	{
		const char* prefixes[] = { "", " ", "   ", "j", "o", "(", "T", "W", "\x01 j", "  oj" };
		int bad = 0, bearings = 0;
		for (int h : { 12, 15, 16, 24, 32 })
		{
			ChatFont::Ensure(h);
			Surface ref(h * 20 + 200, h * 3 + 32);
			ChatFont::DrawString((_OFFSCREEN*)&ref.off, "Arm", 40, h, 7);
			const int gap0 = 40 + ChatFont::Measure("Arm") - (RightmostInk(ref, 7) + 1);
			for (const char* pre : prefixes)
			{
				const std::string t = std::string(pre) + "Arm";
				Surface s(h * 20 + 200, h * 3 + 32);
				ChatFont::DrawString((_OFFSCREEN*)&s.off, t.c_str(), 40, h, 7);
				const int gap = 40 + ChatFont::Measure(t.c_str()) - (RightmostInk(s, 7) + 1);
				if (gap != gap0)
				{
					++bad;
					std::printf("    size %d \"%s\": box ends %d px past the last ink, \"Arm\" alone %d\n", h, t.c_str(), gap, gap0);
				}
				// a prefix whose first ink sits off the pen makes this check bite on the bearing
				Surface p(h * 20 + 200, h * 3 + 32);
				ChatFont::DrawString((_OFFSCREEN*)&p.off, pre, 40, h, 7);
				if (*pre && !p.Ink(7).empty() && ChatFont::Measure(pre) != RightmostInk(p, 7) + 1 - 40)
					++bearings;
			}
		}
		CHECK(bad == 0, "%d strings: Measure does not end where DrawString's pen ends", bad);
		CHECK(bearings > 0, "no prefix exercised a side bearing: the check above proves less than it says");
	}

	// --- crisp placement: drawing at y + 1 - AsciiInkOffset() puts the top of
	//     the ASCII ink on row y + 1, at every size
	{
		std::string ascii;
		for (int c = 0x21; c <= 0x7E; ++c) ascii += (char)c;
		int bad = 0;
		std::string offs;
		for (int h = 8; h <= 48; ++h)
		{
			ChatFont::Ensure(h);
			Surface s(h * 120 + 200, h * 4 + 32);
			const int y = h + 8;
			ChatFont::DrawString((_OFFSCREEN*)&s.off, ascii.c_str(), 20, y + 1 - ChatFont::AsciiInkOffset(), 7);
			if (TopmostInk(s, 7) != y + 1) { ++bad; std::printf("    size %d: ASCII ink top at y%+d\n", h, TopmostInk(s, 7) - y); }
			if (h >= 14 && h <= 18) { char b[24]; std::snprintf(b, sizeof b, " %d:%d", h, ChatFont::AsciiInkOffset()); offs += b; }
		}
		std::printf("  AsciiInkOffset per size:%s\n", offs.c_str());
		CHECK(bad == 0, "%d sizes: the ASCII ink does not start where AsciiInkOffset says", bad);
	}

	// --- letter heights per size, from drawn ink (reported: which size matches
	//     the game's hattfont12, whose H body is 10 rows and a body 8 rows)
	{
		std::string t;
		for (int h = 12; h <= 20; ++h)
		{
			ChatFont::Ensure(h);
			int rows[2];
			for (int k = 0; k < 2; ++k)
			{
				Surface s(80, 80);
				ChatFont::DrawString((_OFFSCREEN*)&s.off, k ? "a" : "H", 10, 10, 7);
				int lo = 1000, hi = -1;
				for (auto& q : s.Ink(7)) { lo = std::min(lo, q.second); hi = std::max(hi, q.second); }
				rows[k] = hi - lo + 1;
			}
			char b[48]; std::snprintf(b, sizeof b, " %d:H%d/a%d", h, rows[0], rows[1]); t += b;
		}
		std::printf("  letter rows per ChatFontSize:%s\n", t.c_str());
	}

	// --- Measure: control bytes skipped
	ChatFont::Ensure(15);
	const char* text = "Player1: gg wp, Arm vs Core! 0123456789";
	CHECK(ChatFont::Measure("\x01\x1F" "ab") == ChatFont::Measure("ab"), "control bytes must not advance");
	CHECK(ChatFont::Measure("") == 0 && ChatFont::Measure(nullptr) == 0, "empty/null measure 0");
	std::printf("  Measure(\"%s\") at 15 px = %d px\n", text, ChatFont::Measure(text));

	// --- clipping: no write outside the visible surface, wherever the text lands
	for (int h : { 15, 48 })
	{
		ChatFont::Ensure(h);
		Surface s(64, 32, 40);    // pitch 104 > width 64: columns 64..103 are off-screen
		int stray = 0, maxStray = 0;
		for (int y = -2 * h; y <= 32 + h; y += 3)
			for (int x = -200; x <= 80; x += 7)
			{
				s.Clear();
				ChatFont::DrawString((_OFFSCREEN*)&s.off, "W@Mgj|_^~ Arm Core", x, y, 7);
				stray = s.StrayWrites();
				maxStray = std::max(maxStray, stray);
			}
		CHECK(maxStray == 0, "size %d: %d bytes written outside the surface", h, maxStray);
	}
	// ScreenRect.right past the pitch must not wrap ink into the next row
	{
		ChatFont::Ensure(15);
		Surface a(64, 40), b(64, 40);
		b.off.ScreenRect.right = 64 + 50;   // claims more columns than a row holds
		ChatFont::DrawString((_OFFSCREEN*)&a.off, "WWWWWW", 40, 8, 7);
		ChatFont::DrawString((_OFFSCREEN*)&b.off, "WWWWWW", 40, 8, 7);
		CHECK(a.Ink(7) == b.Ink(7), "ink wrapped into the next row when ScreenRect.right > lPitch");
	}
	ChatFont::DrawString(nullptr, "x", 0, 0, 7);   // must not crash
}

// Crisp mode as ChatBackdrop draws it: the engine's 14 px pitch, the font
// built at 16 (CRISP_EXTRA_PX), ASCII ink placed one row under the line top
// (CRISP_ASCII_TOP). Every ASCII glyph must stay inside its line's black box
// (rows -1..14, PAD_Y = 1); accented capitals are reported.
static void TestCrisp()
{
	const int pitch = 14, extra = 2, asciiTop = 1;
	CHECK(ChatFont::Ensure(pitch + extra), "crisp size must build");
	int lo = 1000, hi = -1000, alo = 1000, ahi = -1000;
	for (int c = 0x21; c <= 0xFF; ++c)
	{
		const char str[2] = { (char)c, 0 };
		Surface s(120, 120);
		const int y = 40;
		ChatFont::DrawString((_OFFSCREEN*)&s.off, str, 30, y + asciiTop - ChatFont::AsciiInkOffset(), 7);
		if (s.Ink(7).empty()) continue;
		const int t = TopmostInk(s, 7) - y, b = BottommostInk(s, 7) - y;
		lo = std::min(lo, t); hi = std::max(hi, b);
		if (c <= 0x7E) { alo = std::min(alo, t); ahi = std::max(ahi, b); }
	}
	std::printf("  crisp (16 px on a 14 px pitch): ASCII ink rows %d..%d, all bytes %d..%d, box rows -1..%d\n",
		alo, ahi, lo, hi, pitch);
	CHECK(alo >= -1 && ahi <= pitch, "ASCII ink rows %d..%d leave the black box -1..%d", alo, ahi, pitch);
#if CHAT_FONT_TEST_MODE == 0
	// The build tested in game drew Haettenschweiler 16 px at y - 2; placing
	// it by its ASCII ink must give the same rows.
	CHECK(ChatFont::AsciiInkOffset() == 3, "Haettenschweiler 16 px AsciiInkOffset %d, expected 3 (drawn at y-2 as tested)",
		ChatFont::AsciiInkOffset());
#endif
}

int main()
{
	HInstance = GetModuleHandleA(NULL);
#if CHAT_FONT_TEST_MODE == 2 || CHAT_FONT_TEST_MODE == 3 || CHAT_FONT_TEST_MODE == 4
	std::printf("chat_font_test mode %d: preferred '%s', must fall back to the native font\n", CHAT_FONT_TEST_MODE, CHATFONT_FACE);
#else
	std::printf("chat_font_test mode %d: preferred '%s', expect '%s' (%s)\n", CHAT_FONT_TEST_MODE,
		CHATFONT_FACE, CHAT_FONT_TEST_EXPECT, CHAT_FONT_TEST_ORIGIN);
#endif
#if CHAT_FONT_TEST_MODE == 0
	if (!FaceInstalled(CHATFONT_FACE))
	{
		std::printf("SKIP: '%s' is not installed on this machine\n", CHATFONT_FACE);
		return 0;
	}
#endif
#if CHAT_FONT_TEST_MODE == 0 || CHAT_FONT_TEST_MODE == 5
	// The bundled face must not be registered when the installed one is used.
	const bool bundledBefore = FaceInstalled(CHATFONT_BUNDLED_FACE_FOR_TEST);
	if (bundledBefore)
		std::printf("  note: '%s' is installed here, so 'never registered' cannot be checked\n", CHATFONT_BUNDLED_FACE_FOR_TEST);
#endif
#if CHAT_FONT_TEST_MODE == 1 || CHAT_FONT_TEST_MODE == 6
	// The face must not be available before ChatFont registers it, or this
	// variant does not prove the resource path.
	if (FaceInstalled(CHAT_FONT_TEST_EXPECT))
	{
	#if CHAT_FONT_TEST_MODE == 6
		CHECK(false, "'%s' is installed: the test proves nothing", CHAT_FONT_TEST_EXPECT);
	#else
		std::printf("  note: '%s' is installed here; the renamed variant proves the resource path\n", CHAT_FONT_TEST_EXPECT);
	#endif
	}
#endif
#if CHAT_FONT_TEST_MODE == 0 || CHAT_FONT_TEST_MODE == 1 || CHAT_FONT_TEST_MODE == 5 || CHAT_FONT_TEST_MODE == 6
	TestWorking();
	#if CHAT_FONT_TEST_MODE != 5
	TestCrisp();
	#endif
#endif
#if CHAT_FONT_TEST_MODE == 0 || CHAT_FONT_TEST_MODE == 5
	if (!bundledBefore)
		CHECK(!FaceInstalled(CHATFONT_BUNDLED_FACE_FOR_TEST), "the bundled '%s' was registered although '%s' is installed",
			CHATFONT_BUNDLED_FACE_FOR_TEST, CHATFONT_FACE);
#endif
#if CHAT_FONT_TEST_MODE == 0 || CHAT_FONT_TEST_MODE == 1 || CHAT_FONT_TEST_MODE == 5 || CHAT_FONT_TEST_MODE == 6
#elif CHAT_FONT_TEST_MODE == 2
	TestRefusal("GDI gave face");
#elif CHAT_FONT_TEST_MODE == 3
	TestRefusal("missing");
#elif CHAT_FONT_TEST_MODE == 4
	TestRefusal("AddFontMemResourceEx rejected");
#endif
	std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
	return g_fail ? 1 : 0;
}
