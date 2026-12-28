// Offline test of ModelFile.h: what Mend() leaves, the engine can load and draw.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined model_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 model_file_test.cpp
//   ./t --files FILE...     each is a real model: nothing mended, and no byte changed but the 4-byte
//                           values Result::harmless counts (point lists padded, selections without faces),
//                           and the root piece's fit to the ground (0x48A490) reads the same corners.
//                           A fit is listed for every model; only a unit's is fitted, so one listed
//                           that no unit uses (a weapon's, a feature's) changes nothing.
//
// Engine below makes the engine's accesses on the block the file is read to, in its order and with its
// 32-bit pointers (0x4CB4C0, 0x4CB370, 0x4CB590, 0x42A140, the draws). It spells out the offsets
// rather than using ModelFile.h's, on purpose: a mistake in either reading shows up as a
// disagreement. The fuzzing runs it on every file mended, and as a control on the files as they were.

#include "../ModelFile.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

using ModelFile::Bytes;
using ModelFile::Result;
typedef std::uint32_t u32;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static void Put32(Bytes& f, std::size_t at, u32 v) { std::memcpy(&f[at], &v, 4); }
static void Put16(Bytes& f, std::size_t at, u32 v) { f[at] = static_cast<std::uint8_t>(v); f[at + 1] = static_cast<std::uint8_t>(v >> 8); }

class Engine
{
public:
	explicit Engine(const Bytes& file) : b(file), fault(nullptr) {}

	// The first access that leaves the block, or what else stops the game, or null.
	const char* Run()
	{
		const u32 root = kBase;
		if (b.size() < 0x34) return "header";
		Relocate(root, 1);
		if (!fault) Turn(root, 1);
		if (!fault) Draw(root, 1);
		return fault;
	}

private:
	static const u32 kBase = 0x10000000;
	void Fail(const char* what) { if (!fault) fault = what; }
	bool In(u32 p, u32 n, const char* what)
	{
		if (p - kBase <= b.size() && n <= b.size() - (p - kBase)) return true;
		Fail(what);
		return false;
	}
	u32 Get(u32 p, const char* what) { u32 v = 0; if (In(p, 4, what)) std::memcpy(&v, &b[p - kBase], 4); return v; }
	u32 Half(u32 p, const char* what) { return In(p, 2, what) ? b[p - kBase] | (b[p - kBase + 1] << 8) : 0; }
	void Set(u32 p, u32 v, const char* what) { if (In(p, 4, what)) std::memcpy(&b[p - kBase], &v, 4); }
	void Add(u32 p, const char* what) { Set(p, Get(p, what) + kBase, what); }
	void Text(u32 p, const char* what)
	{
		while (In(p, 1, what) && b[p - kBase]) ++p;
	}

	// 0x4CB4C0, and the sort of the faces, 0x4CB370.
	void Relocate(u32 node, int depth)
	{
		if (depth > 5000) return Fail("stack");
		if (Get(node + 0x1C, "node")) Add(node + 0x1C, "node");
		if (Get(node + 0x20, "node")) Add(node + 0x20, "node");
		Add(node + 0x24, "node");
		Add(node + 0x28, "node");
		for (const u32 link : { node + 0x2C, node + 0x30 })
			if (!fault && Get(link, "node"))
			{
				Add(link, "node");
				Relocate(Get(link, "node"), depth + 1);
			}
		const std::int32_t faces = static_cast<std::int32_t>(Get(node + 8, "node"));
		const u32 first = Get(node + 0x28, "node"), points = Get(node + 0x24, "node");
		for (std::int32_t i = 0; i < faces && !fault; ++i)
		{
			const u32 face = first + i * 0x20;
			if (Get(face + 8, "face")) Add(face + 8, "face");
			Add(face + 0xC, "face");
			if (Get(face + 0x10, "face")) Add(face + 0x10, "face");
		}
		const u32 selection = Get(node + 0xC, "node");
		if (selection != 0xFFFFFFFFu && faces > 0)
		{
			for (u32 i = 0; i < 0x20 && !fault; i += 4)
			{
				const u32 a = Get(first + selection * 0x20 + i, "selection");
				Set(first + selection * 0x20 + i, Get(first + i, "selection"), "selection");
				Set(first + i, a, "selection");
			}
			Set(node + 0xC, 0, "node");
		}
		for (std::int32_t i = 1; faces > 2 && i < faces && !fault; ++i)
		{
			const std::int32_t count = static_cast<std::int32_t>(Get(first + i * 0x20 + 4, "face"));
			const u32 list = Get(first + i * 0x20 + 0xC, "face");
			for (std::int32_t k = 0; k < count && !fault; ++k)
				Get(points + Half(list + k * 2, "sort points") * 12 + 4, "sort vertex");
			if (!count) Fail("divide");
		}
	}

	// 0x4CB590: the vertices and the place turned round, in the file's block.
	void Turn(u32 node, int depth)
	{
		const std::int32_t count = static_cast<std::int32_t>(Get(node + 4, "turn"));
		const u32 points = Get(node + 0x24, "turn");
		for (std::int32_t i = 0; i < count && !fault; ++i)
			for (const u32 at : { points + i * 12, points + i * 12 + 8 })
				Set(at, 0 - Get(at, "turn vertex"), "turn vertex");
		for (const u32 at : { node + 0x10, node + 0x18 })
			Set(at, 0 - Get(at, "turn"), "turn");
		for (const u32 link : { node + 0x2C, node + 0x30 })
			if (!fault && Get(link, "turn"))
				Turn(Get(link, "turn"), depth + 1);
	}

	// What the draws, the match of textures and of the script's pieces, and the slope read.
	void Draw(u32 node, int depth)
	{
		const u32 name = Get(node + 0x1C, "piece");
		if (!name) return Fail("no name");
		Text(name, "name");
		const std::int32_t vertices = static_cast<std::int32_t>(Get(node + 4, "piece")), faces = static_cast<std::int32_t>(Get(node + 8, "piece"));
		if (vertices > 2000) return Fail("vertices on the stack");
		if (faces > 2000) return Fail("normals on the stack");
		const u32 first = Get(node + 0x28, "piece"), points = Get(node + 0x24, "piece");
		const std::int32_t selection = static_cast<std::int32_t>(Get(node + 0xC, "piece"));
		const auto vertex = [&](u32 list, std::int32_t k, const char* what, bool onStack = true)
		{
			const u32 v = Half(list + k * 2, what);
			Get(points + v * 12, what);
			if (onStack && static_cast<std::int32_t>(v) >= vertices) Fail(what);        // a copy of the vertices on the stack
		};
		if (selection >= 0)
			for (std::int32_t k = 0; k < 4 && !fault; ++k)
				vertex(Get(first + static_cast<u32>(selection) * 0x20 + 0xC, "selection box"), k, "selection box", false);
		for (std::int32_t i = selection == -1 ? 0 : 1; i < faces && !fault; ++i)
		{
			const u32 face = first + i * 0x20, list = Get(face + 0xC, "draw"), texture = Get(face + 0x10, "draw"), flags = Get(face + 0x1C, "draw");
			const std::int32_t count = static_cast<std::int32_t>(Get(face + 4, "draw"));
			if (count > 25) Fail("points on the stack");
			for (std::int32_t k = 0; k < (count > 3 ? count : 3) && !fault; ++k)
				vertex(list, k, "draw points");
			if (texture) Text(texture, "texture");
			else if (!(flags & 1) && (flags & 2)) Fail("sequence");
		}
		for (const u32 link : { node + 0x2C, node + 0x30 })
			if (!fault && Get(link, "piece"))
				Draw(Get(link, "piece"), depth + 1);
	}

	Bytes b;
	const char* fault;
};

// A chain of pieces, child and sibling in turn, each with its vertices, faces, lists and names.
struct Shape { int pieces, vertices, faces, points; bool selection; };
static const u32 kPiece = 0x34;

static Bytes Make(const Shape& s)
{
	Bytes f(s.pieces * kPiece, 0);
	const auto grow = [&f](std::size_t n) { const u32 at = static_cast<u32>(f.size()); f.resize(at + n); return at; };
	for (int p = 0; p < s.pieces; ++p)
	{
		const u32 node = p * kPiece;
		Put32(f, node, 1);
		Put32(f, node + 0x04, s.vertices);
		Put32(f, node + 0x08, s.faces);
		Put32(f, node + 0x0C, s.selection && p == 0 ? s.faces - 1 : 0xFFFFFFFFu);
		Put32(f, node + 0x10, p * 0x10000);
		if (p + 1 < s.pieces) Put32(f, node + (p % 3 ? 0x2C : 0x30), node + kPiece);
		const u32 name = grow(8);
		std::snprintf(reinterpret_cast<char*>(&f[name]), 8, "p%d", p % 1000000);
		Put32(f, node + 0x1C, name);
		const u32 points = grow(s.vertices * 12);
		Put32(f, node + 0x24, points);
		for (int v = 0; v < s.vertices * 3; ++v) Put32(f, points + v * 4, (v * 7919 % 64 - 32) * 65536);
		const u32 faces = grow(s.faces * 0x20);
		Put32(f, node + 0x28, faces);
		for (int i = 0; i < s.faces; ++i)
		{
			const u32 list = grow(s.points * 2), face = faces + i * 0x20;
			for (int k = 0; k < s.points; ++k) Put16(f, list + k * 2, (i + k) % s.vertices);
			Put32(f, face, i);
			Put32(f, face + 4, s.points);
			Put32(f, face + 0xC, list);
			if (i % 2) Put32(f, face + 0x10, name);
			Put32(f, face + 0x1C, i % 2 ? 0 : 1);
		}
	}
	return f;
}

static const Shape kShapes[] = {
	{ 1, 8, 6, 4, true }, { 5, 8, 6, 4, true }, { 3, 5, 1, 4, false }, { 2, 12, 3, 8, true }, { 1, 2000, 2000, 3, false },
	{ 1, 30, 4, 25, true }, { 4, 3, 0, 3, false }, { 4000, 4, 1, 4, false },
};

static void TestWhole()
{
	for (const Shape& s : kShapes)
	{
		Bytes f = Make(s);
		const Bytes before = f;
		CHECK(!Engine(f).Run(), "the model of the engine faults on a whole file: %s", Engine(f).Run());
		const Result r = ModelFile::Mend(f);
		CHECK(!r.Mended() && f.size() > before.size() && std::equal(before.begin(), before.end(), f.begin()), "a whole file changed");
		CHECK(!Engine(f).Run(), "and once through Mend(): %s", Engine(f).Run());
	}
}

// One value written in a whole file. `fault`: what the engine does with it.
struct Edit { const char* name; u32 at, value; const char* fault; };

static void TestEdits()
{
	const Shape s = { 3, 8, 6, 4, true };
	const Bytes whole = Make(s);
	const u32 points = ModelFile::Read32(&whole[0x24]), faces = ModelFile::Read32(&whole[0x28]), list = ModelFile::Read32(&whole[faces + 0x2C]);
	const Edit edits[] = {
		{ "vertices past the file", 0x04, 0x10000, "turn vertex" },     { "2^31 - 1 vertices", 0x04, 0x7FFFFFFF, "turn vertex" },
		{ "no vertices", 0x04, 0, "draw points" },                    { "negative vertices", 0x04, 0x80000000, "draw points" },
		{ "faces past the file", 0x08, 0x10000, "face" },               { "no faces, and a selection", 0x08, 0, nullptr },
		{ "a selection past the faces", 0x0C, 0x00100000, "selection" }, { "a selection before them", 0x0C, 0xFFFFFFFE, nullptr },
		{ "a name past the file", 0x1C, 0x7FFFFFF0, "name" },           { "no name", 0x1C, 0, "no name" },
		{ "vertices outside", 0x24, 0x40000000, "sort vertex" },        { "faces outside", 0x28, 0x40000000, "face" },
		{ "a child outside", 0x30, 0x40000000, "node" },                { "a sibling that is itself", kPiece + 0x2C, 0x34, "node" },
		{ "vertices over the pieces", 0x24, 0x34, nullptr },
		{ "a face of no points", faces + 0x24, 0, "divide" },           { "a face of -1 points", faces + 0x24, 0xFFFFFFFF, nullptr },
		{ "a face of 2^16 points", faces + 0x24, 0x10000, nullptr },     { "a list outside", faces + 0x2C, 0x40000000, "sort points" },
		{ "a vertex past the piece's", list, 0x00FF00FF, nullptr },      { "a texture outside", faces + 0x30, 0x40000000, "texture" },
		{ "a moving face with no texture", faces + 0x5C, 2, "sequence" },
		{ "a vertex count in the place of a list", faces + 0x2C, points, nullptr },
	};
	for (const Edit& e : edits)
	{
		Bytes f = whole;
		Put32(f, e.at, e.value);
		const char* const was = Engine(f).Run();
		CHECK(!e.fault || (was && !std::strcmp(was, e.fault)), "%s: the engine faults on %s, not %s", e.name, was ? was : "nothing", e.fault);
		const Result r = ModelFile::Mend(f);
		CHECK(r.Mended() || !std::strcmp(e.name, "no faces, and a selection"), "%s: not mended", e.name);     // mended, and no damage
		CHECK(!r.unusable && !Engine(f).Run(), "%s: mended, and still %s", e.name, Engine(f).Run());
	}
}

static void TestPieces()
{
	{   // a chain longer than the stack has room for
		Bytes f = Make({ 9000, 3, 0, 3, false });
		CHECK(Engine(f).Run() && !std::strcmp(Engine(f).Run(), "stack"), "a long chain does not fault");
		CHECK(ModelFile::Mend(f).pieces == 1 && !Engine(f).Run(), "a long chain not cut");
	}
	{   // a dropped face takes only itself; the selection follows its face
		Bytes f = Make({ 1, 8, 6, 4, true });
		const u32 faces = ModelFile::Read32(&f[0x28]);
		Put32(f, faces + 0x2C, 0x40000000);
		const Result r = ModelFile::Mend(f);
		CHECK(r.faces == 1 && ModelFile::Read32(&f[8]) == 5 && ModelFile::Read32(&f[0xC]) == 4 && ModelFile::Read32(&f[faces + 0x20]) == 2, "the wrong face dropped");
	}
	for (std::size_t n = 0; n < 0x34; ++n)
	{
		Bytes f(n, 0xFF);
		CHECK(ModelFile::Mend(f).unusable && !Engine(f).Run(), "%u bytes: %s", static_cast<unsigned>(n), Engine(f).Run());
	}
	{   // a shorter list, which the draws read past, is no damage
		Bytes f = Make({ 1, 8, 2, 2, false });
		const Bytes before = f;
		Put16(f, before.size() - 4, 7);
		CHECK(!ModelFile::Mend(f).Mended() && !Engine(f).Run(), "a face of two points: %s", Engine(f).Run());
	}
}

static void TestShort()
{
	const Bytes whole = Make(kShapes[1]);
	for (std::size_t n = 0; n < whole.size(); ++n)
	{
		Bytes f(whole.begin(), whole.begin() + n);
		ModelFile::Mend(f);
		CHECK(!Engine(f).Run(), "cut to %u: %s", static_cast<unsigned>(n), Engine(f).Run());
	}
}

static void TestRows()
{
	const std::int32_t box[] = { 0, 0, 10, 0, 10, 50, 0, 50 };               // 50 rows
	CHECK(ModelFile::Rows(box + 1, 2, 4, 0, 1000) == 50 && ModelFile::Rows(box + 1, 2, 4, 10, 30) == 20, "a box");
	const std::int32_t saw[] = { 0, 0, 1, 100, 2, 0, 3, 100, 4, 0, 5, 100 };     // up and down: 300
	CHECK(ModelFile::Rows(saw + 1, 2, 6, 0, 1000) == 300, "a saw");
	const std::int32_t far[] = { 0, INT32_MIN, 0, INT32_MAX, 0, 0 };
	CHECK(ModelFile::Rows(far + 1, 2, 3, INT32_MIN, INT32_MAX) == 0xFFFFFFFFll, "the extremes");
}

static void Fuzz(unsigned seed, int rounds)
{
	std::mt19937 random(seed);
	const auto below = [&random](u32 n) { return static_cast<u32>(random() % n); };
	int faulted = 0;
	for (int round = 0; round < rounds; ++round)
	{
		Bytes f = Make(kShapes[below(4)]);
		const u32 size = static_cast<u32>(f.size());
		static const u32 values[] = { 0, 1, 2, 3, 25, 26, 0x34, 2000, 2001, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFFFFFC };
		for (u32 n = 1 + below(6); n; --n)
		{
			// the pieces and the first faces more often than the rest
			const u32 at = below(3) ? below(0x34 * 2 / 4) * 4 : below(size / 4) * 4;
			const u32 value = below(3) == 0 ? values[below(13)] : below(2) ? below(size + 64) : random();
			if (below(4)) Put32(f, at, value);
			else Put16(f, at, value);
		}
		if (below(8) == 0) f.resize(below(size));
		faulted += Engine(f).Run() != nullptr;
		Bytes mended = f;
		ModelFile::Mend(mended);
		const char* const fault = Engine(mended).Run();
		CHECK(!fault, "seed %u, round %d: %s", seed, round, fault);
		Bytes again(mended);
		ModelFile::Mend(again);
		CHECK(!Engine(again).Run(), "seed %u, round %d: mended twice: %s", seed, round, Engine(again).Run());
	}
	std::printf("fuzz: %d rounds, the engine's model faults on %d unmended\n", rounds, faulted);
	CHECK(faulted > rounds / 4, "the control faults too seldom");
}

// How many 4-byte fields of `before` differ in `after`, each counted from its first differing byte.
static u32 ChangedFields(const Bytes& before, const Bytes& after)
{
	u32 fields = 0;
	for (std::size_t at = 0; at < before.size(); ++at)
		if (before[at] != after[at])
		{
			++fields;
			at += 3;
		}
	return fields;
}

// What the fit to the ground (0x48A490) reads of the root piece: its selection, and the four corners of
// that face as vertices of the root's own array, "outside" where a read leaves the file. Spelled out
// with the offsets of Engine, not ModelFile.h's.
static std::string RootFit(const Bytes& f)
{
	const auto get = [&f](u32 at, bool& out) { u32 v = 0; if (at <= f.size() && f.size() - at >= 4) std::memcpy(&v, &f[at], 4); else out = true; return v; };
	bool out = false;
	const std::int32_t selection = static_cast<std::int32_t>(get(0xC, out));
	if (out) return "no root";
	if (selection < 0) return "no fit";
	const u32 list = get(get(0x28, out) + static_cast<u32>(selection) * 0x20 + 0xC, out), points = get(0x24, out);
	std::string fit = "selection " + std::to_string(selection) + ":";
	for (u32 k = 0; k < 4 && !out; ++k)
	{
		const u32 at = list + k * 2;
		const u32 v = at <= f.size() && f.size() - at >= 2 ? f[at] | (f[at + 1] << 8) : (out = true, 0);
		for (u32 c = 0; c < 3 && !out; ++c)
			fit += " " + std::to_string(static_cast<std::int32_t>(get(points + v * 12 + c * 4, out)));
	}
	return out ? fit + " outside" : fit;
}

static int RunFiles(int count, char** names)
{
	int changed = 0, fits = 0;
	u32 harmless = 0;
	for (int i = 0; i < count; ++i)
	{
		std::FILE* const file = std::fopen(names[i], "rb");
		if (!file) { std::printf("%s: cannot be opened\n", names[i]); ++changed; continue; }
		Bytes f;
		std::uint8_t part[4096];
		for (std::size_t n; (n = std::fread(part, 1, sizeof(part), file)) > 0;) f.insert(f.end(), part, part + n);
		std::fclose(file);
		const Bytes before = f;
		const Result r = ModelFile::Mend(f);
		harmless += r.harmless;
		const u32 fields = r.unusable ? 0 : ChangedFields(before, f);
		if (r.Mended() || fields > r.harmless)
		{
			++changed;
			std::printf("%s: %s: %u links, %u vertices, %u faces, %u others, %u harmless, %u fields changed; the engine as it was: %s\n",
				names[i], r.unusable ? "REPLACED" : "MENDED", r.pieces, r.vertices, r.faces, r.others, r.harmless, fields,
				Engine(before).Run() ? Engine(before).Run() : "no fault");
		}
		if (const char* const fault = Engine(f).Run()) { ++changed; std::printf("%s: still faults: %s\n", names[i], fault); }
		// A harmless change must not reach the simulation: the unit stands at the same height and tilt.
		if (!r.unusable && RootFit(before) != RootFit(f))
		{
			++fits;
			std::printf("%s: FIT CHANGED: %s -> %s\n", names[i], RootFit(before).c_str(), RootFit(f).c_str());
		}
	}
	std::printf("%d files, %d changed, %u harmless values changed, %d fits to the ground changed\n", count, changed, harmless, fits);
	return changed || fits ? 1 : 0;
}

int main(int argc, char** argv)
{
	if (argc > 1 && !std::strcmp(argv[1], "--files")) return RunFiles(argc - 2, argv + 2);
	TestWhole();
	TestEdits();
	TestPieces();
	TestShort();
	TestRows();
	Fuzz(argc > 1 ? std::atoi(argv[1]) : 1, argc > 2 ? std::atoi(argv[2]) : 20000);
	std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
	return g_failures ? 1 : 0;
}
