#pragma once

// UnitSyncTail -- a big army's units stand where their owner has them, on every screen.
//
// Root cause in stock TotalA.exe:
//   - Each peer moves its copy of a ground unit by the same step 0x43DD20 as its owner moves the unit. The step goes by
//     nothing but the unit itself, up to three waypoints and one bit, "refused a taken cell" (bit 2 of the mover's flags):
//     a copy does not ask for itself whether a cell is taken (0x43D8E3). Told both in their tick, it is the owner's unit to
//     the last bit.
//   - They are told in the list of the 0x2C message (UnitSyncTurns.h), 99 bits even where only the bit has changed. With
//     more than some 60 changes a tick units wait their turn, and their copies walk on along the old path, or into a unit
//     they should have waited for. Nothing in an entry says where the unit is, so they stay wrong until the round
//     robin comes by: every 50 seconds at 1500 units.
//   - A lost message is not sent again (0x4568B0 is a bare ret), and costs every copy a step and some their path. One that
//     comes after a later one is taken in as if it were new (0x48B920): old paths replace newer ones, and every copy steps again.
//   MEASURED 2026-12-31, 1500 units on patrol: ground units 17 world units off on average, 186 at most.
//
// Fix: behind the end of the engine's 0x2C, where its reader and those of recorders and older versions stop, every message
// with a unit in it carries (UnitTail.h has the layout)
//   - the bit and the path of every ground unit whose own have changed in this tick;
//   - the same of the tick before, so that a message lost alone costs nothing: the reader makes up the missed step;
//   - the exact place of units that were told something late, or were put somewhere by other than their own step, once; and
//     of two units in turn, the second an aircraft whose place has not been said for a while.
// Every tick is sent at its end, in a datagram of its own; stock waits for six, and so does this while someone in the game has an
// older version. See UnitSyncPace.h for what uneven ones do.
//
// The reader begins before the engine reads the message: one that a later one has overtaken is dropped, the steps of those that
// did not come are made up, and this tick's changes are taken in. The places come last, after the engine's step. Nothing is kept
// but each sender's last tick: what is said is done, so a watcher, a replay and a player who joins late need no more than the messages.
//
// A player without this reads the engine's part as before, and is seen as before.

struct PlayerStruct;

namespace UnitSyncTail
{
	// After UnitSyncTurns, UnitStateGuard, UnitMessageGuard and ShareSplit, which check the code that this changes. Patches nothing
	// unless all it relies on is the stock code.
	void Install();
	void Shutdown();

	struct Room
	{
		unsigned tail;                  // bytes to leave free at the message's end: 0 if this is off
		bool groundReads;               // whether someone learns of ground units from the list alone
	};
	// For UnitSyncTurns, as it writes this tick's list for a player of this machine, who has so many aircraft with
	// something new to send. Looks at the player's units.
	Room Begin(const PlayerStruct* player, unsigned aircraft);
	// An aircraft: whether it has nothing new left to send, or the list had no room for it.
	void Aircraft(unsigned slot, bool told);
}
