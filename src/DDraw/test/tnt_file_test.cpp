// Offline test of TntFile.h: what Check() passes, LoadMap and the megamap can read.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined tnt_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 tnt_file_test.cpp
//   ./t --maps FILE...     each is a real map: passed, and not a byte of it changed
//
// LoadMap() below makes the engine's accesses, in its order and with its 32-bit arithmetic
// (0x483610 and what it calls), each tested against the block it belongs in. It spells out the
// offsets and the formulas rather than using TntFile.h's, on purpose: the two are meant to be
// independent readings of the same file format, so that a mistake in either one shows up as a
// disagreement. Do not "tidy" it by sharing the header's constants -- that would make the fuzzing
// compare Check() with itself. The fuzzing runs it on
// every file Check() passes. The control runs it on the files Check() refuses, unchecked, and so
// shows the model sees the engine's faults.

#include "../TntFile.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

using namespace TntFile;
typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static void Put32(Bytes& f, std::size_t at, std::uint32_t v) { std::memcpy(&f[at], &v, 4); }

struct Shape { std::uint32_t version, w, h, tiles, names, picW, picH; bool flag; };

static Bytes Make(const Shape& s)
{
	const bool v2 = s.version == kVersion2;
	const std::uint32_t cells = s.w * s.h, cell = v2 ? 4 : 8;
	const std::uint32_t entries = (s.w / 2) * (s.h / 2);
	std::uint32_t at = kHeader;
	const std::uint32_t map = at;   at += entries * 2;
	const std::uint32_t attr = at;  at += cells * cell;
	const std::uint32_t tiles = at; at += s.tiles * kTileBytes;
	const std::uint32_t names = at; at += s.names * kNameRecord;
	const std::uint32_t pic = at;   at += 8 + s.picW * s.picH;
	Bytes f(at, 0);
	Put32(f, 0, s.version); Put32(f, kOffWidth, s.w); Put32(f, kOffHeight, s.h);
	Put32(f, kOffTileMap, map); Put32(f, kOffCells, attr); Put32(f, kOffTiles, tiles);
	Put32(f, kOffTileCount, s.tiles); Put32(f, kOffNameCount, s.names); Put32(f, kOffNames, names);
	Put32(f, 0x24, 30);
	Put32(f, OffPicture(v2), pic); Put32(f, OffFlags(v2), s.flag ? 1 : 0);
	Put32(f, pic, s.picW); Put32(f, pic + 4, s.picH);
	for (std::uint32_t i = 0; i < entries; ++i) Write16(&f[map + i * 2], i % s.tiles);
	for (std::uint32_t i = 0; i < cells; ++i)
	{
		std::uint8_t* c = &f[attr + i * cell];
		c[0] = static_cast<std::uint8_t>(i);
		const bool some = s.names && i % 7 == 0;
		if (v2) Write16(c + 1, some ? i % s.names : (i % 11 == 0 ? 0xFFFC : 0xFFFF));
		else c[2] = static_cast<std::uint8_t>(some ? i % s.names : 0xFF);
	}
	for (std::uint32_t i = 0; i < s.names; ++i)
		std::snprintf(reinterpret_cast<char*>(&f[names + i * kNameRecord + 4]), 32, "Feature%u", i);
	return f;
}

// The first access that leaves its block, or null.
static const char* LoadMap(const Bytes& f)
{
	const std::uint32_t size = static_cast<std::uint32_t>(f.size());
	const auto in = [&](std::uint64_t at, std::uint64_t n) { return at + n <= size; };
	if (!in(0, 0x40)) return "header";
	const std::uint32_t version = Read32(&f[0]);
	if (version != kVersion1 && version != kVersion2) return "version";   // a box and exit(1) in the engine
	const bool v2 = version == kVersion2;
	const std::int32_t w = static_cast<std::int32_t>(Read32(&f[4])), h = static_cast<std::int32_t>(Read32(&f[8]));
	const std::int32_t pxW = static_cast<std::int32_t>(static_cast<std::uint32_t>(w) << 4);
	const std::int32_t pxH = static_cast<std::int32_t>(static_cast<std::uint32_t>(h) << 4);

	// The picture: 0x4B8DA0's block, 0x4B7F90's copy by 16-bit sizes, 0x4B95A0's shrink.
	const std::uint32_t exX = static_cast<std::uint32_t>(pxW) - 0x20, exY = static_cast<std::uint32_t>(pxH) - 0x80;
	const std::int32_t ex = static_cast<std::int32_t>(exX), ey = static_cast<std::int32_t>(exY);
	if (ex <= 0 || ey <= 0) return "scroll extent";
	const std::int64_t rw = ex >= ey ? 126 : static_cast<std::int64_t>(ex) * 126 / ey;
	const std::int64_t rh = ex >= ey ? static_cast<std::int64_t>(ey) * 126 / ex : 126;
	if (rw < 1 || rh < 1) return "radar size";   // TADR's CMapRect, not the engine: see TntFile.h
	if (Read32(&f[v2 ? 0x2C : 0x3C]) & 1)
	{
		const std::uint32_t at = Read32(&f[v2 ? 0x28 : 0x38]);
		if (!in(at, 8)) return "picture header";
		const std::uint32_t pw = Read32(&f[at]), ph = Read32(&f[at + 4]);
		const std::uint32_t block = pw * ph;
		const std::uint64_t copied = static_cast<std::uint64_t>(pw & 0xFFFF) * (ph & 0xFFFF);
		if (copied > block) return "picture block";
		if (!in(at + 8ull, copied)) return "picture pixels";
		if (static_cast<std::uint64_t>(2 * rh - 1) * (pw & 0xFFFF) + 2 * rw > block) return "picture shrink";
	}

	// The tile map and the grid.
	const std::uint32_t mapBytes = static_cast<std::uint32_t>((pxH / 32) * static_cast<std::int64_t>(pxW / 32)) * 2;
	if (!in(Read32(&f[0x0C]), mapBytes)) return "tile map";
	const std::uint32_t cells = static_cast<std::uint32_t>(w) * static_cast<std::uint32_t>(h);
	if (static_cast<std::int32_t>(cells) <= 0) return "cells";
	if (static_cast<std::uint64_t>(cells) * 13 > 0xFFFFFFFFull) return "grid block";
	if (static_cast<std::uint64_t>(static_cast<std::uint32_t>(w)) * static_cast<std::uint32_t>(h) != cells) return "cell count";

	// The names, 0x421F20 and 0x4224B0: "Record "%s" missing from feature files" in 256 bytes.
	const std::int32_t names = static_cast<std::int32_t>(Read32(&f[0x1C]));
	for (std::int32_t i = 0; i < names; ++i)
	{
		const std::uint64_t at = Read32(&f[0x20]) + i * 132ull + 4;
		std::uint32_t n = 0;
		for (;; ++n)
		{
			if (!in(at + n, 1)) return "name";
			if (!f[at + n]) break;
		}
		if (n + 37 > 256) return "name on the stack";
	}

	// The cells, and the definition each spawn indexes (0x423CCF).
	const std::uint32_t cellBytes = v2 ? 4 : 8, attr = Read32(&f[0x10]);
	if (!in(attr, static_cast<std::uint64_t>(cells) * cellBytes)) return "cell map";
	for (std::uint32_t i = 0; i < cells; ++i)
	{
		const std::uint8_t* c = &f[attr + i * cellBytes];
		const std::uint32_t feature = v2 ? Read16(c + 1) : c[2];
		if (feature < (v2 ? 0xFFFBu : 0xFCu) && feature >= static_cast<std::uint32_t>(names < 0 ? 0 : names))
			return "feature";
	}

	// The border mask, 0x4833B0: the columns from the top, then from the bottom.
	for (std::int32_t x = 0; x < w; ++x)
	{
		for (std::int32_t y = 0;; ++y)
		{
			if (y >= h) return "border mask, top";
			if (y * 16 - f[attr + (static_cast<std::uint64_t>(y) * w + x) * cellBytes] / 2 >= 0) break;
		}
		for (std::int32_t y = h - 1;; --y)
		{
			if (y < 0) return "border mask, bottom";
			if (y * 16 - f[attr + (static_cast<std::uint64_t>(y) * w + x) * cellBytes] / 2 <= ey) break;
			if (y < 1) return "border mask, row above";
		}
	}

	// The spatial hash, 0x482C20: signed 16.16.
	for (const std::int32_t px : { pxW, pxH })
		if (px >= 0x8000 || (static_cast<std::int64_t>(px) << 16) + 0x7FFFFF > 0x7FFFFFFF) return "spatial hash";

	// The tile set, and every reader of the tile map: the terrain pass and the megamap.
	const std::uint32_t tiles = Read32(&f[0x18]);
	if (static_cast<std::uint64_t>(tiles) * 1024 > 0xFFFFFFFFull - 8) return "tile block";
	if (!in(Read32(&f[0x14]), tiles * 1024ull)) return "tiles";
	for (std::uint32_t i = 0; i < mapBytes / 2; ++i)
		if (Read16(&f[Read32(&f[0x0C]) + i * 2]) >= tiles) return "tile";
	return nullptr;
}

// The menu's picture: 0x4295B0 reads it, and 0x4665D0 scales it into a box of bw by bh inside the
// block it was read into. The first access outside the file, the block or the copy, or null.
static const char* Preview(const Bytes& f, std::int32_t bw, std::int32_t bh)
{
	const std::uint64_t size = f.size();
	if (size < 0x40) return "header";
	if (!(f[0x2C] & 1)) return nullptr;                       // no picture, and nothing is scaled
	const std::uint32_t at = Read32(&f[0x28]);
	if (at + 8ull > size) return "picture header";
	const std::uint32_t w = Read32(&f[at]), h = Read32(&f[at + 4]);
	const std::uint32_t block = w * h;                        // 0x4B8DB0
	if (block > 0xFFFFFFFFu - 0x18) return "picture block";
	if (at + 8ull + block > size) return "picture pixels";
	const std::int32_t w16 = w & 0xFFFF, h16 = h & 0xFFFF;    // the frame's own extent
	if (static_cast<std::uint64_t>(w16) * h16 > block) return "picture copy";
	if (static_cast<std::uint64_t>(bw) * bh > block) return "box";   // 0x4C6890 clears it
	const std::int32_t x = static_cast<std::int32_t>((Read32(&f[4]) << 4) - 0x20);
	const std::int32_t y = static_cast<std::int32_t>((Read32(&f[8]) << 4) - 0x80);
	const std::int32_t by = x >= y ? x : y;
	if (by == 0) return "divide";                             // 0x466619, 0x46665D
	const auto scaled = [&](std::int32_t a, std::int32_t b)
		{ return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b)) / static_cast<std::int64_t>(by); };
	const std::int64_t srcW = x >= y ? w16 : scaled(x, w16), srcH = x >= y ? scaled(y, h16) : h16;
	const std::int64_t dstW = x >= y ? bw : scaled(x, bw), dstH = x >= y ? scaled(y, bh) : bh;
	if (srcW < 1 || srcH < 1 || srcW > w16 || srcH > h16) return "scaled from outside the copy";
	if (dstW < 0 || dstH < 0 || dstW > bw || dstH > bh) return "scaled outside the box";
	return nullptr;
}

// What TntGuard's LoadPreview() does with PreviewFits(): is a picture shown?
static bool Shown(const Bytes& f, int bw, int bh)
{
	if (f.size() < kHeader || !(f[kOffFlagsV2] & 1)) return false;
	const std::uint32_t at = Read32(&f[kOffPictureV2]);
	return at + 8ull <= f.size() && PreviewFits(f.data(), &f[at], static_cast<std::uint32_t>(f.size()), bw, bh);
}

// The checksum 0x4373A0, of a packed file: the seek takes any place, and the read is what is left.
static const char* Checksum(const Bytes& f)
{
	const std::uint32_t size = static_cast<std::uint32_t>(f.size());
	if (size < 0x40) return "header";
	if (Read32(&f[0]) != 0x2000) return nullptr;              // 0, and nothing more is read
	const std::int32_t cells = static_cast<std::int32_t>(Read32(&f[4]) * Read32(&f[8]) * 4);
	const std::int32_t names = static_cast<std::int32_t>(Read32(&f[0x1C]) * 132);
	if (cells < 0 || cells > 0x40000000) return "memory";     // more than the game has: it stops itself (0x49E700)
	const auto past = [&](std::uint32_t at) { return static_cast<std::int32_t>(size - at) < 0; };
	if (past(Read32(&f[0x10]))) return "cells";
	if (names > 0 && past(Read32(&f[0x20]))) return "names";
	return nullptr;
}
static bool Summed(const Bytes& f)
{
	return f.size() >= kHeader && (Read32(&f[0]) != kVersion2
		|| ChecksumFits(f.data(), static_cast<std::uint32_t>(f.size())));
}

// Check() over a whole file, and the model's verdict on one.
static Result Run(Bytes& f) { return Check(f.data(), static_cast<std::uint32_t>(f.size())); }

static void ExpectFault(const Bytes& f, const char* want, const char* what)
{
	const char* const got = LoadMap(f);
	const bool ok = want ? (got && !std::strcmp(got, want)) : got == nullptr;
	CHECK(ok, "%s: the engine faults on %s, not %s", what, got ? got : "nothing", want ? want : "nothing");
}

// A cell naming a feature the file does not carry: the engine indexes its definition table with it,
// and Check() refuses rather than mending, so the file must come back untouched.
static void ExpectStrayRefused(const Shape& s, std::uint32_t cell, std::uint32_t value, const char* what)
{
	Bytes f = Make(s);
	const std::uint32_t attr = Read32(&f[kOffCells]);
	if (s.version == kVersion2) Write16(&f[attr + cell * 4 + 1], value);
	else f[attr + cell * 8 + 2] = static_cast<std::uint8_t>(value);
	const Bytes before = f;
	ExpectFault(f, "feature", what);
	const Result r = Run(f);
	CHECK(r.refused, "%s: refused = no", what);
	CHECK(f == before, "%s: the refused file was changed", what);
}

static const Shape kShapes[] = {
	{ kVersion2, 64, 64, 9, 5, 252, 252, true },  { kVersion2, 32, 64, 1, 0, 252, 256, true },
	{ kVersion2, 80, 34, 300, 3, 0, 0, false },   { kVersion1, 64, 48, 9, 5, 252, 252, true },
	{ kVersion1, 32, 32, 2, 0, 0, 0, false },     { kVersion2, 2040, 32, 4, 2, 252, 252, true },
	{ kVersion2, 32, 2040, 4, 2, 4, 252, true },  { kVersion2, 16, 16, 2, 1, 252, 252, true },
	{ kVersion2, 65, 33, 9, 5, 252, 252, true },  // odd: two cells to a tile, each axis rounded down
	{ kVersion2, 4, 10, 2, 1, 252, 252, true },   // the floor of both axes
	{ kVersion1, 5, 11, 2, 1, 252, 252, true },   // and odd, just above it
	{ kVersion2, 16, 1772, 1, 0, 252, 252, true },   // as long as they go: the radar's short side is 1
	{ kVersion2, 2040, 25, 1, 0, 252, 252, true },
	{ kVersion2, 32, 32, 2, 5000, 252, 252, true },  // more names than any real map
};

static void TestWhole()
{
	for (const Shape& s : kShapes)
	{
		Bytes f = Make(s);
		const Bytes before = f;
		CHECK(!LoadMap(f), "the model faults on a whole map: %s", LoadMap(f));
		const Result r = Run(f);
		CHECK(!r.refused, "a whole map refused: %s", r.refused);
		CHECK(!r.Mended() && f == before, "a whole map changed");
	}
}

// One value written in a whole file. `fault`: what the engine does with it unchecked.
struct Edit { const char* name; std::uint32_t at, value; const char* fault; bool refused; };

static void TestEdits()
{
	static const Edit edits[] = {
		{ "unknown version", 0x00, 0x3000, "version", true },
		{ "width wraps the grid", 0x04, 0x4000001, nullptr, true },
		{ "width 0", 0x04, 0, nullptr, true },        { "negative width", 0x04, 0xFFFFFFC0, nullptr, true },
		{ "odd width", 0x04, 63, nullptr, false },    { "9 rows", 0x08, 9, nullptr, true },
		{ "8 rows", 0x08, 8, "scroll extent", true },  { "10 rows", 0x08, 10, nullptr, false },
		{ "3 wide", 0x04, 3, nullptr, true },         { "4 wide", 0x04, 4, nullptr, false },
		{ "2040 wide, cells outside", 0x04, 2040, nullptr, true },
		{ "2041 wide", 0x04, 2041, nullptr, true },
		{ "2048 wide", 0x04, 2048, nullptr, true },
		{ "tile map outside", 0x0C, 0x7FFFFFFF, "tile map", true },
		{ "tile map wraps", 0x0C, 0xFFFFFF00, "tile map", true },
		{ "cells outside", 0x10, 0xFFFFFFFC, "cell map", true },
		{ "tiles outside", 0x14, 0x10000000, "tiles", true },
		{ "no tiles", 0x18, 0, "tile", true },        { "tiles wrap", 0x18, 0x400000, "tile block", true },
		{ "names outside", 0x20, 0x20000000, "name", true },
		{ "names wrap", 0x1C, 0x1F07C1F, "name", true },
		// Overlapping parts: refused where one needs mending, left alone where none does.
		{ "tile map over the header", 0x0C, 0, "tile", true },
		{ "names over the cells", 0x20, 0x40 + 64 * 64 / 4 * 2, nullptr, false },
		{ "picture outside", 0x28, 0xFFFFFFF0, "picture header", false },
	};
	for (const Edit& e : edits)
	{
		Bytes f = Make(kShapes[0]);
		Put32(f, e.at, e.value);
		if (e.fault)
			ExpectFault(f, e.fault, e.name);
		const Result r = Run(f);
		CHECK((r.refused != nullptr) == e.refused, "%s: refused = %s", e.name, r.refused ? r.refused : "no");
		if (!r.refused)
			ExpectFault(f, nullptr, e.name);
	}
	const std::uint32_t slivers[][2] = { { 16, 1773 }, { 2040, 24 }, { 4, 2040 }, { 2040, 10 } };
	for (const auto& d : slivers)
	{
		Bytes f = Make({ kVersion2, d[0], d[1], 1, 0, 252, 252, true });
		ExpectFault(f, "radar size", "a sliver map");
		CHECK(Run(f).refused, "a sliver map, %u x %u, not refused", d[0], d[1]);
	}
	{   // a refusal for overlap leaves the file as it was, and a clean overlap is not touched
		Bytes f = Make(kShapes[0]);
		Put32(f, kOffNames, Read32(&f[kOffCells]));
		const Bytes clean = f;
		CHECK(!Run(f).refused && f == clean, "a clean overlap refused or changed");
		Write16(&f[Read32(&f[kOffTileMap])], kShapes[0].tiles);
		const Bytes before = f;
		ExpectFault(f, "tile", "an overlap that needs mending");
		CHECK(Run(f).refused && f == before, "an overlap that needs mending was mended");
	}
}

static void TestMends()
{
	const Shape& s = kShapes[0];
	// Make() wrote the layout into the header; read it back rather than working it out again.
	const Bytes ref = Make(s);
	const std::uint32_t map = Read32(&ref[kOffTileMap]), attr = Read32(&ref[kOffCells]);
	const std::uint32_t names = Read32(&ref[kOffNames]), pic = Read32(&ref[kOffPictureV2]);
	const auto run = [](Bytes& f, const char* fault, const char* what)
	{
		ExpectFault(f, fault, what);
		const Result r = Run(f);
		CHECK(!r.refused, "%s: refused: %s", what, r.refused);
		ExpectFault(f, nullptr, what);
		return r;
	};
	{
		Bytes f = Make(s);
		Write16(&f[map + 6], s.tiles);
		CHECK(run(f, "tile", "a tile past the set").tiles == 1 && Read16(&f[map + 6]) == 0, "tile not mended");
	}
	ExpectStrayRefused(s, 1, s.names, "a feature one past the names");
	ExpectStrayRefused(s, 1, FirstMarker(true) - 1, "a feature just under the marker");
	ExpectStrayRefused(kShapes[3], 1, kShapes[3].names, "version 1: a byte feature past the names");
	{   // the markers above the spawn threshold are not features, and are left alone
		Bytes f = Make(s);
		Write16(&f[attr + 4 + 1], 0xFFFD); Write16(&f[attr + 8 + 1], 0xFFFC);
		const Result r = Run(f);
		CHECK(!r.refused && Read16(&f[attr + 5]) == 0xFFFD, "a marker refused or changed");
		ExpectFault(f, nullptr, "a marker");
	}
	{
		Bytes f = Make(s);
		std::memset(&f[names], 'A', s.names * kNameRecord);
		const Result r = run(f, "name on the stack", "a name with no terminator");
		CHECK(r.names == s.names && !f[names + kNameRecord - 1], "name not mended");
	}
	// Small, and large enough only by a product that wraps: 65537 * 65535 is 0xFFFFFFFF.
	const std::uint32_t sizes[][2] = { { 100, 100 }, { 251, 252 }, { 0x10001, 0xFFFF }, { 0x1FFFF, 0x8001 }, { 0, 0 } };
	for (const auto& d : sizes)
	{
		Bytes f = Make(s);
		Put32(f, pic, d[0]); Put32(f, pic + 4, d[1]);
		const Result r = Run(f);
		CHECK(!r.refused && r.picture && !(f[kOffFlagsV2] & 1), "picture %u x %u not dropped", d[0], d[1]);
		ExpectFault(f, nullptr, "a dropped picture");
	}
}

static void TestShort()
{
	const Bytes whole = Make(kShapes[0]);
	for (std::size_t n = 0; n < whole.size(); n += n < 0x80 ? 1 : 997)
	{
		Bytes f(whole.begin(), whole.begin() + n);
		f.shrink_to_fit();
		const Result r = Run(f);
		CHECK(r.refused || !LoadMap(f), "cut to %u: %s", static_cast<unsigned>(n), LoadMap(f));
	}
}

static void TestReplaces()
{
	Bytes f = Make(kShapes[0]);
	const std::uint32_t n = static_cast<std::uint32_t>(f.size());
	CHECK(Replaces(f.data(), n, 64, 64) && !Replaces(f.data(), n, 64, 66) && !Replaces(f.data(), n, -64, 64), "Replaces by size");
	CHECK(Replaces(f.data(), n, 64, 48) && Replaces(f.data(), n, 33, 40), "a larger file is not a replacement");
	{   // the picture is judged by the loaded map's radar: 200 x 64 needs 252 x 70, 64 x 64 needs 252 x 226
		Bytes small = Make({ kVersion2, 200, 64, 9, 5, 252, 70, true });
		const std::uint32_t size = static_cast<std::uint32_t>(small.size());
		CHECK(!Run(small).Mended(), "the wide map's own picture does not fit it");
		CHECK(Replaces(small.data(), size, 200, 64) && !Replaces(small.data(), size, 64, 64),
			"the picture is not judged by the loaded map");
	}
	{   // an odd map: SwapTNT copies width * height / 2 of tile map, wider than the engine's
		// 2 * (w/2) * (h/2), so a file that only covers the engine's is not a replacement
		const Shape odd = { kVersion2, 65, 33, 9, 5, 252, 252, true };
		Bytes f = Make(odd);
		CHECK(!Run(f).refused, "the odd shape is refused");
		CHECK(Replaces(f.data(), static_cast<std::uint32_t>(f.size()), odd.w, odd.h),
			"a whole odd map is not a replacement");
		// Cut to exactly what the engine reads: enough for Check(), too little for SwapTNT.
		const std::uint32_t map = Read32(&f[kOffTileMap]);
		Bytes tight(f.begin(), f.begin() + map + (odd.w / 2) * (odd.h / 2) * 2);
		tight.shrink_to_fit();
		CHECK(!Replaces(tight.data(), static_cast<std::uint32_t>(tight.size()), odd.w, odd.h),
			"an odd map too short for SwapTNT's copy was taken as a replacement");
	}
	Bytes v1 = Make(kShapes[3]), bare = Make({ kVersion2, 64, 64, 9, 5, 100, 100, false });
	CHECK(!Replaces(v1.data(), static_cast<std::uint32_t>(v1.size()), 64, 48), "Replaces takes a version 1");
	CHECK(!Replaces(bare.data(), static_cast<std::uint32_t>(bare.size()), 64, 64), "Replaces takes a small picture");
}

static void TestPreview()
{
	const int boxes[] = { 125, 252 };   // most mods' menus, and the Core Contingency folder's
	for (const Shape& s : kShapes)
		for (const int box : boxes)
		{
			const Bytes f = Make(s);
			// kShapes' 4 x 252 fits the radar of its map, and no box: it is the stock overflow.
			const bool want = s.flag && s.version == kVersion2 && s.picW * s.picH >= static_cast<std::uint32_t>(box) * box;
			CHECK(Shown(f, box, box) == want, "%u x %u, picture %u x %u, box %d: shown = %d",
				s.w, s.h, s.picW, s.picH, box, !want);
			CHECK(!want || !Preview(f, box, box), "the model faults on a whole picture: %s", Preview(f, box, box));
		}
	struct { const char* name; std::uint32_t w, h, picW, picH; const char* fault; } const bad[] = {
		{ "a picture of one pixel", 64, 64, 1, 1, "box" },
		{ "one row short of the box", 64, 64, 125, 124, "box" },
		{ "a map of 2 x 8", 2, 8, 252, 252, "divide" },
		{ "a map with no length", 64, 8, 252, 252, "scaled from outside the copy" },
		{ "a wide map's flat picture", 1000, 20, 15625, 1, "scaled from outside the copy" },
	};
	for (const auto& b : bad)
	{
		const Bytes f = Make({ kVersion2, b.w, b.h, 1, 0, b.picW, b.picH, true });
		const char* const got = Preview(f, 125, 125);
		CHECK(got && !std::strcmp(got, b.fault), "%s: the menu faults on %s", b.name, got ? got : "nothing");
		CHECK(!Shown(f, 125, 125), "%s is shown", b.name);
	}
}

static void TestChecksum()
{
	for (const Shape& s : kShapes)
		CHECK(Summed(Make(s)), "%u x %u: no checksum for a whole map", s.w, s.h);
	struct { const char* name; std::uint32_t at, value; const char* fault; } const bad[] = {
		{ "cells past the end", 0x10, 0x100000, "cells" }, { "names past the end", 0x20, 0x100000, "names" },
		{ "cells for 1.6 GB", 0x04, 0x600000, "memory" },
	};
	for (const auto& b : bad)
	{
		Bytes f = Make(kShapes[0]);
		Put32(f, b.at, b.value);
		const char* const got = Checksum(f);
		CHECK(got && !std::strcmp(got, b.fault), "%s: the checksum faults on %s", b.name, got ? got : "nothing");
		CHECK(!Summed(f), "%s: summed", b.name);
	}
	Bytes none = Make(kShapes[1]);   // no names: where they would be does not matter
	Put32(none, 0x20, 0xFFFFFFF0);
	CHECK(Summed(none) && !Checksum(none), "a map with no names has no checksum");
}

// The most names a file may carry, and one more; and the file the limit is there for.
static void TestNames()
{
	for (const std::uint32_t n : { kMaxNames, kMaxNames + 1, 65534u })
	{
		Bytes f = Make({ kVersion2, 16, 16, 1, n, 252, 252, true });
		CHECK(!LoadMap(f), "%u names: the load itself faults", n);   // the fault comes in play
		CHECK((Run(f).refused != nullptr) == (n > kMaxNames), "%u names", n);
	}
}

static void FuzzPreview(std::uint32_t seed, int rounds)
{
	std::mt19937 engine(seed);
	const auto rng = [&] { return static_cast<std::uint32_t>(engine()); };
	int shown = 0, hidden = 0, faulted = 0;
	for (int round = 0; round < rounds; ++round)
	{
		const std::uint32_t side[] = { rng() % 40, rng() % 2100, 64, 2040 };
		const std::uint32_t pic[] = { rng() % 300, 252, 125, 1 + rng() % 20 };
		Bytes f(kHeader + 8 + 300 * 300, 0);
		Put32(f, 0, kVersion2); Put32(f, 4, side[rng() % 4]); Put32(f, 8, side[rng() % 4]);
		Put32(f, kOffPictureV2, kHeader); Put32(f, kOffFlagsV2, 1);
		Put32(f, kHeader, pic[rng() % 4]); Put32(f, kHeader + 4, pic[rng() % 4]);
		if (rng() % 4 == 0)
		{
			const std::uint32_t at[] = { 4, 8, kOffPictureV2, kHeader, kHeader + 4 };
			const std::uint32_t to[] = { rng(), 1u << rng() % 32, 0xFFFFFFFFu - rng() % 64, 0x10000u + rng() % 300 };
			Put32(f, at[rng() % 5], to[rng() % 4]);
		}
		if (rng() % 8 == 0) { f.resize(rng() % f.size()); f.shrink_to_fit(); }
		const int box = rng() % 2 ? 125 : 252;
		const char* const fault = Preview(f, box, box);
		faulted += fault != nullptr;
		if (Shown(f, box, box)) { ++shown; CHECK(!fault, "preview seed %u round %d: shown, and faults: %s", seed, round, fault); }
		else ++hidden;
		if (g_failures > 20) return;
	}
	std::printf("preview seed %u: %d files, %d shown, %d not; the engine would fault on %d\n", seed, rounds, shown, hidden, faulted);
	CHECK(shown && hidden && faulted, "the preview fuzzing does not reach every answer");
}

static void Fuzz(std::uint32_t seed, int rounds)
{
	std::mt19937 rng(seed);
	std::vector<Bytes> whole;
	for (const Shape& s : kShapes)
		if (s.w * s.h <= 64 * 64) whole.push_back(Make(s));
	int passed = 0, mended = 0, refused = 0, faulted = 0, caught = 0;
	for (int round = 0; round < rounds; ++round)
	{
		const Bytes& base = whole[rng() % whole.size()];
		Bytes f = base;
		const std::uint32_t size = static_cast<std::uint32_t>(f.size());
		for (int n = 1 + rng() % 4; n; --n)
		{
			std::uint32_t v = rng();
			switch (rng() % 8)
			{
			case 0: v %= size + 16; break;
			case 1: v = size - v % 64; break;
			case 2: v = v % 0x60; break;
			case 3: v = 0xFFFFFFFF - v % 64; break;
			case 4: v = 1u << v % 32; break;
			case 5: v = 2048 - v % 16; break;
			case 6: v = Read32(&base[4 * (v % 16)]); break;
			}
			const std::uint32_t field = rng() % 10;
			if (field < 7) Put32(f, 4 * (rng() % 16), v);
			else if (field < 9) f[rng() % size] = static_cast<std::uint8_t>(v);
			else std::memset(&f[rng() % (size - 300)], static_cast<int>(v & 0xFF), 300);
		}
		if (rng() % 8 == 0) { f.resize(rng() % size); f.shrink_to_fit(); }
		const char* const fault = LoadMap(f);
		faulted += fault != nullptr;
		const bool summed = Summed(f);
		CHECK(!summed || !Checksum(f), "seed %u round %d: summed, and faults: %s", seed, round, Checksum(f));
		const Result r = Run(f);
		CHECK(r.refused || summed, "seed %u round %d: loads, and has no checksum", seed, round);
		if (r.refused) { ++refused; caught += fault != nullptr; continue; }
		(r.Mended() ? mended : passed)++;
		caught += fault && r.Mended();
		const char* const after = LoadMap(f);
		CHECK(!after, "seed %u round %d: passed, and faults: %s", seed, round, after);
		if (g_failures > 20) return;
	}
	std::printf("fuzz seed %u: %d files, %d whole, %d mended, %d refused; the engine would fault on %d, all caught: %s\n",
		seed, rounds, passed, mended, refused, faulted, caught == faulted ? "yes" : "NO");
	CHECK(caught == faulted, "%d faults, %d caught", faulted, caught);
	CHECK(passed && mended && refused, "the fuzzing does not reach every answer");
}

static int Maps(int argc, char** argv)
{
	int changed = 0, refused = 0, pictures = 0, small = 0, large = 0;
	for (int i = 2; i < argc; ++i)
	{
		std::FILE* in = std::fopen(argv[i], "rb");
		if (!in) { CHECK(false, "cannot open %s", argv[i]); continue; }
		std::fseek(in, 0, SEEK_END);
		Bytes f(static_cast<std::size_t>(std::ftell(in)));
		std::rewind(in);
		const bool read = f.empty() || std::fread(f.data(), 1, f.size(), in) == f.size();
		std::fclose(in);
		CHECK(read, "cannot read %s", argv[i]);
		const Bytes before = f;
		const Result r = Run(f);
		if (r.refused) { ++refused; std::printf("REFUSED %s: %s\n", argv[i], r.refused); continue; }
		CHECK(!LoadMap(f), "%s faults: %s", argv[i], LoadMap(f));
		CHECK(Summed(before) && !Checksum(before), "%s has no checksum", argv[i]);
		if (before.size() >= kHeader && (before[kOffFlagsV2] & 1))
		{
			++pictures;
			for (const int box : { 125, 252 })
			{
				const bool shown = Shown(before, box, box);
				CHECK(!shown || !Preview(before, box, box), "%s faults in a menu: %s", argv[i], Preview(before, box, box));
				(box == 125 ? small : large) += shown;
			}
		}
		if (f != before) { ++changed; std::printf("MENDED %s: %u tiles %u names picture %d\n", argv[i], r.tiles, r.names, r.picture); }
	}
	std::printf("%d maps: %d refused, %d mended, %d failures\n", argc - 2, refused, changed, g_failures);
	std::printf("%d with a picture: %d shown in a menu's box of 125, %d in one of 252\n", pictures, small, large);
	return g_failures || refused || changed;
}

int main(int argc, char** argv)
{
	if (argc > 1 && std::strcmp(argv[1], "--maps") == 0)
		return Maps(argc, argv);
	TestWhole();
	TestEdits();
	TestMends();
	TestShort();
	TestReplaces();
	TestNames();
	TestPreview();
	TestChecksum();
	FuzzPreview(argc > 1 ? std::strtoul(argv[1], nullptr, 0) : 1, argc > 2 ? 10 * std::atoi(argv[2]) : 30000);
	Fuzz(argc > 1 ? std::strtoul(argv[1], nullptr, 0) : 1, argc > 2 ? std::atoi(argv[2]) : 3000);
	std::puts(g_failures ? "FAILED" : "OK");
	return g_failures != 0;
}
