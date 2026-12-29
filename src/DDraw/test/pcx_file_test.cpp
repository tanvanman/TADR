// Offline test of PcxFile.h: a picture is read no further than its file and its size, and a whole one
// as the engine reads it.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined pcx_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 pcx_file_test.cpp
//   ./t --files FILE...     each is a real picture: whole, and the same pixels as from the engine
//
// EngineDecode() is the engine's loop (0x4CAB2E..0x4CAC13), a byte at a time with its 8-bit counts, each
// access tested. Where it does not fault, Decode() must give the same pixels.

#include "../PcxFile.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <utility>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

// What goes wrong, or null. A read at the end of the file leaves the byte read before (0x4BB7C0).
static const char* EngineDecode(const Bytes& f, int width, int height, Bytes& out)
{
	if (width <= 0 || height <= 0) return "size";
	out.assign(static_cast<std::size_t>(width) * height, 0);
	std::size_t at = 0x80, to = 0;
	const char* fault = nullptr;
	std::uint8_t byte = 0;
	const auto read = [&] { if (at < f.size()) byte = f[at++]; else fault = "past the file"; };
	for (int y = 0; y < height; ++y)
	{
		to = static_cast<std::size_t>(y) * width;
		int left = width;
		while (left > 0)
		{
			read();
			if (fault) return fault;
			if ((byte & 0xC0) != 0xC0)
			{
				if (to >= out.size()) return "past the picture";
				out[to++] = byte;
				--left;
				continue;
			}
			std::uint8_t run = byte & 0x3F;
			left -= run;
			if (left < 0) run = static_cast<std::uint8_t>(run + left);
			read();
			if (fault) return fault;
			if (to + run > out.size()) return "past the picture";
			for (int i = 0; i < run; ++i) out[to++] = byte;
		}
	}
	return nullptr;
}

static Bytes Header(int width, int height)
{
	Bytes f(0x80, 0);
	f[0] = 0x0A; f[1] = 5; f[2] = 1; f[3] = 8; f[0x41] = 1;
	f[8] = static_cast<std::uint8_t>(width - 1); f[9] = static_cast<std::uint8_t>((width - 1) >> 8);
	f[10] = static_cast<std::uint8_t>(height - 1); f[11] = static_cast<std::uint8_t>((height - 1) >> 8);
	return f;
}

static Bytes Make(int width, int height, const Bytes& pixels)
{
	Bytes f = Header(width, height);
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width;)
		{
			const std::uint8_t v = pixels[y * width + x];
			int run = 1;
			while (run < 63 && x + run < width && pixels[y * width + x + run] == v) ++run;
			if (run > 1 || v >= 0xC0) f.push_back(static_cast<std::uint8_t>(0xC0 | run));
			f.push_back(v);
			x += run;
		}
	f.push_back(0x0C);
	for (int i = 0; i < 768; ++i) f.push_back(static_cast<std::uint8_t>(i));
	return f;
}

// As PictureGuard reads it. False for one that it refuses.
static bool Read(const Bytes& file, Bytes& out, std::size_t& done, bool rows)
{
	const std::uint8_t* const f = file.data();
	if (!PcxFile::Known(f, file.size())) return false;
	PcxFile::Size size;
	if (!PcxFile::Fits(f, file.size(), size)) return false;
	out.assign(static_cast<std::size_t>(size.width) * size.height, 0);
	std::size_t at;
	done = PcxFile::Pixels(f, file.size(), size, rows, out.data(), &at);
	CHECK(at <= file.size() && done <= out.size(), "read past the end");
	return true;
}

// Ours against the engine's on any file.
static bool Compare(const Bytes& f, const char* what)
{
	Bytes ours, theirs;
	std::size_t done = 0;
	const bool read = Read(f, ours, done, true);
	if (!PcxFile::Known(f.data(), f.size())) return false;
	const PcxFile::Size size = PcxFile::SizeOf(f.data());
	if (size.width > 4096 || size.height > 4096) { CHECK(!read || done <= ours.size(), "%s", what); return false; }
	const char* const fault = EngineDecode(f, size.width, size.height, theirs);
	if (fault) { CHECK(!read || done < ours.size(), "%s: the engine goes %s, and we call it whole", what, fault); return false; }
	CHECK(read, "%s: refused, and the engine reads it", what);
	CHECK(done == ours.size() && ours == theirs, "%s: not the engine's pixels", what);
	return true;
}

static void TestWhole(std::mt19937& random)
{
	const std::pair<int, int> sizes[] = { { 1, 1 }, { 64, 64 }, { 640, 480 }, { 63, 3 }, { 200, 1 }, { 1, 200 } };
	for (const auto& size : sizes)
		for (const int colours : { 1, 3, 256 })
		{
			Bytes pixels(static_cast<std::size_t>(size.first) * size.second);
			for (auto& p : pixels) p = static_cast<std::uint8_t>(random() % colours * 85);
			const Bytes f = Make(size.first, size.second, pixels);
			Bytes out;
			std::size_t done = 0;
			CHECK(Compare(f, "a whole picture"), "a whole picture is not read");
			CHECK(Read(f, out, done, true) && out == pixels, "by rows");
			CHECK(Read(f, out, done, false) && out == pixels, "as one row");
			CHECK(PcxFile::Palette(f.data(), f.size())[5] == 5, "the palette");
		}
}

static void TestDamage()
{
	Bytes f = Header(64, 64), out;
	std::size_t done = 0;
	CHECK(!Read(Bytes(), out, done, true) && !Read(Bytes(0x7F, 0x0A), out, done, true), "no header");
	CHECK(!Read(f, out, done, true), "a header and no more");
	f.insert(f.end(), 200, 0xC0);                                      // runs of nothing, and the end
	CHECK(Read(f, out, done, true) && done == 0, "runs of nothing");
	CHECK(!std::strcmp(EngineDecode(f, 64, 64, out), "past the file"), "which the engine stops at");
	f = Make(64, 64, Bytes(64 * 64, 9));
	f[8] = 0; f[9] = 0; f[4] = 5;
	CHECK(PcxFile::SizeOf(f.data()).width == -4 && !Read(f, out, done, true), "a negative width");
	f[4] = 1;
	CHECK(PcxFile::SizeOf(f.data()).width == 0 && !Read(f, out, done, true), "no width");
	f = Make(64, 64, Bytes(64 * 64, 9));
	f[8] = f[9] = f[10] = f[11] = 0xFF;
	CHECK(PcxFile::SizeOf(f.data()).width == 65536 && !Read(f, out, done, true), "65536 by 65536");
	for (const auto& side : { std::make_pair(8, 0x9000), std::make_pair(0x9000, 8), std::make_pair(8, 0x10000), std::make_pair(0x8000, 8), std::make_pair(8, 0x8000) })
	{
		const bool fits = side.first <= 0x8000 && side.second <= 0x8000;
		CHECK(PcxFile::Holds(1 << 20, { side.first, side.second }) == fits, "%d by %d", side.first, side.second);
	}
	f = Header(64, 64);
	for (int i = 0; i < 128; ++i) { f.push_back(0xFF); f.push_back(static_cast<std::uint8_t>(i)); }    // 63 and 1 a row, in runs of 63
	CHECK(Compare(f, "runs over the row") && Read(f, out, done, true) && out[62] == 0 && out[63] == 1 && out[64] == 2, "a run stops at its row");
	CHECK(Read(f, out, done, false) && out[64] == 1, "and goes on for TADR's");
	CHECK(!PcxFile::Palette(f.data(), 0x37F) && PcxFile::Palette(f.data(), 0x380) == f.data() + 0x80, "the palette's place");
}

static void Fuzz(std::mt19937& random, unsigned seed, int rounds)
{
	const auto below = [&random](std::uint32_t n) { return static_cast<std::uint32_t>(random() % n); };
	int whole = 0;
	for (int round = 0; round < rounds; ++round)
	{
		const int width = 1 + below(90), height = 1 + below(40), colours = 1 + below(256);
		Bytes pixels(static_cast<std::size_t>(width) * height);
		for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<std::uint8_t>(below(4) && i ? pixels[i - 1] : below(colours));
		Bytes f = Make(width, height, pixels);
		for (std::uint32_t n = below(5); n; --n)
			f[below(3) ? below(static_cast<std::uint32_t>(f.size())) : 4 + below(8)] = static_cast<std::uint8_t>(below(2) ? below(256) : 0xC0);
		if (below(4) == 0) f.resize(below(static_cast<std::uint32_t>(f.size()) + 1));
		f.shrink_to_fit();
		char what[64];
		std::snprintf(what, sizeof(what), "seed %u, round %d", seed, round);
		whole += Compare(f, what);
		Bytes out;
		std::size_t done;
		Read(f, out, done, false);
	}
	std::printf("fuzz: %d rounds, the engine reads %d\n", rounds, whole);
	CHECK(whole > rounds / 10 && whole < rounds, "the control is one-sided");
}

static int RunFiles(int count, char** names)
{
	int bad = 0;
	for (int i = 0; i < count; ++i)
	{
		std::FILE* const file = std::fopen(names[i], "rb");
		if (!file) { std::printf("%s: cannot be opened\n", names[i]); ++bad; continue; }
		Bytes f;
		std::uint8_t part[4096];
		for (std::size_t n; (n = std::fread(part, 1, sizeof(part), file)) > 0;) f.insert(f.end(), part, part + n);
		std::fclose(file);
		const int before = g_failures;
		const bool same = Compare(f, names[i]);
		Bytes out, other;
		std::size_t done = 0;
		const bool read = Read(f, out, done, true);
		if (!same || g_failures != before || !PcxFile::Palette(f.data(), f.size()))
		{
			++bad;
			std::printf("%s: %s\n", names[i], !read ? "REFUSED" : done < out.size() ? "CUT SHORT" : "DIFFERENT");
		}
		else if (Read(f, other, done, false) && other != out)
			std::printf("%s: a run goes on over its row, which TADR's own readers would follow\n", names[i]);
	}
	std::printf("%d files, %d not as from the engine\n", count, bad);
	return bad ? 1 : 0;
}

int main(int argc, char** argv)
{
	if (argc > 1 && !std::strcmp(argv[1], "--files")) return RunFiles(argc - 2, argv + 2);
	const unsigned seed = argc > 1 ? std::atoi(argv[1]) : 1;
	std::mt19937 random(seed);
	TestWhole(random);
	TestDamage();
	Fuzz(random, seed, argc > 2 ? std::atoi(argv[2]) : 20000);
	std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
	return g_failures ? 1 : 0;
}
