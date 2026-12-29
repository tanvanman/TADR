#pragma once

// What a player's name, colour, side, unit limit and the lobby's unit lists may be for the engine to use
// them. Each limit is the engine's own, with the code it comes from; nothing here is a judgement of what is
// sensible. No Windows, no engine: test/player_info_rules_test.cpp runs it offline.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace PlayerInfoRules
{
	// PlayerStruct::Name and SecondName: 30 bytes each, the terminator included (row +0x2B and +0x49; the
	// unit pointers follow at +0x67).
	const std::size_t kNameRoom = 30;

	// How many bytes of `name` go into `room` with a terminator after them. `leads` tells the first byte of a
	// two-byte character, which is not cut in two.
	template <typename Leads>
	std::size_t NameLength(const char* name, std::size_t room, Leads leads)
	{
		std::size_t at = 0;
		while (at + 1 < room && name[at])
		{
			const std::size_t size = leads(static_cast<std::uint8_t>(name[at])) && name[at + 1] ? 2 : 1;
			if (at + size >= room)
				break;
			at += size;
		}
		return at;
	}

	// The 185 bytes a player tells about itself (PlayerInfoStruct).
	const std::size_t kInfoSize = 0xB9;       // 0x454557: 0x2E dwords and a byte
	// The menu copies the whole name (0x444E05), and the next field it always writes is at +0x8B (0x4462E2);
	// 0x451874 puts 11 bytes at +0x80 only when 0x512D28 has a text. What reads the name has room for more.
	const std::size_t kMapNameRoom = 0x8B;
	const std::size_t kSide = 0x95, kColour = 0x96;
	const unsigned kColours = 10;             // 0x4523F1, 0x45258F
	const unsigned kNoColour = 0xFF;          // none given yet (0x45133E, 0x4563F5)
	const unsigned kSides = 5;                // the records at main+0x37F3D (0x431A56)

	enum Mended { kNothing = 0, kMendedMapName = 1, kMendedColour = 2, kMendedSide = 4 };

	// Makes `info`, about to replace `now`, safe to use. A field the engine cannot use keeps the value the
	// player had. `sides`: how many sidedata.tdf has, 0 when it is not known. `started`: the level loads or
	// runs, where each reader needs a colour.
	inline unsigned MendInfo(std::uint8_t* info, const std::uint8_t* now, unsigned sides, bool started)
	{
		unsigned mended = kNothing;
		if (!std::memchr(info, 0, kMapNameRoom))
		{
			info[kMapNameRoom - 1] = 0;
			mended |= kMendedMapName;
		}
		if (info[kColour] >= kColours && (info[kColour] != kNoColour || started) && info[kColour] != now[kColour])
		{
			info[kColour] = now[kColour];
			mended |= kMendedColour;
		}
		if (sides > kSides)
			sides = kSides;
		if (sides && info[kSide] >= sides)
		{
			info[kSide] = now[kSide] < sides ? now[kSide] : 0;
			mended |= kMendedSide;
		}
		return mended;
	}

	// The units of a player. The engine's array has 10 * limit + 1 records and their number is a word
	// (0x4854EA..0x4854EF), so 6553 is the most it can hold; none divides by zero (0x48B835, 0x48BAAB).
	const unsigned kLeastUnits = 1, kMostUnits = 6553;

	inline unsigned UnitLimit(unsigned told)
	{
		return told < kLeastUnits ? kLeastUnits : told > kMostUnits ? kMostUnits : told;
	}

	// The unit types a game can have, so the most one player can report: a type's number is a word on the wire
	// and in a unit.
	const std::size_t kMostUnitTypes = 0x10000;

	// A sound of the interface by its number. 0xFFFF is the engine's own "none" (0x47F0C7, 0x47F32D).
	inline bool SoundExists(std::uint32_t id, std::uint32_t count) { return id < count || id == 0xFFFF; }
}
