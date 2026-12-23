// Offline test of PlayerInfoRules.h: whatever a player tells, what comes out of it fits where the engine
// puts it, and what the engine can use comes out as it went in.
//
//   g++ -std=c++14 -O1 -g -Wall -fsanitize=address,undefined player_info_rules_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 player_info_rules_test.cpp
//
// The engine's arithmetic (EngineRecords, the ten colours, the five sides, the texts) is written here from
// the disassembly with its own numbers, on purpose: do not "tidy" it by using the header's constants.

#include "../PlayerInfoRules.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

using namespace PlayerInfoRules;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static bool OneByte(std::uint8_t) { return false; }
static bool ShiftJis(std::uint8_t c) { return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC); }

template <typename Leads> static std::string Kept(const std::string& name, Leads leads)
{
	std::vector<char> exact(name.c_str(), name.c_str() + name.size() + 1);    // a read past its end is caught
	const std::size_t length = NameLength(exact.data(), 30, leads);
	CHECK(length <= 29, "%zu bytes of a name in a field of 30", length);
	return std::string(exact.data(), length);
}

static void Names()
{
	CHECK(Kept("", OneByte).empty(), "an empty name");
	CHECK(Kept("Commander", OneByte) == "Commander", "a usual name");
	CHECK(Kept(std::string(29, 'x'), OneByte).size() == 29, "the longest name that fits");
	CHECK(Kept(std::string(30, 'x'), OneByte).size() == 29, "one more");
	CHECK(Kept(std::string(1000, 'x'), OneByte).size() == 29, "a long one");
	CHECK(Kept("J\xFCrgen", OneByte) == "J\xFCrgen", "a letter over 0x7F");

	const std::string two = "\x83\x65";                                       // one character of two bytes
	std::string many;
	for (int i = 0; i < 14; ++i) many += two;
	CHECK(Kept(many, ShiftJis) == many, "14 characters of two bytes are 28 bytes");
	CHECK(Kept(many + two, ShiftJis) == many, "the 15th would be cut in two");
	CHECK(Kept("a" + many, ShiftJis) == "a" + many, "29 bytes that end on a whole character");
	CHECK(Kept("a" + many + two, ShiftJis) == "a" + many, "and no more");
	CHECK(Kept("abc\x83", ShiftJis) == "abc\x83", "a first byte at the very end is not read past");

	// The engine prints a name into these, with its own English text around it.
	struct Print { const char* what; std::size_t room, around; };
	const Print prints[] = {
		{ "0x446160, %s %s?", 100, sizeof("Reject ?") },
		{ "0x44726E, 0x448030, %s %s", 100, sizeof(" broke alliance with ") },
		{ "0x486C56, the lead", 100, sizeof(" has taken the lead with -2147483648 kills") },
		{ "0x4504B7, a player lost", 200, sizeof(" has gone to a better place") },
		{ "0x454FE4, disconnected", 240, sizeof("Player  has disconnected") },
		{ "0x455323, modified", 240, sizeof(" has modified his executable.  Game integrity breached.") },
		{ "0x46802E, 0x46878B, the unit's debug line", 128, sizeof("playerno: 255 '' REMOTE - BUILDING\n") },
		{ "0x493977, the list of allies, 30 bytes a player", 30, 1 },
	};
	for (const Print& each : prints)
		CHECK(29 + each.around <= each.room, "%s: %zu bytes in %zu", each.what, 29 + each.around, each.room);
}

static void Info(unsigned seed, int rounds)
{
	std::mt19937 random(seed);
	const auto below = [&random](unsigned n) { return static_cast<unsigned>(random() % n); };

	for (int colour = 0; colour < 256; ++colour)
		for (int side = 0; side < 256; ++side)
			for (int started = 0; started < 2; ++started)
				for (unsigned sides : { 0u, 1u, 2u, 3u, 5u, 9u })
				{
					std::vector<std::uint8_t> now(185, 0), told(185, 0);
					now[0x96] = 7;
					told[0x96] = static_cast<std::uint8_t>(colour);
					told[0x95] = static_cast<std::uint8_t>(side);
					const std::vector<std::uint8_t> sent = told;
					MendInfo(told.data(), now.data(), sides, started != 0);
					const bool goodColour = colour < 10 || (colour == 0xFF && !started);
					const unsigned real = sides < 5 ? sides : 5;
					const bool goodSide = !sides || static_cast<unsigned>(side) < real;
					CHECK(told[0x96] == (goodColour ? colour : 7), "colour %d became %d", colour, told[0x96]);
					CHECK(told[0x95] == (goodSide ? side : 0), "side %d of %u became %d", side, sides, told[0x95]);
					if (goodColour && goodSide)
						CHECK(told == sent, "an honest message was changed");
				}

	for (int round = 0; round < rounds; ++round)
	{
		std::vector<std::uint8_t> now(185), told(185);
		for (std::uint8_t& b : now) b = static_cast<std::uint8_t>(below(256));
		for (std::uint8_t& b : told) b = static_cast<std::uint8_t>(1 + below(255));
		now[0x96] = static_cast<std::uint8_t>(below(10));
		now[0x95] = static_cast<std::uint8_t>(below(2));
		if (below(2)) told[below(kMapNameRoom)] = 0;
		const std::vector<std::uint8_t> sent = told;
		const unsigned mended = MendInfo(told.data(), now.data(), 2, true);
		CHECK(std::memchr(told.data(), 0, kMapNameRoom) != nullptr, "a map name without an end");
		CHECK(told[0x96] < 10, "a colour of %d in play", told[0x96]);
		CHECK(told[0x95] < 2, "a side of %d", told[0x95]);
		for (std::size_t i = 0; i < told.size(); ++i)
			if (i != kMapNameRoom - 1 && i != 0x95 && i != 0x96)
				CHECK(told[i] == sent[i], "byte 0x%zX was changed", i);
		CHECK((mended != 0) == (told != sent), "what was mended is told");
	}
}

// 0x4854EA..0x4854EF: imul dx,dx,0Ah / inc edx, stored as a word.
static unsigned EngineRecords(unsigned limit) { return static_cast<std::uint16_t>(limit * 10 + 1); }

static void Units()
{
	for (unsigned told = 0; told <= 0xFFFF; ++told)
	{
		const unsigned limit = UnitLimit(told);
		CHECK(limit != 0, "a limit of 0 is divided by");
		CHECK(EngineRecords(limit) == limit * 10 + 1, "%u units a player: %u records", limit, EngineRecords(limit));
		if (told != 0 && EngineRecords(told) == told * 10 + 1)
			CHECK(limit == told, "%u units a player are possible and became %u", told, limit);
	}
}

static void Sounds()
{
	for (std::uint32_t count : { 0u, 1u, 255u, 256u })
	{
		CHECK(!SoundExists(count, count), "sound %u of %u", count, count);
		CHECK(count == 0 || SoundExists(count - 1, count), "the last of %u", count);
		CHECK(SoundExists(0xFFFF, count), "none, as the engine sends it");
		for (std::uint32_t id : { 0x100u, 0xFFFEu, 0x10000u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu })
			CHECK(!SoundExists(id, count), "sound 0x%X of %u", id, count);
	}
}

int main(int argc, char** argv)
{
	const unsigned seed = argc > 1 ? static_cast<unsigned>(std::strtoul(argv[1], nullptr, 0)) : 1;
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 200000;
	Names();
	Info(seed, rounds);
	Units();
	Sounds();
	std::printf("%s: seed %u, %d rounds\n", g_failures ? "FAILED" : "ok", seed, rounds);
	return g_failures ? 1 : 0;
}
