#pragma once

#include <cstdint>

// THE WEIGHT RULE of the ground units' pathfinder (Pathfinder.cpp): how many times the engine's base weight a tick's
// searches are made at, by the units ready for one in that tick, before a crowd raises a search's own (PathCrowd::Weight;
// the figures here are without crowd costs). A higher weight makes a search cheaper and its path worse (MEASURED: 2900
// pops a search at the base weight, 510 at 3 times, 410 at 6 times; the engine's own three weights). By itself here so
// that test/path_shape_test.cpp walks the paths of the very rule the game uses.
namespace PathWeight
{
	// kQuiet is the most units ready in a tick searched at the base weight, kQuarters the weight above that, in quarters
	// of the base.
	// 1.25 times neither weaves nor wanders, with a little room (test/path_shape_test.cpp: 1.3 times passes, 1.5 times
	// fails on 41 of 43 kinds of ground). MEASURED 2026-12-27 in game, groups of 600 and 500 sent to one point each: 14 to
	// 19 of 100 long paths weave for nothing, against 24 to 35 with the engine's scheduler, and 52 to 60 with 4 times the
	// base weight above 200 units and the paths left as found.
	// Those games are nearly all at the base weight (over 98 of 100 ticks in the check build): a unit asks again after 60
	// ticks, so 1100 of them are some 20 ready a tick. More than 64 are ready after an order to so many at once.
	const unsigned kQuiet    = 64;
	const int32_t  kQuarters = 5;

	inline int32_t Weight(int32_t base, unsigned ready) { return ready > kQuiet ? base / 4 * kQuarters : base; }
}
