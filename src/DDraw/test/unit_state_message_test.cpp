// Offline test of UnitStateMessage.h: what it lets through, the engine can read.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined unit_state_message_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 unit_state_message_test.cpp
//
// Writer is the engine's sender (0x48B710, 0x48B200, 0x44F4A0, 0x4908C0) and StockRead() its receiver
// (0x48B920, 0x48B3F0, 0x44F5C0, 0x490A10), with every access tested instead of made. They are written
// from the disassembly and share nothing with the header, on purpose: do not "tidy" them by using it.
// The fuzzing damages good messages; the control reads the same ones unchecked, and so shows that
// StockRead() sees the engine's faults.

#include "../UnitStateMessage.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;
typedef std::uint32_t u32;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static const u32 kBegin = 0x03000000, kUnit = 0x118;

struct Def { bool moves, air; };

static u32 Pieces(u32 slot) { return 1 + slot % 40; }      // of the model in that slot

struct World
{
	u32 perPlayer, typeBits;
	std::vector<Def> defs;            // [0] is no type
	std::vector<u32> types;           // by slot; 0 = empty
	std::vector<bool> mover;
	u32 Slots() const { return 10 * perPlayer + 1; }
	u32 Last() const { return kBegin + (Slots() - 1) * kUnit; }
};

// 0x485A5x: typeBits = floor(log2(count)) + 1.
static World MakeWorld(std::mt19937& rng, u32 perPlayer, u32 typeCount)
{
	World w;
	w.perPlayer = perPlayer;
	w.typeBits = 0;
	for (u32 n = typeCount; n; n >>= 1) ++w.typeBits;
	for (u32 i = 0; i < typeCount; ++i) w.defs.push_back(Def{ rng() % 3 != 0, rng() % 2 == 0 });
	w.types.assign(w.Slots(), 0);
	w.mover.assign(w.Slots(), false);
	for (u32 i = 1; i < w.Slots(); ++i)
		if (rng() % 3)
		{
			w.types[i] = 1 + rng() % (typeCount - 1);
			w.mover[i] = w.defs[w.types[i]].moves;
		}
	return w;
}

struct Writer
{
	Bytes b;
	u32 bits;
	Writer() : bits(0) {}
	void Put(u32 v, u32 n)
	{
		for (u32 i = 0; i < n; ++i, ++bits)
		{
			if (bits / 8 >= b.size()) b.push_back(0);
			b[bits / 8] |= ((v >> i) & 1) << (bits % 8);
		}
	}
};

// Each entry's first bit, so that the damage can be aimed.
static Bytes Send(const World& w, std::mt19937& rng, u32 player, u32 time, bool flag, std::vector<u32>& marks)
{
	Writer o;
	o.Put(0x2C, 8); o.Put(0, 16); o.Put(time, 32);
	const u32 first = 1 + player * w.perPlayer;
	for (u32 i = 0; i < w.perPlayer && o.bits < 0x200 * 8; ++i)
	{
		const u32 type = w.types[first + i];
		if (!type || !w.mover[first + i] || rng() % 2) continue;
		marks.push_back(o.bits);
		o.Put(i, 16); o.Put(type, w.typeBits);
		if (!w.defs[type].air)
		{
			const u32 n = rng() % 4;
			o.Put(rng(), 1); o.Put(n, 2);
			for (u32 k = 0; k < n; ++k) { o.Put(rng(), 16); o.Put(rng(), 16); }
		}
		else
		{
			const u32 kind = rng() % 3;
			o.Put(kind, 2);
			if (kind == 1)
			{
				const u32 f = rng() & 0xFF;
				o.Put(f, 8);
				if (f & 1) { o.Put(rng(), 16); o.Put(rng() % w.Slots(), 16); }
				if (f & 0x10) o.Put(rng(), 16);
				if (f & 0x08) o.Put(rng(), 16);
				if (f & 0x40) o.Put(rng(), 16);
				if (f & 0x20) for (int k = 0; k < 3; ++k) o.Put(rng(), 32);
			}
			else if (kind == 2)
			{
				const u32 f = rng() & 1;
				o.Put(f, 1);
				for (int k = 0; k < 6; ++k) o.Put(rng(), 32);
				if (f) o.Put(rng(), 16);
			}
			o.Put(rng(), 2);
		}
	}
	marks.push_back(o.bits);
	o.Put(0xFFFF, 16);
	if (flag)
	{
		marks.push_back(o.bits);
		o.Put(1, 1);
		const u32 slot = first + time % w.perPlayer, type = w.types[slot];
		o.Put(type, w.typeBits);
		if (type)
		{
			o.Put(rng(), 16); o.Put(rng(), 8); o.Put(rng(), 8); o.Put(rng(), 2);
			const bool carried = w.mover[slot] && rng() % 3 == 0;
			o.Put(carried, 1);
			if (carried)
			{
				const u32 carrier = (1 + rng() % (w.Slots() - 1)) & 0x7FFF;
				o.Put(carrier, 15); o.Put(rng() % (Pieces(carrier) + 1) - 1, 8);      // -1 is a piece too
			}
			else
			{
				for (int k = 0; k < 3; ++k) o.Put(rng(), 32);
				for (int k = 0; k < 3; ++k) o.Put(rng(), 16);
				if (w.mover[slot]) o.Put(rng(), 32);
			}
		}
	}
	const u32 size = (o.bits + 7) / 8;
	o.b[1] = static_cast<std::uint8_t>(size); o.b[2] = static_cast<std::uint8_t>(size >> 8);
	return o.b;
}

struct Lookup
{
	const World* w;
	UnitStateMessage::TypeInfo operator()(u32 t) const
	{
		UnitStateMessage::TypeInfo i = { t != 0 && t < w->defs.size(), false, false };
		if (i.valid) { i.moves = w->defs[t].moves; i.air = w->defs[t].air; }
		return i;
	}
};

struct Outcome
{
	bool fault, dropped, abandoned, roundRobin;
	u32 entries, skipped;
	const char* what;
};

// The receiver. With `guarded`, the header's checks where UnitStateGuard makes them. The message lies
// in a receive buffer of 0x2000 bytes; a read past its real length is a fault, as it is stale there.
static Outcome StockRead(World w, const Bytes& m, u32 player, u32 bufferSize, bool guarded)
{
	Outcome r = { false, false, false, false, 0, 0, "" };
	u32 pos = 0;
	bool over = false;
	const auto get = [&](u32 n) { u32 v = 0; for (u32 i = 0; i < n; ++i, ++pos) { if (pos / 8 >= m.size()) { over = true; continue; } v |= ((m[pos / 8] >> (pos % 8)) & 1u) << i; } return v; };
	const auto fault = [&](const char* what) { r.fault = true; r.what = what; return r; };
	const auto inArray = [&](u32 p) { return p >= kBegin && p <= w.Last() && (p - kBegin) % kUnit == 0; };
	const auto create = [&](u32 slot, u32 type) { if (type == 0 || type >= w.defs.size()) return false; w.types[slot] = type; w.mover[slot] = w.defs[type].moves; return true; };

	get(8);
	const u32 size = get(16);
	const std::int32_t time = static_cast<std::int32_t>(get(32));
	const u32 first = kBegin + (1 + player * w.perPlayer) * kUnit, last = first + (w.perPlayer - 1) * kUnit;
	const u32 limit = UnitStateMessage::LimitBits(size, bufferSize);
	if (guarded && (!UnitStateMessage::BlockIsGood(first, last, kBegin, w.Last(), kUnit, time, w.perPlayer) || limit < 72))
	{
		r.dropped = true;
		return r;
	}
	for (;;)
	{
		const u32 delta = get(16);
		if (over) return fault("delta past the end");
		if (delta == 0xFFFF) break;
		const u32 unit = first + static_cast<u32>(static_cast<std::int32_t>(static_cast<std::int16_t>(delta))) * kUnit;
		u32 payload = 0;
		if (guarded)
		{
			u32 type = 0;
			const UnitStateMessage::Verdict v = UnitStateMessage::CheckDirtyEntry(UnitStateMessage::Reader(m.data(), limit, pos), w.typeBits, Lookup{ &w }, type, payload);
			if (v != UnitStateMessage::Good || UnitStateMessage::UnitIndex(unit, kBegin, w.Last(), kUnit) == 0) { r.abandoned = true; return r; }
		}
		const u32 type = get(w.typeBits);
		if (over) return fault("type past the end");
		if (!inArray(unit)) return fault("unit outside the array");
		const u32 slot = (unit - kBegin) / kUnit;
		if (slot == 0) return fault("slot 0");
		if (w.types[slot] != type && !create(slot, type)) return fault("create of a bad type");
		if (!w.mover[slot])
		{
			if (!guarded) return fault("no mover");
			pos += payload;
			++r.skipped;
			continue;
		}
		const u32 start = pos;
		if (!w.defs[type].air) { get(1); const u32 n = get(2); for (u32 k = 0; k < n; ++k) { get(16); get(16); } }
		else
		{
			const u32 kind = get(2);
			if (kind == 1)
			{
				const u32 f = get(8);
				if (f & 1) { get(16); get(16); }
				if (f & 0x10) get(16);
				if (f & 0x08) get(16);
				if (f & 0x40) get(16);
				if (f & 0x20) { get(32); get(32); get(32); }
			}
			else if (kind == 2) { const u32 f = get(1); for (int k = 0; k < 6; ++k) get(32); if (f & 1) get(16); }
			get(2);
		}
		if (over) return fault("payload past the end");
		if (guarded && pos - start != payload) return fault("the header's payload size is not the engine's");
		++r.entries;
	}
	if (time < 0) return fault("slot before the block");
	const u32 slot = 1 + player * w.perPlayer + static_cast<u32>(time) % w.perPlayer;
	if (guarded)
	{
		bool present = false;
		const World& now = w;
		const auto hasMover = [&](u32 t, const UnitStateMessage::TypeInfo& i) { return i.moves && (now.types[slot] != t || now.mover[slot]); };
		const auto hasPiece = [&](u32 c, int piece) { return !now.types[c] || (piece >= -1 && piece < static_cast<int>(Pieces(c))); };
		UnitStateMessage::Reader reader(m.data(), limit, pos);
		if (UnitStateMessage::CheckRoundRobin(reader, w.typeBits, w.Slots() - 1, Lookup{ &w }, hasMover, hasPiece, present) != UnitStateMessage::Good) { r.abandoned = true; return r; }
		if (!present) return r;
	}
	const u32 flag = get(1);
	if (over) return fault("flag past the end");
	if (!flag) return r;
	const u32 type = get(w.typeBits);
	if (over) return fault("round-robin type past the end");
	r.roundRobin = true;
	if (type == 0) return r;
	if (w.types[slot] != type && !create(slot, type)) return fault("round-robin create of a bad type");
	get(16); get(8); get(8); get(2);
	if (get(1))
	{
		const u32 carrier = get(15), piece = get(8);
		if (carrier >= w.Slots()) return fault("carrier outside the array");
		if (carrier && w.types[carrier] && piece != 0xFF && (piece >= Pieces(carrier))) return fault("a piece the carrier does not have");
		if (!w.mover[slot]) return fault("cargo without a mover");
	}
	else { for (int k = 0; k < 3; ++k) get(32); for (int k = 0; k < 3; ++k) get(16); if (w.mover[slot]) get(32); }
	if (over) return fault("round robin past the end");
	return r;
}

static void Edges()
{
	using namespace UnitStateMessage;
	CHECK(UnitIndex(kBegin, kBegin, kBegin + 10 * kUnit, kUnit) == 0, "slot 0 is no unit");
	CHECK(UnitIndex(kBegin + kUnit, kBegin, kBegin + 10 * kUnit, kUnit) == 1, "first slot");
	CHECK(UnitIndex(kBegin + 10 * kUnit, kBegin, kBegin + 10 * kUnit, kUnit) == 10, "last slot");
	CHECK(UnitIndex(kBegin + 11 * kUnit, kBegin, kBegin + 10 * kUnit, kUnit) == 0, "one past");
	CHECK(UnitIndex(kBegin + kUnit + 1, kBegin, kBegin + 10 * kUnit, kUnit) == 0, "inside a slot");
	CHECK(UnitIndex(kBegin - kUnit, kBegin, kBegin + 10 * kUnit, kUnit) == 0, "below");
	// The unit pointer of a crash report against an array at 0x03000000.
	CHECK(UnitIndex(0x65A4B1C8, kBegin, kBegin + 15000 * kUnit, kUnit) == 0, "wild");
	const u32 f = kBegin + kUnit, l = f + 499 * kUnit, e = kBegin + 5000 * kUnit;
	CHECK(BlockIsGood(f, l, kBegin, e, kUnit, 0, 500) && BlockIsGood(f, l, kBegin, e, kUnit, 0x7FFFFFFF, 500), "good block");
	CHECK(!BlockIsGood(f, l, kBegin, e, kUnit, -1, 500), "time before 0");
	CHECK(!BlockIsGood(f, l, kBegin, e, kUnit, 5, 0), "no units per player");
	CHECK(!BlockIsGood(l, f, kBegin, e, kUnit, 0, 500) && !BlockIsGood(f, e + kUnit, kBegin, e, kUnit, 0, 500) && !BlockIsGood(0x65A4B1C8, 0x65A4B1C8, kBegin, e, kUnit, 0, 500), "bad blocks");
	CHECK(LimitBits(100, 0x2000) == 800 && LimitBits(0xFFFF, 0x2000) == (0x2000 - 8) * 8 && LimitBits(9, 4) == 0 && LimitBits(0xFFFF, 0xFFFFFFFF) == 0xFFFF * 8, "limits");

	// The 11-byte message the recorder and the replayer write for a tick with nothing in it
	// (SmartPak / unsmartpak), at every width of the type a table of up to 32767 needs.
	const Bytes empty = { 0x2C, 0x0B, 0x00, 7, 0, 0, 0, 0xFF, 0xFF, 1, 0 };
	for (u32 typeBits = 1; typeBits <= 15; ++typeBits)
	{
		std::mt19937 rng(1);
		World w = MakeWorld(rng, 50, 2);
		w.typeBits = typeBits;
		const Outcome o = StockRead(w, empty, 0, 0x2000, true);
		CHECK(!o.fault && !o.abandoned && !o.dropped && o.roundRobin, "empty message, %u type bits: %s", typeBits, o.what);
	}
	// An older TADR's order reminder ends at the 0xFFFF, with no flag bit (TABugFix.cpp, GhostComFixAssist).
	for (u32 typeCount = 3; typeCount < 20000; typeCount *= 2)
	{
		std::mt19937 rng(typeCount);
		World w = MakeWorld(rng, 50, typeCount);
		w.defs[1] = Def{ true, false };
		w.types[1] = 1; w.mover[1] = true;
		Writer o;
		o.Put(0x2C, 8); o.Put(0, 16); o.Put(90, 32); o.Put(0, 16); o.Put(1, w.typeBits); o.Put(4, 3);
		for (int k = 0; k < 4; ++k) o.Put(1000, 16);
		o.Put(0xFFFF, 16);
		o.b[1] = static_cast<std::uint8_t>(o.b.size());
		const Outcome r = StockRead(w, o.b, 0, 0x2000, true);
		CHECK(!r.fault && !r.abandoned && !r.dropped && r.entries == 1 && !r.roundRobin, "reminder: %s", r.what);
	}
}

int main(int argc, char** argv)
{
	std::mt19937 rng(argc > 1 ? std::atoi(argv[1]) : 1);
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 60000;
	Edges();

	unsigned good = 0, entries = 0, skipped = 0, control = 0, dropped = 0, abandoned = 0, clean = 0;
	const u32 perPlayer[] = { 1, 50, 500, 1500, 6553 };
	for (int i = 0; i < rounds; ++i)
	{
		const u32 n = perPlayer[rng() % (rng() % 50 ? 3 : 5)];
		World w = MakeWorld(rng, n, 2 + rng() % (rng() % 2 ? 40 : 1500));
		std::vector<u32> marks;
		const u32 player = rng() % 10;
		const bool flag = rng() % 20 != 0;
		Bytes m = Send(w, rng, player, rng() & 0x7FFFFFFF, flag, marks);

		const Outcome stock = StockRead(w, m, player, 0x2000, false), ours = StockRead(w, m, player, 0x2000, true);
		CHECK(!stock.fault || !std::strcmp(stock.what, "flag past the end"), "the writer's message, unguarded: %s", stock.what);
		CHECK(!ours.fault && !ours.dropped && !ours.abandoned && ours.entries == stock.entries && ours.roundRobin == stock.roundRobin,
			"a good message changed: %s dropped %d abandoned %d entries %u of %u", ours.what, ours.dropped, ours.abandoned, ours.entries, stock.entries);
		++good; entries += ours.entries;
		// Where it ends, whatever follows. Without its last flag nobody can tell
		Bytes more = m;
		for (u32 k = rng() % 50; k; --k) more.push_back(static_cast<std::uint8_t>(rng()));
		const u32 end = UnitStateMessage::End(more.data(), static_cast<u32>(more.size()), w.typeBits, Lookup{ &w });
		CHECK(!flag || (end + 7) / 8 == m.size(), "a message of %zu bytes ends at bit %u", m.size(), end);

		// A slot whose type is right but whose mover is missing: only that entry goes.
		if (stock.entries)
		{
			World lame = w;
			const u32 at = marks[rng() % stock.entries];
			UnitStateMessage::Reader r(m.data(), static_cast<u32>(m.size()) * 8, at);
			lame.mover[1 + player * n + r.Read(16)] = false;
			const Outcome o = StockRead(lame, m, player, 0x2000, true);
			CHECK(!o.fault && o.skipped == 1 && o.entries == stock.entries - 1, "no mover: %s, %u skipped, %u of %u", o.what, o.skipped, o.entries, stock.entries);
			skipped += o.skipped;
		}

		// Damage: bits, a field near an entry's start, the length, the size field.
		for (int k = 1 + rng() % 3; k; --k)
			switch (rng() % 5)
			{
			case 0: m[rng() % m.size()] ^= 1 << rng() % 8; break;
			case 1:
			case 2:
			{
				const u32 at = marks[rng() % marks.size()] + (rng() % 2 ? 0 : 16), v = rng() % 3 ? rng() : 0x7FFF + rng() % 3;
				for (u32 b = 0; b < 16 && (at + b) / 8 < m.size(); ++b)
					m[(at + b) / 8] = static_cast<std::uint8_t>((m[(at + b) / 8] & ~(1 << (at + b) % 8)) | ((v >> b & 1) << (at + b) % 8));
				break;
			}
			case 3:
				m.resize(3 + rng() % (m.size() - 2));
				if (m.size() < 7) m.resize(7);
				m[1] = static_cast<std::uint8_t>(m.size()); m[2] = static_cast<std::uint8_t>(m.size() >> 8);
				break;
			case 4: m[6] = static_cast<std::uint8_t>(rng()); break;
			}
		// The size field is the sender's word; the test's messages keep it true, or smaller.
		if ((m[1] | m[2] << 8) > static_cast<int>(m.size())) { m[1] = static_cast<std::uint8_t>(m.size()); m[2] = static_cast<std::uint8_t>(m.size() >> 8); }

		const Outcome bad = StockRead(w, m, player, 0x2000, true);
		CHECK(!bad.fault, "a damaged message got through: %s", bad.what);
		if (StockRead(w, m, player, 0x2000, false).fault) ++control;
		if (bad.dropped) ++dropped; else if (bad.abandoned) ++abandoned; else ++clean;
	}
	CHECK(control > static_cast<unsigned>(rounds) / 10, "the control saw only %u faults", control);
	std::printf("%u good messages, %u entries, unchanged; %u entries without a mover skipped\n", good, entries, skipped);
	std::printf("%d damaged: unchecked %u fault; checked %u dropped, %u cut short, %u whole, none faults\n", rounds, control, dropped, abandoned, clean);
	std::printf(g_failures ? "%d FAILURES\n" : "ok\n", g_failures);
	return g_failures != 0;
}
