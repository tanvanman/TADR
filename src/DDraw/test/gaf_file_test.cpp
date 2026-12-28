// Offline test of GafFile.h: what comes out of it, the engine can load and draw.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined gaf_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 gaf_file_test.cpp
//   ./t --files FILE...    each is a real file: not a byte of it changed, and loaded as the engine does
//   ./t --raw FILE...      the same for textures, logos and vismasks.gaf
//
// StockLoad() is the engine's loader (0x4B8C60) and Draw() what its drawing reads, each access tested
// against the file. They are written from the disassembly and share nothing with the header, on
// purpose: do not "tidy" them by using its constants. The fuzzing runs Draw() on all that Checker()
// lets through or mends; the control runs the two on the same files unchecked, and so shows that they
// see the engine's faults.

#include "../GafFile.h"

#include <cstdio>
#include <cstdlib>
#include <random>

typedef std::vector<std::uint8_t> Bytes;
static const std::uint32_t kAddress = 0x20000000;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static std::uint32_t Get32(const Bytes& f, std::size_t at) { std::uint32_t v; std::memcpy(&v, &f[at], 4); return v; }
static std::uint32_t Get16(const Bytes& f, std::size_t at) { return f[at] | (f[at + 1] << 8); }
static void Put32(Bytes& f, std::size_t at, std::uint32_t v) { std::memcpy(&f[at], &v, 4); }
static void Put16(Bytes& f, std::size_t at, std::uint32_t v) { f[at] = static_cast<std::uint8_t>(v); f[at + 1] = static_cast<std::uint8_t>(v >> 8); }

// ---- the engine ----

// 0x4B8C60, in its order. False at the first access out of the file.
static bool StockLoad(Bytes& f)
{
	const auto in = [&f](std::uint32_t at, std::uint32_t n) { return static_cast<std::uint64_t>(at) + n <= f.size(); };
	if (!in(4, 2)) return false;
	const int count = static_cast<std::int16_t>(Get16(f, 4));
	for (int i = 0; i < count; ++i)
	{
		const std::uint32_t slot = 12 + i * 4;
		if (!in(slot, 4)) return false;
		const std::uint32_t s = Get32(f, slot);
		Put32(f, slot, s + kAddress);
		if (!in(s, 2)) return false;
		for (std::uint32_t j = 0; j < Get16(f, s); ++j)
		{
			const std::uint32_t e = s + 0x28 + j * 8;
			if (!in(e, 4)) return false;
			const std::uint32_t a = Get32(f, e);
			Put32(f, e, a + kAddress);
			if (!in(a, 0x14)) return false;
			const std::uint32_t t = Get32(f, a + 0x10);
			Put32(f, a + 0x10, t + kAddress);
			for (std::uint32_t k = 0; k < f[a + 10]; ++k)
			{
				if (!in(t + k * 4, 4)) return false;
				const std::uint32_t b = Get32(f, t + k * 4);
				Put32(f, t + k * 4, b + kAddress);
				if (!in(b, 0x14)) return false;
				Put32(f, b + 0x10, Get32(f, b + 0x10) + kAddress);
			}
		}
	}
	return true;
}

// What drawing one frame reads. `raw`: by 0x4C7580 too.
static const char* DrawFrame(const Bytes& f, std::uint32_t address, bool raw, int depth)
{
	const auto in = [&f](std::uint64_t at, std::uint64_t n) { return at + n <= f.size(); };
	const std::uint32_t a = address - kAddress;
	if (!in(a, 20)) return "frame";
	const std::uint32_t w = Get16(f, a), h = Get16(f, a + 2), p = Get32(f, a + 16) - kAddress;
	if (depth == 0 && (!w || !h)) return "no size";
	if (raw)
	{
		if (w > 32767 || h > 32767) return "16.16 corners";     // a logo's are w and h
		if (!in(p, static_cast<std::uint64_t>(w) * h)) return "raw pixels";
	}
	// A menu looks only at whether its picture is compressed (0x4A4A68), and draws it from the pixel (1, 1) to the last.
	if (!raw && depth == 0 && !f[a + 9])
		for (const std::uint32_t x : { 1u, w - 1 })
			for (const std::uint32_t y : { 1u, h - 1 })
				if (!in(p + static_cast<std::uint64_t>(y) * w + x, 1)) return "a menu's pixels";
	if (f[a + 10])
	{
		if (depth) return "sub-frames never relocated";
		for (std::uint32_t k = 0; k < f[a + 10]; ++k)
		{
			if (!in(p + k * 4ull, 4)) return "sub-frame table";
			if (const char* const bad = DrawFrame(f, Get32(f, p + k * 4), false, depth + 1)) return bad;
		}
		return nullptr;
	}
	if (!f[a + 9])
		return in(p, static_cast<std::uint64_t>(w) * h) ? nullptr : "pixels";
	std::uint64_t row = p;
	for (std::uint32_t y = 0; y < h; ++y)
	{
		if (!in(row, 2)) return "row length";
		const std::uint32_t length = Get16(f, static_cast<std::size_t>(row));
		std::uint64_t at = row + 2;
		for (std::uint32_t x = 0; length && x < w;)
		{
			if (!in(at, 1)) return "code";
			const std::uint32_t code = f[static_cast<std::size_t>(at++)];
			if (code & 1) { x += code >> 1; continue; }
			const std::uint32_t n = (code >> 2) + 1, shown = n < w - x ? n : w - x, bytes = code & 2 ? 1 : shown;
			if (!in(at, bytes)) return "row pixels";
			at += bytes;
			x += n;
		}
		row += 2 + length;
	}
	return nullptr;
}

// Everything in a loaded file, and what the engine asks of its sequences.
static const char* Draw(const Bytes& f, bool raw)
{
	const auto in = [&f](std::uint64_t at, std::uint64_t n) { return at + n <= f.size(); };
	const int count = static_cast<std::int16_t>(Get16(f, 4));
	for (int i = 0; i < count; ++i)
	{
		if (!in(12 + i * 4, 4)) return "table";
		const std::uint32_t s = Get32(f, 12 + i * 4) - kAddress;
		if (!in(s, 0x2E)) return "sequence";
		std::uint32_t n = 0;
		while (n < 32 && f[s + 8 + n]) ++n;
		if (n == 32) return "name";
		if (!Get16(f, s)) return "sequence without frames";
		for (std::uint32_t j = 0; j < Get16(f, s); ++j)
		{
			if (!in(s + 0x28 + j * 8ull, 8)) return "entry";
			if (const char* const bad = DrawFrame(f, Get32(f, s + 0x28 + j * 8), raw, 0)) return bad;
		}
	}
	return nullptr;
}

// ---- files ----

static std::uint32_t Grow(Bytes& f, std::size_t n) { const std::size_t at = f.size(); f.resize(at + n); return static_cast<std::uint32_t>(at); }

static std::uint32_t AddFrame(Bytes& f, std::mt19937& rng, std::uint32_t subs)
{
	const std::uint32_t w = 1 + rng() % 40, h = 1 + rng() % 12;
	const bool packed = rng() % 2 != 0;
	std::vector<std::uint32_t> each;
	for (std::uint32_t i = 0; i < subs; ++i) each.push_back(AddFrame(f, rng, 0));
	const std::uint32_t a = Grow(f, 24);
	Put16(f, a, w); Put16(f, a + 2, h); f[a + 8] = 9; f[a + 9] = packed; f[a + 10] = static_cast<std::uint8_t>(subs);
	Put32(f, a + 16, static_cast<std::uint32_t>(f.size()));
	Put32(f, a + 20, rng());                  // real files have anything here
	if (subs)
	{
		const std::uint32_t t = Grow(f, subs * 4);
		for (std::uint32_t i = 0; i < subs; ++i) Put32(f, t + i * 4, each[i]);
	}
	else if (!packed)
		for (std::uint32_t i = w * h; i; --i) f.push_back(static_cast<std::uint8_t>(rng()));
	else
		for (std::uint32_t y = 0; y < h; ++y)
		{
			const std::uint32_t row = Grow(f, 2);
			for (std::uint32_t x = 0; x < w && y % 5 != 4;)
			{
				const std::uint32_t n = 1 + rng() % (std::min)(w - x, 20u), kind = rng() % 3;
				f.push_back(static_cast<std::uint8_t>(kind == 0 ? n * 2 + 1 : (n - 1) * 4 + (kind == 1 ? 2 : 0)));
				for (std::uint32_t k = kind == 0 ? 0 : kind == 1 ? 1 : n; k; --k) f.push_back(static_cast<std::uint8_t>(rng()));
				x += n;
			}
			Put16(f, row, static_cast<std::uint32_t>(f.size() - row - 2));
		}
	return a;
}

static Bytes Make(std::mt19937& rng, bool raw)
{
	const std::uint32_t count = 1 + rng() % 4;
	Bytes f(12 + count * 4);
	Put32(f, 0, 0x10100); Put16(f, 4, count);
	for (std::uint32_t i = 0; i < count; ++i)
	{
		const std::uint32_t frames = raw ? 1 + rng() % 4 : rng() % 5, s = Grow(f, 0x28 + (std::max)(frames, 1u) * 8);
		Put32(f, 12 + i * 4, s);
		Put16(f, s, frames); f[s + 2] = rng() % 2;
		std::snprintf(reinterpret_cast<char*>(&f[s + 8]), 32, "Sequence%u", i);
		for (std::uint32_t j = 0; j < frames; ++j)
		{
			const std::uint32_t a = AddFrame(f, rng, rng() % 4 ? 0 : 1 + rng() % 3);
			Put32(f, s + 0x28 + j * 8, a); Put32(f, s + 0x2C + j * 8, 1 + rng() % 9);
		}
	}
	return f;
}

// The file as SpriteGuard.cpp leaves it.
static GafFile::Result Load(Bytes& f, bool raw)
{
	const GafFile::Result r = GafFile::Checker(f.data(), static_cast<std::uint32_t>(f.size()), raw).Run();
	f.resize(r.end);
	GafFile::PutBlank(f.data(), r);
	GafFile::Relocate(f.data(), r.end, kAddress);
	return r;
}

// A sound file is loaded to the engine's own bytes.
static void Sound(const char* what, const Bytes& given, bool raw)
{
	Bytes stock = given, ours = given, checked = given;
	const GafFile::Result r = GafFile::Checker(checked.data(), static_cast<std::uint32_t>(checked.size()), raw).Run();
	CHECK(!r.Mended() && checked == given, "%s: changed: %u sequences, %u frames, %u names", what, r.sequences, r.frames, r.names);
	CHECK(StockLoad(stock), "%s: the engine could not load it", what);
	const bool grown = Load(ours, raw).empty != 0;
	const std::uint32_t count = Get16(stock, 4);
	std::uint32_t empty = 0;
	for (std::uint32_t i = 0; i < count; ++i)     // but for a sequence without a frame, of which it has a copy with one
	{
		const std::uint32_t was = Get32(stock, 12 + i * 4) - kAddress, now = Get32(ours, 12 + i * 4) - kAddress;
		if (Get16(stock, was))
			continue;
		++empty;
		CHECK(now >= stock.size() && now + 0x30 <= ours.size() && Get16(ours, now) == 1 && !std::memcmp(&ours[now + 2], &stock[was + 2], 0x26),
			"%s: sequence %u, without a frame, has no copy with one", what, i);
		if (was + 0x30 <= given.size())
			CHECK(Get32(ours, now + 0x2C) == Get32(given, was + 0x2C), "%s: sequence %u, without a frame, does not last as long", what, i);
		Put32(ours, 12 + i * 4, was + kAddress);
	}
	CHECK(grown == (empty != 0), "%s: %u sequences without a frame", what, empty);
	CHECK(ours.size() >= stock.size() && std::equal(stock.begin(), stock.end(), ours.begin()), "%s: not loaded as the engine does", what);
	ours = given;
	Load(ours, raw);
	const char* const bad = Draw(ours, raw);
	CHECK(!bad, "%s: %s", what, bad);
}

static void Damage(Bytes& f, std::mt19937& rng)
{
	static const std::uint32_t kOdd[] = { 0, 1, 2, 0x7F, 0xFF, 0x7FFF, 0x8000, 0x8001, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFF0, 0xFFFFFFFF };
	for (int n = 1 + rng() % 4; n; --n)
	{
		const std::uint32_t size = static_cast<std::uint32_t>(f.size()), at = rng() % size;
		switch (rng() % 6)
		{
		case 0: f[at] = static_cast<std::uint8_t>(rng()); break;
		case 1: if (at + 2 <= size) Put16(f, at, kOdd[rng() % 14]); break;
		case 2: if (at + 4 <= size) Put32(f, at & ~3u, kOdd[rng() % 14]); break;
		case 3: if (at + 4 <= size) Put32(f, at, rng() % (size + 8)); break;                 // somewhere else in it
		case 4: if (at + 4 <= size) Put32(f, at, Get32(f, 4 * (rng() % (size / 4)))); break; // what another has
		default: f.resize((std::max<std::size_t>)(12, size - rng() % (size / 4 + 1))); break;            // cut
		}
	}
}

// One fault each, by hand.
static void Faults()
{
	// One sequence at 0x10 with two frames, 0x48 and 0x68, of 4 x 2 raw pixels.
	Bytes good(0x88);
	Put32(good, 0, 0x10100); Put16(good, 4, 1); Put32(good, 12, 0x10);
	Put16(good, 0x10, 2); std::strcpy(reinterpret_cast<char*>(&good[0x18]), "two");
	for (std::uint32_t i = 0; i < 2; ++i)
	{
		const std::uint32_t a = 0x48 + i * 0x20;
		Put32(good, 0x38 + i * 8, a); Put32(good, 0x3C + i * 8, 5);
		Put16(good, a, 4); Put16(good, a + 2, 2); Put32(good, a + 16, a + 24);
	}
	Sound("by hand", good, false);
	Sound("by hand, a texture", good, true);

	struct Fault { const char* name; std::uint32_t at, width, value, sequences, frames, names; };
	static const Fault kFaults[] = {
		{ "more sequences than the file holds", 4, 2, 0x7FFF, 0x7FFE, 0, 0 },
		{ "a sequence out of the file", 12, 4, 0xFFFFFF00, 1, 0, 0 },
		{ "more frames than the file holds", 0x10, 2, 0xFFFF, 1, 0, 0 },
		{ "a frame out of the file", 0x38, 4, 0x80, 0, 1, 0 },
		{ "a frame in the table of frames", 0x38, 4, 0x30, 0, 1, 0 },
		{ "pixels out of the file", 0x58, 4, 0x84, 0, 1, 0 },
		{ "a frame taller than the file", 0x4A, 2, 0x8000, 0, 1, 0 },
		{ "a frame of no width", 0x48, 2, 0, 0, 1, 0 },
		{ "a sub-frame that is no frame", 0x52, 1, 1, 0, 1, 0 },
		{ "compressed rows out of the file", 0x51, 1, 1, 0, 0, 0 },       // rows of no length: sound
	};
	for (const Fault& each : kFaults)
	{
		Bytes f = good;
		if (each.width == 1) f[each.at] = static_cast<std::uint8_t>(each.value);
		else if (each.width == 2) Put16(f, each.at, each.value);
		else Put32(f, each.at, each.value);
		const GafFile::Result r = Load(f, false);
		CHECK(r.sequences == each.sequences && r.frames == each.frames && r.names == each.names,
			"%s: %u sequences, %u frames, %u names", each.name, r.sequences, r.frames, r.names);
		const char* const bad = Draw(f, false);
		CHECK(!bad, "%s: %s", each.name, bad);
	}

	Bytes f = good;
	std::memset(&f[0x18], 'x', 32);
	CHECK(Load(f, false).names == 1 && !Draw(f, false), "a name without an end");
	f = good;
	Put32(f, 0x40, 0x48);
	CHECK(!Load(f, false).Mended() && !Draw(f, false), "a frame used twice");
	f = good;
	f[0x52] = 1; Put32(f, 0x60, 0x48);
	CHECK(Load(f, false).frames == 1 && !Draw(f, false), "a frame that is its own sub-frame");
	f = good;
	f.resize(0x70);
	CHECK(Load(f, false).frames == 1 && !Draw(f, false), "a file cut short");
	f = good;
	Put16(f, 0x10, 0);
	CHECK(Load(f, true).sequences == 1 && !Draw(f, true), "a texture without frames");
	Sound("a sequence without frames", [&good] { Bytes e = good; Put16(e, 0x10, 0); return e; }(), false);
	f = good;
	f[0x71] = 1;                                   // compressed and larger uncompressed than what is left
	Put16(f, 0x68, 64); Put16(f, 0x6A, 4); std::memset(&f[0x80], 0, 8);
	const GafFile::Result r = Load(f, true);
	CHECK(!r.Mended() && r.end == 0x80 + 256 && !Draw(f, true), "a compressed texture is followed by zeros");

	f = good;
	f[0x52] = 1; Put16(f, 0x48, 0x4000); Put16(f, 0x4A, 0x4000);     // its pixels are now the table of its sub-frame
	Put32(f, Get32(f, 0x58), 0x68);
	{
		Bytes raw = f;
		CHECK(Load(f, false).marked == 1 && f[0x51] == 1 && !Draw(f, false), "sub-frames in a frame of 256 MB");
		CHECK(Load(raw, true).frames == 1 && !Draw(raw, true), "sub-frames in a texture of 256 MB");
	}
	for (const std::uint32_t side : { 0x48u, 0x4Au })
	{
		f = good;
		Put16(f, side, 0);
		CHECK(Load(f, true).frames == 1 && !Draw(f, true), "a texture without a side");
		f = good;
		Put16(f, side + 0x20, 1);                  // the last frame
		Put32(f, 0x78, static_cast<std::uint32_t>(f.size()) - (side == 0x48 ? 2 : 4));
		CHECK(!Load(f, false).Mended() && !Draw(f, false), "a picture of one row or column at the end");
	}

	for (const std::uint32_t side : { 0x7FFFu, 0x8000u })
	{
		f = good;
		f.resize(0x80 + 0x8000);
		Put16(f, 0x68, side); Put16(f, 0x6A, 1);
		CHECK(Load(f, true).frames == (side > 0x7FFF) && !Draw(f, true), "a logo %u wide", side);
	}

	// The cursors' durations.
	const auto ends = [](bool loops, std::initializer_list<int> durations)
	{
		Bytes s(0x28 + durations.size() * 8);
		Put16(s, 0, static_cast<std::uint32_t>(durations.size())); s[2] = loops;
		std::size_t at = 0x2C;
		for (const int each : durations) { Put16(s, at, static_cast<std::uint32_t>(each)); at += 8; }
		const bool never = GafFile::NeverEnds(s.data());
		// 0x4B8C11, for more turns than a short has values.
		std::int16_t left = 0;
		std::size_t i = 0;
		bool moved = !loops || durations.size() < 2;
		for (long turn = 0; !moved && turn < 0x40000; ++turn)
		{
			i = (i + 1) % durations.size();
			left = static_cast<std::int16_t>(left + static_cast<std::int16_t>(Get16(s, 0x2C + i * 8)));
			moved = left > 0;
		}
		return moved != never;
	};
	CHECK(ends(true, { 0, 0, 0 }), "no time"); CHECK(ends(true, { 0, 0, 1 }), "a little");
	CHECK(ends(false, { 0, 0 }), "once");      CHECK(ends(true, { 0 }), "one frame");
	CHECK(ends(true, { 3, 5 }), "plain");      CHECK(ends(true, { 0, -1 }), "less than none, wraps");
}

static Bytes ReadAll(const char* path)
{
	Bytes f;
	if (std::FILE* const in = std::fopen(path, "rb"))
	{
		std::uint8_t part[65536];
		for (std::size_t n; (n = std::fread(part, 1, sizeof(part), in)) != 0;) f.insert(f.end(), part, part + n);
		std::fclose(in);
	}
	return f;
}

int main(int argc, char** argv)
{
	if (argc > 2 && (!std::strcmp(argv[1], "--files") || !std::strcmp(argv[1], "--raw")))
	{
		int files = 0, small = 0;
		for (int i = 2; i < argc; ++i)
		{
			const Bytes f = ReadAll(argv[i]);
			if (f.size() < 12) { ++small; continue; }
			Sound(argv[i], f, argv[1][2] == 'r');
			++files;
		}
		std::printf("%d files sound, %d too short to be one, %d failures\n", files, small, g_failures);
		return g_failures != 0;
	}

	const unsigned seed = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 1;
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 200000;
	std::mt19937 rng(seed);
	Faults();
	int mended = 0, stockFaults = 0;
	for (int i = 0; i < rounds && g_failures < 20; ++i)
	{
		const bool raw = rng() % 2 != 0;
		Bytes f = Make(rng, raw);
		if (i % 50 == 0) Sound("made", f, raw);
		Damage(f, rng);
		Bytes stock = f;
		stockFaults += !StockLoad(stock) || Draw(stock, raw);
		const Bytes given = f;
		const GafFile::Result r = Load(f, raw);
		mended += r.Mended();
		const char* const bad = Draw(f, raw);
		CHECK(!bad, "seed %u round %d: %s", seed, i, bad);
		if (!r.Mended() && !r.marked)
		{
			Bytes checked = given;
			GafFile::Checker(checked.data(), static_cast<std::uint32_t>(checked.size()), raw).Run();
			CHECK(checked == given, "seed %u round %d: changed and not said", seed, i);
		}
	}
	CHECK(stockFaults > rounds / 10, "the control sees too few faults: %d", stockFaults);
	std::printf("seed %u: %d rounds, %d mended, %d crash the engine as they are; %d failures\n", seed, rounds, mended, stockFaults, g_failures);
	return g_failures != 0;
}
