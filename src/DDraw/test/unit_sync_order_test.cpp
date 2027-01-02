// Offline test of UnitSyncOrder.h: what the others need most goes first, every unit gets its turn, and no
// message is longer than it may be.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined unit_sync_order_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 unit_sync_order_test.cpp
//
// Units change course at random while messages are sent, one a tick, with entries of any size the engine
// writes. The engine's own list (0x48B766..0x48B80E: from the first slot, until 0x200 bytes) runs beside
// it on the same units: it has to starve the high slots here, or the test shows nothing.

#include "../UnitSyncOrder.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

typedef std::uint32_t u32;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static const u32 kHeadBits = 8 + 16 + 32;

struct Army
{
	std::vector<u32> since;       // the tick a unit's course changed, + 1; 0 = nothing to send
	std::vector<bool> air;
	std::vector<UnitSyncOrder::Kind> what;      // what has changed, the most of it
	std::vector<u32> waited;
	u32 longest = 0, longestAir = 0;    // wait of a unit that was sent
	explicit Army(u32 slots) : since(slots, 0), air(slots, false),
		what(slots, UnitSyncOrder::kNothing), waited(slots, 0) {}
};

static u32 PayloadBits(bool air, std::mt19937& rng)
{
	if (!air)
		return 1 + 2 + 32 * (rng() % 4);                  // 0x44F4A0
	const u32 kind = rng() % 3;
	if (kind == 0)
		return 2 + 2;
	if (kind == 2)
		return 2 + 1 + 6 * 32 + (rng() % 2) * 16 + 2;     // 0x44E930
	const u32 flags = rng();                              // 0x44DDC0
	return 2 + 8 + (flags & 1 ? 32 : 0) + (flags & 2 ? 16 : 0) + (flags & 4 ? 16 : 0) + (flags & 8 ? 16 : 0) + (flags & 16 ? 96 : 0) + 2;
}

static void Sent(Army& a, u32 slot, u32 tick)
{
	a.longest = std::max(a.longest, tick + 1 - a.since[slot]);
	if (a.air[slot])
		a.longestAir = std::max(a.longestAir, tick + 1 - a.since[slot]);
	a.since[slot] = 0;
	a.what[slot] = UnitSyncOrder::kNothing;
	a.waited[slot] = 0;
}

// As UnitSyncTurns.cpp does it, once a tick.
static UnitSyncOrder::Kind KindOf(Army& a, u32 slot)
{
	return a.what[slot] == UnitSyncOrder::kNothing ? a.what[slot] : UnitSyncOrder::WithWait(a.what[slot], a.waited[slot]);
}

// What a unit still waiting has waited is a wait too.
static u32 Longest(const Army& a, u32 tick, bool airOnly)
{
	u32 most = airOnly ? a.longestAir : a.longest;
	for (u32 slot = 0; slot < a.since.size(); ++slot)
		if (a.since[slot] && (a.air[slot] || !airOnly))
			most = std::max(most, tick + 1 - a.since[slot]);
	return most;
}

static const u32 kLimit = UnitSyncOrder::kMostBytes * 8;

static void Bounds()
{
	// By hand: 7680 bits less both types, the largest entry (229) and the largest end (228).
	CHECK(UnitSyncOrder::HasRoom(7680 - 229 - 228 - 18 - 1, 9, kLimit), "the last bit of room");
	CHECK(!UnitSyncOrder::HasRoom(7680 - 229 - 228 - 18, 9, kLimit), "one bit past the room");
	CHECK(UnitSyncOrder::HasRoom(kHeadBits, 17, kLimit), "an empty message takes an entry of the most unit types");
}

int main(int argc, char** argv)
{
	std::mt19937 rng(argc > 1 ? std::atoi(argv[1]) : 1);
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 25;
	Bounds();

	u32 mostBits = 0, starved = 0, waits = 0, stockWaits = 0;
	for (int round = 0; round < rounds; ++round)
	{
		const u32 limits[] = { 1, 20, 250, 500, 1500, 6553 };
		const bool fleet = round == 0;                                // nothing but aircraft, more of them than a message holds
		const u32 slots = fleet ? 6553 : limits[rng() % 6], typeBits = 1 + rng() % 17, ticks = 2 * slots + 200;
		const u32 changing = fleet || rng() % 4 ? 1 + slots / 20 : slots;      // course changes a tick
		// When nobody learns of ground units from the list, those that have waited long have no share before the aircraft
		const bool groundReads = !fleet && rng() % 2;
		const u32 oneIn = fleet ? 1 : 8;                              // so many flies
		Army ours(slots), stock(slots);
		for (u32 s = 0; s < slots; ++s)
			ours.air[s] = stock.air[s] = rng() % oneIn == 0;
		u32 next[UnitSyncOrder::kKinds];                              // as another game left it
		for (u32& n : next)
			n = rng() % 8000;

		for (u32 tick = 0; tick < ticks; ++tick)
		{
			for (u32 k = 0; k < changing; ++k)
			{
				const u32 s = changing == slots ? k : rng() % slots;
				const UnitSyncOrder::Kind what = ours.air[s] ? UnitSyncOrder::kAir : static_cast<UnitSyncOrder::Kind>(UnitSyncOrder::kHeldUp + rng() % 3);
				// A repeat has nothing new to say, so it has no wait
				if (!ours.since[s] && what != UnitSyncOrder::kRepeat) ours.since[s] = tick + 1;
				ours.what[s] = std::min(ours.what[s], what);
				if (!stock.since[s]) stock.since[s] = tick + 1;
			}

			std::vector<UnitSyncOrder::Kind> kinds(slots);
			for (u32 s = 0; s < slots; ++s)
				kinds[s] = KindOf(ours, s);
			// The order of the kinds: those that have waited long come first, for a quarter, and again after the aircraft
			const auto rank = [](UnitSyncOrder::Kind k) { return k == UnitSyncOrder::kLate ? 2 : k == UnitSyncOrder::kAir ? 1 : k + 1; };
			u32 bits = kHeadBits, entries = 0, lateFirst = 0;
			int lastRank = 0;
			std::vector<bool> seen(slots, false);
			UnitSyncOrder::Fill(slots, next, typeBits,
				[&](u32 s) { return kinds[s]; },
				[&] { return bits; },
				[&](u32 s)
				{
					const bool first = kinds[s] == UnitSyncOrder::kLate && !lastRank;
					const int now = first ? 0 : rank(kinds[s]);
					CHECK(!seen[s] && now >= lastRank, "slot %u out of turn", s);
					seen[s] = true;
					lastRank = now;
					++entries;
					const u32 payload = PayloadBits(ours.air[s], rng);
					CHECK(16 + payload <= UnitSyncOrder::kMostEntryBits, "an entry of %u bits", 16 + payload);
					bits += 16 + typeBits + payload;
					if (first)
						lateFirst = bits;
					if (ours.since[s])
						Sent(ours, s, tick);
					ours.what[s] = kinds[s] == UnitSyncOrder::kAir ? UnitSyncOrder::kAirAgain : UnitSyncOrder::kNothing;
					kinds[s] = UnitSyncOrder::kNothing;
				}, kLimit, groundReads ? 25 : 0);
			int left = 100;                 // the first in rank of the units left out
			for (u32 s = 0; s < slots; ++s)
				if (kinds[s] != UnitSyncOrder::kNothing)
					left = std::min(left, rank(kinds[s]));
			CHECK(left >= lastRank, "rank %d was sent before rank %d", lastRank, left);
			CHECK(entries || left == 100, "nothing was sent");
			if (left == 1)
				CHECK(lateFirst < kHeadBits + kLimit / 4 + 229 + typeBits, "%u bits before the aircraft", lateFirst);
			bits += 16 + 1 + typeBits + 211;
			CHECK(bits < kLimit, "a message of %u bits", bits);
			mostBits = std::max(mostBits, bits);

			u32 stockBits = kHeadBits;
			for (u32 s = 0; s < slots; ++s)
				if (stock.since[s])
				{
					stockBits += 16 + typeBits + PayloadBits(stock.air[s], rng);
					Sent(stock, s, tick);
					if ((stockBits + 7) / 8 >= 0x200) break;
				}
		}

		// Once it has waited long, no unit waits for more than one round of the slots: fewer ticks than quarters of a
		// message needed to send every slot once at the largest entry, and one for the tick the round began in. Without that
		// share an aircraft has the whole message.
		const u32 perMessage = (kLimit - kHeadBits) / (groundReads ? 4 : 1) / (229 + typeBits);
		const u32 wait = Longest(ours, ticks, !groundReads), bound = UnitSyncOrder::kLongWait + slots / perMessage + 2, stockWait = Longest(stock, ticks, false);
		CHECK(wait <= bound, "%u slots, %u changes a tick: a wait of %u ticks, more than %u", slots, changing, wait, bound);
		waits = std::max(waits, wait);
		stockWaits = std::max(stockWaits, stockWait);
		starved += stockWait > slots;
	}
	CHECK(starved > 0, "the engine's own list starved nobody: the test is too easy");
	std::printf("%d games: the largest message %u bytes, the longest wait %u ticks (the engine's list %u); "
		"the engine's list starved units in %u games. %s\n",
		rounds, (mostBits + 7) / 8, waits, stockWaits, starved, g_failures ? "FAILED" : "passed");
	return g_failures != 0;
}
