#include "NetFuzz.h"

#ifdef TADR_NET_FUZZ

#include <cstdio>
#include <cstring>
#include <deque>
#include <random>
#include <string>
#include <vector>
#include "../iddrawsurface.h"
#include "../tafunctions.h"
#include "../tamem.h"

namespace
{
	typedef std::vector<BYTE> Bytes;
	struct Queued { Bytes data; unsigned from, to; };
	std::deque<Queued> g_queue;
	Bytes g_corpus[256][8];
	unsigned g_seen[256];

	bool g_read = false, g_on = false, g_guards = true, g_done = false;
	unsigned g_seed = 1, g_burst = 1, g_count = 5000, g_bad = 60, g_made = 0;
	std::vector<unsigned> g_codes, g_lobby;
	std::mt19937 g_rng;
	FILE* g_log = nullptr;

	unsigned R(unsigned n) { return n ? g_rng() % n : 0; }
	bool Chance(unsigned percent) { return R(100) < percent; }
	template <class T> T Pick(std::initializer_list<T> v) { return *(v.begin() + R(static_cast<unsigned>(v.size()))); }

	std::vector<unsigned> Codes(const char* s)
	{
		std::vector<unsigned> v;
		for (char* end; *s; s = *end ? end + 1 : end) { const unsigned c = strtoul(s, &end, 16); if (end == s) break; v.push_back(c); }
		return v;
	}

	void ReadSettings()
	{
		if (g_read) return;
		g_read = true;
		FILE* f = fopen("netfuzz.txt", "r");
		if (!f) return;
		char line[512];
		while (fgets(line, sizeof(line), f))
		{
			line[strcspn(line, "\r\n")] = 0;
			char* v = strchr(line, '=');
			if (!v) continue;
			*v++ = 0;
			const std::string k = line;
			if (k == "seed") g_seed = atoi(v); else if (k == "guards") g_guards = atoi(v) != 0;
			else if (k == "burst") g_burst = atoi(v); else if (k == "count") g_count = atoi(v);
			else if (k == "bad") g_bad = atoi(v);
			else if (k == "codes") g_codes = Codes(v); else if (k == "lobby") g_lobby = Codes(v);
		}
		fclose(f);
		g_on = true;
		g_rng.seed(g_seed);
		g_log = fopen("netfuzz.log", "w");
		if (g_log) { fprintf(g_log, "seed %u guards %d burst %u count %u\n", g_seed, g_guards, g_burst, g_count); fflush(g_log); }
	}

	TAdynmemStruct* TA() { return *TAmainStruct_PtrPtr; }

	// ---- a freeze: where the game's thread is, told by another thread ----

	volatile DWORD g_beat = 0;               // the last time the dispatcher asked for a message in play
	HANDLE g_gameThread = nullptr;
	struct Commander { bool there, alive; int health; } g_commanders[10] = {};   // at that time

	void Add(std::string& to, const char* format, ...)
	{
		char text[256];
		va_list args;
		va_start(args, format);
		_vsnprintf_s(text, _TRUNCATE, format, args);
		va_end(args);
		to += text;
	}

	// The game asks for messages in every step, so 8 s without one is a freeze, once fuzzing has begun:
	// before that it may still be starting. It is reported only when the game has not come back by the
	// end of the samples.
	void CheckHeaps();

	DWORD WINAPI Watch(LPVOID)
	{
		for (;;)
		{
			Sleep(1000);
			const DWORD beat = g_beat;
			if (!g_made || GetTickCount() - beat < 8000) continue;
			TAdynmemStruct* const ta = TA();
			const int before = ta->GameTime;
			std::string report;
			if (ta->State_GUI_CallBack == 7)                                 // the level is over (0x4996AA)
			{
				CheckHeaps();
				Add(report, "ENDED GameTime %d, end flags %04X, commanders", before, static_cast<WORD>(ta->GameStateMask));
				for (const Commander& c : g_commanders) if (c.there) Add(report, " %s(%d)", c.alive ? "alive" : "dead", c.health);
				Add(report, " after message %u\n", g_made);
				fputs(report.c_str(), g_log);
				fflush(g_log);
				return 0;
			}
			for (int sample = 0; sample < 6; ++sample)
			{
				CONTEXT c = {};
				c.ContextFlags = CONTEXT_FULL;
				DWORD stack[96] = {};
				SIZE_T got = 0;
				SuspendThread(g_gameThread);
				GetThreadContext(g_gameThread, &c);
				ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(c.Esp), stack, sizeof(stack), &got);
				ResumeThread(g_gameThread);
				Add(report, "FROZEN eip=%08lX eax=%08lX ebx=%08lX ecx=%08lX edx=%08lX esi=%08lX edi=%08lX ebp=%08lX callers", c.Eip, c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp);
				for (DWORD v : stack) if (v >= 0x401000 && v < 0x4FB000) Add(report, " %08lX", v);
				report += '\n';
				Sleep(200);
			}
			if (g_beat != beat) continue;
			Add(report, "FROZEN GameTime %d..%d, engine state %d, paused %d\n", before, ta->GameTime, ta->State_GUI_CallBack, ta->IsGamePaused & 1);
			fputs(report.c_str(), g_log);
			fflush(g_log);
			return 0;
		}
	}

	// In play it waits for netfuzz.go, which net_fuzz.py makes once the scenario's units are there.
	bool Go()
	{
		static bool go = false;
		if (!go) go = GetFileAttributesA("netfuzz.go") != INVALID_FILE_ATTRIBUTES;
		return go;
	}

	bool InGame() { return TA() && TA()->State_GUI_CallBack == 6 && TA()->BeginUnitsArray_p; }

	bool FirstOfBlock(unsigned i)
	{
		for (const PlayerStruct& p : TA()->Players) if (p.Units && p.Units == TA()->BeginUnitsArray_p + i) return true;
		return false;
	}
	// A live unit, of `from`'s when own; never a commander, whose death would only end the game.
	unsigned LiveUnit(unsigned from, bool own)
	{
		TAdynmemStruct* ta = TA();
		std::vector<unsigned> live;
		for (unsigned i = 1; i < ta->UnitArraySlots; ++i)
		{
			const UnitStruct* u = ta->BeginUnitsArray_p + i;
			if (!(u->UnitSelected & UnitAlive_State) || FirstOfBlock(i)) continue;
			if (own)
			{
				bool mine = false;
				for (const PlayerStruct& p : ta->Players)
					mine = mine || (p.DirectPlayID == static_cast<int>(from) && p.Units && u >= p.Units && u <= p.UnitsAry_End);
				if (!mine) continue;
			}
			live.push_back(i);
		}
		return live.empty() ? 0 : live[R(static_cast<unsigned>(live.size()))];
	}
	unsigned EdgeIndex()
	{
		const unsigned n = TA()->UnitArraySlots;
		return Pick<unsigned>({ 0, n - 1, n, n + 1, n + R(300), 0x7FFF, 0x8000, 0xFFFE, 0xFFFF, R(0x10000), R(n) });
	}
	unsigned EdgeType()
	{
		const unsigned n = TA()->UNITINFOCount;
		return Pick<unsigned>({ 0, n - 1, n, n + 1, 0x7FFF, 0xFFFF, R(0x10000), 1 + R(n - 1) });
	}
	unsigned EdgeByte() { return Pick<unsigned>({ 0, 1, 2, 3, 4, 5, 10, 0x7F, 0x80, 0xFE, 0xFF, R(256) }); }
	unsigned EdgeDword() { return Pick<unsigned>({ 0, 1, 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFFu, 0xFFFF, 0x10000, g_rng() }); }

	enum Kind { Own, Any, Type, Byte, Word_, Dword_, Player, Place, Weapon, Slot };
	struct Field { BYTE at; Kind kind; };
	struct Shape { unsigned code; std::vector<Field> fields; };
	const std::vector<Shape>& Shapes()
	{
		static const std::vector<Shape> s = {
			{ 0x09, { { 1, Type }, { 3, Own }, { 5, Place } } },
			{ 0x0A, { { 1, Own }, { 3, Any }, { 5, Byte } } },
			{ 0x0B, { { 1, Any }, { 3, Own }, { 5, Word_ }, { 7, Byte }, { 8, Byte } } },
			{ 0x0C, { { 1, Own }, { 3, Dword_ }, { 7, Any }, { 9, Byte }, { 10, Byte } } },
			{ 0x0D, { { 1, Place }, { 0x0D, Place }, { 0x19, Weapon }, { 0x1A, Byte }, { 0x1B, Word_ }, { 0x1D, Word_ }, { 0x1F, Any }, { 0x21, Own }, { 0x23, Slot } } },
			{ 0x0F, { { 1, Byte }, { 2, Word_ }, { 4, Word_ } } },
			{ 0x10, { { 1, Own }, { 3, Word_ }, { 5, Byte }, { 6, Dword_ }, { 10, Dword_ } } },
			{ 0x11, { { 1, Own }, { 3, Byte } } },
			{ 0x12, { { 1, Own }, { 3, Own } } },
			{ 0x13, { { 1, Byte }, { 2, Dword_ } } },
			{ 0x14, { { 1, Own }, { 3, Player }, { 7, Place } } },
		};
		return s;
	}

	void Put(Bytes& m, unsigned at, unsigned value, unsigned size) { for (unsigned i = 0; i < size && at + i < m.size(); ++i) m[at + i] = static_cast<BYTE>(value >> 8 * i); }

	void Fill(Bytes& m, const Field& f, bool bad, unsigned from)
	{
		TAdynmemStruct* ta = TA();
		switch (f.kind)
		{
		case Own: case Any: Put(m, f.at, bad ? EdgeIndex() : LiveUnit(from, f.kind == Own), 2); break;
		case Type: Put(m, f.at, bad ? EdgeType() : 1 + R(ta->UNITINFOCount - 1), 2); break;
		case Byte: Put(m, f.at, bad ? EdgeByte() : R(4), 1); break;
		case Slot: Put(m, f.at, bad ? EdgeByte() : R(3), 1); break;
		case Word_: Put(m, f.at, bad ? EdgeDword() : R(200), 2); break;
		case Dword_: Put(m, f.at, bad ? EdgeDword() : R(200), 4); break;
		case Player:
		{
			const PlayerStruct& p = ta->Players[R(2)];
			Put(m, f.at, bad ? EdgeDword() : p.DirectPlayID, 4);
			break;
		}
		case Place:
		{
			const unsigned u = LiveUnit(from, false);
			const BYTE* at = reinterpret_cast<const BYTE*>(&ta->BeginUnitsArray_p[u].XPos__);
			for (unsigned i = 0; i < 12 && f.at + i < m.size(); ++i) m[f.at + i] = at[i];
			if (bad) Put(m, f.at + 4 * R(3), EdgeDword(), 4);
			break;
		}
		case Weapon:
		{
			unsigned id = R(256);
			const UnitStruct* u = ta->BeginUnitsArray_p + LiveUnit(from, true);
			const WeaponStruct* w = u->WeaponSlots[0].Weapon;
			if (!bad && w >= ta->Weapons && w < ta->Weapons + 256) id = static_cast<unsigned>(w - ta->Weapons);
			Put(m, f.at, id, 1);
			break;
		}
		}
	}

	bool FromShape(Bytes& m, unsigned code, unsigned from)
	{
		for (const Shape& s : Shapes())
		{
			if (s.code != code) continue;
			m.assign(PacketSizeTable[code] & 0xFFFF, 0);
			if (m.empty()) return false;
			m[0] = static_cast<BYTE>(code);
			const bool bad = Chance(g_bad);
			const unsigned first = bad ? R(static_cast<unsigned>(s.fields.size())) : 99, second = bad && Chance(25) ? R(static_cast<unsigned>(s.fields.size())) : 99;
			for (unsigned i = 0; i < s.fields.size(); ++i) Fill(m, s.fields[i], i == first || i == second, from);
			return true;
		}
		return false;
	}

	// tdraw's own ExtraWeaponFired (WeaponFiredExt.h): a shot of weapon 4 to 16, in a chat. In --codes and
	// --lobby it is 533: 0x33 in a 0x05.
	const unsigned kExtraShot = 0x533;
	bool FromExtraShot(Bytes& m, unsigned from, bool game)
	{
		Bytes shot(0x24, 0);
		if (game) { if (!FromShape(shot, 0x0D, from)) return false; }
		else for (BYTE& b : shot) b = static_cast<BYTE>(EdgeByte());
		if (shot[0x23] < 3 && !Chance(20)) shot[0x23] = static_cast<BYTE>(3 + R(14));
		m.assign(65, 0);
		m[0] = 0x05; m[2] = 0x33; Put(m, 3, 65, 2);
		Put(m, 5, Chance(80) ? shot[0x19] : EdgeDword(), 2);
		memcpy(&m[7], shot.data(), 0x24);
		return true;
	}

	void SetBits(Bytes& m, unsigned bit, unsigned value, unsigned n)
	{
		for (unsigned i = 0; i < n && (bit + i) / 8 < m.size(); ++i)
			m[(bit + i) / 8] = static_cast<BYTE>((m[(bit + i) / 8] & ~(1 << (bit + i) % 8)) | ((value >> i & 1) << (bit + i) % 8));
	}

	// A real message of this kind seen before, with a few things changed.
	bool FromCorpus(Bytes& m, unsigned code)
	{
		if (!g_seen[code]) return false;
		m = g_corpus[code][R(g_seen[code] < 8 ? g_seen[code] : 8)];
		if (m.size() < 2) return false;
		if (code == 0x2C && m.size() >= 11)
		{
			for (unsigned k = 1 + R(3); k; --k)
				switch (R(6))
				{
				case 0: SetBits(m, 56, EdgeIndex(), 16); break;                       // the first entry's slot
				case 1: SetBits(m, 72, EdgeType(), TA()->UNITINFOCount_SignificantBitsCount); break;
				case 2: Put(m, 3, EdgeDword(), 4); break;                              // GameTime
				case 3: m.resize(9 + R(static_cast<unsigned>(m.size()) - 8)); Put(m, 1, static_cast<unsigned>(m.size()), 2); break;
				default: { const unsigned b = 56 + R(static_cast<unsigned>(m.size()) * 8 - 56); m[b / 8] ^= 1 << b % 8; }
				}
			return true;
		}
		for (unsigned k = 1 + R(3); k; --k)
		{
			const unsigned at = 1 + R(static_cast<unsigned>(m.size()) - 1);
			if (Chance(50)) Put(m, at, EdgeByte(), 1); else Put(m, at, EdgeDword(), Pick<unsigned>({ 2, 4 }));
		}
		if (code == 0x20 && m.size() >= 0xBA && Chance(60))
		{
			if (Chance(30)) memset(&m[1], 'M', 0x80);                                  // a map name without an end
			if (Chance(40)) m[1 + 0x95] = static_cast<BYTE>(EdgeByte());
			if (Chance(40)) m[1 + 0x96] = static_cast<BYTE>(EdgeByte());
			if (Chance(40)) Put(m, 1 + 0xA5, EdgeDword(), 2);
		}
		return true;
	}

	// DirectPlay's own messages, new name (103) and new data (102). They hold pointers, to memory kept here.
	bool FromSystem(Bytes& m, unsigned code, unsigned from)
	{
		static char names[16][256];
		static BYTE data[16][256];
		static unsigned n;
		const unsigned k = n++ % 16;
		if (code == 0x103)
		{
			const unsigned length = Pick<unsigned>({ 0, 1, 28, 29, 30, 31, 59, 60, 100, 200 });
			memset(names[k], 'N', length); names[k][length] = 0;
			m.assign(0x1C, 0);
			Put(m, 0, 0x103, 4); Put(m, 4, 1, 4); Put(m, 8, from, 4); Put(m, 0x0C, 16, 4);
			Put(m, 0x14, Chance(15) ? 0 : reinterpret_cast<DWORD>(names[k]), 4);
			Put(m, 0x18, Chance(15) ? 0 : reinterpret_cast<DWORD>(names[k]), 4);
			return true;
		}
		if (code != 0x102) return false;
		const unsigned length = Pick<unsigned>({ 0, 1, 100, 184, 185, 200 });
		for (BYTE& b : data[k]) b = static_cast<BYTE>(EdgeByte());
		m.assign(0x14, 0);
		Put(m, 0, 0x102, 4); Put(m, 4, 1, 4); Put(m, 8, from, 4);
		Put(m, 0x0C, length ? reinterpret_cast<DWORD>(data[k]) : 0, 4); Put(m, 0x10, length, 4);
		return true;
	}

	void CheckHeaps()
	{
		HANDLE heaps[64];
		const DWORD n = GetProcessHeaps(64, heaps);
		for (DWORD i = 0; i < n && i < 64; ++i)
			if (!HeapValidate(heaps[i], 0, nullptr))
			{
				fprintf(g_log, "HEAP DAMAGED: heap %lu, found after message %u\n", i, g_made);
				fflush(g_log);
				g_done = true;
				return;
			}
	}

	void Make(unsigned from, unsigned to)
	{
		const bool game = InGame();
		const std::vector<unsigned>& codes = game ? g_codes : g_lobby;
		if (codes.empty() || (game && !Go())) return;
		if (!game && TA()->State_GUI_CallBack == 5) return;                          // loading
		const unsigned code = codes[R(static_cast<unsigned>(codes.size()))];
		Queued q = { Bytes(), from, to };
		if (code == kExtraShot) { if (!FromExtraShot(q.data, from, game)) return; }
		else if (code >= 0x100) { if (!FromSystem(q.data, code, from)) return; q.from = 0; }
		else if (!(game && FromShape(q.data, code, from)) && !FromCorpus(q.data, code))
		{
			const unsigned length = PacketSizeTable[code] & 0xFFFF;
			if (code == 0x2C || length < 2) return;
			q.data.assign(length, 0);
			for (BYTE& b : q.data) b = static_cast<BYTE>(EdgeByte());
			q.data[0] = static_cast<BYTE>(code);
		}
		++g_made;
		if (g_log)
		{
			fprintf(g_log, "%u t=%d %03X", g_made, game ? TA()->GameTime : -1, code);
			for (size_t i = 0; i < q.data.size() && i < 200; ++i) fprintf(g_log, " %02X", q.data[i]);
			fputc('\n', g_log);
			fflush(g_log);                                                           // before the game sees it
			if (g_made % 250 == 0) CheckHeaps();
			if (g_made >= g_count && !g_done) { CheckHeaps(); g_done = true; fprintf(g_log, "DONE %u\n", g_made); fflush(g_log); }
		}
		g_queue.push_back(q);
	}
}

namespace NetFuzz
{
	static bool Active() { ReadSettings(); return g_on; }

	bool GuardsOn() { ReadSettings(); return g_guards; }

	bool Pending(HAPINETStruct* net, BYTE* buffer, DWORD* size)
	{
		if (!Active()) return false;
		if (InGame())
		{
			if (!g_beat && g_log)
			{
				DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_gameThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
				CloseHandle(CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr));
			}
			g_beat = GetTickCount() | 1;
			for (int i = 0; i < 10; ++i)
			{
				const UnitStruct* const first = TA()->Players[i].Units;      // the commander: a level creates it first
				if (!first) continue;
				g_commanders[i].alive = (first->UnitSelected & UnitAlive_State) != 0 && first->Health > 0;
				g_commanders[i].health = first->Health;
				g_commanders[i].there = g_commanders[i].there || g_commanders[i].alive;
			}
		}
		if (g_queue.empty()) return false;
		const Queued q = g_queue.front();
		g_queue.pop_front();
		if (q.data.size() > *size) return false;
		memcpy(buffer, q.data.data(), q.data.size());
		*size = static_cast<DWORD>(q.data.size());
		net->fromDpid = q.from;
		net->toDpid = q.to;
		return true;
	}

	// The real message goes on first, unchanged; what is made from it follows.
	void OnMessage(HAPINETStruct* net, const BYTE* buffer, DWORD size)
	{
		if (!Active() || net->fromDpid == 0 || size == 0) return;
		const BYTE code = buffer[0];
		g_corpus[code][g_seen[code]++ % 8].assign(buffer, buffer + size);
		if (g_done) return;
		for (unsigned i = 0; i < g_burst && !g_done; ++i) Make(net->fromDpid, net->toDpid);
	}
}
#endif
