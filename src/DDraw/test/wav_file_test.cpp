// Offline test of WavFile.h: the engine's walk through a WAV file's chunks, kept to WavFile::Goes, ends
// within the file's length in steps, and finds what the engine finds wherever the engine's walk stays
// inside the file and steps on.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined wav_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 wav_file_test.cpp
//   ./t --files FILE...     each is a real sound: read as before, and no walk ended by the guard
//
// File is the engine's seek and read (0x4BB710, 0x4BB7C0): a read gives what is left of the file at most,
// and leaves the rest of the buffer as it was. EngineType() is 0x4D01B0; Walked() is the loop of 0x4D0348 and
// 0x4D0429 as it is, stopped after g_cap steps, or `guarded`, with SoundGuard's Step at its head.

#include "../WavFile.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

struct File
{
	const Bytes& bytes;
	std::uint32_t at = 0;
	explicit File(const Bytes& b) : bytes(b) {}
	void Seek(std::uint32_t to) { at = to; }
	void Read(void* out, std::uint32_t wanted)
	{
		if (at >= bytes.size()) return;
		const std::uint32_t got = std::min<std::uint32_t>(wanted, static_cast<std::uint32_t>(bytes.size()) - at);
		std::memcpy(out, bytes.data() + at, got);
		at += got;
	}
	std::uint32_t Length() const { return static_cast<std::uint32_t>(bytes.size()); }
};

static std::uint32_t Id(const char* four) { std::uint32_t v; std::memcpy(&v, four, 4); return v; }

// 0x4D01B0: 1 DIGI, 2 WAV, 0 raw. Its one buffer is compared with "RIFF" after whatever it read last.
static int EngineType(File& f)
{
	std::uint32_t read = 0;
	f.Seek(0); f.Read(&read, 4);
	if (read == Id("DIGI"))
	{
		f.Seek(8); f.Read(&read, 4);
		if (read == Id("HSHD"))
		{
			f.Seek(0x20); f.Read(&read, 4);
			if (read == Id("SDAT")) return 1;
		}
	}
	if (read != Id("RIFF")) return 0;
	f.Seek(8); f.Read(&read, 4);
	return read == Id("WAVE") ? 2 : 0;
}

enum Outcome { kFound, kNotFound, kEnded, kTooLong };
static const char* Name(Outcome o) { return o == kFound ? "found" : o == kNotFound ? "not found" : o == kEnded ? "ended by the guard" : "too long"; }

struct Walk
{
	Outcome outcome = kNotFound;
	std::uint32_t size = 0;       // the chunk's
	std::uint32_t data = 0;       // where its data starts: where the file is left
	std::uint64_t steps = 0;
	bool strayed = false;         // a step the guard ends: back, or past the end of the file
};

static std::uint64_t g_cap = 1u << 20;        // the engine's steps the test waits for: fewer in Fuzz()

// The loop as the engine has it, `guarded` with SoundGuard's Step at its head.
static Walk Walked(File& f, std::uint32_t want, bool guarded)
{
	Walk w;
	std::uint32_t riff = 0, read = 0, size = 0;
	f.Seek(4); f.Read(&riff, 4);
	const std::uint32_t end = riff + 8;
	f.Seek(12); f.Read(&read, 4); f.Read(&size, 4);
	std::uint32_t data = 0x14;
	while (read != want)
	{
		const std::uint32_t next = data + size;
		if (next < end && !WavFile::Goes(data - 8, next, f.Length()))
		{
			w.strayed = true;
			if (guarded) { w.outcome = kEnded; return w; }
		}
		f.Seek(next);
		data += size;
		if (data >= end) { w.outcome = kNotFound; return w; }
		f.Read(&read, 4); f.Read(&size, 4);
		data += 8;
		if (++w.steps >= g_cap) { w.outcome = kTooLong; return w; }
	}
	w.outcome = kFound; w.size = size; w.data = f.at;
	return w;
}

// What 0x4D02A0 hands DirectSound, or why it hands nothing.
struct Load
{
	int type = 0;
	std::string fault;            // empty: a buffer is made
	Walk fmt, data;
	std::uint32_t size = 0, rate = 0, bits = 0, channels = 0, at = 0;
	bool operator==(const Load& o) const
	{
		return type == o.type && fault == o.fault && size == o.size && rate == o.rate && bits == o.bits && channels == o.channels && at == o.at;
	}
};

static Load Loaded(const Bytes& bytes, bool guarded)
{
	File f(bytes);
	Load l;
	l.type = EngineType(f);
	if (l.type == 0) { l.size = f.Length(); l.rate = 0x2B11; l.bits = 8; l.channels = 1; return l; }
	if (l.type == 1)
	{
		std::uint32_t rate = 0;
		f.Seek(0x16); f.Read(&rate, 4);
		l.rate = rate == 0x2AF8 ? 0x2B11 : rate;
		l.size = f.Length() - 0x28; l.bits = 8; l.channels = 1; l.at = 0x28;
		return l;
	}
	l.fmt = Walked(f, 0x20746D66u, guarded);          // "fmt "
	if (l.fmt.outcome != kFound || l.fmt.size < 0x10) { l.fault = l.fmt.outcome == kFound ? "fmt shorter than 16" : std::string("fmt ") + Name(l.fmt.outcome); return l; }
	std::uint8_t format[16] = {};
	f.Read(format, 16);
	l.channels = format[2] | format[3] << 8;
	std::memcpy(&l.rate, format + 4, 4);
	l.bits = format[14] | format[15] << 8;
	l.data = Walked(f, 0x61746164u, guarded);         // "data"
	if (l.data.outcome != kFound || static_cast<std::int32_t>(l.data.size) <= 0) { l.fault = l.data.outcome == kFound ? "data of no size" : std::string("data ") + Name(l.data.outcome); return l; }
	l.size = l.data.size; l.at = l.data.data;
	return l;
}

// ---- files ----

static void Put(Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }
static void Put(Bytes& b, const char* four) { b.insert(b.end(), four, four + 4); }

static Bytes Format(std::uint16_t channels, std::uint32_t rate, std::uint16_t bits)
{
	Bytes f;
	const std::uint16_t align = static_cast<std::uint16_t>(channels * bits / 8);
	const std::uint16_t words[] = { 1, channels };
	for (auto w : words) { f.push_back(w & 0xFF); f.push_back(w >> 8); }
	Put(f, rate); Put(f, rate * align);
	f.push_back(align & 0xFF); f.push_back(align >> 8); f.push_back(bits & 0xFF); f.push_back(bits >> 8);
	return f;
}

struct Chunk { std::string id; std::uint32_t size; Bytes body; };

static Bytes Wav(const std::vector<Chunk>& chunks, long riff = -1)
{
	Bytes b;
	Put(b, "RIFF"); Put(b, 0u); Put(b, "WAVE");
	for (const Chunk& c : chunks) { Put(b, c.id.c_str()); Put(b, c.size); b.insert(b.end(), c.body.begin(), c.body.end()); }
	const std::uint32_t r = riff < 0 ? static_cast<std::uint32_t>(b.size() - 8) : static_cast<std::uint32_t>(riff);
	std::memcpy(&b[4], &r, 4);
	return b;
}

static Chunk Fmt() { return { "fmt ", 16, Format(1, 22050, 16) }; }
static Chunk Data(std::uint32_t n) { return { "data", n, Bytes(n, 0x80) }; }

// ---- tests ----

static void Same(const Bytes& file, const char* what)
{
	const Load stock = Loaded(file, false), guarded = Loaded(file, true);
	CHECK(stock == guarded, "%s: the guard changed it (%s / %s)", what, stock.fault.c_str(), guarded.fault.c_str());
}

static void TestWhole()
{
	Same(Wav({ Fmt(), Data(100) }), "plain");
	Same(Wav({ { "LIST", 26, Bytes(26, 'x') }, Fmt(), { "fact", 4, Bytes(4, 0) }, Data(1000) }), "chunks before");
	Same(Wav({ Fmt(), { "LIST", 3, Bytes(3, 'x') }, Data(10) }), "odd chunk, unpadded as the engine reads");
	Same(Wav({ Fmt(), { "LIST", 3, Bytes(4, 'x') }, Data(10) }), "odd chunk, padded");
	Same(Wav({ Fmt(), Data(100) }, 0x7FFFFFF0), "riff size too big");
	Same(Wav({ Fmt(), { "data", 1000, Bytes(10, 0) } }), "data cut short");
	Same(Wav({ { "fmt ", 40, Bytes(40, 1) }, Data(4) }), "long fmt");
	const Load l = Loaded(Wav({ Fmt(), Data(100) }), true);
	CHECK(l.fault.empty() && l.size == 100 && l.rate == 22050 && l.bits == 16 && l.channels == 1 && l.at == 44, "plain: %s", l.fault.c_str());
}

// Each damaged file: what the engine did, and that the guard ends it at once with no sound.
static void Damaged(const char* what, const Bytes& file, Outcome stock)
{
	const Load s = Loaded(file, false), g = Loaded(file, true);
	const Outcome so = s.fmt.outcome == kFound ? s.data.outcome : s.fmt.outcome;
	const Outcome go = g.fmt.outcome == kFound ? g.data.outcome : g.fmt.outcome;
	CHECK(so == stock, "%s: the engine %s, not %s", what, Name(so), Name(stock));
	CHECK(go == kEnded && !g.fault.empty(), "%s: guarded %s", what, Name(go));
	CHECK(g.fmt.steps + g.data.steps <= file.size(), "%s: %llu steps", what, static_cast<unsigned long long>(g.fmt.steps + g.data.steps));
}

static void TestDamage()
{
	Damaged("a size of -8", Wav({ { "JUNK", 0xFFFFFFF8u, {} }, Fmt(), Data(8) }), kTooLong);
	Damaged("a loop of two", Wav({ Fmt(), { "JUNK", 0, {} }, { "LIST", 0xFFFFFFF0u, {} }, Data(8) }), kTooLong);
	Damaged("steps of 8 past the end", Wav({ Fmt(), { "JUNK", 0, {} } }, 0xFFFFFFF0), kTooLong);
	Damaged("a size past the end", Wav({ Fmt(), { "JUNK", 0x10000, {} } }, 0x7FFFFFF0), kNotFound);
	Damaged("a size past the end, round 4 GB", Wav({ Fmt(), { "JUNK", 0x10000, {} } }, 0xFFFFFFF0), kTooLong);
	// Found by the engine by a step back.
	{
		Bytes b = Wav({ Fmt(), { "JUNK", 8, Bytes(8, 0) }, { "LIST", 0xFFFFFFF0u, {} } });
		const std::uint32_t at = 12 + 8 + 16 + 8;          // the JUNK's body: made a "data" header
		std::memcpy(&b[at], "data", 4); const std::uint32_t one = 1; std::memcpy(&b[at + 4], &one, 4);
		Damaged("a step back", b, kFound);
	}
	// A header that is half in the file: its part read, the rest left as before, as by the engine.
	{
		Bytes b = Wav({ Fmt(), { "JUNK", 0, {} } });
		b.resize(b.size() - 2);
		Same(b, "a header cut short");
	}
}

static void Fuzz(std::mt19937& random, unsigned seed, int rounds)
{
	const char* ids[] = { "fmt ", "data", "LIST", "JUNK", "fact", "\0\0\0\0" };
	const std::uint32_t sizes[] = { 0, 1, 3, 4, 8, 16, 0xFFFFFFF8u, 0xFFFFFFF0u, 0xFFFFFFF9u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
	std::map<std::string, int> seen;
	g_cap = 1u << 12;
	for (int round = 0; round < rounds; ++round)
	{
		std::vector<Chunk> chunks;
		const int n = random() % 6;
		for (int i = 0; i < n; ++i)
		{
			Chunk c;
			c.id = std::string(ids[random() % 6], 4);
			const std::uint32_t body = random() % 40;
			c.size = random() % 3 ? body : sizes[random() % (sizeof(sizes) / sizeof(*sizes))];
			c.body.resize(body);
			for (auto& x : c.body) x = static_cast<std::uint8_t>(random());
			if (c.id == "fmt " && random() % 2) { c.body = Format(1 + random() % 2, 11025 * (1 + random() % 4), 8 << (random() % 2)); c.size = 16; }
			chunks.push_back(c);
		}
		const long riff = random() % 3 ? -1 : static_cast<long>(random() % 2 ? 0xFFFFFFF0u : random() % 200);
		Bytes b = Wav(chunks, riff);
		if (random() % 4 == 0 && b.size() > 12) b.resize(12 + random() % (b.size() - 12));
		for (int k = random() % 3; k > 0 && b.size() > 12; --k) b[12 + random() % (b.size() - 12)] = static_cast<std::uint8_t>(random());

		const Load s = Loaded(b, false), g = Loaded(b, true);
		CHECK(g.fmt.steps + g.data.steps <= b.size(), "seed %u round %d: %llu guarded steps in %zu bytes", seed, round,
			static_cast<unsigned long long>(g.fmt.steps + g.data.steps), b.size());
		const bool strayed = s.fmt.strayed || s.data.strayed;
		if (!strayed)
			CHECK(s == g, "seed %u round %d: the guard changed a walk that keeps forward (%s / %s)", seed, round, s.fault.c_str(), g.fault.c_str());
		else
			CHECK(g.fault.find("ended by the guard") != std::string::npos, "seed %u round %d: strayed, guarded %s", seed, round, g.fault.c_str());
		if (s.fault.find("too long") != std::string::npos)
			CHECK(strayed, "seed %u round %d: the engine walked long with no step the guard ends", seed, round);
		++seen[s.fault.empty() ? std::string("played") : s.fault + (strayed ? " (strayed)" : "")];
	}
	for (const auto& kv : seen) std::printf("  engine: %-36s %d\n", kv.first.c_str(), kv.second);
}

static int RunFiles(int count, char** paths)
{
	std::map<std::string, int> kinds;
	for (int i = 0; i < count; ++i)
	{
		FILE* in = std::fopen(paths[i], "rb");
		if (!in) { CHECK(false, "%s: cannot open", paths[i]); continue; }
		Bytes b;
		for (int c; (c = std::fgetc(in)) != EOF; ) b.push_back(static_cast<std::uint8_t>(c));
		std::fclose(in);
		const Load s = Loaded(b, false), g = Loaded(b, true);
		CHECK(s == g, "%s: the guard changed it (%s / %s)", paths[i], s.fault.c_str(), g.fault.c_str());
		CHECK(!s.fmt.strayed && !s.data.strayed, "%s: a step the guard ends", paths[i]);
		char kind[96];
		std::snprintf(kind, sizeof(kind), "type %d %s%s", s.type, s.fault.empty() ? "played" : s.fault.c_str(),
			s.type == 2 && s.fault.empty() ? (" " + std::to_string(s.channels) + "ch " + std::to_string(s.bits) + "bit").c_str() : "");
		++kinds[kind];
	}
	for (const auto& kv : kinds) std::printf("  %-40s %d\n", kv.first.c_str(), kv.second);
	std::printf(g_failures ? "%d files, %d FAILED\n" : "%d files, all read as before\n", count, g_failures);
	return g_failures ? 1 : 0;
}

int main(int argc, char** argv)
{
	if (argc > 1 && !std::strcmp(argv[1], "--files")) return RunFiles(argc - 2, argv + 2);
	const unsigned seed = argc > 1 ? std::atoi(argv[1]) : 1;
	std::mt19937 random(seed);
	TestWhole();
	TestDamage();
	Fuzz(random, seed, argc > 2 ? std::atoi(argv[2]) : 20000);
	std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
	return g_failures ? 1 : 0;
}
