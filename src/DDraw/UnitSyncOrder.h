#pragma once

// Which moving units go in a tick's 0x2C unit state message, and how much fits in it. No engine and no
// Windows types, so test/unit_sync_order_test.cpp can run it anywhere. UnitSyncTurns.h says why;
// UnitStateMessage.h has the message's layout.

#include <cstdint>

namespace UnitSyncOrder
{
	// The engine's bit writer holds 0x100 dwords (0x415B60). The write that fills the last one makes it grow,
	// and its growth is broken: it allocates 4 bytes and copies the whole buffer into them (0x415C76,
	// 0x415D14, 0x415BB6). So a message stays under this.
	const std::uint32_t kBufferBits = 0x100 * 32;
	// The send queue takes a message of up to 0x42A bytes (0x462911), but TA Forever's relay (gpgnet4ta --maxpacketsize 992)
	// passes a datagram on as it came only up to 992 bytes. A longer one goes in pieces that are confirmed, and all after a
	// lost piece wait until it has come again: a quarter of a second. A datagram is its messages and 20 bytes: DirectPlay's 8,
	// the frame's 7, and 5 that the recorder adds to some, where its player looks (0xFC).
	const std::uint32_t kMostQueued = 992 - 20;     // bytes of messages in a datagram
	const std::uint32_t kMostBytes = 960;           // of this one; what is left is for the short ones that go with it
	static_assert(kMostBytes <= kMostQueued && kMostBytes * 8 <= kBufferBits, "longer than a datagram or the writer may be");

	// The largest an entry and the message's end can be, beside the unit type's bits:
	//   entry:  [16] slot, the move payload. Ground 0x44F4A0: 1 + 2 + 3 * 32 = 99. Air 0x4908C0: 2 + 2 and
	//           0x44DDC0 (8 + 32 + 3 * 16 + 96 = 184) or 0x44E930 (1 + 6 * 32 + 16 = 209)
	//   end:    [16] 0xFFFF, [1] flag, and the round-robin entry 0x48B200: 16 + 8 + 8 + 2 + 1 + 96 + 48 + 32
	const std::uint32_t kMostEntryBits = 16 + 2 + 209 + 2;
	const std::uint32_t kMostEndBits = 16 + 1 + 211;

	// Whether any entry, and any end after it, still fits in a message of `used` bits.
	inline bool HasRoom(std::uint32_t used, std::uint32_t typeBits, std::uint32_t mostBits)
	{
		return used + typeBits + kMostEntryBits + typeBits + kMostEndBits < mostBits;
	}

	// Why a unit has something to send, in the order the list takes them.
	enum Kind : std::uint8_t
	{
		kLate,          // on the ground, and has waited for kLongWait ticks
		kAir,           // an aircraft told a tick late flies that far behind for as long as it goes on
		kAirAgain,      // where an aircraft flies to, said in an earlier message: said once more, in case that one is lost
		kHeldUp,        // on the ground, whether it is held up has changed: a copy that walks on goes a cell too far
		kPath,          // a path the others do not have: most go on as the old one did for a while
		kRepeat,        // they have all of it already
		kKinds,
		kNothing = kKinds
	};

	// Before that a unit waits for those of the kinds above its own.
	const std::uint32_t kLongWait = 30;

	// The kind of a unit that has something to send and was left out for `waited` ticks so far. An aircraft stays one: none but
	// those that have waited long go before it, and these may have no share.
	inline Kind WithWait(Kind kind, std::uint32_t& waited)
	{
		if (kind == kAirAgain || kind == kRepeat)
			waited = 0;
		else if (waited++ >= kLongWait && kind != kAir)
			return kLate;
		return kind;
	}

	// One tick's list, until the message is full: kind after kind, and the units of each kind in turn, from the
	// slot next[kind] on and round to it again. Those that have waited long get a share of the room first, and more
	// when the aircraft with something new are done: so no one waits for ever, and few aircraft wait at all. Where a kind did not fit,
	// next[kind] becomes its first unit left out. An empty message has room for an entry, so each tick that has
	// anything to send sends some of it.
	//
	//   kind(slot)    why the slot's unit has something to send; another kind once it is written
	//   used()        the message's bits so far, and mostBits the most it may have
	//   write(slot)   adds the unit's entry
	//   lateShare     in percent, for those that have waited long
	template <class KindOf, class Used, class Write>
	void Fill(std::uint32_t slots, std::uint32_t (&next)[kKinds], std::uint32_t typeBits,
		const KindOf& kind, const Used& used, const Write& write, std::uint32_t mostBits,
		std::uint32_t lateShare)
	{
		const std::uint32_t share = used() + (mostBits > used() ? (mostBits - used()) * lateShare / 100 : 0);
		const Kind passes[] = { kLate, kAir, kLate, kAirAgain, kHeldUp, kPath, kRepeat };
		for (int pass = 0; pass < 7; ++pass)
		{
			const Kind k = passes[pass];
			const std::uint32_t from = next[k] < slots ? next[k] : 0;       // the unit limit was higher in the game before
			for (std::uint32_t i = 0; i < slots; ++i)
			{
				const std::uint32_t slot = from + i < slots ? from + i : from + i - slots;
				if (kind(slot) != k)
					continue;
				const bool full = !HasRoom(used(), typeBits, mostBits);
				if (full || (!pass && used() >= share))
				{
					next[k] = slot;
					if (full && pass)
						return;
					break;
				}
				write(slot);
			}
		}
	}
}
