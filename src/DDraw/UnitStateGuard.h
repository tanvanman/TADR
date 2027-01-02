#pragma once

// The receiver of the 0x2C unit state message, 0x48B920, uses the slots, types and unit references in
// it unchecked, and its bit reader has no end. UnitStateMessage.h has the layout. The checks here run
// before the engine acts on each part:
//
//   0x48B960  the sender's block of slots, the GameTime, and what the message may occupy
//   0x48B985  each dirty entry: its slot is in the unit array, its type is one that moves, its payload
//             and the next delta are inside the message
//   0x48BA05  the unit has a mover, once it exists
//   0x48BA5E  the round-robin entry: type, carrier, length
//   0x48B49C  the round robin's unit has a model, once it exists
//   0x44E0DE  the unit an air payload refers to is in the array
//
// A bad entry ends the list: where the next one starts is unknown. The units of the block still make
// their step, and the round-robin entry, whose start is unknown too, is left out. A good entry whose
// unit has no mover is stepped over. An air payload's bad reference becomes "no unit", as 0 already is.
//
// Every message the engine's own sender writes passes unchanged. Which player may name which slot is
// not checked here.

#include <cstdint>

#include "UnitStateMessage.h"

struct TAdynmemStruct;
struct UnitStruct;

namespace UnitStateGuard
{
	// What the message's layout depends on of a unit type.
	struct LookUpType
	{
		const TAdynmemStruct* ta;
		UnitStateMessage::TypeInfo operator()(std::uint32_t type) const;
	};

	// Whether a unit can be carried at this piece of the carrier's model. A carrier that is not alive is
	// not attached to (0x48ABFD).
	bool CarriesAt(const UnitStruct& carrier, int piece);

	// Idempotent. Patches nothing unless all of it can be patched.
	void Install();
	void Shutdown();
}
