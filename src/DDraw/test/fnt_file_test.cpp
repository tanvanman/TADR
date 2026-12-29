// Offline test of FntFile.h: a mended font is one the engine draws every letter of without reading past it
// or drawing for ever, a whole one is left as it is, and Draw() draws as the engine does.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined fnt_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 fnt_file_test.cpp
//   ./t --files FILE...     each is a real font: whole, and drawn by Draw() as by the engine
//
// EngineText() is the engine's drawer (0x4CCF60) and its measure (0x4C1523), each access tested: a width
// of 0 draws 256 pixels a row and moves on by none, a height of 0 never ends.

#include "../FntFile.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

struct Canvas
{
	int width, height;
	Bytes pixels;
	Canvas(int w, int h) : width(w), height(h), pixels(static_cast<std::size_t>(w) * h, 0xEE) {}
};

// What goes wrong, or null. Draws `text` at x and the line y, and gives its width as the engine measures it.
// `ends`: a line feed ends the text, as in the engine, but not in TADR's EconomyPanels.
static const char* EngineText(const Bytes& f, const Bytes& text, std::uint8_t fore, std::uint8_t back, std::uint8_t clear,
	Canvas& canvas, int x, int y, int& measured, bool ends = true)
{
	const auto byte = [&](std::size_t at, bool& bad) -> std::uint8_t { if (at >= f.size()) { bad = true; return 0; } return f[at]; };
	bool bad = false;
	const int height = byte(0, bad), first = byte(3, bad);
	const int start = y - static_cast<std::int8_t>(byte(2, bad));
	if (bad) return "header past the file";
	measured = 0;
	for (std::uint8_t c : text)
	{
		if (!c || (ends && c == '\n')) break;
		if (c < first) continue;
		const unsigned at = byte(4 + 2 * (c - first), bad) | (byte(5 + 2 * (c - first), bad) << 8);
		if (bad) return "table past the file";
		if (!at) continue;
		const int width = byte(at, bad);
		if (bad) return "width past the file";
		measured += width;
		if (!width) return "256 wide, outside the place tested";
		if (!height) return "for ever";
		const int columns = width;
		std::size_t bit = 0;
		for (int row = 0; row < height; ++row)
			for (int column = 0; column < columns; ++column, ++bit)
			{
				const std::uint8_t b = byte(at + 1 + bit / 8, bad);
				if (bad) return "pixels past the file";
				const std::uint8_t colour = (b & (0x80 >> (bit % 8))) ? fore : back;
				if (colour == clear) continue;
				const int px = x + column, py = start + row;
				if (px < 0 || px >= canvas.width || py < 0 || py >= canvas.height) return "off the surface";
				canvas.pixels[static_cast<std::size_t>(py) * canvas.width + px] = colour;
			}
		x += width;
	}
	return nullptr;
}

static void Draw(const Bytes& f, const Bytes& text, std::uint8_t fore, std::uint8_t back, std::uint8_t clear, Canvas& canvas,
	int x, int y, int top, int bottom)
{
	Bytes z(text);
	z.push_back(0);
	FntFile::Draw(canvas.pixels.data(), canvas.width, f.data(), z.data(), x, y, fore, back, clear, top, bottom);
}

// On a heap block of its own size, so that a read past it is caught.
static unsigned Mend(const Bytes& f, Bytes& out)
{
	std::uint8_t* exact = new std::uint8_t[f.size() ? f.size() : 1];
	if (!f.empty()) std::memcpy(exact, f.data(), f.size());
	const unsigned faults = FntFile::Mend(exact, f.size(), out);
	delete[] exact;
	return faults;
}

static int Widest(const Bytes& f)
{
	int widest = 0;
	for (int i = 0; i < 256 - f[3]; ++i)
	{
		const unsigned at = FntFile::Drawn(f[3] + i) ? FntFile::Offset(f.data(), i) : 0;
		if (at) widest = std::max<int>(widest, f[at]);
	}
	return widest;
}

// Every letter alone, then all in a line, by the engine and by Draw(), on the same surfaces. `font` is one
// the engine can draw.
static void SameAsEngine(const Bytes& font, const char* name, std::mt19937& random)
{
	const int height = font[0], shift = static_cast<std::int8_t>(font[2]);
	const std::uint8_t clear = static_cast<std::uint8_t>(random() % 4);
	for (int c = 1; c < 256; ++c)
	{
		if (c == '\n') continue;
		const Bytes text(1, static_cast<std::uint8_t>(c));
		Canvas engine(Widest(font) + 2, height), ours(engine);
		int measured = 0;
		const char* fault = EngineText(font, text, 1, 2, clear, engine, 1, shift, measured);
		CHECK(!fault, "%s: the engine faults on letter %d: %s", name, c, fault);
		Draw(font, text, 1, 2, clear, ours, 1, shift, -1000, 1000);
		CHECK(engine.pixels == ours.pixels, "%s: letter %d is not drawn as by the engine", name, c);
		// Rows left out: only those.
		const int top = static_cast<int>(random() % (height + 2)) - 1, bottom = top + static_cast<int>(random() % (height + 2));
		Canvas cut(engine.width, engine.height);
		Draw(font, text, 1, 2, clear, cut, 1, shift, top, bottom);
		for (int row = 0; row < height; ++row)
			for (int column = 0; column < engine.width; ++column)
			{
				const std::size_t at = static_cast<std::size_t>(row) * engine.width + column;
				const std::uint8_t want = row >= top && row < bottom ? engine.pixels[at] : 0xEE;
				if (cut.pixels[at] != want) { CHECK(false, "%s: letter %d rows [%d, %d)", name, c, top, bottom); row = height; break; }
			}
	}
	Bytes line;
	for (int c = 1; c < 256; ++c) if (c != '\n') line.push_back(static_cast<std::uint8_t>(c));
	int measured = 0;
	Canvas probe(1, 1);
	EngineText(font, line, 0, 0, 0, probe, 0, 0, measured);       // all clear: measures only
	if (static_cast<long>(measured + 2) * height > 4000000) return;
	Canvas engine(measured + 2, height), ours(engine);
	const char* fault = EngineText(font, line, 1, 2, clear, engine, 1, shift, measured);
	CHECK(!fault, "%s: the engine faults on the line: %s", name, fault);
	Draw(font, line, 1, 2, clear, ours, 1, shift, -1000, 1000);
	CHECK(engine.pixels == ours.pixels, "%s: the line is not drawn as by the engine", name);
}

// The engine's faults on `f`: on any letter, alone.
static const char* EngineFault(const Bytes& f)
{
	if (f.size() < FntFile::kHeader) return "header past the file";
	const int height = f[0], shift = static_cast<std::int8_t>(f[2]);
	for (int c = 1; c < 256; ++c)
	{
		Canvas canvas(257, height ? height : 1);
		int measured = 0;
		if (const char* fault = EngineText(f, Bytes(1, static_cast<std::uint8_t>(c)), 1, 2, 3, canvas, 0, shift, measured, false))
			return fault;
	}
	return nullptr;
}

static void Check(const Bytes& f, const char* name, std::mt19937& random)
{
	Bytes out;
	const unsigned faults = Mend(f, out);
	const char* fault = EngineFault(f);
	if (!faults)
	{
		CHECK(out.empty(), "%s: whole, yet mended", name);
		CHECK(!fault, "%s: whole, yet the engine faults: %s", name, fault);
		if (!fault) SameAsEngine(f, name, random);
		return;
	}
	CHECK(fault, "%s: mended (%u), yet the engine draws it", name, faults);
	CHECK(out.size() >= FntFile::kHeader && out.size() >= FntFile::TableEnd(out[3]) && out.size() <= std::max<std::size_t>(f.size(), 516) + 8130 + 255 * 34,
		"%s: mended to %zu bytes", name, out.size());
	Bytes again;
	CHECK(Mend(out, again) == 0, "%s: mended (%u) yet not whole", name, faults);
	const char* still = EngineFault(out);
	CHECK(!still, "%s: mended (%u), and the engine still faults: %s", name, faults, still);
	if (still) return;
	SameAsEngine(out, name, random);
	// What could be drawn is where it was.
	if (faults & (FntFile::kShort | FntFile::kFlat)) return;
	CHECK(std::equal(f.begin(), f.begin() + FntFile::kHeader, out.begin()), "%s: header changed", name);
	for (int i = 0; i < 256 - f[3]; ++i)
	{
		if (static_cast<std::size_t>(4 + 2 * i + 2) > f.size()) break;
		const unsigned at = FntFile::Drawn(f[3] + i) ? FntFile::Offset(f.data(), i) : 0;
		if (!at || at >= f.size() || !f[at] || at < FntFile::TableEnd(f[3])) continue;   // one in the table may go
		CHECK(FntFile::Offset(out.data(), i) == at, "%s: glyph %d moved", name, i);
		const std::size_t last = std::min(f.size(), at + 1 + FntFile::Bits(f[0], f[at]));
		for (std::size_t k = at; k < last; ++k)
			if (k >= FntFile::TableEnd(f[3]) && out[k] != f[k]) { CHECK(false, "%s: glyph %d changed", name, i); break; }
	}
}

static Bytes MakeFont(std::mt19937& random)
{
	const int height = random() % 8 == 0 ? 1 + random() % 255 : 1 + random() % 24;
	const std::uint8_t first = random() % 4 == 0 ? static_cast<std::uint8_t>(random()) : 0;
	Bytes f(FntFile::TableEnd(first), 0);
	f[0] = static_cast<std::uint8_t>(height);
	f[1] = static_cast<std::uint8_t>(random() % 8 == 0 ? random() : 0);
	f[2] = static_cast<std::uint8_t>(random() % 4 == 0 ? random() : random() % 4);
	f[3] = first;
	for (int i = 0; i < 256 - first; ++i)
	{
		if (random() % 4 == 0 || f.size() > 60000) continue;
		const int width = 1 + random() % (random() % 8 == 0 ? 255 : 20);
		const std::size_t at = f.size();
		f[4 + 2 * i] = at & 0xFF; f[5 + 2 * i] = static_cast<std::uint8_t>(at >> 8);
		f.push_back(static_cast<std::uint8_t>(width));
		for (std::size_t k = 0; k < FntFile::Bits(height, width); ++k) f.push_back(static_cast<std::uint8_t>(random()));
	}
	return f;
}

static void Damage(Bytes& f, std::mt19937& random)
{
	const int times = 1 + random() % 4;
	for (int t = 0; t < times && !f.empty(); ++t)
		switch (random() % 8)
		{
		case 0: f.resize(random() % (f.size() + 1)); break;
		case 1: f[0] = 0; break;
		case 2: f[random() % f.size()] = static_cast<std::uint8_t>(random()); break;
		case 3: if (f.size() >= 6) { const std::size_t i = 4 + 2 * (random() % ((f.size() - 4) / 2)); f[i] = static_cast<std::uint8_t>(random()); f[i + 1] = static_cast<std::uint8_t>(random()); } break;
		case 4: if (f.size() >= 6) { const std::size_t i = 4 + 2 * (random() % ((f.size() - 4) / 2)); const unsigned at = f[i] | (f[i + 1] << 8); if (at && at < f.size()) f[at] = 0; } break;
		case 5: if (f.size() >= 4) f[3] = static_cast<std::uint8_t>(random()); break;
		case 6: if (f.size() >= 3) f[2] = static_cast<std::uint8_t>(random()); break;
		default: f.resize(f.size() > 520 ? 520 + random() % (f.size() - 520) : f.size()); break;
		}
}

static bool ReadFile(const char* path, Bytes& bytes)
{
	FILE* file = std::fopen(path, "rb");
	if (!file) return false;
	std::uint8_t buffer[65536];
	std::size_t got;
	while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) bytes.insert(bytes.end(), buffer, buffer + got);
	std::fclose(file);
	return true;
}

int main(int argc, char** argv)
{
	std::mt19937 random(12345);
	if (argc > 1 && std::string(argv[1]) == "--files")
	{
		for (int i = 2; i < argc; ++i)
		{
			Bytes f, out;
			if (!ReadFile(argv[i], f)) { CHECK(false, "%s: cannot be read", argv[i]); continue; }
			const unsigned faults = Mend(f, out);
			std::printf("%-60s %7zu bytes  %s\n", argv[i], f.size(), faults ? "MENDED" : "whole");
			CHECK(!faults, "%s: a real font is mended (%u)", argv[i], faults);
			Check(f, argv[i], random);
		}
		std::printf("%s: %d failures\n", g_failures ? "FAILED" : "passed", g_failures);
		return g_failures ? 1 : 0;
	}
	const unsigned seed = argc > 1 ? static_cast<unsigned>(std::strtoul(argv[1], nullptr, 10)) : 1;
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 400;
	random.seed(seed);
	// The smallest and the fixed cases.
	for (std::size_t n = 0; n < 8; ++n) Check(Bytes(n, 0), "short", random);
	{
		Bytes f = MakeFont(random); f[0] = 0; Check(f, "height 0", random);
	}
	int mended = 0;
	{   // One of 4 MB, sound and then damaged: only what its offsets can reach is copied.
		Bytes f = MakeFont(random), out;
		f[3] = 0;
		f.resize(4 << 20, 1);
		CHECK(!Mend(f, out) || out.size() <= FntFile::kMost, "%zu bytes of a large font are copied", out.size());
		f[0] = 0;
		CHECK(Mend(f, out) && out.size() <= FntFile::kMost, "%zu bytes of a large font without a height are copied", out.size());
	}
	for (int r = 0; r < rounds; ++r)
	{
		Bytes f = MakeFont(random);
		const std::string whole = "whole " + std::to_string(seed) + "/" + std::to_string(r);
		Check(f, whole.c_str(), random);
		Damage(f, random);
		Bytes out;
		mended += Mend(f, out) != 0;
		const std::string damaged = "damaged " + std::to_string(seed) + "/" + std::to_string(r);
		Check(f, damaged.c_str(), random);
		if (g_failures > 20) break;
	}
	std::printf("seed %u: %d rounds, %d mended: %s, %d failures\n", seed, rounds, mended, g_failures ? "FAILED" : "passed", g_failures);
	return g_failures ? 1 : 0;
}
