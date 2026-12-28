// Offline test of the paths Pathfinder.cpp gives a group: PathSearch.cpp as it is, at the weights PathWeight.h picks,
// over many kinds of ground.
//
//   path_shape_test                  the test: each weight the rule can pick, on every scenario; then crowd costs
//   path_shape_test --times 1.25,3   a table for these multiples of the base weight, whatever the rule, the paths as found
//   path_shape_test --straight       with --times: the paths made straight (PathSearch.cpp, Straighten)
//   path_shape_test --list           the scenarios
//   path_shape_test --only TEXT      only the scenarios whose name has TEXT in it, for either of the first two; no crowd costs then
//   path_shape_test --trips N        N trips a scenario (default 1000)
//
// For path_weave_test.py, which plays the same grounds in the game (GROUND is a name of --list, or a file --ground wrote or
// the script made of a real map; CLASS small, large or climber):
//   --ground NAME FILE               its cells, height and obstacles
//   --plan GROUND CLASS SEED N,N,..  groups of these sizes: where their units stand and where to send them (JSON, px), and
//                                    how far from there they come to rest
//   --judge GROUND CLASS             reads units' paths, a line of x,z corners in px each; writes for each: does it weave
//                                    for nothing (0, 1), its length, and the length of the base weight's path
//
// WHAT IT COMPARES. The search gives the engine's path at the weight it is given; that the port is exact is the check
// build's to say (TDRAW_PATHFIND_VERIFY). This asks the other question: is the path OUR RULE gives as good as at the
// engine's base weight, which is what the engine uses unless it is overloaded? A trip is followed to its end as a unit
// follows it, 20 corners at a time, once at the base weight and once at the rule's, on the same ground. The rule's weight
// is judged on the paths as found, and the paths the units get once more, made straight: by then no weaving is left to
// see, as weaving is what straightening takes out.
//
//   weave   the trips that swing left and right 4 times or more with nothing in the way (see Straightened)
//   length  how far it walks, against the base weight's path
//   charge  the same with the bad ground it crosses, as the search charges for it
//   pops    the search's steps, summed over the trip: what a higher weight is for
//
// Every draw comes from seeded generators: a run repeats exactly.
#define _CRT_SECURE_NO_WARNINGS     // MSVC's, for fopen, sscanf and strtok
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../PathSearch.cpp"
#include "../PathWeight.h"

using namespace PathSearch;

namespace
{
const int kBase = 0x18000;              // the engine's base weight, 16.16
const double kPi = 3.14159265358979323846;

struct Rng          // splitmix64
{
	uint64_t s;
	explicit Rng(uint64_t seed) : s(seed) {}
	uint64_t Next()
	{
		uint64_t z = (s += 0x9E3779B97F4A7C15ull);
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return z ^ (z >> 31);
	}
	int In(int a, int b) { return a + (int)(Next() % (uint64_t)(b - a + 1)); }
	double Unit() { return (double)(Next() >> 11) * (1.0 / 9007199254740992.0); }
};

struct P { int x, z; };

bool operator==(P a, P b) { return a.x == b.x && a.z == b.z; }
int Sign(int v) { return (v > 0) - (v < 0); }

// The cell a footprint starts on, by its centre in px, as paths and orders have it; and back.
P CellOf(int px, int pz, int foot) { return { (px / 8 - foot) / 2, (pz / 8 - foot) / 2 }; }
P Centre(P cell, int foot) { return { (cell.x * 2 + foot) * 8, (cell.z * 2 + foot) * 8 }; }

// ---- the ground: heights and obstacles, as a map file has them ----------------------------------------

const int kSide = 512, kSea = 40;       // a ground made here: cells, and the sea's level
const int kFlat = 80;                   // the height of level ground, well above the sea

struct Ground
{
	int w = kSide, h = kSide, sea = kSea;
	std::vector<uint8_t> height, solid;     // a cell each: its height, and whether something stands on it
	Ground() : height((size_t)kSide * kSide, (uint8_t)kFlat), solid((size_t)kSide * kSide, 0) {}

	void Raise(int x, int z, double by)
	{
		uint8_t& h = height[(size_t)z * kSide + x];
		h = (uint8_t)std::min(255.0, std::max(0.0, std::floor(h + by + 0.5)));
	}
	void Solid(int x, int z, int w, int h)
	{
		for (int b = std::max(0, z); b < std::min(kSide, z + h); b++)
			for (int a = std::max(0, x); a < std::min(kSide, x + w); a++)
				solid[(size_t)b * kSide + a] = 1;
	}
};

// Smooth noise in -1..1 with a hill about every `size` cells.
void Noise(Ground& g, uint64_t seed, double size, double high)
{
	const int n = (int)(kSide / size) + 3;
	Rng r(seed);
	std::vector<double> v((size_t)n * n);
	for (double& d : v) d = 2 * r.Unit() - 1;
	for (int z = 0; z < kSide; z++)
		for (int x = 0; x < kSide; x++)
		{
			const double fx = x / size, fz = z / size;
			const int i = (int)fx, k = (int)fz;
			double u = fx - i, w = fz - k;
			u = u * u * (3 - 2 * u);
			w = w * w * (3 - 2 * w);
			const double a = v[(size_t)k * n + i], b = v[(size_t)k * n + i + 1], c = v[(size_t)(k + 1) * n + i], d = v[(size_t)(k + 1) * n + i + 1];
			g.Raise(x, z, high * ((a * (1 - u) + b * u) * (1 - w) + (c * (1 - u) + d * u) * w));
		}
}

void Rocks(Ground& g, uint64_t seed, int count, int least, int most)
{
	Rng r(seed);
	for (int i = 0; i < count; i++)
	{
		const int w = r.In(least, most), h = r.In(least, most);
		g.Solid(r.In(0, kSide - 1), r.In(0, kSide - 1), w, h);
	}
}

void Woods(Ground& g, uint64_t seed, int woods)
{
	Rng r(seed);
	for (int i = 0; i < woods; i++)
	{
		const int cx = r.In(0, kSide - 1), cz = r.In(0, kSide - 1), rad = r.In(6, 22);
		for (int t = rad * rad / 6; t > 0; t--)
			g.Solid(cx + r.In(-rad, rad), cz + r.In(-rad, rad), 1, 1);
	}
}

// Rows of buildings with streets between them.
void Base(Ground& g, uint64_t seed)
{
	Rng r(seed);
	for (int z = 4; z < kSide - 12; z += 14)
		for (int x = 4; x < kSide - 12; x += 14)
			if (r.In(0, 9) < 6)
				g.Solid(x + r.In(0, 3), z + r.In(0, 3), r.In(3, 8), r.In(3, 8));
}

// Long walls across the map, a gap every so often.
void Walls(Ground& g, uint64_t seed)
{
	Rng r(seed);
	for (int at = 40; at < kSide; at += 60)
		for (int i = 0; i < kSide;)
		{
			const int run = r.In(40, 110), gap = r.In(8, 18);
			if (at / 60 % 2)
				g.Solid(at, i, 2, run);
			else
				g.Solid(i, at, run, 2);
			i += run + gap;
		}
}

// Steep-sided pits, their floor level.
void Craters(Ground& g, uint64_t seed, int count)
{
	Rng r(seed);
	for (int i = 0; i < count; i++)
	{
		const int cx = r.In(0, kSide - 1), cz = r.In(0, kSide - 1), rad = r.In(5, 16);
		for (int z = std::max(0, cz - rad); z <= std::min(kSide - 1, cz + rad); z++)
			for (int x = std::max(0, cx - rad); x <= std::min(kSide - 1, cx + rad); x++)
			{
				const double d = std::sqrt((double)((x - cx) * (x - cx) + (z - cz) * (z - cz)));
				if (d <= rad)
					g.Raise(x, z, -std::min(38.0, (rad - d) * 18));
			}
	}
}

// Flat steps with cliffs between them and a ramp here and there.
void Terraces(Ground& g, uint64_t seed)
{
	Ground n;
	Noise(n, seed, 70, 70);
	for (size_t i = 0; i < g.height.size(); i++)
	{
		const int h = n.height[i], step = h / 34;
		g.height[i] = (uint8_t)(20 + step * 34);
	}
	Rng r(seed + 1);
	for (int i = 0; i < 260; i++)       // ramps: patches smoothed over
	{
		const int cx = r.In(12, kSide - 13), cz = r.In(12, kSide - 13);
		for (int pass = 0; pass < 14; pass++)
			for (int z = cz - 10; z <= cz + 10; z++)
				for (int x = cx - 10; x <= cx + 10; x++)
				{
					int sum = 0;
					for (int b = -1; b <= 1; b++) for (int a = -1; a <= 1; a++) sum += g.height[(size_t)(z + b) * kSide + x + a];
					g.height[(size_t)z * kSide + x] = (uint8_t)((sum + 4) / 9);
				}
	}
}

struct GroundKind { const char* name; const char* what; void (*make)(Ground&, uint64_t); };

const GroundKind kGrounds[] = {
	{ "flat", "level and empty", [](Ground&, uint64_t) {} },
	{ "flat-rocks", "level, a rock here and there", [](Ground& g, uint64_t s) { Rocks(g, s, 1300, 1, 4); } },
	{ "flat-woods", "level, with woods to walk through or round", [](Ground& g, uint64_t s) { Woods(g, s, 110); } },
	{ "flat-base", "level, with the streets of a base", [](Ground& g, uint64_t s) { Base(g, s); } },
	{ "flat-walls", "level, with long walls and gaps in them", [](Ground& g, uint64_t s) { Walls(g, s); } },
	{ "bumps", "bumpy: a third of it bad ground, nearly nothing blocked", [](Ground& g, uint64_t s) { Noise(g, s, 9, 32); } },
	{ "bumps-rocks", "bumpy, with rocks", [](Ground& g, uint64_t s) { Noise(g, s, 9, 32); Rocks(g, s + 9, 1300, 1, 4); } },
	{ "bumps-woods", "bumpy, with woods", [](Ground& g, uint64_t s) { Noise(g, s, 9, 32); Woods(g, s + 9, 110); } },
	{ "rough", "very bumpy: mostly bad ground, units pick their way", [](Ground& g, uint64_t s) { Noise(g, s, 9, 62); } },
	{ "rough-rocks", "very bumpy, with rocks", [](Ground& g, uint64_t s) { Noise(g, s, 9, 62); Rocks(g, s + 9, 1300, 1, 4); } },
	{ "hills", "steep hills, some too steep to climb", [](Ground& g, uint64_t s) { Noise(g, s, 24, 75); Noise(g, s + 3, 7, 11); } },
	{ "hills-rocks", "steep hills, with rocks", [](Ground& g, uint64_t s) { Noise(g, s, 24, 75); Noise(g, s + 3, 7, 11); Rocks(g, s + 9, 1300, 1, 4); } },
	{ "craters", "level, with steep pits", [](Ground& g, uint64_t s) { Craters(g, s, 330); } },
	{ "terraces", "flat steps, cliffs between them and ramps", [](Ground& g, uint64_t s) { Terraces(g, s); } },
	{ "lakes", "gentle ground with lakes too deep to wade", [](Ground& g, uint64_t s) { Noise(g, s, 45, 75); } },
};

// A file of --ground: u32 w, h, sea, then w * h heights and w * h obstacles.
bool LoadGround(const std::string& path, Ground* g)
{
	std::FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
		return false;
	uint32_t head[3];
	bool ok = std::fread(head, 4, 3, f) == 3 && head[0] >= 64 && head[1] >= 64 && head[0] <= 2048 && head[1] <= 2048;
	if (ok)
	{
		g->w = (int)head[0];
		g->h = (int)head[1];
		g->sea = (int)head[2];
		g->height.resize((size_t)g->w * g->h);
		g->solid.resize(g->height.size());
		ok = std::fread(g->height.data(), 1, g->height.size(), f) == g->height.size() &&
			std::fread(g->solid.data(), 1, g->solid.size(), f) == g->solid.size();
	}
	std::fclose(f);
	return ok;
}

Ground MakeGround(const std::string& name)
{
	Ground g, file;
	if (LoadGround(name, &file))
		return file;
	uint64_t seed = 100;
	for (const GroundKind& k : kGrounds)
	{
		if (name == k.name)
		{
			k.make(g, seed);
			return g;
		}
		seed += 100;
	}
	std::fprintf(stderr, "no ground %s\n", name.c_str());
	std::exit(2);
}

// ---- a class's map of it ------------------------------------------------------------------------------
// MEASURED 2026-12-26 against the maps a running OTA held (0x512358 + 0x20 * class, + 0x18) for flat-base, bumps-woods,
// rough, craters and terraces: the same in every cell but the outermost 10, where the engine closes the map's border.

struct Class { const char* name; int foot, depth, slope, bad; };
// OTA's TANKSH2 (most kbots and light vehicles), TANKSH3 (the larger vehicles) and KBOTSS2 (fleas, Thuds: they climb)
const Class kSmall = { "small", 2, 12, 15, 7 }, kLarge = { "large", 3, 12, 15, 7 }, kClimber = { "climber", 2, 12, 32, 16 };

struct ClassMap
{
	int foot, w, h;
	std::vector<uint8_t> cell, code;    // a cell's own answer, and the entry of a footprint that starts there
	std::vector<uint32_t> map;          // the entries as the search reads them

	int At(int x, int z) const { return x < 0 || z < 0 || x >= w || z >= h ? 0 : code[(size_t)z * w + x]; }

	// the rectangle rule 0x47DFC0 and the refresh rule 0x47E1F0 (docs/engine-map/map.md, The pathing maps)
	int Rect(int x, int z, int rw, int rh) const
	{
		if (x < 0 || z < 0 || x + rw >= w || z + rh >= h)
			return 0;
		int r = 3;
		for (int b = z; b < z + rh; b++) for (int a = x; a < x + rw; a++) r = std::min(r, (int)cell[(size_t)b * w + a]);
		return r;
	}
	int Entry(int x, int z) const
	{
		const int f = foot, r = Rect(x, z, f, f);
		if (r < 3)
			return r;
		return Rect(x - 1, z - 1, f + 1, 1) == 3 && Rect(x + f, z - 1, 1, f + 1) == 3 && Rect(x, z + f, f + 1, 1) == 3 &&
			Rect(x - 1, z, 1, f + 1) == 3 ? 3 : 1;
	}
	void Fill()
	{
		code.assign((size_t)w * h, 0);
		map.assign((size_t)w * ((h + 15) >> 4), 0);
		for (int z = 0; z < h; z++)
			for (int x = 0; x < w; x++)
			{
				const int c = Entry(x, z);
				code[(size_t)z * w + x] = (uint8_t)c;
				map[(size_t)(z >> 4) * w + x] |= (uint32_t)c << (2 * (z & 15));
			}
	}
	ClassMap(const Ground& g, const Class& c) : foot(c.foot), w(g.w), h(g.h), cell(g.height.size())
	{
		for (int z = 0; z < h; z++)
			for (int x = 0; x < w; x++)
			{
				int lo = 255, hi = 0;
				for (int b = 0; b < 2; b++) for (int a = 0; a < 2; a++)
				{
					const int y = g.height[(size_t)std::min(z + b, h - 1) * w + std::min(x + a, w - 1)];
					lo = std::min(lo, y);
					hi = std::max(hi, y);
				}
				const int d = hi - lo, i = z * w + x;
				cell[i] = (uint8_t)(g.solid[i] || lo < g.sea - c.depth ? 0 : lo < g.sea ? (d <= 127 ? 3 : 1) : d <= c.bad ? 3 : d > c.slope ? 0 : 1);
			}
		Fill();
	}
	// what can be reached from what: a number a cell, 0 for a blocked one
	std::vector<int> Regions() const
	{
		std::vector<int> r(code.size(), 0), open;
		int n = 0;
		for (int i = 0; i < w * h; i++)
		{
			if (!code[i] || r[i])
				continue;
			r[i] = ++n;
			open.assign(1, i);
			while (!open.empty())
			{
				const int p = open.back();
				open.pop_back();
				for (int d = 0; d < 8; d++)
				{
					const int x = p % w + kDX[d], z = p / w + kDZ[d];
					if (At(x, z) && !r[(size_t)z * w + x])
					{
						r[(size_t)z * w + x] = n;
						open.push_back(z * w + x);
					}
				}
			}
		}
		return r;
	}
};

// ---- the scenarios ------------------------------------------------------------------------------------

enum GoalForm { MOVE, ALONG, NEAR, RANGE, BESIDE };
// MOVE: to a point. ALONG: to a point 0 to 12 cells off the start's axis or diagonal, as on a march straight ahead.
// NEAR: within 80 px of a point. RANGE: to weapon range of one. BESIDE: next to a building.

struct Scenario { const char* name; const char* ground; const Class* cls; GoalForm goal; bool crowd; };

const Scenario kScenarios[] = {
	{ "flat, small", "flat", &kSmall, MOVE, false },
	{ "flat, large", "flat", &kLarge, MOVE, false },
	{ "flat, straight ahead", "flat", &kSmall, ALONG, false },
	{ "flat, near a point", "flat", &kSmall, NEAR, false },
	{ "flat, to weapon range", "flat", &kLarge, RANGE, false },
	{ "flat, to a building", "flat", &kSmall, BESIDE, false },
	{ "flat, out of a standing crowd", "flat", &kSmall, MOVE, true },
	{ "flat with rocks, small", "flat-rocks", &kSmall, MOVE, false },
	{ "flat with rocks, large", "flat-rocks", &kLarge, MOVE, false },
	{ "flat with rocks, straight ahead", "flat-rocks", &kSmall, ALONG, false },
	{ "flat with rocks, to weapon range", "flat-rocks", &kLarge, RANGE, false },
	{ "flat with woods, small", "flat-woods", &kSmall, MOVE, false },
	{ "flat with woods, large", "flat-woods", &kLarge, MOVE, false },
	{ "through a base, small", "flat-base", &kSmall, MOVE, false },
	{ "through a base, large", "flat-base", &kLarge, MOVE, false },
	{ "walls with gaps, small", "flat-walls", &kSmall, MOVE, false },
	{ "walls with gaps, large", "flat-walls", &kLarge, MOVE, false },
	{ "bumpy, small", "bumps", &kSmall, MOVE, false },
	{ "bumpy, large", "bumps", &kLarge, MOVE, false },
	{ "bumpy, straight ahead", "bumps", &kSmall, ALONG, false },
	{ "bumpy, to weapon range", "bumps", &kLarge, RANGE, false },
	{ "bumpy with rocks, small", "bumps-rocks", &kSmall, MOVE, false },
	{ "bumpy with rocks, large", "bumps-rocks", &kLarge, MOVE, false },
	{ "bumpy with woods, small", "bumps-woods", &kSmall, MOVE, false },
	{ "bumpy with woods, large", "bumps-woods", &kLarge, MOVE, false },
	{ "very bumpy, small", "rough", &kSmall, MOVE, false },
	{ "very bumpy, large", "rough", &kLarge, MOVE, false },
	{ "very bumpy, climber", "rough", &kClimber, MOVE, false },
	{ "very bumpy with rocks, small", "rough-rocks", &kSmall, MOVE, false },
	{ "very bumpy with rocks, climber", "rough-rocks", &kClimber, MOVE, false },
	{ "steep hills, small", "hills", &kSmall, MOVE, false },
	{ "steep hills, large", "hills", &kLarge, MOVE, false },
	{ "steep hills, climber", "hills", &kClimber, MOVE, false },
	{ "steep hills with rocks, small", "hills-rocks", &kSmall, MOVE, false },
	{ "steep hills with rocks, climber", "hills-rocks", &kClimber, MOVE, false },
	{ "craters, small", "craters", &kSmall, MOVE, false },
	{ "craters, large", "craters", &kLarge, MOVE, false },
	{ "craters, climber", "craters", &kClimber, MOVE, false },
	{ "terraces and ramps, small", "terraces", &kSmall, MOVE, false },
	{ "terraces and ramps, large", "terraces", &kLarge, MOVE, false },
	{ "terraces and ramps, climber", "terraces", &kClimber, MOVE, false },
	{ "lakes, small", "lakes", &kSmall, MOVE, false },
	{ "lakes, large", "lakes", &kLarge, MOVE, false },
};

struct Order { int x, z; uint16_t heading; Goal goal; };

Goal GoalAt(GoalForm form, int x, int z, int foot)
{
	Goal g;
	std::memset(&g, 0, sizeof g);
	g.kind = form == RANGE ? GOAL_ANNULUS : form == BESIDE ? GOAL_RING : GOAL_POINT;
	g.gx = (int16_t)x;
	g.gz = (int16_t)z;
	if (form == NEAR)
	{
		g.r = 80;
		g.rc2 = 25;
	}
	else if (form == RANGE)
	{
		g.rin = 64;
		g.rout = 160;
		g.rin2 = 16;
		g.rout2 = 100;
	}
	else if (form == BESIDE)
	{
		g.x0 = x - foot;
		g.x1 = x + 5;
		g.z0 = z - foot;
		g.z1 = z + 5;
	}
	return g;
}

// Trips of 40 to 220 cells between places that a unit of the class can walk between.
std::vector<Order> Orders(const Scenario& s, const ClassMap& m, int count)
{
	const std::vector<int> region = m.Regions();
	std::vector<Order> v;
	Rng r(7000 + (uint64_t)(&s - kScenarios));
	for (long tries = 0; (int)v.size() < count && tries < 3000000; tries++)
	{
		Order o;
		o.x = s.crowd ? m.w / 2 : r.In(4, m.w - 8);
		o.z = s.crowd ? m.h / 2 : r.In(4, m.h - 8);
		o.heading = (uint16_t)r.In(0, 65535);
		const double far = r.In(40, 220);
		int gx, gz;
		if (s.goal == ALONG)
		{
			const int d = r.In(0, 7), n = (int)(kDX[d] && kDZ[d] ? far / 1.4142 : far), off = r.In(-12, 12);
			gx = o.x + kDX[d] * n + (kDX[d] ? 0 : off);
			gz = o.z + kDZ[d] * n + (kDX[d] ? off : 0);
		}
		else
		{
			const double a = r.Unit() * 2 * kPi;
			gx = o.x + (int)std::lround(far * std::cos(a));
			gz = o.z + (int)std::lround(far * std::sin(a));
		}
		if (gx < 14 || gz < 14 || gx > m.w - 20 || gz > m.h - 20 || !m.At(o.x, o.z) || !m.At(gx, gz) ||
			region[(size_t)gz * m.w + gx] != region[(size_t)o.z * m.w + o.x])
			continue;
		o.goal = GoalAt(s.goal, gx, gz, m.foot);
		v.push_back(o);
	}
	return v;
}

// ---- a trip -------------------------------------------------------------------------------------------

struct Trip
{
	std::vector<P> corner;      // cells, the start and the end among them
	bool arrived = false;       // its end is in the goal
	long pops = 0;
};

struct Rig
{
	std::vector<unsigned char> mem;
	Scratch s;
	explicit Rig(const ClassMap& m)
	{
		const int nodes = std::min(m.w * m.h, 65536);
		const size_t n = Bytes(m.w, m.h, nodes);
		mem.assign(n, 0);
		if (!Init(&s, mem.data(), n, m.w, m.h, nodes))
			std::abort();
	}
};

Query QueryOf(const ClassMap& m, const Order& o, int32_t weight, const Patch* patch)
{
	Query q;
	std::memset(&q, 0, sizeof q);
	q.map = m.map.data();
	q.w = m.w;
	q.h = m.h;
	q.fx = q.fz = (int16_t)m.foot;
	q.patch = patch;
	q.weight = weight;
	q.sx = (int16_t)o.x;
	q.sz = (int16_t)o.z;
	q.heading = o.heading;
	q.goal = o.goal;
	return q;
}

// A unit keeps 20 corners and asks again at the last one, with the heading it arrives on.
Trip Walk(Rig& rig, const ClassMap& m, const Order& o, int32_t weight, bool straighten, const Patch* patch)
{
	Trip t;
	Query q = QueryOf(m, o, weight, patch);
	q.straighten = straighten;
	t.corner.push_back({ o.x, o.z });
	for (int leg = 0; leg < 60; leg++)
	{
		Result r;
		Search(&rig.s, q, &r);
		t.pops += r.pops;
		if (r.kind != Found || r.n < 2)
			break;
		for (int i = 1; i < r.n; i++)
			t.corner.push_back(CellOf(r.pts[i][0], r.pts[i][1], m.foot));
		const P e = t.corner.back(), b = t.corner[t.corner.size() - 2];
		if (e.x == r.found_x && e.z == r.found_z)
			break;
		const int sx = Sign(e.x - b.x), sz = Sign(e.z - b.z);
		for (int d = 0; d < 8; d++)
			if (kDX[d] == sx && kDZ[d] == sz)
				q.heading = (uint16_t)(d * 0x2000);
		q.sx = (int16_t)e.x;
		q.sz = (int16_t)e.z;
		q.patch = nullptr;
	}
	t.arrived = t.corner.size() > 1 && InGoal(o.goal, t.corner.back().x, t.corner.back().z);
	return t;
}

double Length(const std::vector<P>& c)
{
	double l = 0;
	for (size_t i = 1; i < c.size(); i++)
		l += std::hypot((double)(c[i].x - c[i - 1].x), (double)(c[i].z - c[i - 1].z));
	return l;
}

// How often its turns of 25 degrees or more change side.
int Swings(const std::vector<P>& c)
{
	int n = 0, last = 0;
	for (size_t i = 2; i < c.size(); i++)
	{
		const double ax = c[i - 1].x - c[i - 2].x, az = c[i - 1].z - c[i - 2].z, bx = c[i].x - c[i - 1].x, bz = c[i].z - c[i - 1].z;
		const double a = std::atan2(ax * bz - az * bx, ax * bx + az * bz) * 180 / kPi;
		if (std::fabs(a) < 25)
			continue;
		const int side = a > 0 ? 1 : -1;
		n += last && side != last;
		last = side;
	}
	return n;
}

// The bad cells entered from a to b along one of the 8 directions; -1 when one on the way is blocked, or when b lies in
// none of them (the walk then leaves the map).
int BadCells(const ClassMap& m, P a, P b)
{
	const int sx = Sign(b.x - a.x), sz = Sign(b.z - a.z);
	int n = 0;
	while (!(a == b))
	{
		a.x += sx;
		a.z += sz;
		const int c = m.At(a.x, a.z);
		if (!c)
			return -1;
		n += c == 1;
	}
	return n;
}

// What the search charges for the path's steps, 16 straight and 22 diagonal, and its bad ground, 30 a cell: its turns
// left out.
double Charge(const ClassMap& m, const std::vector<P>& c)
{
	double sum = 0;
	for (size_t i = 1; i < c.size(); i++)
	{
		const int dx = std::abs(c[i].x - c[i - 1].x), dz = std::abs(c[i].z - c[i - 1].z);
		sum += (dx && dz ? 22 : 16) * std::max(dx, dz) + 30 * std::max(0, BadCells(m, c[i - 1], c[i]));
	}
	return sum;
}

// Whether one straight and one diagonal line walk from a to b over at most `most` bad cells, and where they meet.
bool Shortcut(const ClassMap& m, P a, P b, int most, P* via)
{
	const int dx = b.x - a.x, dz = b.z - a.z, k = std::min(std::abs(dx), std::abs(dz));
	const P mid[2] = { { a.x + Sign(dx) * k, a.z + Sign(dz) * k }, { b.x - Sign(dx) * k, b.z - Sign(dz) * k } };
	for (const P& v : mid)
	{
		const int n = BadCells(m, a, v), o = BadCells(m, v, b);
		if (n >= 0 && o >= 0 && n + o <= most)
		{
			*via = v;
			return true;
		}
	}
	return false;
}

// The path with every stretch taken straight that has a shortcut over no more bad ground: the swings gone from it were
// for nothing. Those left go round something.
std::vector<P> Straightened(const ClassMap& m, const std::vector<P>& c)
{
	std::vector<P> out(1, c[0]);
	std::vector<int> bad(c.size(), 0);
	for (size_t i = 1; i < c.size(); i++)
		bad[i] = bad[i - 1] + std::max(0, BadCells(m, c[i - 1], c[i]));
	for (size_t i = 0, j; i + 1 < c.size(); i = j)
	{
		P via = c[i];
		for (j = c.size() - 1; j > i + 1 && !Shortcut(m, c[i], c[j], bad[j] - bad[i], &via); j--) {}
		if (!(via == c[i]) && !(via == c[j]))
			out.push_back(via);
		out.push_back(c[j]);
	}
	return out;
}

bool Weaves(const ClassMap& m, const Trip& t)
{
	const int s = Swings(t.corner);
	return s >= 4 && s - Swings(Straightened(m, t.corner)) >= 4;
}

// ---- a scenario at each weight ------------------------------------------------------------------------

struct Row { double weave = 0, length = 0, charge = 0, pops = 0; int arrived = 0; };    // the means are the trips' that arrive at the base weight too
struct Answer { double blocked = 0, bad = 0; int trips = 0; std::vector<Row> row; };

// A STANDING CROWD: 100 units with 2 cells between them in the middle of the map, each an obstacle to the others until it
// has moved. A searcher's own rectangle is computed again without it, which is the patch the caller hands the search.
struct Crowd
{
	P at[100];
	std::vector<uint8_t> own[100];
	Patch patch[100];

	explicit Crowd(ClassMap& m)
	{
		const int pitch = m.foot + 2, x0 = m.w / 2 - 5 * pitch, z0 = m.h / 2 - 5 * pitch, side = 2 * m.foot + 1;
		for (int i = 0; i < 100; i++)
		{
			at[i] = { x0 + i % 10 * pitch, z0 + i / 10 * pitch };
			Put(m, at[i], 0);
		}
		for (int i = 0; i < 100; i++)
		{
			Patch& p = patch[i];
			p.x0 = at[i].x - m.foot;
			p.z0 = at[i].z - m.foot;
			p.w = p.h = side;
			Put(m, at[i], 3);
			for (int z = p.z0; z < p.z0 + side; z++) for (int x = p.x0; x < p.x0 + side; x++) own[i].push_back((uint8_t)m.Entry(x, z));
			Put(m, at[i], 0);
			p.code = own[i].data();
		}
		m.Fill();
	}
	static void Put(ClassMap& m, P u, uint8_t cell)
	{
		for (int z = u.z; z < u.z + m.foot; z++) for (int x = u.x; x < u.x + m.foot; x++) m.cell[(size_t)z * m.w + x] = cell;
	}
};

// A crowd put on the map, and the trips made its units'.
std::unique_ptr<const Crowd> StandIn(ClassMap* m, std::vector<Order>* orders)
{
	std::unique_ptr<const Crowd> crowd(new Crowd(*m));
	for (size_t i = 0; i < orders->size(); i++)
	{
		(*orders)[i].x = crowd->at[i % 100].x;
		(*orders)[i].z = crowd->at[i % 100].z;
	}
	return crowd;
}

struct Rule { double times; bool straighten; };         // a multiple of the base weight, and whether the paths are made straight

// `rules[0]` is what the others are held to: the engine's own path at the base weight.
Answer Play(const Scenario& s, const std::vector<Rule>& rules, int trips)
{
	const Ground g = MakeGround(s.ground);
	ClassMap m(g, *s.cls);
	Answer a;
	a.blocked = 100.0 * (double)std::count(m.code.begin(), m.code.end(), 0) / (double)m.code.size();
	a.bad = 100.0 * (double)std::count(m.code.begin(), m.code.end(), 1) / (double)m.code.size();
	std::vector<Order> orders = Orders(s, m, trips);
	a.trips = (int)orders.size();
	const std::unique_ptr<const Crowd> crowd = s.crowd ? StandIn(&m, &orders) : nullptr;
	Rig rig(m);
	std::vector<Trip> base;
	for (const Rule& rule : rules)
	{
		Row row;
		double walked = 0, baseWalked = 0, charge = 0, baseCharge = 0, pops = 0;
		int weave = 0, n = 0;
		for (size_t i = 0; i < orders.size(); i++)
		{
			const Trip w = Walk(rig, m, orders[i], (int32_t)std::lround(kBase * rule.times), rule.straighten, crowd ? &crowd->patch[i % 100] : nullptr);
			if (base.size() == i)
				base.push_back(w);
			row.arrived += w.arrived;
			if (!w.arrived || !base[i].arrived)
				continue;
			n++;
			weave += Weaves(m, w);
			walked += Length(w.corner);
			baseWalked += Length(base[i].corner);
			charge += Charge(m, w.corner);
			baseCharge += Charge(m, base[i].corner);
			pops += (double)w.pops;
		}
		if (n)
		{
			row.weave = 100.0 * weave / n;
			row.length = walked / baseWalked;
			row.charge = charge / baseCharge;
			row.pops = pops / n;
		}
		a.row.push_back(row);
	}
	return a;
}

// f(0) .. f(n - 1), on up to 8 threads.
template <class F> void Each(size_t n, F f)
{
	std::atomic<size_t> next(0);
	std::vector<std::thread> pool;
	const unsigned cores = std::thread::hardware_concurrency();
	for (unsigned i = 0; i < std::max(1u, std::min(8u, cores / 2)); i++)
		pool.emplace_back([&] { for (size_t k; (k = next++) < n;) f(k); });
	for (std::thread& t : pool)
		t.join();
}

std::vector<Answer> PlayAll(const std::vector<const Scenario*>& chosen, const std::vector<Rule>& rules, int trips)
{
	std::vector<Answer> a(chosen.size());
	Each(chosen.size(), [&](size_t k) { a[k] = Play(*chosen[k], rules, trips); });
	return a;
}

int Table(const std::vector<const Scenario*>& chosen, const std::vector<Rule>& rules, int trips)
{
	const std::vector<Answer> a = PlayAll(chosen, rules, trips);
	std::printf("%-34s %5s %5s", "", "block", "bad");
	for (const Rule& r : rules) std::printf(" %18s%9.2fx", r.straighten ? "straight" : "", r.times);
	std::printf("\n%-34s %5s %5s", "scenario", "%", "%");
	for (size_t i = 0; i < rules.size(); i++) std::printf(" | %5s %6s %6s %6s", "weave", "length", "charge", "pops");
	std::puts("");
	for (size_t k = 0; k < chosen.size(); k++)
	{
		std::printf("%-34s %5.1f %5.1f", chosen[k]->name, a[k].blocked, a[k].bad);
		for (const Row& r : a[k].row) std::printf(" | %4.1f%% %6.3f %6.3f %6.0f", r.weave, r.length, r.charge, r.pops);
		for (size_t i = 0; i < rules.size(); i++)
			if (a[k].row[i].arrived < trips)
				std::printf("  (%d of %d arrive at %.2fx)", a[k].row[i].arrived, a[k].trips, rules[i].times);
		std::puts("");
	}
	return 0;
}

// ---- the test -----------------------------------------------------------------------------------------

// What a weight may cost against the base weight's paths on the same trips. The base weight's own weave on up to 1 trip
// in 15 where there is much to go round, and a level may add 4 trips in 100 to that. The table of 2026-12-26 leaves room
// on both sides: 1.25 times adds at most 2.5 (3.3 with other seeds), walks 0.8 % further and crosses 7.6 % more; 4 times
// adds up to 42, walks 7.2 % further and crosses 33 % more.
const double kMoreWeave = 4.0, kLength = 1.02, kCharge = 1.10;
// Made straight, hardly a trip may still weave: at most 0.1 in 100 do, against 6.8 as found (2026-12-27).
const double kStraightWeave = 0.5;

// STRAIGHTENING, path by path: on each scenario's trips at 1, 1.25, 3 and 6 times the base weight, a path made straight
// has the same ends, crosses nothing blocked, is no longer, crosses no more bad ground and costs no more by the search's own
// charge than the path as found. It turns by no more than 90 degrees past its start, as the search does, and has no corner
// where it does not turn, and hardly one weaves. The trips are made with the ground to itself and out of a
// standing crowd in the middle of it, each on a map all explored and on one half explored.
struct Broken { int paths = 0, straighter = 0, ends = 0, blocked = 0, longer = 0, worse = 0, dearer = 0, sharp = 0, needless = 0, weave = 0; };

// The search's whole charge for a path but its bad ground, from the start's direction on: 16 a straight step, 22 a diagonal
// one, and a turn by what it turns, with 75 more less than 5 steps after the last one. And its turns past 90 degrees, and
// its corners without a turn.
int Turning(const std::vector<P>& c, uint16_t heading, int* sharp, int* needless)
{
	const int by[5] = { 0, 40, 60, 80, 100 };
	int charge = 0, last = ((heading + 0x1000) >> 13) & 7, since = 100;
	for (size_t i = 1; i < c.size(); i++)
	{
		const int dx = c[i].x - c[i - 1].x, dz = c[i].z - c[i - 1].z, steps = std::max(std::abs(dx), std::abs(dz));
		int d = 0;
		while (d < 8 && !(kDX[d] == Sign(dx) && kDZ[d] == Sign(dz))) d++;
		const int turn = std::min((d - last) & 7, (last - d) & 7);
		if (turn)
		{
			charge += by[turn] + (since < 5 ? 75 : 0);
			since = 0;
		}
		*sharp += i > 1 && turn > 2;
		*needless += i > 1 && !turn;
		charge += steps * (dx && dz ? 22 : 16);
		since += steps;
		last = d;
	}
	return charge;
}

// The bad cells of a path as its searcher reads them, patch and unexplored ground too; -1 when a line of it is blocked or in
// none of the 8 directions (it then leaves the map).
int Crossed(const Query& q, const std::vector<P>& c)
{
	const Reader rd = ReaderOf(q);
	int bad = 0;
	for (size_t i = 1; i < c.size(); i++)
		for (P at = c[i - 1]; !(at == c[i]);)
		{
			at.x += Sign(c[i].x - c[i - 1].x);
			at.z += Sign(c[i].z - c[i - 1].z);
			const int code = Code(rd, at.x, at.z);
			if (code < 1)
				return -1;
			bad += code == 1;
		}
	return bad;
}

// The whole path the last search found, from its scratch: the result has 20 corners of it.
std::vector<P> FoundPath(const Scratch& s)
{
	P at = { s.found_x, s.found_z };
	const P start = { s.start_x, s.start_z };
	std::vector<P> c(1, at);
	for (int d = s.grid[at.z * s.w + at.x].b1 & 7; !(at == start); at.x -= kDX[d], at.z -= kDZ[d])
	{
		const int here = s.grid[at.z * s.w + at.x].b1 & 7;
		if (here != d)
			c.push_back(at);
		d = here;
	}
	c.push_back(start);
	std::reverse(c.begin(), c.end());
	return c;
}

void ComparePath(Rig& rig, const ClassMap& m, Query q, Broken* b)
{
	Result r;
	q.straighten = false;
	Search(&rig.s, q, &r);
	if (r.kind != Found)
		return;
	std::vector<P> found = FoundPath(rig.s), c;
	q.straighten = true;
	Search(&rig.s, q, &r);
	for (int i = 0; i < r.n; i++)
		c.push_back(CellOf(r.pts[i][0], r.pts[i][1], m.foot));
	b->paths++;
	// one that was cut at 20 corners is held to the found path up to where it ends, or up to its corner before, as the last
	// may be of its own
	auto end = std::find(found.begin(), found.end(), c.back());
	if (r.n == kWaypoints && end == found.end())
	{
		c.pop_back();
		end = std::find(found.begin(), found.end(), c.back());
	}
	if (c.size() < 2 || !(c.front() == found.front()) || end == found.end() || (r.n < kWaypoints && end + 1 != found.end()))
	{
		b->ends++;
		return;
	}
	found.erase(end + 1, found.end());
	int sharp[2] = { 0, 0 }, needless[2] = { 0, 0 };
	const int bad[2] = { Crossed(q, found), Crossed(q, c) };
	const int charge[2] = { Turning(found, q.heading, &sharp[0], &needless[0]), Turning(c, q.heading, &sharp[1], &needless[1]) };
	b->straighter += c.size() < found.size();
	b->ends += c.size() > found.size();
	b->blocked += bad[1] < 0;
	b->longer += Length(c) > Length(found) + 1e-6;
	b->worse += bad[1] > bad[0];
	b->dearer += charge[1] + 30 * bad[1] > charge[0] + 30 * bad[0];
	b->sharp += sharp[1] > sharp[0];
	b->needless += needless[1] > 0;
	Trip t;
	t.corner = c;
	b->weave += Weaves(m, t);
}

void Compare(const Scenario& s, bool inCrowd, int trips, Broken* b)
{
	ClassMap m(MakeGround(s.ground), *s.cls);
	std::vector<Order> orders = Orders(s, m, trips);
	const std::unique_ptr<const Crowd> crowd = inCrowd ? StandIn(&m, &orders) : nullptr;
	// what the player has seen: squares of 44 blocks, about half the map together
	const int w = m.w / 2, h = m.h / 2;
	std::vector<uint16_t> explored((size_t)w * h, 0);
	Rng r(5);
	for (int k = 0; k < 24; k++)
	{
		const int x0 = r.In(-22, w - 22), z0 = r.In(-22, h - 22);
		for (int z = std::max(0, z0); z < std::min(h, z0 + 44); z++)
			for (int x = std::max(0, x0); x < std::min(w, x0 + 44); x++)
				explored[(size_t)z * w + x] = 1;
	}
	Rig rig(m);
	for (size_t i = 0; i < orders.size(); i++)
		for (double times : { 1.0, 1.25, 3.0, 6.0 })
		{
			Query q = QueryOf(m, orders[i], (int32_t)std::lround(kBase * times), crowd ? &crowd->patch[i % 100] : nullptr);
			ComparePath(rig, m, q, b);
			q.explored = explored.data();
			ComparePath(rig, m, q, b);
		}
}

int Test(const std::vector<const Scenario*>& chosen, int trips)
{
	// the rule's weights: of a lone unit, of the most units it calls few, and of more
	std::vector<Rule> rules(1, { 1.0, false });
	std::vector<unsigned> ready(1, 0);
	for (bool straighten : { false, true })
		for (unsigned n : { 1u, PathWeight::kQuiet, PathWeight::kQuiet + 1, 5000u })
		{
			const Rule rule = { (double)PathWeight::Weight(kBase, n) / kBase, straighten };
			if (rule.times == rules.back().times && rule.straighten == rules.back().straighten)
				continue;
			rules.push_back(rule);
			ready.push_back(n);
		}
	const std::vector<Answer> a = PlayAll(chosen, rules, trips);
	int failed = 0;
	for (size_t k = 0; k < chosen.size(); k++)
		if (a[k].row[0].arrived < trips)
		{
			std::printf("FAIL %s: of %d trips %d were found and %d arrive at the base weight\n", chosen[k]->name, trips, a[k].trips, a[k].row[0].arrived);
			failed++;
		}
	for (size_t i = 1; i < rules.size(); i++)
	{
		int bad = 0;
		for (size_t k = 0; k < chosen.size(); k++)
		{
			const Row& base = a[k].row[0];
			const Row& r = a[k].row[i];
			if (r.arrived < base.arrived)
			{
				std::printf("FAIL %-34s %d trips arrive, %d at the base weight\n", chosen[k]->name, r.arrived, base.arrived);
				bad++;
			}
			else if (r.weave > (rules[i].straighten ? kStraightWeave : base.weave + kMoreWeave) || r.length > kLength || r.charge > kCharge)
			{
				std::printf("FAIL %-34s %5.1f%% of the trips weave (%.1f%% at the base weight), %+.1f%% walked, %+.1f%% with the bad ground\n",
					chosen[k]->name, r.weave, base.weave, 100 * (r.length - 1), 100 * (r.charge - 1));
				bad++;
			}
		}
		std::printf("from %u units ready at once, %.2f times the base weight, %s: %d of %d scenarios fail\n\n",
			ready[i], rules[i].times, rules[i].straighten ? "made straight" : "as found", bad, (int)chosen.size());
		failed += bad;
	}
	std::vector<Broken> broken(chosen.size());
	Each(chosen.size(), [&](size_t k) { for (bool crowd : { false, true }) Compare(*chosen[k], crowd, std::min(trips, 100), &broken[k]); });
	int paths = 0, straighter = 0;
	for (size_t k = 0; k < chosen.size(); k++)
	{
		const Broken& b = broken[k];
		paths += b.paths;
		straighter += b.straighter;
		if (b.ends || b.blocked || b.longer || b.worse || b.dearer || b.sharp || b.needless || b.weave > b.paths * kStraightWeave / 100)
		{
			std::printf("FAIL %-34s made straight, %d of %d paths end elsewhere, %d lines are blocked, %d paths are longer, %d cross more bad ground, "
				"%d cost more, %d turn too sharply, %d have a corner without a turn, %d weave\n",
				chosen[k]->name, b.ends, b.paths, b.blocked, b.longer, b.worse, b.dearer, b.sharp, b.needless, b.weave);
			failed++;
		}
	}
	if (!straighter)
	{
		std::puts("FAIL nothing is made straight");
		failed++;
	}
	std::printf("made straight: %d paths, %d with fewer corners than found\n%d checks failed\n", paths, straighter, failed);
	return failed ? 1 : 0;
}

// ---- for the test in the game ---------------------------------------------------------------------------

struct Group { std::vector<P> unit, leg; };     // cells; leg[0] is where it stands

double Distance(P a, P b) { return std::hypot((double)(a.x - b.x), (double)(a.z - b.z)); }

double Apart(P a, P b, P c, P d)                // the least distance of two stretches, near enough
{
	double best = 1e9;
	for (int i = 0; i <= 16; i++)
		for (int k = 0; k <= 16; k++)
		{
			const double x = a.x + (b.x - a.x) * i / 16.0, z = a.z + (b.z - a.z) * i / 16.0;
			best = std::min(best, std::hypot(x - c.x - (d.x - c.x) * k / 16.0, z - c.z - (d.z - c.z) * k / 16.0));
		}
	return best;
}

struct Planner
{
	const ClassMap& m;
	const std::vector<int> region;
	Rng r;
	std::vector<Group> all;

	Planner(const ClassMap& map, uint64_t seed) : m(map), region(map.Regions()), r(seed) {}

	int RegionOf(P p) const { return region[(size_t)p.z * m.w + p.x]; }
	bool Open(P p) const
	{
		const int margin = 26;
		return p.x > margin && p.z > margin && p.x < m.w - margin && p.z < m.h - margin && m.At(p.x, p.z) == 3;
	}
	// A block of units around `at`, of the places nearest to it.
	bool Stand(P at, int size, std::vector<P>* unit) const
	{
		const int pitch = m.foot + 2, reach = (int)(std::sqrt((double)size) * 0.9) + 1;
		for (int b = -reach; b <= reach; b++)
			for (int a = -reach; a <= reach; a++)
			{
				const P u = { at.x + a * pitch, at.z + b * pitch };
				if (Open(u) && RegionOf(u) == RegionOf(at))
					unit->push_back(u);
			}
		if ((int)unit->size() < size)
			return false;
		auto ring = [at](P p) { return std::max(std::abs(p.x - at.x), std::abs(p.z - at.z)); };
		std::stable_sort(unit->begin(), unit->end(), [ring](P a, P b) { return ring(a) < ring(b); });
		unit->resize((size_t)size);
		return true;
	}
	// Whether a group can walk from the last of `leg` to `to` and rest there, clear of the other groups' ways.
	bool Leads(const std::vector<P>& leg, P to) const
	{
		if (!Open(to) || RegionOf(to) != RegionOf(leg[0]) || (leg.size() > 1 && Distance(to, leg[0]) <= 50))
			return false;
		int room = 0;
		for (int b = -8; b <= 8; b += 2) for (int a = -8; a <= 8; a += 2) room += m.At(to.x + a, to.z + b) != 0;
		if (room < 60)
			return false;
		for (const Group& o : all)
			for (size_t i = 1; i < o.leg.size(); i++)
				if (Apart(leg.back(), to, o.leg[i - 1], o.leg[i]) <= 34)
					return false;
		return true;
	}
	bool Place(int size)
	{
		for (int tries = 0; tries < 40000; tries++)
		{
			Group g;
			const P at = { r.In(26, m.w - 26), r.In(26, m.h - 26) };
			if (!Open(at) || !Stand(at, size, &g.unit))
				continue;
			g.leg.push_back(at);
			for (int i = 0; i < 400 && g.leg.size() < 3; i++)
			{
				const double a = r.Unit() * 2 * kPi, far = r.In(80, 115);
				const P to = { g.leg.back().x + (int)std::lround(far * std::cos(a)), g.leg.back().z + (int)std::lround(far * std::sin(a)) };
				if (Leads(g.leg, to))
					g.leg.push_back(to);
			}
			if (g.leg.size() == 3)
			{
				all.push_back(g);
				return true;
			}
		}
		return false;
	}
};

void PrintPlaces(const char* name, const std::vector<P>& cells, int foot)
{
	std::printf("\"%s\": [", name);
	for (size_t i = 0; i < cells.size(); i++)
	{
		const P c = Centre(cells[i], foot);
		std::printf("%s[%d, %d]", i ? ", " : "", c.x, c.z);
	}
	std::printf("], ");
}

int Plan(const ClassMap& m, uint64_t seed, const std::vector<int>& sizes)
{
	Planner p(m, seed);
	for (int size : sizes)
		if (!p.Place(size))
		{
			std::fprintf(stderr, "no room for a group of %d\n", size);
			return 2;
		}
	std::printf("[");
	for (size_t i = 0; i < p.all.size(); i++)
	{
		const Group& g = p.all[i];
		std::printf("%s{", i ? ",\n" : "");
		PrintPlaces("units", g.unit, m.foot);
		PrintPlaces("legs", g.leg, m.foot);
		std::printf("\"rest\": %.0f}", 40 + 13 * m.foot * std::sqrt((double)g.unit.size()));
	}
	std::puts("]");
	return 0;
}

int Judge(const ClassMap& m)
{
	Rig rig(m);
	char line[1024];
	while (std::fgets(line, sizeof line, stdin))
	{
		Trip t;
		for (char* p = std::strtok(line, " \n"); p; p = std::strtok(nullptr, " \n"))
		{
			int x, z;
			if (std::sscanf(p, "%d,%d", &x, &z) == 2)
				t.corner.push_back(CellOf(x, z, m.foot));
		}
		if (t.corner.size() < 2)
		{
			std::puts("0 0 0");
			continue;
		}
		Order o;
		o.x = t.corner[0].x;
		o.z = t.corner[0].z;
		const double a = std::atan2(-(double)(t.corner[1].x - o.x), -(double)(t.corner[1].z - o.z));   // heading 0 is -z, 0x4000 is -x
		o.heading = (uint16_t)(int)std::lround(a / (2 * kPi) * 65536);
		o.goal = GoalAt(MOVE, t.corner.back().x, t.corner.back().z, m.foot);
		const Trip base = Walk(rig, m, o, kBase, false, nullptr);
		std::printf("%d %.1f %.1f\n", (int)Weaves(m, t), Length(t.corner), base.arrived ? Length(base.corner) : 0.0);
	}
	return 0;
}

// ---- crowd costs (PathCrowd.h) ------------------------------------------------------------------------------

struct Spread
{
	int found = 0;              // the paths
	double length = 0;          // theirs together
	long pops = 0;
	int busiest = 0;            // the most paths over one cell, away from both ends
	long met = 0;               // over every cell, the paths one way that have one the other way against them
};

// A group sent to one point, one search after another, its paths booked as Pathfinder.cpp books them if `crowd`; with
// `meet`, every second unit goes the other way instead, from there to where the group stands. False if a booking is left
// once every path has been given back.
bool Send(const ClassMap& m, const Group& g, bool meet, bool crowd, Spread* s)
{
	const int kEnds = 34;       // cells round both ends, where every path is close to the others
	Rig rig(m);
	std::vector<PathCrowd::Count> load(PathCrowd::Counts(m.w, m.h));
	const int bw = PathCrowd::Side(m.w), bh = PathCrowd::Side(m.h);
	std::vector<PathCrowd::Route> routes;
	std::vector<int> on[2];     // the paths over each cell, each way
	on[0].resize((size_t)m.w * m.h);
	on[1] = on[0];
	Rng rng(5);
	for (size_t i = 0; i < g.unit.size(); i++)
	{
		const uint32_t speed = i % 3 ? 0x18000 : 0xC000;
		const int way = meet && i % 2;
		const P to = g.leg[!way];
		P from = g.unit[i];
		if (way)
		{
			from = { from.x + g.leg[1].x - g.leg[0].x, from.z + g.leg[1].z - g.leg[0].z };
			if (m.At(from.x, from.z) != 3)
				from = g.leg[1];
		}
		Order o = { from.x, from.z, 0, GoalAt(MOVE, to.x, to.z, m.foot) };
		Query q = QueryOf(m, o, kBase, nullptr);
		q.straighten = true;
		if (crowd)
			q.crowd = { load.data(), bw, bh, PathCrowd::Own(speed) };
		Result r;
		Search(&rig.s, q, &r);
		s->pops += r.pops;
		if (r.kind != Found || r.n < 2)
			continue;
		s->found++;
		std::vector<P> corner;
		for (int k = 0; k < r.n; k++)
			corner.push_back(CellOf(r.pts[k][0], r.pts[k][1], m.foot));
		routes.push_back(PathCrowd::RouteOf(r.pts, r.n, m.foot, m.foot, PathCrowd::Amount(speed)));
		PathCrowd::Book(load.data(), bw, bh, routes.back(), 1);
		s->length += Length(corner);
		for (size_t k = 1; k < corner.size(); k++)
		{
			const P a = corner[k - 1], b = corner[k];
			const int n = std::max(std::abs(b.x - a.x), std::abs(b.z - a.z));
			for (int j = 0; j < n; j++)
			{
				const P at = { a.x + (b.x - a.x) * j / n, a.z + (b.z - a.z) * j / n };
				if (Distance(at, g.leg[0]) > kEnds && Distance(at, g.leg[1]) > kEnds)
					s->busiest = std::max(s->busiest, ++on[way][(size_t)at.z * m.w + at.x]);
			}
		}
	}
	for (size_t i = 0; i < on[0].size(); i++)
		s->met += std::min(on[0][i], on[1][i]);
	for (PathCrowd::Route& r : routes)      // each unit goes some of its way, by a few steps at a time, and then stops
	{
		for (int go = rng.In(0, 60); go > 0 && r.leg + 1 < r.n; go--)
		{
			const int n = PathCrowd::Length(r, r.leg), to = r.step + rng.In(0, 5);
			if (to < n)
				PathCrowd::Pass(load.data(), bw, bh, &r, r.leg, to);
			else if (r.leg + 2 < r.n)
				PathCrowd::Pass(load.data(), bw, bh, &r, r.leg + 1, 0);
			else
				break;
		}
		PathCrowd::Book(load.data(), bw, bh, r, -1);
	}
	for (const PathCrowd::Count& c : load)
		if (c.load())
			return false;
	return true;
}

int CrowdTest()
{
	const char* const kOn[] = { "flat", "flat-rocks", "flat-walls", "bumps-rocks", "hills", "craters" };
	// MEASURED 2026-12-28 with the charges as they are: 0.23 to 0.68 of the busiest cell's paths, 0 to 0.63 of the cells walked
	// both ways; with paths against the searcher charged like the others, 1.1 to 11 of these on five of the six grounds.
	const double kSpread = 0.7, kMet = 0.7;
	const double kLonger[] = { 1.15, 1.3 }, kMorePops[] = { 4, 6 };     // one group; two that change places
	int failed = 0;
	for (const char* ground : kOn)
	{
		const ClassMap m(MakeGround(ground), kSmall);
		Planner p(m, 3);
		const bool placed = p.Place(200);
		for (const bool meet : { false, true })
		{
			Spread alone, crowd;
			const bool given_back = placed && Send(m, p.all[0], meet, false, &alone) && Send(m, p.all[0], meet, true, &crowd);
			const bool less = meet ? crowd.met <= alone.met * kMet : crowd.busiest <= alone.busiest * kSpread;
			const bool ok = given_back && alone.found > 100 && crowd.found >= alone.found && less && crowd.length <= alone.length * kLonger[meet] &&
				crowd.pops <= alone.pops * kMorePops[meet];
			std::printf("%s crowd costs, %-12s %3d paths, %3d without; ", ok ? "ok  " : "FAIL", ground, crowd.found, alone.found);
			if (meet)
				std::printf("two groups change places: %5ld times a cell is walked both ways, %5ld without; ", crowd.met, alone.met);
			else
				std::printf("one group: the busiest cell has %3d of them, %3d without; ", crowd.busiest, alone.busiest);
			std::printf("%+5.1f%% walked, %.2f times the cells searched%s\n", 100 * (crowd.length / alone.length - 1), (double)crowd.pops / alone.pops,
				given_back ? "" : "; bookings are left when every path is given back");
			failed += !ok;
		}
	}
	return failed;
}

const Class& ClassNamed(const std::string& name) { return name == kLarge.name ? kLarge : name == kClimber.name ? kClimber : kSmall; }
}

int main(int argc, char** argv)
{
	std::vector<const Scenario*> chosen;
	std::string only;
	int trips = 1000;
	bool straight = false;
	std::vector<double> times;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		if (a == "--list")
		{
			for (const Scenario& s : kScenarios) std::printf("%-34s %-12s %s\n", s.name, s.ground, s.cls->name);
			for (const GroundKind& g : kGrounds) std::printf("  ground %-12s %s\n", g.name, g.what);
			return 0;
		}
		if (a == "--ground" && i + 2 < argc)
		{
			const Ground g = MakeGround(argv[i + 1]);
			std::FILE* f = std::fopen(argv[i + 2], "wb");
			if (!f)
				return 2;
			const uint32_t head[3] = { (uint32_t)g.w, (uint32_t)g.h, (uint32_t)g.sea };
			std::fwrite(head, 4, 3, f);
			std::fwrite(g.height.data(), 1, g.height.size(), f);
			std::fwrite(g.solid.data(), 1, g.solid.size(), f);
			return std::fclose(f) ? 2 : 0;
		}
		if (a == "--plan" && i + 4 < argc)
		{
			std::vector<int> sizes;
			for (char* p = std::strtok(argv[i + 4], ","); p; p = std::strtok(nullptr, ",")) sizes.push_back(std::atoi(p));
			return Plan(ClassMap(MakeGround(argv[i + 1]), ClassNamed(argv[i + 2])), std::strtoull(argv[i + 3], nullptr, 10), sizes);
		}
		if (a == "--judge" && i + 2 < argc)
			return Judge(ClassMap(MakeGround(argv[i + 1]), ClassNamed(argv[i + 2])));
		if (a == "--only" && i + 1 < argc)
			only = argv[++i];
		else if (a == "--trips" && i + 1 < argc)
			trips = std::atoi(argv[++i]);
		else if (a == "--straight")
			straight = true;
		else if (a == "--times" && i + 1 < argc)
			for (char* p = std::strtok(argv[++i], ","); p; p = std::strtok(nullptr, ",")) times.push_back(std::atof(p));
		else
		{
			std::printf("not an option: %s\n", a.c_str());
			return 2;
		}
	}
	for (const Scenario& s : kScenarios)
		if (std::string(s.name).find(only) != std::string::npos)
			chosen.push_back(&s);
	if (chosen.empty() || trips < 1)
	{
		std::puts(chosen.empty() ? "no such scenario" : "--trips takes a number above 0");
		return 2;
	}
	if (times.empty())
	{
		const int crowd = only.empty() ? CrowdTest() : 0;
		return Test(chosen, trips) || crowd ? 1 : 0;
	}
	std::vector<Rule> rules(1, { 1.0, false });
	for (double t : times)
		rules.push_back({ t, straight });
	return Table(chosen, rules, trips);
}
