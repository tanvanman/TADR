#pragma once

#include "config.h"

#include <cstdint>

// THE WEIGHT RULE of the ground units' pathfinder (Pathfinder.cpp): how many times the engine's base weight a tick's
// searches are made at, by the units ready for one in that tick, whether the paths found are made straight, and for how
// long a tick's searches go on. A higher weight makes a search cheaper and its path worse (MEASURED: 2900 pops a search
// at the base weight, 510 at 3 times, 410 at 6 times; the engine's own three weights). By itself here so that
// test/path_shape_test.cpp walks the paths of the very rule the game uses.
namespace PathWeight
{
	// kQuiet is the most units ready in a tick searched at the base weight, kQuarters the weight above that, in quarters
	// of the base.
#if PATHFIND_STRAIGHT_ENABLE
	// 1.25 times neither weaves nor wanders, with a little room (test/path_shape_test.cpp: 1.3 times passes, 1.5 times
	// fails on 41 of 43 kinds of ground). MEASURED 2026-12-27 in game, groups of 600 and 500 sent to one point each: 14 to
	// 19 of 100 long paths weave for nothing, against 52 to 60 with the rule below and 24 to 35 with the engine's scheduler.
	// Those games are nearly all at the base weight (over 98 of 100 ticks in the check build): a unit asks again after 60
	// ticks, so 1100 of them are some 20 ready a tick. More than 64 are ready after an order to so many at once.
	const unsigned kQuiet      = 64;
	const int32_t  kQuarters   = 5;
	const bool     kStraighten = true;          // Query::straighten, at every weight
	// MEASURED 2026-12-27, the same armies, at least four games each: 89 to 97 of 100 units arrive in 2400 ticks, 73 to 93
	// when the searches end with the step, 83 to 95 with the engine's scheduler.
	const bool     kSearchOn   = true;          // helpers go on searching between the step's join and the next tick
#else
	// MEASURED 2026-12-25 in game, open ground, groups of 5 to 100: at 3 times above 4 and 6 times above 64, 81 of 582
	// units swung left and right on the way, against 1 with the engine's scheduler; at the base weight up to 200, none.
	// (No group was large enough for the 4 times.)
	const unsigned kQuiet      = 200;
	const int32_t  kQuarters   = 16;
	const bool     kStraighten = false;
	const bool     kSearchOn   = false;
#endif

	inline int32_t Weight(int32_t base, unsigned ready) { return ready > kQuiet ? base / 4 * kQuarters : base; }
}
