#pragma once

#include "config.h"

#if RECLAIM_ASSIST_ENABLE

// Feature reclaim assist (RECLAIM_ASSIST_ENABLE).
//
// Several constructors of one player reclaiming the same feature (wreck, rock, tree) now add up: each still
// works at the vanilla rate, whatever its build power, and they share one progress counter. One constructor
// alone takes exactly as long as in vanilla; two take about half as long, N about 1/N. Ground and air
// constructors of any type can work together. The feature pays once, through the engine's own payout; the other
// helpers end with the engine's own "Reclamation failed". A unit takes at most one step every 2 ticks, so
// re-issuing orders cannot beat the vanilla rate. Indestructible features (Escalation: armwalk_heap) are left out
// and behave as vanilla.
//
// The logic is ReclaimAssistCore.h. Hooks: the counter store in the ground and air tick
// (0x404C82 / 0x414964, `mov eax,ecx ; mov [edi+0x36],ecx`). Every byte the module relies on is checked first,
// ground and air separately; the ground handler is accepted in Escalation's layout and in the stock layout (v3.1,
// Mayhem, OTA, ProTA, Twilight). A path whose bytes differ, or whose patch does not read back, stays vanilla with
// a log line.
//
// Cannot desync: mission handlers run only on the machine that owns the unit, the table is per owner and read
// only there, and the payout and feature removal are the engine's own (the owner broadcasts the removal).

namespace ReclaimAssist
{
	void Install();
	void Shutdown();
}

#endif // RECLAIM_ASSIST_ENABLE
