#include "config.h"

// A developer's check build, asked for on the compiler's command line (/DTDRAW_EXACT_FPU_VERIFY=1).
// Not a config switch: no config_*.h names it.
#ifndef TDRAW_EXACT_FPU_VERIFY
#define TDRAW_EXACT_FPU_VERIFY 0
#endif

#if FAST_SIMULATION_ENABLE

#include "ExactFpu.h"

#include <cstring>
#include <emmintrin.h>

#include "FunctionPatch.h"
#include "iddrawsurface.h"

namespace
{
	const DWORD kRotationAddr = 0x004B7173u;

	// The whole rotation, 0x4B7173 through `ret` at 0x4B71A6, as the stock TotalA.exe has it.
	const BYTE kRotationBytes[] = {
		0x55, 0x8B, 0xEC, 0x66, 0x83, 0x7D, 0x08, 0x00, 0x74, 0x28, 0x8B, 0x45, 0x0C, 0xDB, 0x40, 0x04,
		0xDB, 0x00, 0xD9, 0xC1, 0xD9, 0xC1, 0xDF, 0x45, 0x08, 0xDC, 0x0D, 0xF8, 0x9E, 0x50, 0x00, 0xD9,
		0xFB, 0xDC, 0xCD, 0xDE, 0xCC, 0xDC, 0xCA, 0xDE, 0xC9, 0xDE, 0xC3, 0xDE, 0xE9, 0xDB, 0x18, 0xDB,
		0x58, 0x04, 0xC9, 0xC3,
	};

	const DWORD kHypotAddr = 0x004FB440u;

	// _hypot and its helper, 0x4FB440 through the helper's `ret` at 0x4FB6A8, as the stock TotalA.exe
	// has them (the entry between the two, 0x4FB460, calls the same helper and is left as it is).
	const BYTE kHypotBytes[] = {
		0x8B, 0x44, 0x24, 0x10, 0x8B, 0x4C, 0x24, 0x0C, 0x8B, 0x54, 0x24, 0x08, 0x6A, 0x18, 0x50, 0x8B,
		0x44, 0x24, 0x0C, 0x51, 0x52, 0x50, 0xE8, 0x25, 0x00, 0x00, 0x00, 0x83, 0xC4, 0x14, 0xC3, 0x90,
		0x8B, 0x44, 0x24, 0x10, 0x8B, 0x4C, 0x24, 0x0C, 0x8B, 0x54, 0x24, 0x08, 0x6A, 0x11, 0x50, 0x8B,
		0x44, 0x24, 0x0C, 0x51, 0x52, 0x50, 0xE8, 0x05, 0x00, 0x00, 0x00, 0x83, 0xC4, 0x14, 0xC3, 0x90,
		0x83, 0xEC, 0x10, 0x53, 0x55, 0x56, 0x57, 0x68, 0xFF, 0xFF, 0x00, 0x00, 0x68, 0x3F, 0x13, 0x00,
		0x00, 0xE8, 0x2A, 0x10, 0xFF, 0xFF, 0x8B, 0xD8, 0x8B, 0x44, 0x24, 0x32, 0x8B, 0xC8, 0x83, 0xC4,
		0x08, 0x81, 0xE1, 0xF0, 0x7F, 0x00, 0x00, 0x81, 0xF9, 0xF0, 0x7F, 0x00, 0x00, 0x8B, 0x4C, 0x24,
		0x32, 0x0F, 0x84, 0x28, 0x02, 0x00, 0x00, 0x8B, 0xD1, 0x81, 0xE2, 0xF0, 0x7F, 0x00, 0x00, 0x81,
		0xFA, 0xF0, 0x7F, 0x00, 0x00, 0x0F, 0x84, 0x14, 0x02, 0x00, 0x00, 0xDD, 0x44, 0x24, 0x24, 0xDC,
		0x1D, 0xB0, 0xEB, 0x4F, 0x00, 0xDF, 0xE0, 0xF6, 0xC4, 0x01, 0x74, 0x0A, 0xDD, 0x44, 0x24, 0x24,
		0xD9, 0xE0, 0xDD, 0x5C, 0x24, 0x24, 0xDD, 0x44, 0x24, 0x2C, 0xDC, 0x1D, 0xB0, 0xEB, 0x4F, 0x00,
		0xDF, 0xE0, 0xF6, 0xC4, 0x01, 0x74, 0x0A, 0xDD, 0x44, 0x24, 0x2C, 0xD9, 0xE0, 0xDD, 0x5C, 0x24,
		0x2C, 0xDD, 0x44, 0x24, 0x2C, 0xDC, 0x5C, 0x24, 0x24, 0xDF, 0xE0, 0xF6, 0xC4, 0x41, 0x75, 0x0E,
		0x8B, 0x74, 0x24, 0x2C, 0x8B, 0x7C, 0x24, 0x30, 0x89, 0x74, 0x24, 0x18, 0xEB, 0x0C, 0x8B, 0x74,
		0x24, 0x24, 0x8B, 0x7C, 0x24, 0x28, 0x89, 0x74, 0x24, 0x18, 0x89, 0x7C, 0x24, 0x1C, 0xDD, 0x44,
		0x24, 0x18, 0xDC, 0x1D, 0xB0, 0xEB, 0x4F, 0x00, 0xDF, 0xE0, 0xF6, 0xC4, 0x40, 0x74, 0x1C, 0x68,
		0xFF, 0xFF, 0x00, 0x00, 0x53, 0xE8, 0x76, 0x0F, 0xFF, 0xFF, 0xDD, 0x05, 0xB0, 0xEB, 0x4F, 0x00,
		0x83, 0xC4, 0x08, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x10, 0xC3, 0xDD, 0x44, 0x24, 0x24, 0xDC,
		0x74, 0x24, 0x18, 0x8D, 0x44, 0x24, 0x14, 0x50, 0x83, 0xEC, 0x08, 0xDD, 0x5C, 0x24, 0x30, 0xDD,
		0x44, 0x24, 0x38, 0xDC, 0x74, 0x24, 0x24, 0xDD, 0x5C, 0x24, 0x38, 0xDD, 0x44, 0x24, 0x30, 0xDC,
		0x4C, 0x24, 0x30, 0xDD, 0x44, 0x24, 0x38, 0xDC, 0x4C, 0x24, 0x38, 0xDE, 0xC1, 0xDD, 0x1C, 0x24,
		0xE8, 0x1F, 0x02, 0x00, 0x00, 0xDD, 0x1C, 0x24, 0xE8, 0xE3, 0x0D, 0xFF, 0xFF, 0xDD, 0x5C, 0x24,
		0x24, 0x83, 0xC4, 0x0C, 0x8D, 0x4C, 0x24, 0x10, 0x51, 0x57, 0x56, 0xE8, 0xD0, 0x0D, 0xFF, 0xFF,
		0xDC, 0x4C, 0x24, 0x24, 0x83, 0xC4, 0x0C, 0xDD, 0x5C, 0x24, 0x18, 0x8B, 0x74, 0x24, 0x1C, 0x8B,
		0x7C, 0x24, 0x18, 0x56, 0x57, 0xE8, 0xC6, 0x0C, 0xFF, 0xFF, 0x8B, 0x6C, 0x24, 0x18, 0x8B, 0x54,
		0x24, 0x1C, 0x03, 0xC5, 0x83, 0xC4, 0x08, 0x03, 0xC2, 0x3D, 0x00, 0x04, 0x00, 0x00, 0x7E, 0x4A,
		0x05, 0x00, 0xFA, 0xFF, 0xFF, 0x50, 0x56, 0x57, 0xE8, 0x63, 0x0C, 0xFF, 0xFF, 0xDD, 0x5C, 0x24,
		0x24, 0x8B, 0x54, 0x24, 0x28, 0x8B, 0x44, 0x24, 0x24, 0x8B, 0x4C, 0x24, 0x3C, 0x83, 0xC4, 0x0C,
		0x53, 0x52, 0x8B, 0x54, 0x24, 0x34, 0x50, 0x8B, 0x44, 0x24, 0x34, 0x51, 0x8B, 0x4C, 0x24, 0x34,
		0x52, 0x8B, 0x54, 0x24, 0x48, 0x50, 0x51, 0x52, 0x6A, 0x11, 0xE8, 0x81, 0x03, 0xFF, 0xFF, 0x83,
		0xC4, 0x24, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x10, 0xC3, 0x3D, 0x03, 0xFC, 0xFF, 0xFF, 0x7D,
		0x4A, 0x05, 0x00, 0x06, 0x00, 0x00, 0x50, 0x56, 0x57, 0xE8, 0x12, 0x0C, 0xFF, 0xFF, 0xDD, 0x5C,
		0x24, 0x24, 0x8B, 0x44, 0x24, 0x28, 0x8B, 0x4C, 0x24, 0x24, 0x8B, 0x54, 0x24, 0x3C, 0x83, 0xC4,
		0x0C, 0x53, 0x50, 0x8B, 0x44, 0x24, 0x34, 0x51, 0x8B, 0x4C, 0x24, 0x34, 0x52, 0x8B, 0x54, 0x24,
		0x34, 0x50, 0x8B, 0x44, 0x24, 0x48, 0x51, 0x52, 0x50, 0x6A, 0x12, 0xE8, 0x30, 0x03, 0xFF, 0xFF,
		0x83, 0xC4, 0x24, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x10, 0xC3, 0x50, 0x56, 0x57, 0xE8, 0xCD,
		0x0B, 0xFF, 0xFF, 0xDD, 0x5C, 0x24, 0x24, 0x83, 0xC4, 0x0C, 0xF6, 0xC3, 0x20, 0x74, 0x1A, 0x68,
		0xFF, 0xFF, 0x00, 0x00, 0x53, 0xE8, 0x26, 0x0E, 0xFF, 0xFF, 0xDD, 0x44, 0x24, 0x20, 0x83, 0xC4,
		0x08, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x10, 0xC3,
	};

	// One angle's cosine and sine as fsincos leaves them, 80 bits each, in half a cache line.
	struct Entry
	{
		BYTE cosine[16];
		BYTE sine[16];
	};
	static_assert(sizeof(Entry) == 32, "Rotate() shifts the angle by 5");

	const unsigned kAngles = 0x10000u;
	const unsigned kChunk  = 1024u;

	__declspec(align(64)) Entry g_table[kAngles];
	Entry g_other[kChunk];          // another processor's fill of one chunk, compared with g_table

	// The control word the table is filled under and used under, and the one HypotSteps() computes
	// under: why these two, ExactFpu.h. A fldcw that changes bit 12, which kHypotWord leaves out,
	// costs about 155 cycles on a Zen 4 and one that changes only the precision about none
	// (MEASURED, 20 million of each).
	const WORD kTableWord = 0x027Fu;
	const WORD kHypotWord = 0x033Fu;
	static_assert(kTableWord == 0x027F, "Rotate() compares with the literal");

	const DWORD kHypotHelperAddr = 0x004FB480u;

	// What the two functions use beyond their own bytes, compared before either jump is placed: the
	// same in retail 3.1 and the seven configs' exes.
	//
	// The rotation's factor is data in a writable section, which the fill reads once and the engine
	// at every call. Its fmul at 0x4B718C is the one instruction of the exe that names it, so the
	// exe has no writer; something else writing it after Install() is not seen, as with the code.
	const StockRange kRotationReads[] = {
		{ 0x00509EF8u, 0x0008u, 0x01ADA29Bu, "the angle's factor at 0x509EF8" },
	};
	// _hypot: the rest of the helper, which an input Hypot() computes does not run and which is
	// compared so that the function is compared whole; then what such an input does run: the
	// sqrt (0x4FB7B4, to its last return 0x4FB859); the runtime's floating-point support as one
	// range, which holds the significand and exponent helpers and the control-word routine
	// (0x4EC250, 0x4EC290, 0x4EC380, 0x4EC4C0), the sqrt's core and its way into the report
	// (0x4EC9A5..0x4ECA64, 0x4EC947) and what the report calls for an inexact result (0x4EBDD0
	// with its 0x4EC4F0, and 0x4EC1B0), among code _hypot never reaches; the report itself with
	// its jump table (0x4F59C0..0x4F5ADF); and the two zeros the helpers compare with, read-only
	// data. The two calls that leave these ranges an inexact result does not make: the report's
	// 0x4F4C20 (skipped at 0x4F5A65) and 0x4EC1B0's 0x4EEE30 (for kinds 1 to 3). The sqrt also
	// tests a writable flag (0x529EC4 at 0x4FB83B), which chooses between two returns of the
	// same root.
	const StockRange kHypotCalls[] = {
		{ 0x004FB6A9u, 0x00EDu, 0x5007D590u, "the rest of the helper" },
		{ 0x004FB7A0u, 0x00BAu, 0x3FD9A5C6u, "the runtime's sqrt" },
		{ 0x004EB860u, 0x1205u, 0x63E9EF40u, "the runtime's floating-point support (0x4EB860..0x4ECA64)" },
		{ 0x004F59C0u, 0x0120u, 0x58914DF6u, "the runtime's exception report" },
		{ 0x004FEBB0u, 0x0008u, 0x9BE17165u, "the helper's zero at 0x4FEBB0" },
		{ 0x004FDF10u, 0x0008u, 0x9BE17165u, "the runtime's zero at 0x4FDF10" },
	};

	FunctionPatch g_rotation("[ExactFpu]", kRotationAddr, kRotationBytes, sizeof(kRotationBytes));
	FunctionPatch g_hypot("[ExactFpu]", kHypotAddr, kHypotBytes, sizeof(kHypotBytes));

	typedef double (__cdecl *HypotHelperFn)(unsigned __int64 x, unsigned __int64 y, int operation);

	// The engine's fild word; fmul qword [0x509EF8]; fsincos for the angle words first..stop-1 under
	// kTableWord, the cosine and then the sine stored whole. The bytes of an entry it does not
	// write stay zero. False when the x87 reported an invalid operation or a stack fault on the
	// way: registers left in use by the code before DllMain would make every processor store the
	// same indefinites, which the comparison between processors cannot see. The flags are cleared
	// first so that the answer is about this fill, and after it so that the caller's control word
	// comes back to none pending.
	bool Fill(Entry* entries, unsigned first, unsigned stop)
	{
		WORD saved, angle, status;
		__asm
		{
			fnstcw saved
			fnclex
			fldcw  kTableWord
			mov    edx, entries
			mov    ecx, first
			mov    eax, 00509EF8h
		nextAngle:
			mov    angle, cx
			fild   angle
			fmul   qword ptr [eax]
			fsincos
			fstp   tbyte ptr [edx]
			fstp   tbyte ptr [edx + 16]
			add    edx, 32
			inc    ecx
			cmp    ecx, stop
			jb     nextAngle
			fnstsw status
			fnclex                                      // the precision flag, were the caller to unmask it
			fldcw  saved
		}
		return (status & 0x0041) == 0;          // invalid operation, stack fault
	}

	// The table filled on processor `cpu` (the first asked) or compared with the first's there, the
	// thread pinned to `cpu` and found on it before and after. False, with a log line, when the
	// thread cannot be held there, the fill was not clean or the processor's fsincos differs.
	bool FillOn(unsigned cpu, bool first)
	{
		if (!SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(1) << cpu))
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the thread could not be pinned to processor %u; piece rotation not installed", cpu);
			return false;
		}
		for (unsigned tries = 0; tries < 4 && GetCurrentProcessorNumber() != cpu; ++tries)
			Sleep(tries);
		if (GetCurrentProcessorNumber() != cpu)
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] processor %u could not be reached; piece rotation not installed", cpu);
			return false;
		}
		bool clean = true;
		if (first)
			clean = Fill(g_table, 0, kAngles);
		else
		{
			for (unsigned from = 0; clean && from < kAngles; from += kChunk)
			{
				clean = Fill(g_other, from, from + kChunk);
				if (clean && std::memcmp(g_other, g_table + from, sizeof(g_other)) != 0)
				{
					IDDrawSurface::OutptFmtTxt("[ExactFpu] processor %u's fsincos differs from the first's in angles 0x%04X..0x%04X; piece rotation not installed",
						cpu, from, from + kChunk - 1);
					return false;
				}
			}
		}
		if (!clean)
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the x87 reported an invalid operation or a stack fault while processor %u filled the table; piece rotation not installed", cpu);
			return false;
		}
		if (GetCurrentProcessorNumber() != cpu)
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the thread left processor %u; piece rotation not installed", cpu);
			return false;
		}
		return true;
	}

	// g_table filled on every processor of the machine: true when every processor's fill equals the
	// first's. A thread pinned to one processor cannot run on another, so the comparison is between
	// processors and not between scheduling accidents. Every processor of the system mask and not
	// of the process's, which anything may widen later; a narrower process mask is widened for the
	// fill. The system mask names one processor group and at most 32 processors in a 32-bit
	// process, so a machine with more active processors than it names is refused. Processors
	// brought online while the game runs are not compared.
	//
	// The thread is the game's own, so what the pins change is put back: the process's mask when
	// the fill widened it, then the thread's, which lies inside it, then the thread's ideal
	// processor where the system keeps one, should a pin have moved it (MEASURED 2026-12-04 on
	// Windows 10: eight pins left it where it was; Wine 9 keeps none). Widening the process gives
	// every thread of it the process's mask, and so does putting it back: a thread that had a
	// narrower mask of its own, other than this one, keeps the process's. A processor that never
	// runs the pinned thread holds the game's start here; the line logged before the walk names
	// this module in that case.
	bool FillOnEveryProcessor()
	{
		const HANDLE process = GetCurrentProcess();
		const HANDLE thread = GetCurrentThread();
		DWORD_PTR processMask = 0, systemMask = 0;
		if (!GetProcessAffinityMask(process, &processMask, &systemMask) || !systemMask)
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the machine's processors could not be read; piece rotation not installed");
			return false;
		}
		unsigned named = 0;
		for (unsigned cpu = 0; cpu < 8 * sizeof(systemMask); ++cpu)
			named += static_cast<unsigned>((systemMask >> cpu) & 1);
		const DWORD active = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
		if (active != named)
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] %u active processors, %u in the system mask; piece rotation not installed", active, named);
			return false;
		}
		GROUP_AFFINITY threadWas = {};
		if (!GetThreadGroupAffinity(thread, &threadWas))
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the thread's processors could not be read; piece rotation not installed");
			return false;
		}
		PROCESSOR_NUMBER idealWas = {};
		const bool hasIdeal = GetThreadIdealProcessorEx(thread, &idealWas) != 0;   // Wine 9 keeps none
		IDDrawSurface::OutptFmtTxt("[ExactFpu] filling the rotation's table on each of %u processors", named);

		const bool narrow = processMask != systemMask;
		const bool widened = narrow && SetProcessAffinityMask(process, systemMask);
		bool same = !narrow || widened;
		if (!same)
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the process could not be widened to every processor; piece rotation not installed");
		bool first = true;
		for (unsigned cpu = 0; same && cpu < 8 * sizeof(systemMask); ++cpu)
		{
			if (!((systemMask >> cpu) & 1))
				continue;
			same = FillOn(cpu, first);
			first = false;
		}
		if (widened && !SetProcessAffinityMask(process, processMask))
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the process's processors could not be put back to 0x%X", static_cast<unsigned>(processMask));
		if (!SetThreadAffinityMask(thread, static_cast<DWORD_PTR>(threadWas.Mask)))
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the thread's processors could not be put back to 0x%X", static_cast<unsigned>(threadWas.Mask));
		if (hasIdeal && !SetThreadIdealProcessorEx(thread, &idealWas, nullptr))
			IDDrawSurface::OutptFmtTxt("[ExactFpu] the thread's ideal processor could not be put back to %u", static_cast<unsigned>(idealWas.Number));
		return same;
	}

	// values = |x|, |y|, M; stored = |x|/M, |y|/M, the sum of their squares, its root, the result:
	// the engine's operations and stores in its order, under the helper's precision and rounding
	// with one fldcw each way. Returns 0, having computed nothing, when the caller's control word
	// unmasks an exception. The control word is read back as the 16 bits fnstcw stored: a wider
	// read of the slot would wait for the store to leave the store buffer.
	__declspec(naked) int __cdecl HypotSteps(const double* values, double* stored)
	{
		__asm
		{
			sub    esp, 4
			fnstcw word ptr [esp]
			movzx  eax, word ptr [esp]
			and    eax, 3Fh
			cmp    eax, 3Fh
			jne    refuse
			fldcw  kHypotWord
			mov    eax, dword ptr [esp + 8]
			mov    ecx, dword ptr [esp + 12]
			fld    qword ptr [eax]
			fdiv   qword ptr [eax + 16]
			fstp   qword ptr [ecx]
			fld    qword ptr [eax + 8]
			fdiv   qword ptr [eax + 16]
			fstp   qword ptr [ecx + 8]
			fld    qword ptr [ecx]
			fmul   qword ptr [ecx]
			fld    qword ptr [ecx + 8]
			fmul   qword ptr [ecx + 8]
			faddp  st(1), st
			fstp   qword ptr [ecx + 16]
			fld    qword ptr [ecx + 16]
			fsqrt
			fstp   qword ptr [ecx + 24]
			fld    qword ptr [ecx + 24]
			fmul   qword ptr [eax + 16]
			fstp   qword ptr [ecx + 32]
			fldcw  word ptr [esp]
			add    esp, 4
			mov    eax, 1
			ret
		refuse:
			add    esp, 4
			xor    eax, eax
			ret
		}
	}

	// True, and the result, for an input HypotSteps() computes as the engine does (ExactFpu.h). The
	// doubles are classified as their bits (finite doubles of one sign order as their bits do, and
	// a NaN or an infinity is the larger of any pair, so the range test on M refuses it) and
	// carried to HypotSteps() as SSE values: one 8-byte store each, which its 8-byte load can take
	// from the store buffer; two 4-byte stores it would have to wait out.
	__forceinline bool HypotHere(const unsigned __int64& x, const unsigned __int64& y, double* result)
	{
		const unsigned __int64 kMagnitude = 0x7FFFFFFFFFFFFFFFull;
		const unsigned __int64 ax = x & kMagnitude, ay = y & kMagnitude;
		const bool yLarger = ay > ax;                              // the engine's: |y| when |y| > |x|, else |x|
		const unsigned exponent = static_cast<unsigned>((yLarger ? ay : ax) >> 52);
		if (exponent < 0x3FFu - 1000u || exponent >= 0x3FFu + 1000u)
			return false;
		// The SSE mask is a constant of the image: loaded from the local above it would be one
		// 8-byte load of two 4-byte stores, the wait this function exists to avoid.
		const __m128i magnitude = _mm_set_epi32(0, 0, 0x7FFFFFFF, -1);
		const __m128i vx = _mm_and_si128(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(&x)), magnitude);
		const __m128i vy = _mm_and_si128(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(&y)), magnitude);
		double values[3], stored[5];
		_mm_storel_epi64(reinterpret_cast<__m128i*>(&values[0]), vx);
		_mm_storel_epi64(reinterpret_cast<__m128i*>(&values[1]), vy);
		_mm_storel_epi64(reinterpret_cast<__m128i*>(&values[2]), yLarger ? vy : vx);
		if (!HypotSteps(values, stored))
			return false;
		*result = stored[4];
		return true;
	}

	// The arguments travel as their bits, as the engine's _hypot moves them: a copy through the x87
	// would quiet a signalling NaN on its way to the helper.
	__forceinline double EngineHypot(unsigned __int64 x, unsigned __int64 y)
	{
		return reinterpret_cast<HypotHelperFn>(kHypotHelperAddr)(x, y, 0x18);
	}
}

#if TDRAW_EXACT_FPU_VERIFY
namespace
{
	volatile LONG g_tableLoads;     // counted by Rotate() itself, each time it loads from the table
}
#endif

namespace ExactFpu
{
	// The release rotation: the engine's function with its fild word; fmul; fsincos replaced by two
	// loads from the table. A zero angle returns as the engine's does, before anything else; a call
	// under another control word goes on in the engine's code past its zero-angle test (0x4B717D),
	// which wants only ebp set up. Like the engine's it changes no register but eax. External
	// linkage so that the link map lists it.
	__declspec(naked) void __cdecl Rotate(int angle, int* pair)
	{
		__asm
		{
			push   ebp
			mov    ebp, esp
			cmp    word ptr [ebp + 8], 0
			je     done
			sub    esp, 4
			fnstcw word ptr [esp]                       // read back as 16 bits, as in HypotSteps()
			movzx  eax, word ptr [esp]
			cmp    eax, 027Fh                           // kTableWord
			jne    engineCode
#if TDRAW_EXACT_FPU_VERIFY
			lock inc dword ptr [g_tableLoads]
#endif
			mov    eax, dword ptr [ebp + 0Ch]           // 0x4B717D..0x4B7188
			fild   dword ptr [eax + 4]
			fild   dword ptr [eax]
			fld    st(1)
			fld    st(1)
			movzx  eax, word ptr [ebp + 8]
			shl    eax, 5
			fld    tbyte ptr [g_table + eax + 16]       // the sine, then the cosine on top of it,
			fld    tbyte ptr [g_table + eax]            // as fsincos leaves them
			fmul   st(5), st                            // 0x4B7194..0x4B71A4
			fmulp  st(4), st
			fmul   st(2), st
			fmulp  st(1), st
			faddp  st(3), st
			fsubp  st(1), st
			mov    eax, dword ptr [ebp + 0Ch]
			fistp  dword ptr [eax]
			fistp  dword ptr [eax + 4]
		done:
			leave
			ret
		engineCode:
			mov    esp, ebp
			mov    eax, 004B717Dh
			jmp    eax
		}
	}

#if !TDRAW_EXACT_FPU_VERIFY
	// The release hypot. External linkage so that the link map lists it.
	double __cdecl Hypot(unsigned __int64 x, unsigned __int64 y)
	{
		double result;
		if (HypotHere(x, y, &result))
			return result;
		return EngineHypot(x, y);
	}
#endif
}

#if TDRAW_EXACT_FPU_VERIFY
namespace
{
	volatile LONGLONG g_rotations, g_zeroAngles, g_fromTable, g_rotationsDiffer;
	volatile LONGLONG g_hypots, g_hypotsHere, g_hypotsDiffer;
	volatile LONG g_otherWords;

	// push ebp; mov ebp,esp; cmp word [ebp+8],0: whole instructions, position-independent.
	const DWORD kPrologueLen = 8u;

	typedef void (__cdecl *RotateFn)(int angle, int* pair);

	WORD ControlWord()
	{
		WORD current;
		__asm fnstcw current
		return current;
	}

	bool Doubled(LONGLONG n)
	{
		return n >= (1 << 20) && !(n & (n - 1));
	}

	void LogCounts(const char* when)
	{
		IDDrawSurface::OutptFmtTxt("[ExactFpu] VERIFY %s: %lld rotations, %lld of angle 0, %lld from the table, %lld differed; "
			"%lld hypots, %lld computed here, %lld differed",
			when, g_rotations, g_zeroAngles, g_fromTable, g_rotationsDiffer, g_hypots, g_hypotsHere, g_hypotsDiffer);
	}

	// Every call: the release rotation on a copy of the pair, the engine's on the pair itself. "From
	// the table" is what Rotate() did, by its own count, not what it should have done; rotations
	// are the game thread's, so the count moves by this call alone.
	void __cdecl RotateBoth(int angle, int* pair)
	{
		int mine[2] = { pair[0], pair[1] };
		const bool zero = (angle & 0xFFFF) == 0;
		const LONG loads = g_tableLoads;
		ExactFpu::Rotate(angle, mine);
		const bool table = g_tableLoads != loads;
		if (!zero && !table && InterlockedIncrement(&g_otherWords) <= 4)
			IDDrawSurface::OutptFmtTxt("[ExactFpu] VERIFY: a rotation under control word 0x%04X took the engine's code", ControlWord());
		reinterpret_cast<RotateFn>(g_rotation.Engine())(angle, pair);
		const LONGLONG n = InterlockedIncrement64(&g_rotations);
		if (zero)
			InterlockedIncrement64(&g_zeroAngles);
		if (table)
			InterlockedIncrement64(&g_fromTable);
		if ((mine[0] != pair[0] || mine[1] != pair[1]) && InterlockedIncrement64(&g_rotationsDiffer) <= 8)
			IDDrawSurface::OutptFmtTxt("[ExactFpu] VERIFY: DIFFERENT: angle 0x%04X gives (%d, %d) here, (%d, %d) from the engine",
				angle & 0xFFFF, mine[0], mine[1], pair[0], pair[1]);
		if (Doubled(n))
			LogCounts("so far");
	}

	// The engine's function keeps every register but eax, which a C++ function does not.
	__declspec(naked) void __cdecl RotateChecked(int angle, int* pair)
	{
		__asm
		{
			push   ecx
			push   edx
			push   dword ptr [esp + 10h]
			push   dword ptr [esp + 10h]
			call   RotateBoth
			add    esp, 8
			pop    edx
			pop    ecx
			ret
		}
	}

	// Every call: the engine's helper, and beside it the release computation where it would run.
	double __cdecl HypotBoth(unsigned __int64 x, unsigned __int64 y)
	{
		const double theirs = EngineHypot(x, y);
		InterlockedIncrement64(&g_hypots);
		double mine;
		if (HypotHere(x, y, &mine))
		{
			InterlockedIncrement64(&g_hypotsHere);
			if (std::memcmp(&mine, &theirs, sizeof(mine)) != 0 && InterlockedIncrement64(&g_hypotsDiffer) <= 8)
			{
				double dx, dy;
				std::memcpy(&dx, &x, 8);
				std::memcpy(&dy, &y, 8);
				IDDrawSurface::OutptFmtTxt("[ExactFpu] VERIFY: DIFFERENT: hypot(%.17g, %.17g) = %.17g here, %.17g from the engine", dx, dy, mine, theirs);
			}
		}
		return theirs;
	}
}
#endif

namespace
{
	// The table is filled only for the function Rotate() mirrors and the factor it was written
	// against, and the jump placed only on a table every processor filled alike.
	void InstallRotation()
	{
		if (g_rotation.Installed())
			return;
		if (const StockRange* changed = FirstNotStock(kRotationReads, _countof(kRotationReads)))
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] %s is not the stock one; piece rotation not installed", changed->what);
			return;
		}
		if (!g_rotation.MatchesStock() || !FillOnEveryProcessor())
			return;
#if TDRAW_EXACT_FPU_VERIFY
		g_rotation.Install(&RotateChecked, "installed with VERIFY: piece rotation at 0x4B7173, the engine's and the table's on every call", kPrologueLen);
#else
		g_rotation.Install(&ExactFpu::Rotate, "installed: piece rotation at 0x4B7173 from a table");
#endif
	}

	void InstallHypot()
	{
		if (g_hypot.Installed())
			return;
		if (const StockRange* changed = FirstNotStock(kHypotCalls, _countof(kHypotCalls)))
		{
			IDDrawSurface::OutptFmtTxt("[ExactFpu] %s is not the stock code; _hypot not installed", changed->what);
			return;
		}
#if TDRAW_EXACT_FPU_VERIFY
		g_hypot.Install(&HypotBoth, "installed with VERIFY: _hypot at 0x4FB440, the engine's result returned and this one compared with it");
#else
		g_hypot.Install(&ExactFpu::Hypot, "installed: _hypot at 0x4FB440 under one control-word switch");
#endif
	}
}

namespace ExactFpu
{
	void Install()
	{
		InstallRotation();
		InstallHypot();
	}

	void Shutdown()
	{
#if TDRAW_EXACT_FPU_VERIFY
		if (g_rotation.Installed() || g_hypot.Installed())
			LogCounts("total");
#endif
		g_rotation.Remove();
		g_hypot.Remove();
	}
}

#endif // FAST_SIMULATION_ENABLE
