// Offline test of UnitSyncPlayout.h: a sender's messages are taken in once, in order, one step a tick however they come,
// and none is kept waiting for long, whatever a message says.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined unit_sync_playout_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 unit_sync_playout_test.cpp

#include "../UnitSyncPlayout.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <random>

using namespace UnitPlayout;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static std::mt19937 g_rng;
static int Any(int from, int to) { return from + static_cast<int>(g_rng() % static_cast<unsigned>(to - from + 1)); }

typedef std::vector<unsigned char> Bytes;

static Bytes Step(int tick)
{
	const unsigned t = static_cast<unsigned>(tick);
	return { 0x2C, 11, 0, static_cast<unsigned char>(t), static_cast<unsigned char>(t >> 8), static_cast<unsigned char>(t >> 16),
		static_cast<unsigned char>(t >> 24), 0xFF, 0xFF, 1, 0 };
}

struct Result { double even, wait; int most; };

// A sender's tick is ready at 0, 1, 2.. of its clock; `sent` says when it goes, `delay` how long it is on its way, in ticks.
template <typename Sent, typename Delay>
static Result Play(int ticks, double rate, Sent sent, Delay delay, bool recorded = false)
{
	Queue queue(recorded);
	std::vector<std::pair<double, int>> way;
	double last = 0;
	for (int t = 0; t < ticks; ++t)
	{
		last = (std::max)(last, sent(t) / rate + delay());       // the order is kept
		way.push_back({ last, t });
	}
	size_t next = 0;
	int expected = 0, even = 0, counted = 0, most = 0;
	double waited = 0;
	const int skip = 300;
	for (int now = 1; expected < ticks && now < ticks * 2 + 1000; ++now)
	{
		for (; next < way.size() && way[next].first <= now; ++next)
		{
			const Bytes b = Step(1000 + way[next].second);
			queue.Add(now + 5000, 7, &b[0], b.size());
		}
		int steps = 0;
		while (const Message* m = queue.Next(now + 5000, false))
		{
			CHECK(m->bytes == Step(1000 + expected), "tick %d is not the next one", expected);
			if (now > skip)
				waited += now - way[expected].first;
			++expected;
			++steps;
			queue.Pop();
		}
		if (now > skip && now < ticks - 50)
		{
			++counted;
			even += steps == 1;
			most = (std::max)(most, steps);
		}
	}
	CHECK(expected == ticks, "%d of %d taken in", expected, ticks);
	return { 100.0 * even / counted, waited / ticks, most };
}

static void Even()
{
	const auto by = [](int n) { return [n](int t) { return static_cast<double>(t / n * n + n - 1); }; };      // so many at a time
	const auto late = [](double mean) { return [mean] { return 1.3 + -mean * std::log((g_rng() % 1000000 + 1) / 1000001.0); }; };
	const auto sure = [] { return 1.3; };
	const double longest = Clock::kMostHeldRecorded;
	struct { const char* what; Result r; double least, longest; } const all[] = {
		{ "at once", Play(4000, 1, by(1), sure), 100, 2.1 },
		{ "5 ms uneven", Play(4000, 1, by(1), late(0.15)), 98, 2.5 },
		{ "15 ms uneven", Play(4000, 1, by(1), late(0.45)), 95, 4 },
		{ "60 ms uneven", Play(4000, 1, by(1), late(1.8)), 80, 9 },
		{ "six at a time", Play(4000, 1, by(6), sure), 99, 5 },                 // as versions without the send in every tick
		{ "six at a time, 15 ms uneven", Play(4000, 1, by(6), late(0.45)), 90, 7 },
		{ "his clock 1% fast", Play(4000, 1.01, by(1), late(0.15)), 95, 4 },
		{ "his clock 1% slow", Play(4000, 0.99, by(1), late(0.15)), 95, 4 },
		// What a replayer makes of a recording: it sends at most once in 33 ms, all that the speed asks for, each datagram in
		// the order it once reached the one who recorded it.
		{ "a replay", Play(4000, 1.01, by(1), late(0.45), true), 97, longest },
		{ "a replay of six at a time", Play(4000, 1.01, by(6), late(1.0), true), 96, longest },
		{ "a replay ten times as fast", Play(6000, 1.01, by(10), late(0.45), true), 95, longest },
		{ "the same, six at a time", Play(6000, 1.01, by(12), late(1.0), true), 92, longest },
	};
	for (const auto& a : all)
	{
		std::printf("  %-28s one step in %5.1f%% of the ticks, %d at most; a message waits %.1f ticks\n", a.what, a.r.even, a.r.most, a.r.wait);
		CHECK(a.r.even >= a.least, "%s: even in %.1f%% of the ticks only", a.what, a.r.even);
		CHECK(a.r.wait <= a.longest, "%s: a message waits %.1f ticks", a.what, a.r.wait);
	}
}

// Nothing for a second and a half, then all of it at once: soon caught up with, never all in one tick, and the longer wait
// is given up again.
static void Stall()
{
	Queue queue;
	int now = 100, theirs = 40, most = 0, one = 0, behind = 0;
	const auto add = [&] { const Bytes b = Step(theirs++); queue.Add(now, 7, &b[0], b.size()); };
	const auto take = [&] { int n = 0; while (const Message* m = queue.Next(now, false)) { one = theirs - 1 == (m->bytes[3] | m->bytes[4] << 8); queue.Pop(); ++n; } return n; };
	for (int i = 0; i < 200; ++i, ++now) { add(); take(); }
	now += 45;
	for (int i = 0; i < 45; ++i) add();
	int even = 0;
	for (; even < 10 && behind < 200; ++behind, ++now) { add(); const int n = take(); most = (std::max)(most, n); even = n == 1 ? even + 1 : 0; }
	CHECK(most <= 14, "%d steps in one tick", most);
	CHECK(behind < 60, "still behind after %d ticks", behind);
	int until = 0;
	for (one = 0; !one && until < 1000; ++until, ++now) { add(); take(); }
	CHECK(until < 400, "a message still waits after %d ticks", until);
	std::printf("  after 1.5 s of silence: %d steps a tick at most, even again in %d ticks, no longer wait in %d\n", most, behind, until);
}

// His game stands still for a moment and goes on, so many ticks behind from then on: soon even again.
static void Hitch(int behind, int atOnce)
{
	Queue queue;
	int uneven = 0;
	const int from = 1000, ticks = 2000, soon = 20 + 10 * atOnce, counted = 128;
	for (int now = 0, next = 0; now < ticks; ++now)
	{
		// What he has done by now, less what is on its way for up to 4 ticks more, in order
		const int done = (now < from ? now : (std::max)(from, now - behind)) - Any(0, 4);
		for (; next < done / atOnce * atOnce; ++next)
		{
			const Bytes b = Step(next);
			queue.Add(now, 7, &b[0], b.size());
		}
		int steps = 0;
		for (; queue.Next(now, false); queue.Pop())
			++steps;
		uneven += now >= from + behind + soon && now < from + behind + soon + counted && steps != 1;
	}
	std::printf("  %2d ticks behind, %d at a time: uneven in %4.1f%% of the %d ticks after the first %d\n", behind, atOnce, 100.0 * uneven / counted, counted, soon);
	CHECK(uneven <= counted * 15 / 100, "%d ticks behind, %d at a time: %d of %d uneven", behind, atOnce, uneven, counted);
}

// Any messages with any ticks in them: each once, in order, none of them kept longer than the longest wait and the catching up.
static void Anything(int rounds)
{
	for (int r = 0; r < rounds; ++r)
	{
		Queue queue(r % 2 != 0);
		std::deque<std::pair<Bytes, int>> in;
		int now = Any(1, 100000), theirs = Any(1, 100000);
		for (int i = 0; i < 400; ++i, now += Any(0, 9) ? 1 : 0)
		{
			for (int n = Any(0, 3); n > 0; --n)
			{
				Bytes b = Any(0, 2) ? Step(Any(0, 9) ? theirs++ : static_cast<int>(g_rng())) : Bytes(Any(1, 20), static_cast<unsigned char>(Any(2, 0x2C)));
				queue.Add(now, Any(0, 3), &b[0], b.size());
				in.push_back({ b, now });
			}
			if (!Any(0, 50))
				queue.Release(now);
			const bool all = !Any(0, 40);
			while (const Message* m = queue.Next(now, all))
			{
				CHECK(!in.empty() && m->bytes == in.front().first, "another message than the next one");
				CHECK(now - in.front().second < 60, "a message was kept for %d ticks", now - in.front().second);
				if (in.empty())
					return;
				in.pop_front();
				queue.Pop();
			}
			CHECK(queue.Empty() == in.empty(), "%d messages missing", static_cast<int>(in.size()));
			CHECK(!all || in.empty(), "%d kept back", static_cast<int>(in.size()));
		}
	}
}

int main(int argc, char** argv)
{
	g_rng.seed(argc > 1 ? std::atoi(argv[1]) : 1);
	Even();
	Stall();
	for (const int behind : { 10, 15, 30, 50, 80 })
		for (const int atOnce : { 1, 6 })
			Hitch(behind, atOnce);
	Anything(argc > 2 ? std::atoi(argv[2]) : 300);
	std::puts(g_failures ? "FAILED" : "PASSED");
	return g_failures != 0;
}
