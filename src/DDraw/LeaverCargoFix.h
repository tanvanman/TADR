#pragma once

// A player who quits does not kill the units the other players carry: the ones being built in their labs,
// and the passengers of their transports.
//
// The level teardown frees every unit this machine knows, the copies of other players' units too
// (0x485980, at 0x491B95), while the network still works. To free a carrier is to destroy it, and the
// destructor 0x4866D0 tells every player what became of its cargo: a hit of 30000 of kind 6 on each unit
// (0x48680B) and a detach (0x48681D). A unit freed before its carrier sends its own detach (0x4867CB).
// The unit's owner believes both, so units die in a lab that nobody touched.
//
// Two halves, since players are on different releases. Neither changes a message:
//   A, the player who quits: the teardown says nothing about a unit when neither it nor its carrier belongs
//      to this machine. The leaver's own units die as before, and the passengers of its transports with them.
//   B, the player who stays, against a leaver without A: Ignores() names a kind 6 hit, a detach or an attach
//      that came from the network for a unit and a carrier that are both this machine's. UnitMessageGuard drops
//      it.
//      When the carrier dies, it dies here, and its cargo with it. The orders and scripts that put a unit on a
//      carrier of ours run here too, but for one: another player's transport that lands on our air pad sets
//      its passenger down there (0x411E41). So an attach counts while the unit is in another's carrier.
//
// B also acts when nobody quits, on two kinds of message:
//   - Detaches of frames in their owner's lab, from machines that have destroyed their own copy of the frame.
//   - A script's attach and drop go out from every machine that runs the script (0x481340, 0x4813B0).
//     Escalation's submarine pens (ARMASPEN and three more) attach some frames and drop them a tick later,
//     without asking whose the pen is. So B ignores the attach as well: with the detach alone ignored, the
//     frame that the owner's own script has dropped would be back in the pen, and stay.
//
// B asks for BOTH owners. A unit in another player's transport must take the hit: when that transport is
// shot down, the hit and the detach of a third machine can arrive before the death itself. The detach can't
// be ignored, as that transport also unloads with it, and a unit that had ignored only the hit would then
// outlive its transport.
//
// Kind 3 (the carrier self-destructed, or its player was rejected) is left alone, as are all other kinds; only
// the destructor's loop makes a kind 6. B is no protection against a player who sends false messages: a hit of
// any other kind still counts.
//
// The other machines' copies of a unit that B kept can show no health and no carrier for a while. The
// owner's 0x2C puts both right (0x48B4B2, 0x48B58B). The engine aims at a unit without looking at its health.

#include <cstdint>

#include "config.h"

namespace LeaverCargoFix
{
#if LEAVER_CARGO_FIX_ENABLE
	// A. Idempotent; patches nothing unless all four calls are stock. B needs no patch of its own.
	void Install();
	void Shutdown();

	// B. For a message the dispatcher is about to handle, whose unit indexes are inside the unit array
	// (UnitMessage::CheckMessage).
	bool Ignores(const std::uint8_t* msg);
#else
	inline void Install() {}
	inline void Shutdown() {}
	inline bool Ignores(const std::uint8_t*) { return false; }
#endif
}
