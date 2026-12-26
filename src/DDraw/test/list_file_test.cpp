// Offline test of ListFile.h: a list of unit limits is read no further than its file, and a whole one gives the
// limits the engine gives.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined list_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 list_file_test.cpp
//   ./t --files FILE...     each is a real list: whole, and the same limits as from the engine
//   ./t --damaged FILE...   each a damaged list: what is taken from it
//
// EngineLoad() is the engine's 0x44B140: fread of 4 bytes `count` times, leaving what was there at the end of the
// file, and the two linear searches for each entry. Where every value it applies was read, Load() must give the
// same rows.

#include "../ListFile.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

struct Units
{
	std::vector<std::uint32_t> key;        // a unit's key, one a unit
	std::vector<std::int32_t> rowUnit;     // a row's unit, one a unit
	std::vector<std::int32_t> limit;       // a row's limit
};

struct Stream
{
	const Bytes& bytes;
	std::size_t at;
	std::size_t Read(void* out, std::size_t n)
	{
		const std::size_t got = (std::min)(n, bytes.size() - at);
		if (got) std::memcpy(out, bytes.data() + at, got);
		at += got;
		return got;
	}
};

// False when it applied a value it never read (from its stack, or the entry before again).
static bool EngineLoad(const Bytes& f, Units& u)
{
	Stream s{ f, 0 };
	std::int32_t count = 0x7EEEEEEE;       // its stack, unread
	bool countRead = s.Read(&count, 4) == 4;
	if (!countRead) return false;
	std::uint32_t key = 0; std::int32_t value = 0;
	bool keyRead = false, valueRead = false;
	bool defined = true;
	for (std::int32_t i = 0; i < count; ++i)
	{
		std::uint8_t b[4];
		if (s.Read(b, 4) == 4) { std::memcpy(&key, b, 4); keyRead = true; } else keyRead = false;
		if (s.Read(b, 4) == 4) { std::memcpy(&value, b, 4); valueRead = true; } else valueRead = false;
		if (!keyRead || !valueRead) { defined = false; break; }   // from here on it applies what it did not read
		const int units = static_cast<int>(u.key.size());
		if (units <= 1) continue;
		int unit = 1;
		while (unit < units && u.key[unit] != key) ++unit;
		if (unit == units) continue;
		for (int row = 0; row < units; ++row)
			if (u.rowUnit[row] == unit) { u.limit[row] = value; break; }
	}
	return defined;
}

static ListFile::Fault Load(const Bytes& f, Units& u)
{
	const auto rowOfKey = ListFile::RowsOfKeys(static_cast<int>(u.key.size()),
		[&u](int unit) { return u.key[unit]; }, [&u](int row) { return u.rowUnit[row]; });
	Stream s{ f, 0 };
	return ListFile::Read([&s](void* out, std::size_t n) { return s.Read(out, n); },
		[&](const ListFile::Entry& e)
		{
			const auto found = rowOfKey.find(e.key);
			if (found != rowOfKey.end() && found->second >= 0) u.limit[found->second] = e.limit;
		});
}

static void Put(Bytes& f, std::uint32_t v) { for (int i = 0; i < 4; ++i) f.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }

// The engine's save (0x44B230): units-1, then for each unit from 1 with a row, its key and the row's limit.
static Bytes Save(const Units& u)
{
	Bytes f;
	Put(f, static_cast<std::uint32_t>(u.key.size() - 1));
	for (std::size_t unit = 1; unit < u.key.size(); ++unit)
		for (std::size_t row = 0; row < u.rowUnit.size(); ++row)
			if (u.rowUnit[row] == static_cast<std::int32_t>(unit)) { Put(f, u.key[unit]); Put(f, u.limit[row]); break; }
	return f;
}

static Units RandomUnits(std::mt19937& r)
{
	Units u;
	const int n = static_cast<int>(r() % 40);
	for (int i = 0; i < n; ++i)
	{
		u.key.push_back(r() % 4 ? r() : r() % 8);                 // some the same
		u.rowUnit.push_back(r() % 6 ? static_cast<std::int32_t>(r() % (n + 2)) - 1 : static_cast<std::int32_t>(r()));
		u.limit.push_back(static_cast<std::int32_t>(r() % 102) - 1);
	}
	return u;
}

static void Round(std::mt19937& r)
{
	const Units u = RandomUnits(r);
	Bytes f;
	switch (r() % 4)
	{
	case 0: f = Save(u); break;                                     // as the engine writes it
	case 1:                                                          // keys some units have, any limits and count
	{
		const std::uint32_t entries = r() % 64;
		Put(f, r() % 3 ? entries : static_cast<std::uint32_t>(r()));
		for (std::uint32_t i = 0; i < entries; ++i)
		{
			Put(f, u.key.empty() || r() % 5 == 0 ? r() : u.key[r() % u.key.size()]);
			Put(f, r() % 3 ? static_cast<std::uint32_t>(r() % 102) - 1 : static_cast<std::uint32_t>(r()));
		}
		break;
	}
	default: f = Save(u); for (auto& b : f) if (r() % 16 == 0) b = static_cast<std::uint8_t>(r());
	}
	if (r() % 3 == 0) f.resize(r() % (f.size() + 1));               // short
	if (r() % 5 == 0) for (int i = r() % 9; i > 0; --i) f.push_back(static_cast<std::uint8_t>(r()));

	Units mine = u, engine = u;
	const ListFile::Fault fault = Load(f, mine);
	std::int32_t count = 0;
	if (f.size() >= 4) std::memcpy(&count, f.data(), 4);
	const std::int64_t whole = f.size() >= 4 ? static_cast<std::int64_t>((f.size() - 4) / 8) : 0;
	CHECK(fault == (f.size() < 4 ? ListFile::kNoCount : count > whole ? ListFile::kShort : ListFile::kWhole),
		"fault %d for %zu bytes, count %d", fault, f.size(), count);
	if (f.size() >= 4 && count <= whole)                             // every value the engine applies was read
	{
		CHECK(EngineLoad(f, engine), "the engine read past a whole file");
		CHECK(mine.limit == engine.limit, "limits differ from the engine's (%zu bytes, count %d)", f.size(), count);
	}
	else if (f.size() >= 4)                                          // the same as the engine for the whole entries
	{
		Bytes cut(f.begin(), f.begin() + 4 + whole * 8);
		const std::int32_t c = static_cast<std::int32_t>(whole);
		std::memcpy(cut.data(), &c, 4);
		Units cutEngine = u;
		EngineLoad(cut, cutEngine);
		CHECK(mine.limit == cutEngine.limit, "short file: limits differ from the engine's for its whole entries");
	}
	else
		CHECK(mine.limit == u.limit, "a file without a count changed limits");
}

static Bytes ReadFile(const char* path)
{
	std::ifstream in(path, std::ios::binary);
	return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Each a real list: whole, and the same limits as the engine's for units with the keys it names, in order.
static int RunFiles(int count, char** paths)
{
	for (int i = 0; i < count; ++i)
	{
		const Bytes f = ReadFile(paths[i]);
		Units u;
		u.key.push_back(0); u.rowUnit.push_back(0); u.limit.push_back(-1);
		for (std::size_t at = 4; at + 8 <= f.size(); at += 8)
		{
			std::uint32_t key; std::memcpy(&key, f.data() + at, 4);
			u.key.push_back(key);
			u.rowUnit.push_back(static_cast<std::int32_t>(u.key.size() - 1));
			u.limit.push_back(-1);
		}
		Units mine = u, engine = u;
		const ListFile::Fault fault = Load(f, mine);
		CHECK(fault == ListFile::kWhole, "%s: fault %d", paths[i], fault);
		CHECK(EngineLoad(f, engine) && mine.limit == engine.limit, "%s: not as the engine", paths[i]);
		std::printf("%s: %zu entries %s\n", paths[i], u.key.size() - 1, fault == ListFile::kWhole ? "whole" : "DAMAGED");
	}
	std::printf("%s\n", g_failures ? "FAILED" : "all passed");
	return g_failures ? 1 : 0;
}

// Each a damaged list: what is taken from it, without a crash or a read past it.
static int RunDamaged(int count, char** paths)
{
	for (int i = 0; i < count; ++i)
	{
		const Bytes f = ReadFile(paths[i]);
		std::size_t taken = 0;
		Stream s{ f, 0 };
		const ListFile::Fault fault = ListFile::Read([&s](void* out, std::size_t n) { return s.Read(out, n); },
			[&taken](const ListFile::Entry&) { ++taken; });
		static const char* const kName[] = { "whole", "short", "no count" };
		std::printf("%s: %zu bytes, %s, %zu entries taken\n", paths[i], f.size(), kName[fault], taken);
	}
	return 0;
}

int main(int argc, char** argv)
{
	if (argc > 1 && !std::strcmp(argv[1], "--files")) return RunFiles(argc - 2, argv + 2);
	if (argc > 1 && !std::strcmp(argv[1], "--damaged")) return RunDamaged(argc - 2, argv + 2);
	const unsigned seed = argc > 1 ? static_cast<unsigned>(std::strtoul(argv[1], nullptr, 10)) : 1u;
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 200000;
	std::mt19937 r(seed);
	for (int i = 0; i < rounds && g_failures < 20; ++i) Round(r);

	// A count of two billion and four bytes more: the engine searched the units two billion times.
	{
		Bytes f; Put(f, 0x7FFFFFFFu); Put(f, 1u);
		Units u = RandomUnits(r), before = u;
		CHECK(Load(f, u) == ListFile::kShort && u.limit == before.limit, "huge count");
	}
	// A negative count: nothing, as the engine (jle at 0x44B173).
	{
		Bytes f; Put(f, 0x80000000u); Put(f, 1u); Put(f, 5u);
		Units u = RandomUnits(r), before = u;
		CHECK(Load(f, u) == ListFile::kWhole && u.limit == before.limit, "negative count");
	}
	std::printf("seed %u, %d rounds: %s\n", seed, rounds, g_failures ? "FAILED" : "all passed");
	return g_failures ? 1 : 0;
}
