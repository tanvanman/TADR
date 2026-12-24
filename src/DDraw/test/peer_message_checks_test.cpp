// Offline test of PeerMessageChecks.h.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined peer_message_checks_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 peer_message_checks_test.cpp
//
// Walk() reads marker messages as AlliesWhiteboard::ReceiveMarkers does, into buffers of exactly the
// message's size, so the sanitizer sees any access past it.

#include "../PeerMessageChecks.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

using namespace PeerMessage;

static int g_failures = 0;
#define CHECK(c) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// The records' sizes, from whiteboard.h: Pts, PtC, PtL.
static const std::size_t kPts = 6, kPtC = 7, kPtL = 12;

struct Seen { std::string types; std::vector<std::string> texts; };

static Seen Walk(const std::vector<char>& m)
{
	Seen seen;
	MarkerReader reader(m.data(), static_cast<int>(m.size()));
	const int count = reader.Count();
	for (int i = 0; i < count; ++i)
	{
		const char type = reader.Type();
		const std::size_t size = type == 3 ? kPtC : type == 1 || type == 6 ? kPtL
			: type == 5 || type == 10 || type == 11 ? kPts : 0;
		if (!size) break;
		const char* record = reader.Take(size);
		if (!record) break;
		CHECK(record[0] == type);
		volatile char last = record[size - 1]; (void)last;
		seen.types += static_cast<char>('a' + type);
		if (type == 3 || type == 5) seen.texts.push_back(reader.Text());
	}
	return seen;
}

static std::vector<char> Record(char type, std::size_t size) { std::vector<char> r(size, 0x11); r[0] = type; return r; }
static void Append(std::vector<char>& m, const std::vector<char>& r) { m.insert(m.end(), r.begin(), r.end()); }

static void Markers()
{
	// What SendMarkers writes: a text alone, with its terminator...
	std::vector<char> text(1, 1);
	Append(text, Record(3, kPtC));
	const std::string hello(50, 'x');
	text.insert(text.end(), hello.c_str(), hello.c_str() + hello.size() + 1);
	Seen s = Walk(text);
	CHECK(s.types == "d" && s.texts.size() == 1 && s.texts[0] == hello);

	// ...or lines, moves and deletions up to 99 bytes.
	std::vector<char> lines(1, 0);
	while (lines.size() + kPtL < 99) { Append(lines, Record(1, kPtL)); ++lines[0]; }
	s = Walk(lines);
	CHECK(s.types == std::string(lines[0], 'b') && lines[0] == 8);
	std::vector<char> mixed(1, 3);
	Append(mixed, Record(10, kPts)); Append(mixed, Record(6, kPtL)); Append(mixed, Record(11, kPts));
	CHECK(Walk(mixed).types == "kgl");

	// A full buffer whose text has no terminator.
	std::vector<char> open(1, 1);
	Append(open, Record(3, kPtC));
	open.resize(100, 'y');
	s = Walk(open);
	CHECK(s.texts.size() == 1 && s.texts[0] == std::string(100 - 1 - kPtC, 'y'));

	// More records announced than there are, and one cut short.
	lines[0] = 99;
	CHECK(Walk(lines).types.size() == 8);
	lines[0] = 8; lines.pop_back();
	CHECK(Walk(lines).types.size() == 7);

	CHECK(Walk(std::vector<char>(1, 5)).types.empty());
	char none = 7;
	CHECK(MarkerReader(&none, 0).Count() == 0 && MarkerReader(&none, 0).Type() == 0);
	CHECK(MarkerReader(&none, -1).Count() == 0 && !MarkerReader(&none, -1).Take(1));
	const std::vector<char> big(100, 1);
	CHECK(MarkerReader(big.data(), 0x7FFFFFFF).Take(99) && !MarkerReader(big.data(), 0x7FFFFFFF).Take(100));
}

static void Fuzz(unsigned seed, int rounds)
{
	std::mt19937 rng(seed);
	const char types[] = { 1, 3, 5, 6, 10, 11 };
	for (int r = 0; r < rounds; ++r)
	{
		std::vector<char> m(1 + rng() % 100);
		for (auto& c : m) c = static_cast<char>(rng() % 3 ? types[rng() % 6] : rng());
		Walk(m);
	}
}

static void Rejects()
{
	CHECK(IsRejectReason(1) && IsRejectReason(6));
	for (int m = -128; m < 128; ++m) CHECK(IsRejectReason(static_cast<char>(m)) == (m == 1 || m == 6));
	CHECK(MayRejectAfterTake(false, true, true));
	CHECK(!MayRejectAfterTake(true, true, true) && !MayRejectAfterTake(false, false, true) && !MayRejectAfterTake(false, true, false));
}

static void Window()
{
	RepeatWindow w;
	CHECK(w.Allow(0, 1000) && !w.Allow(0, 1000) && !w.Allow(999, 1000) && w.Allow(1000, 1000));
	RepeatWindow late;                                    // GetTickCount wraps
	CHECK(late.Allow(0xFFFFFF00u, 1000) && !late.Allow(0x10u, 1000) && late.Allow(0x400u, 1000));
}

static void Challenges()
{
	char nonce[32]; for (int i = 0; i < 32; ++i) nonce[i] = static_cast<char>(i);
	ChallengeBook book;
	unsigned who; ChallengeBook::Nonce got;

	// Ten players: nine requests on one tick, some before this machine's first; all are answered once.
	for (unsigned p = 1; p <= 4; ++p) book.Request(p, nonce);
	CHECK(!book.Tick(0));
	int answered = 0;
	while (book.Next(who, got)) { ++answered; CHECK(!std::memcmp(got.data(), nonce, 32)); }
	for (unsigned p = 5; p <= 9; ++p) book.Request(p, nonce);
	CHECK(!book.Tick(181));
	while (book.Next(who, got)) ++answered;
	CHECK(answered == 9);

	// Repeats of one sender are dropped, and do not keep the others from being answered.
	for (int i = 0; i < 1000; ++i) { book.Request(3, nonce); CHECK(!book.Next(who, got)); }
	for (int i = 0; i < 1000; ++i) book.Request(3, nonce);
	CHECK(book.Waiting() == 1);
	book.Request(20, nonce);
	CHECK(book.Next(who, got) && who == 20 && !book.Next(who, got));

	// The next game starts afresh, with a request that came during its loading.
	book.Request(3, nonce);
	CHECK(book.Tick(1) && book.Next(who, got) && who == 3 && !book.Next(who, got));

	for (unsigned p = 1; p <= 9; ++p) book.Request(p, nonce);
	book.DropIf([](unsigned p) { return p > 2; });
	CHECK(book.Waiting() == 2);
	book.DropAll();
	CHECK(book.Waiting() == 0);
}

int main(int argc, char** argv)
{
	const unsigned seed = argc > 1 ? std::strtoul(argv[1], nullptr, 0) : 1;
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 200000;
	Markers();
	Fuzz(seed, rounds);
	Rejects();
	Window();
	Challenges();
	std::printf(g_failures ? "%d FAILURES\n" : "all passed\n", g_failures);
	return g_failures != 0;
}
