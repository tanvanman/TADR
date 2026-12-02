#pragma once

// The decision logic of ReclaimAssist, with no engine access, so it can be compiled and tested on its own.
//
// Vanilla feature reclaim keeps its progress on the order: order+0x36 starts at 15 + (E+M)/2 (ground) or
// 30 + (E+M)/2 (air), every callback subtracts 2 (add ecx,-2 at 0x404C7F / 0x414961) and sets the next callback
// 2 ticks later; at <= 0 the order moves on and pays (the stock ground handler after one more countdown, see
// below). Two constructors on one feature each
// count their own copy, so the second adds nothing.
//
// Here the reclaimers of one player that work the same feature (same root tile, same FeatureDef) count down one
// shared counter. Every callback still subtracts the vanilla 2 and the order still stores the result, so the
// engine's own code decides completion, the nano beam and the payout. One unit alone gets exactly the vanilla
// sequence; N units together need the same total number of callbacks, spread over N units.
//
// Exactly one unit completes a shared job: the one whose callback takes the counter to <= 0. A unit that meets
// the job already completed (its own next callback, or a newcomer) ends its order instead of storing the shared
// value, so its synced counter can never finish a next-stage feature (featurereclamate, or a heap a weapon made
// of the wreck) or pay twice.
//
// An order whose own counter is already <= 0 has finished its countdown and runs as vanilla, touching no slot.
// Only the completer (or a unit outside the table) can hold such a counter: helpers store a counter > 0 or are
// ended. The stock ground handler (v3.1, Mayhem, OTA, ProTA, Twilight) runs one extra countdown in state 4 after
// state 3 reaches <= 0, before state 5 pays; that pass must reach the payout. Escalation's handler has no such
// pass (its state 3 sets state 4 first), so there this never triggers.
//
// Each unit takes at most one step off a shared counter per kMinStepTicks (the engine's own cadence, 2 ticks):
// otherwise a unit given a new order every tick could step faster than one unit can. A step that comes too soon
// holds: the order stores the shared value unchanged and the job is not refreshed.

#include <cstdint>

namespace ReclaimAssistCore
{
	const int kPlayers        = 10;    // TAdynmemStruct::Players[10]
	const int kSlotsPerPlayer = 256;   // distinct features one player can be reclaiming at once; a power of two
	const int kProbeWindow    = 8;     // slots searched per lookup; none usable -> that unit reclaims alone, as vanilla
	const int kStaleTicks     = 8;     // a slot that nobody decremented for longer than this is free (4 callbacks)
	const int kDecrement      = 2;     // vanilla's per-callback decrement
	const int kMinStepTicks   = 2;     // one unit's steps on a shared counter are at least this far apart

	static_assert((kSlotsPerPlayer & (kSlotsPerPlayer - 1)) == 0, "kSlotsPerPlayer must be a power of two");
	static_assert(kProbeWindow > 0 && kProbeWindow <= kSlotsPerPlayer, "kProbeWindow out of range");

	struct Slot
	{
		uint32_t key;       // root tile key + 1; 0 = never used (tile (0,0) packs to key 0)
		uint32_t def;       // FeatureDef index
		int32_t  lastTick;  // GameTime of the last decrement
		int32_t  counter;   // the shared counter; <= 0 once the job is done
	};

	struct Table
	{
		Slot slot[kPlayers][kSlotsPerPlayer];
	};

	enum Action
	{
		kVanilla,    // store `counter` (= current - 2) and touch nothing else
		kStore,      // store `counter` (the shared value)
		kEndOrder,   // the job was completed by another unit: end this order (return code 8), store nothing
		kHold,       // this unit stepped less than kMinStepTicks ago: store `counter` (the shared value, unchanged)
	};

	struct Decision
	{
		Action  action;
		int32_t counter;
	};

	inline bool Fresh(const Slot& s, int32_t now)
	{
		return s.key != 0 && now >= s.lastTick && now - s.lastTick <= kStaleTicks;
	}

	// `last` = GameTime of this unit's last step + 1 (0 = never). Time going backwards (a new game) never holds.
	inline bool StepAllowed(int32_t last, int32_t now)
	{
		return last == 0 || now < last - 1 || now - (last - 1) >= kMinStepTicks;
	}

	inline uint32_t Bucket(uint32_t key)
	{
		key *= 0x9E3779B1u;
		key ^= key >> 16;
		return key & static_cast<uint32_t>(kSlotsPerPlayer - 1);
	}

	// One tick callback of a reclaiming unit owned by player `owner`, on the feature of type `def` whose root tile
	// packs to `tileKey`. `current` is the order's counter before this callback (<= 0 only on the stock ground
	// handler's post-completion pass), `now` the
	// GameTime. Only this unit's owner's slots are read or written. `unitLast` is this unit's step record (see
	// StepAllowed), updated on every step; nullptr = no rate limit (tests of the job logic alone).
	inline Decision Decide(Table& t, unsigned owner, uint32_t tileKey, uint32_t def, int32_t current, int32_t now,
	                       int32_t* unitLast = nullptr)
	{
		Decision d = { kVanilla, current - kDecrement };
		const uint32_t key = tileKey + 1u;
		if (current <= 0 || owner >= static_cast<unsigned>(kPlayers) || key == 0)
			return d;               // current <= 0: this order already finished its countdown (see the header)

		Slot* part = t.slot[owner];
		const uint32_t first = Bucket(key);
		Slot* live = nullptr;
		Slot* freeSlot = nullptr;
		bool doneOther = false;
		for (int i = 0; i < kProbeWindow; ++i)
		{
			Slot& s = part[(first + static_cast<uint32_t>(i)) & static_cast<uint32_t>(kSlotsPerPlayer - 1)];
			if (!Fresh(s, now))
			{
				if (!freeSlot)
					freeSlot = &s;
				continue;
			}
			if (s.key != key)
				continue;
			if (s.def == def)
			{
				live = &s;          // at most one fresh slot per (key, def): a new one is made only when none is found
				break;
			}
			if (s.counter <= 0)
				doneOther = true;   // the feature at this tile was just completed and replaced by another type
		}

		if (live)
		{
			if (live->counter <= 0)
			{
				d.action = kEndOrder;
				return d;
			}
			if (unitLast && !StepAllowed(*unitLast, now))
			{
				d.action = kHold;
				d.counter = live->counter;
				return d;
			}
			live->counter -= kDecrement;
			live->lastTick = now;
			if (unitLast)
				*unitLast = now + 1;
			d.action = kStore;
			d.counter = live->counter;
			return d;
		}
		if (doneOther)
		{
			d.action = kEndOrder;
			return d;
		}
		if (!freeSlot)
			return d;               // probe window full: this unit reclaims alone, exactly as vanilla

		freeSlot->key = key;
		freeSlot->def = def;
		freeSlot->lastTick = now;
		freeSlot->counter = current - kDecrement;   // seeded from this order: a unit alone keeps its own progress
		if (unitLast)
			*unitLast = now + 1;                    // a seed starts from the order's own counter: never held
		d.action = kStore;
		d.counter = freeSlot->counter;
		return d;
	}
}
