// Offline test of HpiFile.h: what Directory leaves, the engine can follow; what Unpack writes fits.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined -DWITH_ZLIB hpi_file_test.cpp -lz -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 hpi_file_test.cpp              (without zlib: method 2 is tried on stored blocks only)
//   ./t --files FILE...    each is a real archive: opened as the engine does, byte for byte, with nothing
//                          left out, and every piece of every file unpacked, as zlib does when it is there
//
// Relocate() below makes the engine's accesses (0x4BDF85, 0x4BE010), and Follow() those of everything that
// looks for files afterwards, each tested against the directory it belongs in. They spell out the layout
// rather than using HpiFile.h's, on purpose: do not "tidy" them by sharing it.

#include "../HpiFile.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <set>
#include <string>

#ifdef WITH_ZLIB
#include <zlib.h>
#endif

static std::uint32_t Get(const std::uint8_t* at) { return LeBytes::Read32(at); }
static void Put(std::uint8_t* at, std::uint32_t v) { LeBytes::Write32(at, v); }
typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static const std::uint32_t kBase = 0x10000000;        // where the directory is said to be read

// ---- the engine

// Its pointers, made in place. The first access outside the directory, or null. A folder met twice has its
// entries moved by the base twice.
static const char* RelocateFolder(Bytes& d, std::uint32_t at, int depth)
{
	const auto in = [&](std::uint64_t from, std::uint64_t n) { return from >= kBase && from + n <= kBase + std::uint64_t(d.size()); };
	if (depth > 5000) return "the stack";
	if (!in(at, 8)) return "folder";
	std::uint8_t* const f = &d[at - kBase];
	Put(f + 4, Get(f + 4) + kBase);
	const std::uint32_t entries = Get(f + 4);
	for (std::int32_t i = static_cast<std::int32_t>(Get(f) - 1); i >= 0; --i)    // 1 off before the sign is looked at
	{
		const std::uint32_t e = entries + static_cast<std::uint32_t>(i) * 9;
		if (!in(e, 9)) return "entry";
		std::uint8_t* const p = &d[e - kBase];
		Put(p, Get(p) + kBase);
		Put(p + 4, Get(p + 4) + kBase);
		if (p[8] & 1)
			if (const char* const fault = RelocateFolder(d, Get(p + 4), depth + 1))
				return fault;
	}
	return nullptr;
}
static const char* Relocate(Bytes& d)
{
	Put(&d[0x10], Get(&d[0x10]) + kBase);
	return RelocateFolder(d, Get(&d[0x10]), 0);
}

struct Found { std::string path; std::uint32_t data, size; std::uint8_t packed; };

// The tree as the searches and the openings of files see it: every name, folder and file.
static const char* Follow(const Bytes& d, std::uint32_t archive, std::uint32_t at, const std::string& path, int depth, std::vector<Found>& found)
{
	const auto in = [&](std::uint64_t from, std::uint64_t n) { return from >= kBase && from + n <= kBase + std::uint64_t(d.size()); };
	if (depth > 0x100) return "too deep";
	if (!in(at, 8)) return "folder";
	const std::int32_t last = static_cast<std::int32_t>(Get(&d[at - kBase]) - 1);      // as 0x4BE3B5: 1 off before the sign is looked at
	const std::uint32_t entries = Get(&d[at - kBase + 4]);
	std::set<std::string> folders;
	if (last >= 0 && !in(entries + static_cast<std::uint32_t>(last) * 9, 9)) return "entry";
	for (std::int32_t i = 0; i <= last; ++i)
	{
		const std::uint32_t e = entries + static_cast<std::uint32_t>(i) * 9;
		if (!in(e, 9)) return "entry";
		std::string name;
		for (std::uint32_t n = Get(&d[e - kBase]);; ++n)
		{
			if (!in(n, 1)) return "name";
			if (!d[n - kBase]) break;
			name += static_cast<char>(d[n - kBase]);
		}
		const std::uint32_t to = Get(&d[e - kBase + 4]);
		if (d[e - kBase + 8] & 1)
		{
			// Searched by its path (0x4BE400), which leads to the last of its name (0x4BC800).
			if (name.find_first_of("\\/") != std::string::npos) return "a folder's name is a path";
			std::string lower = name;
			for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			if (!folders.insert(lower).second) return "two folders of one name";
			if (const char* const fault = Follow(d, archive, to, path + name + "\\", depth + 1, found))
				return fault;
			continue;
		}
		if (!in(to, 9)) return "file";
		const std::uint8_t* const f = &d[to - kBase];
		const std::int32_t data = static_cast<std::int32_t>(Get(f)), size = static_cast<std::int32_t>(Get(f + 4));
		if (size < 0) return "size";
		const std::int64_t stored = f[8] ? (std::int64_t(size) + 0xFFFF) / 0x10000 * 4 : size;
		if (size && (data < 0 || data + stored > archive)) return "data";
		found.push_back({ path + name, static_cast<std::uint32_t>(data), static_cast<std::uint32_t>(size), f[8] });
	}
	return nullptr;
}

// ---- archives to try

static void Add32(Bytes& b, std::uint32_t v) { b.insert(b.end(), 4, 0); Put(&b[b.size() - 4], v); }

// Two files in the root and two in a folder, one of them in another: the directory alone, unscrambled.
struct Tree
{
	Bytes d;
	std::uint32_t root, rootList, units, unitsList, deep, files[4], names[6];
};
static Tree MakeTree()
{
	Tree t;
	t.d.assign(0x14, 0);
	std::memcpy(&t.d[0], "HAPI\0\0\1\0", 8);
	const auto folder = [&](std::uint32_t n, std::uint32_t& list)
	{
		const std::uint32_t at = static_cast<std::uint32_t>(t.d.size());
		list = at + 8;
		Add32(t.d, n); Add32(t.d, list);
		t.d.insert(t.d.end(), n * 9, 0);
		return at;
	};
	std::uint32_t deepList;
	t.root = folder(3, t.rootList);
	t.units = folder(2, t.unitsList);
	t.deep = folder(1, deepList);
	for (std::uint32_t i = 0; i < 4; ++i)
	{
		t.files[i] = static_cast<std::uint32_t>(t.d.size());
		Add32(t.d, 0x400 + i * 0x100); Add32(t.d, i * 0x40); t.d.push_back(0);
	}
	const char* const names[6] = { "a.txt", "b.txt", "units", "c.fbi", "deep", "e.fbi" };
	for (std::uint32_t i = 0; i < 6; ++i)
	{
		t.names[i] = static_cast<std::uint32_t>(t.d.size());
		t.d.insert(t.d.end(), names[i], names[i] + std::strlen(names[i]) + 1);
	}
	const auto entry = [&](std::uint32_t at, std::uint32_t name, std::uint32_t to, std::uint8_t flag)
		{ Put(&t.d[at], name); Put(&t.d[at + 4], to); t.d[at + 8] = flag; };
	entry(t.rootList, t.names[0], t.files[0], 0);
	entry(t.rootList + 9, t.names[1], t.files[1], 0);
	entry(t.rootList + 18, t.names[2], t.units, 1);
	entry(t.unitsList, t.names[3], t.files[2], 0);
	entry(t.unitsList + 9, t.names[4], t.deep, 1);
	entry(deepList, t.names[5], t.files[3], 0);
	Put(&t.d[0x08], static_cast<std::uint32_t>(t.d.size()));
	Put(&t.d[0x10], t.root);
	return t;
}

const std::uint32_t kArchive = 0x1000;

struct Result { bool ready; std::uint32_t dropped; Bytes d; std::vector<Found> found; };
static Result Open(const Bytes& raw, std::uint32_t archive, const char* what)
{
	// A block of exactly the size the guard takes, for the sanitizer to see around.
	std::unique_ptr<std::uint8_t[]> block(new std::uint8_t[raw.size() + 1]);
	std::memcpy(block.get(), raw.data(), raw.size());
	block[raw.size()] = 0;
	HpiFile::Directory directory(block.get(), static_cast<std::uint32_t>(raw.size()), kBase, archive);
	Result r;
	r.ready = directory.Ready();
	r.dropped = directory.dropped;
	r.d.assign(block.get(), block.get() + raw.size() + 1);
	if (r.ready)
	{
		const char* const fault = Follow(r.d, archive, Get(&r.d[0x10]), "", 0, r.found);
		CHECK(!fault, "%s: the directory left is not sound: %s", what, fault);
	}
	return r;
}

static void TestTree()
{
	const Tree t = MakeTree();
	Bytes engine = t.d;
	CHECK(!Relocate(engine), "the model faults on a whole directory");
	const Result r = Open(t.d, kArchive, "whole");
	CHECK(r.ready && !r.dropped && r.found.size() == 4, "a whole directory is not taken whole");
	CHECK(std::equal(engine.begin(), engine.end(), r.d.begin()), "a whole directory is not what the engine makes of it");
}

// One value written in a whole directory: what the engine does with it, how many entries are left out, and
// how many files are still found; -1: the archive is not opened.
static void TestDamage()
{
	const Tree t = MakeTree();
	const std::uint32_t end = static_cast<std::uint32_t>(t.d.size());
	struct Edit { const char* name; std::uint32_t at, value; const char* fault; std::uint32_t dropped; int files; };
	const Edit edits[] = {
		{ "root outside", 0x10, 0x7FFFFFF0, "folder", 0, -1 },
		{ "root in the header", 0x10, 0x08, nullptr, 0, -1 },
		{ "root's entries outside", t.root + 4, 0xFFFFFF00, "entry", 0, -1 },
		{ "root's count too high", t.root, 0x10000, "entry", 0, -1 },
		{ "root's count wraps", t.root, 0x1C71C71D, nullptr, 0, -1 },
		{ "root's count negative", t.root, 0xFFFFFFFF, nullptr, 0, 0 },
		{ "root's count the lowest", t.root, 0x80000000, "entry", 0, 0 },
		{ "root empty", t.root, 0, nullptr, 0, 0 },
		{ "name outside", t.rootList, 0x7FFFFFFF, nullptr, 1, 3 },
		{ "name at the end", t.rootList, end, nullptr, 1, 3 },
		{ "file outside", t.rootList + 4, end - 8, nullptr, 1, 3 },
		{ "folder outside", t.rootList + 18 + 4, end, "folder", 1, 2 },
		{ "folder in itself", t.unitsList + 9 + 4, t.units, "entry", 1, 3 },
		{ "folder is the root", t.unitsList + 9 + 4, t.root, "entry", 1, 3 },
		{ "folder's count too high", t.units, 0x0FFFFFFF, "entry", 1, 2 },
		{ "folder's count the lowest", t.units, 0x80000000, "entry", 0, 2 },
		{ "folder's entries are the root's", t.units + 4, t.rootList, nullptr, 1, 2 },
		{ "file's data outside", t.files[1], kArchive, nullptr, 1, 3 },
		{ "file's data before", t.files[1], 0xFFFFFFF0, nullptr, 1, 3 },
		{ "file's size too high", t.files[1] + 4, 0x7FFFFFFF, nullptr, 1, 3 },
		{ "file's size negative", t.files[1] + 4, 0x80000000, nullptr, 1, 3 },
		{ "an empty file's data outside", t.files[0], 0x7FFFFFFF, nullptr, 0, 4 },
		{ "file over an entry", t.rootList + 4, t.unitsList, nullptr, 1, 3 },
	};
	for (const Edit& e : edits)
	{
		Bytes raw = t.d;
		Put(&raw[e.at], e.value);
		if (e.fault)
		{
			Bytes engine = raw;
			const char* const fault = Relocate(engine);
			CHECK(fault && !std::strcmp(fault, e.fault), "%s: the engine's fault is %s", e.name, fault ? fault : "none");
		}
		const Result r = Open(raw, kArchive, e.name);
		CHECK(r.ready == (e.files >= 0), "%s: opened = %d", e.name, r.ready);
		CHECK(!r.ready || (r.dropped == e.dropped && static_cast<int>(r.found.size()) == e.files), "%s: %u left out, %u files",
			e.name, r.dropped, static_cast<unsigned>(r.found.size()));
	}
	{
		Bytes raw = t.d;
		raw[t.names[5] + 5] = 'x';                   // the last name of all has no end
		const Result r = Open(raw, kArchive, "name without an end");
		CHECK(r.ready && !r.dropped && r.found.size() == 4, "a name without an end is not mended");
	}
	for (const char* const name : { "un\\x", "../x" })
	{
		Bytes raw = t.d;
		std::memcpy(&raw[t.names[2]], name, 5);
		CHECK(Open(raw, kArchive, name).dropped == 1, "the folder %s is not left out", name);
	}
	{   // folders of one name in one another, which the engine's search at startup goes through 2^n times
		Bytes raw(0x14, 0);
		const std::uint32_t levels = 40, name = 0x14 + levels * 34;
		for (std::uint32_t i = 0; i < levels; ++i)
		{
			const std::uint32_t at = static_cast<std::uint32_t>(raw.size()), next = at + 34;
			Add32(raw, i + 1 < levels ? 2 : 0); Add32(raw, at + 8);
			Add32(raw, name); Add32(raw, at + 26); raw.push_back(1);
			Add32(raw, name + 2); Add32(raw, next); raw.push_back(1);
			Add32(raw, 0); Add32(raw, at);
		}
		raw.insert(raw.end(), { 'A', 0, 'a', 0 });
		Put(&raw[0x10], 0x14);
		const Result r = Open(raw, kArchive, "folders of one name");
		CHECK(r.ready && r.dropped == levels - 1, "%u folders of one name left out", r.dropped);
	}
	for (const std::uint32_t back : { 0u, 1u })
	{   // ended by the first byte of another folder's count, or empty there: 0x100, and 0xFF once an entry is left out
		Bytes raw = t.d;
		const std::uint32_t files = static_cast<std::uint32_t>(raw.size()), list = files + 0x100 * 9, at = list + 0x100 * 9;
		raw.resize(at, 0);
		raw.push_back('a');
		Add32(raw, 0x100); Add32(raw, list);
		for (std::uint32_t i = 0; i < 0x100; ++i)
		{
			std::uint8_t* const entry = &raw[list + i * 9];
			Put(entry, t.names[0]); Put(entry + 4, files + i * 9);
			Put(&raw[files + i * 9], i ? 0u : kArchive + 1); Put(&raw[files + i * 9 + 4], 1);     // the first's data is past the end
		}
		Put(&raw[t.unitsList + 13], at + 1);              // "deep" leads to it
		Put(&raw[t.rootList + 18], at + 1 - back);
		const Result r = Open(raw, kArchive, "a folder's name ended by a count");
		CHECK(r.dropped == 2, "a folder whose name a count ends is not left out: %u are", r.dropped);
	}
	{   // longer than any path
		Bytes raw = t.d;
		Put(&raw[t.rootList + 18], static_cast<std::uint32_t>(raw.size()));
		raw.insert(raw.end(), 0x100, 'n');
		CHECK(Open(raw, kArchive, "a folder's long name").dropped == 1, "a folder whose name no path holds is not left out");
	}
	{   // over the count of another folder, which may still change once the name is looked at
		Bytes raw = t.d;
		Put(&raw[t.rootList + 18], t.deep);
		const Result r = Open(raw, kArchive, "a folder's name over a count");
		CHECK(r.dropped == 1 && r.found.size() == 2, "a folder whose name lies over a count is not left out");
	}
	{   // a chain of folders, each with the next
		Bytes raw(0x14, 0);
		const std::uint32_t count = 3000;
		for (std::uint32_t i = 0; i < count; ++i)
		{
			const std::uint32_t at = static_cast<std::uint32_t>(raw.size());
			Add32(raw, i + 1 < count); Add32(raw, at + 8);
			Add32(raw, 0x14 + 17 * count); Add32(raw, at + 17); raw.push_back(1);
		}
		raw.push_back('a'); raw.push_back(0);
		Put(&raw[0x10], 0x14);
		const Result r = Open(raw, kArchive, "chain");
		CHECK(r.ready && r.dropped == 1, "a chain of folders is not cut once");
	}
}

// ---- pieces

static Bytes Piece(std::uint8_t method, const Bytes& packed, std::uint32_t size, bool scrambled)
{
	Bytes p(0x13, 0);
	std::memcpy(&p[0], "SQSH", 4);
	p[4] = 2; p[5] = method; p[6] = scrambled;
	std::uint32_t sum = 0;
	for (std::uint32_t i = 0; i < packed.size(); ++i)
	{
		p.push_back(static_cast<std::uint8_t>(scrambled ? (packed[i] ^ i) + i : packed[i]));
		sum += p.back();
	}
	Put(&p[7], static_cast<std::uint32_t>(packed.size())); Put(&p[11], size); Put(&p[15], sum);
	return p;
}

// Into a block of just the size it may write, which is not 0 before: Unpack makes the rest of it 0.
static const char* Unpack(const Bytes& piece, Bytes& out)
{
	std::unique_ptr<std::uint8_t[]> block(new std::uint8_t[HpiFile::kPiece]), in(new std::uint8_t[piece.size()]);
	std::memset(block.get(), 0xA5, HpiFile::kPiece);
	std::memcpy(in.get(), piece.data(), piece.size());
	const char* const why = HpiFile::Unpack(block.get(), in.get(), static_cast<std::uint32_t>(piece.size()));
	out.assign(block.get(), block.get() + HpiFile::kPiece);
	return why;
}

static Bytes Text(std::mt19937& random, std::uint32_t size)
{
	Bytes b(size);
	for (std::uint32_t i = 0; i < size; ++i)
		b[i] = i > 64 && random() % 8 ? b[i - 1 - random() % 64] : static_cast<std::uint8_t>(random());
	return b;
}

// What method 1 reads: the longest of a few places tried, or the byte.
static Bytes PackLz77(const Bytes& in)
{
	Bytes out;
	std::uint32_t bit = 0x100;
	std::size_t flags = 0;
	const auto token = [&](bool copy)
	{
		if (bit == 0x100) { flags = out.size(); out.push_back(0); bit = 1; }
		if (copy) out[flags] |= bit;
		bit <<= 1;
	};
	for (std::size_t at = 0; at < in.size(); )
	{
		std::size_t length = 0, from = 0;
		for (std::size_t back = 1; back <= 70 && back <= at; ++back)
		{
			std::size_t n = 0;
			while (n < 17 && at + n < in.size() && in[at + n] == in[at + n - back]) ++n;
			if (n > length && ((at - back + 1) & 0xFFF)) { length = n; from = (at - back + 1) & 0xFFF; }
		}
		token(length >= 2);
		if (length >= 2)
		{
			out.push_back(static_cast<std::uint8_t>(from << 4 | (length - 2)));
			out.push_back(static_cast<std::uint8_t>(from >> 4));
			at += length;
		}
		else
			out.push_back(in[at++]);
	}
	token(true);
	out.push_back(0); out.push_back(0);
	return out;
}

static Bytes PackStored(const Bytes& in)
{
	Bytes out = { 0x78, 0x01 };
	for (std::size_t at = 0; at < in.size() || !at; )
	{
		const std::size_t n = (std::min)(in.size() - at, std::size_t(0xFFFF));
		const std::uint8_t head[5] = { at + n == in.size(), std::uint8_t(n), std::uint8_t(n >> 8), std::uint8_t(~n), std::uint8_t(~n >> 8) };
		out.insert(out.end(), head, head + 5);
		out.insert(out.end(), in.begin() + at, in.begin() + at + n);
		at += n;
		if (in.empty()) break;
	}
	out.insert(out.end(), 4, 0);                     // the sum at its end, which nothing looks at
	return out;
}

static Bytes PackZlib(const Bytes& in, int level, int strategy)
{
#ifdef WITH_ZLIB
	z_stream z = {};
	deflateInit2(&z, level, Z_DEFLATED, 15, 8, strategy);
	Bytes out(deflateBound(&z, static_cast<uLong>(in.size())) + 16);
	z.next_in = const_cast<Bytef*>(in.data()); z.avail_in = static_cast<uInt>(in.size());
	z.next_out = out.data(); z.avail_out = static_cast<uInt>(out.size());
	deflate(&z, Z_FINISH);
	out.resize(z.total_out);
	deflateEnd(&z);
	return out;
#else
	(void)level; (void)strategy;
	return PackStored(in);
#endif
}

static void TestPieces(std::mt19937& random)
{
	Bytes out;
	for (const std::uint32_t size : { 0u, 1u, 2u, 17u, 4095u, 4096u, 4097u, 5000u, 65535u, 65536u })
	{
		const Bytes in = Text(random, size);
		std::vector<std::pair<std::uint8_t, Bytes>> packs = { { 1, PackLz77(in) }, { 2, PackStored(in) } };
		for (int level : { 1, 6, 9 })
			packs.emplace_back(2, PackZlib(in, level, 0));
		packs.emplace_back(2, PackZlib(in, 6, 2));       // Huffman codes only
		packs.emplace_back(2, PackZlib(in, 6, 4));       // the fixed codes
		for (const auto& pack : packs)
			for (const bool scrambled : { false, true })
			{
				const char* const why = Unpack(Piece(pack.first, pack.second, size, scrambled), out);
				CHECK(!why && std::equal(in.begin(), in.end(), out.begin()), "%u bytes by method %d: %s", size, pack.first, why ? why : "other bytes");
			}
	}

	const Bytes in = Text(random, 5000);
	const Bytes lz = PackLz77(in), z = PackStored(in);
	const auto refused = [&](const Bytes& piece, const char* what) { CHECK(Unpack(piece, out), "%s: taken", what); };
	Bytes p = Piece(1, lz, 5000, true);
	p[0] = 'X'; refused(p, "marker");
	p = Piece(1, lz, 5000, true); Put(&p[7], 0x7FFFFFFF); refused(p, "packed size past the piece");
	p = Piece(1, lz, 5000, true); p.back() ^= 1; refused(p, "sum");
	refused(Piece(1, lz, 4999, true), "more than it says");
	refused(Piece(1, lz, 5001, true), "less than it says");
	refused(Piece(1, lz, 0x10001, true), "a size past the block");
	refused(Piece(2, z, 5001, true), "a stream that ends too soon");
	refused(Piece(0, lz, 5000, true), "method 0");
	refused(Piece(3, lz, 5000, true), "method 3");
	refused(Piece(1, Bytes(lz.begin(), lz.end() - 3), 5000, false), "method 1 without an end");
	refused(Piece(1, {}, 10, false), "nothing packed");
	refused(Piece(2, { 0x78 }, 10, false), "a cut header");
	{   // 0x10000 bytes out of few: the engine writes on past the block
		Bytes bomb;
		for (int i = 0; i < 1000; ++i) { bomb.push_back(0xFF); for (int k = 0; k < 8; ++k) { bomb.push_back(0x1F); bomb.push_back(0); } }
		bomb.insert(bomb.end(), { 1, 0, 0 });
		refused(Piece(1, bomb, 0x10000, false), "method 1 past the block");
	}
	// A block with lengths but no code of distances, which the engine's inflate follows a null pointer for:
	{
		std::uint64_t bits = 0; std::uint32_t count = 0; Bytes s = { 0x78, 0x01 };
		const auto put = [&](std::uint32_t v, std::uint32_t n)
			{ bits |= std::uint64_t(v) << count; count += n; while (count >= 8) { s.push_back(std::uint8_t(bits)); bits >>= 8; count -= 8; } };
		put(1, 1); put(2, 2); put(1, 5); put(0, 5); put(18 - 4, 4);
		const std::uint8_t lengths[19] = { 0, 0, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0 };   // 16 17 18 0 8 ... : 18 -> 1, 0 and 1 -> 2
		for (int i = 0; i < 18; ++i) put(lengths[i], 3);
		// Codes: 18 is 0, 0 is 10, 1 is 11. The lengths: 256 zeros, then one bit for the end and for a length.
		put(0, 1); put(138 - 11, 7); put(0, 1); put(118 - 11, 7);
		put(3, 2); put(3, 2); put(1, 2);                 // the last: the one distance has no code
		put(1, 1); put(0, 16);
		s.insert(s.end(), 4, 0);
		HpiFile::Inflate inflate(out.data(), 100, s.data(), static_cast<std::uint32_t>(s.size()));
		CHECK(inflate.Run() == 0 && !inflate.ended, "a length without a code of distances");
	}
	// What came before a fault is kept, as the engine keeps it.
	const Bytes cut(z.begin(), z.begin() + 3000);
	CHECK(!Unpack(Piece(2, cut, 5000, true), out) && std::equal(in.begin(), in.begin() + 2900, out.begin()) && !out[4999], "a cut stream");
}

static void Fuzz(std::mt19937& random, int rounds)
{
	const Tree t = MakeTree();
	const Bytes in = Text(random, 3000);
	const Bytes packs[] = { PackLz77(in), PackStored(in), PackZlib(in, 6, 0), PackZlib(in, 6, 4) };
	Bytes out;
	std::uint32_t opened = 0, unpacked = 0;
	for (int round = 0; round < rounds; ++round)
	{
		Bytes raw = t.d;
		for (std::uint32_t n = 1 + random() % 4; n; --n)
		{
			const std::uint32_t at = random() % raw.size();
			if (random() % 2)
				raw[at] = static_cast<std::uint8_t>(random() % 3 ? random() : 1u << random() % 8);
			else if (at + 4 <= raw.size())
				Put(&raw[at], random() % 4 ? random() % (raw.size() + 8) : random() % 2 ? random() : 0x7FFFFFFFu + random() % 3);
		}
		opened += Open(raw, kArchive, "random").ready;

		const int which = random() % 4;
		Bytes packed = packs[which];
		for (std::uint32_t n = random() % 4; n; --n)
			packed[random() % packed.size()] ^= static_cast<std::uint8_t>(1u << random() % 8);
		if (random() % 4 == 0)
			packed.resize(random() % packed.size());
		// The sum is right, as whoever makes one to do harm would have it.
		Bytes piece = Piece(which ? 2 : 1, packed, random() % 4 ? 3000 : random() % 0x11000, random() % 2 != 0);
		const bool header = random() % 8 == 0;
		if (header)
			piece[random() % 0x13] ^= static_cast<std::uint8_t>(1u << random() % 8);
		const char* const why = Unpack(piece, out);
		unpacked += !why;
#ifdef WITH_ZLIB
		if (which && !why && !header && Get(&piece[11]) == 3000)
		{
			Bytes other(3000);
			uLongf size = 3000;
			// zlib refuses a wrong sum at the end, which the engine does not look at: the bytes are compared.
			if (uncompress(other.data(), &size, packed.data(), static_cast<uLong>(packed.size())) == Z_OK && size == 3000)
				CHECK(std::equal(other.begin(), other.end(), out.begin()), "round %d: not what zlib makes of it", round);
		}
#endif
	}
	std::printf("%d rounds: %u directories opened, %u pieces unpacked\n", rounds, opened, unpacked);
}

// ---- real archives

static bool ReadAt(std::FILE* f, std::uint32_t at, Bytes& out, std::uint8_t key)
{
	std::fseek(f, static_cast<long>(at), SEEK_SET);
	if (!out.empty() && std::fread(out.data(), 1, out.size(), f) != out.size())
		return false;
	HpiFile::Unscramble(out.data(), static_cast<std::uint32_t>(out.size()), key, at);
	return true;
}

static void RealFile(const char* path)
{
	std::FILE* const f = std::fopen(path, "rb");
	if (!f) { CHECK(false, "%s: cannot be opened", path); return; }
	std::fseek(f, 0, SEEK_END);
	const std::uint32_t archive = static_cast<std::uint32_t>(std::ftell(f));
	Bytes header(0x14);
	if (archive < 0x14 + 36 || !ReadAt(f, 0, header, 0) || std::memcmp(&header[0], "HAPI\0\0\1\0", 8) != 0)
	{
		std::printf("%s: no archive\n", path);
		std::fclose(f);
		return;
	}
	const std::uint8_t key = HpiFile::Key(header[0x0C]);
	const std::uint32_t size = Get(&header[0x08]);
	CHECK(size <= archive, "%s: a directory longer than the archive", path);
	Bytes raw((std::min)(size, archive) - 0x14);
	ReadAt(f, 0x14, raw, key);
	raw.insert(raw.begin(), header.begin(), header.end());
	Bytes engine = raw;
	const char* const fault = Relocate(engine);
	CHECK(!fault, "%s: the engine's fault: %s", path, fault);
	const Result r = Open(raw, archive, path);
	CHECK(r.ready && !r.dropped, "%s: ready %d, %u left out", path, r.ready, r.dropped);
	CHECK(std::equal(engine.begin(), engine.end(), r.d.begin()), "%s: not what the engine makes of it", path);
	std::uint32_t pieces = 0;
	for (const Found& file : r.found)
	{
		if (!file.packed || !file.size)
			continue;
		const std::uint32_t count = HpiFile::Pieces(file.size);
		Bytes bytes(count * 4), out;
		ReadAt(f, file.data, bytes, key);
		std::vector<std::uint32_t> table(count);
		std::memcpy(table.data(), bytes.data(), count * 4);
		std::uint32_t at = file.data + count * 4;
		if (!HpiFile::Whole(table.data(), count, at, archive)) { CHECK(false, "%s, %s: its table", path, file.path.c_str()); continue; }
		for (std::uint32_t i = 0; i < count; at += table[i++], ++pieces)
		{
			Bytes piece(table[i]);
			ReadAt(f, at, piece, key);
			const char* const why = Unpack(piece, out);
			CHECK(!why, "%s, %s, piece %u: %s", path, file.path.c_str(), i, why);
			const std::uint32_t wanted = (std::min)(file.size - i * 0x10000, 0x10000u), got = Get(&piece[11]);
			CHECK(got == wanted, "%s, %s, piece %u: %u bytes of %u", path, file.path.c_str(), i, got, wanted);
#ifdef WITH_ZLIB
			if (!why && piece[5] == 2)
			{
				const std::uint32_t packed = Get(&piece[7]);
				for (std::uint32_t k = 0; piece[6] && k < packed; ++k)
					piece[0x13 + k] = static_cast<std::uint8_t>((piece[0x13 + k] - k) ^ k);
				Bytes other(0x10000);
				uLongf length = 0x10000;
				const int result = uncompress(other.data(), &length, &piece[0x13], packed);
				CHECK(result == Z_OK && length == got && std::equal(other.begin(), other.begin() + length, out.begin()),
					"%s, %s, piece %u: zlib says %d", path, file.path.c_str(), i, result);
			}
#endif
		}
	}
	std::printf("%s: %u files, %u pieces\n", path, static_cast<unsigned>(r.found.size()), pieces);
	std::fclose(f);
}

int main(int argc, char** argv)
{
	if (argc > 1 && !std::strcmp(argv[1], "--files"))
		for (int i = 2; i < argc; ++i)
			RealFile(argv[i]);
	else
	{
		std::mt19937 random(argc > 1 ? std::strtoul(argv[1], nullptr, 0) : 1);
		TestTree();
		TestDamage();
		TestPieces(random);
		Fuzz(random, argc > 2 ? std::atoi(argv[2]) : 20000);
	}
	std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
	return g_failures ? 1 : 0;
}
