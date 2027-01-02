#pragma once

// What TADR adds to a 0x2C unit state message behind the engine's own end, where no reader of another version looks:
// the layout, and nothing of the engine or Windows, so that test/unit_tail_test.cpp can run it anywhere.
// UnitSyncTail.h says what it is for.
//
//   [8] kVersion
//   this tick's changes
//   [1] whether the last tick's changes follow, as they were in the message of the tick before this one
//   the last tick's changes
//   the units put right
//
// Changes are two lists, of the units held up or free again, and of those with a new path. A list is its count, then its
// units by rising slot, each as the gap to the one before. Where a message ends too early, the part it ends in is dropped
// whole, and the parts before it are good: each tick's changes are one part, the units put right another.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "UnitStateMessage.h"

namespace UnitTail
{
	const std::uint32_t kVersion = 1;
	const int kMostSlots = 1 << 13;             // the engine takes no unit limit over 6553

	class Writer
	{
	public:
		void Put(std::uint32_t value, int bits)
		{
			for (int i = 0; i < bits; ++i, ++m_bits)
			{
				if (!(m_bits & 7))
					m_bytes.push_back(0);
				m_bytes.back() |= static_cast<std::uint8_t>((value >> i & 1) << (m_bits & 7));
			}
		}
		std::uint32_t Bits() const { return m_bits; }
		const std::vector<std::uint8_t>& Bytes() const { return m_bytes; }
		void Clear() { m_bytes.clear(); m_bits = 0; }
		// Takes back what was written after the first `bits`.
		void Cut(std::uint32_t bits)
		{
			m_bits = bits;
			m_bytes.resize((bits + 7) / 8);
			if (bits & 7)
				m_bytes.back() &= static_cast<std::uint8_t>((1 << (bits & 7)) - 1);
		}

	private:
		std::vector<std::uint8_t> m_bytes;
		std::uint32_t m_bits = 0;
	};

	using UnitStateMessage::Reader;

	// Numbers from 0 on, short when small: Exp-Golomb of the order k.
	inline void PutNumber(Writer& w, std::uint32_t value, int k)
	{
		value += 1u << k;
		int top = k;
		while (value >> (top + 1))
			++top;
		w.Put((1u << (top - k)) - 1, top - k + 1);
		w.Put(value, top);
	}

	inline std::uint32_t GetNumber(Reader& r, int k)
	{
		int top = k;
		while (top < 24 && r.Ok() && r.Read(1))
			++top;
		return (1u << top | r.Read(top)) - (1u << k);
	}

	struct Path
	{
		int points = 0;                 // 0 to 3
		std::int16_t x[3] = {}, z[3] = {};

		bool operator==(const Path& other) const
		{
			if (points != other.points)
				return false;
			for (int i = 0; i < points; ++i)
				if (x[i] != other.x[i] || z[i] != other.z[i])
					return false;
			return true;
		}
	};

	// A found path's corners lie on the 16 unit grid, or on its half steps for a unit of odd size, and its legs run in one of
	// 8 directions. Its first point is the middle of the cell the unit was in.
	struct Leg
	{
		int way, cells;
	};

	inline int WayX(int way) { static const int x[8] = { 1, 1, 0, -1, -1, -1, 0, 1 }; return x[way]; }
	inline int WayZ(int way) { static const int z[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }; return z[way]; }

	inline bool LegOf(int fromX, int fromZ, int toX, int toZ, Leg& leg)
	{
		const int dx = toX - fromX, dz = toZ - fromZ, most = (std::max)(std::abs(dx), std::abs(dz));
		if (!most || most & 15 || (dx && dz && std::abs(dx) != std::abs(dz)))
			return false;
		leg.cells = most >> 4;
		for (leg.way = 0; leg.way < 8; ++leg.way)
			if (WayX(leg.way) * most == dx && WayZ(leg.way) * most == dz)
				return true;
		return false;
	}

	// 7 low bits of the first point's half cell place it if the reader's copy is within 250 units of the sender's unit.
	const int kStartBits = 7;

	inline int NearestTo(int at, int low, int bits)
	{
		const int half = 1 << (bits - 1), mask = (1 << bits) - 1;
		return at + (((low - at) & mask) ^ half) - half;
	}

	struct NewPath
	{
		int slot;
		Path path;
		bool whole;                     // for the writer: without regard to where the copy is, which may be far off
	};

	// atX, atZ: whole world units, where the sender's unit is, and where the reader's copy is.
	inline void PutPath(Writer& w, const NewPath& unit, int atX, int atZ)
	{
		const Path& path = unit.path;
		Leg first = {}, second = {};
		const int startX = path.x[0] >> 3, startZ = path.z[0] >> 3;
		if (!unit.whole && path.points >= 2 && !(path.x[0] & 7) && !(path.z[0] & 7) &&
			NearestTo(atX >> 3, startX, kStartBits - 1) == startX && NearestTo(atZ >> 3, startZ, kStartBits - 1) == startZ &&
			LegOf(path.x[0], path.z[0], path.x[1], path.z[1], first) &&
			(path.points == 2 || LegOf(path.x[1], path.z[1], path.x[2], path.z[2], second)))
		{
			w.Put(path.points == 3 ? 0 : 1, path.points == 3 ? 1 : 2);
			w.Put(startX, kStartBits);
			w.Put(startZ, kStartBits);
			w.Put(first.way, 3);
			PutNumber(w, first.cells - 1, 2);
			if (path.points == 3)
			{
				w.Put(second.way, 3);
				PutNumber(w, second.cells - 1, 3);
			}
			return;
		}
		w.Put(3, 2);
		w.Put(path.points, 2);
		for (int i = 0; i < path.points; ++i)
		{
			w.Put(static_cast<std::uint16_t>(path.x[i]), 16);
			w.Put(static_cast<std::uint16_t>(path.z[i]), 16);
		}
	}

	inline Path GetPath(Reader& r, int atX, int atZ)
	{
		Path path;
		const bool two = r.Read(1) != 0;
		if (two && r.Read(1))
		{
			path.points = r.Read(2);
			for (int i = 0; i < path.points; ++i)
			{
				path.x[i] = static_cast<std::int16_t>(r.Read(16));
				path.z[i] = static_cast<std::int16_t>(r.Read(16));
			}
			return path;
		}
		path.points = two ? 2 : 3;
		int x = NearestTo(atX >> 3, r.Read(kStartBits), kStartBits) * 8, z = NearestTo(atZ >> 3, r.Read(kStartBits), kStartBits) * 8;
		for (int i = 0; i < path.points; ++i)
		{
			if (i)
			{
				const int way = r.Read(3), cells = GetNumber(r, i == 1 ? 2 : 3) + 1;
				x += WayX(way) * cells * 16;
				z += WayZ(way) * cells * 16;
			}
			path.x[i] = static_cast<std::int16_t>(x);
			path.z[i] = static_cast<std::int16_t>(z);
		}
		return path;
	}

	struct HeldUp
	{
		int slot;
		bool held;                      // refused a taken cell: bit 2 of the mover's flags
	};

	// One tick's.
	struct Changes
	{
		std::vector<HeldUp> heldUp;     // both by rising slot
		std::vector<NewPath> paths;
	};

	// Where a unit is after the tick's step, to the last bit: a copy off by a hair crosses into the next cell a tick
	// too early, and is then held 16 units off.
	struct Right
	{
		int slot;
		bool air;
		std::int32_t x, z;              // 16.16
		std::uint16_t heading;
		std::int32_t speed;
		std::int32_t height;            // these of an aircraft only: a ground unit's follow from the rest
		std::uint16_t pitch, roll;
		std::int32_t velX, velY, velZ;  // 16.16 a tick, less than 128 units
	};

	inline int GapBits(int last, std::size_t count)
	{
		const int gap = (last + 1) / static_cast<int>(count);
		int k = 0;
		while (k < 12 && 3 << k < 2 * gap)
			++k;
		return k;
	}

	const int kMostQuotient = 11;

	inline void PutGap(Writer& w, int gap, int k)
	{
		const int quotient = gap >> k;
		if (quotient > kMostQuotient)
		{
			w.Put((1 << (kMostQuotient + 1)) - 1, kMostQuotient + 1);
			w.Put(gap, 13);
			return;
		}
		w.Put((1 << quotient) - 1, quotient + 1);
		w.Put(gap, k);
	}

	inline int GetGap(Reader& r, int k)
	{
		int quotient = 0;
		while (quotient <= kMostQuotient && r.Ok() && r.Read(1))
			++quotient;
		return quotient > kMostQuotient ? r.Read(13) : quotient << k | r.Read(k);
	}

	template <class Record, class Put>
	void PutList(Writer& w, const std::vector<Record>& records, const Put& put)
	{
		PutNumber(w, static_cast<std::uint32_t>(records.size()), 2);
		if (records.empty())
			return;
		const int k = GapBits(records.back().slot, records.size());
		w.Put(k, 4);
		int next = 0;
		for (const Record& record : records)
		{
			PutGap(w, record.slot - next, k);
			next = record.slot + 1;
			put(record);
		}
	}

	// False, and the list empty, if it is not whole.
	template <class Record, class Get>
	bool GetList(Reader& r, std::vector<Record>& records, const Get& get)
	{
		records.clear();
		const std::uint32_t count = GetNumber(r, 2);
		if (!r.Ok() || count > static_cast<std::uint32_t>(kMostSlots))
			return false;
		const int k = count ? r.Read(4) : 0;
		int next = 0;
		for (std::uint32_t i = 0; i < count; ++i)
		{
			Record record = {};
			record.slot = next + GetGap(r, k);
			get(record);
			if (!r.Ok() || record.slot >= kMostSlots)
			{
				records.clear();
				return false;
			}
			next = record.slot + 1;
			records.push_back(record);
		}
		return true;
	}

	struct Place
	{
		int x, z;                       // whole world units
	};

	// place(slot): where the sender has the unit, or the reader its copy. No record's length goes by it.
	template <class PlaceOf>
	void PutChanges(Writer& w, const Changes& changes, const PlaceOf& place)
	{
		PutList(w, changes.heldUp, [&](const HeldUp& unit) { w.Put(unit.held, 1); });
		PutList(w, changes.paths, [&](const NewPath& unit)
		{
			const Place at = place(unit.slot);
			PutPath(w, unit, at.x, at.z);
		});
	}

	template <class PlaceOf>
	bool GetChanges(Reader& r, Changes& changes, const PlaceOf& place)
	{
		const bool good = GetList(r, changes.heldUp, [&](HeldUp& unit) { unit.held = r.Read(1) != 0; }) &&
			GetList(r, changes.paths, [&](NewPath& unit)
			{
				const Place at = place(unit.slot);
				unit.path = GetPath(r, at.x, at.z);
			});
		if (!good)
			changes = Changes();
		return good;
	}

	inline void PutRights(Writer& w, const std::vector<Right>& rights)
	{
		PutList(w, rights, [&](const Right& unit)
		{
			w.Put(unit.air, 1);
			w.Put(unit.x, 32);
			w.Put(unit.z, 32);
			w.Put(unit.heading, 16);
			w.Put(unit.speed, 32);
			if (unit.air)
			{
				w.Put(unit.height, 32);
				w.Put(unit.pitch, 16);
				w.Put(unit.roll, 16);
				w.Put(unit.velX, 24);
				w.Put(unit.velY, 24);
				w.Put(unit.velZ, 24);
			}
		});
	}

	inline bool GetRights(Reader& r, std::vector<Right>& rights)
	{
		return GetList(r, rights, [&](Right& unit)
		{
			unit.air = r.Read(1) != 0;
			unit.x = r.Read(32);
			unit.z = r.Read(32);
			unit.heading = static_cast<std::uint16_t>(r.Read(16));
			unit.speed = r.Read(32);
			if (unit.air)
			{
				unit.height = r.Read(32);
				unit.pitch = static_cast<std::uint16_t>(r.Read(16));
				unit.roll = static_cast<std::uint16_t>(r.Read(16));
				unit.velX = NearestTo(0, r.Read(24), 24);
				unit.velY = NearestTo(0, r.Read(24), 24);
				unit.velZ = NearestTo(0, r.Read(24), 24);
			}
		});
	}

	// The most a unit put right takes, with its gap.
	const std::uint32_t kGroundRightBits = 1 + 2 * 32 + 16 + 32 + kMostQuotient + 1 + 13;
	const std::uint32_t kAirRightBits = kGroundRightBits + 32 + 2 * 16 + 3 * 24;

	// All but the units put right. `before` is left out if it is null, or would take the tail over mostBits.
	template <class PlaceOf>
	void PutBoth(Writer& w, const Changes& now, const Changes* before, const PlaceOf& place, std::uint32_t mostBits)
	{
		w.Put(kVersion, 8);
		PutChanges(w, now, place);
		const std::uint32_t nowEnds = w.Bits();
		if (before)
		{
			w.Put(1, 1);
			PutChanges(w, *before, place);
			if (w.Bits() <= mostBits)
				return;
			w.Cut(nowEnds);
		}
		w.Put(0, 1);
	}

	// Which ticks of a sender the copies have stepped, from his first message with a tail on.
	class Heard
	{
	public:
		enum
		{
			kMostMissed = 30,               // ticks made up for before one message. LagSwitchGuard stops a game that hears nothing for 15
			kLongestLate = 900,             // ticks: further back than any message comes late, one says something wrong
		};

		// Whether he sends tails.
		bool Any() const { return m_last >= 0; }

		// His next message, by its tick, before anything of it is taken in. False if a later one came before it, or it came
		// twice: the steps are made, and its changes would undo later ones. Else `missed` is how many steps to make up before its own.
		bool Next(int tick, int& missed)
		{
			missed = 0;
			if (!Any() || tick < 0)
				return true;
			const long long on = static_cast<long long>(tick) - m_last;         // both are his word
			if (on <= 0 && on >= -kLongestLate)
				return false;
			if (on > 1)
				missed = on - 1 < kMostMissed ? static_cast<int>(on - 1) : kMostMissed;
			m_last = tick;
			return true;
		}

		// One with a tail.
		void WithTail(int tick)
		{
			if (!Any())
				m_last = tick;
		}

	private:
		int m_last = -1;
	};

	struct Tail
	{
		Changes now;
		Changes before;                 // empty too if they were not said again
		std::vector<Right> rights;
	};

	// Of a message's end. False if it is not one of ours. What is not whole is left empty: `now` alone is good if the rest
	// was cut off.
	template <class PlaceOf>
	bool Get(const std::uint8_t* data, std::uint32_t bytes, const PlaceOf& place, Tail& tail)
	{
		Reader r(data, bytes * 8, 0);
		tail = Tail();
		if (r.Read(8) != kVersion || !GetChanges(r, tail.now, place))
			return false;
		if (!r.Read(1) || GetChanges(r, tail.before, place))
			GetRights(r, tail.rights);
		return true;
	}
}
