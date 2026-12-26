#pragma once

// Whether the engine can use a map's .ota. No engine or Windows dependency, so that
// test/tdf_parse_test.cpp runs it offline. MapGuard.h says where it is used.
//
// Every limit here is the size of a block the engine writes into, or a number it divides by, as
// DISASSEMBLED from the stock exe: what it can hold is never refused, however unlikely it looks. What
// can be cut short without changing a game is not here: see MapGuard.h.

#include <cstdint>
#include <cstring>

#include "TdfParse.h"

namespace OtaFile
{
	using TdfParse::Section;

	// The first of that name, in any case, as 0x4C3410 finds it.
	inline const Section* Child(const Section& in, const char* name)
	{
		for (Section** s = in.sections; s != in.sectionsEnd; ++s)
			if (TdfParse::Compare((*s)->name, name) == 0)
				return *s;
		return nullptr;
	}

	// The value the getters find (0x4C48C0), or null.
	inline const char* Value(const Section& in, const char* key)
	{
		for (const TdfParse::Pair* p = in.pairs; p != in.pairsEnd; ++p)
			if (TdfParse::Compare(p->key, key) == 0)
				return p->value;
		return nullptr;
	}

	// The engine's atoi (0x4C46C0): what does not fit wraps.
	inline std::int32_t Number(const char* text)
	{
		if (!text)
			return 0;
		while (*text == ' ' || (*text >= '\t' && *text <= '\r')) ++text;
		const bool minus = *text == '-';
		if (*text == '-' || *text == '+') ++text;
		std::uint32_t n = 0;
		for (; *text >= '0' && *text <= '9'; ++text)
			n = n * 10 + static_cast<std::uint32_t>(*text - '0');
		return static_cast<std::int32_t>(minus ? 0u - n : n);
	}

	inline bool IsLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

	// The objectives' unit names (0x48E010), each copied with no bound to the end of a block of its own:
	// the most characters that still fit. `letters`: read by "%[a-zA-Z],%i", so only the letters count.
	struct Objective { const char* key; std::size_t most; bool letters; };
	const Objective kObjectives[] = {
		{ "BuildUnitType", 33, false },            // 0x32 bytes, from +0x10 (0x48E114)
		{ "CaptureUnitType", 31, false },          // 0x2C, from +0x0C (0x48E1A5)
		{ "KillAllOfType", 37, false },            // 0x36, from +0x10 (0x48E224)
		{ "AllUnitsKilledOfType", 37, false },     // 0x36, from +0x10 (0x48E734)
		{ "KillUnitType", 35, true },              // 0x30, from +0x0C (0x48E2D4)
		{ "MoveUnitToRadius", 47, true },          // 0x40, from +0x10 (0x48E392)
		{ "UnitTypePassesX", 35, true },           // 0x34, from +0x10 (0x48E49E)
		{ "UnitTypePassesZ", 35, true },           // 0x34, from +0x10 (0x48E587)
	};

	const char* const kNoHeader = "it has no [GlobalHeader]";

	// Null when the engine can use the map, otherwise why not. `campaign`: as a mission, where the wind
	// shown on its screen is a remainder by the range's size (0x47903F).
	inline const char* Check(const Section& root, bool campaign)
	{
		const Section* const header = Child(root, "GlobalHeader");
		if (!header)
			return kNoHeader;
		for (const Objective& o : kObjectives)
		{
			const char* const value = Value(*header, o.key);
			std::size_t length = 0;
			while (value && value[length] && (!o.letters || IsLetter(value[length]))) ++length;
			if (length > o.most)
				return "the name of a unit in its objectives is too long";
		}
		if (campaign && static_cast<std::uint32_t>(Number(Value(*header, "maxwindspeed")))
			- static_cast<std::uint32_t>(Number(Value(*header, "minwindspeed"))) == 0xFFFFFFFFu)
			return "its range of wind speeds is empty";
		return nullptr;
	}
}
