#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

// CROWD COSTS for the ground units' pathfinder: every path found BOOKS the ground it will use, and a later search pays
// extra for booked ground, so a crowd spreads over the ways there are instead of taking one in single file. It changes
// which way a search prefers and nothing else: no unit is moved, slowed, held or pushed by it, and a cell the engine
// refuses stays refused.
//
// THE MAP: one a player, of that player's own units alone, so a path tells nothing of anyone else's plans. Eight counts a
// block of 2 x 2 cells (32 px), by the direction the paths cross it in. For each block it goes through, a path books the one
// under its footprint's centre twice and the one on either side once, and gives them back as the unit passes.
//
// THE CHARGE, by the direction a cell is entered in (Charge): paths that go the searcher's way or cross it cost a little,
// paths that come against it twelve times as much. A flat charge was tried in Nanolathe, another engine for this game, on
// moments of recorded games, and made trips longer; by direction it made them shorter. Each of the two is held at kMost
// paths, so a way is never worth more than a bounded detour.
//
// SPEED: a path books by the time its unit takes over the ground, so a slow unit books more; and a searcher minds a queue
// by its own speed, as the time lost behind it is worth more of its own way. So fast units go round slow ones, and slow
// ones keep the direct way. In both, 1.5 px a tick is the middle.
//
// THREADS: helpers book and search on the same map at once. The counts are atomic and nothing is read as a whole: a
// search that reads one as it changes sees a dearer or a cheaper way, never a wrong path. What is booked is given back
// block by block as it was booked, so a map with no path left on it is zero again.
namespace PathCrowd
{
	// The directions, the bytes of 0x4FD670 and 0x4FD678: 0 is -z (heading 0), d is heading d * 0x2000.
	const int8_t kDX[8] = { 0, -1, -1, -1, 0, 1, 1, 1 };
	const int8_t kDZ[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };

	// The direction of a line: of the eight, the nearest one. 0 for no line.
	inline int32_t Direction(int32_t dx, int32_t dz)
	{
		static const int8_t kOf[3][3] = { { 1, 0, 7 }, { 2, 0, 6 }, { 3, 4, 5 } };      // by the signs of z and x
		const int32_t lx = dx < 0 ? -dx : dx, lz = dz < 0 ? -dz : dz;
		const int32_t sx = 2 * lx > lz ? (dx > 0) - (dx < 0) : 0, sz = 2 * lz > lx ? (dz > 0) - (dz < 0) : 0;
		return kOf[sz + 1][sx + 1];
	}

	// The steps of a line.
	inline int32_t Steps(int32_t dx, int32_t dz)
	{
		const int32_t lx = dx < 0 ? -dx : dx, lz = dz < 0 ? -dz : dz;
		return lx > lz ? lx : lz;
	}

	// ---- the map ----------------------------------------------------------------------------------

	// One count. It may wrap, with thousands of a player's paths over one block: what is given back wraps it back.
	typedef std::atomic<uint16_t> Count;
	static_assert(sizeof(Count) == sizeof(uint16_t), "a count is a plain word");
	const int kSectors = 8;             // a block's counts, by the direction

	// A relaxed read. Not Count::load: with the project's /Ob1 MSVC leaves a call in each, eight for a cell searched
	// (MEASURED 2026-12-28: a search in a crowd takes 14 to 30 % less time without them).
	inline int32_t Read(const Count& c) { return *reinterpret_cast<const volatile uint16_t*>(&c); }

	inline int32_t Side(int32_t cells) { return (cells + 1) >> 1; }
	inline size_t Counts(int32_t w, int32_t h) { return (size_t)Side(w) * (size_t)Side(h) * kSectors; }

	// The block under the centre of a footprint `foot` cells wide that starts on `cell`, on either axis.
	inline int32_t Block(int32_t cell, int32_t foot) { return (2 * cell + foot) >> 2; }

	// ---- the charge -------------------------------------------------------------------------------

	const int32_t kStep = 16;                       // a straight step's cost, what the charges are to be held against
	const int32_t kAlong = 2, kAgainst = 24;        // the charge of one middling path the searcher's way or across it, and against it
	const int32_t kMost = 12;                       // the most paths charged for, of each of the two
	const int32_t kWeightMost = 0x18000 * 5 / 2;    // 2.5 of the engine's base weights (Weight)

	// A unit's speed is its type's, px a tick in 16.16.
	const uint32_t kMiddleSpeed = 0x18000;
	const int32_t kMiddle = 4;                      // what a unit of that speed books (Amount); at its path's centre twice that
	const int32_t kMiddleOwn = 16;                  // and what its own searches count (Own)

	inline int32_t Amount(uint32_t speed)
	{
		const uint32_t a = speed ? (kMiddle * kMiddleSpeed + speed / 2) / speed : 12;
		return a < 2 ? 2 : a > 12 ? 12 : (int32_t)a;
	}
	inline int32_t Own(uint32_t speed)
	{
		const uint32_t o = speed / (kMiddleSpeed / kMiddleOwn);
		return o < 8 ? 8 : o > 40 ? 40 : (int32_t)o;
	}

	// What a search is told of the crowd; `load` null for none.
	struct View
	{
		const Count* load;
		int32_t bw, bh;                 // the map's blocks
		int32_t own;                    // Own, of the searcher's speed
	};

	// The charge of a step in direction d onto the footprint whose centre lies in block bx, bz.
	inline int32_t Charge(const View& v, int32_t bx, int32_t bz, int32_t d, int32_t charge_against = kAgainst)
	{
		if ((uint32_t)bx >= (uint32_t)v.bw || (uint32_t)bz >= (uint32_t)v.bh)
			return 0;
		const Count* const c = v.load + ((size_t)bz * v.bw + bx) * kSectors;
		const int32_t with = v.own * (Read(c[(d - 2) & 7]) + Read(c[(d - 1) & 7]) + Read(c[d]) + Read(c[(d + 1) & 7]) +
			Read(c[(d + 2) & 7]));
		const int32_t against = v.own * (Read(c[(d + 3) & 7]) + Read(c[(d + 4) & 7]) + Read(c[(d + 5) & 7]));
		if (!(with | against))
			return 0;
		// one middling path at its centre, to a middling searcher
		const int32_t one = 2 * kMiddle * kMiddleOwn, most = kMost * one;
		return ((with < most ? with : most) * kAlong + (against < most ? against : most) * charge_against) / one;
	}

	// THE ESTIMATE of the way left, raised by what a crowd charges on it. The search opens the cells that look best by their
	// cost and an estimate of the rest; charged ground costs more than the estimate says, so where a whole army goes one way
	// every cell for a long way round looks as good as the next. MEASURED 2026-12-27, 900 units on Painted Desert: 42 times
	// the engine's cells searched, 0.4 to 0.6 with this. It is raised by the mean charge along the straight line, in cells
	// from `sx, sz` to `gx, gz`, other paths the searcher's way, and up to kWeightMost: well above that paths weave.
	inline int32_t Weight(const View& v, int32_t weight, int32_t sx, int32_t sz, int32_t gx, int32_t gz, int32_t fx, int32_t fz)
	{
		if (!v.load || weight >= kWeightMost)
			return weight;
		const int32_t dx = gx - sx, dz = gz - sz, n = Steps(dx, dz), d = Direction(dx, dz);
		int32_t sum = 0, looks = 0;
		for (int32_t k = 4; k < n; k += 4, looks++)
			sum += Charge(v, Block(sx + dx * k / n, fx), Block(sz + dz * k / n, fz), d, kAlong);
		if (!looks)
			return weight;
		const int64_t raised = weight + (int64_t)weight * sum / ((int64_t)kStep * looks);
		return raised < kWeightMost ? (int32_t)raised : kWeightMost;
	}

	// ---- the bookings -----------------------------------------------------------------------------

	const int kCorners = 20;            // as many as a path has (PathSearch::kWaypoints)

	// A path as it stands booked: its corners in cells, from (leg, step) on. n 0 for none.
	struct Route
	{
		int16_t at[kCorners][2];
		uint8_t n, amount, foot_x, foot_z;
		uint8_t leg, seat;              // `seat`: the player whose map it is booked on, the scheduler's to set
		int16_t step;
	};

	// A corner of a path, px, as the cell the footprint starts on.
	inline int32_t Cell(int32_t px, int32_t foot) { return (px / 8 - foot) / 2; }

	// The path a search found for a unit that books `amount`: `n` corners in px, kCorners at most.
	inline Route RouteOf(const int16_t (*px)[2], int32_t n, int32_t foot_x, int32_t foot_z, int32_t amount)
	{
		Route r = {};
		for (int32_t i = 0; i < n; i++)
		{
			r.at[i][0] = (int16_t)Cell(px[i][0], foot_x);
			r.at[i][1] = (int16_t)Cell(px[i][1], foot_z);
		}
		r.n = (uint8_t)n;
		r.amount = (uint8_t)amount;
		r.foot_x = (uint8_t)foot_x;
		r.foot_z = (uint8_t)foot_z;
		return r;
	}

	inline int32_t Length(const Route& r, int32_t leg)
	{
		return Steps(r.at[leg + 1][0] - r.at[leg][0], r.at[leg + 1][1] - r.at[leg][1]);
	}

	// How far along a leg a unit on cell (x, z) is, by the axis the leg goes farther on: its end at most, and below 0
	// for a unit that has not come to its start.
	inline int32_t StepAt(const Route& r, int32_t leg, int32_t x, int32_t z)
	{
		const int32_t dx = r.at[leg + 1][0] - r.at[leg][0], dz = r.at[leg + 1][1] - r.at[leg][1], n = Length(r, leg);
		const bool by_z = (dz < 0 ? -dz : dz) == n;
		const int32_t gone = by_z ? z - r.at[leg][1] : x - r.at[leg][0], step = (by_z ? dz : dx) < 0 ? -gone : gone;
		return step < n ? step : n;
	}

	// Books (by > 0) or gives back (by < 0) the steps from .. to - 1 of one leg, every second one: a block's width.
	inline void BookLeg(Count* load, int32_t bw, int32_t bh, const Route& r, int32_t leg, int32_t from, int32_t to, int32_t by)
	{
		const int32_t ax = r.at[leg][0], az = r.at[leg][1], dx = r.at[leg + 1][0] - ax, dz = r.at[leg + 1][1] - az, n = Length(r, leg);
		if (!n)
			return;
		const int32_t d = Direction(dx, dz), side = (d + 2) & 7;
		const uint16_t one = (uint16_t)(by * r.amount), two = (uint16_t)(2 * by * r.amount);
		for (int32_t k = (from + 1) & ~1; k < to; k += 2)
		{
			const int32_t bx = Block(ax + dx * k / n, r.foot_x), bz = Block(az + dz * k / n, r.foot_z);
			for (int32_t s = -1; s <= 1; s++)
			{
				const int32_t x = bx + s * kDX[side], z = bz + s * kDZ[side];
				if ((uint32_t)x < (uint32_t)bw && (uint32_t)z < (uint32_t)bh)
					load[((size_t)z * bw + x) * kSectors + d].fetch_add(s ? one : two, std::memory_order_relaxed);
			}
		}
	}

	// What is left of the path, booked (by 1) or given back (by -1).
	inline void Book(Count* load, int32_t bw, int32_t bh, const Route& r, int32_t by)
	{
		for (int32_t leg = r.leg; leg + 1 < r.n; leg++)
			BookLeg(load, bw, bh, r, leg, leg == r.leg ? r.step : 0, Length(r, leg), by);
	}

	// Gives back what lies before (leg, step): the unit has passed it.
	inline void Pass(Count* load, int32_t bw, int32_t bh, Route* r, int32_t leg, int32_t step)
	{
		while (r->leg < leg)
		{
			BookLeg(load, bw, bh, *r, r->leg, r->step, Length(*r, r->leg), -1);
			r->leg++;
			r->step = 0;
		}
		if (r->leg == leg && r->step < step)
		{
			BookLeg(load, bw, bh, *r, leg, r->step, step, -1);
			r->step = (int16_t)step;
		}
	}
}
