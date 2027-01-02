// Offline test of UnitTail.h: what is written is read, from any place a copy may stand at, and nothing else is ever
// taken for a whole list.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined unit_tail_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 unit_tail_test.cpp

#include "../UnitTail.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>

using namespace UnitTail;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static std::mt19937 g_rng;
static int Any(int from, int to) { return from + static_cast<int>(g_rng() % static_cast<unsigned>(to - from + 1)); }

// A path as the engine finds them, mostly; now and then one that starts at the unit's very place, or anything at all.
static Path AnyPath(Place at)
{
	Path p;
	p.points = Any(0, 9) ? 3 : Any(0, 2);
	const int half = Any(0, 1) * 8, kind = Any(0, 19);
	int x = (at.x & ~15) + half, z = (at.z & ~15) + half;
	for (int i = 0; i < p.points; ++i)
	{
		if (!kind)
			x = Any(-32768, 32767), z = Any(-32768, 32767);
		else if (i)
		{
			const int way = Any(0, 7), cells = Any(1, Any(0, 5) ? 12 : 200);
			x += WayX(way) * cells * 16;
			z += WayZ(way) * cells * 16;
		}
		else if (kind == 1)
			x = at.x, z = at.z;
		p.x[i] = static_cast<std::int16_t>(x);
		p.z[i] = static_cast<std::int16_t>(z);
	}
	return p;
}

static std::vector<int> AnySlots(int slots, int about)
{
	std::set<int> some;
	for (int i = Any(0, 2 * about); i > 0; --i)
		some.insert(Any(0, slots - 1));
	return std::vector<int>(some.begin(), some.end());
}

static Changes AnyChanges(int slots, int about, const std::vector<Place>& places, const std::set<int>& far)
{
	Changes c;
	for (int slot : AnySlots(slots, about))
		c.heldUp.push_back({ slot, Any(0, 1) != 0 });
	for (int slot : AnySlots(slots, about))
		c.paths.push_back({ slot, AnyPath(places[slot]), far.count(slot) != 0 });
	return c;
}

static bool Same(const Changes& a, const Changes& b)
{
	bool same = a.heldUp.size() == b.heldUp.size() && a.paths.size() == b.paths.size();
	for (std::size_t i = 0; same && i < a.heldUp.size(); ++i)
		same = a.heldUp[i].slot == b.heldUp[i].slot && a.heldUp[i].held == b.heldUp[i].held;
	for (std::size_t i = 0; same && i < a.paths.size(); ++i)
		same = a.paths[i].slot == b.paths[i].slot && a.paths[i].path == b.paths[i].path;
	return same;
}

static bool Same(const Right& a, const Right& b)
{
	return a.slot == b.slot && a.air == b.air && a.x == b.x && a.z == b.z && a.heading == b.heading && a.speed == b.speed &&
		(!a.air || (a.height == b.height && a.pitch == b.pitch && a.roll == b.roll && a.velX == b.velX && a.velY == b.velY && a.velZ == b.velZ));
}

static void ByHand()
{
	Writer w;
	for (std::uint32_t v : { 0u, 1u, 3u, 4u, 100u, 8192u })
		PutNumber(w, v, 2);
	Reader r(w.Bytes().data(), static_cast<std::uint32_t>(w.Bytes().size()) * 8, 0);
	for (std::uint32_t v : { 0u, 1u, 3u, 4u, 100u, 8192u })
		CHECK(GetNumber(r, 2) == v, "the number %u", v);
	CHECK(r.Ok(), "the numbers were whole");
	w.Clear();
	w.Put(0x3FF, 10);
	w.Cut(3);
	CHECK(w.Bits() == 3 && w.Bytes().size() == 1 && w.Bytes()[0] == 7, "cut to 3 bits");
	CHECK(NearestTo(1000, 1003 & 127, 7) == 1003 && NearestTo(-3, 5 & 127, 7) == 5 && NearestTo(0, -64 & 127, 7) == -64, "the nearest number with those low bits");
}

// Messages that are lost, overtaken or come twice: each tick is stepped once, and nothing old is taken in after something new.
static void Ticks(int rounds)
{
	for (int round = 0; round < rounds; ++round)
	{
		std::vector<std::pair<double, int>> way;
		const int first = Any(0, 5000), lost = Any(0, 3) * 50, late = Any(0, 3) * 50;      // in 1000
		for (int t = 0; t < 400; ++t)
		{
			if (t && Any(0, 999) < lost)
				continue;
			way.push_back({ t + (Any(0, 999) < late ? Any(1, 40) : 0) + 0.5, first + t });
			if (!Any(0, 50))
				way.push_back({ t + Any(0, 30) + 0.7, first + t });
		}
		std::stable_sort(way.begin(), way.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first < b.first; });
		Heard heard;
		int steps = 0, since = -1, last = -1, missed = 0;
		for (const auto& m : way)
		{
			if (!heard.Next(m.second, missed))
			{
				CHECK(m.second <= last, "tick %d was dropped, and the last one was %d", m.second, last);
				continue;
			}
			CHECK(m.second > last, "tick %d was taken in after %d", m.second, last);
			if (since < 0)
				since = m.second;
			else if (m.second - last - 1 > Heard::kMostMissed)
				steps += m.second - last - 1 - Heard::kMostMissed;      // too many to make up
			last = m.second;
			steps += missed + 1;
			if (m.second == since || Any(0, 3))                         // none when he has nothing to say
				heard.WithTail(m.second);
		}
		CHECK(steps == last - since + 1, "%d steps in the %d ticks from %d on", steps, last - since + 1, since);
	}
	Heard heard;
	int missed = 7;
	CHECK(heard.Next(5, missed) && !missed && heard.Next(3, missed) && !heard.Any(), "an older version's are all taken in");
	heard.WithTail(1000);
	CHECK(heard.Next(0x7FFFFFFF, missed) && missed == Heard::kMostMissed && heard.Next(1001, missed) && !missed && heard.Next(1003, missed) && missed == 1, "one wrong tick, and on");
	CHECK(heard.Next(-5, missed) && !missed && heard.Any(), "no tick at all");
}

int main(int argc, char** argv)
{
	g_rng.seed(argc > 1 ? std::atoi(argv[1]) : 1);
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 3000;
	ByHand();
	Ticks(rounds / 10);

	double pathBits = 0, heldBits = 0;
	long paths = 0, held = 0, cut = 0, junk = 0, left = 0;
	for (int round = 0; round < rounds; ++round)
	{
		const int slots = std::vector<int>{ 20, 250, 1500, 6553, kMostSlots }[Any(0, 4)], about = Any(0, 40);
		std::vector<Place> mine(slots), theirs(slots);
		for (int s = 0; s < slots; ++s)
		{
			mine[s] = { Any(0, 16000), Any(0, 16000) };
			theirs[s] = { mine[s].x + Any(-255, 255), mine[s].z + Any(-255, 255) };     // a copy a long way off
		}
		std::set<int> far;                  // whose copies may be anywhere: their paths are told whole
		for (int s = 0; s < slots; s += Any(1, 8))
		{
			far.insert(s);
			theirs[s] = { Any(-32768, 32767), Any(-32768, 32767) };
		}
		const auto here = [&](int slot) { return mine[slot]; };
		const auto there = [&](int slot) { return slot < slots ? theirs[slot] : Place{ 0, 0 }; };

		Tail said;
		said.now = AnyChanges(slots, about, mine, far);
		if (Any(0, 3))
			said.before = AnyChanges(slots, about, mine, far);
		for (int slot : AnySlots(slots, 5))
			said.rights.push_back({ slot, Any(0, 1) != 0, static_cast<std::int32_t>(g_rng()), static_cast<std::int32_t>(g_rng()),
				static_cast<std::uint16_t>(g_rng()), static_cast<std::int32_t>(g_rng()), static_cast<std::int32_t>(g_rng()),
				static_cast<std::uint16_t>(g_rng()), static_cast<std::uint16_t>(g_rng()),
				Any(-(1 << 23), (1 << 23) - 1), Any(-(1 << 23), (1 << 23) - 1), Any(-(1 << 20), 1 << 20) });

		// With the last tick's changes, unless they have no room
		Writer w, alone;
		PutBoth(alone, said.now, nullptr, here, 0);
		PutBoth(w, said.now, &said.before, here, ~0u);
		const std::uint32_t nowEnds = alone.Bits() - 1, all = w.Bits(), most = all + Any(-40, 120);
		w.Clear();
		PutBoth(w, said.now, &said.before, here, most);
		CHECK(w.Bits() == (all <= most ? all : nowEnds + 1), "%u bits written of %u, with room for %u", w.Bits(), all, most);
		if (all > most)
		{
			++left;
			CHECK(w.Bytes() == alone.Bytes(), "something is left of the last tick's changes");
			said.before = Changes();
		}
		const std::uint32_t changesEnd = w.Bits();
		PutRights(w, said.rights);
		CHECK(w.Bits() - changesEnd <= 24 + said.rights.size() * kAirRightBits, "%zu units put right in %u bits", said.rights.size(), w.Bits() - changesEnd);

		Tail heard;
		const std::vector<std::uint8_t>& bytes = w.Bytes();
		CHECK(Get(bytes.data(), static_cast<std::uint32_t>(bytes.size()), there, heard), "it was not read");
		CHECK(Same(said.now, heard.now), "this tick's changes");
		CHECK(Same(said.before, heard.before), "the last tick's changes");
		CHECK(said.rights.size() == heard.rights.size(), "%zu put right, %zu read", said.rights.size(), heard.rights.size());
		for (std::size_t i = 0; i < said.rights.size() && i < heard.rights.size(); ++i)
			CHECK(Same(said.rights[i], heard.rights[i]), "the unit put right in slot %d", said.rights[i].slot);

		// What a path and a bit cost, for the record
		if (slots == 1500 && said.now.paths.size() > 10)
		{
			Writer one;
			PutList(one, said.now.heldUp, [&](const HeldUp& u) { one.Put(u.held, 1); });
			heldBits += one.Bits(), held += said.now.heldUp.size();
			pathBits += nowEnds - 8 - one.Bits(), paths += said.now.paths.size();
		}

		// Cut off anywhere: a list is whole and right, or it is empty
		std::vector<std::uint8_t> part(bytes.begin(), bytes.begin() + Any(0, static_cast<int>(bytes.size()) - 1));
		if (Get(part.data(), static_cast<std::uint32_t>(part.size()), there, heard))
		{
			++cut;
			CHECK(Same(said.now, heard.now), "this tick's changes, of %zu bytes of %zu", part.size(), bytes.size());
			CHECK(Same(said.before, heard.before) || Same(Changes(), heard.before), "the last tick's changes, cut off");
			CHECK(heard.rights.empty(), "units put right, cut off");
		}

		// Anything at all, and one of ours with bits turned over: no slot is out of bounds, none comes twice
		std::vector<std::uint8_t> any(Any(1, 400));
		for (std::uint8_t& b : any)
			b = static_cast<std::uint8_t>(Any(0, 2) ? g_rng() : 0);
		if (Any(0, 1))
			any = bytes;
		for (int i = Any(1, 4); i > 0; --i)
			any[Any(0, static_cast<int>(any.size()) - 1)] ^= 1 << Any(0, 7);
		any[0] = kVersion;
		if (Get(any.data(), static_cast<std::uint32_t>(any.size()), there, heard))
		{
			++junk;
			int last = -1;
			for (const NewPath& u : heard.now.paths)
			{
				CHECK(u.slot > last && u.slot < kMostSlots && u.path.points >= 0 && u.path.points <= 3, "slot %d after %d", u.slot, last);
				last = u.slot;
			}
			last = -1;
			for (const Right& u : heard.rights)
			{
				CHECK(u.slot > last && u.slot < kMostSlots, "slot %d after %d", u.slot, last);
				last = u.slot;
			}
		}
		std::vector<std::uint8_t> other = bytes;
		other[0] = 2;
		CHECK(!Get(other.data(), static_cast<std::uint32_t>(other.size()), there, heard), "a later version was read");
	}
	CHECK(cut > 0 && junk > 0 && left > 0, "nothing was cut, changed or left out: the test is too easy");
	std::printf("%d messages: %.1f bits a path, %.1f bits a unit held up; %ld cut short and %ld changed ones read. %s\n", rounds,
		pathBits / paths, heldBits / held, cut, junk, g_failures ? "FAILED" : "passed");
	return g_failures != 0;
}
