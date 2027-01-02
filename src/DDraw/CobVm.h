#pragma once

#include "config.h"

#include <cstddef>
#include <cstdint>

#include "tamem.h"

// The COB interpreter, engine-free: the engine's entries 0x4B0940 (start by name), 0x4B0B00 (start by
// index), 0x4B0A10 (start by index without words), 0x4B0C40 (the query) and 0x4B0D60 (DoScriptsNow),
// the runner 0x4B0DA0 and the piece stepper 0x4B1C00, opcode for opcode, on the engine's own COB
// object. Each function in CobVm.cpp names the engine code it follows, DISASSEMBLED from the stock
// TotalA.exe; arithmetic the engine does in 32 bits wraps here too.
//
// ITS MEMORY IS THE ENGINE'S: the object (unit+0x9A) with the sim rate at +0x04, the loaded script at
// +0x08, the statics at *(+0x10), the animation at *(+0x14), "something is animating" at +0x18, the
// eight records from +0x1C, 0xA4 bytes apart (a 36-byte header, then 32 words of stack), the running
// count at +0x53C and the posed model at *(+0x540): the engine's 0x544 bytes, whose model pointer a
// stack that runs past the last record stops at (EXACT). What a script reaches outside its unit -- GET, RAND, the
// effects, a completion -- goes through a Host.
//
// THE DEEP STACK, the one place the layout is not the engine's: a program whose deepest stack the
// proof bounds past 32 words, up to kDeepWords, and at most 32 wherever a record waits (a sleep, a turn
// or move, a CALL), gives each record the words past its 32 in an extension of the object's own
// (Vm::deep, freed with the object), where the engine's runner writes them over the next records. So
// that script does what its author wrote, and the unit's other threads are not overwritten: its
// result is not the engine's. That includes the free records: where the engine's deep stack writes a
// non-zero word over a free record's status, its allocator 0x4B08C0, which takes a record only when
// that word is 0 (0x4B08D7), does not take it until a 0 is written there, so a START it would have
// served can be refused; and its runner 0x4B0DA0 reads the word's top byte (0x4B0DBF) as a record
// waiting (0x02) or running (0x01, 0x4B0E44), so it can run that record from whatever pc it was left
// at. Here it stays free. The extension holds nothing while a record waits, so a saved game and every
// reader of the records see 32-word stacks. It holds stack words only: a program that names a local
// at index 32 or past runs EXACT, its words past 32 written over the next records as the engine's
// are.
//
// TWO WAYS TO RUN, THE SAME RESULTS. The engine checks nothing: a push past a record's 32 words writes
// into the next record, a pop below its first reads the record's header, a piece past the model
// writes past its allocation. Load() validates the file and proves, over every path a thread can take,
// the words a record holds on entering each instruction (THE STACK PROOF, CobVm.cpp). In both ways a
// piece past the model reads as 0 and is written nowhere, an effect placed at it is not made, and a
// move or turn on it arrives at once, so the thread goes on (Posed(), CobVm.cpp).
// - FAST: while the object is covered by that proof (Uncovered()) and every START it makes is taken,
//   every access stays inside the record, the statics, the animation and the model, so it runs with
//   no check at all; and a turn with nothing due visits no record (Tick()).
// - EXACT: otherwise -- a program the proof does not bound, a START refused by a full pool in a
//   program bounded only when its STARTs are taken, a start with more than four words, an entry made
//   inside a call out of the object, a record another interpreter or a saved game wrote -- every
//   access is the engine's, at the engine's address, and
//   every record is visited every turn. One rule is not the engine's: an access the engine would make
//   outside the unit's own blocks (the object, the statics, the animation, the model,
//   the code), a write onto the model's pointer or onto the running record's own pc or sp, a RETURN
//   through a completion object a script's word overwrote, and a PUSH of no kind (which pushes a
//   stale local of the engine's runner), stop that thread as an unknown word does (0x4B1B60). That is
//   where the engine corrupts memory another part of the game owns, calls through a word no engine
//   code set, or reads what no port can. A record freed while it runs (an entry inside a call out, a
//   word onto its status) runs on as the engine's does: its RETURN calls its completion and counts
//   down, a second time for one an entry released; a START or CALL that would take it, and copy from
//   below its reset sp, stops. A deep program keeps its layout in EXACT: a stack word past its
//   extension, and a wait that would leave words in it, stop the thread too.
//
// MORE THREADS. An object may have records past the engine's eight (Vm::more), taken only when those
// are busy, in slot order after them, and run in that order. They lie outside the object, so a thread
// in one that runs EXACT reaches its own record and nothing else, where one of the eight reaches the
// object as the engine's does. ThreadsOf() gives a script its number; who makes the records decides.
//
// An object goes back to FAST at the first entry that finds it covered again.
//
// Where it differs from the engine's in how, not in what: a FAST turn with nothing due visits no
// record. The engine's turn takes dt off each sleeping record and wakes none that stays above 0, and
// wakes a record waiting on an axis only when the axis's speed is 0 at the turn's start; so while every
// busy record sleeps, waits on a CALL or waits on an axis still moving, the dt is owed to the sleepers
// instead (Schedule::owed) and taken off them before anything reads them: every entry here first, and
// Settle() before the engine's own readers (the saved game's save).
namespace CobVm
{
	// Opcodes, `word & 0x100FF000` (the runner's dispatch, 0x4B0E69), that a script TADR makes uses too
	// (CobInterpreter.cpp), and the kinds of operand of PUSH and POP, `word & 7`: the rest are CobVm.cpp's.
	const uint32_t OP_PUSH = 0x10021000u, OP_LOCAL = 0x10022000u, OP_POP = 0x10023000u, OP_RETURN = 0x10065000u;
	const uint32_t OPERAND_CONSTANT = 1u, OPERAND_LOCAL = 2u, OPERAND_STATIC = 4u;
	const unsigned kThreads     = 8u;       // the engine's records: its loop count, 0x4B0D7F, 0x4B08E3
	const unsigned kSpareThreads = 2u;      // more than those, for a script of up to three weapons
	const unsigned kWeaponThreads = 2u;     // and for each weapon past the third: one aims, or waits to
	                                        // turn the gun back, while one fires. A new aim ends the one
	                                        // before only when it first runs, so for a moment there are three
	const unsigned kMostWeapons = 16u;      // the last weapon a script is read for
	const unsigned kMostThreads = kThreads + kSpareThreads + kWeaponThreads * (kMostWeapons - 3u);
	const unsigned kWords       = 32u;      // a record's stack: 0xA4 - 0x24 bytes
	const unsigned kDeepWords   = 128u;     // a deep program's stack at most, its extension included
	// The most statics and pieces a file may count: a limit of this interpreter's, far past any script.
	// The engine sizes the object's statics block (count << 2, 0x4B075F) and animation block (count *
	// 76, 0x4B073B) in 32 bits, so past 2^30 statics or about 56.5 million pieces either wraps to a few
	// bytes while every bound here takes the count, and well below that it asks the heap for gigabytes;
	// these keep both blocks under 5 MB.
	const uint32_t kMostStatics = 0x10000u;
	const uint32_t kMostPieces  = 0x10000u;
	const unsigned kRecordBytes = 0xA4u;
	const unsigned kHeaderBytes = 0x24u;    // a record's header, before its stack
	const unsigned kAnimWords   = 19u;      // dwords a piece in the animation block (0x4B0756)

	// In the object: its head is tamem.h's CobScriptObject; the records, the count and the model
	// after it are laid out for the stock object only, which is the only one CobVm runs.
	const unsigned kRate      = offsetof(CobScriptObject, Rate);
	const unsigned kFile      = offsetof(CobScriptObject, File);
	const unsigned kStatics   = offsetof(CobScriptObject, StaticVariables);
	const unsigned kAnim      = offsetof(CobScriptObject, Animation);
	const unsigned kAnimating = offsetof(CobScriptObject, Animating);
	const unsigned kRecords   = 0x1Cu;
	static_assert(sizeof(CobScriptObject) == kRecords, "the records follow the object's head");
	const unsigned kCount     = 0x53Cu;
	const unsigned kModel     = 0x540u;
	const unsigned kObjectBytes = 0x544u;   // the allocation's size: the push at 0x485D73, its operand at 0x485D74

	// The posed model: an Object3doStruct, then a PrimitiveStruct a piece (0x480C40).
	inline unsigned ModelBytes(unsigned pieces) { return sizeof(Object3doStruct) + pieces * sizeof(PrimitiveStruct); }

	// A record: status (0 free, 0x01000000 running, 0x02100000 waiting for a turn, 0x02200000 for a
	// move, 0x02400000 sleeping, 0x02800000 in a CALL), pc in words, sp (-1 empty), the sleep in
	// ticks, the piece and axis a wait is on, the CALL's child (-1 refused), the signal mask, the
	// completion object; then the stack.
	struct Record
	{
		uint32_t status, pc;
		int32_t sp, sleep, piece, axis, child;
		uint32_t mask, callback;
		int32_t stack[kWords];
	};
	static_assert(sizeof(Record) == kRecordBytes, "a record is 0xA4 bytes");
	static_assert(kRecords + kThreads * kRecordBytes == kCount, "the count follows the records");

	// A record of the object, in place.
	inline Record* RecordAt(unsigned char* object, unsigned slot)
	{
		return reinterpret_cast<Record*>(object + kRecords + slot * kRecordBytes);
	}

	// A validated script file. The blob it was made from must outlive it.
	struct Program
	{
		const uint32_t* code;
		const uint32_t* entries;
		const char** names;
		unsigned char* starts;      // a word a code word: 1 an instruction, 2 an operand, 0 unreached
		unsigned char* lo;          // THE STACK PROOF: the words a record holds entering an instruction,
		unsigned char* hi;          // with every START taken
		uint16_t* plain;            // EXACT's short check (Guard()): an instruction of a valid program that
		                            // reads and writes only stack words, 0x8000 | put << 6 | need; else 0
		uint32_t deep;              // THE DEEP STACK: the words a record takes past its 32, in the object's
		                            // extension; 0 for the engine's layout
		uint32_t words, scripts, pieces, statics;
		uint32_t threads;           // the records its objects take when they get more than eight: ThreadsOf()
		bool terminalZero;          // the word past the code is 0 (a branch may land there)
		bool valid;                 // every path a thread can take decodes, inside the file
		bool fast;                  // runs FAST: valid, the proof bounded, every reachable instruction
		                            // finds the words it pops
		bool refusable;             // and stays bounded when a full pool refuses its STARTs
		char why[96];               // why it does not run FAST
	};

	// The bytes of an object's extension for a deep program: `deep` words a record, for `threads` of them.
	inline size_t DeepBytes(const Program& p, unsigned threads) { return (size_t)p.deep * threads * sizeof(int32_t); }

	// Whether the engine may load a script file of `size` bytes: a whole header; the entries, the code
	// and the three tables the load relocates (0x4B24A7..0x4B2527), each with entries, and the code's
	// offset always, inside the file, past the header and word-aligned, no word of them relocated
	// twice; every script and piece name a whole string in the file that no relocation writes into;
	// and at most kMostStatics statics and kMostPieces pieces.
	// Where it does not, the engine's relocation writes outside the file before any script runs, its
	// lookups and model build read through a name past it, or its blocks are smaller than every bound
	// takes them to be.
	bool Loadable(const void* blob, size_t size);

	// Reads `size` bytes of a script file as the engine reads it (0x4B2450, before its relocation),
	// validates it and makes the stack proof. Null, with the reason, for a header Loadable() refuses
	// and when the heap has no room for the program; a program that does not validate runs EXACT.
	Program* Load(const void* blob, size_t size, char* why, size_t capacity);
	void Free(Program* p);

	// The first script of that name, as 0x4B0940 finds it (0x4B0957..0x4B0993): -1 for none.
	int Index(const Program& p, const char* name);

	// kThreads and the spare ones, and kWeaponThreads for each weapon from the fourth to the last one the
	// file has an AimWeaponN or a FireWeaponN for (Load() keeps it in Program::threads). From the file
	// alone, so every machine gives a unit the same.
	unsigned ThreadsOf(const Program& p);

	// What a script reaches outside its unit.
	class Host
	{
	public:
		// GET and GET_UNIT_VALUE (vt+0x44, 0x480770; the latter with four zeros).
		virtual int32_t Get(int32_t id, int32_t a, int32_t b, int32_t c, int32_t d) = 0;
		// RAND's draw, 0x4B6C30(n) (0x4B15E0): 0 .. n - 1, and 0 for n < 2.
		virtual int32_t Rand(int32_t n) = 0;
		// 0x10044000, vt+0x48 0x481430, and 0x10045000, vt+0x4C 0x481470.
		virtual int32_t Cargo(int32_t id) = 0;
		virtual int32_t Carrier() = 0;
		// A completion: the object's slot 0 with the value (RETURN 0x4B19E5; a refused 0x4B0B00, 0x4B0B1D).
		virtual void Done(uint32_t callback, int32_t value) = 0;
		// A write outside the unit, through the object's vtable slot at that offset, before the next
		// instruction runs: SET vt+0x40 (id, value), EMIT_SFX vt+0x30 (piece, type), EXPLODE vt+0x34
		// (piece, flags), ATTACH vt+0x38 (unit, piece, word), DROP vt+0x3C (unit).
		virtual void Effect(unsigned slot, int32_t a, int32_t b, int32_t c) = 0;
		// EXACT stopped the thread at word `pc` (Guard()): the one place this interpreter does not do
		// what the engine's does.
		virtual void Stopped(uint32_t pc) = 0;
	};
	const unsigned VT_EMIT_SFX = 0x30u, VT_EXPLODE = 0x34u, VT_ATTACH = 0x38u, VT_DROP = 0x3Cu, VT_SET = 0x40u, VT_GET = 0x44u;

	// One object's turn schedule, beside the object (CobInterpreter.cpp keeps it after the object's 0x544 bytes).
	// `exact`: the object runs EXACT; `quiet`: every busy record sleeps, waits on a CALL or waits on an
	// axis; `due`: then the dt after which the first sleeper wakes; `owed`: the dt the sleepers have
	// been given and not yet taken; `wait`: the animation word each of the `waits` records waiting on
	// an axis waits to see at 0 (the axis's speed), the first kWaits of them, the others in Vm::waits.
	// More than both hold: not quiet.
	// `written`: a bit a record whose completion object a script's word overwrote, EXACT, since the
	// record was last taken (which clears its completion object, the engine's too): its RETURN would call
	// through a word no engine code set.
	// `top`: every record from this one on is free, so nothing visits them; at least kThreads, whose
	// statuses a script's stray write can set, and 0 for not known.
	const unsigned kWaits = 8u;
	struct Schedule
	{
		int32_t exact, quiet, due, owed;
		uint32_t waits;
		uint32_t wait[kWaits];
		uint32_t written[(kMostThreads + 31u) / 32u];
		uint32_t top;
	};

	// One call on one object. Everything a call touches is the object, its blocks, the schedule and
	// the host, so two objects may run on two threads, one object on one thread at a time.
	struct Vm
	{
		unsigned char* object;
		const Program* program;
		Schedule* schedule;
		Host* host;
		int32_t* deep;              // a deep program's extension, DeepBytes(); null for none
		Record* more;               // the records past the engine's eight; null for none
		uint32_t* waits;            // room for `threads` - kWaits axes more than the schedule's; null for none
		unsigned threads;           // all the records, the eight with them; read only with `more`
	};

	// A start: 0x4B0940 and 0x4B0A10 with `args` null (no words, sp stays -1, a refusal calls
	// nothing), 0x4B0B00 with args[0..3] (written, sp = argc - 1, and a refusal calls the completion
	// with 0). `runNow` runs every record at dt 0, then the stepper. 1 started, 0 refused.
	int Start(const Vm& vm, int script, uint32_t callback, int runNow, int argc, const int32_t* args);

	// 0x4B0C40: four words in, sp 3, the thread run at once, the four words back in io. 1, or 0
	// refused (io untouched).
	int Query(const Vm& vm, int script, int32_t io[4]);

	// DoScriptsNow 0x4B0D60: every record with dt, then the stepper -- or, FAST, when nothing is due (no
	// sleeper reaches 0, no awaited axis has stopped), the dt owed to the sleepers and the stepper alone,
	// which reads no record. True when it visited no record.
	bool Tick(const Vm& vm, int32_t dt);

	// The owed dt taken off the sleepers, as the turns that owed it would have; the schedule kept.
	void Settle(const Vm& vm);

	// Before anything but this interpreter writes the records (the engine's interpreter in the check
	// build): the owed dt taken off the sleepers, as the turns that owed it would have, and the next
	// turn made to visit them. A saved game only reads them, so the save takes Settle().
	void HandOver(const Vm& vm);

	// The busy records past the engine's eight, which its own code does not know of.
	unsigned BusyMore(const Vm& vm);

	// For a saved game, whose readers without those records would wait for good on one of them: the
	// engine's records whose CALL waits on a record past the eight are made to run on, as if it had
	// returned, and given back as a bit each. RejoinCallers() makes them wait again, but for one whose
	// child is not busy: that one runs on.
	uint32_t FreeCallers(const Vm& vm);
	void RejoinCallers(const Vm& vm, uint32_t callers);

	// Null when the object runs FAST as it is -- one an entry inside a call out, the engine's
	// interpreter or a saved game wrote -- otherwise why it runs EXACT: the program runs FAST, a deep
	// program has its extension, each busy record is at an instruction with its words inside the
	// instruction's bounds, its wait on a piece of the script, its child a slot or -1, and the count
	// equals the busy records.
	const char* Uncovered(const Vm& vm);

#if LUA_ENABLE
	// THE PIECES, for a script host that is not this interpreter (LuaUnits.cpp): what MOVE .. DONT_SHADE
	// write and what the stepper does, on the object's animation block and model as the engine has them,
	// so the engine's readers and a saved game find a piece where a COB script would leave it. `pieces`
	// is the count the animation block was made for, the script file's. A piece at or past it, an axis
	// past 2 and a piece the model lacks are written nowhere and read as 0, as Posed() has it. Speeds
	// are a second, in the engine's numbers, and divided by the object's rate as the opcodes divide them.
	namespace Pieces
	{
		const unsigned SHOWN = PrimitiveShown, CACHED = PrimitiveCached, SHADED = PrimitiveShaded;
		bool Has(unsigned char* object, uint32_t pieces, int piece);
		void Move(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t target, int32_t speed, bool now);
		void Turn(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t target, int32_t speed, bool now);
		void Spin(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t speed, int32_t accel);
		void StopSpin(unsigned char* object, uint32_t pieces, int piece, int axis, int32_t decel);
		void SetFlag(unsigned char* object, uint32_t pieces, int piece, unsigned flag, bool on);
		int32_t Offset(unsigned char* object, uint32_t pieces, int piece, int axis);
		int32_t Angle(unsigned char* object, uint32_t pieces, int piece, int axis);
		bool Moving(unsigned char* object, uint32_t pieces, int piece, int axis);
		bool Turning(unsigned char* object, uint32_t pieces, int piece, int axis);
		void Step(unsigned char* object, uint32_t pieces, int32_t dt);     // the piece stepper 0x4B1C00
		void Rest(unsigned char* object, uint32_t pieces);                 // as the model's build leaves them
	}
#endif
}
