#pragma once

// What a unit message must hold before the engine may handle it. The engine's handlers scale the unit
// indexes and the unit type they find in a message without a bound; these checks are the bounds, and the
// tests for the few states of a unit the handlers do not expect. No engine access here: the game's side
// is the World argument (UnitMessageGuard.cpp), so test/unit_message_test.cpp can run them offline.
//
// A message that fails would have read or written outside the engine's arrays, or faulted. Nothing else
// is refused: an index of 0 where the engine takes it for "none", a dead unit, any health or position.

#include <cstdint>
#include <cstring>

namespace UnitMessage
{
	enum Reason
	{
		Safe,
		NoUnits,         // no unit array: no game is loaded
		UnitIndex,       // an index outside the unit array, or 0 where the engine does not test for it
		EmptySeat,       // a unit in the block of a seat nobody has taken
		UnitType,        // not a type of the unit table, or one without a script
		ScriptArguments, // more arguments than the message carries
		Recipient,       // a unit given to nobody in the game
		OffMap,          // a feature on a cell outside the map
		NoPiece,         // carried at a piece the carrier's model does not have
		NoMover,         // a mobile unit without a mover
		WeaponSlot,      // not a weapon slot the unit has
		NoWeapon,        // no weapon in that slot, or no projectile array
		ShotDivide,      // a ballistic shot whose flight time divides by zero
		ReasonCount
	};

	inline std::uint16_t Word(const std::uint8_t* msg, unsigned at)
	{
		return static_cast<std::uint16_t>(msg[at] | (msg[at + 1] << 8));
	}

	inline std::int32_t Dword(const std::uint8_t* msg, unsigned at)
	{
		std::int32_t value;
		std::memcpy(&value, msg + at, sizeof(value));
		return value;
	}

	// The first byte of some of the engine's messages, and a kind of damage (+8 of kDamage).
	const std::uint8_t kAttach = 0x0A, kDamage = 0x0B, kSwitches = 0x11;
	const std::uint8_t kCargoHit = 6;      // the carrier died, not by self-destruction (0x4867DA)

	const std::int32_t kNobody = -1;       // the engine's DirectPlay id for "no player"
	const unsigned     kScriptArguments = 4;

	// Slot 0 is the engine's sentinel, never a unit; slots is main+0x14351, the count with it.
	inline bool IsUnit(unsigned index, unsigned slots) { return index != 0 && index < slots; }
	inline bool IsUnitOrNone(unsigned index, unsigned slots) { return index == 0 || index < slots; }

	// The record 0x4861D0 takes, from a message 0x09 or built by 0x2C.
	//   +1 type   1..count-1: the loader fills the model table from 1 (0x42D69E). Every create asks the
	//             unit's script for its weapons' pieces (0x49E070 -> 0x43E240 -> 0x4B0BC0) without a test
	//             for a missing one, so a type without a script can't be created by anybody.
	//   +3 unit   0 faults at 0x486237. Its slot belongs to a player for the whole game, and the create puts
	//             the unit in that player's control groups (0x4802DD), which only a taken seat has.
	template <class World>
	Reason CheckCreate(const std::uint8_t* record, const World& world)
	{
		if (!world.Slots())
			return NoUnits;
		if (!IsUnit(Word(record, 3), world.Slots()))
			return UnitIndex;
		if (!world.SeatIsTaken(Word(record, 3)))
			return EmptySeat;
		const unsigned type = Word(record, 1);
		if (type == 0 || type >= world.Types() || !world.TypeHasScript(type))
			return UnitType;
		return Safe;
	}

	// A message as the dispatcher 0x453D40 is about to switch on it (0x45485F). 0x0D is not here: its
	// handler is also reached another way, and has CheckShot at its entry. 0x2C has guards of its own.
	template <class World>
	Reason CheckMessage(const std::uint8_t* msg, const World& world)
	{
		const std::uint8_t code = msg[0];
		if (code < 0x09 || code > 0x14 || code == 0x0D || code == 0x0E || code == 0x13)
			return Safe;
		if (code == 0x0F)      // a feature damaged, burnt or destroyed: +2 x, +4 z, in cells (0x481550)
		{
			if (!world.OwnFeatureLayout())
				return Safe;
			return Word(msg, 2) < world.MapWidth() && Word(msg, 4) < world.MapHeight() ? Safe : OffMap;
		}

		const unsigned slots = world.Slots();
		if (!slots)
			return NoUnits;
		const unsigned first = Word(msg, 1);
		switch (code)
		{
		case 0x09:
			return CheckCreate(msg, world);

		case 0x0A:             // attach: +1 the cargo, +3 its carrier, 0 to detach, +5 the carrier's piece
			if (!IsUnitOrNone(first, slots) || !IsUnitOrNone(Word(msg, 3), slots))
				return UnitIndex;
			// Every tick reads the piece of the carrier's model (0x43E19E). It is a signed byte, and -1 is
			// what scripts carry a unit out of sight with.
			if (Word(msg, 3) && !world.HasPiece(Word(msg, 3), static_cast<std::int8_t>(msg[5])))
				return NoPiece;
			return first && world.MobileWithoutMover(first) ? NoMover : Safe;   // 0x48ACE1

		case 0x0B:             // damage: +1 the victim, +3 the attacker, 0 for none
			return IsUnitOrNone(first, slots) && IsUnitOrNone(Word(msg, 3), slots) ? Safe : UnitIndex;

		case 0x0C:             // death: +1 the unit, +7 its killer, 0 for none. The stock handler faults on
		                       // unit 0 (0x4866EA, 0x486706); TABugFix's NullUnitDeathVictim makes it return
			return IsUnitOrNone(first, slots) && IsUnitOrNone(Word(msg, 7), slots) ? Safe : UnitIndex;

		case 0x10:             // a script started: +1 the unit, +5 how many of the four arguments count
			if (!IsUnit(first, slots))
				return UnitIndex;
			return msg[5] <= kScriptArguments ? Safe : ScriptArguments;

		case 0x11:             // a unit's switches: +1 the unit
			return IsUnit(first, slots) ? Safe : UnitIndex;

		case 0x12:             // build finished: +1 the built unit, +3 its builder; the engine tests for 0
			return IsUnitOrNone(first, slots) && IsUnitOrNone(Word(msg, 3), slots) ? Safe : UnitIndex;

		case 0x14:             // a unit given: +1 the unit, +3 the DirectPlay id of who gets it
			if (!IsUnitOrNone(first, slots))
				return UnitIndex;
			return first && !world.HasPlayer(Dword(msg, 3)) ? Recipient : Safe;
		}
		return Safe;
	}

	// Weapon types, the bits of WeaponStruct::WeaponTypeMask the receiver 0x49D270 branches on.
	const std::uint32_t kLineOfSight   = 1u << 0;
	const std::uint32_t kBallistic     = 1u << 1;
	const std::uint32_t kVLaunch       = 1u << 4;
	const std::uint32_t kMapWeapon     = 1u << 5;
	const std::uint32_t kDropped       = 1u << 8;
	const std::uint32_t kSelfPropelled = 1u << 20;
	const std::uint32_t kBurnBlow      = 1u << 23;

	// 0x49CDE0 divides twice: by the weapon's speed (0x49CE6A) and, for a burnblow weapon, the distance
	// to the target by the shot's horizontal speed (idiv, 0x49CF19). `horizontal` is that speed for the
	// pitch the function will use, `distance` what its __ftol leaves in EAX.
	inline bool BallisticDivides(std::uint32_t mask, std::uint32_t speed, std::int32_t horizontal, std::int32_t distance)
	{
		if (speed == 0)
			return false;
		if (!(mask & kBurnBlow))
			return true;
		return horizontal != 0 && !(horizontal == -1 && distance == INT32_MIN);
	}

	// A shot, the 0x24 bytes of a message 0x0D: +1 from, +0xD to, +0x19 weapon, +0x1D pitch, +0x1F target
	// (0 for none), +0x21 shooter, +0x23 which of the shooter's weapons.
	//
	// A map's weapon (meteors) comes first, as in the engine: its senders 0x499BA0 and 0x49DF10 leave
	// +0x1A..+0x23 unset, whatever was on their stack, and the receiver returns at 0x49D326 without
	// reading them.
	template <class World>
	Reason CheckShot(const std::uint8_t* msg, const World& world)
	{
		if (!world.HasProjectiles())
			return NoWeapon;
		if (world.MessageWeaponMask(msg) & kMapWeapon)
			return Safe;

		const unsigned shooter = Word(msg, 0x21);
		if (shooter == 0)
			return Safe;       // 0x49D34E: nothing happens
		if (!world.Slots())
			return NoUnits;
		if (!IsUnit(shooter, world.Slots()))
			return UnitIndex;
		if (!world.IsAlive(shooter))
			return Safe;       // 0x49D35E: nothing happens
		if (msg[0x23] >= world.WeaponCount(shooter))
			return WeaponSlot;
		if (!IsUnitOrNone(Word(msg, 0x1F), world.Slots()))
			return UnitIndex;
		if (!world.HasWeapon(shooter, msg[0x23]))
			return NoWeapon;

		const std::uint32_t mask = world.ShotMask(msg, shooter, msg[0x23]);
		if (mask & kBallistic)
			return world.BallisticIsSafe(msg, shooter, msg[0x23]) ? Safe : ShotDivide;
		if (mask & (kVLaunch | kLineOfSight | kSelfPropelled))
			return Safe;
		if ((mask & kDropped) && !world.HasMover(shooter))
			return NoMover;    // 0x49D512 takes the bomb's speed from the shooter's mover
		return Safe;
	}
}
