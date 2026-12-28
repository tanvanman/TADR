#pragma once

// Faster enemies-in-range search. CLASS A: the same list, members and order, purely faster.
//
// THE FUNCTION. 0x40AD80, __stdcall(int player, const int* point, int radius, int unused,
// UnitVector* out), `ret 0x14`, lists every enemy unit a player can see within `radius` of
// `point`. Its four call sites: the weapon target finder 0x40B7B0 (at 0x40B82F and 0x40B85F),
// 0x401CE0 (at 0x401D2C) and the guard order 0x4021F0 (at 0x402379); each passes a zeroed
// vector and the seat byte at unit+0xFF. It reads the player's record from the table at
// 0x5119C0 and walks two unit vectors in it:
//   * +0x05: every enemy unit the player sees (begin +0x09, end +0x0D);
//   * +0x15: the player's radar contacts (begin +0x19, end +0x1D), walked only when the
//     record's +0x79 is non-zero (a targeting facility is active) AND `out` is still empty
//     after the first walk.
// For each unit it squares dx = point[0] - XPos and dz = point[2] - YPos (16.16 dwords) in 64
// bits through two CRT helpers each (__allmul 0x4E4400, then a shift by 32 at 0x4E43D0), adds
// the two high dwords and compares the sum, signed, with radius * radius (32-bit). A unit in
// range that is alive (UnitStateMask 0x10000000) and not dying (0x4000) is appended to `out`.
//
// WHY IT MATTERS. The target finder draws TA's random stream over this list, so its members AND
// THEIR ORDER are simulation state, and the four helper calls an enemy are most of its cost.
// MEASURED with the check build below (3.9.02 exe, OTA), on the same calls: the engine's
// function took 4.54x the cycles of this one over 271 985 calls of a skirmish with four AIs,
// and 3.89x over 266 878 calls of a 262-unit-a-side battle with targeting facilities,
// where 255 593 of the calls also walked the radar contacts.
//
// WHAT THIS DOES. Install() puts a 5-byte JMP at 0x40AD80 to FindCandidates(), which reads the
// same fields in the same order and does the same arithmetic inline (__emul high dwords; the sum
// and radius * radius wrap in 32 bits). Appends store in place while the vector has room, as the
// engine's vector insert 0x408F30 does, and otherwise call 0x408F30. Both of the engine's appends
// (0x408F30 in the first walk, the inlined one in the radar walk) grow a full vector to
// size + max(1, size) through 0x4B4F10 (DISASSEMBLED), so the vector, capacity included, is the
// engine's.
//
// A seat without a record gets an empty list and one log line, where the engine would read a
// null record and crash; a seat outside 0..9, where the engine would read past the table, the
// same. Stock never asks for either.
//
// SAFE ACROSS BUILDS AND PEERS. Install() compares the engine's whole function (0x40AD80 ..
// 0x40B0C2, 0x342 bytes) with the stock bytes this file mirrors and patches only on a match
// (FunctionPatch); on a mismatch it logs the first differing byte and leaves the engine alone.
// Because the results are identical, a peer running this build and one without it stay in sync.
//
// THE WEAPON SCAN'S COLUMNS. Most calls come from the weapon scan 0x4089A0, which asks once for
// each idle weapon of the units it passes, with almost none of the seen vector in range: a vector
// of every enemy on the map under permanent line of sight, of the ones the seat's units see
// otherwise. Install() also takes the scan's two call sites (0x408C9A, 0x408CA7, both in 0x408C40)
// with a call to a wrapper that marks the scan's span: inside it the first request for a vector
// reads every listed unit's whole-unit x and z into two columns of 16-bit words, and each request
// passes over the units the columns place beyond the radius, eight at a time, testing the rest
// from their records exactly as above, in the vector's order. Nothing the scan reaches moves a
// unit or changes a player's vector (the reasons, and what the columns save, are in
// TargetCandidates.cpp), so the columns stay true for the scan's span; outside it every request
// walks the records. The scan's 578 bytes are compared first with the stock ones and with the
// "Eliminate targetlocking" rewrite of Total Mayhem, ProTA, TA Zero and Escalation (but for the
// target of its call at 0x408B48, which may be the engine's 0x49D120 or the recorder's
// InterceptsOnlyList search), and the call sites are taken only on a match. The recorder writes code
// after tdraw loads (the patch loaders' lists are written before), so every scan compares its
// bytes and that call's target again first; on a difference the scan's requests walk the records from then on. The compare
// covers the scan's own code; the functions it calls rest on the reading in TargetCandidates.cpp.
//
// CLOAK PROXIMITY CHECK (0x40B0D0). Right after 0x40AD80 sits its sibling boolean predicate
// 0x40B0D0, __stdcall(int player, const int* point, int radius), `ret 0x0C`, which returns 1 if
// any alive, non-dying unit in `player`'s seen vector (+0x09/+0x0D) is within `radius` of
// `point` (using the exact same __allmul / __allshr 32-bit wrapped distance check), else 0. Its
// sole caller in the stock exe is the cloak loop (4th of 5 unit loops) of DrawOtherPlayer_MAPPEDMEM
// (0x467440, loop at 0x467672..0x4676FE, call at 0x4676C8), which runs once every 30 ticks for
// every live cloakable unit owned by an active local human or AI player (controller 1 or 2). In late-game matches with hundreds of cloakable units and
// thousands of seen enemies, those millions of CRT helper calls produce 10-34 ms single-tick
// spikes every 30 ticks.
//
// Install() fingerprints all 229 stock bytes of 0x40B0D0 and patches it to AnyEnemyInRange(),
// using the same inline __emul check. When the cloak loop (0x467672..0x4676FE) and the single call
// site to 0x467440 in 0x464F80 (0x46556D) match the stock bytes, Install() also wraps 0x46556D so
// that calls returning to 0x4676CD (the call inside those 141 fingerprinted bytes) reuse the same
// 8-wide SSE2 16-bit coordinate columns on the seen vector (at most one column build per player
// per 30-tick pass, since the unit array is grouped by player). The cloak loop calls nothing else
// and writes only the tested unit's decloak timer (+0xB0) and flag (+0x110 |= 0x1000), never
// moving a unit or modifying a player's seen vector; every call to 0x467440 re-checks the 141
// stock bytes of 0x467672..0x4676FE and falls back to walking the records if they ever change (or
// if column allocation fails, returning the exact stock result with no desync risk).
//
// CHECK BUILD. TDRAW_TARGET_CANDIDATES_VERIFY=1 also runs the engine's own functions beside these,
// compares their results, counts radar walks and times both; tdrawlog.txt gets the totals
// periodically and on Shutdown(), with the number of scans/passes inside which a listed unit's
// position or a player's vector changed (it must stay 0). Developer measurements only; release
// builds leave it 0.
//
// Other code at these addresses: none in tdraw or the recorder at 0x40AD80, 0x40B0D0, 0x408F30,
// 0x5119C0, 0x408C9A, 0x408CA7, 0x46556D, or the cloak loop (0x467672..0x4676FE). Recorder's
// LOS_AllyPlayer hooks 0x46555F (6 bytes) and jumps directly to 0x46556D; TenPlayerReplay
// (0x46754A), TABugFix (0x467608; 0x467440/0x465572 are unused constants) and LOS_Radar
// (0x4674AB, 0x46750E, 0x46782F) all sit outside the cloak loop 0x467672..0x4676FE.

namespace TargetCandidates
{
	// Which weapon scan (0x4089A0) the two call sites were taken over: 0 none (the scan was not
	// one this file knows, or the search itself was not installed), 1 the stock one, 2 the
	// targetlocking rewrite. ExtraWeapons.cpp gives targets to weapons 4 and up after each
	// scan, as that scan would.
	int ScanKind();

	// Compares 0x40AD80 and 0x40B0D0 with the stock bytes and, on a match, installs their jumps
	// and column wrappers (weapon scan 0x408C9A/0x408CA7, radar/cloak pass 0x46556D). Idempotent.
	void Install();

	// Restores all patched engine bytes and frees column scratch storage. Safe to call even if
	// Install() patched nothing.
	void Shutdown();
}
