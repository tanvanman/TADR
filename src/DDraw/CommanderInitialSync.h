#pragma once

#include "config.h"

#if COMMANDER_INITIAL_SYNC_ENABLE

// Eliminates initial remote commander flashing (green nanoframe wireframe), delayed or
// wrong spawn placement, and first-sync-cycle movement corruption in multiplayer games
// and replays.
//
// THE BUG. At game start, remote commanders suffer from four compounding causes until
// TA's round-robin UnitMove_DeserializeAndUpdate (0x48B3F0) reaches slot 0 at tick
// PlayerUnitsNumber_Skim (~50 s at a 1500 unit cap):
//   1. Packet_Dispatcher (0x453D40) drops every state-6-only packet (0x09, 0x11, 0x2C,
//      etc.) that arrives while State_GUI_CallBack == 5 (0x45477F), including remote
//      commanders' initial 0x09 CREATE_UNIT packets and early replay packets.
//   2. UNITS_CreateFromNetwork (0x4861D0) always calls Unit_Init (0x485A40) at 0x4862B8
//      with fullHp = 0, setting Nanoframe = 1.0f, Health = 0, and cIsCloaked = 0. Because
//      no 0x10 BUILD_FINISHED packet is ever sent for a starting commander, remote clients
//      render it as a pulsing green nanoframe wireframe (0x458DD0) and NanoframeNoLos
//      suppresses its sight until tick Skim.
//   3. Retransmitted duplicate initial 0x09 packets (observed in replays recorded at the
//      DirectPlay layer below TA's sequence deduplicator) re-enter 0x4861D0, which kills
//      the already-live commander (0x4864B0) and recreates it as a fullHp = 0 nanoframe.
//   4. Legacy TABugFix GhostComFix (0x4553F2) overwrites XPos/YPos of already-live moving
//      commanders without updating grid/spatial-bucket/LOS state, while GhostComFixAssist
//      (0x4954ED at tick 90) hardcodes unitIndex = 0 for every mobile unit < min(Skim, 90)
//      and injects a synthetic (from->to) 0x2C packet that clobbers real paths or morphs
//      slot 0 if another mobile land unit exists.
//
// WHAT THIS DOES. Four coordinated components replace GhostComFix / GhostComFixAssist:
//   1. State-5 deferral (0x453D94, 0x45477F, 0x49842F): buffers state-6 gameplay packets
//      arriving during loading in a bounded FIFO (4096 packets / 512 KB cap) and replays
//      them in arrival order once FUN_00497f40 finishes loading and enters 0x496790.
//   2. Complete initial commander spawn (0x4862B8, 0x486312, 0x4553E4): promotes the very
//      first creation into a remote player's slot 0 within GameTime < Skim to fullHp = 1
//      when UnitID matches a starting commander, activates activatewhenbuilt before reveal,
//      normalizes any misattributed initial slot-0 commander 0x09 to the unit slot's true
//      owner block, and ignores duplicate initial 0x09 packets targeting an already-live
//      complete slot-0 commander (tail-jumping normal calls to 0x4861D0 so [esp] == 0x4553E9
//      is preserved for UnitIdentity).
//   3. Safe empty-slot 0x2C seeding & legacy tick-90 guard (0x4553F4, 0x48B9B6): seeds
//      (fromX, fromY) only when UnitID == 0 before dirty-create, and intercepts legacy
//      tick-90 GhostComFixAssist packets from historical recordings / older peers so they
//      create a missing commander or apply native ground relocation for historical
//      Commander Warp without clobbering paths or morphing slot 0.
//   4. Authoritative CHAT_05 (0x43) snapshot: broadcasts one 65-byte snapshot per local
//      starting commander on the first unpaused simulation tick (or after Commander Warp
//      completes), validated by DirectPlay sender DPID, globally unique slot-0 unitIndex,
//      map bounds, and stale-tick checks.
//
// SIMULATION & MIXED VERSIONS. Remote clients start with Nanoframe = 0.0f, Health = MaxHP,
// and ActivateWhenBuilt active during ticks 0..Skim-1 instead of waiting for tick Skim,
// which affects remote sight (under NanoframeNoLos), remote activation state, and early-
// contact visibility on tiny maps; therefore this feature is gated by
// COMMANDER_INITIAL_SYNC_ENABLE in all seven config_*.h files, and every player in a mod
// with the switch enabled should run the same build.
//
// Mixed-version behaviour in both directions:
//   - Old client / old replay viewer receiving from a new client or new recording:
//     CHAT_05 (0x43) starts with NUL (nullText = 0x00), so older builds ignore it cleanly
//     without crashing or desyncing chat. However, because GhostComFixAssist is retired when
//     this switch is on, an older peer or older replay viewer loses the tick-90 fallback and
//     will not see a stationary or Commander-Warped commander from a new client/recording
//     appear or relocate until it moves or tick Skim.
//   - New client / new replay viewer receiving from an old client or historical recording:
//     State-5 deferral, complete initial slot-0 spawn, duplicate-0x09 filtering, empty-slot
//     0x2C seeding, and legacy tick-90 sanitisation all work on existing .tad/.pro recordings
//     and mixed-version older peers without requiring re-recording.
//
// SAFE ACROSS BUILDS AND MODS. Install() checks every patched call target, byte sequence,
// and both engine packet descriptor table instructions (0x463931 -> 0x512AD8, 0x454758 ->
// 0x512BC0) before writing any hook, reads every splice back, rolls back atomically on
// failure, and restores all hooks in Shutdown().
namespace CommanderInitialSync
{
	void Install();
	void Shutdown();
	bool IsInstalled();
}

#endif // COMMANDER_INITIAL_SYNC_ENABLE
