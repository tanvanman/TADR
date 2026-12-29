// CobVm's offline test: CobVm.cpp as the DLL builds it, run on the engine's object layout with every
// block it may touch -- the object, the statics, the animation, the model, a deep program's extension,
// the records past the engine's eight, the script file -- flush against a page that faults, so a read
// or a write one byte outside a block is caught where it happens. Every call runs twice from the same
// state: as the object would run it (FAST while it is covered by the proof) and forced EXACT. The two
// must leave the same bytes and make the same calls out. Windows only: VirtualAlloc guard pages and
// structured exceptions.
//
// It builds CobVm.cpp alone, so CobInterpreter.cpp -- the engine hooks, the unit-id bound, the script
// file's lifetime across the engine's read and release, the refused-type gate -- is not exercised here;
// the in-game VERIFY build and the game runs cover it.
//
//   cobvm_test                       the fixed run: the same cases every time; exit 1 on a finding
//   cobvm_test fuzz SECONDS [SEED]   random cases from SEED (else from the clock) for SECONDS
//   cobvm_test repro MODE SEED [more|eight]   one case, verbose (MODE: gen asis load scribble), on
//                                    more than the engine's eight records or on them (else by the seed,
//                                    as fuzz does)
//     --corpus DIR   also every .cob file under DIR, a mod's scripts you extracted yourself (fuzz and
//                    repro only: the fixed run uses its own files, the same every time)
//     --out DIR      write the file of each finding there
//
// A FINDING is a fault, a write beside a block, FAST and EXACT disagreeing, a stopped thread in a
// program the proof covers, an effect made at a piece the model lacks, a file Loadable() accepts whose
// relocation writes outside it or whose names leave it, a file built broken that Loadable() accepts, or
// a call that never returns from Load(); and, before any case, CobVm's instruction shapes differing from
// the table here (kOps), either way. A thread that loops without sleeping ends its case, which is
// counted, not a finding, whichever comes first: a watchdog, once the call has run kRunHangMs (20 ms) of
// the worker's CPU time, or CobVm's own limit (kMostJumpsBack), which a fast machine reaches before
// that. A worker blocked for kWallMs (60 s) of wall time is ended too. So the timing decides how long a
// looping case runs, never whether the run passes; only
// a Load() ended that way -- kLoadHangMs of CPU, far past any file's load, or blocked kWallMs -- is a
// finding.
//
// THE INPUTS are made here, so the test needs no game files: unit-like scripts written with Cob (THE
// BUILT FILES); the walker with one word made wrong (kVariants), which loads and, but for an unknown
// opcode, runs EXACT; the walker with its header made wrong (kBroken), which Loadable() must refuse,
// or odd but whole (kAccepted), which it must load; and random programs from Generate(). The modes:
//   gen        a random program (now and then with its header broken too)
//   asis       a built file, unchanged
//   load       a built file with its header, tables or code broken at random
//   scribble   a built file, its records written between calls as a saved game or the engine's
//              interpreter would leave them
//   ... more   (fixed run) the same cases again on objects with 10, 12 or 36 thread records, MORE
//              THREADS in CobVm.h; the runs before it have the engine's eight
//   sweep      (fixed run) every script of every pool file started, run and queried, a benign host:
//              a case a script, on the file's one load
#include "../CobVm.cpp"

#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace CobVm;

namespace
{

// ---------------------------------------------------------------- rng
struct Rng
{
	uint64_t s;
	explicit Rng(uint64_t seed = 1) : s(seed) {}
	uint64_t next()
	{
		s += 0x9E3779B97F4A7C15ull;
		uint64_t z = s;
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return z ^ (z >> 31);
	}
	uint32_t u32() { return (uint32_t)next(); }
	uint32_t below(uint32_t n) { return n ? (uint32_t)(next() % n) : 0; }
	bool pct(unsigned p) { return below(100) < p; }
};

const int32_t kExt[] = { 0, 1, -1, 2, 3, 4, 5, 7, 8, 31, 32, 33, 34, 63, 64, 127, 128, 129, -2, -3, -4, -31, -32, -33,
	0x7FFFFFFF, INT_MIN, 0x7FFFFFFE, (int32_t)0x80000001, 0x10000, 0xFFFF, 0x8000, 0x7FFF, -0x8000, 1000, -1000,
	30, 0x40000000, (int32_t)0xC0000000, 0x3FFFFFFF, 0x20000000, 65536 * 30, 182, 0x1000, 0x3FFF, (int32_t)0xFFFF0000 };
int32_t Extreme(Rng& r)
{
	switch (r.below(5))
	{
	case 0: case 1: return kExt[r.below(sizeof kExt / sizeof *kExt)];
	case 2: return (int32_t)r.u32();
	case 3: return (int32_t)r.below(80) - 20;
	default: return (int32_t)r.below(200000) - 50000;
	}
}

// ---------------------------------------------------------------- opcodes
// Every opcode the runner implements, stated here apart from CobVm.cpp (the engine's runner from
// 0x4B0E8F): its word, its length, the stack words it pops and pushes, whether it names a piece and an
// axis. The generator lays code out by CobVm's ShapeOf(); CheckShapes() holds that to this table first,
// so a wrong shape cannot pass because the generator agrees with it.
struct OpShape { const char* name; uint32_t word; unsigned len, need, put, piece, axis; };
const OpShape kOps[] = {
	{ "MOVE",      0x10001000u, 3, 2, 0, 1, 1 }, { "TURN",      0x10002000u, 3, 2, 0, 1, 1 }, { "SPIN",      0x10003000u, 3, 2, 0, 1, 1 },
	{ "STOP_SPIN", 0x10004000u, 3, 1, 0, 1, 1 }, { "SHOW",      0x10005000u, 2, 0, 0, 1, 0 }, { "HIDE",      0x10006000u, 2, 0, 0, 1, 0 },
	{ "CACHE",     0x10007000u, 2, 0, 0, 1, 0 }, { "DONT_CACHE", 0x10008000u, 2, 0, 0, 1, 0 }, { "POPS2",     0x10009000u, 2, 2, 0, 1, 0 },
	{ "NOP_PIECE", 0x1000A000u, 2, 0, 0, 1, 0 }, { "MOVE_NOW",  0x1000B000u, 3, 1, 0, 1, 1 }, { "TURN_NOW",  0x1000C000u, 3, 1, 0, 1, 1 },
	{ "SHADE",     0x1000D000u, 2, 0, 0, 1, 0 }, { "DONT_SHADE", 0x1000E000u, 2, 0, 0, 1, 0 }, { "EMIT_SFX",  0x1000F000u, 2, 1, 0, 1, 0 },
	{ "WAIT_TURN", 0x10011000u, 3, 0, 0, 1, 1 }, { "WAIT_MOVE", 0x10012000u, 3, 0, 0, 1, 1 }, { "SLEEP",     0x10013000u, 1, 1, 0, 0, 0 },
	{ "PUSH",      0x10021000u, 2, 0, 1, 0, 0 }, { "LOCAL",     0x10022000u, 1, 0, 1, 0, 0 }, { "POP",       0x10023000u, 2, 1, 0, 0, 0 },
	{ "POP_STACK", 0x10024000u, 1, 1, 0, 0, 0 }, { "ADD",       0x10031000u, 1, 2, 1, 0, 0 }, { "SUB",       0x10032000u, 1, 2, 1, 0, 0 },
	{ "MUL",       0x10033000u, 1, 2, 1, 0, 0 }, { "DIV",       0x10034000u, 1, 2, 1, 0, 0 }, { "AND",       0x10035000u, 1, 2, 1, 0, 0 },
	{ "OR",        0x10036000u, 1, 2, 1, 0, 0 }, { "XOR",       0x10037000u, 1, 2, 1, 0, 0 }, { "NOT",       0x10038000u, 1, 1, 1, 0, 0 },
	{ "RAND",      0x10041000u, 1, 2, 1, 0, 0 }, { "GET_UNIT",  0x10042000u, 1, 1, 1, 0, 0 }, { "GET",       0x10043000u, 1, 5, 1, 0, 0 },
	{ "CARGO",     0x10044000u, 1, 1, 1, 0, 0 }, { "CARRIER",   0x10045000u, 1, 0, 1, 0, 0 }, { "LT",        0x10051000u, 1, 2, 1, 0, 0 },
	{ "LE",        0x10052000u, 1, 2, 1, 0, 0 }, { "GT",        0x10053000u, 1, 2, 1, 0, 0 }, { "GE",        0x10054000u, 1, 2, 1, 0, 0 },
	{ "EQ",        0x10055000u, 1, 2, 1, 0, 0 }, { "NE",        0x10056000u, 1, 2, 1, 0, 0 }, { "LAND",      0x10057000u, 1, 2, 1, 0, 0 },
	{ "LOR",       0x10058000u, 1, 2, 1, 0, 0 }, { "LXOR",      0x10059000u, 1, 2, 1, 0, 0 }, { "LNOT",      0x1005A000u, 1, 1, 1, 0, 0 },
	{ "START",     0x10061000u, 3, 0, 0, 0, 0 }, { "CALL",      0x10062000u, 3, 0, 0, 0, 0 }, { "FRAME",     0x10063000u, 3, 0, 0, 0, 0 },
	{ "JUMP",      0x10064000u, 2, 0, 0, 0, 0 }, { "RETURN",    0x10065000u, 1, 0, 0, 0, 0 }, { "JUMP_ZERO", 0x10066000u, 2, 1, 0, 0, 0 },
	{ "SIGNAL",    0x10067000u, 1, 1, 0, 0, 0 }, { "MASK",      0x10068000u, 1, 1, 0, 0, 0 }, { "EXPLODE",   0x10071000u, 2, 1, 0, 1, 0 },
	{ "SET",       0x10082000u, 1, 2, 0, 0, 0 }, { "ATTACH",    0x10083000u, 1, 3, 0, 0, 0 }, { "DROP",      0x10084000u, 1, 1, 0, 0, 0 },
};
const unsigned kNOps = sizeof kOps / sizeof *kOps;
bool CheckShapes()
{
	bool ok = true;
	for (const OpShape& o : kOps)
	{
		const Shape sh = ShapeOf(o.word);
		if (sh.length != o.len || sh.need != o.need || sh.put != o.put || sh.piece != !!o.piece || sh.axis != !!o.axis || sh.terminal)
		{
			printf("FINDING SHAPE %s: CobVm's ShapeOf gives length %u, pops %u, pushes %u, piece %d, axis %d, terminal %d\n",
				o.name, sh.length, sh.need, sh.put, sh.piece, sh.axis, sh.terminal);
			ok = false;
		}
	}
	// and every other kind is terminal: a word the runner does not know kills its thread
	for (uint32_t k = 0; k < 512; ++k)
	{
		const uint32_t word = (k & 256 ? 0x10000000u : 0) | (k & 255) << 12;
		bool known = false;
		for (const OpShape& o : kOps) known |= o.word == word;
		if (!known && !ShapeOf(word).terminal)
		{
			printf("FINDING SHAPE %08x: CobVm's ShapeOf runs a word the runner kills\n", word);
			ok = false;
		}
	}
	return ok;
}
const uint32_t AX_X = 0, AX_Y = 1, AX_Z = 2;

// ---------------------------------------------------------------- a script file, written in code
uint32_t Rd(const std::vector<unsigned char>& b, size_t off) { uint32_t v = 0; if (off + 4 <= b.size()) memcpy(&v, &b[off], 4); return v; }
void Wr(std::vector<unsigned char>& b, size_t off, uint32_t v) { if (off + 4 <= b.size()) memcpy(&b[off], &v, 4); }

// The header's words, by offset (tamem.h's CobHeader).
const unsigned H_SCRIPTS = offsetof(CobHeader, MethodCount), H_PIECES = offsetof(CobHeader, PieceCount),
	H_WORDS = offsetof(CobHeader, BytecodeLength), H_STATICS = offsetof(CobHeader, StaticVariablesCount),
	H_SOUNDS = offsetof(CobHeader, SoundCount), H_ENTRIES = offsetof(CobHeader, MethodEntryPoints),
	H_SCRIPT_NAMES = offsetof(CobHeader, MethodNameOffsets), H_PIECE_NAMES = offsetof(CobHeader, PieceNameOffsets),
	H_CODE = offsetof(CobHeader, ByteCodeStart), H_SOUND_TABLE = offsetof(CobHeader, Sounds), H_BYTES = sizeof(CobHeader);

// A script file as a compiler lays one out: the header, the code, a zero word past it (`terminal`), the
// entries, the script and piece name offsets, the sound table, then the names.
struct Cob
{
	std::vector<uint32_t> code, entries;
	std::vector<std::string> scripts, pieces;
	uint32_t statics = 0, sounds = 0;
	bool terminal = true;

	void Script(const char* name) { entries.push_back(Here()); scripts.push_back(name); }
	uint32_t Here() const { return (uint32_t)code.size(); }
	void Op(uint32_t w) { code.push_back(w); }
	void Op(uint32_t w, uint32_t a) { code.push_back(w); code.push_back(a); }
	void Op(uint32_t w, uint32_t a, uint32_t b) { code.push_back(w); code.push_back(a); code.push_back(b); }
	void Push(int32_t v) { Op(OP_PUSH | 1, (uint32_t)v); }
	void PushLocal(uint32_t i) { Op(OP_PUSH | 2, i); }
	void PopLocal(uint32_t i) { Op(OP_POP | 2, i); }
	void PushStatic(uint32_t i) { Op(OP_PUSH | 4, i); }
	void PopStatic(uint32_t i) { Op(OP_POP | 4, i); }
	// A jump whose target is set later by Land(): the operand's word.
	uint32_t Jump(uint32_t op, uint32_t to = 0) { Op(op, to); return Here() - 1; }
	void Land(uint32_t operand) { code[operand] = Here(); }
	void Sleep(int32_t ms) { Push(ms); Op(OP_SLEEP); }
	void Return(int32_t v = 0) { Push(v); Op(OP_RETURN); }
	// turn/move PIECE to AXIS TARGET speed SPEED: the target is popped first
	void Turn(uint32_t piece, uint32_t axis, int32_t target, int32_t speed) { Push(speed); Push(target); Op(OP_TURN, piece, axis); }
	void Move(uint32_t piece, uint32_t axis, int32_t target, int32_t speed) { Push(speed); Push(target); Op(OP_MOVE, piece, axis); }
	void Get(int32_t id, int32_t a = 0, int32_t b = 0, int32_t c = 0, int32_t d = 0) { Push(id); Push(a); Push(b); Push(c); Push(d); Op(OP_GET); }
	void Set(int32_t id, int32_t value) { Push(id); Push(value); Op(OP_SET); }
	void Attach(int32_t unit, int32_t piece) { Push(unit); Push(piece); Push(0); Op(OP_ATTACH); }
	void Drop(int32_t unit) { Push(unit); Op(OP_DROP); }

	std::vector<unsigned char> Bytes() const
	{
		const uint32_t S = (uint32_t)scripts.size(), P = (uint32_t)pieces.size();
		uint32_t at = H_BYTES + 4 * Here() + (terminal ? 4 : 0);
		const uint32_t entOff = at; at += 4 * S;
		const uint32_t snOff = at; at += 4 * S;
		const uint32_t pnOff = at; at += 4 * P;
		const uint32_t sndOff = at; at += 8 * sounds;
		std::vector<uint32_t> sname(S), pname(P);
		std::string names;
		for (uint32_t s = 0; s < S; ++s) { sname[s] = at + (uint32_t)names.size(); names += scripts[s]; names.push_back(0); }
		for (uint32_t q = 0; q < P; ++q) { pname[q] = at + (uint32_t)names.size(); names += pieces[q]; names.push_back(0); }
		at += (uint32_t)names.size();
		std::vector<unsigned char> out(at, 0);
		Wr(out, 0, 4); Wr(out, H_SCRIPTS, S); Wr(out, H_PIECES, P); Wr(out, H_WORDS, Here()); Wr(out, H_STATICS, statics);
		Wr(out, H_SOUNDS, sounds); Wr(out, H_ENTRIES, entOff); Wr(out, H_SCRIPT_NAMES, snOff); Wr(out, H_PIECE_NAMES, pnOff);
		Wr(out, H_CODE, H_BYTES); Wr(out, H_SOUND_TABLE, sndOff);
		for (size_t i = 0; i < code.size(); ++i) Wr(out, H_BYTES + 4 * i, code[i]);
		for (uint32_t s = 0; s < S; ++s) { Wr(out, entOff + 4 * s, entries[s]); Wr(out, snOff + 4 * s, sname[s]); }
		for (uint32_t q = 0; q < P; ++q) Wr(out, pnOff + 4 * q, pname[q]);
		for (uint32_t q = 0; q < sounds; ++q) Wr(out, sndOff + 8 * q + 4, S ? sname[0] : 0);
		memcpy(&out[at - names.size()], names.data(), names.size());
		return out;
	}
};

// ---------------------------------------------------------------- THE BUILT FILES
// Unit-like scripts, each pattern one a unit script uses or one a script can be written to do: a walk
// cycle, an aim with signals, a transport, a smoke loop, and the extreme cases -- wild GET, SET, ATTACH
// and DROP words, a START storm, CALL recursion, sleeps and animations at the 32-bit limits, a deep
// stack, a stack past the deepest a deep program may take, locals past a record's 32 words, a START and a
// CALL passing more words than a record holds.
// GET and SET ids (the unit's vtable 0x480770, 0x480B20).
const int32_t ACTIVATION = 1, HEALTH = 4, BUSY = 6, PIECE_XZ = 7, PIECE_Y = 8, UNIT_XZ = 9, UNIT_Y = 10, UNIT_HEIGHT = 11;

Cob Walker()
{
	Cob c;
	enum { BASE, PELVIS, TORSO, GUN, FLARE, LLEG, RLEG };
	c.pieces = { "base", "pelvis", "torso", "gun", "flare", "lleg", "rleg" };
	c.statics = 2;   // 0: moving
	enum { CREATE, WALK, START_MOVING, STOP_MOVING, AIM, FIRE, QUERY, AIM_FROM, KILLED, SMOKE, RESTORE, HIT, SWEET, ACTIVATE };
	c.Script("Create");
	c.Op(OP_HIDE, FLARE); c.Push(0); c.PopStatic(0); c.Op(OP_START, SMOKE, 0); c.Op(OP_START, WALK, 0); c.Return();
	c.Script("Walk");
	{
		const uint32_t top = c.Here();
		c.PushStatic(0);
		const uint32_t idle = c.Jump(OP_JUMP_ZERO);
		c.Turn(LLEG, AX_X, 0x1000, 0x8000); c.Turn(RLEG, AX_X, -0x1000, 0x8000); c.Move(PELVIS, AX_Y, 0x4000, 0x10000);
		c.Op(OP_WAIT_TURN, LLEG, AX_X); c.Op(OP_WAIT_MOVE, PELVIS, AX_Y);
		c.Turn(LLEG, AX_X, -0x1000, 0x8000); c.Turn(RLEG, AX_X, 0x1000, 0x8000); c.Move(PELVIS, AX_Y, 0, 0x10000);
		c.Op(OP_WAIT_TURN, RLEG, AX_X);
		c.Op(OP_JUMP, top);
		c.Land(idle);
		c.Turn(LLEG, AX_X, 0, 0x8000); c.Turn(RLEG, AX_X, 0, 0x8000); c.Sleep(100);
		c.Op(OP_JUMP, top);
	}
	c.Script("StartMoving"); c.Push(1); c.PopStatic(0); c.Return();
	c.Script("StopMoving"); c.Push(0); c.PopStatic(0); c.Return();
	c.Script("AimPrimary");   // (heading, pitch)
	c.Push(2); c.Op(OP_SIGNAL); c.Push(2); c.Op(OP_MASK);
	c.Push(0x8000); c.PushLocal(0); c.Op(OP_TURN, TORSO, AX_Y);
	c.Push(0x6000); c.Push(0); c.PushLocal(1); c.Op(OP_SUB); c.Op(OP_TURN, GUN, AX_X);
	c.Op(OP_WAIT_TURN, TORSO, AX_Y); c.Op(OP_WAIT_TURN, GUN, AX_X);
	c.Op(OP_START, RESTORE, 0); c.Return(1);
	c.Script("FirePrimary");
	c.Op(OP_SHOW, FLARE); c.Push(1024); c.Op(OP_EMIT_SFX, FLARE); c.Sleep(150); c.Op(OP_HIDE, FLARE); c.Return();
	c.Script("QueryPrimary"); c.Push(FLARE); c.PopLocal(0); c.Return();
	c.Script("AimFromPrimary"); c.Push(TORSO); c.PopLocal(0); c.Return();
	c.Script("Killed");       // (severity, corpsetype)
	{
		c.PushLocal(0); c.Push(25); c.Op(OP_LE);
		const uint32_t heavy = c.Jump(OP_JUMP_ZERO);
		c.Push(1); c.PopLocal(1); c.Push(32); c.Op(OP_EXPLODE, BASE); c.Push(33); c.Op(OP_EXPLODE, GUN); c.Return();
		c.Land(heavy);
		c.Push(2); c.PopLocal(1); c.Push(1 | 4 | 8); c.Op(OP_EXPLODE, TORSO); c.Push(4 | 16); c.Op(OP_EXPLODE, GUN); c.Return();
	}
	c.Script("SmokeUnit");
	{
		const uint32_t top = c.Here();
		c.Get(HEALTH); c.Push(65); c.Op(OP_LT);
		const uint32_t skip = c.Jump(OP_JUMP_ZERO);
		c.Push(256 | 2); c.Op(OP_EMIT_SFX, BASE);
		c.Land(skip);
		c.Push(UNIT_XZ); c.Op(OP_GET_UNIT); c.Op(OP_POP_STACK);
		c.Push(100); c.Push(400); c.Op(OP_RAND); c.Op(OP_SLEEP);
		c.Op(OP_JUMP, top);
	}
	c.Script("RestoreAfterDelay");
	c.Push(2); c.Op(OP_MASK); c.Sleep(3000); c.Turn(TORSO, AX_Y, 0, 0x4000); c.Turn(GUN, AX_X, 0, 0x4000); c.Return();
	c.Script("HitByWeapon");  // (anglex, anglez)
	c.Push(0x8000); c.PushLocal(1); c.Op(OP_TURN, BASE, AX_Z); c.Push(0x8000); c.PushLocal(0); c.Op(OP_TURN, BASE, AX_X);
	c.Op(OP_WAIT_TURN, BASE, AX_Z); c.Op(OP_WAIT_TURN, BASE, AX_X);
	c.Turn(BASE, AX_Z, 0, 0x2000); c.Turn(BASE, AX_X, 0, 0x2000); c.Return();
	c.Script("SweetSpot"); c.Push(BASE); c.PopLocal(0); c.Return();
	c.Script("Activate");     // spin TORSO around y-axis speed 0x2000 accelerate 0x100, then stop-spin
	c.Set(ACTIVATION, 1); c.Push(0x100); c.Push(0x2000); c.Op(OP_SPIN, TORSO, AX_Y); c.Push(0x100); c.Op(OP_STOP_SPIN, TORSO, AX_Y);
	c.Return();
	return c;
}

Cob Transport()
{
	Cob c;
	enum { BASE, ARM, LINK };
	c.pieces = { "base", "arm", "link" };
	c.Script("Create"); c.Return();
	c.Script("TransportPickup");   // (unit)
	c.Set(BUSY, 1); c.Push(UNIT_XZ); c.PushLocal(0); c.Push(0); c.Push(0); c.Push(0); c.Op(OP_GET); c.Op(OP_POP_STACK);
	c.Turn(ARM, AX_X, 0x2000, 0x8000); c.Op(OP_WAIT_TURN, ARM, AX_X);
	c.PushLocal(0); c.Push(LINK); c.Push(0); c.Op(OP_ATTACH);
	c.Turn(ARM, AX_X, 0, 0x8000); c.Op(OP_WAIT_TURN, ARM, AX_X); c.Set(BUSY, 0); c.Return();
	c.Script("TransportPickupHidden");
	c.PushLocal(0); c.Push(-1); c.Push(0); c.Op(OP_ATTACH); c.Return();
	c.Script("TransportDrop");     // (unit, position)
	c.Set(BUSY, 1); c.PushLocal(0); c.Op(OP_DROP); c.Set(BUSY, 0); c.Return();
	c.Script("XAttach");
	{
		const uint32_t top = c.Here();
		c.Attach(0x7FFFFFFF, 9999); c.Attach(-1, -1); c.Attach(0, 0); c.Attach(1, 15); c.Attach(2, 0x7FFFFFFF);
		c.Attach(0x7FFF0003, -2); c.Attach(3, 127); c.Attach(4, 128); c.Attach(5, 256 + 2);
		c.Drop(0x7FFFFFFF); c.Drop(-1); c.Drop(0); c.Drop(1); c.Drop(0x10000);
		c.Sleep(211); c.Op(OP_JUMP, top);
	}
	c.Script("XGet");
	{
		const uint32_t top = c.Here();
		const int32_t gets[][5] = { { PIECE_XZ, 9999 }, { PIECE_Y, -5 }, { PIECE_XZ, 0x7FFFFFFF }, { PIECE_Y, 3 },
			{ UNIT_XZ, 0x7FFFFFFF }, { UNIT_Y, -1 }, { UNIT_HEIGHT, 65535 }, { UNIT_XZ, 0 }, { UNIT_Y, 0x12340000 },
			{ 12, INT_MIN }, { 13, 0x7FFFFFFF }, { 14, 0, 0 }, { 15, 0x7FFFFFFF, 0x7FFFFFFF }, { 16, 0x7FFFFFFF },
			{ 16, INT_MIN }, { 17 }, { 0, 1, 2, 3, 4 }, { 19, 9999 }, { 999, 1, 2, 3, 4 }, { 65535, -1, -1, -1, -1 },
			{ -1 }, { 0x7FFFFFFF, 5 } };
		for (const auto& g : gets) { c.Get(g[0], g[1], g[2], g[3], g[4]); c.Op(OP_POP_STACK); }
		c.Sleep(97); c.Op(OP_JUMP, top);
	}
	c.Script("XSet");
	{
		const uint32_t top = c.Here();
		const int32_t sets[][2] = { { ACTIVATION, 0x7FFFFFFF }, { 2, -1 }, { 3, 99 }, { 5, -1 }, { BUSY, 5 }, { 18, 7 },
			{ 19, -9 }, { 20, 2 }, { HEALTH, 0x7FFFFFFF }, { 0, 1 }, { 999, 1 }, { 65535, -1 }, { INT_MIN, 1 } };
		for (const auto& s : sets) c.Set(s[0], s[1]);
		c.Sleep(113); c.Op(OP_JUMP, top);
	}
	c.Script("XCargo");
	c.Op(OP_CARRIER); c.Op(OP_POP_STACK); c.Push(5); c.Op(OP_CARGO); c.Op(OP_POP_STACK);
	c.Push(0x7FFFFFFF); c.Op(OP_CARGO); c.Op(OP_POP_STACK); c.Push(-1); c.Op(OP_GET_UNIT); c.Op(OP_POP_STACK); c.Return();
	return c;
}

Cob Edges()
{
	Cob c;
	enum { BASE, TORSO, LUPARM, RUPARM, LLEG, LFOOT, RFOOT, PELVIS };
	c.pieces = { "base", "torso", "luparm", "ruparm", "lleg", "lfoot", "rfoot", "pelvis" };
	c.statics = 3;
	enum { CREATE, SFX, BOMB, AIM, REC, SL, SL2, AN, WAIT, SIG, MATH, STATICS, FLAGS, KILLED };
	c.Script("Create");
	c.Op(OP_START, SFX, 0); c.Op(OP_START, AN, 0); c.Op(OP_START, WAIT, 0); c.Op(OP_START, SIG, 0); c.Op(OP_START, MATH, 0);
	c.Op(OP_START, SL, 0); c.Return();
	c.Script("XSfx");
	{
		const uint32_t top = c.Here();
		for (int32_t t : { 4095, 6143, 2048 + 255, -1, 0x7FFFFFFF, 4096 + 1, 0, 256, 1024 + 7 }) { c.Push(t); c.Op(OP_EMIT_SFX, TORSO); }
		for (int32_t f : { 0x7FFFFFFF, -1, 0, 32, 1 | 4 | 8 | 16 | 64 }) { c.Push(f); c.Op(OP_EXPLODE, TORSO); }
		c.Push(2); c.Op(OP_EMIT_SFX, PELVIS);
		c.Sleep(307); c.Op(OP_JUMP, top);
	}
	c.Script("XBomb");
	{
		const uint32_t top = c.Here();
		c.Op(OP_START, BOMB, 0); c.Op(OP_START, BOMB, 0); c.Push(1); c.Push(2); c.Op(OP_START, AIM, 2);
		c.Sleep(31); c.Op(OP_JUMP, top);
	}
	c.Script("XAim");   // (heading, pitch)
	c.Push(2); c.Op(OP_SIGNAL); c.Push(2); c.Op(OP_MASK);
	c.Push(0x8000); c.PushLocal(0); c.Op(OP_TURN, TORSO, AX_Y); c.Op(OP_WAIT_TURN, TORSO, AX_Y); c.Return(1);
	c.Script("XRec");   // (n)
	c.PushLocal(0); c.Push(1); c.Op(OP_ADD); c.Op(OP_CALL, REC, 1);
	c.PushLocal(0); c.Push(2); c.Op(OP_ADD); c.Op(OP_CALL, REC, 1);
	c.Sleep(50); c.Push(0); c.Op(OP_START, REC, 1); c.Return();
	c.Script("XSl"); c.Sleep(0x7FFFFFFF); c.Op(OP_START, SL2, 0); c.Return();
	c.Script("XSl2");
	for (int32_t ms : { -1, 0, 1, INT_MIN, 0x7FFFFFFF }) c.Sleep(ms);
	c.Return();
	c.Script("XAn");
	{
		const uint32_t top = c.Here();
		c.Turn(TORSO, AX_Y, 0x7FFFFFFF, 0x7FFFFFFF); c.Turn(TORSO, AX_X, INT_MIN, 1);
		c.Move(PELVIS, AX_Y, 0x7FFFFFFF, 0x7FFFFFFF); c.Move(PELVIS, AX_X, INT_MIN, INT_MIN);
		c.Push(INT_MIN); c.Push(0x7FFFFFFF); c.Op(OP_SPIN, LUPARM, AX_X);    // accelerate, then speed
		c.Push(0); c.Push(INT_MIN); c.Op(OP_SPIN, RUPARM, AX_Z);
		c.Push(0); c.Op(OP_STOP_SPIN, LUPARM, AX_X); c.Push(0x7FFFFFFF); c.Op(OP_STOP_SPIN, RUPARM, AX_Z);
		c.Turn(LLEG, AX_Z, 5, 0); c.Move(LFOOT, AX_Z, 5, 0);
		c.Push(-1); c.Op(OP_TURN_NOW, RFOOT, AX_Y); c.Push(0x7FFFFFFF); c.Op(OP_MOVE_NOW, RFOOT, AX_Y);
		c.Sleep(89); c.Op(OP_JUMP, top);
	}
	c.Script("XWait");
	c.Turn(LLEG, AX_Z, 9000, 0); c.Op(OP_WAIT_TURN, LLEG, AX_Z); c.Move(LLEG, AX_Z, 9000, 0); c.Op(OP_WAIT_MOVE, LLEG, AX_Z);
	c.Return();
	c.Script("XSig");
	{
		const uint32_t top = c.Here();
		c.Push(-1); c.Op(OP_SIGNAL); c.Push(-1); c.Op(OP_MASK); c.Push(0); c.Push(0); c.Op(OP_START, AIM, 2);
		c.Push(0); c.Op(OP_SIGNAL); c.Push(0); c.Op(OP_MASK); c.Push(INT_MIN); c.Op(OP_SIGNAL);
		c.Sleep(13); c.Op(OP_JUMP, top);
	}
	c.Script("XMath");
	{
		c.Op(OP_LOCAL);
		const uint32_t top = c.Here();
		const int32_t pairs[][2] = { { 5, 4 }, { 0x7FFFFFFF, INT_MIN }, { INT_MIN, 0x7FFFFFFF }, { 0, 0 } };
		for (const auto& p : pairs) { c.Push(p[0]); c.Push(p[1]); c.Op(OP_RAND); c.PopLocal(0); }
		const uint32_t ops[] = { OP_DIV, OP_MUL, OP_SUB, OP_ADD, OP_AND, OP_OR, OP_XOR, OP_LT, OP_LE, OP_GT, OP_GE, OP_EQ, OP_NE, OP_LAND, OP_LOR, OP_LXOR };
		const int32_t args[][2] = { { 5, 0 }, { INT_MIN, -1 }, { 0x7FFFFFFF, 0x7FFFFFFF }, { INT_MIN, 1 }, { 0, INT_MIN } };
		for (uint32_t op : ops)
			for (const auto& a : args) { c.Push(a[0]); c.Push(a[1]); c.Op(op); c.PopLocal(0); }
		c.Push(INT_MIN); c.Op(OP_NOT); c.Op(OP_LNOT); c.PopLocal(0);
		c.Sleep(53); c.Op(OP_JUMP, top);
	}
	c.Script("XStatics");
	c.PushStatic(0); c.PushStatic(2); c.Op(OP_ADD); c.PopStatic(1); c.Push(0x7FFFFFFF); c.PopStatic(2); c.Return();
	c.Script("XFlags");
	for (uint32_t p = BASE; p <= PELVIS; ++p)
	{
		c.Op(OP_SHOW, p); c.Op(OP_HIDE, p); c.Op(OP_CACHE, p); c.Op(OP_DONT_CACHE, p); c.Op(OP_SHADE, p); c.Op(OP_DONT_SHADE, p);
		c.Op(OP_NOP_PIECE, p); c.Push(1); c.Push(2); c.Op(OP_POPS2, p);
	}
	c.Return();
	c.Script("Killed");   // (severity, corpsetype)
	c.Push(INT_MIN); c.PopLocal(1); c.Return();
	return c;
}

// `n` nested additions, as a compiler lays out 1 + (1 + (... + 1)): n + 1 pushes, then n adds.
void Nested(Cob& c, unsigned n)
{
	for (unsigned i = 0; i <= n; ++i) c.Push(1);
	for (unsigned i = 0; i < n; ++i) c.Op(OP_ADD);
}

// A file of one piece whose Create starts script 1, `name`: `locals` LOCALs, then a loop of `body` and
// a sleep of `ms`. Scripts added after it are 2 and on.
template <class Body> Cob OneLoop(const char* name, unsigned locals, int32_t ms, Body body)
{
	Cob c;
	c.pieces = { "base" };
	c.Script("Create"); c.Op(OP_START, 1, 0); c.Return();
	c.Script(name);
	for (unsigned i = 0; i < locals; ++i) c.Op(OP_LOCAL);
	const uint32_t top = c.Here();
	body(c);
	c.Sleep(ms); c.Op(OP_JUMP, top);
	return c;
}

// A stack of 100 words, past a record's 32 and inside what a deep program may take (THE DEEP STACK).
Cob Deep()
{
	enum { CREATE, DEEP, DEEP_CALLEE, CALLER };
	Cob c = OneLoop("XDeep", 1, 41, [](Cob& c) { Nested(c, 100); c.PopLocal(0); });
	c.Script("XDeepCallee"); Nested(c, 40); c.Op(OP_RETURN);
	c.Script("XCaller"); c.Op(OP_CALL, DEEP_CALLEE, 0); c.Return();
	return c;
}

// A stack of 200 words: past what a deep program may take, so the program runs EXACT and the thread stops
// where the engine's would write past its record's neighbours.
Cob TooDeep() { return OneLoop("XDeep", 1, 41, [](Cob& c) { Nested(c, 200); c.PopLocal(0); }); }

// 60 locals: a local at index 32 or past is a word of the next record, so the program runs EXACT.
Cob Locals()
{
	return OneLoop("XLocals", 60, 59, [](Cob& c) {
		for (uint32_t i = 0; i < 60; ++i) { c.Push((int32_t)(i * 7919)); c.PopLocal(i); } });
}

// START and CALL with more words than a record holds: the proof refuses the program (Operands(), CobVm.cpp),
// where the engine's runner writes the words past the child's 32 over the next record or past the object.
Cob Args()
{
	enum { CREATE, ARGS, TARGET };
	Cob c = OneLoop("XArgs", 0, 17, [](Cob& c) {
		for (uint32_t argc : { 33u, 36u })
		{
			for (uint32_t i = 0; i < argc; ++i) c.Push((int32_t)i);
			c.Op(OP_START, TARGET, argc);
		}
		for (uint32_t i = 0; i < 34; ++i) c.Push((int32_t)i);
		c.Op(OP_CALL, TARGET, 34); });
	c.Script("XTarget"); c.PushLocal(31); c.PopLocal(0); c.Sleep(5); c.Return();
	return c;
}

// The walker with one word made wrong. Each loads; the proof refuses all but two, which still run
// FAST: the unknown word, which ends its thread as the engine's runner does (0x4B1B60), and a HIDE past
// the pieces, which reaches only the model, through Posed().
struct Variant { const char* name; void (*make)(Cob&); bool fast; };
const Variant kVariants[] = {
	{ "an entry past the code", [](Cob& c) { c.entries[1] = c.Here() + 5; }, false },
	{ "a jump past the code", [](Cob& c) { c.code[c.entries[2] - 1] = 0xFFFFu; }, false },   // Walk's jump back
	{ "a word no opcode", [](Cob& c) { c.code[c.entries[2]] = 0x10099000u; }, true },
	{ "a turned piece past the pieces", [](Cob& c) {          // Walk's first TURN: it indexes the animation
		uint32_t at = c.entries[1];
		while (c.code[at] != OP_TURN) ++at;
		c.code[at + 1] = 50;
	}, false },
	{ "a hidden piece past the pieces", [](Cob& c) { c.code[1] = 50; }, true },   // Create's HIDE: the model only
	{ "a pop from an empty stack", [](Cob& c) { c.code[c.entries[2]] = OP_POP_STACK; c.code[c.entries[2] + 1] = OP_POP_STACK; }, false },
	{ "a local past 32", [](Cob& c) { c.code[c.entries[6] + 3] = 40; }, false },
	{ "a static past the statics", [](Cob& c) { c.code[c.entries[2] + 3] = 9; }, false },
	// the last script loses its RETURN, and the word past the code is not 0 (the first entry is not)
	{ "the last script runs off the end", [](Cob& c) {
		c.terminal = false; c.code.resize(c.code.size() - 3);
		std::swap(c.entries[0], c.entries[1]); std::swap(c.scripts[0], c.scripts[1]); }, false },
	{ "a frame word", [](Cob& c) { c.code[c.entries[2]] = OP_FRAME; }, false },
};
const unsigned kNVariants = sizeof kVariants / sizeof *kVariants;

// The built files, then the walker's variants: each must load, and run FAST, and deep, as it says.
struct Built { std::string name; Cob cob; bool fast; bool deep; };
std::vector<Built> BuiltFiles()
{
	std::vector<Built> b;
	b.push_back({ "walker", Walker(), true, false });
	b.push_back({ "transport", Transport(), true, false });
	b.push_back({ "edges", Edges(), true, false });
	b.push_back({ "deep", Deep(), true, true });
	b.push_back({ "toodeep", TooDeep(), false, false });
	b.push_back({ "locals", Locals(), false, false });
	b.push_back({ "args", Args(), false, false });
	for (const Variant& v : kVariants)
	{
		Cob c = Walker();
		v.make(c);
		b.push_back({ std::string("walker, ") + v.name, c, v.fast, false });
	}
	return b;
}

// The walker's bytes with the header, a table or a name made wrong: Loadable() must refuse each.
struct Breakage { const char* name; void (*make)(std::vector<unsigned char>&); };
const Breakage kBroken[] = {
	{ "no bytes", [](std::vector<unsigned char>& b) { b.clear(); } },
	{ "part of a header", [](std::vector<unsigned char>& b) { b.resize(H_BYTES - 4); } },
	{ "cut inside the code", [](std::vector<unsigned char>& b) { b.resize(H_BYTES + 8); } },
	{ "the last name unterminated", [](std::vector<unsigned char>& b) { b.pop_back(); } },
	{ "scripts 0x7FFFFFFF", [](std::vector<unsigned char>& b) { Wr(b, H_SCRIPTS, 0x7FFFFFFFu); } },
	{ "scripts -1", [](std::vector<unsigned char>& b) { Wr(b, H_SCRIPTS, 0xFFFFFFFFu); } },
	{ "scripts one past the table", [](std::vector<unsigned char>& b) { Wr(b, H_SCRIPTS, (uint32_t)(b.size() - Rd(b, H_SCRIPT_NAMES)) / 4 + 1); } },
	{ "pieces past the most", [](std::vector<unsigned char>& b) { Wr(b, H_PIECES, kMostPieces + 1); } },
	{ "statics past the most", [](std::vector<unsigned char>& b) { Wr(b, H_STATICS, kMostStatics + 1); } },
	{ "code words past the file", [](std::vector<unsigned char>& b) { Wr(b, H_WORDS, (uint32_t)b.size()); } },
	{ "code words 0x40000001 (wraps x4)", [](std::vector<unsigned char>& b) { Wr(b, H_WORDS, 0x40000001u); } },
	{ "entries past the file", [](std::vector<unsigned char>& b) { Wr(b, H_ENTRIES, (uint32_t)b.size()); } },
	{ "entries in the header", [](std::vector<unsigned char>& b) { Wr(b, H_ENTRIES, 0x10); } },
	{ "code in the header", [](std::vector<unsigned char>& b) { Wr(b, H_CODE, 0x10); } },
	{ "code unaligned", [](std::vector<unsigned char>& b) { Wr(b, H_CODE, H_BYTES + 2); } },
	{ "code past the file", [](std::vector<unsigned char>& b) { Wr(b, H_CODE, 0xFFFFFFF0u); } },
	{ "script names over piece names", [](std::vector<unsigned char>& b) { Wr(b, H_PIECE_NAMES, Rd(b, H_SCRIPT_NAMES)); } },
	{ "script names over the entries", [](std::vector<unsigned char>& b) { Wr(b, H_SCRIPT_NAMES, Rd(b, H_ENTRIES)); } },
	{ "a name past the file", [](std::vector<unsigned char>& b) { Wr(b, Rd(b, H_SCRIPT_NAMES), (uint32_t)b.size() + 100); } },
	{ "a name at the file's end", [](std::vector<unsigned char>& b) { Wr(b, Rd(b, H_PIECE_NAMES), (uint32_t)b.size()); } },
	{ "a name in a relocated table", [](std::vector<unsigned char>& b) { Wr(b, Rd(b, H_SCRIPT_NAMES), Rd(b, H_PIECE_NAMES)); } },
	{ "a name -1", [](std::vector<unsigned char>& b) { Wr(b, Rd(b, H_SCRIPT_NAMES) + 4, 0xFFFFFFFFu); } },
	{ "sounds past the file", [](std::vector<unsigned char>& b) { Wr(b, H_SOUNDS, 1); Wr(b, H_SOUND_TABLE, (uint32_t)b.size() - 4); } },
	{ "sounds over the script names", [](std::vector<unsigned char>& b) { Wr(b, H_SOUNDS, 2); Wr(b, H_SOUND_TABLE, Rd(b, H_SCRIPT_NAMES) - 4); } },
	{ "sounds -1", [](std::vector<unsigned char>& b) { Wr(b, H_SOUNDS, 0xFFFFFFFFu); } },
};

// The walker's bytes with a layout no compiler makes but nothing in it reaches outside the file: each
// must load. A table with no entries is relocated nowhere and read nowhere, at any offset; a sound
// entry's first word is not relocated, so a name may lie in it.
const Breakage kAccepted[] = {
	{ "no sounds, their table past the file", [](std::vector<unsigned char>& b) { Wr(b, H_SOUNDS, 0); Wr(b, H_SOUND_TABLE, 0xFFFFFFF0u); } },
	{ "no sounds, their table in the header", [](std::vector<unsigned char>& b) { Wr(b, H_SOUNDS, 0); Wr(b, H_SOUND_TABLE, 4); } },
	{ "no statics", [](std::vector<unsigned char>& b) { Wr(b, H_STATICS, 0); } },
	{ "a script name in a sound entry's first word", [](std::vector<unsigned char>& b) {
		b.resize((b.size() + 3) & ~(size_t)3);     // a table is word-aligned
		const uint32_t entry = (uint32_t)b.size();
		b.insert(b.end(), { 'a', 'b', 0, 0, 0, 0, 0, 0 });
		Wr(b, H_SOUNDS, 1); Wr(b, H_SOUND_TABLE, entry); Wr(b, entry + 4, Rd(b, Rd(b, H_SCRIPT_NAMES)));
		Wr(b, Rd(b, H_SCRIPT_NAMES), entry); } },
};

// ---------------------------------------------------------------- guarded blocks
// A block's bytes end flush against a page that faults (or begin flush after one): [guard][data][guard].
// The slack on the other side holds CANARY, checked after each call.
struct Block
{
	const char* name;
	unsigned char* region;
	size_t pages;
	unsigned char* base;
	size_t size;
	bool live;
};
Block* g_reg[32];
int g_nreg;
const unsigned char CANARY = 0xCD;

bool BlockAlloc(Block& b, const char* name, size_t size, int flushEnd)
{
	b.name = name; b.size = size; b.live = false;
	b.pages = (size + 4095) / 4096;
	b.region = (unsigned char*)VirtualAlloc(nullptr, (b.pages + 2) * 4096, MEM_RESERVE, PAGE_NOACCESS);
	if (!b.region) return false;
	if (b.pages && !VirtualAlloc(b.region + 4096, b.pages * 4096, MEM_COMMIT, PAGE_READWRITE)) return false;
	unsigned char* data = b.region + 4096;
	if (b.pages) memset(data, CANARY, b.pages * 4096);
	b.base = flushEnd ? data + b.pages * 4096 - size : data;
	b.live = true;
	if (g_nreg < 32) g_reg[g_nreg++] = &b;
	return true;
}
void BlockFree(Block& b)
{
	if (b.live) VirtualFree(b.region, 0, MEM_RELEASE);
	b.live = false;
}
void BlockProtect(Block& b, DWORD protect)
{
	DWORD old;
	if (b.pages) VirtualProtect(b.region + 4096, b.pages * 4096, protect, &old);
}
// The slack on each side is less than a page, so one page of CANARY covers it.
bool CanaryDirty(const Block& b, long* off)
{
	static unsigned char page[4096];
	if (!page[0]) memset(page, CANARY, sizeof page);
	if (!b.live || !b.pages) return false;
	const unsigned char* data = b.region + 4096;
	const unsigned char* end = data + b.pages * 4096;
	const unsigned char* slack[2][2] = { { data, b.base }, { b.base + b.size, end } };
	for (const auto& s : slack)
	{
		const size_t n = (size_t)(s[1] - s[0]);
		if (!memcmp(s[0], page, n)) continue;
		for (const unsigned char* q = s[0]; q < s[1]; ++q)
			if (*q != CANARY) { *off = (long)(q - b.base); return true; }
	}
	return false;
}
void Classify(uintptr_t a, char* out, size_t n)
{
	for (int i = 0; i < g_nreg; ++i)
	{
		const Block& b = *g_reg[i];
		if (!b.live) continue;
		uintptr_t lead = (uintptr_t)b.region, data = lead + 4096, trail = data + b.pages * 4096;
		if (a >= lead && a < data) { _snprintf_s(out, n, _TRUNCATE, "guard before %s (base%+ld, size 0x%x)", b.name, (long)(a - (uintptr_t)b.base), (unsigned)b.size); return; }
		if (a >= trail && a < trail + 4096) { _snprintf_s(out, n, _TRUNCATE, "guard past %s (base+0x%lx, size 0x%x)", b.name, (unsigned long)(a - (uintptr_t)b.base), (unsigned)b.size); return; }
		if (a >= data && a < trail) { _snprintf_s(out, n, _TRUNCATE, "inside %s data pages (base%+ld, size 0x%x)", b.name, (long)(a - (uintptr_t)b.base), (unsigned)b.size); return; }
	}
	_snprintf_s(out, n, _TRUNCATE, "no block (0x%08lx)", (unsigned long)a);
}

// ---------------------------------------------------------------- faults and the watchdog
// A call runs inside __try. A fault ends it with the fault's record; a call that has not returned
// after g_hangMs of the worker's CPU time is ended by the watchdog thread, which moves the worker's eip
// to HangBail(). The watchdog looks every millisecond (timeBeginPeriod(1)), and a thread's CPU time is
// counted in scheduler ticks, so a looping call costs g_hangMs and up to a tick (about 16 ms) more on
// an idle machine, more where the worker shares its core; the
// worker only writes two words a call, as a kernel event a call would cost more than the calls themselves.
struct Fault { DWORD code; uintptr_t addr, rw, eip; };
Fault g_fault;
volatile LONG g_callSeq;           // odd while a call runs: it moves as each call begins and ends
volatile DWORD g_callStart;        // timeGetTime() as the call began, written before g_callSeq moves
LONG g_callEnd;                    // the even value g_callSeq takes when the running call ends
volatile DWORD g_hangEip;
volatile bool g_hangBlocked;       // the call was ended by kWallMs, not by its CPU time: blocked, starved or unmeasured
HANDLE g_worker;
volatile DWORD g_hangMs;
const DWORD kLoadHangMs = 10000;   // Load() and the relocation: linear in the file; a hang is a finding
// A call: a thread that never sleeps runs until CobVm's limit, 10 million jumps back, which takes about
// as long as this. The slowest call without such a thread takes
// 0.1 ms (MEASURED over the fixed run under Wine, 2026-12-15), so 20 ms ends only a looping one, with
// room for the worker to be scheduled out.
const DWORD kRunHangMs = 20;
const DWORD HANG_CODE = 0xE0000ABCu;

void HangBail() { RaiseException(HANG_CODE, 0, 0, nullptr); for (;;) {} }

int Filter(EXCEPTION_POINTERS* ep)
{
	InterlockedExchange(&g_callSeq, g_callEnd);      // first: the handler body runs outside the watchdog's reach
	g_fault.code = ep->ExceptionRecord->ExceptionCode;
	g_fault.eip = (uintptr_t)ep->ExceptionRecord->ExceptionAddress;
	g_fault.addr = g_fault.rw = 0;
	if (g_fault.code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2)
	{
		g_fault.rw = ep->ExceptionRecord->ExceptionInformation[0];
		g_fault.addr = ep->ExceptionRecord->ExceptionInformation[1];
	}
	if (g_fault.code == HANG_CODE) g_fault.eip = g_hangEip;
	return EXCEPTION_EXECUTE_HANDLER;
}
typedef void (*Thunk)(void*);
bool Guarded(Thunk f, void* ctx)
{
	g_callStart = timeGetTime();
	g_callEnd = InterlockedIncrement(&g_callSeq) + 1;
	bool ok = true;
	__try { f(ctx); InterlockedExchange(&g_callSeq, g_callEnd); }
	__except (Filter(GetExceptionInformation())) { ok = false; }
	return ok;
}
// The worker's CPU time, in ms: a call is ended for what it has run, not for the time a loaded machine
// kept it waiting. main() refuses to run where it cannot be read; a read that fails later gives the
// last one, so the figure never goes back. The watchdog is its only caller.
ULONGLONG CpuMs(HANDLE thread)
{
	static ULONGLONG last;
	FILETIME created, exited, kernel, user;
	if (GetThreadTimes(thread, &created, &exited, &kernel, &user))
		last = ((ULONGLONG)kernel.dwHighDateTime << 32 | kernel.dwLowDateTime) / 10000 +
			((ULONGLONG)user.dwHighDateTime << 32 | user.dwLowDateTime) / 10000;
	return last;
}
// A worker blocked rather than looping spends no CPU: kWallMs of wall time ends it all the same. It is a
// deadlock's bound, not a slow call's, so it is far past any call a loaded machine merely delays.
const DWORD kWallMs = 60000;
// A call is ended once the worker has spent g_hangMs of CPU since the watchdog first saw it, or the call
// has run kWallMs by the wall clock (g_callStart is read after `s`, so it is the start of
// call `s` or of a later one), and only while the sequence, read again with the worker suspended, is
// still `s`. The sequence closes inside the __try or in Filter(), before the handler body, so a worker
// found with it still odd is inside the handler's reach, whether or not the call itself has returned;
// closing is an exchange, so a filter run twice closes once. A call is ended once: `ended`, set only
// when the redirect took, skips it while its HANG_CODE is dispatched, which a second redirect would
// raise inside.
DWORD WINAPI Watchdog(void*)
{
	LONG seen = 0, ended = 0;
	ULONGLONG cpu0 = 0;
	for (;;)
	{
		Sleep(1);
		const LONG s = g_callSeq;
		if (!(s & 1) || s == ended) continue;
		const ULONGLONG cpu = CpuMs(g_worker);
		if (s != seen) { seen = s; cpu0 = cpu; continue; }
		const bool spun = cpu - cpu0 >= g_hangMs;
		if (!spun && timeGetTime() - g_callStart < kWallMs) continue;
		SuspendThread(g_worker);
		if (g_callSeq == s)
		{
			CONTEXT c;
			memset(&c, 0, sizeof c);
			c.ContextFlags = CONTEXT_CONTROL;
			if (GetThreadContext(g_worker, &c))
			{
				g_hangEip = c.Eip;
				g_hangBlocked = !spun;
				c.Esp -= 4;
				*(DWORD*)c.Esp = 0;
				c.Eip = (DWORD)(uintptr_t)&HangBail;
				if (SetThreadContext(g_worker, &c)) ended = s;
			}
		}
		ResumeThread(g_worker);
	}
}

// Which bound ended the last call the watchdog ended.
std::string HangWhy()
{
	char b[80];
	if (g_hangBlocked) _snprintf_s(b, sizeof b, _TRUNCATE, "not done after %u ms of wall time, under %u ms of measured CPU", (unsigned)kWallMs, (unsigned)g_hangMs);
	else _snprintf_s(b, sizeof b, _TRUNCATE, "passed its %u ms CPU bound", (unsigned)g_hangMs);
	return b;
}

// ---------------------------------------------------------------- the host
struct Obj;
struct Call;
int Entry(Obj& o, const Call& c);
bool g_verbose;

// Logs every call out into a hash, which the two runs compare. With `reenterPm` it makes an entry into
// the same object from inside a call out, as TADR's recorder's getters may.
struct MockHost : public Host
{
	Rng rng;
	Obj* obj;
	uint64_t hash;
	uint32_t n, stopped, reenterPm, reentries, excuse, lastStop;
	// The first effect at a piece the model lacks, reported after the guarded call. `unposed` is set
	// last, so a call ended part way through noting one leaves it unset rather than half written.
	uint32_t unposedSlot;
	int unposedPiece;
	bool unposedModel;
	volatile bool unposed;
	bool looped;            // CobVm's limit on jumps back stopped a thread
	bool benign;
	void Log(uint32_t k, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0, uint32_t e = 0, uint32_t f = 0)
	{
		const uint32_t v[7] = { k, a, b, c, d, e, f };
		for (int i = 0; i < 7; ++i) hash = (hash ^ v[i]) * 0x100000001B3ull + 0x9E37;
		++n;
		if (g_verbose && n < 2000) printf("      host %u: %08x %08x %08x %08x %08x %08x\n", k, a, b, c, d, e, f);
	}
	int32_t Value()
	{
		if (benign) return rng.pct(50) ? 0 : (int32_t)rng.below(100);
		switch (rng.below(4))
		{
		case 0: return 0;
		case 1: return (int32_t)rng.below(4);
		default: return Extreme(rng);
		}
	}
	void MaybeReenter();
	int32_t Get(int32_t id, int32_t a, int32_t b, int32_t c, int32_t d) override
	{
		const int32_t v = Value();
		Log(1, id, a, b, c, d, v);
		MaybeReenter();
		return v;
	}
	int32_t Rand(int32_t m) override
	{
		const int32_t v = m < 2 ? 0 : (int32_t)rng.below((uint32_t)m);
		Log(2, m, v);
		return v;
	}
	int32_t Cargo(int32_t id) override { const int32_t v = Value(); Log(3, id, v); MaybeReenter(); return v; }
	int32_t Carrier() override { const int32_t v = Value(); Log(4, v); MaybeReenter(); return v; }
	void Done(uint32_t cb, int32_t v) override { Log(5, cb, v); MaybeReenter(); }
	void Effect(unsigned slot, int32_t a, int32_t b, int32_t c) override
	{
		Log(6, slot, a, b, c);
		CheckPiece(slot, a, b);
		MaybeReenter();
	}
	// An emit, an explode or an ATTACH reaches the host only at a piece the model has, an ATTACH at -1 or
	// an explode with BITMAPONLY on an object with a model (OP_EMIT_SFX, OP_ATTACH): otherwise the engine
	// reads or writes the model at that piece unbounded.
	// It is noted here and reported after the call: inside it the watchdog can end the worker anywhere,
	// and a finding prints and allocates.
	void CheckPiece(unsigned slot, int32_t a, int32_t b);
	void Stopped(uint32_t pc) override;
};

// ---------------------------------------------------------------- calls
enum CK { C_BY_NAME, C_BY_INDEX, C_BY_INDEX_BARE, C_QUERY, C_TICK, C_SAVE, C_LOADGAME, C_OTHER_INTERP };
const char* kCkName[] = { "by_name", "by_index", "by_index_bare", "query", "tick", "save(settle)", "loadgame(scribble)", "other-interp(scribble)" };
struct Call
{
	int kind;
	int script;
	int badName;
	uint32_t cb;
	int now, argc;
	int32_t args[4];
	int32_t io[4];
	int32_t dt;
	uint64_t sub;   // the scribble's seed
};

// An object's blocks; the model and the extension are not live when the case has none.
enum { B_OBJECT, B_STATICS, B_ANIM, B_MODEL, B_DEEP, B_MORE, B_WAITS, kBlocks };

struct Obj
{
	Block blk[kBlocks];
	Schedule sched;
	int depth, cover, forceExact;
	bool stopReported;
	unsigned threads;
	const Program* p;
	MockHost host;
	unsigned char* Base() const { return blk[B_OBJECT].base; }
	int32_t* Ext() const { return blk[B_DEEP].live ? (int32_t*)blk[B_DEEP].base : nullptr; }
	Record* More() const { return blk[B_MORE].live ? (Record*)blk[B_MORE].base : nullptr; }
	Record& Rec(unsigned k) const { return k < kThreads ? *RecordAt(Base(), k) : More()[k - kThreads]; }
	Vm MakeVm()
	{
		Vm v = { Base(), p, &sched, &host, Ext(), More(), blk[B_WAITS].live ? (uint32_t*)blk[B_WAITS].base : nullptr, threads };
		return v;
	}
};

struct Counts
{
	uint64_t cases, loaded, fast, calls, compared, stops, hangs;
	Counts operator-(const Counts& o) const
	{
		return { cases - o.cases, loaded - o.loaded, fast - o.fast, calls - o.calls, compared - o.compared, stops - o.stops, hangs - o.hangs };
	}
};
Counts g_n;

// CobInterpreter.cpp's entry: covered at the first entry, again after another writer, EXACT inside a
// call out of the object.
void CoverObj(Obj& o)
{
	o.cover = 0;
	const Vm vm = o.MakeVm();
	const char* why = Uncovered(vm);
	if (why && !o.sched.exact) HandOver(vm);
	o.sched.exact = why ? 1 : 0;
}

int Entry(Obj& o, const Call& c)
{
	if (o.depth++) { o.cover = 1; o.sched.exact = 1; }
	else if (o.forceExact) o.sched.exact = 1;
	else if (o.cover | o.sched.exact) CoverObj(o);
	const Vm vm = o.MakeVm();
	int r = 0;
	++g_n.calls;
	switch (c.kind)
	{
	case C_BY_NAME:
	{
		int idx = -1;
		if (!c.badName && c.script >= 0 && (uint32_t)c.script < o.p->scripts) idx = Index(*o.p, o.p->names[c.script]);
		else idx = Index(*o.p, "NoSuchScriptName");
		r = Start(vm, idx, c.cb, c.now, 0, nullptr);
		break;
	}
	case C_BY_INDEX: if (c.argc < 0 || c.argc > 4) o.host.excuse |= 4; r = Start(vm, c.script, c.cb, c.now, c.argc, c.args); break;
	case C_BY_INDEX_BARE: r = Start(vm, c.script, c.cb, c.now, 0, nullptr); break;
	case C_QUERY:
	{
		int32_t io[4];
		memcpy(io, c.io, sizeof io);
		r = Query(vm, c.script, io);
		if (r) o.host.Log(8, io[0], io[1], io[2], io[3]);
		break;
	}
	case C_TICK: r = Tick(vm, c.dt); break;
	default: break;
	}
	o.depth--;
	return r;
}

void MockHost::CheckPiece(unsigned slot, int32_t a, int32_t b)
{
	if (slot != VT_EMIT_SFX && slot != VT_EXPLODE && slot != VT_ATTACH) return;
	const Object3doStruct* model = *reinterpret_cast<Object3doStruct* const*>(obj->Base() + kModel);
	const int piece = slot == VT_ATTACH ? (int8_t)(uint8_t)b : a;
	const bool has = model && piece >= 0 && piece < model->NumParts;      // stated here, apart from Posed()
	const bool whole = slot == VT_ATTACH && piece == -1 && model;
	const bool bitmapOnly = slot == VT_EXPLODE && (b & 0x20) && model;    // the engine bounds this one itself
	if (has || whole || bitmapOnly || unposed) return;
	unposedSlot = slot;
	unposedPiece = piece;
	unposedModel = model != nullptr;
	unposed = true;
}
// The limit on jumps back stops a thread at a jump back. In a program the proof covers nothing else
// stops one there, but for EXACT, which may refuse a JUMP_ZERO its stack. In any other program EXACT
// refuses jumps too, so there both are counted as stops: they are no finding.
void MockHost::Stopped(uint32_t pc)
{
	Log(7, pc);
	const Program& p = *obj->p;
	const uint32_t op = p.fast && pc + 1 < p.words ? p.code[pc] : 0;
	if ((op == OP_JUMP || (op == OP_JUMP_ZERO && !obj->sched.exact)) && p.code[pc + 1] <= pc) { looped = true; return; }
	++stopped;
	lastStop = pc;
}
void MockHost::MaybeReenter()
{
	if (!reenterPm || obj->depth >= 3 || reentries >= 48 || rng.below(1000) >= reenterPm) return;
	Call c;
	memset(&c, 0, sizeof c);
	const uint32_t k = rng.below(4);
	c.kind = k == 0 ? C_BY_NAME : k == 1 ? C_BY_INDEX : k == 2 ? C_QUERY : C_BY_INDEX_BARE;
	c.script = (int)rng.below(obj->p->scripts + 2) - 1;
	c.cb = rng.pct(50) ? 0 : rng.u32() | 1;
	c.now = (int)rng.below(2);
	c.argc = rng.pct(85) ? (int)rng.below(5) : Extreme(rng);
	for (int i = 0; i < 4; ++i) { c.args[i] = Extreme(rng); c.io[i] = Extreme(rng); }
	++reentries;
	excuse |= 1;
	Log(9, c.kind, c.script);
	Entry(*obj, c);
}

// ---------------------------------------------------------------- the object
struct Setup
{
	uint64_t fill;
	int garbageObj, garbageStatics, numParts, nullModel, noDeep;
	int32_t rate;
	uint32_t reenterPm;
	int benign;
	unsigned threads;           // the object's records: the engine's eight at 0 and 8, else more
};

// The object as the engine's constructor 0x4B0610 and attach 0x4B0720 leave it, on guarded blocks.
bool MakeObj(Obj& o, const Program* p, const void* blob, const Setup& su, int flushEnd, uint64_t hostSeed)
{
	memset(&o.sched, 0, sizeof o.sched);
	o.depth = 0; o.cover = 1; o.forceExact = 0; o.p = p; o.stopReported = false;
	o.threads = su.threads > kThreads ? su.threads : kThreads;
	o.host.rng = Rng(hostSeed); o.host.obj = &o; o.host.hash = 1469598103934665603ull; o.host.n = 0; o.host.stopped = 0; o.host.unposed = false; o.host.looped = false;
	o.host.benign = su.benign != 0; o.host.reenterPm = su.reenterPm; o.host.reentries = 0; o.host.excuse = (p->deep && su.noDeep) ? 8 : 0;
	Rng f(su.fill);
	Block &obj = o.blk[B_OBJECT], &stat = o.blk[B_STATICS], &anim = o.blk[B_ANIM], &model = o.blk[B_MODEL], &deep = o.blk[B_DEEP];
	if (!BlockAlloc(obj, "object", kObjectBytes, flushEnd)) return false;
	unsigned char* ob = obj.base;
	for (unsigned i = 0; i < kObjectBytes; ++i) ob[i] = su.garbageObj ? (unsigned char)f.below(256) : 0;
	// the constructor: vtable, the file, statics and animation zero, statuses 0, count 0, rate
	*(uint32_t*)(ob + 0) = 0x4FDB00u;
	*(uint32_t*)(ob + kStatics) = 0; *(uint32_t*)(ob + kAnim) = 0;
	for (unsigned k = 0; k < kThreads; ++k) RecordAt(ob, k)->status = 0;
	*(uint32_t*)(ob + kCount) = 0;
	*(int32_t*)(ob + kRate) = su.rate;
	// the attach: file, +0x0C, anim (zeroed), statics (not zeroed)
	*(const void**)(ob + kFile) = blob;
	*(uint32_t*)(ob + offsetof(CobScriptObject, data0C)) = 0x12345678u;
	if (!BlockAlloc(anim, "anim", (size_t)p->pieces * kAnimWords * 4, flushEnd)) return false;
	memset(anim.base, 0, anim.size);
	if (!BlockAlloc(stat, "statics", (size_t)p->statics * 4, flushEnd)) return false;
	for (size_t i = 0; i < stat.size; ++i) stat.base[i] = su.garbageStatics ? (unsigned char)f.below(256) : 0;
	*(void**)(ob + kStatics) = stat.base;
	*(void**)(ob + kAnim) = anim.base;
	model.live = false;
	if (!su.nullModel)
	{
		if (!BlockAlloc(model, "model", ModelBytes((unsigned)su.numParts), flushEnd)) return false;
		for (size_t i = 0; i < model.size; ++i) model.base[i] = (unsigned char)f.below(256);
		((Object3doStruct*)model.base)->NumParts = su.numParts;
	}
	*(void**)(ob + kModel) = model.live ? model.base : nullptr;
	deep.live = false;
	if (p->deep && !su.noDeep)
	{
		if (!BlockAlloc(deep, "deep", DeepBytes(*p, o.threads), flushEnd)) return false;
		memset(deep.base, 0, deep.size);   // CobInterpreter's calloc
	}
	Block &more = o.blk[B_MORE], &waits = o.blk[B_WAITS];
	more.live = waits.live = false;
	if (const unsigned past = o.threads - kThreads)
	{
		if (!BlockAlloc(more, "more", past * sizeof(Record), flushEnd)) return false;
		memset(more.base, 0, more.size);
		if (past > kSpareThreads)           // the tail's two have no room for waits (CobInterpreter's MakeThreads())
		{
			if (!BlockAlloc(waits, "waits", past * sizeof(uint32_t), flushEnd)) return false;
			memset(waits.base, 0, waits.size);
		}
	}
	return true;
}
void FreeObj(Obj& o)
{
	for (Block& b : o.blk) BlockFree(b);
}

// Another writer of the records -- a saved game, the engine's interpreter -- with fields plausible or not.
void Scribble(Obj& o, uint64_t seed)
{
	Rng r(seed);
	const Program& p = *o.p;
	unsigned char* ob = o.Base();
	uint32_t busy = 0;
	static const uint32_t kSt[] = { 0, 0x01000000u, 0x02100000u, 0x02200000u, 0x02400000u, 0x02800000u };
	const int mode = (int)r.below(4);   // 0, 1 plausible (what a save of a proven object holds), 2 mixed, 3 wild
	const bool plausible = mode < 2;
	for (unsigned k = 0; k < o.threads; ++k)
	{
		Record& rec = o.Rec(k);
		if (r.pct(30)) { if (rec.status) ++busy; continue; }
		const bool wild = mode == 3 || (mode == 2 && r.pct(30));
		rec.status = wild && r.pct(30) ? (r.pct(50) ? r.u32() : (kSt[r.below(6)] | (r.below(16) << (r.below(2) ? 0 : 20)))) : kSt[r.below(6)];
		uint32_t pc = r.below(p.words + 1);
		if (!wild && p.valid)
		{
			for (int t = 0; t < 256; ++t)
			{
				const uint32_t c = r.below(p.words + 1);
				if (p.starts[c] == 1 && p.lo[c] != 0xFF) { pc = c; break; }
			}
		}
		if (wild && r.pct(30)) pc = (uint32_t)Extreme(r);
		rec.pc = pc;
		int32_t sp = (int32_t)r.below(36) - 2;
		if (!wild && p.valid && pc <= p.words && p.lo[pc] != 0xFF)
		{
			const unsigned lo = p.lo[pc], hi = p.hi[pc];
			sp = (int32_t)(lo + r.below(hi - lo + 1)) - 1;
			if (!plausible && r.pct(10)) sp = (int32_t)hi;
			if (!plausible && r.pct(5)) sp = (int32_t)lo - 2;
			if (plausible && sp > 31 && rec.status != 0x01000000u && rec.status != 0x02400000u) sp = 31;
		}
		if (wild && r.pct(30)) sp = Extreme(r);
		rec.sp = sp;
		rec.sleep = r.pct(60) ? (int32_t)r.below(100) - 5 : Extreme(r);
		if (plausible)
		{
			rec.piece = (int32_t)r.below(p.pieces ? p.pieces : 1);
			rec.axis = (int32_t)r.below(3);
			rec.child = (int32_t)r.below(o.threads + 1) - 1;
		}
		else
		{
			rec.piece = r.pct(70) ? (int32_t)r.below(p.pieces + 2) - (r.pct(10) ? 1 : 0) : Extreme(r);
			rec.axis = r.pct(70) ? (int32_t)r.below(4) : Extreme(r);
			rec.child = r.pct(70) ? (int32_t)r.below(o.threads + 2) - 1 : Extreme(r);
		}
		rec.mask = r.pct(50) ? r.below(8) : r.u32();
		rec.callback = r.pct(50) ? 0 : r.u32();
		for (unsigned i = 0; i < kWords; ++i) if (r.pct(30)) rec.stack[i] = Extreme(r);
		if (rec.status) ++busy;
	}
	*(uint32_t*)(ob + kCount) = plausible || r.pct(80) ? busy : (uint32_t)Extreme(r);
	if (r.pct(50)) *(uint32_t*)(ob + kAnimating) = r.below(3);
	for (const Block* b : { &o.blk[B_ANIM], &o.blk[B_STATICS] })
		if (b->size && r.pct(50))
			for (int t = 0; t < 8; ++t) ((int32_t*)b->base)[r.below((uint32_t)(b->size / 4))] = Extreme(r);
}

void Apply(Obj& o, const Call& c)
{
	switch (c.kind)
	{
	case C_SAVE: Settle(o.MakeVm()); break;
	case C_LOADGAME:     // the load 0x487600: records written, schedule reset, covered at the next entry
		o.host.excuse |= 2;
		Settle(o.MakeVm());
		Scribble(o, c.sub);
		memset(&o.sched, 0, sizeof o.sched);
		if (o.threads > kThreads) RejoinCallers(o.MakeVm(), (uint32_t)c.sub);
		o.cover = 1;
		break;
	case C_OTHER_INTERP: // the check build: HandOver, the engine's interpreter writes, covered again
		o.host.excuse |= 2;
		HandOver(o.MakeVm());
		Scribble(o, c.sub);
		o.cover = 1;
		o.sched.exact = 1;
		break;
	default: Entry(o, c); break;
	}
}

// ---------------------------------------------------------------- findings
const char* g_outdir;
const char* g_mode = "";
uint64_t g_seed;
std::string g_file;
std::vector<unsigned char> g_blob;   // the case's file before relocation
std::map<std::string, unsigned> g_seen;
unsigned g_nFindings;

void SaveBlob(const char* tag)
{
	if (!g_outdir) return;
	char path[512];
	_snprintf_s(path, sizeof path, _TRUNCATE, "%s\\%s_%s_%llu.cob", g_outdir, tag, g_mode, (unsigned long long)g_seed);
	FILE* f = nullptr;
	if (!fopen_s(&f, path, "wb") && f) { fwrite(g_blob.data(), 1, g_blob.size(), f); fclose(f); }
}

// Whether the objects have more records than the engine's eight; MoreThreads() gives how many.
bool g_more;

// Prints the first three of each kind and key, with what repro needs.
void Finding(const char* kind, const std::string& key, const char* fmt, ...)
{
	char msg[2048];
	va_list ap;
	va_start(ap, fmt);
	_vsnprintf_s(msg, sizeof msg, _TRUNCATE, fmt, ap);
	va_end(ap);
	unsigned& n = g_seen[std::string(kind) + "|" + key];
	++n;
	++g_nFindings;
	if (n <= 3)
	{
		printf("FINDING %s mode=%s seed=%llu %s file=%s :: %s\n", kind, g_mode, (unsigned long long)g_seed, g_more ? "more" : "eight", g_file.c_str(), msg);
		SaveBlob(kind);
	}
}

std::string FaultKey(const Fault& f)
{
	char where[160], key[256];
	if (f.code == EXCEPTION_ACCESS_VIOLATION) Classify(f.addr, where, sizeof where);
	else where[0] = 0;
	char cls[64] = {};
	sscanf_s(where, "%63[^(]", cls, (unsigned)sizeof cls);
	_snprintf_s(key, sizeof key, _TRUNCATE, "%08lx/%s/%s/eip%08lx", (unsigned long)f.code, f.rw == 1 ? "W" : f.rw == 8 ? "X" : "R", cls, (unsigned long)f.eip);
	return key;
}
void ReportFault(const char* phase, const Fault& f, int callIndex, const Call* c)
{
	char where[160];
	if (f.code == EXCEPTION_ACCESS_VIOLATION) Classify(f.addr, where, sizeof where);
	else _snprintf_s(where, sizeof where, _TRUNCATE, "-");
	char cdesc[256] = "";
	if (c)
		_snprintf_s(cdesc, sizeof cdesc, _TRUNCATE, "call#%d %s script=%d cb=%08x now=%d argc=%d dt=%d", callIndex, kCkName[c->kind], c->script,
			c->cb, c->now, c->argc, c->dt);
	Finding("FAULT", FaultKey(f), "%s code=%08lx %s addr=%08lx [%s] eip=%08lx %s", phase, (unsigned long)f.code,
		f.rw == 1 ? "WRITE" : f.rw == 8 ? "EXEC" : "READ", (unsigned long)f.addr, where, (unsigned long)f.eip, cdesc);
}

// ---------------------------------------------------------------- the engine's relocation, checked
// 0x4B24A7..0x4B2527: the header's table pointers += base; the script names, the piece names (each word
// += base), the sound table (the second word of each 8-byte entry += base). The counts signed and read
// again each pass, as the engine reads them. Then every name the engine reads through must be a whole
// string in the file.
void Relocate(unsigned char* blob, size_t size)
{
	const uint32_t base = (uint32_t)(uintptr_t)blob;
	std::vector<unsigned char> hits(size / 4 + 1, 0);
	auto H = [&](unsigned off) -> uint32_t& { return *(uint32_t*)(blob + off); };
	auto write = [&](uint32_t addr, const char* what, int i) -> bool {
		if (size < 4 || addr < base || addr > base + size - 4)
		{
			Finding("RELOC_OUTSIDE", what, "Loadable accepted; %s[%d] relocation writes at file%+ld (size %u)", what, i, (long)(addr - base), (unsigned)size);
			return false;
		}
		const uint32_t w = (addr - base) / 4;
		if (++hits[w] == 2 && !((addr - base) & 3))
			Finding("RELOC_TWICE", what, "Loadable accepted; word at file+0x%x relocated twice (%s[%d])", (unsigned)(addr - base), what, i);
		*(uint32_t*)addr += base;
		return true;
	};
	H(H_ENTRIES) += base; H(H_SCRIPT_NAMES) += base;
	for (int32_t i = 0; i < (int32_t)H(H_SCRIPTS); ++i) if (!write(H(H_SCRIPT_NAMES) + 4u * i, "scriptNames", i)) break;
	H(H_PIECE_NAMES) += base;
	for (int32_t i = 0; i < (int32_t)H(H_PIECES); ++i) if (!write(H(H_PIECE_NAMES) + 4u * i, "pieceNames", i)) break;
	H(H_CODE) += base; H(H_SOUND_TABLE) += base;
	for (int32_t i = 0; i < (int32_t)H(H_SOUNDS); ++i) if (!write(H(H_SOUND_TABLE) + 8u * i + 4u, "sounds", i)) break;
	for (int pass = 0; pass < 2; ++pass)
	{
		const int32_t n = (int32_t)H(pass ? H_PIECES : H_SCRIPTS);
		const uint32_t tab = H(pass ? H_PIECE_NAMES : H_SCRIPT_NAMES);
		for (int32_t i = 0; i < n; ++i)
		{
			const uint32_t pa = tab + 4u * i;
			if (pa < base || pa > base + size - 4) break;
			const uint32_t s = *(uint32_t*)pa;
			if (s < base || s >= base + size || !memchr((void*)(uintptr_t)s, 0, base + size - s))
			{
				Finding("NAME_OUTSIDE", pass ? "piece" : "script", "Loadable accepted; relocated %s name %d at file%+ld is not a string inside the file",
					pass ? "piece" : "script", i, (long)(s - base));
				break;
			}
		}
	}
}

// ---------------------------------------------------------------- mutations and the generator
uint32_t HeaderValue(Rng& r, const std::vector<unsigned char>& b, uint32_t cur)
{
	const uint32_t size = (uint32_t)b.size();
	switch (r.below(8))
	{
	case 0: { static const uint32_t v[] = { 0, 1, 2, 3, 0xFFFFFFFFu, 0x7FFFFFFFu, 0x80000000u, 0x10000u, 0x10001u, 0xFFFFu, 0x40000000u, 0x3FFFFFFFu, 0x20000000u }; return v[r.below(13)]; }
	case 1: return size + (uint32_t)((int)r.below(17) - 8);
	case 2: return cur + (uint32_t)((int)r.below(9) - 4);
	case 3: return 4 + r.below(0x28);                         // into the header
	case 4: return Rd(b, 4 * (6 + r.below(5)));               // another table's offset
	case 5: return Rd(b, 4 * (6 + r.below(5))) + (uint32_t)((int)r.below(5) - 2) * 4;
	case 6: return size - 4 * r.below(8);
	default: return r.below(size + 64);
	}
}
uint32_t Operand(Rng& r, uint32_t words, uint32_t scripts, uint32_t pieces, uint32_t statics)
{
	switch (r.below(10))
	{
	case 0: return r.below(4);
	case 1: return pieces + (uint32_t)((int)r.below(3) - 1);
	case 2: return scripts + (uint32_t)((int)r.below(3) - 1);
	case 3: return words + (uint32_t)((int)r.below(3) - 1);
	case 4: return 31 + r.below(4);
	case 5: return statics + (uint32_t)((int)r.below(3) - 1);
	case 6: return r.below(words + 1);
	case 7: return (uint32_t)Extreme(r);
	case 8: return 0xFFFFFFFFu - r.below(4);
	default: return r.below(64);
	}
}

// One to six breakages of a file: a header word, a truncation, flipped bytes, an opcode or operand,
// tables over each other, a name, a spliced range.
void Mutate(std::vector<unsigned char>& b, Rng& r)
{
	const unsigned n = 1 + r.below(r.pct(70) ? 2 : 6);
	for (unsigned k = 0; k < n && b.size() >= 4; ++k)
	{
		const uint32_t scripts = Rd(b, H_SCRIPTS), pieces = Rd(b, H_PIECES), words = Rd(b, H_WORDS), statics = Rd(b, H_STATICS);
		const uint32_t code = Rd(b, H_CODE);
		const bool codeOk = code < b.size() && words && (uint64_t)code + 4ull * words <= b.size();
		switch (r.below(13))
		{
		case 0: case 1:
		{
			const unsigned i = r.below(11);
			Wr(b, 4 * i, HeaderValue(r, b, Rd(b, 4 * i)));
			break;
		}
		case 2:
		{
			size_t at;
			switch (r.below(3))
			{
			case 0: at = 4 * r.below(12); break;
			case 1: at = Rd(b, 4 * (6 + r.below(5))) + 4 * r.below(3); break;
			default: at = r.below((uint32_t)b.size()); break;
			}
			if (at < b.size()) b.resize(at);
			break;
		}
		case 3:
		{
			const unsigned m = 1 + r.below(8);
			for (unsigned i = 0; i < m && b.size(); ++i) b[r.below((uint32_t)b.size())] ^= (unsigned char)(1 + r.below(255));
			break;
		}
		case 4: case 5: case 6:
			if (codeOk)
			{
				const unsigned m = 1 + r.below(4);
				for (unsigned i = 0; i < m; ++i)
				{
					uint32_t w = kOps[r.below(kNOps)].word;
					if (r.pct(40)) w |= r.u32() & 0xEFF00FFFu;
					else if (r.pct(50)) w |= r.below(8);
					if (r.pct(5)) w = r.pct(50) ? 0 : r.u32();
					Wr(b, code + 4 * r.below(words), w);
				}
			}
			break;
		case 7: case 8:
			if (codeOk)
			{
				const unsigned m = 1 + r.below(3);
				for (unsigned i = 0; i < m; ++i) Wr(b, code + 4 * r.below(words), Operand(r, words, scripts, pieces, statics));
			}
			break;
		case 9:
		{
			const unsigned i = 6 + r.below(5), j = 6 + r.below(5);
			Wr(b, 4 * i, Rd(b, 4 * j) + 4 * (uint32_t)((int)r.below(3) - 1));
			break;
		}
		case 10:
		{
			const bool piece = r.pct(50);
			const uint32_t tab = Rd(b, piece ? H_PIECE_NAMES : H_SCRIPT_NAMES), cnt = piece ? pieces : scripts;
			if (cnt && cnt < 0x100000 && (uint64_t)tab + 4ull * cnt <= b.size())
			{
				const size_t at = tab + 4 * r.below(cnt);
				switch (r.below(3))
				{
				case 0: Wr(b, at, (uint32_t)b.size() - r.below(8)); for (size_t q = b.size() - (b.size() > 8 ? 8 : b.size()); q < b.size(); ++q) b[q] = 'A'; break;
				case 1: Wr(b, at, HeaderValue(r, b, Rd(b, at))); break;
				default: Wr(b, at, Rd(b, tab + 4 * r.below(cnt)) + r.below(3)); break;
				}
			}
			break;
		}
		case 11:
			if (r.pct(50)) { Wr(b, H_PIECE_NAMES, Rd(b, H_SCRIPT_NAMES)); Wr(b, H_PIECES, Rd(b, H_SCRIPTS)); }
			else { Wr(b, 4 * (1 + r.below(5)), Rd(b, 4 * (1 + r.below(5)))); }
			break;
		default:
			if (b.size() > 16)
			{
				const uint32_t len = 4 * (1 + r.below(8));
				const uint32_t from = r.below((uint32_t)b.size() - 4) & ~3u, to = r.below((uint32_t)b.size() - 4) & ~3u;
				for (uint32_t q = 0; q < len && from + q < b.size() && to + q < b.size(); ++q) b[to + q] = b[from + q];
			}
			break;
		}
	}
}

// A random program whose code mostly passes the proof: stack effects tracked so most pops find their
// words, jumps to instruction starts of the same depth mostly, loops with a sleep in them usually, a
// deep stack a quarter of the time, and in a third of the programs an operand made wrong now and then.
std::vector<unsigned char> Generate(Rng& r)
{
	Cob c;
	const uint32_t S = 1 + r.below(6), P = r.below(7), St = r.below(5);
	const bool clean = r.pct(65);
	const unsigned bad = clean ? 0 : 3;     // percent of operands made invalid
	struct Fix { uint32_t at; uint32_t script; int depth; };
	struct At { uint32_t pc; int depth; };
	std::vector<Fix> fixes;
	std::vector<std::vector<At>> starts(S);
	const bool deepish = r.pct(25);
	for (uint32_t q = 0; q < P; ++q) c.pieces.push_back("piece" + std::to_string(q));
	c.statics = St;
	for (uint32_t s = 0; s < S; ++s)
	{
		c.Script(("Script" + std::to_string(s)).c_str());
		int d = 0;
		const unsigned n = 3 + r.below(deepish ? 80 : 35);
		auto emit = [&](uint32_t w0, unsigned len, uint32_t a = 0, uint32_t b = 0) {
			starts[s].push_back({ c.Here(), d });
			c.code.push_back(w0);
			if (len > 1) c.code.push_back(a);
			if (len > 2) c.code.push_back(b);
		};
		auto push = [&]() { emit(OP_PUSH | 1, 2, (uint32_t)Extreme(r)); ++d; };
		for (unsigned i = 0; i < n; ++i)
		{
			if (deepish && r.pct(8)) { const unsigned m = 20 + r.below(60); for (unsigned q = 0; q < m; ++q) push(); continue; }
			if (deepish && d > 20 && r.pct(20)) { const unsigned m = r.below((unsigned)d); for (unsigned q = 0; q < m; ++q) { emit(OP_POP_STACK, 1); --d; } continue; }
			uint32_t op = kOps[r.below(kNOps)].word;
			if (op == OP_FRAME && (clean || r.pct(90))) op = OP_ADD;
			Shape sh = ShapeOf(op);
			if (sh.piece && !P && clean) { op = OP_SUB; sh = ShapeOf(op); }
			unsigned need = sh.need;
			uint32_t a = 0, b = 0;
			if (op == OP_START || op == OP_CALL)
			{
				a = r.pct(100 - bad / 2) ? r.below(S) : S + r.below(2);
				b = r.pct(100 - bad / 2) ? r.below(d + 1 < 7 ? d + 1 : 7) : r.below(36);
				need = b;
			}
			if (sh.piece) a = P ? (r.pct(100 - bad) ? r.below(P) : P) : (r.pct(50) ? 0 : 1);
			if (sh.axis) b = r.pct(100 - bad) ? r.below(3) : 3;
			if (op == OP_PUSH || op == OP_POP)
			{
				uint32_t sel = r.pct(45) ? 2 : (St && r.pct(60)) ? 4 : (op == OP_PUSH ? 1 : 2);
				if (r.pct(bad)) sel = r.below(8);
				op |= sel;
				a = sel == 1 ? (uint32_t)Extreme(r) : sel == 2 ? (r.pct(100 - bad) ? r.below(32) : 30 + r.below(12)) : sel == 4 ? (r.pct(100 - bad) ? r.below(St) : St) : r.below(4);
			}
			if (clean || r.pct(90)) while ((int)need > d) push();
			if (op == OP_SLEEP && r.pct(70)) { emit(OP_PUSH | 1, 2, r.pct(80) ? r.below(200) : (uint32_t)Extreme(r)); ++d; }
			if (op == OP_JUMP || op == OP_JUMP_ZERO)
			{
				if (op == OP_JUMP && r.pct(50) && starts[s].size() && r.pct(80)) { emit(OP_PUSH | 1, 2, 1 + r.below(50)); emit(OP_SLEEP, 1); --d; }
				starts[s].push_back({ c.Here(), d });
				c.code.push_back(op);
				d -= (int)need; if (d < 0) d = 0;
				fixes.push_back({ c.Here(), s, d });
				c.code.push_back(0);
				continue;
			}
			emit(op, sh.length, a, b);
			d += (int)sh.put - (int)need;
			if (d < 0) d = 0;
		}
		// the end: RETURN mostly, else a jump back, else running off the end
		const uint32_t e = r.below(10);
		if (e < 7 || (clean && s + 1 == S && e == 9)) emit(OP_RETURN, 1);
		else if (e < 9) { emit(OP_PUSH | 1, 2, 1 + r.below(30)); emit(OP_SLEEP, 1); starts[s].push_back({ c.Here(), d }); c.Op(OP_JUMP, c.entries[s]); }
	}
	for (const Fix& f : fixes)
	{
		const uint32_t sc = r.pct(95) ? f.script : r.below(S);
		const auto& st = starts[sc];
		uint32_t target = st.empty() ? 0 : st[r.below((uint32_t)st.size())].pc;
		if (r.pct(80))
		{
			std::vector<uint32_t> same;
			for (const At& x : st) if (x.depth == f.depth) same.push_back(x.pc);
			if (!same.empty()) target = same[r.below((uint32_t)same.size())];
		}
		c.code[f.at] = target;
		if (r.pct(2)) c.code[f.at] = c.Here();
	}
	c.terminal = r.pct(70);
	c.sounds = r.pct(20) ? r.below(3) : 0;
	return c.Bytes();
}

// ---------------------------------------------------------------- the pool: the files the modes start from
struct PoolFile { std::string name; std::vector<unsigned char> bytes; };
std::vector<PoolFile> g_pool;

void AddCorpus(const char* dir)
{
	std::vector<std::filesystem::path> files;
	for (const auto& e : std::filesystem::recursive_directory_iterator(dir))
	{
		std::string ext = e.path().extension().string();
		for (char& ch : ext) ch = (char)tolower((unsigned char)ch);
		if (e.is_regular_file() && ext == ".cob") files.push_back(e.path());
	}
	std::sort(files.begin(), files.end());
	for (const auto& path : files)
	{
		FILE* f = nullptr;
		if (_wfopen_s(&f, path.c_str(), L"rb") || !f) continue;
		std::vector<unsigned char> b;
		unsigned char buf[65536];
		size_t got;
		while ((got = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + got);
		fclose(f);
		g_pool.push_back({ path.string(), b });
	}
	printf("corpus: %u files from %s\n", (unsigned)files.size(), dir);
}

// ---------------------------------------------------------------- one case
struct LoadCtx { const unsigned char* blob; size_t size; bool loadable; Program* p; char why[96]; };
void DoLoad(void* v)
{
	LoadCtx& c = *(LoadCtx*)v;
	c.loadable = Loadable(c.blob, c.size);
	c.p = Load(c.blob, c.size, c.why, sizeof c.why);
}
struct RelCtx { unsigned char* blob; size_t size; };
void DoReloc(void* v) { RelCtx& c = *(RelCtx*)v; Relocate(c.blob, c.size); }
struct CallCtx { Obj* o; const Call* c; };
void DoCall(void* v) { CallCtx& c = *(CallCtx*)v; Apply(*c.o, *c.c); }

void GenCalls(std::vector<Call>& calls, Rng& r, const Program& p, bool scribbles)
{
	const unsigned n = 40 + r.below(400);
	for (unsigned i = 0; i < n; ++i)
	{
		Call c;
		memset(&c, 0, sizeof c);
		const uint32_t k = r.below(100);
		c.kind = k < 62 ? C_TICK : k < 72 ? C_BY_NAME : k < 82 ? C_BY_INDEX : k < 86 ? C_BY_INDEX_BARE : k < 94 ? C_QUERY : k < 97 ? C_SAVE : C_LOADGAME;
		if (i == 0) c.kind = C_BY_NAME;
		if (c.kind == C_LOADGAME && !scribbles) c.kind = C_TICK;
		if (scribbles && c.kind == C_LOADGAME && r.pct(40)) c.kind = C_OTHER_INTERP;
		c.script = r.pct(92) ? (int)r.below(p.scripts ? p.scripts : 1) : (r.pct(50) ? (int)p.scripts + (int)r.below(3) - 1 : Extreme(r));
		c.badName = r.pct(5);
		c.cb = r.pct(60) ? 0 : (r.u32() | 1);
		c.now = r.pct(70) ? 1 : 0;
		c.argc = r.pct(88) ? (int)r.below(5) : (int)Extreme(r);
		for (int q = 0; q < 4; ++q)
		{
			c.args[q] = r.pct(70) ? (int32_t)r.below(4) : r.pct(60) ? (int32_t)r.below(200) - 50 : Extreme(r);
			c.io[q] = r.pct(70) ? (int32_t)r.below(4) : r.pct(60) ? (int32_t)r.below(200) : Extreme(r);
		}
		const uint32_t d = r.below(100);
		c.dt = d < 82 ? 1 : d < 86 ? 0 : d < 89 ? 2 : d < 91 ? 30 : d < 93 ? 1000 : d < 95 ? 0x7FFFFFFF : d < 96 ? -1 : d < 97 ? INT_MIN : Extreme(r);
		c.sub = r.next();
		calls.push_back(c);
	}
}

// The script started from Create, then started with 0..4 words and queried, as the engine's calls make.
void SweepCalls(std::vector<Call>& calls, const Program& p, uint32_t script)
{
	auto add = [&](int kind, int s, int argc, int32_t v, int dt) {
		Call c; memset(&c, 0, sizeof c);
		c.kind = kind; c.script = s; c.now = 1; c.argc = argc; c.dt = dt;
		for (int q = 0; q < 4; ++q) { c.args[q] = v; c.io[q] = v; }
		calls.push_back(c);
	};
	const int create = Index(p, "Create");
	add(C_BY_INDEX_BARE, create >= 0 ? create : 0, 0, 0, 1);
	for (int t = 0; t < 30; ++t) add(C_TICK, 0, 0, 0, 1);
	for (int argc = 0; argc <= 4; ++argc)
	{
		add(C_BY_INDEX, (int)script, argc, argc, 1);
		for (int t = 0; t < 60; ++t) add(C_TICK, 0, 0, 0, 1);
		add(C_QUERY, (int)script, 0, argc, 1);
	}
	add(C_BY_NAME, (int)script, 0, 0, 1);
	for (int t = 0; t < 300; ++t) add(C_TICK, 0, 0, 0, t % 50 == 49 ? 0 : 1);
}

struct Snap
{
	std::vector<unsigned char> blk[kBlocks];   // empty for a block not live
	Schedule sched;
	MockHost host;
};
void Take(Snap& s, Obj& o)
{
	for (int i = 0; i < kBlocks; ++i)
	{
		const Block& b = o.blk[i];
		if (b.live) s.blk[i].assign(b.base, b.base + b.size);
		else s.blk[i].clear();
	}
	s.sched = o.sched; s.host = o.host;
}
void Put(const Snap& s, Obj& o)
{
	for (int i = 0; i < kBlocks; ++i)
		if (o.blk[i].live && s.blk[i].size()) memcpy(o.blk[i].base, s.blk[i].data(), s.blk[i].size());
}

// A's result, settled, against B's, which ran forced EXACT from the same state on the same blocks.
bool Compare(Snap& a, Obj& B, int ci, const Call& c, int aWasExact)
{
	static std::vector<unsigned char> settled;   // a scratch copy of A's object, kept between calls
	settled.assign(a.blk[B_OBJECT].begin(), a.blk[B_OBJECT].end());
	static std::vector<unsigned char> settledMore;
	settledMore.assign(a.blk[B_MORE].begin(), a.blk[B_MORE].end());
	Schedule s = a.sched;
	const Vm vm = { settled.data(), B.p, &s, nullptr, nullptr, settledMore.empty() ? nullptr : (Record*)settledMore.data(), nullptr, B.threads };
	Settle(vm);
	const char* what = nullptr;
	long off = -1;
	int block = -1;
	for (int i = 0; i < kBlocks && !what; ++i)
	{
		const Block& b = B.blk[i];
		if (i == B_WAITS) continue;             // the schedule's, which EXACT does not keep
		const unsigned char* x = i == B_OBJECT ? settled.data() : i == B_MORE ? settledMore.data() : a.blk[i].data();
		if (!b.live || !b.size || !memcmp(x, b.base, b.size)) continue;
		for (size_t k = 0; k < b.size; ++k) if (x[k] != b.base[k]) { what = b.name; off = (long)k; block = i; break; }
	}
	if (!what && (a.host.hash != B.host.hash || a.host.n != B.host.n)) { what = "host calls"; off = (long)(a.host.n < B.host.n ? a.host.n : B.host.n); }
	if (!what) return true;
	const bool inObj = block == B_OBJECT;
	const bool inRecords = inObj && off >= (long)kRecords && off < (long)kCount;
	const unsigned rec = inRecords ? (unsigned)((off - kRecords) / kRecordBytes) : 99, in = inRecords ? (unsigned)((off - kRecords) % kRecordBytes) : 0;
	char key[128];
	_snprintf_s(key, sizeof key, _TRUNCATE, "%s/%s/%s", aWasExact ? "A-exact" : "A-fast", what, !inObj ? "" : off < (long)kRecords ? "header" : !inRecords ? "count/model" : in < kHeaderBytes ? "rechdr" : "stack");
	Finding("DIVERGE", key, "as run (exact at entry=%d) and forced EXACT differ in %s at +0x%lx (record %u +0x%x) after call#%d %s script=%d cb=%08x now=%d argc=%d dt=%d; host calls %u/%u; stopped %u/%u",
		aWasExact, what, off, rec, in, ci, kCkName[c.kind], c.script, c.cb, c.now, c.argc, c.dt, a.host.n, B.host.n, a.host.stopped, B.host.stopped);
	return false;
}

// The run: each call on A as the object would run it, then from the same state forced EXACT (B, on A's
// blocks), compared; A carries on from its own result.
void RunCalls(const Program* p, const unsigned char* file, const std::vector<Call>& calls, const Setup& su, int flush, uint64_t hostSeed)
{
	Obj* A = new Obj();
	Obj* B = new Obj();
	if (!MakeObj(*A, p, file, su, flush, hostSeed)) { printf("out of address space\n"); exit(3); }
	Snap pre, post;
	bool comparing = true;
	g_hangMs = kRunHangMs;
	for (size_t i = 0; i < calls.size(); ++i)
	{
		const Call& c = calls[i];
		if (g_verbose) printf("  call#%u %s script=%d cb=%08x now=%d argc=%d args=%d,%d,%d,%d dt=%d  [exact=%d]\n", (unsigned)i, kCkName[c.kind], c.script, c.cb, c.now, c.argc,
			c.args[0], c.args[1], c.args[2], c.args[3], c.dt, A->sched.exact);
		if (comparing) Take(pre, *A);
		bool dead = false;
		for (int w = 0; w < 2 && !dead; ++w)
		{
			Obj* o = w ? B : A;
			if (w)
			{
				if (!comparing) break;
				Take(post, *A);
				Put(pre, *A);
				std::copy(A->blk, A->blk + kBlocks, B->blk);
				B->p = A->p;
				B->sched = pre.sched;
				B->threads = A->threads;
				HandOver(B->MakeVm());
				B->sched.exact = 1;
				B->forceExact = 1; B->depth = 0; B->cover = 0; B->stopReported = true;
				B->host = pre.host;
				B->host.obj = B;
			}
			const char* mode = w ? "forced EXACT" : "as run";
			CallCtx cc = { o, &c };
			const bool returned = Guarded(DoCall, &cc);
			if (o->host.unposed)            // also when the call then looped or faulted
			{
				const MockHost& h = o->host;
				Finding("EFFECT_UNPOSED", h.unposedSlot == VT_ATTACH ? "attach" : "emit/explode",
					"the vtable's +0x%x made at piece %d, the model %s, call#%u %s script=%d (%s)", h.unposedSlot, h.unposedPiece,
					h.unposedModel ? "lacks it" : "absent", (unsigned)i, kCkName[c.kind], c.script, mode);
				dead = true;
			}
			if (!returned)
			{
				if (g_fault.code == HANG_CODE)
				{
					++g_n.hangs;
					if (g_verbose) printf("    %s was ended: %s\n", mode, HangWhy().c_str());
				}
				else ReportFault(mode, g_fault, (int)i, &c);
				dead = true;
				break;
			}
			for (const Block& bk : A->blk)
			{
				long off;
				if (CanaryDirty(bk, &off))
				{
					Finding("CANARY", bk.name, "write beside %s at base%+ld after call#%u %s (%s, exact=%d)", bk.name, off, (unsigned)i, kCkName[c.kind], mode, o->sched.exact);
					dead = true;
				}
			}
			if (o->host.looped)             // as if the watchdog had ended it
			{
				++g_n.hangs;
				if (g_verbose) printf("    %s was ended: CobVm's limit on jumps back\n", mode);
				dead = true;
			}
		}
		if (dead) break;
		// a stopped thread in a program the proof covers, with nothing that voids the proof (an entry
		// from a call out, another writer, a start of more than four words, the extension missing)
		if (p->fast && p->refusable && A->host.stopped && !A->host.excuse && !A->stopReported)
		{
			A->stopReported = true;
			Finding("STOP_ON_PROVEN", "as run", "a thread stopped at pc %u of a FAST program, call#%u %s script=%d", A->host.lastStop, (unsigned)i, kCkName[c.kind], c.script);
		}
		if (comparing)
		{
			++g_n.compared;
			if (!Compare(post, *B, (int)i, c, pre.sched.exact)) comparing = false;
			Put(post, *A);
		}
	}
	g_n.stops += A->host.stopped;
	FreeObj(*A); delete A;
	delete B;
}

// Loads `bytes` from a read-only guarded block and relocates it as the engine does. Null when Load()
// refuses it (or faults or hangs: a finding); `file` then holds nothing to free.
Program* LoadFile(const std::vector<unsigned char>& bytes, int flush, Block& file)
{
	if (!BlockAlloc(file, "file", bytes.size(), flush)) { printf("out of address space\n"); exit(3); }
	if (bytes.size()) memcpy(file.base, bytes.data(), bytes.size());
	BlockProtect(file, PAGE_READONLY);     // the load reads only; the relocation comes after
	LoadCtx lc;
	memset(&lc, 0, sizeof lc);
	lc.blob = file.base; lc.size = bytes.size();
	g_hangMs = kLoadHangMs;
	if (!Guarded(DoLoad, &lc))
	{
		if (g_fault.code == HANG_CODE) Finding("HANG_LOAD", "load", "Loadable/Load was ended: %s, eip=%08lx", HangWhy().c_str(), (unsigned long)g_fault.eip);
		else ReportFault("Loadable/Load", g_fault, -1, nullptr);
		BlockFree(file);
		return nullptr;
	}
	if (lc.loadable != (lc.p != nullptr))
		Finding("LOAD_CLAIM", lc.loadable ? "loadable-null" : "unloadable-program", "Loadable=%d but Load returned %p (%s)", lc.loadable, (void*)lc.p, lc.why);
	if (!lc.p) { BlockFree(file); return nullptr; }
	++g_n.loaded;
	if (lc.p->fast) ++g_n.fast;
	if (g_verbose) printf("loaded: scripts=%u pieces=%u words=%u statics=%u valid=%d fast=%d deep=%u refusable=%d why='%s'\n", lc.p->scripts, lc.p->pieces,
		lc.p->words, lc.p->statics, lc.p->valid, lc.p->fast, lc.p->deep, lc.p->refusable, lc.p->why);
	BlockProtect(file, PAGE_READWRITE);
	RelCtx rc = { file.base, bytes.size() };
	if (!Guarded(DoReloc, &rc)) ReportFault("the engine's relocation", g_fault, -1, nullptr);
	BlockProtect(file, PAGE_READONLY);     // nothing writes the file after
	return lc.p;
}

// g_blob loaded by LoadFile() as the first block of a fresh registry, and freed with its program.
struct CaseFile
{
	Block block;
	Program* p;
	explicit CaseFile(int flush) { g_nreg = 0; p = LoadFile(g_blob, flush, block); }
	~CaseFile() { if (p) { Free(p); BlockFree(block); } }
	CaseFile(const CaseFile&) = delete;
	CaseFile& operator=(const CaseFile&) = delete;
};

// The records an object gets in the runs with more than the engine's eight: a unit of up to three weapons,
// of four, of sixteen.
unsigned MoreThreads(uint64_t seed)
{
	static const unsigned kPools[] = { kThreads + kSpareThreads, kThreads + kSpareThreads + kWeaponThreads, kMostThreads };
	return g_more ? kPools[Rng(seed).below(3)] : kThreads;
}

// One case of a mode, from its seed alone (and the pool, and g_more).
void RunCase(const char* mode, uint64_t seed)
{
	g_seed = seed;
	g_mode = mode;
	Rng r(seed * 0x2545F4914F6CDD1Dull + 12345);
	const bool load = !strcmp(mode, "load"), scrib = !strcmp(mode, "scribble"), gen = !strcmp(mode, "gen");
	if (gen)
	{
		g_blob = Generate(r);
		g_file = "<generated>";
		if (r.pct(15)) Mutate(g_blob, r);
	}
	else
	{
		const PoolFile& f = g_pool[r.below((uint32_t)g_pool.size())];
		g_file = f.name;
		g_blob = f.bytes;
		if (load) Mutate(g_blob, r);
	}
	++g_n.cases;
	const int flush = (int)r.below(2);
	const CaseFile file(flush ^ (int)r.below(2));
	if (!file.p) return;
	const Program* p = file.p;
	std::vector<Call> calls;
	GenCalls(calls, r, *p, scrib || (gen && r.pct(30)));
	Setup su;
	su.fill = r.next();
	su.benign = 0;
	su.garbageObj = r.pct(50);
	su.garbageStatics = r.pct(30);
	const uint32_t np = r.below(100);
	su.numParts = np < 70 ? (int)p->pieces : np < 80 ? (int)(p->pieces ? p->pieces - 1 : 0) : np < 88 ? 0 : (int)p->pieces + 1 + (int)r.below(3);
	su.nullModel = r.pct(3);
	su.noDeep = p->deep && r.pct(30);
	const uint32_t rr = r.below(100);
	su.rate = rr < 92 ? 30 : rr < 94 ? 0 : rr < 96 ? 1 : rr < 98 ? -1 : Extreme(r);
	su.reenterPm = r.pct(50) ? 0 : 5 + r.below(40);
	su.threads = MoreThreads(seed);
	RunCalls(p, file.block.base, calls, su, flush, r.next());
}

// Each of a pool file's first 64 scripts started, run and queried, on a benign host: a case a script,
// each on an object of its own, all on the one load (nothing writes the file or the program after it).
void RunSweep(const PoolFile& f)
{
	g_mode = "sweep";
	g_seed = 0;
	g_file = f.name;
	g_blob = f.bytes;
	const CaseFile file(1);
	if (!file.p) { ++g_n.cases; return; }
	const Program& p = *file.p;
	const int fileBlocks = g_nreg;
	for (uint32_t script = 0; script < p.scripts && script < 64; ++script)
	{
		g_seed = script;
		++g_n.cases;
		g_nreg = fileBlocks;
		std::vector<Call> calls;
		SweepCalls(calls, p, script);
		Setup su = {};
		su.fill = script;
		su.numParts = (int)p.pieces;
		su.rate = 30;
		su.benign = 1;
		su.threads = MoreThreads(script);
		RunCalls(&p, file.block.base, calls, su, 1, script);
	}
}

// ---------------------------------------------------------------- the checks before the run
// The harness itself: a read and a write one byte past a block, one byte before it, and a call that
// never returns must each be caught, or no case below could find anything.
bool SelfTest()
{
	Block b;
	g_nreg = 0;
	if (!BlockAlloc(b, "probe", 0x544, 1)) return false;
	struct Probe { unsigned char* q; int w; };
	Probe probes[] = { { b.base + 0x544, 0 }, { b.base + 0x544, 1 }, { b.base - 0x1000, 0 } };
	bool ok = true;
	for (Probe& x : probes)
	{
		struct T { static void f(void* v) { Probe* p = (Probe*)v; if (p->w) *(volatile unsigned char*)p->q = 1; else (void)*(volatile unsigned char*)p->q; } };
		g_hangMs = kLoadHangMs;
		if (Guarded(T::f, &x) || g_fault.code != EXCEPTION_ACCESS_VIOLATION) { printf("SELFTEST: a %s outside a block was not caught\n", x.w ? "write" : "read"); ok = false; }
	}
	BlockFree(b);
	struct L { static void f(void*) { for (volatile int i = 0;; ++i) {} } };
	g_hangMs = kRunHangMs;
	const DWORD t0 = timeGetTime();
	if (Guarded(L::f, nullptr) || g_fault.code != HANG_CODE) { printf("SELFTEST: a call that never returns was not ended\n"); ok = false; }
	else if (timeGetTime() - t0 >= kWallMs / 2) { printf("SELFTEST: a looping call was ended by the wall clock: the worker's CPU time does not advance\n"); ok = false; }
	return ok;
}

// What the built files must be, or the cases below test something other than they say.
unsigned CheckBuilt(const std::vector<Built>& built)
{
	unsigned bad = 0;
	g_mode = "built";
	for (const Built& b : built)
	{
		const std::vector<unsigned char> bytes = b.cob.Bytes();
		char why[96] = "";
		Program* p = Load(bytes.data(), bytes.size(), why, sizeof why);
		g_file = b.name;
		if (!p) { Finding("EXPECT", b.name, "built to load, it is refused: %s", why); ++bad; continue; }
		if (p->fast != b.fast || (p->deep != 0) != b.deep)
		{
			Finding("EXPECT", b.name, "built to run %s%s, it runs %s%s (%s)", b.fast ? "FAST" : "EXACT", b.deep ? " deep" : "",
				p->fast ? "FAST" : "EXACT", p->deep ? " deep" : "", p->why);
			++bad;
		}
		Free(p);
	}
	return bad;
}

// Each of the walker's breakages loaded at both ends of its block: it must load if `mustLoad`, else be
// refused. LoadFile() reports a Load() that disagrees with Loadable(), and checks each relocation.
template <size_t N> unsigned CheckBreakages(const char* mode, const Breakage (&list)[N], bool mustLoad)
{
	unsigned bad = 0;
	g_mode = mode;
	const std::vector<unsigned char> walker = Walker().Bytes();
	for (const Breakage& k : list)
	{
		g_blob = walker;
		k.make(g_blob);
		g_file = k.name;
		for (int flush = 0; flush < 2; ++flush)
		{
			const CaseFile file(flush);
			if ((file.p != nullptr) == mustLoad) continue;
			if (mustLoad) Finding("EXPECT", k.name, "a file whose every table lies inside it (%s) is refused", k.name);
			else Finding("EXPECT", k.name, "a file built broken (%s) is loaded", k.name);
			++bad;
		}
	}
	return bad;
}

// MORE THREADS (CobVm.h), each rule by itself: how many a script file gets, which record a start takes
// and when it is refused, that a signal, a CALL and a turn reach the ones past the eight, and that a
// thread in one of those reaches no other's memory.
struct PoolCase
{
	Obj o;
	Block file;
	Program* p;
	std::vector<unsigned char> bytes;
	PoolCase(const Cob& cob, unsigned threads)
	{
		g_nreg = 0;
		bytes = cob.Bytes();
		p = LoadFile(bytes, 1, file);
		Setup su = {};
		su.numParts = 2; su.rate = 30; su.benign = 1; su.threads = threads;
		if (!p || !MakeObj(o, p, file.base, su, 1, 1)) { printf("the pool's own file does not load\n"); exit(3); }
		Object3doStruct* const model = (Object3doStruct*)o.blk[B_MODEL].base;
		memset(model + 1, 0, 2 * sizeof(PrimitiveStruct));      // MakeObj()'s pose is random
	}
	~PoolCase() { FreeObj(o); Free(p); BlockFree(file); }
	PoolCase(const PoolCase&) = delete;
	PoolCase& operator=(const PoolCase&) = delete;
	int Run(const char* script)
	{
		Call c = {};
		c.kind = C_BY_INDEX_BARE; c.script = Index(*p, script); c.now = 1;
		return Entry(o, c);
	}
	int Turn(int32_t dt = 1) { Call c = {}; c.kind = C_TICK; c.dt = dt; return Entry(o, c); }
	uint32_t Count() const { return *(uint32_t*)(o.Base() + kCount); }
};

unsigned CheckPool()
{
	unsigned bad = 0;
	g_mode = "pool";
	const auto is = [&bad](const char* what, long long got, long long want) {
		g_file = what;
		if (got == want) return;
		Finding("POOL", what, "%s: %lld, not %lld", what, got, want);
		++bad;
	};

	const struct { const char* script; unsigned threads; } kNamed[] = { { "AimPrimary", 10 }, { "AimWeapon3", 10 }, { "AimWeapon4", 12 },
		{ "FireWeapon4", 12 }, { "QueryWeapon4", 10 }, { "AimWeapon9", 22 }, { "FireWeapon16", 36 }, { "AimWeapon17", 10 }, { "AimWeapon4x", 10 } };
	for (const auto& n : kNamed)
	{
		Cob c;
		c.pieces = { "base" };
		c.Script(n.script); c.Return();
		const std::vector<unsigned char> b = c.Bytes();
		char why[96];
		Program* p = Load(b.data(), b.size(), why, sizeof why);
		is(n.script, p ? p->threads : 0, n.threads);
		Free(p);
	}

	const unsigned CHILD = 5;           // the number of the script below
	Cob c;
	c.pieces = { "base", "gun" };
	c.Script("Sleeper"); c.Sleep(1000000); c.Return();
	c.Script("Marked"); c.Push(4); c.Op(OP_MASK); c.Sleep(1000000); c.Return();
	c.Script("Kill"); c.Push(4); c.Op(OP_SIGNAL); c.Return();
	c.Script("Waiter"); c.Turn(1, AX_Y, 0x4000, 0x4000); c.Op(OP_WAIT_TURN, 1, AX_Y); c.Return();
	c.Script("Parent"); c.Op(OP_CALL, CHILD, 0); c.Return();
	c.Script("Child"); c.Sleep(1000); c.Return();
	for (unsigned threads : { 8u, 10u, 12u, 36u })
	{
		{
			PoolCase t(c, threads);
			unsigned started = 0;
			while (started < 100 && t.Run("Sleeper")) ++started;
			is("starts before a full pool refuses one", started, threads);
			is("the count of a full pool", t.Count(), threads);
			is("the object runs FAST", t.o.sched.exact, 0);
			is("a turn with every thread asleep visits none", t.Turn(), 1);
		}
		{
			PoolCase t(c, threads);
			for (unsigned k = 0; k + 1 < threads; ++k) t.Run(k % 2 ? "Marked" : "Sleeper");
			t.Run("Kill");
			is("a signal ends the marked threads wherever they are", t.Count(), threads / 2);
			t.Run("Sleeper");
			is("the first free record is taken", t.o.Rec(1).status != 0, 1);
		}
		{
			PoolCase t(c, threads);
			for (unsigned k = 0; k < threads; ++k) t.Run("Waiter");
			is("as many threads wait for a turn", t.Count(), threads);
			is("a turn while they all wait visits none", t.Turn(), threads == 10 ? 0 : 1);
			int turns = 0;
			while (t.Count() && turns < 1000) { t.Turn(); ++turns; }
			is("they all go on when it arrives", t.Count(), 0);
			is("in the turns the turn takes", turns > 25 && turns < 35, 1);
		}
		{
			PoolCase t(c, threads);
			for (unsigned k = 0; k + 2 < threads; ++k) t.Run("Sleeper");
			t.Run("Parent");
			is("a CALL takes the last record", t.o.Rec(threads - 2).child, threads - 1);
			for (int k = 0; k < 40; ++k) t.Turn();
			is("and its caller goes on after it", t.Count(), threads - 2);
		}
		if (threads == kThreads) continue;
		{
			// a saved game: the caller among the eight waits on a record past them
			PoolCase t(c, threads);
			for (unsigned k = 0; k + 1 < kThreads; ++k) t.Run("Sleeper");
			t.Run("Parent");
			Record& caller = t.o.Rec(kThreads - 1);
			is("the callee is past the eight", caller.child, kThreads);
			is("the busy records past the eight", BusyMore(t.o.MakeVm()), 1);
			const uint32_t waiting = caller.status;
			const uint32_t callers = FreeCallers(t.o.MakeVm());
			is("the save has it running", caller.status, 0x01000000u);
			is("and marked", callers, 1u << (kThreads - 1));
			RejoinCallers(t.o.MakeVm(), callers);
			is("and it waits again after", caller.status, waiting);
			// loaded where the others did not come back
			FreeCallers(t.o.MakeVm());
			memset(t.o.More(), 0, (threads - kThreads) * sizeof(Record));
			*(uint32_t*)(t.o.Base() + kCount) = kThreads;
			t.o.sched = Schedule();
			t.o.cover = 1;
			RejoinCallers(t.o.MakeVm(), callers);
			t.Turn();
			is("it goes on when its callee is lost", t.Count(), kThreads - 1);
			is("and the object is FAST", t.o.sched.exact, 0);
		}
		{
			// Locals() names words past a record's 32: in the last record they would be the heap's
			PoolCase t(Locals(), threads);
			const unsigned last = threads - 1;
			for (unsigned k = 0; k < last; ++k) { t.o.Rec(k).status = 0x02400000u; t.o.Rec(k).sleep = 1000000; }
			*(uint32_t*)(t.o.Base() + kCount) = last;
			const std::vector<unsigned char> before((unsigned char*)t.o.More(), (unsigned char*)&t.o.Rec(last));
			t.Run("XLocals");
			is("a thread past the eight that leaves its record stops", t.o.host.stopped, 1);
			is("and changed no neighbour", memcmp(before.data(), t.o.More(), before.size()), 0);
			is("and its record is free", t.o.Rec(last).status, 0);
		}
	}
	return bad;
}

void PrintCounts(const char* what, const Counts& n)
{
	printf("%s: %llu cases, %llu loaded (%llu FAST), %llu calls, %llu compared, %llu threads stopped, %llu cases ended looping\n", what,
		(unsigned long long)n.cases, (unsigned long long)n.loaded, (unsigned long long)n.fast, (unsigned long long)n.calls,
		(unsigned long long)n.compared, (unsigned long long)n.stops, (unsigned long long)n.hangs);
}

int Verdict(unsigned bad)
{
	if (g_nFindings || bad) { printf("FAILED: %u findings\n", g_nFindings); return 1; }
	printf("passed\n");
	return 0;
}

// The fixed run: seeds 1..N of each mode, each case decided by its seed alone.
struct FixedMode { const char* mode; unsigned cases; };
const FixedMode kFixed[] = { { "gen", 1000 }, { "asis", 200 }, { "load", 800 }, { "scribble", 300 } };

int FixedRun(const std::vector<Built>& built)
{
	unsigned bad = CheckBuilt(built);
	printf("built files: %u, and %u with a word made wrong\n", (unsigned)built.size() - kNVariants, kNVariants);
	bad += CheckBreakages("broken", kBroken, false);
	bad += CheckBreakages("accepted", kAccepted, true);
	printf("broken files: %u, each refused; %u odd but whole, each loaded\n", (unsigned)(sizeof kBroken / sizeof *kBroken),
		(unsigned)(sizeof kAccepted / sizeof *kAccepted));
	const unsigned pool = CheckPool();
	bad += pool;
	printf("the threads past the engine's eight: %s\n", pool ? "wrong" : "as they must be");
	for (const bool more : { false, true })
	{
		g_more = more;
		g_n = Counts{};     // the cases below, not the loads above
		for (const PoolFile& f : g_pool) RunSweep(f);
		PrintCounts(more ? "sweep, more" : "sweep", g_n);
		for (const FixedMode& m : kFixed)
		{
			const Counts before = g_n;
			for (uint64_t s = 1; s <= m.cases; ++s) RunCase(m.mode, s);
			char what[64];
			_snprintf_s(what, sizeof what, _TRUNCATE, "%-8s seeds 1..%u%s", m.mode, m.cases, more ? ", more" : "");
			PrintCounts(what, g_n - before);
		}
		PrintCounts(more ? "total, more" : "total", g_n);
	}
	return Verdict(bad);
}

const char* const kFuzzModes[] = { "gen", "load", "scribble", "asis", "gen", "load" };

// Half the seeds, in fuzz and in repro, run on more than eight records.
bool MoreOf(uint64_t seed) { return (seed >> 1) & 1u; }

int Fuzz(unsigned seconds, uint64_t seed)
{
	printf("fuzz: from seed %llu for %u s, %u files in the pool\n", (unsigned long long)seed, seconds, (unsigned)g_pool.size());
	const ULONGLONG t0 = GetTickCount64();
	uint64_t i = 0;
	for (; GetTickCount64() - t0 < seconds * 1000ull; ++i)
	{
		g_more = MoreOf(seed + i);
		RunCase(kFuzzModes[i % (sizeof kFuzzModes / sizeof *kFuzzModes)], seed + i);
	}
	PrintCounts("fuzz", g_n);
	printf("seeds %llu..%llu; repro: cobvm_test repro MODE SEED (the same --corpus)\n", (unsigned long long)seed, (unsigned long long)(seed + i - 1));
	return Verdict(0);
}

int Usage()
{
	fprintf(stderr, "usage: cobvm_test [fuzz SECONDS [SEED] | repro MODE SEED] [--corpus DIR] [--out DIR]\n");
	return 2;
}

} // namespace

int main(int argc, char** argv)
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	std::vector<const char*> pos;
	const char* corpus = nullptr;
	for (int i = 1; i < argc; ++i)
	{
		if (!strcmp(argv[i], "--corpus") && i + 1 < argc) corpus = argv[++i];
		else if (!strcmp(argv[i], "--out") && i + 1 < argc) g_outdir = argv[++i];
		else if (argv[i][0] == '-') return Usage();
		else pos.push_back(argv[i]);
	}
	if (pos.empty() && corpus)
	{
		fprintf(stderr, "--corpus goes with fuzz or repro: the fixed run uses its own files only, the same every time\n");
		return 2;
	}
	timeBeginPeriod(1);
	DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_worker, 0, FALSE, DUPLICATE_SAME_ACCESS);
	FILETIME t[4];
	if (!GetThreadTimes(g_worker, &t[0], &t[1], &t[2], &t[3])) { printf("cannot read the worker's CPU time (GetThreadTimes): the watchdog needs it\n"); return 2; }
	CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
	if (!SelfTest()) { printf("FAILED: the harness cannot catch what it tests for\n"); return 1; }
	if (!CheckShapes()) { printf("FAILED: CobVm's instruction shapes differ from the runner's\n"); return 1; }

	const std::vector<Built> built = BuiltFiles();
	for (const Built& b : built) g_pool.push_back({ b.name, b.cob.Bytes() });
	for (const Breakage& k : kAccepted)
	{
		std::vector<unsigned char> b = Walker().Bytes();
		k.make(b);
		g_pool.push_back({ std::string("walker, ") + k.name, b });
	}
	if (corpus) AddCorpus(corpus);

	if (pos.empty()) return FixedRun(built);
	if (!strcmp(pos[0], "fuzz") && pos.size() >= 2)
	{
		const uint64_t seed = pos.size() >= 3 ? _strtoui64(pos[2], nullptr, 10) : (GetTickCount64() * 1000003ull) ^ GetCurrentProcessId();
		return Fuzz((unsigned)atoi(pos[1]), seed);
	}
	if (!strcmp(pos[0], "repro") && pos.size() >= 3)
	{
		g_verbose = true;
		g_more = pos.size() >= 4 ? !strcmp(pos[3], "more") : MoreOf(_strtoui64(pos[2], nullptr, 10));
		RunCase(pos[1], _strtoui64(pos[2], nullptr, 10));
		printf("findings %u\n", g_nFindings);
		return g_nFindings ? 1 : 0;
	}
	return Usage();
}
