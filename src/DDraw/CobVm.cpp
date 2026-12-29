#include "config.h"

#if COB_INTERPRETER_ENABLE

#include "CobVm.h"

#include <windows.h>

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Every rule below is the engine's, DISASSEMBLED from the stock TotalA.exe (objdump -d -M intel); the
// address beside each is where it is.

namespace CobVm
{
namespace
{
	const uint32_t ST_RUN       = 0x01000000u;
	const uint32_t ST_WAIT_TURN = 0x02100000u;
	const uint32_t ST_WAIT_MOVE = 0x02200000u;
	const uint32_t ST_SLEEP     = 0x02400000u;
	const uint32_t ST_CALL      = 0x02800000u;

	// The opcodes, `word & 0x100FF000` (the runner's dispatch, 0x4B0E69).
	const uint32_t OP_MOVE = 0x10001000u, OP_TURN = 0x10002000u, OP_SPIN = 0x10003000u, OP_STOP_SPIN = 0x10004000u;
	const uint32_t OP_SHOW = 0x10005000u, OP_HIDE = 0x10006000u, OP_CACHE = 0x10007000u, OP_DONT_CACHE = 0x10008000u;
	const uint32_t OP_POPS2 = 0x10009000u, OP_NOP_PIECE = 0x1000A000u, OP_MOVE_NOW = 0x1000B000u, OP_TURN_NOW = 0x1000C000u;
	const uint32_t OP_SHADE = 0x1000D000u, OP_DONT_SHADE = 0x1000E000u, OP_EMIT_SFX = 0x1000F000u;
	const uint32_t OP_WAIT_TURN = 0x10011000u, OP_WAIT_MOVE = 0x10012000u, OP_SLEEP = 0x10013000u;
	const uint32_t OP_PUSH = 0x10021000u, OP_LOCAL = 0x10022000u, OP_POP = 0x10023000u, OP_POP_STACK = 0x10024000u;
	const uint32_t OP_ADD = 0x10031000u, OP_SUB = 0x10032000u, OP_MUL = 0x10033000u, OP_DIV = 0x10034000u;
	const uint32_t OP_AND = 0x10035000u, OP_OR = 0x10036000u, OP_XOR = 0x10037000u, OP_NOT = 0x10038000u;
	const uint32_t OP_RAND = 0x10041000u, OP_GET_UNIT = 0x10042000u, OP_GET = 0x10043000u;
	const uint32_t OP_CARGO = 0x10044000u, OP_CARRIER = 0x10045000u;
	const uint32_t OP_LT = 0x10051000u, OP_LE = 0x10052000u, OP_GT = 0x10053000u, OP_GE = 0x10054000u;
	const uint32_t OP_EQ = 0x10055000u, OP_NE = 0x10056000u, OP_LAND = 0x10057000u, OP_LOR = 0x10058000u;
	const uint32_t OP_LXOR = 0x10059000u, OP_LNOT = 0x1005A000u;
	const uint32_t OP_START = 0x10061000u, OP_CALL = 0x10062000u, OP_FRAME = 0x10063000u, OP_JUMP = 0x10064000u;
	const uint32_t OP_RETURN = 0x10065000u, OP_JUMP_ZERO = 0x10066000u, OP_SIGNAL = 0x10067000u, OP_MASK = 0x10068000u;
	const uint32_t OP_EXPLODE = 0x10071000u, OP_SET = 0x10082000u, OP_ATTACH = 0x10083000u, OP_DROP = 0x10084000u;

	// The animation block's fields, three axes each after the flag (0x4B0EC3..0x4B10B3).
	const int F_FLAG = 0, F_MOVE_TARGET = 1, F_MOVE_SPEED = 4, F_TURN_TARGET = 7, F_TURN_SPEED = 10;
	const int F_SPIN_TARGET = 13, F_SPIN_ACCEL = 16;

	// PrimitiveStruct::Flags
	const unsigned VISIBLE = 1u, CACHED = 2u, SHADED = 4u;

	const unsigned char UNSET = 0xFFu;

	// Program::starts, a byte a code word
	const unsigned char AT_UNREACHED = 0, AT_INSTRUCTION = 1, AT_OPERAND = 2, AT_QUEUED = 4;

	__forceinline int32_t Add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
	__forceinline int32_t Sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
	__forceinline int32_t Mul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }

	// The engine's `cdq; idiv` (DIV's, 0x4B150F..0x4B1510): a divisor of 0, and INT_MIN / -1, fault there and end
	// the game. Neither faults here: x / 0 is 1000, the result Spring's COB interpreter gives ("infinity"),
	// and INT_MIN / -1 wraps to INT_MIN as ADD, SUB and MUL wrap. MOVE, TURN, SPIN and STOP_SPIN divide
	// by the object's rate through it too, where the engine's `idiv [edi+4]` does (0x4B0EDE, 0x4B0F7B,
	// 0x4B1031, 0x4B1047, 0x4B10AB), so a rate of 0 gives 1000 there as well.
	__forceinline int32_t Div(int32_t a, int32_t b)
	{
		if (b == 0) return 1000;
		if (b == -1 && a == INT_MIN) return INT_MIN;
		return a / b;
	}

	__forceinline uint32_t Word(const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
	__forceinline void SetWord(unsigned char* p, uint32_t v) { memcpy(p, &v, 4); }

	// ---- the file ----------------------------------------------------------------------------------

	struct Shape
	{
		unsigned length, need, put;
		bool piece, axis, terminal;
		uint32_t kind;
	};

	// Each opcode the runner implements: its length in words, the words it pops (`need`) and pushes
	// (`put`), whether it names a piece and an axis. Every other word is terminal: the runner kills
	// its thread (0x4B1B60).
	Shape ShapeOf(uint32_t word)
	{
		Shape o = { 1, 0, 0, false, false, false, word & 0x100FF000u };
		switch (o.kind)
		{
		case OP_MOVE: case OP_TURN: case OP_SPIN:
			o.length = 3; o.need = 2; o.piece = o.axis = true; break;
		case OP_STOP_SPIN: case OP_MOVE_NOW: case OP_TURN_NOW:
			o.length = 3; o.need = 1; o.piece = o.axis = true; break;
		case OP_SHOW: case OP_HIDE: case OP_CACHE: case OP_DONT_CACHE:
		case OP_NOP_PIECE: case OP_SHADE: case OP_DONT_SHADE:
			o.length = 2; o.piece = true; break;
		case OP_POPS2:
			o.length = 2; o.need = 2; o.piece = true; break;
		case OP_EMIT_SFX: case OP_EXPLODE:
			o.length = 2; o.need = 1; o.piece = true; break;
		case OP_WAIT_TURN: case OP_WAIT_MOVE:
			o.length = 3; o.piece = o.axis = true; break;
		case OP_SLEEP: case OP_POP_STACK: case OP_SIGNAL: case OP_MASK: case OP_DROP:
			o.need = 1; break;
		case OP_PUSH: o.length = 2; o.put = 1; break;
		case OP_LOCAL: o.put = 1; break;
		case OP_POP: o.length = 2; o.need = 1; break;
		case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_AND: case OP_OR: case OP_XOR: case OP_RAND:
		case OP_LT: case OP_LE: case OP_GT: case OP_GE: case OP_EQ: case OP_NE: case OP_LAND: case OP_LOR: case OP_LXOR:
			o.need = 2; o.put = 1; break;
		case OP_NOT: case OP_LNOT: case OP_GET_UNIT: case OP_CARGO:
			o.need = 1; o.put = 1; break;
		case OP_CARRIER: o.put = 1; break;
		case OP_GET: o.need = 5; o.put = 1; break;
		case OP_START: case OP_CALL: case OP_FRAME: o.length = 3; break;
		case OP_JUMP: o.length = 2; break;
		case OP_RETURN: break;
		case OP_JUMP_ZERO: o.length = 2; o.need = 1; break;
		case OP_SET: o.need = 2; break;
		case OP_ATTACH: o.need = 3; break;
		default: o.terminal = true; break;
		}
		return o;
	}

	// The words a START or CALL takes, and an instruction's: START and CALL their argc.
	unsigned Need(const Program& p, uint32_t pc, const Shape& o)
	{
		return o.kind == OP_START || o.kind == OP_CALL ? p.code[pc + 2] : o.need;
	}

	// An instruction's operands, against the file. `strict` for the validation; EXACT leaves to the
	// engine's own handling a child script past the entries (0x4B08C5: refused, as a full pool), a POP
	// of no kind (0x4B1419: skipped) and a local past the record (Guard() checks its address).
	const char* Operands(const Program& p, uint32_t pc, const Shape& o, bool strict)
	{
		if (pc >= p.words || o.length > p.words - pc) return "an instruction runs past the code";
		if (o.length == 1) return nullptr;
		const uint32_t a = p.code[pc + 1];
		// An instruction with an axis indexes the animation block, kAnimWords for each of the script's
		// pieces (0x4B0EC3..0x4B10B3); every other reaches only the model, through Posed(), or nothing.
		if (o.axis && a >= p.pieces) return "a moved or turned piece past the script's pieces";
		if (o.axis && p.code[pc + 2] >= 3) return "an axis outside X, Y, Z";
		if (o.kind == OP_PUSH || o.kind == OP_POP)
		{
			const uint32_t selector = p.code[pc] & 7u;
			if (strict && selector == 2 && a >= kWords) return "a local past the record's stack";
			if (selector == 4 && a >= p.statics) return "a static past the statics";
			if (selector != 2 && selector != 4 && !(selector == 1 && o.kind == OP_PUSH) && (strict || o.kind == OP_PUSH))
				return "a variable of no kind";     // PUSH's pushes the runner's stale local (0x4B13CC)
		}
		if (o.kind == OP_START || o.kind == OP_CALL)
		{
			if (strict && a >= p.scripts) return "a child script past the entries";
			if (p.code[pc + 2] > kWords) return "a child's arguments past its stack";
		}
		if (o.kind == OP_FRAME) return "0x10063000, which pops into the runner's own frame";
		return nullptr;
	}

	// A table of `count` entries of `stride` bytes at `offset`, inside the file.
	bool Within(size_t size, uint32_t offset, uint32_t count, unsigned stride)
	{
		return offset <= size && count <= (size - offset) / stride;
	}

	// The same, past the header and word-aligned. Past the header above all: each relocation loop
	// re-reads its count and its table's pointer from the header on every pass (0x4B24CC, 0x4B24E4,
	// 0x4B24F2, 0x4B2512, 0x4B2522), so a table over the header rewrites its own bounds.
	bool Placed(size_t size, uint32_t offset, uint32_t count, unsigned stride)
	{
		return Within(size, offset, count, stride) && offset >= sizeof(CobHeader) && !(offset & 3);
	}

	// A table: Placed(), or any offset for none, which nothing reads.
	bool Region(size_t size, uint32_t offset, uint32_t count, unsigned stride)
	{
		return !count || Placed(size, offset, count, stride);
	}

	// The header's counts and offsets, as the file holds them before the load relocates the offsets.
	struct Header
	{
		uint32_t scripts, pieces, words, statics, sounds;
		uint32_t entries, scriptNames, pieceNames, code, soundTable;
	};

	uint32_t Offset(const void* stored) { return (uint32_t)reinterpret_cast<uintptr_t>(stored); }

	Header Read(const unsigned char* blob)
	{
		const CobHeader* c = reinterpret_cast<const CobHeader*>(blob);
		Header h;
		h.scripts = (uint32_t)c->MethodCount;
		h.pieces = (uint32_t)c->PieceCount;
		h.words = (uint32_t)c->BytecodeLength;
		h.statics = (uint32_t)c->StaticVariablesCount;
		h.sounds = (uint32_t)c->SoundCount;
		h.entries = Offset(c->MethodEntryPoints);
		h.scriptNames = Offset(c->MethodNameOffsets);
		h.pieceNames = Offset(c->PieceNameOffsets);
		h.code = Offset(c->ByteCodeStart);
		h.soundTable = Offset(c->Sounds);
		return h;
	}

	bool Overlap(uint32_t a, uint32_t an, uint32_t b, uint32_t bn)
	{
		return an && bn && a < b + bn && b < a + an;
	}

	// Whether bytes [at, at + n) overlap a word the load relocates in the sound table: the second word
	// of each of its `count` 8-byte entries at `table` (0x4B2512).
	bool UnderSound(uint32_t at, uint32_t n, uint32_t table, uint32_t count)
	{
		const uint64_t first = (uint64_t)table + 4, lo = at, hi = (uint64_t)at + n;
		const uint64_t k = lo < first + 4 ? 0 : (lo - first - 4) / 8 + 1;      // the first word ending past lo
		return n && k < count && first + 8 * k < hi;
	}

	// Whether the name at `offset` is a whole string in the file, past its header, that no relocation
	// writes into. The load makes a pointer of it (0x4B24BE, 0x4B24E4), and the engine's lookups
	// (0x4B0A70, 0x4B0BC0), the model's build (0x45A9F5) and Index() read through it. The tables'
	// lengths are inside the file (Region()), so they do not wrap.
	bool NameInside(const unsigned char* blob, size_t size, const Header& h, uint32_t offset)
	{
		if (offset < sizeof(CobHeader) || offset >= size) return false;
		const unsigned char* end = static_cast<const unsigned char*>(memchr(blob + offset, 0, size - offset));
		if (!end) return false;
		const uint32_t bytes = (uint32_t)(end - (blob + offset)) + 1;
		return !Overlap(offset, bytes, h.scriptNames, h.scripts * 4) && !Overlap(offset, bytes, h.pieceNames, h.pieces * 4) &&
			!UnderSound(offset, bytes, h.soundTable, h.sounds);
	}

	// Every instruction reachable from an entry: whole inside the code, operands inside the file,
	// no branch into an operand, the code's end reached only onto a terminal zero.
	const char* ControlFlow(Program* p, uint32_t* at)
	{
		uint32_t* queue = (uint32_t*)malloc(((size_t)p->words + 1) * sizeof *queue);
		if (!queue) return "no memory";
		uint32_t head = 0, tail = 0;
		const char* error = nullptr;
		for (uint32_t i = 0; i < p->scripts; ++i)
		{
			const uint32_t pc = p->entries[i];
			if (!p->starts[pc]) { queue[tail++] = pc; p->starts[pc] = AT_QUEUED; }
		}
		while (head < tail && !error)
		{
			const uint32_t pc = queue[head++];
			*at = pc;
			p->starts[pc] = AT_INSTRUCTION;
			if (pc == p->words) continue;
			const Shape o = ShapeOf(p->code[pc]);
			if ((error = Operands(*p, pc, o, true)) != nullptr) break;
			for (uint32_t j = 1; j < o.length && !error; ++j)
			{
				if (p->starts[pc + j] == AT_INSTRUCTION || p->starts[pc + j] == AT_QUEUED) error = "an operand that is a branch's target";
				p->starts[pc + j] = AT_OPERAND;
			}
			if (error || o.terminal || o.kind == OP_RETURN) continue;
			uint32_t next[2], n = 0;
			if (o.kind == OP_JUMP || o.kind == OP_JUMP_ZERO) next[n++] = p->code[pc + 1];
			if (o.kind != OP_JUMP) next[n++] = pc + o.length;
			for (uint32_t j = 0; j < n && !error; ++j)
			{
				const uint32_t target = next[j];
				if (target > p->words || (target == p->words && !p->terminalZero)) error = "the code's end, with no terminal zero";
				else if (p->starts[target] == AT_OPERAND) error = "a branch into an operand";
				else if (!p->starts[target]) { queue[tail++] = target; p->starts[target] = AT_QUEUED; }
			}
		}
		free(queue);
		return error;
	}

	// THE STACK PROOF: an interval analysis over the graph ControlFlow() validated, giving each
	// instruction the bounds [lo, hi] of the words a running record holds on entering it.
	// - A thread enters a script with 0 to 4 words from the engine (0x4B0940: none; 0x4B0B00: argc of
	//   the four it writes; the query 0x4B0C40: four), so every entry is [0, 4]. A START or CALL child
	//   enters with none: the allocator leaves sp at -1 (0x4B090C) and the arguments land in
	//   stack[0..argc-1] (0x4B18C8..0x4B18E9), which is a write to the child's record, not its words.
	// - An instruction takes `need` and leaves `put`. A START refused by a full pool leaves its argc
	//   on the parent's stack (0x4B18C2), a started one takes them: with `refusals` its successor holds
	//   [lo - argc, hi], without them [lo - argc, hi - argc]. A CALL's successor runs only after its
	//   child returns or is killed, with the argc taken; a refused CALL waits on -1 for ever
	//   (0x4B1965). RETURN and the terminal words have no successor.
	// Bounds only widen, so the walk ends; a state past `limit` words anywhere makes the program unbounded.
	bool Widen(unsigned char* lo, unsigned char* hi, uint32_t pc, unsigned l, unsigned h)
	{
		bool changed = false;
		if (lo[pc] == UNSET || l < lo[pc]) { lo[pc] = (unsigned char)l; changed = true; }
		if (h > hi[pc]) { hi[pc] = (unsigned char)h; changed = true; }
		return changed;
	}

	// The proof's work queue, words + 1 entries each, made once for a file's proofs.
	struct Queue
	{
		unsigned char* queued;
		uint32_t* queue;
	};

	bool Prove(const Program& p, bool refusals, unsigned char* lo, unsigned char* hi, unsigned limit, const Queue& w)
	{
		const uint32_t n = p.words + 1;
		unsigned char* const queued = w.queued;
		uint32_t* const queue = w.queue;
		memset(queued, 0, n);
		memset(lo, UNSET, n);
		memset(hi, 0, n);
		uint32_t head = 0, tail = 0;
		for (uint32_t i = 0; i < p.scripts; ++i)
		{
			const uint32_t pc = p.entries[i];
			if (Widen(lo, hi, pc, 0, 4) && !queued[pc]) { queued[pc] = 1; queue[tail++ % n] = pc; }
		}
		while (head != tail)
		{
			const uint32_t pc = queue[head++ % n];
			queued[pc] = 0;
			if (pc == p.words) continue;
			const Shape o = ShapeOf(p.code[pc]);
			if (o.terminal || o.kind == OP_RETURN) continue;
			const unsigned need = Need(p, pc, o);
			if (hi[pc] < need) continue;            // every state below need: the program does not run FAST
			const unsigned l = (lo[pc] > need ? lo[pc] : need) - need + o.put;
			const unsigned h = (refusals && o.kind == OP_START ? hi[pc] : hi[pc] - need) + o.put;
			if (h > limit) return false;
			uint32_t next[2], k = 0;
			if (o.kind == OP_JUMP || o.kind == OP_JUMP_ZERO) next[k++] = p.code[pc + 1];
			if (o.kind != OP_JUMP) next[k++] = pc + o.length;
			for (uint32_t j = 0; j < k; ++j)
				if (Widen(lo, hi, next[j], l, h) && !queued[next[j]]) { queued[next[j]] = 1; queue[tail++ % n] = next[j]; }
		}
		return true;
	}

	// The most words a record holds under a proof's lo and hi, before or after any instruction, and
	// whether it holds at most kWords wherever it waits: after a SLEEP's pop, at a turn or move wait, and
	// at a CALL with its child's words still on it (a refused one waits for ever so). THE DEEP STACK
	// needs the latter: its extension then holds nothing while a record is not running.
	unsigned Deepest(const Program& p, const unsigned char* lo, const unsigned char* hi, bool* waitsInRecord)
	{
		unsigned deepest = 0;
		*waitsInRecord = true;
		for (uint32_t pc = 0; pc < p.words; ++pc)
		{
			if (p.starts[pc] != AT_INSTRUCTION || lo[pc] == UNSET) continue;
			const Shape o = ShapeOf(p.code[pc]);
			const unsigned h = hi[pc], need = Need(p, pc, o);
			const unsigned after = (h > need ? h - need : 0) + o.put;
			if (h > deepest) deepest = h;
			if (after > deepest) deepest = after;
			const unsigned held = o.kind == OP_SLEEP ? (h ? h - 1 : 0) :
				o.kind == OP_WAIT_TURN || o.kind == OP_WAIT_MOVE || o.kind == OP_CALL ? h : 0;
			if (held > kWords) *waitsInRecord = false;
		}
		return deepest;
	}

	// FAST when bounded with every START taken and every reachable instruction finds the words it pops
	// (RETURN aside: with no word its pop reads the record's completion word, as the engine's does).
	const char* Fast(const Program& p)
	{
		for (uint32_t pc = 0; pc < p.words; ++pc)
		{
			if (p.starts[pc] != AT_INSTRUCTION || p.lo[pc] == UNSET) continue;
			const Shape o = ShapeOf(p.code[pc]);
			if (o.terminal) continue;
			if (o.kind != OP_RETURN && p.lo[pc] < Need(p, pc, o)) return "a pop a path may make from an empty stack";
		}
		return nullptr;
	}

	// ---- the object ------------------------------------------------------------------------------

	struct Run
	{
		unsigned char* object;
		const Program* p;
		Schedule* s;
		Host* host;
		int32_t* statics;
		int32_t* anim;
		Object3doStruct* model;
		uint32_t* count;
		int32_t rate;
		int32_t* deep;              // the extension, Vm::deep
		Record* more;               // Vm::more
		uint32_t* waits;            // Vm::waits
		unsigned threads;           // the records: eight, or Vm::threads with `more`
		uint32_t words;             // a record's stack: 32, and a deep program's extension with it
	};

	unsigned Threads(const Vm& vm) { return vm.more ? vm.threads : kThreads; }

	Record* SlotOf(const Vm& vm, unsigned slot)
	{
		return slot < kThreads ? RecordAt(vm.object, slot) : vm.more + (slot - kThreads);
	}

	// The records to visit: past them every one is free (Schedule::top).
	__forceinline unsigned Top(const Schedule* s, unsigned threads) { return s->top ? s->top : threads; }

	// The pointers are the object's header words below the records, which no write of a script reaches
	// (Guard()), so they hold for the whole call.
	Run Open(const Vm& vm)
	{
		Run r;
		r.object = vm.object;
		r.p = vm.program;
		r.s = vm.schedule;
		r.host = vm.host;
		r.statics = *reinterpret_cast<int32_t**>(vm.object + kStatics);
		r.anim = *reinterpret_cast<int32_t**>(vm.object + kAnim);
		r.model = *reinterpret_cast<Object3doStruct**>(vm.object + kModel);
		r.count = reinterpret_cast<uint32_t*>(vm.object + kCount);
		r.rate = (int32_t)Word(vm.object + kRate);
		r.deep = vm.program->deep ? vm.deep : nullptr;
		r.more = vm.more;
		r.waits = vm.waits;
		r.threads = Threads(vm);
		r.words = kWords + (r.deep ? vm.program->deep : 0);
		return r;
	}

	__forceinline Record& At(const Run& r, unsigned slot)
	{
		return slot < kThreads ? *RecordAt(r.object, slot) : r.more[slot - kThreads];
	}

	// Whether a record lies outside the object (MORE THREADS, CobVm.h).
	__forceinline bool IsMore(const Run& r, const Record& rec)
	{
		return r.more && &rec >= r.more && &rec < r.more + (r.threads - kThreads);
	}

	// A record's stack as the engine addresses it, `rec + 0x24 + 4 * sp` for any sp (0x4B0E8F..): EXACT
	// reaches the records around it through it, as the engine's does.
	__forceinline int32_t* Stack(Record& rec)
	{
		return reinterpret_cast<int32_t*>(reinterpret_cast<unsigned char*>(&rec) + kHeaderBytes);
	}

	// A running record's stack words: the engine's addressing, and for a deep program (kDeep) the words
	// from 32 in the record's extension -- what lies below word 0 stays the record's header, as the
	// engine's.
	template <bool kDeep>
	struct Words
	{
		int32_t* st;
		int32_t* ext;
		__forceinline int32_t& operator[](int32_t i) const
		{
			return kDeep && i >= (int32_t)kWords ? ext[i - (int32_t)kWords] : st[i];
		}
	};

	template <bool kDeep>
	__forceinline Words<kDeep> WordsOf(const Run& r, Record& rec, unsigned slot)
	{
		const Words<kDeep> w = { Stack(rec), kDeep ? r.deep + slot * r.p->deep : nullptr };
		return w;
	}

	// The pieces follow the header (0x480C40). A piece's three positions are XPos, ZPos, YPos and its
	// three angles XTurn, ZTurn, YTurn, each in axis order, so an axis indexes from the first.
	__forceinline PrimitiveStruct* Prim(Object3doStruct* model, int piece)
	{
		return reinterpret_cast<PrimitiveStruct*>(model + 1) + piece;
	}

	// Whether the model has the piece. The engine sizes the model from the 3DO alone (0x45A97F..0x45A98F)
	// and indexes it with the script's piece unchecked, so a script naming more pieces than its 3DO
	// reaches past the allocation. Every model access below goes through this bound: such a piece reads
	// as 0 and is written nowhere, an effect placed at it is not made, a move or turn on it arrives at
	// once (StepAnim()), and the thread goes on.
	__forceinline bool Posed(const Object3doStruct* model, int piece)
	{
		return model && (uint32_t)piece < (uint32_t)model->NumParts;
	}

	// vt+0x14 0x480C30, vt+0x18 0x480CB0: a piece's position and angle on an axis
	__forceinline int32_t Pos(Object3doStruct* model, int piece, int axis)
	{
		return Posed(model, piece) ? (&Prim(model, piece)->XPos)[axis] : 0;
	}
	__forceinline int32_t Angle(Object3doStruct* model, int piece, int axis)
	{
		return Posed(model, piece) ? (&Prim(model, piece)->XTurn)[axis] : 0;
	}

	// What a pose change does besides the value (0x480C7B..0x480CA7): the piece's stamp cleared, the
	// model marked changed, and a cached piece drops the model's bake.
	void PoseChanged(Object3doStruct* model, PrimitiveStruct* prim)
	{
		prim->DrawState = 0;
		model->PoseChanged = 1;
		if (prim->Flags & CACHED) model->TimeVisible = 0;
	}

	// vt+0x00 0x480C50, only when the value differs
	void SetPos(Object3doStruct* model, int piece, int axis, int32_t v)
	{
		if (!Posed(model, piece)) return;
		PrimitiveStruct* prim = Prim(model, piece);
		int* pos = &prim->XPos;
		if (pos[axis] == v) return;
		pos[axis] = v;
		PoseChanged(model, prim);
	}

	// vt+0x04 0x480CE0: the low 16 bits, only when they differ
	void SetAngle(Object3doStruct* model, int piece, int axis, int32_t v)
	{
		if (!Posed(model, piece)) return;
		PrimitiveStruct* prim = Prim(model, piece);
		unsigned short* turn = &prim->XTurn;
		if (turn[axis] == (uint16_t)v) return;
		turn[axis] = (uint16_t)v;
		PoseChanged(model, prim);
	}

	// vt+0x08 0x480D50 (SHOW 1, HIDE 0): bit 0, only when it differs; the model is not marked
	void SetVisible(Object3doStruct* model, int piece, unsigned on)
	{
		if (!Posed(model, piece)) return;
		PrimitiveStruct* prim = Prim(model, piece);
		const uint16_t f = prim->Flags;
		if ((f & VISIBLE) == on) return;
		prim->Flags = (uint16_t)((f & ~VISIBLE) | on);
		prim->DrawState = 0;
		if (prim->Flags & CACHED) model->TimeVisible = 0;
	}

	// vt+0x0C 0x480DB0 (CACHE, bit 1), vt+0x10 0x480DF0 (SHADE, bit 2): always written, and the
	// model's composite dropped
	void SetFlag(Object3doStruct* model, int piece, unsigned bit, bool on)
	{
		if (!Posed(model, piece)) return;
		PrimitiveStruct* prim = Prim(model, piece);
		prim->Flags = (uint16_t)((prim->Flags & ~bit) | (on ? bit : 0u));
		model->BodyImage = nullptr;
	}

	// The record Alloc() gives the script, without taking it; -1 where it refuses.
	int Takes(const Run& r, uint32_t script)
	{
		if (script >= r.p->scripts) return -1;
		const unsigned top = Top(r.s, r.threads);
		for (unsigned slot = 0; slot < top; ++slot)
			if (!At(r, slot).status) return (int)slot;
		return top < r.threads ? (int)top : -1;
	}

	// COBEngine_AllocThread 0x4B08C0: -1 for a script the file lacks and for a full pool alike; the
	// first record from 0 whose status word is 0, the rest of it as its last thread left it.
	int Alloc(const Run& r, int script)
	{
		const int slot = Takes(r, (uint32_t)script);
		if (slot < 0) return -1;
		Record& rec = At(r, (unsigned)slot);
		rec.status = ST_RUN;
		rec.pc = r.p->entries[script];
		rec.sp = -1;
		rec.callback = 0;
		rec.mask = 1;
		r.s->written[slot / 32u] &= ~(1u << slot % 32u);
		++*r.count;
		if (r.s->top && (unsigned)slot >= r.s->top) r.s->top = (unsigned)slot + 1u;
		return slot;
	}

	// RETURN, a signal, an unknown word (0x4B19E7, 0x4B1A99, 0x4B1B60): the status word and the count
	void Release(const Run& r, unsigned slot)
	{
		At(r, slot).status = 0;
		--*r.count;
	}

	// A thread this stops: reported, and released unless it was freed already -- by an entry inside a
	// call out or a word onto its status, which the engine's runner runs on (0x4B1BDC).
	void Stop(const Run& r, Record& rec, unsigned slot)
	{
		r.host->Stopped(rec.pc);
		if (rec.status) Release(r, slot);
	}

	// every record waiting in a CALL on `slot` goes runnable (0x4B19FF, 0x4B1AB1)
	void WakeCallers(const Run& r, unsigned slot)
	{
		const unsigned top = Top(r.s, r.threads);
		for (unsigned k = 0; k < top; ++k)
		{
			Record& rec = At(r, k);
			if ((rec.status & 0xFFF00000u) == ST_CALL && rec.child == (int32_t)slot) rec.status = ST_RUN;
		}
	}

	// The two-operand words (0x4B1479..0x4B18AB): `b` popped, `a` rewritten in place. NOT and
	// LOGICAL_NOT neither pop nor push.
	template <bool kDeep>
	void Arith(const Words<kDeep>& st, Record& rec, uint32_t op)
	{
		if (op == OP_NOT) { st[rec.sp] = ~st[rec.sp]; return; }
		if (op == OP_LNOT) { st[rec.sp] = st[rec.sp] == 0; return; }
		const int32_t b = st[rec.sp--];
		const int32_t a = st[rec.sp];
		int32_t v;
		switch (op)
		{
		case OP_ADD:  v = Add(a, b); break;
		case OP_SUB:  v = Sub(a, b); break;
		case OP_MUL:  v = Mul(a, b); break;
		case OP_DIV:  v = Div(a, b); break;
		case OP_AND:  v = a & b; break;
		case OP_OR:   v = a | b; break;
		case OP_XOR: case OP_LXOR: v = a ^ b; break;     // LXOR, 0x4B1875: the bitwise word
		case OP_LT:   v = a < b; break;
		case OP_LE:   v = a <= b; break;
		case OP_GT:   v = a > b; break;
		case OP_GE:   v = a >= b; break;
		case OP_EQ:   v = a == b; break;
		case OP_NE:   v = a != b; break;
		case OP_LAND: v = a && b; break;
		default:      v = a || b; break;    // OP_LOR, the one word left that Execute sends here
		}
		st[rec.sp] = v;
	}


	// A record's stack word i as an offset from the object: the engine forms `rec + 0x24 + 4 * i` in
	// 32 bits (0x4B0E8F..), so it wraps as the engine's does.
	__forceinline uint32_t WordAt(const Run& r, const Record& rec, uint32_t i)
	{
		return (uint32_t)((uintptr_t)&rec - (uintptr_t)r.object) + kHeaderBytes + 4u * i;
	}

	// The record at an offset from the object and the offset inside it, or -1 outside every record.
	__forceinline int SlotAt(uint32_t off, uint32_t& inside)
	{
		const uint32_t at = off - kRecords;
		if (at >= kThreads * kRecordBytes) return -1;
		const uint32_t k = at / kRecordBytes;
		inside = at - k * kRecordBytes;
		return (int)k;
	}

	__forceinline bool Written(const Schedule* s, unsigned slot) { return (s->written[slot / 32u] >> slot % 32u) & 1u; }
	__forceinline void MarkWritten(Schedule* s, unsigned slot) { s->written[slot / 32u] |= 1u << slot % 32u; }

	__forceinline bool Readable(uint32_t off) { return off < kObjectBytes; }   // every offset is a multiple of 4

	// Words first..first+n-1 of the record's own stack, a deep program's extension with it: what
	// MayRead() and MayWrite() always pass, so EXACT checks nothing there.
	__forceinline bool Own(const Run& r, uint32_t first, uint32_t n) { return first < r.words && n <= r.words - first; }

	// Where a write may land: inside the object past its header line, but not on the model's pointer
	// or on the writing record's own pc or sp (GuardWhole()). A status written runs on as the engine's
	// does: every reader of one bounds it, and a START or CALL that would take the record stops.
	__forceinline bool Writable(const Run& r, const Record& rec, uint32_t off)
	{
		if (off < kRecords || off >= kObjectBytes || off == kModel) return false;
		const uint32_t own = (uint32_t)((uintptr_t)&rec - (uintptr_t)r.object);
		return off != own + offsetof(Record, pc) && off != own + offsetof(Record, sp);
	}

	// A write Writable() let through: one onto a record's completion object marks that record written.
	__forceinline void Wrote(const Run& r, uint32_t off)
	{
		uint32_t inside;
		const int slot = SlotAt(off, inside);
		if (slot >= 0 && inside == offsetof(Record, callback))
			MarkWritten(r.s, (unsigned)slot);
	}

	// The same three questions for a record outside the object, whose neighbours are not the engine's:
	// past its own words it reaches its own header alone, by the rules Writable() and Wrote() have.
	__forceinline bool OwnHeader(uint32_t i) { return i >= 0u - kHeaderBytes / 4u; }
	bool MayWriteMore(const Run& r, const Record& rec, uint32_t i)
	{
		if (!OwnHeader(i)) return false;
		const uint32_t inside = kHeaderBytes + 4u * i;
		if (inside == offsetof(Record, pc) || inside == offsetof(Record, sp)) return false;
		if (inside == offsetof(Record, callback)) MarkWritten(r.s, kThreads + (unsigned)(&rec - r.more));
		return true;
	}

	// EXACT, stack word or local i of the running record: its own words always; past a deep program's
	// extension (or past 32 when it has none) nothing, the thread stops; below word 0, and past 32 in
	// the engine's layout, the engine's address, which must be inside the object.
	__forceinline bool MayRead(const Run& r, const Record& rec, uint32_t i)
	{
		if (i < r.words) return true;
		if (r.p->deep && (int32_t)i >= 0) return false;
		if (IsMore(r, rec)) return OwnHeader(i);
		return Readable(WordAt(r, rec, i));
	}

	// The same for a write, which must also pass Writable() and is marked if it lands on a completion.
	__forceinline bool MayWrite(const Run& r, const Record& rec, uint32_t i)
	{
		if (i < r.words) return true;
		if (r.p->deep && (int32_t)i >= 0) return false;
		if (IsMore(r, rec)) return MayWriteMore(r, rec, i);
		const uint32_t off = WordAt(r, rec, i);
		if (!Writable(r, rec, off)) return false;
		Wrote(r, off);
		return true;
	}

	// A deep program's record waits holding at most 32 words, so its extension is empty whenever it is
	// not running: the words a SLEEP leaves after its pop, a turn or move wait, a CALL after its child
	// takes its words (a refused one keeps them).
	__forceinline bool WaitsInRecord(const Run& r, const Record& rec, const Shape& o, uint32_t pc)
	{
		const int64_t words = (int64_t)rec.sp + 1;
		int64_t held;
		switch (o.kind)
		{
		case OP_SLEEP: held = words - 1; break;
		case OP_WAIT_TURN: case OP_WAIT_MOVE: held = words; break;
		case OP_CALL: held = Takes(r, r.p->code[pc + 1]) >= 0 ? words - (int32_t)r.p->code[pc + 2] : words; break;
		default: return true;
		}
		return held <= (int64_t)kWords;
	}

	// LOCAL, POP_STACK and a POP of no kind move only pc or sp: no stack word is read or written.
	__forceinline bool MovesNoWords(const Shape& o, uint32_t sel)
	{
		return o.kind == OP_LOCAL || o.kind == OP_POP_STACK || (o.kind == OP_POP && sel != 2 && sel != 4);
	}

	// EXACT: whether the instruction at the record's pc may run, by CobVm.h's TWO WAYS TO RUN. The stack
	// words: an instruction pops `need` from sp and writes `put` from where they began; RETURN with a
	// completion reads stack[sp] whatever sp is (0x4B19DA); MovesNoWords() moves none; a START's or
	// CALL's child takes its words into its own record, which needs no check -- but for the running
	// record itself: an entry inside a call out or a word onto its status can free it (its RETURN, a
	// SIGNAL) and it runs on, as the engine's runner does (0x4B1BDC), and Alloc() would take it again
	// and reset its sp before the child's words are copied from below it, so that START or CALL stops.
	// A write onto the running record's own pc or sp stops the thread because this does not mirror its
	// order against the handler's own writes. A completion object a script's word overwrote (Wrote())
	// is harmless until RETURN calls through it (its vtable, 0x4B19E5): the record's next taking clears
	// it (the allocator 0x4B08C0, at 0x4B0913). Every other access is the engine's, into the record's
	// neighbours and their headers too, whose every field is bounded where it is used. A deep program's
	// words from 32 are its extension's (THE DEEP STACK, CobVm.h): a word past it stops the thread,
	// where the engine's would write the next records, and so does a wait that would leave words in it
	// (WaitsInRecord()).
	bool GuardWhole(const Run& r, Record& rec, unsigned slot)
	{
		const Program& p = *r.p;
		const uint32_t pc = rec.pc;
		if (pc >= p.words) return pc == p.words && p.terminalZero;
		const uint32_t word = p.code[pc];
		const Shape o = ShapeOf(word);
		if (o.terminal) return true;                    // the engine's own kill (0x4B1B60)
		// an instruction ControlFlow() reached in a valid program passed Operands() strict, which holds
		// every check of the lenient one
		if (!(p.valid && p.starts[pc] == AT_INSTRUCTION) && Operands(p, pc, o, false)) return false;
		if (p.deep && !WaitsInRecord(r, rec, o, pc)) return false;
		const uint32_t sel = word & 7u, sp = (uint32_t)rec.sp;
		const bool local = (o.kind == OP_PUSH || o.kind == OP_POP) && sel == 2;
		if (local && o.kind == OP_PUSH && !MayRead(r, rec, p.code[pc + 1])) return false;
		const int taken = o.kind == OP_START || o.kind == OP_CALL ? Takes(r, p.code[pc + 1]) : -2;
		uint32_t first = 0, reads = 0, writes = 0;
		if (o.kind == OP_RETURN)
		{
			if (rec.callback)
			{
				if (Written(r.s, slot)) return false;
				first = sp; reads = 1;
			}
		}
		else if (taken == (int)slot)
			return false;       // the running record itself, freed while it runs: Alloc() resets its sp
		else if (taken != -1 && !MovesNoWords(o, sel))     // -1: START or CALL refused, no word moves
		{
			reads = Need(p, pc, o);
			writes = o.put;
			first = sp - reads + 1;
		}
		for (uint32_t k = 0; k < reads; ++k)
			if (!MayRead(r, rec, first + k)) return false;
		// at most one word written: `put` is 0 or 1, and a POP to a local puts none on the stack
		const bool writesWord = writes || (local && o.kind == OP_POP);
		const uint32_t at = local && o.kind == OP_POP ? p.code[pc + 1] : first;
		return !writesWord || MayWrite(r, rec, at);
	}

	// The check of every instruction: one Plain() marked needs none when the words it pops and puts are
	// the record's own; GuardWhole() otherwise.
	__forceinline bool Guard(const Run& r, Record& rec, unsigned slot)
	{
		const uint32_t pc = rec.pc;
		const uint32_t g = pc < r.p->words ? r.p->plain[pc] : 0;
		if (g)
		{
			const uint32_t need = g & 63u, put = (g >> 6) & 3u;
			if (Own(r, (uint32_t)rec.sp - need + 1u, need > put ? need : put)) return true;
		}
		return GuardWhole(r, rec, slot);
	}

	// The word a call out of the object pushes (GET, the cargo reads): the call may have run this
	// record again (an entry on the object, which makes it EXACT) and moved sp anywhere, so EXACT
	// checks the write as Guard() does. False when the thread stops.
	template <bool kDeep>
	__forceinline bool PushAfterCall(const Run& r, Record& rec, const Words<kDeep>& st, int32_t v)
	{
		const uint32_t at = (uint32_t)rec.sp + 1u;
		if (r.s->exact && !MayWrite(r, rec, at)) return false;
		rec.sp = (int32_t)at;
		st[rec.sp] = v;
		return true;
	}

	// How often a script may jump back without once sleeping, waiting or returning. It is a count, so
	// every machine with this check stops the same script at the same word; a script that comes near it
	// holds the game up for a good part of a second each time it runs.
	const uint32_t kMostJumpsBack = 10000000;

	template <bool kExact, bool kDeep> void Execute(const Run& r, unsigned slot);

	// The runner's opcode loop (0x4B0E59..0x4B1BDC): a running record runs until it blocks or ends.
	// FAST, the proof holds every access inside the record, the statics and the animation (the model's
	// are Posed()'s);
	// EXACT, Guard() checks each instruction first. After a call out of the object (GET, the cargo
	// reads, the effects) the next pc is the record's pc as the call left it, which the engine reads
	// back there (0x4B1BD5, 0x4B12DB, 0x4B1B3D): a call that starts a script on this object at once runs
	// this record again from this instruction. Such an entry, or a START a full pool refuses in a
	// program bounded only when they are taken, makes the object EXACT, and the record goes on so.
	template <bool kExact, bool kDeep>
	void Execute(const Run& r, unsigned slot)
	{
		Record& rec = At(r, slot);
		const Words<kDeep> st = WordsOf<kDeep>(r, rec, slot);
		const uint32_t* code = r.p->code;
		const uint32_t words = r.p->words;
		uint32_t backwards = 0;
		for (;;)
		{
			if (kExact && !Guard(r, rec, slot)) { Stop(r, rec, slot); return; }
			const uint32_t pc = rec.pc;
			if (pc == words) { Release(r, slot); return; }         // the terminal zero, 0x4B1B60
			const uint32_t word = code[pc];
			const uint32_t op = word & 0x100FF000u;
			uint32_t next = pc + 1;
			int32_t got;                    // the word a call out of the object returns
			switch (op)
			{
			case OP_MOVE:                   // pops the target then the speed, per tick
			{
				const int piece = (int)code[pc + 1], axis = (int)code[pc + 2];
				int32_t* a = r.anim + piece * kAnimWords;
				const int32_t target = st[rec.sp--];
				a[F_MOVE_TARGET + axis] = target;
				int32_t speed = Div(st[rec.sp--], r.rate);
				if (target < Pos(r.model, piece, axis)) speed = Sub(0, speed);
				a[F_MOVE_SPEED + axis] = speed;
				a[F_FLAG] = 1;
				SetWord(r.object + kAnimating, 1);
				next = pc + 3;
				break;
			}
			case OP_TURN:                   // the short way round
			{
				const int piece = (int)code[pc + 1], axis = (int)code[pc + 2];
				int32_t* a = r.anim + piece * kAnimWords;
				const int32_t target = st[rec.sp--] & 0xFFFF;
				a[F_TURN_TARGET + axis] = target;
				a[F_SPIN_ACCEL + axis] = 0;
				int32_t speed = Div(st[rec.sp--], r.rate);
				const int32_t delta = target - Angle(r.model, piece, axis);
				if (delta == 0) speed = 0;
				else if (((delta < 0 ? -delta : delta) > 0x8000) != (delta < 0)) speed = Sub(0, speed);
				a[F_TURN_SPEED + axis] = speed;
				a[F_FLAG] = 1;
				SetWord(r.object + kAnimating, 1);
				next = pc + 3;
				break;
			}
			case OP_SPIN:                   // pops the speed then the acceleration
			{
				int32_t* a = r.anim + (int)code[pc + 1] * kAnimWords;
				const int axis = (int)code[pc + 2];
				a[F_TURN_TARGET + axis] = -1;   // no target: the stepper never arrives
				a[F_SPIN_TARGET + axis] = Div(st[rec.sp--], r.rate);
				a[F_SPIN_ACCEL + axis] = Div(st[rec.sp--], r.rate);
				if (a[F_SPIN_ACCEL + axis] == 0) a[F_TURN_SPEED + axis] = a[F_SPIN_TARGET + axis];
				a[F_FLAG] = 1;
				SetWord(r.object + kAnimating, 1);
				next = pc + 3;
				break;
			}
			case OP_STOP_SPIN:              // pops the deceleration
			{
				int32_t* a = r.anim + (int)code[pc + 1] * kAnimWords;
				const int axis = (int)code[pc + 2];
				a[F_SPIN_TARGET + axis] = 0;
				const int32_t accel = Sub(0, Div(st[rec.sp--], r.rate));   // the engine's neg wraps
				a[F_SPIN_ACCEL + axis] = accel;
				if (accel == 0) a[F_TURN_SPEED + axis] = 0;
				next = pc + 3;              // 0x4B18F8: neither the piece's flag nor the object's
				break;
			}
			case OP_SHOW: case OP_HIDE:
				SetVisible(r.model, (int)code[pc + 1], op == OP_SHOW ? 1u : 0u);
				next = pc + 2;
				break;
			case OP_CACHE: case OP_DONT_CACHE:
				SetFlag(r.model, (int)code[pc + 1], CACHED, op == OP_CACHE);
				next = pc + 2;
				break;
			case OP_POPS2:                  // two pops into vt+0x28 0x480E90, a bare `ret 0xC`
				rec.sp -= 2;
				next = pc + 2;
				break;
			case OP_NOP_PIECE:              // vt+0x2C 0x480EA0, a bare `ret 4`
				next = pc + 2;
				break;
			case OP_MOVE_NOW:
			{
				const int piece = (int)code[pc + 1], axis = (int)code[pc + 2];
				int32_t* a = r.anim + piece * kAnimWords;
				a[F_MOVE_TARGET + axis] = st[rec.sp--];
				a[F_MOVE_SPEED + axis] = 0;
				SetPos(r.model, piece, axis, a[F_MOVE_TARGET + axis]);
				next = pc + 3;
				break;
			}
			case OP_TURN_NOW:
			{
				const int piece = (int)code[pc + 1], axis = (int)code[pc + 2];
				int32_t* a = r.anim + piece * kAnimWords;
				a[F_TURN_TARGET + axis] = st[rec.sp--] & 0xFFFF;
				a[F_SPIN_ACCEL + axis] = 0;
				a[F_TURN_SPEED + axis] = 0;
				SetAngle(r.model, piece, axis, a[F_TURN_TARGET + axis]);
				next = pc + 3;
				break;
			}
			case OP_SHADE: case OP_DONT_SHADE:
				SetFlag(r.model, (int)code[pc + 1], SHADED, op == OP_SHADE);
				next = pc + 2;
				break;
			// vt+0x30 (piece, type) at 0x4B12D8, vt+0x34 (piece, flags) at 0x4B1B3A. At a piece the model
			// lacks, neither is made, except one: the emit reads the model at the piece unbounded and loads
			// a pointer from it (0x480F39..0x480F4B, 0x480F9D), and the explode's debris draws RAND six
			// times and writes it (0x48116F..0x4811B9, 0x421639); an explode with BITMAPONLY (flags & 0x20)
			// skips the debris (0x481150) and finds the piece through 0x43DEF0, which bounds it and gives
			// the unit's origin past the model (0x43DF14..0x43DF1E), so it is made whenever there is a
			// model, whose +0x0C the slot reads (0x481255). CobInterpreter fingerprints those three.
			case OP_EMIT_SFX: case OP_EXPLODE:
			{
				const int32_t arg = st[rec.sp--];
				const bool bitmapOnly = op == OP_EXPLODE && (arg & 0x20) && r.model;
				if (!bitmapOnly && !Posed(r.model, (int)code[pc + 1])) { next = pc + 2; break; }
				r.host->Effect(op == OP_EMIT_SFX ? VT_EMIT_SFX : VT_EXPLODE, (int32_t)code[pc + 1], arg, 0);
				next = rec.pc + 2;
				goto called;
			}
			case OP_WAIT_TURN: case OP_WAIT_MOVE:
				rec.piece = (int32_t)code[pc + 1];
				rec.axis = (int32_t)code[pc + 2];
				rec.status = op == OP_WAIT_TURN ? ST_WAIT_TURN : ST_WAIT_MOVE;
				rec.pc = pc + 3;
				return;
			case OP_SLEEP:                  // ms x rate / 1000, truncated (0x4B1363..0x4B1370)
				rec.sleep = Mul(st[rec.sp--], r.rate) / 1000;
				rec.status = ST_SLEEP;
				rec.pc = pc + 1;
				return;
			case OP_PUSH:                   // a constant (1), a local (2), a static (4)
			{
				const uint32_t sel = word & 7u, at = code[pc + 1];
				const int32_t v = sel == 1 ? (int32_t)at : sel == 2 ? st[at] : r.statics[at];
				st[++rec.sp] = v;
				next = pc + 2;
				break;
			}
			case OP_LOCAL:                  // the index moves, nothing is written
				rec.sp++;
				break;
			case OP_POP:
			{
				const uint32_t sel = word & 7u, at = code[pc + 1];
				if (sel != 2 && sel != 4) { next = pc + 2; break; }    // 0x4B1419: nothing popped
				const int32_t v = st[rec.sp--];
				if (sel == 2) st[at] = v;
				else r.statics[at] = v;
				next = pc + 2;
				break;
			}
			case OP_POP_STACK:
				rec.sp--;
				break;
			case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_AND: case OP_OR: case OP_XOR: case OP_NOT:
			case OP_LT: case OP_LE: case OP_GT: case OP_GE: case OP_EQ: case OP_NE: case OP_LAND: case OP_LOR:
			case OP_LXOR: case OP_LNOT:
				Arith(st, rec, op);
				break;
			case OP_RAND:                   // pops hi then lo, pushes lo + 0x4B6C30(hi - lo + 1)
			{
				const int32_t hi = st[rec.sp--], lo = st[rec.sp--];
				const int32_t got = r.host->Rand(Add(Sub(hi, lo), 1));
				st[++rec.sp] = Add(lo, got);
				break;
			}
			case OP_GET_UNIT:               // vt+0x44 (id, 0, 0, 0, 0)
			{
				const int32_t id = st[rec.sp--];
				got = r.host->Get(id, 0, 0, 0, 0);
				goto pushed;
			}
			case OP_GET:
			{
				const int32_t d = st[rec.sp--], c = st[rec.sp--], b = st[rec.sp--], a = st[rec.sp--], id = st[rec.sp--];
				got = r.host->Get(id, a, b, c, d);
				goto pushed;
			}
			case OP_CARGO:
			{
				const int32_t id = st[rec.sp--];
				got = r.host->Cargo(id);
				goto pushed;
			}
			case OP_CARRIER:
				got = r.host->Carrier();
				goto pushed;
			case OP_START: case OP_CALL:    // the script and its argc inline (0x4B18B0, 0x4B191D)
			{
				const bool call = op == OP_CALL;
				const uint32_t argc = code[pc + 2];
				const int child = Alloc(r, (int)code[pc + 1]);
				if (child >= 0)
				{
					// popped one at a time into the child's words from the last, its sp left at -1
					// (0x4B18D8..0x4B18EB): a parent's stack run into the child's record reads them so
					Record& ch = At(r, (unsigned)child);
					for (uint32_t k = argc; k-- > 0;) ch.stack[k] = st[rec.sp--];
					ch.mask = rec.mask;
				}
				else if (!call && argc && !r.p->refusable)
					r.s->exact = 1;         // its words stay: the proof made with them taken no longer holds
				if (call)
				{
					rec.child = child;      // -1 too: nothing wakes that caller (0x4B1965)
					rec.pc = pc + 3;
					rec.status = ST_CALL;
					return;
				}
				next = pc + 3;
				if (child < 0) goto called;
				break;
			}
			case OP_JUMP:
				next = code[pc + 1];
				break;
			case OP_RETURN:                 // 0x4B19D0
			{
				if (rec.callback)
				{
					// stack[sp] whatever sp is: at -1, the completion word itself
					const int32_t v = st[rec.sp];
					rec.sp--;
					r.host->Done(rec.callback, v);
				}
				Release(r, slot);
				WakeCallers(r, slot);
				return;
			}
			case OP_JUMP_ZERO:              // jumps when the value is zero
				next = st[rec.sp--] == 0 ? code[pc + 1] : pc + 2;
				break;
			case OP_SIGNAL:                 // kills every record with a status the mask names (0x4B1A75)
			{
				const int32_t mask = st[rec.sp--];
				bool stop = false;
				for (unsigned k = 0; k < Top(r.s, r.threads); ++k)
				{
					Record& o = At(r, k);
					if (!o.status || !(o.mask & (uint32_t)mask)) continue;
					Release(r, k);          // its RETURN never runs, so no completion
					WakeCallers(r, k);
					if (k == slot) stop = true;
				}
				if (stop) { rec.pc = pc + 1; return; }
				break;
			}
			case OP_MASK:
				rec.mask = (uint32_t)st[rec.sp--];
				break;
			case OP_SET:                    // vt+0x40 (id, value)
			{
				const int32_t value = st[rec.sp--], id = st[rec.sp--];
				r.host->Effect(VT_SET, id, value, 0);
				next = rec.pc + 1;
				goto called;
			}
			case OP_ATTACH:                 // vt+0x38, three pops
			{
				// The carried unit keeps the piece as a signed byte (0x48AC68), and every tick reads the
				// carrier's model at that piece's record unbounded (0x43D77A, 0x43E180..0x43E1BB). -1, which
				// shipped scripts use to carry a unit out of sight, reads the model allocation's own header;
				// any other byte the model lacks reads past it, and with no model every piece reads near 0,
				// so that attach is not made.
				const int32_t c = st[rec.sp--], b = st[rec.sp--], a = st[rec.sp--];
				const int piece = (int8_t)(uint8_t)b;
				if (!r.model || (piece != -1 && !Posed(r.model, piece)))
					break;
				r.host->Effect(VT_ATTACH, a, b, c);
				next = rec.pc + 1;
				goto called;
			}
			case OP_DROP:                   // vt+0x3C, one pop
			{
				const int32_t a = st[rec.sp--];
				r.host->Effect(VT_DROP, a, 0, 0);
				next = rec.pc + 1;
				goto called;
			}
			default:                        // a word the runner lacks kills its thread (0x4B1B60)
				Release(r, slot);
				return;
			}
			// Every loop jumps back. One that never sleeps hangs the engine; a script can be started over the
			// network with values it was not written for, and loop so.
			if (next <= pc && ++backwards == kMostJumpsBack) { Stop(r, rec, slot); return; }
			rec.pc = next;
			continue;
		pushed:
			if (!PushAfterCall(r, rec, st, got)) { Stop(r, rec, slot); return; }
			next = rec.pc + 1;
		called:                             // a call out of the object, or a refused START, may make it EXACT
			rec.pc = next;
			if (!kExact && r.s->exact) { Execute<true, kDeep>(r, slot); return; }
		}
	}

	// The animation word a wait reads, `anim + ((piece * 19 + axis) * 4 + field * 4)`, the byte offset
	// in 32 bits (0x4B0E03..0x4B0E2F), so the word's index wraps at 2^30; EXACT, null past the
	// animation block, where the engine reads another's.
	template <bool kExact>
	__forceinline const int32_t* Awaited(const Run& r, const Record& rec, int field)
	{
		const uint32_t i = ((uint32_t)rec.piece * kAnimWords + (uint32_t)rec.axis + (uint32_t)field) & 0x3FFFFFFFu;
		if (kExact && i >= r.p->pieces * kAnimWords) return nullptr;
		return r.anim + i;
	}

	// 0x4B0DA0: wake the record if what it waits on has cleared, then run it until it blocks or ends.
	// The status word's high byte says free (0), running (1) or waiting (2), and a waiting one's next
	// nibble on what: a turn, a move, a sleep, or anything else (a CALL), which only a RETURN or a
	// signal wakes.
	template <bool kExact, bool kDeep>
	__forceinline void Turn(const Run& r, unsigned slot, int32_t dt)
	{
		Record& rec = At(r, slot);
		if (!(rec.status & 0xFF000000u)) return;
		if ((rec.status & 0xFF000000u) == 0x02000000u)
		{
			switch (rec.status & 0x00F00000u)
			{
			case 0x00100000u:
			case 0x00200000u:
			{
				const int32_t* a = Awaited<kExact>(r, rec, (rec.status & 0x00F00000u) == 0x00100000u ? F_TURN_SPEED : F_MOVE_SPEED);
				if (!a) { Stop(r, rec, slot); return; }
				if (*a == 0) rec.status = ST_RUN;
				break;
			}
			case 0x00400000u:
				rec.sleep = Sub(rec.sleep, dt);
				if (rec.sleep <= 0) rec.status = ST_RUN;
				break;
			default: break;
			}
		}
		if ((rec.status & 0xFF000000u) == ST_RUN) Execute<kExact, kDeep>(r, slot);
	}

	__forceinline void RunThread(const Run& r, unsigned slot, int32_t dt)
	{
		if (r.deep)
		{
			if (r.s->exact) Turn<true, true>(r, slot, dt);
			else Turn<false, true>(r, slot, dt);
		}
		else if (r.s->exact) Turn<true, false>(r, slot, dt);
		else Turn<false, false>(r, slot, dt);
	}

	// 0x4B1C00: nothing on dt 0 or with nothing animating; else each flagged piece's flag cleared,
	// its three axes advanced, and the piece re-flagged while any still travels. A piece past the model
	// has no pose to step (Posed()), where the engine steps one past the model's allocation: what was
	// set moving on it arrives at once, so a wait on it wakes and the thread goes on.
	void StepAnim(unsigned char* object, uint32_t scriptPieces, int32_t dt)
	{
		if (dt == 0 || !Word(object + kAnimating)) return;
		SetWord(object + kAnimating, 0);
		int32_t* const anim = *reinterpret_cast<int32_t**>(object + kAnim);
		Object3doStruct* const model = *reinterpret_cast<Object3doStruct**>(object + kModel);
		const uint32_t posed = model ? (uint32_t)model->NumParts : 0;
		const uint32_t pieces = posed < scriptPieces ? posed : scriptPieces;
		for (uint32_t piece = pieces; piece < scriptPieces; ++piece)
		{
			int32_t* a = anim + piece * kAnimWords;
			if (!a[F_FLAG]) continue;
			a[F_FLAG] = 0;
			for (int axis = 0; axis < 3; ++axis)
				a[F_MOVE_SPEED + axis] = a[F_TURN_SPEED + axis] = a[F_SPIN_ACCEL + axis] = 0;
		}
		for (uint32_t piece = 0; piece < pieces; ++piece)
		{
			int32_t* a = anim + piece * kAnimWords;
			if (!a[F_FLAG]) continue;
			a[F_FLAG] = 0;
			for (int axis = 0; axis < 3; ++axis)
			{
				int32_t speed = a[F_MOVE_SPEED + axis], target, value;
				if (speed)
				{
					target = a[F_MOVE_TARGET + axis];
					value = Add(Pos(model, (int)piece, axis), Mul(dt, speed));
					if ((speed > 0 && value >= target) || (speed < 0 && value <= target))
					{
						value = target;
						a[F_MOVE_SPEED + axis] = 0;
					}
					else a[F_FLAG] = 1;
					SetPos(model, (int)piece, axis, value);
				}
				const int32_t accel = a[F_SPIN_ACCEL + axis];
				if (accel)
				{
					a[F_TURN_SPEED + axis] = Add(a[F_TURN_SPEED + axis], accel);
					target = a[F_SPIN_TARGET + axis];
					speed = a[F_TURN_SPEED + axis];
					if ((accel > 0 && speed >= target) || (accel < 0 && speed <= target))
					{
						a[F_TURN_SPEED + axis] = target;
						a[F_SPIN_ACCEL + axis] = 0;
					}
				}
				speed = a[F_TURN_SPEED + axis];
				if (!speed) continue;
				const int32_t cur = Angle(model, (int)piece, axis);
				const int32_t step = Mul(dt, speed);
				value = Add(cur, step);
				target = a[F_TURN_TARGET + axis];
				if (target == -1) a[F_FLAG] = 1;
				else if (speed > 0)
				{
					if (((target - cur + 0x10000) & 0xFFFF) > step) a[F_FLAG] = 1;
					else { value = target; a[F_TURN_SPEED + axis] = 0; }
				}
				else
				{
					if (((cur - target + 0x10000) & 0xFFFF) > Sub(0, step)) a[F_FLAG] = 1;   // 0x4B1DAB: neg wraps
					else { value = target; a[F_TURN_SPEED + axis] = 0; }
				}
				SetAngle(model, (int)piece, axis, value & 0xFFFF);
			}
			if (a[F_FLAG]) SetWord(object + kAnimating, 1);
		}
	}

	__forceinline void StepAnim(unsigned char* object, const Program& p, int32_t dt) { StepAnim(object, p.pieces, dt); }

	// Every record in turn (0x4B0D73..0x4B0D82). One a record starts in a slot after its own runs in the same
	// pass, so where to stop is read again at each.
	void RunAll(const Run& r, int32_t dt)
	{
		for (unsigned k = 0; k < kThreads; ++k) RunThread(r, k, dt);
		if (r.more)
			for (unsigned k = kThreads; k < Top(r.s, r.threads); ++k) RunThread(r, k, dt);
	}

	// After a call: FAST, quiet when every busy record sleeps, waits on a CALL or waits on an axis
	// (0x4B0E03..0x4B0E35: it wakes at a turn that starts with that axis's speed at 0), as many as there
	// is room for; `due` the smallest sleep, INT32_MAX with no sleeper (the owed dt then reaches it after
	// 2^31 turns, and that turn runs and settles). EXACT is never quiet.
	void Reschedule(const Run& r)
	{
		r.s->quiet = 0;
		if (r.s->exact) return;
		int32_t due = INT32_MAX;
		uint32_t waits = 0;
		const uint32_t room = kWaits + (r.waits ? r.threads - kWaits : 0u);
		const unsigned visited = Top(r.s, r.threads);
		unsigned top = kThreads;
		for (unsigned k = 0; k < visited; ++k)
		{
			const Record& rec = At(r, k);
			if (k >= kThreads && rec.status) top = k + 1u;
			switch (rec.status)
			{
			case 0: case ST_CALL: break;
			case ST_SLEEP:
				if (rec.sleep < due) due = rec.sleep;
				break;
			case ST_WAIT_TURN: case ST_WAIT_MOVE:
				if (waits == room) return;
				(waits < kWaits ? r.s->wait[waits] : r.waits[waits - kWaits]) = (uint32_t)rec.piece * kAnimWords +
					(rec.status == ST_WAIT_TURN ? F_TURN_SPEED : F_MOVE_SPEED) + (uint32_t)rec.axis;
				++waits;
				break;
			default:
				return;
			}
		}
		r.s->quiet = 1;
		r.s->due = due;
		r.s->waits = waits;
		r.s->top = top;
	}

	// The turn Tick() makes when nothing is due, which reads the schedule, the object's header line and
	// the awaited axes' speeds, never a record: true when it owed the dt and stepped the animations.
	bool Rest(const Vm& vm, int32_t dt)
	{
		unsigned char* const object = vm.object;
		Schedule* const s = vm.schedule;
		if (!s->quiet || dt <= 0 || (int64_t)s->owed + dt >= (int64_t)s->due) return false;
		const int32_t* anim = *reinterpret_cast<int32_t* const*>(object + kAnim);
		for (uint32_t i = 0; i < s->waits; ++i)
			if (anim[i < kWaits ? s->wait[i] : vm.waits[i - kWaits]] == 0) return false;
		s->owed += dt;
		StepAnim(object, *vm.program, dt);
		return true;
	}
}

// ---- the file --------------------------------------------------------------------------------------

// Whatever a file holds, its objects run on CobVm: only a header Loadable() refuses is not loaded,
// where the engine's load 0x4B2450 would write outside the file or its blocks would be smaller than
// the file's counts, or the engine's readers would read past it. A file the engine reads but the
// proof cannot trust runs EXACT, which reads the code live.
namespace
{
	// Program::plain: every reachable instruction of a valid program that reaches no piece, child or
	// completion and does not wait -- its operands passed Operands() strict in ControlFlow(), a local
	// among them inside the record's own words, so what is left to check is the stack words it pops and
	// pushes.
	void Plain(Program& p)
	{
		for (uint32_t pc = 0; pc < p.words; ++pc)
		{
			if (p.starts[pc] != AT_INSTRUCTION) continue;
			const Shape o = ShapeOf(p.code[pc]);
			const uint32_t sel = p.code[pc] & 7u;
			if (o.terminal || o.piece || o.kind == OP_RETURN || o.kind == OP_START || o.kind == OP_CALL ||
				o.kind == OP_SLEEP || MovesNoWords(o, sel))
				continue;
			p.plain[pc] = (uint16_t)(0x8000u | o.put << 6 | o.need);
		}
	}
}

bool Loadable(const void* data, size_t size)
{
	const unsigned char* blob = static_cast<const unsigned char*>(data);
	if (!blob || size < sizeof(CobHeader)) return false;
	const Header h = Read(blob);
	if (!(Region(size, h.entries, h.scripts, 4) && Region(size, h.scriptNames, h.scripts, 4) &&
		Region(size, h.pieceNames, h.pieces, 4) && Region(size, h.soundTable, h.sounds, 8) &&
		h.statics <= kMostStatics && h.pieces <= kMostPieces))
		return false;
	// the code Placed() with no words too: the word past the code is read (Load()'s terminalZero), and
	// one in the header is rewritten by the load
	if (!Placed(size, h.code, h.words, 4))
		return false;
	// no word relocated twice, to a pointer past the file
	if (Overlap(h.scriptNames, h.scripts * 4, h.pieceNames, h.pieces * 4) ||
		UnderSound(h.scriptNames, h.scripts * 4, h.soundTable, h.sounds) ||
		UnderSound(h.pieceNames, h.pieces * 4, h.soundTable, h.sounds))
		return false;
	for (uint32_t i = 0; i < h.scripts; ++i)
		if (!NameInside(blob, size, h, Word(blob + h.scriptNames + i * 4))) return false;
	for (uint32_t i = 0; i < h.pieces; ++i)
		if (!NameInside(blob, size, h, Word(blob + h.pieceNames + i * 4))) return false;
	return true;
}

Program* Load(const void* data, size_t size, char* why, size_t capacity)
{
	const unsigned char* blob = static_cast<const unsigned char*>(data);
	const char* error = "a header Loadable() refuses";
	Program* p = nullptr;
	Header h;
	uint32_t offsets[5], lengths[5];
	const char* exact = nullptr;            // a reason the program does not run FAST
	if (!Loadable(blob, size)) goto bad;
	h = Read(blob);
	offsets[0] = h.entries;     lengths[0] = h.scripts * 4;     // the entries
	offsets[1] = h.scriptNames; lengths[1] = h.scripts * 4;     // the script names, relocated in place (0x4B24BE)
	offsets[2] = h.pieceNames;  lengths[2] = h.pieces * 4;      // the piece names, relocated in place (0x4B24E4)
	offsets[3] = h.code;        lengths[3] = h.words * 4;       // the code
	offsets[4] = h.soundTable;  lengths[4] = h.sounds * 8;      // the sounds, relocated in place (0x4B2512)
	// The proof reads the entries and the code, with the word past it a branch may land on, as this
	// read finds them: a relocated table over any of them changes it after.
	for (unsigned i = 0; i < 5; i += 3)
		for (unsigned j = 1; j < 5; ++j)
			if (j != 3 && Overlap(offsets[i], lengths[i] + (i == 3 ? 4u : 0u), offsets[j], lengths[j]))
				exact = "a relocated table over the entries or the code";
	error = "no memory";
	p = (Program*)calloc(1, sizeof *p);
	if (!p) goto bad;
	p->scripts = h.scripts; p->pieces = h.pieces; p->words = h.words; p->statics = h.statics;
	p->entries = (const uint32_t*)(blob + h.entries);
	p->code = (const uint32_t*)(blob + h.code);
	p->starts = (unsigned char*)calloc((size_t)p->words + 1, 1);
	p->lo = (unsigned char*)malloc((size_t)p->words + 1);
	p->hi = (unsigned char*)malloc((size_t)p->words + 1);
	p->plain = (uint16_t*)calloc((size_t)p->words + 1, sizeof *p->plain);
	p->names = (const char**)calloc(p->scripts ? p->scripts : 1, sizeof *p->names);
	if (!p->starts || !p->lo || !p->hi || !p->plain || !p->names) goto bad;
	// Some shipped death scripts branch to the word past the code: a zero there kills the thread.
	p->terminalZero = size - h.code - lengths[3] >= 4 && Word(blob + h.code + lengths[3]) == 0;
	// Every name is a whole string in the file that no relocation writes into (NameInside()).
	for (uint32_t i = 0; i < p->scripts; ++i)
		p->names[i] = (const char*)blob + Word(blob + h.scriptNames + i * 4);
	p->threads = ThreadsOf(*p);
	for (uint32_t i = 0; i < p->scripts && !exact; ++i)
		if (p->entries[i] >= p->words) exact = "an entry outside the code";
	{
		uint32_t at = 0;
		const char* refused = exact ? exact : ControlFlow(p, &at);
		p->valid = !refused;
		if (exact)
			strcpy_s(p->why, sizeof p->why, exact);
		else if (refused)
			_snprintf_s(p->why, sizeof p->why, _TRUNCATE, "word %u: %s", at, refused);
		else
		{
			Plain(*p);
			// THE DEEP STACK: a program bounded past 32 words takes the words it needs, when none waits
			// holding more than 32. Its refusals are proved to the same words, into arrays of their own;
			// one that would wait holding more makes the object EXACT, as one that is not bounded does.
			const size_t n = (size_t)p->words + 1;
			const Queue w = { (unsigned char*)malloc(n), (uint32_t*)malloc(n * sizeof(uint32_t)) };
			unsigned char* const refusalLo = (unsigned char*)malloc(n);
			unsigned char* const refusalHi = (unsigned char*)malloc(n);
			if (!w.queued || !w.queue || !refusalLo || !refusalHi)
				refused = "no memory for the stack proof";
			else
			{
				bool waitsInRecord = true;
				unsigned deepest = 0;
				const bool bounded = Prove(*p, false, p->lo, p->hi, kDeepWords, w);     // the proof the object runs by
				if (bounded) deepest = Deepest(*p, p->lo, p->hi, &waitsInRecord);
				const unsigned words = bounded && waitsInRecord && deepest > kWords ? deepest : kWords;
				bool refusalWaitsInRecord = false;
				if (Prove(*p, true, refusalLo, refusalHi, words, w))
					Deepest(*p, refusalLo, refusalHi, &refusalWaitsInRecord);
				p->refusable = refusalWaitsInRecord;
				if (!bounded) refused = "a path takes a record past 128 words";
				else if (deepest > kWords && !waitsInRecord) refused = "a record waits holding more than its 32 words";
				else refused = Fast(*p);
				p->deep = words - kWords;
			}
			free(w.queued);
			free(w.queue);
			free(refusalLo);
			free(refusalHi);
			p->fast = !refused;
			strcpy_s(p->why, sizeof p->why, refused ? refused : "");
		}
		if (why && capacity) strncpy_s(why, capacity, p->why, _TRUNCATE);
	}
	return p;
bad:
	if (why && capacity) _snprintf_s(why, capacity, _TRUNCATE, "%s", error);
	Free(p);
	return nullptr;
}

void Free(Program* p)
{
	if (!p) return;
	free(p->starts);
	free((void*)p->names);
	free(p->lo);
	free(p->hi);
	free(p->plain);
	free(p);
}

int Index(const Program& p, const char* name)
{
	for (uint32_t i = 0; i < p.scripts; ++i)
		if (!strcmp(p.names[i], name)) return (int)i;
	return -1;
}

unsigned ThreadsOf(const Program& p)
{
	unsigned last = 3;
	for (unsigned n = kMostWeapons; n > last; --n)
	{
		char aim[16], fire[16];
		sprintf_s(aim, "AimWeapon%u", n);
		sprintf_s(fire, "FireWeapon%u", n);
		if (Index(p, aim) >= 0 || Index(p, fire) >= 0) last = n;
	}
	return kThreads + kSpareThreads + kWeaponThreads * (last - 3u);
}

// ---- the entries -----------------------------------------------------------------------------------

// Every entry settles first, and schedules the next turn from the records it leaves.
int Start(const Vm& vm, int script, uint32_t callback, int runNow, int argc, const int32_t* args)
{
	const Run r = Open(vm);
	Settle(vm);
	const int slot = Alloc(r, script);
	if (slot < 0)
	{
		// 0x4B0B11: a refused 0x4B0B00 reports 0 at once; 0x4B0940 and 0x4B0A10 call nothing
		if (args && callback) r.host->Done(callback, 0);
		Reschedule(r);
		return 0;
	}
	Record& rec = At(r, (unsigned)slot);
	rec.callback = callback;
	if (args)
	{
		for (int i = 0; i < 4; ++i) rec.stack[i] = args[i];
		rec.sp = argc - 1;                  // 0x4B0B76..0x4B0B7B, whatever argc the caller passed
		if (argc < 0 || argc > 4) r.s->exact = 1;
	}
	if (runNow)
	{
		if (*r.count)                       // 0x4B0B86, 0x4B09C8, 0x4B0A3D
			RunAll(r, 0);
		StepAnim(r.object, *r.p, 0);
	}
	Reschedule(r);
	return 1;
}

int Query(const Vm& vm, int script, int32_t io[4])
{
	const Run r = Open(vm);
	Settle(vm);
	const int slot = Alloc(r, script);
	if (slot < 0)                           // 0x4B0C51: io untouched
	{
		Reschedule(r);
		return 0;
	}
	Record& rec = At(r, (unsigned)slot);
	rec.callback = 0;
	for (int i = 0; i < 4; ++i) rec.stack[i] = io[i];
	rec.sp = 3;
	RunThread(r, (unsigned)slot, 0);        // 0x4B0CE1
	for (int i = 0; i < 4; ++i) io[i] = rec.stack[i];
	Reschedule(r);
	return 1;
}

bool Tick(const Vm& vm, int32_t dt)
{
	if (!vm.schedule->exact && Rest(vm, dt)) return true;
	const Run r = Open(vm);
	Settle(vm);
	if (*r.count)                           // 0x4B0D68
		RunAll(r, dt);
	StepAnim(r.object, *r.p, dt);
	Reschedule(r);
	return false;
}

void Settle(const Vm& vm)
{
	Schedule* const s = vm.schedule;
	if (!s->owed) return;
	const unsigned top = Top(s, Threads(vm));
	for (unsigned k = 0; k < top; ++k)
	{
		Record* rec = SlotOf(vm, k);
		if (rec->status == ST_SLEEP) rec->sleep = Sub(rec->sleep, s->owed);
	}
	s->due = Sub(s->due, s->owed);
	s->owed = 0;
}

void HandOver(const Vm& vm)
{
	Settle(vm);
	vm.schedule->quiet = 0;
	vm.schedule->top = 0;
}

unsigned BusyMore(const Vm& vm)
{
	unsigned busy = 0;
	for (unsigned k = kThreads; k < Threads(vm); ++k)
		if (SlotOf(vm, k)->status) ++busy;
	return busy;
}

uint32_t FreeCallers(const Vm& vm)
{
	uint32_t callers = 0;
	for (unsigned k = 0; k < kThreads; ++k)
	{
		Record* const rec = RecordAt(vm.object, k);
		if ((rec->status & 0xFFF00000u) != ST_CALL || rec->child < (int32_t)kThreads) continue;
		rec->status = ST_RUN;
		callers |= 1u << k;
	}
	return callers;
}

void RejoinCallers(const Vm& vm, uint32_t callers)
{
	const unsigned threads = Threads(vm);
	for (unsigned k = 0; k < kThreads; ++k)
	{
		Record* const rec = RecordAt(vm.object, k);
		if (!(callers >> k & 1u) || rec->status != ST_RUN) continue;
		if (rec->child >= (int32_t)kThreads && (uint32_t)rec->child < threads && SlotOf(vm, (unsigned)rec->child)->status)
			rec->status = ST_CALL;
	}
}

const char* Uncovered(const Vm& vm)
{
	const Program& p = *vm.program;
	const unsigned threads = Threads(vm);
	if (!p.fast) return p.why;
	if (p.deep && !vm.deep) return "no memory for the stack's extension";
	const char* const records_not_covered = "records the proof does not cover";
	uint32_t busy = 0;
	for (unsigned k = 0; k < threads; ++k)
	{
		const Record& rec = *SlotOf(vm, k);
		if (!rec.status) continue;
		++busy;
		if (rec.callback && Written(vm.schedule, k)) return records_not_covered;     // only EXACT's RETURN checks it
		if (rec.pc > p.words || p.starts[rec.pc] != AT_INSTRUCTION) return records_not_covered;
		const unsigned words = (unsigned)rec.sp + 1u;
		switch (rec.status)
		{
		case ST_RUN: case ST_SLEEP: break;
		case ST_WAIT_TURN: case ST_WAIT_MOVE:
			if ((uint32_t)rec.piece >= p.pieces || (uint32_t)rec.axis >= 3) return records_not_covered;
			break;
		case ST_CALL:
			if (rec.child == -1) { if (rec.sp < -1 || words > kWords) return records_not_covered; continue; }   // never runs again
			if ((uint32_t)rec.child >= threads) return records_not_covered;
			break;
		default: return records_not_covered;
		}
		if (rec.sp < -1 || p.lo[rec.pc] == UNSET || words < p.lo[rec.pc] || words > p.hi[rec.pc]) return records_not_covered;
	}
	if (busy != Word(vm.object + kCount)) return records_not_covered;
	return nullptr;
}

// ---- the pieces, for another script host -----------------------------------------------------------

#if LUA_UNIT_SCRIPTS_ENABLE
namespace Pieces
{
namespace
{
	// The piece's words of the animation block, null for a piece the block was not made for.
	__forceinline int32_t* Anim(unsigned char* object, uint32_t pieces, int piece)
	{
		int32_t* const anim = *reinterpret_cast<int32_t**>(object + kAnim);
		return anim && (uint32_t)piece < pieces ? anim + piece * kAnimWords : nullptr;
	}
	__forceinline Object3doStruct* Model(unsigned char* object) { return *reinterpret_cast<Object3doStruct**>(object + kModel); }
	__forceinline int32_t Rate(const unsigned char* object) { return (int32_t)Word(object + kRate); }
}

bool Has(unsigned char* object, uint32_t pieces, int piece)
{
	return (uint32_t)piece < pieces && Posed(Model(object), piece);
}

// OP_MOVE, and OP_MOVE_NOW with no speed
void Move(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t target, int32_t speed, bool now)
{
	int32_t* a = Anim(object, pieces, piece);
	if (!a || (unsigned)axis >= 3) return;
	Object3doStruct* model = Model(object);
	a[F_MOVE_TARGET + axis] = target;
	if (now)
	{
		a[F_MOVE_SPEED + axis] = 0;
		SetPos(model, piece, axis, target);
		return;
	}
	speed = Div(speed, Rate(object));
	if (target < Pos(model, piece, axis)) speed = Sub(0, speed);
	a[F_MOVE_SPEED + axis] = speed;
	a[F_FLAG] = 1;
	SetWord(object + kAnimating, 1);
}

// OP_TURN, the short way round, and OP_TURN_NOW with no speed
void Turn(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t target, int32_t speed, bool now)
{
	int32_t* a = Anim(object, pieces, piece);
	if (!a || (unsigned)axis >= 3) return;
	Object3doStruct* model = Model(object);
	target &= 0xFFFF;
	a[F_TURN_TARGET + axis] = target;
	a[F_SPIN_ACCEL + axis] = 0;
	if (now)
	{
		a[F_TURN_SPEED + axis] = 0;
		SetAngle(model, piece, axis, target);
		return;
	}
	speed = Div(speed, Rate(object));
	const int32_t delta = target - CobVm::Angle(model, piece, axis);
	if (delta == 0) speed = 0;
	else if (((delta < 0 ? -delta : delta) > 0x8000) != (delta < 0)) speed = Sub(0, speed);
	a[F_TURN_SPEED + axis] = speed;
	a[F_FLAG] = 1;
	SetWord(object + kAnimating, 1);
}

// OP_SPIN
void Spin(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t speed, int32_t accel)
{
	int32_t* a = Anim(object, pieces, piece);
	if (!a || (unsigned)axis >= 3) return;
	a[F_TURN_TARGET + axis] = -1;
	a[F_SPIN_TARGET + axis] = Div(speed, Rate(object));
	a[F_SPIN_ACCEL + axis] = Div(accel, Rate(object));
	if (a[F_SPIN_ACCEL + axis] == 0) a[F_TURN_SPEED + axis] = a[F_SPIN_TARGET + axis];
	a[F_FLAG] = 1;
	SetWord(object + kAnimating, 1);
}

// OP_STOP_SPIN
void StopSpin(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t decel)
{
	int32_t* a = Anim(object, pieces, piece);
	if (!a || (unsigned)axis >= 3) return;
	a[F_SPIN_TARGET + axis] = 0;
	const int32_t accel = Sub(0, Div(decel, Rate(object)));
	a[F_SPIN_ACCEL + axis] = accel;
	if (accel == 0) a[F_TURN_SPEED + axis] = 0;
}

// OP_SHOW and OP_HIDE (SHOWN), OP_CACHE and OP_DONT_CACHE, OP_SHADE and OP_DONT_SHADE
void SetFlag(unsigned char* object, uint32_t pieces, int piece, unsigned flag, bool on)
{
	if ((uint32_t)piece >= pieces) return;
	if (flag == SHOWN) SetVisible(Model(object), piece, on ? 1u : 0u);
	else CobVm::SetFlag(Model(object), piece, flag, on);
}

int32_t Offset(unsigned char* object, uint32_t pieces, int piece, int axis)
{
	return (uint32_t)piece < pieces && (unsigned)axis < 3 ? Pos(Model(object), piece, axis) : 0;
}

int32_t Angle(unsigned char* object, uint32_t pieces, int piece, int axis)
{
	return (uint32_t)piece < pieces && (unsigned)axis < 3 ? CobVm::Angle(Model(object), piece, axis) : 0;
}

// What OP_WAIT_MOVE and OP_WAIT_TURN wait on: the axis's speed
bool Moving(unsigned char* object, uint32_t pieces, int piece, int axis)
{
	const int32_t* a = Anim(object, pieces, piece);
	return a && (unsigned)axis < 3 && a[F_MOVE_SPEED + axis] != 0;
}

bool Turning(unsigned char* object, uint32_t pieces, int piece, int axis)
{
	const int32_t* a = Anim(object, pieces, piece);
	return a && (unsigned)axis < 3 && a[F_TURN_SPEED + axis] != 0;
}

void Step(unsigned char* object, uint32_t pieces, int32_t dt)
{
	if (*reinterpret_cast<int32_t**>(object + kAnim)) StepAnim(object, pieces, dt);
}

// Every piece as the model's build leaves it (0x45AED4..0x45AF31): at its place, unturned, shown when
// it has three vertices or more, cached and shaded; and nothing moving.
void Rest(unsigned char* object, uint32_t pieces)
{
	if (int32_t* anim = *reinterpret_cast<int32_t**>(object + kAnim))
		memset(anim, 0, (size_t)pieces * kAnimWords * sizeof(int32_t));
	SetWord(object + kAnimating, 0);
	Object3doStruct* model = Model(object);
	const uint32_t posed = model ? (uint32_t)model->NumParts : 0;
	for (uint32_t piece = 0; piece < posed && piece < pieces; ++piece)
	{
		for (int axis = 0; axis < 3; ++axis)
		{
			SetPos(model, (int)piece, axis, 0);
			SetAngle(model, (int)piece, axis, 0);
		}
		const Model3DONode* node = Prim(model, (int)piece)->PrimitiveInfo;
		SetVisible(model, (int)piece, node && node->VertexCount >= 3 ? 1u : 0u);
		CobVm::SetFlag(model, (int)piece, CACHED, true);
		CobVm::SetFlag(model, (int)piece, SHADED, true);
	}
}
}
#endif
}

#endif
