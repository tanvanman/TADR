// Offline test of NetFrame.h: what it unpacks is what the engine unpacks, and nothing it is given
// makes it read or write out of its buffers.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined net_frame_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 net_frame_test.cpp
//
// StockUnpack() is the engine's unpacker (0x4D1554-0x4D1605), written from the disassembly, each
// access tested against its buffer. It shares nothing with the header, on purpose.

#include "../NetFrame.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

// ---- the engine ----

// False when it leaves `from`, or writes past `capacity`.
static bool StockUnpack(Bytes& to, std::size_t capacity, const Bytes& from, const std::uint8_t* dictionary)
{
	Bytes ring(0x1011, 0);
	if (dictionary)
		ring.assign(dictionary, dictionary + 0x1011);
	to.clear();
	std::size_t ebx = 0;
	unsigned eax = 1, mask = 1;
	if (ebx >= from.size()) return false;
	std::uint8_t flags = from[ebx++];
	for (;;)
	{
		if (!(flags & static_cast<std::uint8_t>(mask)))
		{
			if (ebx >= from.size() || to.size() >= capacity) return false;
			const std::uint8_t cl = from[ebx++];
			to.push_back(cl);
			ring[eax] = cl;
			eax = (eax + 1) & 0xFFF;
		}
		else
		{
			if (ebx + 2 > from.size()) return false;
			const unsigned cx = from[ebx] | from[ebx + 1] << 8;
			ebx += 2;
			const unsigned esi = cx >> 4;
			const int edi = static_cast<int>((cx & 0xF) + 2);
			if (esi == 0) return true;
			for (int edx = 0; edx < edi; ++edx)
			{
				const std::uint8_t cl = ring[(esi + edx) & 0xFFF];
				if (to.size() >= capacity) return false;
				to.push_back(cl);
				ring[eax] = cl;
				eax = (eax + 1) & 0xFFF;
			}
		}
		mask <<= 1;
		if (mask & 0x100)
		{
			if (ebx >= from.size()) return false;
			flags = from[ebx++];
			mask = 1;
		}
	}
}

// ---- a packer: greedy, over the same window ----

static Bytes Pack(const Bytes& data, const std::uint8_t* dictionary)
{
	Bytes ring(0x1000, 0), out;
	if (dictionary)
		ring.assign(dictionary, dictionary + 0x1000);
	unsigned at = 1;
	std::size_t in = 0, flagsAt = 0;
	int item = 8;
	bool ended = false;
	while (!ended)
	{
		if (item == 8)
		{
			flagsAt = out.size();
			out.push_back(0);
			item = 0;
		}
		unsigned best = 0, bestAt = 0;
		for (unsigned p = 1; in < data.size() && p < 0x1000; p += 1 + (p > 64) * 6)
		{
			// The copy goes on into what it has itself just written.
			unsigned n = 0;
			while (n < 17 && in + n < data.size())
			{
				const unsigned from = (p + n) & 0xFFF, written = (from - at) & 0xFFF;
				if ((written < n ? data[in + written] : ring[from]) != data[in + n]) break;
				++n;
			}
			if (n > best) { best = n; bestAt = p; }
			if (best == 17) break;
		}
		unsigned length = 1;
		if (in == data.size() || best >= 2)
		{
			ended = in == data.size();
			const unsigned reference = ended ? 0 : bestAt << 4 | (best - 2);
			out[flagsAt] |= 1 << item;
			out.push_back(static_cast<std::uint8_t>(reference));
			out.push_back(static_cast<std::uint8_t>(reference >> 8));
			length = ended ? 0 : best;
		}
		else
			out.push_back(data[in]);
		for (; length; --length)
		{
			ring[at] = data[in++];
			at = (at + 1) & 0xFFF;
		}
		++item;
	}
	return out;
}

// ---- the header, in blocks the size it is told, so that the sanitizer sees a step outside ----

static int Unpack(Bytes& to, std::size_t capacity, const Bytes& from, const std::uint8_t* dictionary, std::uint8_t kind = 4)
{
	std::unique_ptr<std::uint8_t[]> block(new std::uint8_t[capacity]);
	std::unique_ptr<std::uint8_t[]> frame(new std::uint8_t[from.size()]);
	if (!from.empty()) std::memcpy(frame.get(), from.data(), from.size());
	const int n = NetFrame::Decode(kind, block.get(), capacity, frame.get(), from.size(), dictionary);
	to.assign(block.get(), block.get() + (n > 0 ? n : 0));
	return n;
}

static void Frames(std::mt19937& rng, int rounds)
{
	Bytes dictionary(0x1011);
	for (auto& b : dictionary) b = static_cast<std::uint8_t>(rng() % 7);
	int good = 0, bad = 0;
	for (int round = 0; round < rounds; ++round)
	{
		const std::uint8_t* const dict = rng() & 1 ? dictionary.data() : nullptr;
		Bytes data(rng() % 300);
		for (auto& b : data) b = static_cast<std::uint8_t>(rng() % (rng() & 1 ? 4 : 256));
		Bytes packed = Pack(data, dict), out, stock;
		CHECK(Unpack(out, NetFrame::kUnpackedSize, packed, dict) == static_cast<int>(data.size()) && out == data, "round %d: a good frame changed", round);
		// Exactly full is good, one byte less is not.
		if (!data.empty())
		{
			CHECK(Unpack(out, data.size(), packed, dict) == static_cast<int>(data.size()), "round %d: a full block", round);
			CHECK(Unpack(out, data.size() - 1, packed, dict) == NetFrame::kBadFrame, "round %d: one byte too many", round);
		}
		// Cut anywhere, it is short.
		CHECK(Unpack(out, NetFrame::kUnpackedSize, Bytes(packed.begin(), packed.begin() + rng() % packed.size()), dict) == NetFrame::kBadFrame, "round %d: a cut frame", round);

		// Damaged, and pure noise: the same answer as the engine's code gives, wherever that stays inside.
		Bytes damaged(packed);
		if (rng() & 1)
			for (int i = 0; i < 3; ++i) damaged[rng() % damaged.size()] = static_cast<std::uint8_t>(rng());
		else
		{
			damaged.resize(rng() % 600);
			for (auto& b : damaged) b = static_cast<std::uint8_t>(rng());
		}
		const std::size_t capacity = 1 + rng() % 700;
		const bool inside = StockUnpack(stock, capacity, damaged, dict);
		const int n = Unpack(out, capacity, damaged, dict);
		CHECK(inside == (n >= 0), "round %d: engine %d, header %d", round, inside, n);
		CHECK(!inside || out == stock, "round %d: other bytes than the engine's", round);
		++(inside ? good : bad);
	}
	CHECK(good > rounds / 20 && bad > rounds / 20, "the damage tests one side only: %d good, %d bad", good, bad);
	std::printf("frames: %d rounds, damaged ones %d good and %d dropped\n", rounds, good, bad);

	Bytes out;
	CHECK(Unpack(out, NetFrame::kUnpackedSize, Bytes(NetFrame::kUnpackedSize, 7), nullptr, 3) == static_cast<int>(NetFrame::kUnpackedSize), "a full raw frame");
	CHECK(Unpack(out, NetFrame::kUnpackedSize, Bytes(NetFrame::kUnpackedSize + 1, 7), nullptr, 3) == NetFrame::kBadFrame, "a raw frame too long");
	CHECK(Unpack(out, NetFrame::kUnpackedSize, Bytes(), nullptr) == NetFrame::kBadFrame, "nothing packed");
}

static void Messages()
{
	Bytes update(11, 0);
	update[0] = 0x2C;
	update[1] = 11;
	std::vector<std::uint32_t> lengths(0x2D, 0);
	lengths[0x05] = 65;
	lengths[0x15] = 1;
	const auto player = [&lengths](const Bytes& m, std::size_t length)
	{
		return NetFrame::PlayerMessageLongEnough(Bytes(m.begin(), m.begin() + length).data(), length, lengths.data());
	};
	CHECK(player(update, 11), "the recorder's empty update");
	CHECK(!player(update, 10), "an update shorter than it says");
	update[1] = 9;
	CHECK(player(update, 9), "the shortest update");
	update[1] = 8;
	CHECK(!player(update, 8), "an update without its end");
	CHECK(!player(update, 0), "no message");
	CHECK(player(Bytes(1, 0x15), 1), "a one-byte message");
	CHECK(player(Bytes(65, 0x05), 65) && !player(Bytes(65, 0x05), 64), "chat");
	CHECK(player(Bytes(1, 0xFB), 1), "a code the engine has no handler for");

	const auto system = [](std::uint32_t type, std::uint32_t player, std::uint32_t data, std::uint32_t size, std::size_t length)
	{
		Bytes m(1024, 0);
		const std::uint32_t words[] = { type, player, 1234, data, size };
		std::memcpy(m.data(), words, sizeof(words));
		return NetFrame::SystemMessageLongEnough(Bytes(m.begin(), m.begin() + length).data(), length);
	};
	CHECK(system(0x003, 1, 0, 0, 48) && system(0x005, 1, 0, 0, 52), "a player comes and goes");
	CHECK(!system(0x003, 1, 0, 0, 11), "a short create");
	CHECK(system(0x102, 1, 0x1000, 0xB9, 20 + 0xB9), "a player's data");
	CHECK(system(0x102, 1, 0x1000, 0x200, 20 + 0x200), "more data than the engine takes");
	CHECK(!system(0x102, 1, 0x1000, 0xB8, 20 + 0xB8), "less data than the engine takes");
	CHECK(!system(0x102, 1, 0, 0xB9, 20), "no data");
	CHECK(system(0x102, 0, 0, 0, 20), "a group's data, which the engine ignores");
	CHECK(system(0x103, 1, 0, 0, 28) && !system(0x103, 1, 0, 0, 27), "a name");
	CHECK(system(0x104, 0, 0, 0, 84) && !system(0x104, 0, 0, 0, 83), "a session's description");
	CHECK(system(0x101, 0, 0, 0, 4) && system(0x031, 0, 0, 0, 4), "ones the engine has no case for");
	CHECK(!NetFrame::SystemMessageLongEnough(Bytes(3, 0).data(), 3), "less than a type");
}

static void Names()
{
	struct { char row[NetFrame::kGameNameSize]; char after[4]; } r;
	const auto store = [&r](const char* name)
	{
		std::memset(&r, '#', sizeof(r));
		NetFrame::StoreGameName(r.row, name);
		CHECK(!std::memcmp(r.after, "####", 4), "past the row");
		return std::string(r.row);
	};
	CHECK(store("Anna's game     Two Continents") == "Anna's game     Two Continents", "a plain name");
	CHECK(store("") == "", "an empty name");
	CHECK(store(nullptr) == "", "no name");
	CHECK(store(std::string(31, 'a').c_str()) == std::string(31, 'a'), "31 characters");
	CHECK(store(std::string(32, 'a').c_str()) == std::string(31, 'a'), "32 characters");
	CHECK(store(std::string(4000, 'a').c_str()) == std::string(31, 'a'), "4000 characters");
}

int main(int argc, char** argv)
{
	std::mt19937 rng(argc > 1 ? std::atoi(argv[1]) : 1);
	Frames(rng, argc > 2 ? std::atoi(argv[2]) : 1500);
	Messages();
	Names();
	std::puts(g_failures ? "FAILED" : "ok");
	return g_failures != 0;
}
