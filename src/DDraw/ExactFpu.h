#pragma once

// Two of the engine's floating-point functions made faster, each result the engine's bit for bit.
//
// WHY IT MATTERS. MEASURED 2026-12-04 from outside the game, a sampler on the game thread over
// two games with this module and two without, in one battle of about 7 700 units alive (Total
// Mayhem 11.3.0): the two functions and what _hypot calls are 11.8 % of the game thread on a
// Ryzen 9 7950X under Wine (1.58 ms of a 13 ms tick) and 4.4 % on a Core i7-3770K under Windows
// 10 (0.79 ms of an 18 ms tick); with this module 3.4 % (0.42 ms) and 1.8 % (0.31 ms). The gain
// depends on the CPU: _hypot's control-word changes are what costs on the Ryzen (ExactFpu.cpp,
// kHypotWord).
//
// THE PIECE ROTATION. 0x4B7173(angle, pair), cdecl, rotates the int pair at `pair` by the signed
// 16-bit angle in the low word of its first argument. It returns at once on a zero angle
// (0x4B7176..0x4B717B); otherwise it loads the pair and a copy of it (0x4B717D..0x4B7188), the angle
// in radians and its cosine and sine (fild word; fmul qword [0x509EF8]; fsincos, 0x4B7189..0x4B7193),
// and from those the products, the sum and difference and two fistp (0x4B7194..0x4B71A4). It keeps
// every register but eax. Nine places call it: 0x43D173, 0x44EB0F, 0x48A527 and six in the piece
// matrix's 0x4B6CE3..0x4B6E10. DISASSEMBLED, 0x4B7173..0x4B71A6.
//
// Its fsincos sees only 65 536 inputs, and it is most of the function's time. Install() runs the
// engine's own three instructions for every angle word and keeps the 80-bit cosine and sine;
// the jump at 0x4B7173 then goes to Rotate(), which runs the engine's other instructions around
// two loads from that table.
//
// THE INVARIANT. A call's result is the one the engine's code computes on the same machine. The
// table holds, for each angle word, what this CPU's fsincos returns after fild word; fmul qword
// [0x509EF8] under the control word 0x027F; loading a stored 80-bit value is exact; and the
// instructions around the loads are the engine's. 0x027F is the word the engine's C runtime leaves
// at its start (_controlfp at 0x4E432F: 53-bit significand, round to nearest, every exception
// masked) and play runs under. The fmul's precision and rounding are the control word's, so a call
// under any other control word takes the engine's code (0x4B717D, past its zero-angle test).
// Nothing is shipped precomputed: fsincos differs between CPU makes, so a table from elsewhere
// could disagree with the engine on this machine. A machine can hold processors of more than one
// kind, whose fsincos nothing documents as equal, so the table is filled on every processor, the
// thread pinned to each in turn, and used only when all fill it alike (FillOnEveryProcessor);
// where they differ, or more processors are active than a 32-bit affinity mask names, the engine's
// code stays.
//
// HYPOT. 0x4FB440 is the C runtime's _hypot(x, y), cdecl: it calls its helper 0x4FB480(x, y, 0x18),
// which sets the x87 control word to 0x133F (64-bit significand, round to nearest; 0x4EC4C0 at
// 0x4FB491), takes |x|, |y| and M, the larger (0x4FB4CB..0x4FB52A), then |x|/M and |y|/M each stored to
// a double (0x4FB55B..0x4FB577), the sum of their squares stored (0x4FB57B..0x4FB58D), its root
// through the runtime's sqrt 0x4FB7B4 (fsqrt under 0x037F, the same precision and rounding) stored,
// and the product of the root's and M's significands stored with the exponents added back
// (0x4FB5B0, 0x4FB5B7, 0x4EC290, 0x4EC250); when the caller's control word masks the precision
// exception it restores that word and returns the stored double (0x4FB68A..0x4FB6A8). Under the
// game's own control word that is four or five fldcw a call, four of which change bit 12 (0x1000,
// the 287's infinity control). DISASSEMBLED, 0x4FB440..0x4FB6A8.
//
// The jump at 0x4FB440 goes to Hypot(), which makes the same operations in the same order on the
// same values under 0x033F with one fldcw each way.
//
// THE INVARIANT. Each fdiv, fmul, faddp and fsqrt rounds to the 64-bit significand and each store
// to a double, as the engine's do: IEEE basic operations, the same bits on every x87 under one
// precision and rounding. 0x033F is the helper's 0x133F less bit 12, which no x87 since the 287
// reads and which bears on no operation of finite values. The last step multiplies the root by M
// where the engine multiplies their significands and sets the exponent; scaling by a power of two
// changes no rounding while the result is a normal double, which M in [2^-1000, 2^1000) and a root
// in [1, 2) guarantee. Every other input -- both zero, a NaN or an infinity, M outside that range,
// a caller whose control word unmasks any exception -- goes to the engine's 0x4FB480 as it came.
//
// THE EXCEPTION FLAGS. The status word's sticky flags can differ from the engine's: Rotate() does
// not run the fild, fmul and fsincos that set the precision flag, nor Hypot() the runtime's sqrt.
// The runtime's sqrt core reads that flag (0x4ECA4B): with it set the root goes to a double and
// back through the report path (0x4EC947, 0x4EC950), otherwise it stays whole. Under the game's
// control word the core skips that test (0x4ECA3F), and inside the helper the root is stored to a
// double next either way (0x4FB595). So no value these functions return, and no sqrt made under
// the game's control word, depends on what they leave in the flags.
//
// SAFE ACROSS BUILDS AND PEERS. Install() compares the code this file mirrors with the stock exe's
// and patches only on a match: the rotation whole (0x4B7173..0x4B71A6) and its factor at
// 0x509EF8; _hypot and its helper to the return an input Hypot() computes takes
// (0x4FB440..0x4FB6A8), and by fingerprint the rest of the helper and the runtime code it calls
// (ExactFpu.cpp, kHypotCalls). On a mismatch it logs what differs and leaves the engine alone.
// All of it is identical in retail 3.1 and the seven mod exes checked. The results are the
// engine's, so a peer running this build and one without it stay in sync.
//
// CHECK BUILD. TDRAW_EXACT_FPU_VERIFY=1 runs, on every call, the engine's code and this one on the
// same input and counts the calls whose results differ; tdrawlog.txt gets the counts each time
// the rotations double, from 2^20 on, and on Shutdown(). It takes no times. Developer checks
// only; release builds leave it 0.
//
// Other code at these addresses: none in tdraw or the recorder (neither function, nor the
// constant 0x509EF8, is hooked or patched elsewhere).

namespace ExactFpu
{
	// For each function whose bytes match, installs its jump; the rotation's only once the table
	// is filled and every processor filled it alike. Idempotent.
	void Install();

	// Restores the engine's bytes. Safe to call even if Install() patched nothing.
	void Shutdown();
}
