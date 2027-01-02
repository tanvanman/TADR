#pragma once

// The layout of the 0x2C unit state message, and the checks UnitStateGuard makes on it. No engine
// and no Windows types, so test/unit_state_message_test.cpp can run it anywhere.
//
// The message is a bit stream, least significant bit first (reader 0x415DC0):
//
//   [8] 0x2C   [16] size in bytes, all of it   [32] the sender's GameTime
//   dirty list, repeated until the delta is 0xFFFF:
//     [16] slot, counted from the sender's first   [typeBits] unit type   the move payload
//   [1] a round-robin entry follows (the engine's sender always sets it)
//   round-robin entry, for slot GameTime % units per player (0x48B3F0):
//     [typeBits] unit type; 0 = the slot is empty, and nothing follows
//     [16] health   [8] build state   [8] state mask   [2] move layer   [1] carried
//     carried:     [15] the carrier's index   [8] attach point
//     not carried: [32]x3 position   [16]x3 turn   and, for a type that moves, [32] speed
//
// The move payload depends only on the type, by its movement class:
//   ground (0x44F5C0): [1] blocked   [2] n   n * [16]x2 waypoints
//   air    (0x490A10): [2] kind   the kind's part   [2] layer
//     kind 1 (0x44E080): [8] flags; bit 0: [16] piece, [16] unit; bits 4, 3, 6: [16] each; bit 5: [32]x3
//     kind 2 (0x44E9C0): [1] flag   [32]x6   and, with the flag, [16]
//
// So an entry can be stepped over only when its type is known to be good. After a bad type the start
// of the next entry is unknown, and the rest of the message has to be given up.

#include <cstdint>

namespace UnitStateMessage
{
	const std::uint32_t kHeaderBits = 8 + 16 + 32;
	const std::uint32_t kDeltaBits = 16;

	class Reader
	{
	public:
		Reader(const std::uint8_t* data, std::uint32_t limitBits, std::uint32_t pos)
			: m_data(data), m_limit(limitBits), m_pos(pos), m_ok(pos <= limitBits) {}

		bool Ok() const { return m_ok; }
		std::uint32_t Pos() const { return m_pos; }
		bool Has(std::uint32_t bits) const { return m_ok && bits <= m_limit - m_pos; }

		void Skip(std::uint32_t bits)
		{
			if (Has(bits))
				m_pos += bits;
			else
				m_ok = false;
		}

		// 0 once anything did not fit; the caller tests Ok().
		std::uint32_t Read(std::uint32_t bits)
		{
			const std::uint32_t at = m_pos;
			Skip(bits);
			if (!m_ok)
				return 0;
			std::uint32_t value = 0;
			for (std::uint32_t got = 0; got < bits;)
			{
				const std::uint32_t bit = (at + got) & 7;
				const std::uint32_t take = bits - got < 8 - bit ? bits - got : 8 - bit;
				value |= ((m_data[(at + got) >> 3] >> bit) & ((1u << take) - 1)) << got;
				got += take;
			}
			return value;
		}

	private:
		const std::uint8_t* m_data;
		std::uint32_t m_limit;
		std::uint32_t m_pos;
		bool m_ok;
	};

	// What the engine may read of a message: its own size field, and never past the receive buffer.
	// The engine's reader loads whole dwords and can touch the one after the last bit; the 8 bytes
	// taken off the buffer keep that inside it too. The buffer holds 0x2000 bytes and grows only for a
	// longer message, which none that a game sends is.
	inline std::uint32_t LimitBits(std::uint32_t sizeField, std::uint32_t bufferSize)
	{
		const std::uint32_t room = bufferSize > 8 ? bufferSize - 8 : 0;
		return (sizeField < room ? sizeField : room) * 8;
	}

	inline void SkipMovePayload(Reader& r, bool air)
	{
		if (!air)
		{
			r.Skip(1);
			r.Skip(r.Read(2) * 32);
			return;
		}
		const std::uint32_t kind = r.Read(2);
		if (kind == 1)
		{
			const std::uint32_t flags = r.Read(8);
			r.Skip((flags & 0x01 ? 32 : 0) + (flags & 0x10 ? 16 : 0) + (flags & 0x08 ? 16 : 0) +
				(flags & 0x40 ? 16 : 0) + (flags & 0x20 ? 96 : 0));
		}
		else if (kind == 2)
		{
			const std::uint32_t heading = r.Read(1);
			r.Skip(6 * 32 + (heading ? 16 : 0));
		}
		r.Skip(2);
	}

	struct TypeInfo
	{
		bool valid;   // 1 .. count-1
		bool moves;   // the engine gives such a unit a mover (0x4862CF)
		bool air;     // which payload the mover reads (0x43DC5F)
	};

	enum Verdict
	{
		Good,
		Truncated,    // does not fit the message
		BadType,      // not a unit type, or one that never moves in the dirty list
		BadCarrier,   // past the unit array, without that piece, or cargo that has no mover to carry
	};

	// The dirty entry after its delta. On Good, payloadBits is the size of its move payload; the delta
	// that follows it is known to fit as well.
	template <class LookUp>
	Verdict CheckDirtyEntry(Reader r, std::uint32_t typeBits, const LookUp& lookUp,
		std::uint32_t& type, std::uint32_t& payloadBits)
	{
		type = r.Read(typeBits);
		if (!r.Ok())
			return Truncated;
		const TypeInfo info = lookUp(type);
		if (!info.valid || !info.moves)
			return BadType;
		const std::uint32_t start = r.Pos();
		SkipMovePayload(r, info.air);
		payloadBits = r.Pos() - start;
		return r.Has(kDeltaBits) ? Good : Truncated;
	}

	// From the flag bit to the end. present is false when no round-robin entry follows, which is good:
	// a sender may end the message there. hasPiece(carrier, piece): the attach point is a signed byte, a
	// piece of the carrier's model, read every tick (0x43E19E), or the -1 of a unit carried out of sight.
	template <class LookUp, class HasMover, class HasPiece>
	Verdict CheckRoundRobin(Reader& r, std::uint32_t typeBits, std::uint32_t lastUnitIndex,
		const LookUp& lookUp, const HasMover& hasMover, const HasPiece& hasPiece, bool& present)
	{
		present = r.Read(1) != 0;
		if (!present)
			return Good;
		const std::uint32_t type = r.Read(typeBits);
		if (!r.Ok())
			return Truncated;
		if (type == 0)
			return Good;
		const TypeInfo info = lookUp(type);
		if (!info.valid)
			return BadType;
		r.Skip(16 + 8 + 8 + 2);
		if (r.Read(1))
		{
			const std::uint32_t carrier = r.Read(15);
			const std::int8_t piece = static_cast<std::int8_t>(r.Read(8));
			if (r.Ok() && (carrier > lastUnitIndex || !hasMover(type, info) || (carrier != 0 && !hasPiece(carrier, piece))))
				return BadCarrier;
		}
		else
			r.Skip(3 * 32 + 3 * 16 + (info.moves ? 32 : 0));
		return r.Ok() ? Good : Truncated;
	}

	// The first bit behind a message, or 0 where that can't be told: it is cut off, or has a type that isn't one.
	template <class LookUp>
	std::uint32_t End(const std::uint8_t* message, std::uint32_t bytes, std::uint32_t typeBits, const LookUp& lookUp)
	{
		Reader r(message, bytes * 8, kHeaderBits);
		while (r.Read(kDeltaBits) != 0xFFFF)
		{
			std::uint32_t type, payloadBits;
			if (CheckDirtyEntry(r, typeBits, lookUp, type, payloadBits) != Good)
				return 0;
			r.Skip(typeBits + payloadBits);
		}
		const auto any = [](std::uint32_t, const TypeInfo&) { return true; };
		const auto anyPiece = [](std::uint32_t, int) { return true; };
		bool present;
		return CheckRoundRobin(r, typeBits, ~0u, lookUp, any, anyPiece, present) == Good && r.Ok() ? r.Pos() : 0;
	}

	// The index of the unit a pointer names, or 0: not the start of a slot, or outside the array. Slot
	// 0 is the engine's "no unit".
	inline std::uint32_t UnitIndex(std::uint32_t pointer, std::uint32_t begin, std::uint32_t last, std::uint32_t unitSize)
	{
		if (pointer < begin || pointer > last || (pointer - begin) % unitSize != 0)
			return 0;
		return (pointer - begin) / unitSize;
	}

	// A player's block, first to last slot: whole slots of the array, and the slot this message's
	// round-robin entry is for lies in it.
	inline bool BlockIsGood(std::uint32_t first, std::uint32_t last, std::uint32_t begin, std::uint32_t arrayLast,
		std::uint32_t unitSize, std::int32_t gameTime, std::uint32_t unitsPerPlayer)
	{
		const std::uint32_t firstIndex = UnitIndex(first, begin, arrayLast, unitSize);
		const std::uint32_t lastIndex = UnitIndex(last, begin, arrayLast, unitSize);
		return firstIndex != 0 && firstIndex <= lastIndex && gameTime >= 0 && unitsPerPlayer != 0 &&
			static_cast<std::uint32_t>(gameTime) % unitsPerPlayer <= lastIndex - firstIndex;
	}
}
