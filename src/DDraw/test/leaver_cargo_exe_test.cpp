// LeaverCargoFix against the engine's own machine code, without a game: a player quits, and the units the
// other players carry must live.
//
// TotalA.exe's sections are mapped at their address in this process. Each player's machine is a game state
// of its own, and [0x511DE8] says whose turn it is. A quit is the engine's teardown 0x485980 on the leaver's
// state; what its sender 0x451DF0 lets through is handed to the others' dispatcher 0x453D40, with the hooks of
// UnitMessageGuard and LeaverCargoFix placed or not, machine by machine. Scripts, sound, the map grid and the
// heap are stood in for.
//
// With `stock` after the exe's name nothing is ever hooked: the test must then fail.
//
// 32-bit, linked away from 0x400000, with a stack too large to be put there: tests.py has the command.

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "exe_image.h"
#include "../ExtraWeapons.h"
#include "../LeaverCargoFix.h"
#include "../UnitMessageGuard.h"
#include "../UnitStateGuard.h"
#include "../WeaponFiredExt.h"
#include "../iddrawsurface.h"
#include "../tafunctions.h"
#include "../tamem.h"

static int g_checks = 0, g_failures = 0;
#define CHECK(c, ...) do { ++g_checks; if (!(c) && ++g_failures <= 40) { std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

// ---- what the hooks ask of the rest of tdraw ----

static std::vector<std::string> g_log;
void IDDrawSurface::OutptFmtTxt(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	g_log.push_back(line);
}
void IDDrawSurface::OutptTxt(const char* text, bool) { g_log.push_back(text); }
TAdynmemStruct** TAmainStruct_PtrPtr = reinterpret_cast<TAdynmemStruct**>(0x511DE8);
bool UnitStateGuard::CarriesAt(const UnitStruct&, int) { return true; }
#if TDRAW_EXTENDED_WEAPON_IDS
WeaponStruct* WeaponFiredExt::PendingWeapon() { return nullptr; }
#endif

// ---- the engine around the code under test ----

typedef std::vector<BYTE> Bytes;
struct Message { DWORD from; Bytes data; };
static std::vector<Message> g_sent;
static const Message* g_next = nullptr;
static BYTE g_buffer[64];                          // main+0x2A38, which the dispatcher reads once, before it asks

static const DWORD kAlive = 0x10000000, kDying = 0x4000;
static const int kSlots = 12;                      // slot 0 is nobody's
enum Player { X, Y, Z, L, kPlayers };
static const char kNames[] = "XYZL";
static DWORD Dpid(int player) { return 0x1000 + player; }

static int __fastcall Queue(void*, int, DWORD from, DWORD, const BYTE* data, DWORD length)
{
	g_sent.push_back({ from, Bytes(data, data + length) });
	return 1;
}

static int __stdcall Receive()                     // for 0x4534E0
{
	if (!g_next)
		return 0;
	std::memset(g_buffer, 0xCC, sizeof(g_buffer));                       // what a message leaves out is not zero
	std::memcpy(g_buffer, g_next->data.data(), g_next->data.size());
	*reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(*TAmainStruct_PtrPtr) + 0x4C9) = g_next->from;
	g_next = nullptr;
	return 1;
}

static void* __cdecl Alloc(size_t size) { return std::calloc(1, size); }
static void* __cdecl AllocNamed(const char*, size_t size) { return std::calloc(1, size); }

static int g_rejected = 0;
static void __stdcall Reject(DWORD, DWORD) { ++g_rejected; }

// The Killed script: a corpse of type 1 for every severity.
static void __fastcall Killed(void*, int, const char*, const int*, int* corpse, int, int) { *corpse = 1; }

static void Answer(DWORD at, DWORD value, int stackArguments)
{
	BYTE* const p = reinterpret_cast<BYTE*>(at);
	p[0] = 0xB8;
	std::memcpy(p + 1, &value, 4);
	p[5] = 0xC2;
	p[6] = static_cast<BYTE>(stackArguments * 4);
	p[7] = 0;
}

static bool MapExe(const char* path)
{
	if (!ExeImage::Map(path))
		return false;
	static const struct { DWORD at; int arguments; } stand[] = {
		{ 0x4B0A70, 8 }, { 0x482910, 3 }, { 0x4904C0, 1 }, { 0x439EB0, 2 }, { 0x47F8C0, 1 }, { 0x480250, 2 },
		{ 0x49C880, 1 }, { 0x47CBD0, 1 }, { 0x482090, 1 }, { 0x47CB00, 1 }, { 0x47CB40, 1 }, { 0x489740, 1 }, { 0x43DD10, 0 },
		{ 0x4B4F20, 0 }, { 0x4D85A0, 0 }, { 0x47CC30, 1 }, { 0x467950, 1 }, { 0x406F80, 3 }, { 0x49B000, 2 }, { 0x486360, 3 },
		{ 0x45AAA0, 1 }, { 0x435100, 0 }, { 0x4384A0, 1 }, { 0x48C9B0, 1 }, { 0x494FF0, 1 }, { 0x48B090, 2 }, { 0x47D0E0, 1 },
		{ 0x4827B0, 1 }, { 0x4B7123, 0 }, { 0x4B70EF, 0 }, { 0x4B6340, 0 }, { 0x450980, 0 }, { 0x453C20, 0 },
	};
	for (const auto& s : stand)
		Answer(s.at, 0, s.arguments);
	Answer(0x4F8A70, 1, 0);                        // no unit is a commander
	ExeImage::Replace(0x4B0BC0, &Killed);
	ExeImage::Replace(0x461990, &Queue);
	ExeImage::Replace(0x4534E0, &Receive);
	ExeImage::Replace(0x453010, &Reject);
	ExeImage::Replace(0x4B4F10, &Alloc);
	ExeImage::Replace(0x4D83B0, &AllocNamed);
	*reinterpret_cast<DWORD*>(0x506DBC) = 1;       // the sender queues
	static BYTE any[0x20000];
	*TAmainStruct_PtrPtr = reinterpret_cast<TAdynmemStruct*>(any);
	reinterpret_cast<void (__stdcall*)(BYTE*)>(0x451FD0)(any + 0x12EF);       // the table of which message is allowed when, 0x512BC0
	return true;
}

// ---- machines ----

static bool g_stockOnly = false, g_patched = false;

static void Patch(bool on)
{
	if (g_stockOnly || on == g_patched)
		return;
	g_patched = on;
	if (on)
	{
		LeaverCargoFix::Install();
		UnitMessageGuard::Install();
	}
	else
	{
		UnitMessageGuard::Shutdown();
		LeaverCargoFix::Shutdown();
	}
}

struct Unit { int owner = Y, hp = 3000; float left = 0; int carrier = 0, hitBy = 0; };
struct World
{
	std::map<int, Unit> units;
	int ai = -1, host = -1;                        // the player that is an AI, and whose machine runs it

	int MachineOf(int player) const { return player == ai ? host : player; }
	bool Ours(int machine, int slot) const { return MachineOf(units.at(slot).owner) == machine; }
};

class Machine
{
public:
	int me;
	bool patched;

	Machine(const World& world, int player, bool withFix) : me(player), patched(withFix), m_ta(0x60000), m_units(kSlots * sizeof(UnitStruct)),
		m_types(4 * sizeof(UnitDefStruct)), m_players(0x200), m_movers(kSlots * 0x60), m_models(kSlots * 0x60)
	{
		BYTE* const ta = m_ta.data();
		Set<void*>(ta, 0x14357, m_units.data());
		Set<void*>(ta, 0x1435B, m_units.data() + (kSlots - 1) * sizeof(UnitStruct));
		Set<void*>(ta, 0x1439B, m_types.data());
		Set<WORD>(ta, 0x14351, kSlots);
		Set<DWORD>(ta, 0x14393, 10);               // the bits of a type in 0x2C
		Set<DWORD>(ta, 0x2A44, 1);                 // a network game
		Set<DWORD>(ta, 0x391F1, 6);                // in play: the dispatcher takes messages about units
		Set<BYTE>(ta, 0x2A42, static_cast<BYTE>(me));
		Set<BYTE>(ta, 0x2A43, 9);
		Set<DWORD>(ta, 0x4CD, Dpid(me));
		Set<void*>(ta, 0x2A38, g_buffer);
		BYTE* const type = m_types.data() + sizeof(UnitDefStruct);
		Set<DWORD>(type, 0x1FA, 5000);
		Set<DWORD>(type, 0x241, 0x4000000);        // not paralysed: that path makes an order
		for (int p = 0; p < kPlayers; ++p)
		{
			BYTE* const row = ta + 0x1B63 + 0x14B * p;
			Set<DWORD>(row, 0, 1);
			Set<DWORD>(row, 4, Dpid(p));
			Set<void*>(row, 0x27, m_players.data());
			Set<BYTE>(row, 0x73, p == me ? 1 : p == world.ai && world.host == me ? 2 : 3);
			Set<WORD>(row, 0x144, 9);
			Set<BYTE>(row, 0x146, static_cast<BYTE>(p));
		}
		for (const auto& u : world.units)
		{
			BYTE* const unit = At(u.first);
			Set<void*>(unit, 0x00, m_movers.data() + u.first * 0x60);
			Set<void*>(unit, 0x92, type);
			Set<void*>(unit, 0x96, ta + 0x1B63 + 0x14B * u.second.owner);
			Set<void*>(unit, 0xEC, ta + 0x1B63 + 0x14B * u.second.owner);
			Set<void*>(unit, 0x9E, m_models.data() + u.first * 0x60);
			Set<WORD>(unit, 0xA6, 1);
			Set<WORD>(unit, 0xA8, static_cast<WORD>(u.first));
			Set<BYTE>(unit, 0xF4, 10);
			Set<BYTE>(unit, 0xFF, static_cast<BYTE>(u.second.owner));
			Set<float>(unit, 0x104, u.second.left);
			Set<short>(unit, 0x108, static_cast<short>(u.second.hp));
			Set<DWORD>(unit, 0x110, kAlive);
			if (u.second.hitBy)
				Set<void*>(unit, 0xF0, At(u.second.hitBy));
			if (u.second.carrier)
			{
				BYTE* const carrier = At(u.second.carrier);
				Set<void*>(unit, 0x8E, Get<void*>(carrier, 0x8A));
				Set<void*>(carrier, 0x8A, unit);
				Set<void*>(unit, 0x86, carrier);
			}
		}
	}
	Machine(const Machine&) = delete;

	bool Alive(int slot) { return (Get<DWORD>(At(slot), 0x110) & kAlive) != 0; }
	bool Dying(int slot) { return Alive(slot) && (Get<DWORD>(At(slot), 0x110) & kDying); }
	int  Health(int slot) { return Get<short>(At(slot), 0x108); }
	int  Carrier(int slot) { BYTE* const c = Get<BYTE*>(At(slot), 0x86); return c ? static_cast<int>((c - m_units.data()) / sizeof(UnitStruct)) : 0; }
	float Left(int slot) { return Get<float>(At(slot), 0x104); }
	std::string State(int slot)
	{
		if (!Alive(slot))
			return "gone";
		return (Dying(slot) ? "dying, " : "alive, ") + std::to_string(Health(slot)) + " HP, in " + std::to_string(Carrier(slot));
	}
	std::string States(const World& world)
	{
		std::string all;
		for (const auto& u : world.units)
			all += std::to_string(u.first) + ": " + State(u.first) + "; ";
		return all;
	}

	// Each returns what this machine sent.
	std::vector<Message> Quit() { Turn(); reinterpret_cast<void (__stdcall*)()>(0x485980)(); return Sent(); }
	std::vector<Message> Kill(int slot, int kind)
	{
		Turn();
		reinterpret_cast<void (__stdcall*)(BYTE*, int)>(0x4864B0)(At(slot), kind);
		return Sent();
	}
	std::vector<Message> Take(const Message& message)
	{
		Turn();
		g_next = &message;
		reinterpret_cast<int (__stdcall*)()>(0x453D40)();
		CHECK(!g_next && !g_rejected, "the dispatcher did not take a message 0x%02X", message.data[0]);
		return Sent();
	}
	void Take(const std::vector<Message>& messages) { for (const Message& m : messages) Take(m); }
	// The unit tick's reaper (0x48AFBD): this machine's dying units, by the last kind of damage they took.
	std::vector<Message> Tick(const World& world)
	{
		std::vector<Message> sent;
		for (bool again = true; again; )
		{
			again = false;
			for (const auto& u : world.units)
			{
				if (!world.Ours(me, u.first) || !Dying(u.first))
					continue;
				const std::vector<Message> more = Kill(u.first, Get<BYTE>(At(u.first), 0xF5));
				sent.insert(sent.end(), more.begin(), more.end());
				again = true;
			}
		}
		return sent;
	}
	// The owner's whole state of a unit, as its 0x2C carries it, written here and read on `to` (0x48B200, 0x48B3F0).
	void Refresh(int slot, Machine& to)
	{
		DWORD stream[32] = {};
		struct { DWORD word, bit, size; DWORD* data; } out = { 0, 0, 32, stream };
		struct { DWORD* data; DWORD word, bit; } in = { stream, 0, 0 };
		Turn();
		reinterpret_cast<void (__stdcall*)(void*, BYTE*)>(0x48B200)(&out, At(slot));
		to.Turn();
		reinterpret_cast<void (__stdcall*)(void*, BYTE*)>(0x48B3F0)(&in, to.At(slot));
	}

private:
	template <class T> static void Set(BYTE* at, size_t offset, T value) { std::memcpy(at + offset, &value, sizeof(T)); }
	template <class T> static T Get(const BYTE* at, size_t offset) { T value; std::memcpy(&value, at + offset, sizeof(T)); return value; }
	BYTE* At(int slot) { return m_units.data() + slot * sizeof(UnitStruct); }
	void Turn()
	{
		Patch(patched);
		*TAmainStruct_PtrPtr = reinterpret_cast<TAdynmemStruct*>(m_ta.data());
		g_sent.clear();
	}
	static std::vector<Message> Sent() { std::vector<Message> sent; sent.swap(g_sent); return sent; }

	Bytes m_ta, m_units, m_types, m_players, m_movers, m_models;
};

// ---- messages ----

static int Word(const Bytes& data, int at) { return data[at] | data[at + 1] << 8; }
static bool IsDeath(const Message& m)  { return m.data[0] == 0x0C; }
static bool IsHit(const Message& m)    { return m.data[0] == 0x0B; }
static bool IsDetach(const Message& m) { return m.data[0] == 0x0A && Word(m.data, 3) == 0; }

static std::string Show(const std::vector<Message>& messages)
{
	std::string all;
	for (const Message& m : messages)
		all += std::string(IsDeath(m) ? "death" : IsHit(m) ? "hit" : IsDetach(m) ? "detach" : "attach") + "(" + std::to_string(Word(m.data, 1)) +
			(IsHit(m) ? " kind " + std::to_string(m.data[8]) : "") + ") ";
	return all.empty() ? "nothing" : all;
}
static bool Same(const std::vector<Message>& a, const std::vector<Message>& b)
{
	return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const Message& p, const Message& q) { return p.from == q.from && p.data == q.data; });
}
static Message Hit(int from, int slot, int kind, int amount = 30000, int by = 0)
{
	return { Dpid(from), { 0x0B, BYTE(slot), 0, BYTE(by), 0, BYTE(amount), BYTE(amount >> 8), 0, BYTE(kind) } };
}
static Message Attach(int from, int slot, int carrier) { return { Dpid(from), { 0x0A, BYTE(slot), 0, BYTE(carrier), 0, BYTE(carrier ? 0 : 0xFF), 1 } }; }

static World Make(std::initializer_list<std::pair<const int, Unit>> units) { World w; w.units = units; return w; }
static Unit Of(int owner, int hp = 3000, float left = 0, int carrier = 0, int hitBy = 0)
{
	Unit u;
	u.owner = owner; u.hp = hp; u.left = left; u.carrier = carrier; u.hitBy = hitBy;
	return u;
}

// ---- the tests ----

// The bug itself, on code nobody has touched. If this fails, the rest of the test proves nothing.
static void TheBug()
{
	const World above = Make({ { 2, Of(Y) }, { 3, Of(Y, 300, .5f, 2) } });      // the unit in a higher slot than its lab
	Machine leaver(above, L, false), owner(above, Y, false);
	const auto sent = leaver.Quit();
	CHECK(Show(sent) == "hit(3 kind 6) detach(3) ", "a stock leaver sends %s", Show(sent).c_str());
	owner.Take(sent);
	CHECK(owner.Dying(3) && owner.State(2) == "alive, 3000 HP, in 0", "a stock owner ends with %s", owner.States(above).c_str());

	const World below = Make({ { 2, Of(Y, 300, .5f, 3) }, { 3, Of(Y) } });
	Machine leaver2(below, L, false), owner2(below, Y, false);
	owner2.Take(leaver2.Quit());
	CHECK(owner2.State(2) == "alive, 300 HP, in 0", "below its lab: %s", owner2.State(2).c_str());
	owner2.Kill(3, 1);
	CHECK(owner2.State(2) == "alive, 300 HP, in 0", "knocked loose, it outlives its lab: %s", owner2.State(2).c_str());
}

// A alone, then B alone, then both, with the unit above and below its lab, for a human and an AI owner.
static void TheFix()
{
	for (int half = 1; half <= 3; ++half)
		for (int lab = 2; lab <= 3; ++lab)
			for (int ai = 0; ai <= 1; ++ai)
			{
				const int unit = 5 - lab;
				World w = Make({ { lab, Of(Y) }, { unit, Of(Y, 300, .5f, lab) } });
				if (ai)
					w.ai = Y, w.host = X;
				Machine leaver(w, L, (half & 1) != 0), owner(w, ai ? X : Y, (half & 2) != 0);
				const auto sent = leaver.Quit();
				const std::string what = std::string(half == 1 ? "A" : half == 2 ? "B" : "A and B") + ", unit " + std::to_string(unit) + (ai ? ", AI" : "");
				if (half & 1)
					CHECK(sent.empty(), "%s: the leaver sends %s", what.c_str(), Show(sent).c_str());
				else
					CHECK(!sent.empty(), "%s: a stock leaver sends nothing", what.c_str());
				CHECK(!leaver.Alive(2) && !leaver.Alive(3), "%s: the teardown left %s", what.c_str(), leaver.States(w).c_str());
				owner.Take(sent);
				CHECK(owner.State(unit) == "alive, 300 HP, in " + std::to_string(lab), "%s: the unit is %s", what.c_str(), owner.State(unit).c_str());
				// and it is no safer than before: its lab dies for real, and late copies of the messages change nothing
				owner.Kill(lab, 1);
				CHECK(owner.Dying(unit), "%s: it outlived its lab: %s", what.c_str(), owner.State(unit).c_str());
				owner.Take(sent);
				owner.Tick(w);
				CHECK(!owner.Alive(unit) && !owner.Alive(lab), "%s: %s", what.c_str(), owner.States(w).c_str());
			}
}

// Whose unit last hit the lab decides which player the engine sends the hit as, and so whether it goes out.
static void WhoHitTheLab()
{
	for (int by : { 0, 7, 8 })
	{
		const World w = Make({ { 2, Of(Y, 3000, 0, 0, by) }, { 3, Of(Y, 300, .5f, 2) }, { 7, Of(L) }, { 8, Of(Z) } });
		Machine stock(w, L, false), fixed(w, L, true);
		const auto before = stock.Quit(), after = fixed.Quit();
		CHECK(std::any_of(before.begin(), before.end(), IsHit) == (by != 8), "last hit by %d: stock sends %s", by, Show(before).c_str());
		CHECK(Show(after) == "death(7) ", "last hit by %d: sends %s", by, Show(after).c_str());
	}
}

// Every order in which the messages of several senders can arrive, each sender's own in order.
static void Orders(const std::vector<std::vector<Message>>& streams, std::vector<size_t>& at, std::vector<Message>& so_far, std::vector<std::vector<Message>>& all)
{
	bool end = true;
	for (size_t s = 0; s < streams.size(); ++s)
	{
		if (at[s] == streams[s].size())
			continue;
		end = false;
		so_far.push_back(streams[s][at[s]++]);
		Orders(streams, at, so_far, all);
		--at[s];
		so_far.pop_back();
	}
	if (end)
		all.push_back(so_far);
}

// Y's unit in X's transport, which Z shoots down with L looking on: Y must end the same with and without the
// fix, in whatever order the messages come and whichever of them are lost.
static void SomebodyElsesTransport()
{
	const World w = Make({ { 2, Of(X) }, { 3, Of(Y, 3000, 0, 2) }, { 8, Of(Z) } });
	World shot = w;
	shot.units[2].hitBy = 8;
	shot.units[2].hp = 0;
	Machine x(shot, X, false), z(shot, Z, false), bystander(shot, L, false);
	std::vector<std::vector<Message>> streams = { x.Kill(2, 1) };
	const auto death = std::find_if(streams[0].begin(), streams[0].end(), IsDeath);
	CHECK(death != streams[0].end(), "X's transport dies without a word: %s", Show(streams[0]).c_str());
	if (death == streams[0].end())
		return;
	streams.push_back(z.Take(*death));
	streams.push_back(bystander.Take(*death));
	std::vector<size_t> at(streams.size());
	std::vector<Message> none;
	std::vector<std::vector<Message>> all;
	Orders(streams, at, none, all);
	int runs = 0, died = 0;
	for (const auto& order : all)
		for (unsigned lost = 0; lost < 1u << order.size(); ++lost)
		{
			std::vector<Message> came;
			for (size_t i = 0; i < order.size(); ++i)
				if (!(lost >> i & 1))
					came.push_back(order[i]);
			Machine stock(w, Y, false), fixed(w, Y, true);
			stock.Take(came);
			fixed.Take(came);
			CHECK(stock.States(w) == fixed.States(w), "%s: stock %s, fixed %s", Show(came).c_str(), stock.State(3).c_str(), fixed.State(3).c_str());
			++runs;
			died += fixed.Dying(3);
		}
	CHECK(died > runs / 2, "the passenger died in %d of %d", died, runs);
	std::printf("a transport shot down with an ally's unit in it: %d arrivals; the unit dies in %d\n", runs, died);
}

// Outside a quit nothing changes, for any cause of death, on the machine where a carrier dies and on those
// that are told: the same messages in the same order, and the same state.
static void RealDeaths()
{
	const World w = Make({ { 2, Of(X) }, { 3, Of(X, 300, .5f, 2) }, { 4, Of(Y, 3000, 0, 2) }, { 5, Of(X, 3000, 0, 6) }, { 6, Of(X, 3000, 0, 0, 8) }, { 8, Of(Z) } });
	for (int carrier : { 2, 6 })
		for (int kind = 0; kind <= 9; ++kind)
		{
			Machine stock(w, X, false), fixed(w, X, true);
			fixed.Take(Hit(Z, 3, 6));              // B has acted here before
			const auto before = stock.Kill(carrier, kind), after = fixed.Kill(carrier, kind);
			CHECK(Same(before, after), "carrier %d dies of %d: stock sends %s, fixed %s", carrier, kind, Show(before).c_str(), Show(after).c_str());
			CHECK(stock.States(w) == fixed.States(w), "carrier %d dies of %d: stock %s, fixed %s", carrier, kind, stock.States(w).c_str(), fixed.States(w).c_str());
			const auto death = std::find_if(before.begin(), before.end(), IsDeath);
			CHECK(death != before.end(), "carrier %d dies of %d without a word", carrier, kind);
			CHECK(Same(stock.Tick(w), fixed.Tick(w)), "carrier %d dies of %d: the deaths of its cargo", carrier, kind);
			for (int me : { Y, Z, L })
			{
				Machine told(w, me, false), toldFixed(w, me, true);
				if (death == before.end())
					break;
				CHECK(Same(told.Take(*death), toldFixed.Take(*death)) && told.States(w) == toldFixed.States(w), "carrier %d dies of %d, told to %c", carrier, kind, kNames[me]);
				// and a slot used again while this machine still has the old carrier in it (0x486241)
				Machine reuse(w, me, false), reuseFixed(w, me, true);
				CHECK(Same(reuse.Kill(carrier, 0), reuseFixed.Kill(carrier, 0)), "carrier %d: slot used again on %c", carrier, kNames[me]);
			}
		}
}

// What B lets through: every message but a kind 6 hit, an attach and a detach, about a unit and a carrier of this machine;
// and the attach when the unit is in another player's transport, which lands on a pad of this machine's (0x411E41).
static void WhatStillCounts()
{
	const World w = Make({ { 2, Of(Y) }, { 3, Of(Y, 3000, 0, 2) }, { 4, Of(Y) }, { 5, Of(X) }, { 6, Of(Y, 3000, 0, 5) }, { 7, Of(Z) }, { 9, Of(X, 3000, 0, 2) } });
	std::vector<Message> messages;
	for (int slot : { 2, 3, 4, 5, 6, 9 })
	{
		for (int kind = 0; kind <= 11; ++kind)
			for (int amount : { 100, 30000 })
				messages.push_back(Hit(Z, slot, kind, amount, kind & 1 ? 7 : 0));
		for (int carrier : { 0, 2, 4, 5, 7 })
			messages.push_back(Attach(Z, slot, carrier));
	}
	const std::string before = Machine(w, Y, true).States(w);
	int kept = 0, refused = 0;
	for (const Message& m : messages)
	{
		Machine stock(w, Y, false), fixed(w, Y, true);
		stock.Take(m);
		fixed.Take(m);
		if (Word(m.data, 1) == 3 && ((IsHit(m) && m.data[8] == 6) || IsDetach(m)))
		{
			CHECK(fixed.State(3) == "alive, 3000 HP, in 2", "%s: %s", Show({ m }).c_str(), fixed.State(3).c_str());
			CHECK(stock.State(3) != fixed.State(3), "%s: harmless in stock too", Show({ m }).c_str());
			++kept;
		}
		else if (m.data[0] == 0x0A && !IsDetach(m) && Word(m.data, 1) != 6 && w.units.at(Word(m.data, 1)).owner == Y && w.units.at(Word(m.data, 3)).owner == Y)
		{
			CHECK(fixed.States(w) == before, "%s: %s", Show({ m }).c_str(), fixed.States(w).c_str());
			++refused;
		}
		else
			CHECK(stock.States(w) == fixed.States(w), "%s from Z on %d: stock %s, fixed %s", Show({ m }).c_str(), Word(m.data, 1), stock.States(w).c_str(), fixed.States(w).c_str());
	}
	CHECK(kept == 3, "%d messages about cargo of our own, not 3", kept);
	CHECK(refused == 6, "%d attaches to carriers of our own, not 6", refused);
	Machine landed(w, Y, true);
	landed.Take(Attach(X, 6, 4));
	CHECK(landed.State(6) == "alive, 3000 HP, in 4", "set down on our pad by another player's transport: %s", landed.State(6).c_str());
	landed.Take(Attach(X, 6, 0));
	CHECK(landed.State(6) == "alive, 3000 HP, in 4", "and on the pad it is ours to let go: %s", landed.State(6).c_str());
}

// Escalation's advanced submarine pens attach some of their frames and drop them a tick later, by a script that runs on
// every machine, so that the owner hears both from each of the others (a recorded game: +133, +211, +259, +321, +326 ms).
// Whatever the order, the frame ends as the owner's own script left it.
static void SubmarinePen()
{
	const std::vector<std::vector<Message>> streams = {
		{ Attach(X, 3, 2), Attach(X, 3, 0) }, { Attach(Z, 3, 2), Attach(Z, 3, 0) }, { Attach(L, 3, 2), Attach(L, 3, 0) } };
	std::vector<size_t> at(streams.size());
	std::vector<Message> so_far;
	std::vector<std::vector<Message>> all;
	Orders(streams, at, so_far, all);
	CHECK(all.size() == 90, "%d orders, not 90", static_cast<int>(all.size()));
	for (int carrier : { 0, 2 })                   // the owner's script has dropped it, or is about to
	{
		const World w = Make({ { 2, Of(Y) }, { 3, Of(Y, 300, .5f, carrier) } });
		const std::string mine = Machine(w, Y, true).State(3);
		for (const auto& order : all)
		{
			Machine stock(w, Y, false), fixed(w, Y, true);
			for (const Message& m : order)
			{
				stock.Take(m);
				fixed.Take(m);
				CHECK(fixed.State(3) == mine, "a pen's frame, the owner's in %d, after %s: %s", carrier, Show(order).c_str(), fixed.State(3).c_str());
			}
			CHECK(stock.State(3) == "alive, 300 HP, in 0", "a pen's frame in stock: %s", stock.State(3).c_str());
		}
	}
}

// A third machine's copy of a unit that B kept: wrong until the owner's next word about it, then right.
static void TheOthersCopies()
{
	const World w = Make({ { 2, Of(Y) }, { 3, Of(Y, 300, .5f, 2) } });
	Machine leaver(w, L, false), owner(w, Y, true), other(w, Z, true);
	const auto sent = leaver.Quit();
	owner.Take(sent);
	other.Take(sent);
	CHECK(other.State(3) == "alive, 0 HP, in 0", "another player's copy: %s", other.State(3).c_str());
	other.Take(Hit(X, 3, 1, 50));
	CHECK(other.State(3) == "alive, 0 HP, in 0", "it can still be hit: %s", other.State(3).c_str());
	owner.Refresh(3, other);
	CHECK(other.State(3) == owner.State(3) && other.State(3) == "alive, 300 HP, in 2", "after the owner's word: %s", other.State(3).c_str());
	CHECK(other.Left(3) > .49f && other.Left(3) < .51f, "after the owner's word: %f left to build", other.Left(3));
}

// Random games: a leaver, three who stay (one of them an AI at times), units in labs and transports of every
// owner. Every mix of machines with and without the fix.
static void Games(int count, unsigned seed)
{
	std::mt19937 rng(seed);
	const auto pick = [&rng](int n) { return static_cast<int>(rng() % n); };
	int killed = 0, loosened = 0, carried = 0;
	for (int game = 0; game < count; ++game)
	{
		World w;
		if (pick(3) == 0)
		{
			w.ai = X;
			w.host = pick(2) ? Y : L;
		}
		for (int slot = 1; slot < kSlots; ++slot)
			if (pick(5))
				w.units[slot] = Of(pick(kPlayers), 1 + pick(5000), pick(2) ? pick(100) / 100.f : 0.f);
		if (w.units.empty())
			continue;
		std::vector<int> slots;
		for (const auto& u : w.units)
			slots.push_back(u.first);
		std::set<int> carriers;
		for (int slot : slots)
		{
			Unit& u = w.units[slot];
			if (pick(4) == 0)
				u.hitBy = slots[pick(static_cast<int>(slots.size()))];
			const int carrier = slots[pick(static_cast<int>(slots.size()))];
			if (carrier != slot && !carriers.count(slot) && !w.units[carrier].carrier && pick(4))
			{
				if (pick(4))
					u.owner = w.units[carrier].owner;
				u.carrier = carrier;
				carriers.insert(carrier);
			}
		}

		Machine stockLeaver(w, L, false), fixedLeaver(w, L, true);
		const std::vector<Message> said[2] = { stockLeaver.Quit(), fixedLeaver.Quit() };
		// A leaves out what is about a unit and a carrier of others, and nothing else.
		std::vector<Message> expected;
		for (const Message& m : said[0])
		{
			const int slot = Word(m.data, 1), carrier = w.units.at(slot).carrier;
			if (IsDeath(m) || w.Ours(L, slot) || w.Ours(L, carrier))
				expected.push_back(m);
		}
		CHECK(Same(said[1], expected), "game %d: a leaver with the fix sends %s, not %s", game, Show(said[1]).c_str(), Show(expected).c_str());
		CHECK(stockLeaver.States(w) == fixedLeaver.States(w), "game %d: the leaver's own state", game);

		for (int me : { X, Y, Z })
		{
			if (me == w.ai)
				continue;
			Machine reference(w, me, false);
			reference.Take(said[0]);
			for (int mix = 0; mix < 4; ++mix)
			{
				const bool a = (mix & 1) != 0, b = (mix & 2) != 0;
				Machine m(w, me, b);
				m.Take(said[a]);
				for (const auto& u : w.units)
				{
					const int slot = u.first, carrier = u.second.carrier;
					const std::string untouched = "alive, " + std::to_string(u.second.hp) + " HP, in " + std::to_string(carrier);
					const std::string now = m.State(slot);
					if (w.Ours(L, slot))
						CHECK(now == "gone", "game %d, %c, mix %d: the leaver's unit %d is %s", game, kNames[me], mix, slot, now.c_str());
					else if (carrier && w.Ours(L, carrier))
						CHECK(now == reference.State(slot), "game %d, %c, mix %d: unit %d of the leaver's transport is %s, stock %s", game, kNames[me], mix, slot,
							now.c_str(), reference.State(slot).c_str());
					else if (!carrier || a || (b && w.Ours(me, slot) && w.Ours(me, carrier)))
						CHECK(now == untouched, "game %d, %c, mix %d: unit %d is %s, was %s", game, kNames[me], mix, slot, now.c_str(), untouched.c_str());
					else if (mix == 0 && w.Ours(me, slot) && w.Ours(me, carrier))
					{
						++carried;
						killed += m.Dying(slot);
						loosened += !m.Dying(slot) && now != untouched;
					}
				}
			}
		}
	}
	CHECK(killed > count / 10 && loosened > count / 10, "stock killed %d and loosened %d: the games don't show the bug", killed, loosened);
	std::printf("%d random games: of %d units their owners were carrying, a stock leaver kills %d and knocks %d loose\n", count, carried, killed, loosened);
}

static LONG WINAPI Crashed(EXCEPTION_POINTERS* e)
{
	std::printf("FAIL: exception %08lX at %08lX, address %08lX\n", e->ExceptionRecord->ExceptionCode, e->ContextRecord->Eip,
		e->ExceptionRecord->NumberParameters > 1 ? static_cast<DWORD>(e->ExceptionRecord->ExceptionInformation[1]) : 0);
	ExitProcess(1);
}

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::puts("usage: leaver_cargo_exe_test TotalA.exe [stock]");
		return 2;
	}
	if (std::strcmp(argv[argc - 1], "child"))
		return ExeImage::Child((std::string(argv[1]) + (argc > 2 ? "\" \"stock" : "")).c_str());
	g_stockOnly = argc > 3;
	if (!MapExe(argv[1]))
	{
		std::puts("can't map the exe");
		return 2;
	}
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	SetUnhandledExceptionFilter(&Crashed);
	TheBug();
	TheFix();
	WhoHitTheLab();
	SomebodyElsesTransport();
	RealDeaths();
	WhatStillCounts();
	SubmarinePen();
	TheOthersCopies();
	Games(3000, 1);
	Patch(false);
	for (const std::string& line : g_log)
		if (line.find("DISABLED") != std::string::npos)
			CHECK(false, "%s", line.c_str());
	std::printf(g_failures ? "%d checks, %d failed\n" : "%d checks: with either half no such unit is touched, and all else is as in stock\n", g_checks, g_failures);
	return g_failures ? 1 : 0;
}
