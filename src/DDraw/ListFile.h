#pragma once

// A list of the battle room's unit limits (SAVEGAME\*.LST, "Load List" and "Save List" on the restriction
// screen), as the engine writes it (0x44B230): a count, then as many entries of a unit's key (the 4 bytes at
// +0x13E of its definition) and its limit, all 32-bit little-endian.
//
// The engine reads it (0x44B140) as many times as the count says, without a look at what fread returned: a
// file shorter than its count gives the last entry read again and again, or values from its stack when no
// entry is there, and a count of two billion makes it search the units that many times. Read() gives only
// the entries that are whole, in order. Every limit is one the engine takes: -1 is none, any other is
// compared with the number of such units (0x485FB0), and the slider draws it within its own length
// (0x45B9B0).
//
// Engine-free, for the offline test (test/list_file_test.cpp).

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ListFile
{
	struct Entry
	{
		std::uint32_t key;
		std::int32_t limit;
	};

	enum Fault
	{
		kWhole,          // as many entries as its count, or more, which the engine does not read either
		kShort,          // fewer whole entries than its count: those are taken, the rest left out
		kNoCount,        // not even a count: nothing is taken
	};

	// `read(out, bytes)`: up to `bytes` more of the file into `out`, the number read; fewer only at its end.
	// `take(entry)`: for each whole entry the engine would apply, in order. A count of 0 or less is none, as
	// for the engine (0x44B173).
	template <class Source, class Take> Fault Read(Source read, Take take)
	{
		std::int32_t count;
		if (read(&count, sizeof count) != sizeof count)
			return kNoCount;
		for (; count > 0; --count)
		{
			Entry entry;
			if (read(&entry, sizeof entry) != sizeof entry)
				return kShort;
			take(entry);
		}
		return kWhole;
	}

	// The engine's two searches for an entry's unit (0x44B1AA..0x44B1FE), made once for every key: the first unit
	// from 1 with the key, then the first row of `units`, from 0, for that unit. -1 for a unit with no row; a key
	// no unit has is not in it. `keyOf(unit)`, `unitOf(row)`.
	template <class KeyOf, class UnitOf> std::unordered_map<std::uint32_t, int> RowsOfKeys(int units, KeyOf keyOf, UnitOf unitOf)
	{
		std::unordered_map<std::uint32_t, int> rowOfKey;
		if (units <= 1)
			return rowOfKey;
		std::vector<int> rowOfUnit(units, -1);
		for (int row = 0; row < units; ++row)
		{
			const std::int32_t unit = unitOf(row);
			if (unit > 0 && unit < units && rowOfUnit[unit] < 0)
				rowOfUnit[unit] = row;
		}
		for (int unit = 1; unit < units; ++unit)
			rowOfKey.emplace(keyOf(unit), rowOfUnit[unit]);    // the first unit with a key keeps it
		return rowOfKey;
	}
}
