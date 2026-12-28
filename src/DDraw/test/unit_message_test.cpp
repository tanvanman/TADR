// Offline test of UnitMessage.h: which messages about units it refuses.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined unit_message_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 unit_message_test.cpp
//
// Handle() is what the engine's handlers do with a message as far as their arrays and pointers go, each
// access tested against a small game's. It is written from the disassembly and shares no constant with the
// header, on purpose: do not "tidy" it by using the header's. The fuzzing asks two things of every
// message: one the header lets through makes no fault there, and one it refuses makes a fault or does
// nothing, so nothing an honest player can send is lost.

#include "../UnitMessage.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

struct Weapon { std::uint32_t mask, speed; };
struct Unit { bool alive, structure, mover; int weapon[5]; bool vacant = false; unsigned weapons = 3; };    // weapon: an index, -1 for a NULL pointer
static const int kPieces = 30;                                   // of every model
struct Player { int controller; std::int32_t id; };

// The engine's cosine, as far as the divide sees it: 0 near a quarter turn.
static std::int32_t Horizontal(unsigned pitch, std::uint32_t speed)
{
	const unsigned step = ((pitch + 0x20) >> 7) & 0x1FF;
	if (step == 128 || step == 384) return 0;
	if (step == 129) return -1;
	return (step < 128 || step > 384 ? 1 : -1) * static_cast<std::int32_t>(speed / 2 + 2);
}

struct Game
{
	std::vector<Unit> units;             // [0] is the sentinel
	std::vector<bool> scripts;           // by type; [0] is none
	std::vector<Weapon> weapons;
	std::vector<Player> players;
	unsigned width = 0, height = 0;
	bool projectiles = true, stockFeatures = true;

	unsigned Slots() const { return static_cast<unsigned>(units.size()); }
	unsigned Types() const { return static_cast<unsigned>(scripts.size()); }
	bool TypeHasScript(unsigned t) const { return scripts.at(t); }
	bool SeatIsTaken(unsigned i) const { return !units.at(i).vacant; }
	unsigned MapWidth() const { return width; }
	unsigned MapHeight() const { return height; }
	bool OwnFeatureLayout() const { return stockFeatures; }
	bool IsAlive(unsigned i) const { return units.at(i).alive; }
	bool HasPiece(unsigned i, int piece) const { return !units.at(i).alive || (piece >= -1 && piece < kPieces); }
	bool HasMover(unsigned i) const { return units.at(i).mover; }
	bool MobileWithoutMover(unsigned i) const { return units.at(i).alive && !units.at(i).structure && !units.at(i).mover; }
	bool HasPlayer(std::int32_t id) const
	{
		if (id == -1) return false;
		for (const Player& p : players) if (p.controller && p.id == id) return true;
		return false;
	}
	bool HasProjectiles() const { return projectiles; }
	unsigned WeaponCount(unsigned i) const { return units.at(i).weapons; }      // more than 3 with ExtraWeapons
	bool HasWeapon(unsigned i, unsigned s) const { return units.at(i).weapon[s] >= 0; }
	std::uint32_t MessageWeaponMask(const std::uint8_t* m) const { return weapons.at(m[0x19] % weapons.size()).mask; }
	std::uint32_t ShotMask(const std::uint8_t*, unsigned i, unsigned s) const { return weapons.at(units.at(i).weapon[s]).mask; }
	bool BallisticIsSafe(const std::uint8_t* m, unsigned i, unsigned s) const
	{
		const Weapon& w = weapons.at(units.at(i).weapon[s]);
		return UnitMessage::BallisticDivides(w.mask, w.speed, Horizontal(m[0x1D] | m[0x1E] << 8, w.speed), INT32_MIN);
	}
};

enum Outcome { Nothing, Handled, Fault };

static unsigned W(const Bytes& m, unsigned at) { return m[at] | m[at + 1] << 8; }
static std::int32_t D(const Bytes& m, unsigned at)
{
	return static_cast<std::int32_t>(m[at] | m[at + 1] << 8 | m[at + 2] << 16 | static_cast<std::uint32_t>(m[at + 3]) << 24);
}

static Outcome Create(const Bytes& m, const Game& g)
{
	const unsigned unit = W(m, 3), type = W(m, 1);
	if (unit == 0 || unit >= g.units.size()) return Fault;                   // 0x486237
	if (g.units[unit].vacant) return Fault;                                  // 0x4802DD
	if (type == 0 || type >= g.scripts.size() || !g.scripts[type]) return Fault;    // 0x48626F, 0x485D5B, 0x4B0BC1
	return Handled;
}

static Outcome Shot(const Bytes& m, const Game& g)
{
	if (g.weapons[m[0x19] % g.weapons.size()].mask & 0x20) return g.projectiles ? Handled : Fault;
	const unsigned shooter = W(m, 0x21);
	if (shooter == 0) return Nothing;
	if (shooter >= g.units.size()) return Fault;
	const Unit& u = g.units[shooter];
	if (!u.alive) return Nothing;
	if (m[0x23] >= u.weapons) return Fault;                                  // 0x49D37C, a write
	if (W(m, 0x1F) >= g.units.size()) return Fault;                          // 0x49D3AF, kept in the projectile
	if (u.weapon[m[0x23]] < 0) return Fault;
	const Weapon& w = g.weapons[u.weapon[m[0x23]]];
	if (!g.projectiles) return Fault;
	if (w.mask & 2)
	{
		if (w.speed == 0) return Fault;                                      // 0x49CE6A
		if (w.mask & 0x800000)
		{
			const std::int32_t h = Horizontal(W(m, 0x1D), w.speed);
			if (h == 0 || h == -1) return Fault;                             // 0x49CF19; the distance is always -2^31 here
		}
		return Handled;
	}
	if (w.mask & 0x10) return Handled;
	if (w.mask & 0x100001) return Handled;
	if (w.mask & 0x100) return u.mover ? Handled : Fault;                    // 0x49D512
	return Nothing;
}

static Outcome Handle(const Bytes& m, const Game& g)
{
	const unsigned count = static_cast<unsigned>(g.units.size());
	const unsigned a = W(m, 1), b = W(m, 3);
	switch (m[0])
	{
	case 0x09: return Create(m, g);
	case 0x0A:
	{
		if (a >= count || b >= count) return Fault;
		if (!a || !g.units[a].alive || g.units[a].structure) return Nothing;
		if (b && (!g.units[b].alive || a == b)) return Nothing;
		const int piece = m[5] < 0x80 ? m[5] : m[5] - 0x100;
		if (b && (piece < -1 || piece >= kPieces)) return Fault;             // 0x43E19E, a tick later
		return g.units[a].mover ? Handled : Fault;                           // 0x48ACE1
	}
	case 0x0B:
		if (a >= count || b >= count) return Fault;
		return a && g.units[a].alive ? Handled : Nothing;
	case 0x0C:
		if (a >= count || W(m, 7) >= count) return Fault;
		return a && g.units[a].alive ? Handled : Nothing;
	case 0x0D: return Shot(m, g);
	case 0x0F:
		if (!g.stockFeatures) return Nothing;
		return W(m, 2) < g.width && W(m, 4) < g.height ? Handled : Fault;
	case 0x10:
		if (!a || a >= count) return Fault;                                  // 0x455518
		if (!g.units[a].alive) return Nothing;
		return m[5] <= 4 ? Handled : Fault;                                  // 0x4B0B7B
	case 0x11:
		if (!a || a >= count) return Fault;                                  // 0x455585
		return g.units[a].alive ? Handled : Nothing;
	case 0x12:
		if (a >= count || b >= count) return Fault;
		return a && b && g.units[a].alive && g.units[b].alive ? Handled : Nothing;
	case 0x14:
	{
		if (a >= count) return Fault;
		if (!a || !g.units[a].alive) return Nothing;
		const std::int32_t to = D(m, 3);
		for (const Player& p : g.players) if (p.controller && p.id == to && to != -1) return Handled;
		return Fault;                                                        // 0x45575A
	}
	}
	return Nothing;
}

static Game SmallGame()
{
	Game g;
	g.weapons = { { 0, 0 }, { 2, 100 }, { 2 | 0x800000, 100 }, { 0x10, 0 }, { 1, 0 }, { 0x100, 0 }, { 0x20, 0 }, { 0x100000, 5 }, { 2, 0 } };
	g.scripts = { false, true, true, false, true };
	g.players = { { 1, 0x1111 }, { 0, 0x2222 }, { 3, 0x3333 }, { 3, -1 } };
	g.width = 20;
	g.height = 12;
	const Unit empty = { false, false, false, { -1, -1, -1 } };
	g.units.assign(41, empty);
	for (int i = 1; i < 41; ++i)
		if (i % 4) g.units[i] = Unit{ true, i % 5 == 0, i % 5 != 0 && i % 7 != 0, { i % 9, (i * 5) % 9, i % 3 ? 0 : -1 } };
	for (int i = 2; i < 41; i += 6)                                          // with a fourth weapon and an empty fifth slot
	{
		g.units[i].weapons = 5;
		g.units[i].weapon[3] = i % 9;
		g.units[i].weapon[4] = -1;
	}
	return g;
}

static UnitMessage::Reason Check(const Bytes& m, const Game& g)
{
	return m[0] == 0x0D ? UnitMessage::CheckShot(m.data(), g) : UnitMessage::CheckMessage(m.data(), g);
}

static Bytes Message(std::uint8_t code) { Bytes m(0x24, 0); m[0] = code; return m; }
static void Put(Bytes& m, unsigned at, unsigned v) { m[at] = static_cast<std::uint8_t>(v); m[at + 1] = static_cast<std::uint8_t>(v >> 8); }

static void Edges()
{
	using namespace UnitMessage;
	const Game g = SmallGame();
	// first index: where it is, whether 0 is taken for none
	struct { std::uint8_t code; unsigned at; bool none; } fields[] = {
		{ 0x09, 3, false }, { 0x0A, 1, true }, { 0x0A, 3, true }, { 0x0B, 1, true }, { 0x0B, 3, true }, { 0x0C, 1, true },
		{ 0x0C, 7, true }, { 0x10, 1, false }, { 0x11, 1, false }, { 0x12, 1, true }, { 0x12, 3, true }, { 0x14, 1, true } };
	for (const auto& f : fields)
	{
		const auto with = [&](unsigned v)
		{
			Bytes m = Message(f.code);
			if (f.code == 0x09) Put(m, 1, 1);
			if (f.code == 0x14) Put(m, 3, 0x3333);
			Put(m, f.at, v);
			return Check(m, g);
		};
		if (f.none || f.at != 1) CHECK(with(0) == (f.none ? Safe : UnitIndex), "code %02X +%u: 0", f.code, f.at);
		else CHECK(with(0) == UnitIndex, "code %02X +%u: 0", f.code, f.at);
		if (!(f.code == 0x10 || f.code == 0x11 || f.at == 1)) CHECK(with(1) == Safe, "code %02X +%u: 1", f.code, f.at);
		CHECK(with(40) == Safe, "code %02X +%u: the last unit", f.code, f.at);
		CHECK(with(41) == UnitIndex, "code %02X +%u: one past", f.code, f.at);
		CHECK(with(0xFFFF) == UnitIndex, "code %02X +%u: FFFF", f.code, f.at);
	}

	Bytes m = Message(0x09); Put(m, 3, 5);
	Put(m, 1, 4); CHECK(Check(m, g) == Safe, "the last type");
	Put(m, 1, 5); CHECK(Check(m, g) == UnitType, "one past the types");
	Put(m, 1, 0); CHECK(Check(m, g) == UnitType, "type 0");
	Put(m, 1, 3); CHECK(Check(m, g) == UnitType, "a type without a script");
	Put(m, 1, 4);
	{
		Game empty = g;
		empty.units[5].vacant = true;
		CHECK(Check(m, empty) == EmptySeat, "a unit of a seat nobody has taken");
	}

	m = Message(0x0A); Put(m, 1, 1); Put(m, 3, 2);
	m[5] = 0xFF; CHECK(Check(m, g) == Safe, "carried out of sight");
	m[5] = kPieces - 1; CHECK(Check(m, g) == Safe, "the last piece");
	m[5] = kPieces; CHECK(Check(m, g) == NoPiece, "one past the pieces");
	m[5] = 0x80; CHECK(Check(m, g) == NoPiece, "a negative piece");
	Put(m, 3, 0); CHECK(Check(m, g) == Safe, "a detach does not use the piece");

	m = Message(0x10); Put(m, 1, 5); Put(m, 3, 0xFFFF);
	CHECK(Check(m, g) == Safe, "script FFFF is a missing one, and legitimate");
	m[5] = 4; CHECK(Check(m, g) == Safe, "four arguments");
	m[5] = 5; CHECK(Check(m, g) == ScriptArguments, "five arguments");

	m = Message(0x14); Put(m, 1, 5);
	Put(m, 3, 0x2222); CHECK(Check(m, g) == Recipient, "a closed row's id");
	Put(m, 3, 0xFFFF); Put(m, 5, 0xFFFF); CHECK(Check(m, g) == Recipient, "nobody");
	Put(m, 3, 0x1111); Put(m, 5, 0); CHECK(Check(m, g) == Safe, "a player");

	m = Message(0x0F);
	Put(m, 2, 19); Put(m, 4, 11); CHECK(Check(m, g) == Safe, "the last cell");
	Put(m, 2, 20); CHECK(Check(m, g) == OffMap, "past the last column");
	Put(m, 2, 0); Put(m, 4, 12); CHECK(Check(m, g) == OffMap, "past the last row");
	Game other = g; other.stockFeatures = false;
	CHECK(Check(m, other) == Safe, "another layout is not read");

	m = Message(0x0D); m[0x19] = 6; Put(m, 0x1F, 0xFFFF); Put(m, 0x21, 0xFFFF); m[0x23] = 0xFF;
	CHECK(Check(m, g) == Safe, "a map's weapon leaves the unit fields unset");
	m[0x19] = 1; CHECK(Check(m, g) == UnitIndex, "the same fields in a unit's shot");
	std::mt19937 stack(7);
	for (int i = 0; i < 100000; ++i)
	{
		m[0x19] = 6;
		for (unsigned at = 0x1A; at < 0x24; ++at) m[at] = static_cast<std::uint8_t>(stack());
		CHECK(Check(m, g) == Safe, "a map's weapon, whatever is in +0x1A..+0x23");
	}

	const Game lobby = Game{};
	for (int code = 0; code < 256; ++code)
	{
		if (code == 0x0D || code == 0x0F) continue;
		m = Message(static_cast<std::uint8_t>(code));
		const bool unit = code == 0x09 || code == 0x0A || code == 0x0B || code == 0x0C || code == 0x10 || code == 0x11 || code == 0x12 || code == 0x14;
		CHECK(Check(m, lobby) == (unit ? NoUnits : Safe), "code %02X without a game", code);
	}
	for (int code = 0; code < 256; ++code)
	{
		if (code >= 0x09 && code <= 0x14 && code != 0x0E && code != 0x13) continue;
		m = Bytes(0x24, 0xFF); m[0] = static_cast<std::uint8_t>(code);
		CHECK(CheckMessage(m.data(), g) == Safe, "code %02X is not one of these", code);
	}

	// the largest array the engine's 16-bit count allows
	Game big = g; big.units.resize(65531, big.units[5]);
	m = Message(0x11);
	Put(m, 1, 65530); CHECK(Check(m, big) == Safe, "the last of 65531");
	Put(m, 1, 65531); CHECK(Check(m, big) == UnitIndex, "one past 65531");

	CHECK(!BallisticDivides(kBallistic, 0, 1, 1), "speed 0");
	CHECK(BallisticDivides(kBallistic, 1, 0, 1), "no burnblow, no second divide");
	CHECK(!BallisticDivides(kBallistic | kBurnBlow, 1, 0, 1), "horizontal 0");
	CHECK(BallisticDivides(kBallistic | kBurnBlow, 1, -1, 1), "backwards");
	CHECK(!BallisticDivides(kBallistic | kBurnBlow, 1, -1, INT32_MIN), "-2^31 / -1");
	CHECK(BallisticDivides(kBallistic | kBurnBlow, 1, 1, INT32_MIN), "-2^31 / 1");
}

static void Fuzz(unsigned seed, int rounds)
{
	std::mt19937 rng(seed);
	const auto pick = [&](unsigned n) { return static_cast<unsigned>(rng() % n); };
	const std::uint8_t codes[] = { 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0F, 0x10, 0x11, 0x12, 0x14 };
	const Game g = SmallGame();
	int refused = 0, passed = 0, faults = 0;
	for (int i = 0; i < rounds; ++i)
	{
		Bytes m = Message(codes[pick(sizeof(codes))]);
		for (std::size_t at = 1; at < m.size(); ++at) m[at] = static_cast<std::uint8_t>(rng());
		// values near the bounds, so that every rule is met both ways
		for (unsigned at : { 1u, 3u, 7u, 0x1Fu, 0x21u }) if (pick(8)) Put(m, at, pick(44));
		if (pick(4)) m[5] = static_cast<std::uint8_t>(pick(7));
		if (m[0] == 0x0F) { Put(m, 2, pick(23)); Put(m, 4, pick(15)); }
		if (m[0] == 0x0D) { m[0x19] = static_cast<std::uint8_t>(pick(9)); m[0x23] = static_cast<std::uint8_t>(pick(4)); if (pick(2)) Put(m, 0x1D, 0x3FC0 + pick(0x100)); }
		if (m[0] == 0x14 && pick(4)) { static const unsigned ids[] = { 0x1111, 0x2222, 0x3333, 0xFFFFFFFF }; const unsigned id = ids[pick(4)]; Put(m, 3, id & 0xFFFF); Put(m, 5, id >> 16); }

		const Outcome outcome = Handle(m, g);
		const bool safe = Check(m, g) == UnitMessage::Safe;
		faults += outcome == Fault;
		(safe ? passed : refused)++;
		CHECK(!(safe && outcome == Fault), "code %02X let through and faults", m[0]);
		CHECK(!(!safe && outcome == Handled), "code %02X refused, and the engine handles it", m[0]);
		if (g_failures > 20) return;
	}
	std::printf("fuzz: %d let through, %d refused; the engine faults on %d\n", passed, refused, faults);
	CHECK(faults > rounds / 20 && passed > rounds / 20, "the fuzzing meets both sides");
}

int main(int argc, char** argv)
{
	Edges();
	Fuzz(argc > 1 ? std::strtoul(argv[1], nullptr, 0) : 1, argc > 2 ? std::atoi(argv[2]) : 2000000);
	std::puts(g_failures ? "FAILED" : "OK");
	return g_failures != 0;
}
