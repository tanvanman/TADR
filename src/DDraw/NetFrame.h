#pragma once

// What the engine has to know about received network data before it uses it: whether a frame's
// contents fit the block they are unpacked into, whether a message is as long as its handler reads,
// and how much of a game's name its row in the list of games holds.
//
// Pure: no engine, no Windows. NetTransportGuard.cpp puts it in the exe; test/net_frame_test.cpp
// tests it offline.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace NetFrame
{
	// ---- Frames (the decoder at 0x44F9C0) ----

	const std::uint8_t kRawFrame = 3;
	const std::uint8_t kPackedFrame = 4;

	// The block both kinds are unpacked into: the engine allocates it once, at 0x44F721.
	const std::size_t kUnpackedSize = 0x6D60;

	// The window the packer refers back into. With a dictionary loaded it starts as the first 0x1000
	// bytes of that, otherwise as zeros.
	const std::size_t kWindowSize = 0x1000;

	const int kBadFrame = -1;

	// The engine's unpacker (0x4D1554-0x4D1605) with an end to both buffers. A byte of flags, then
	// eight items: a clear bit is a literal byte, a set one a 16-bit reference, 12 bits of position and
	// 4 of length - 2. Position 0 ends the data; every packer writes it (the engine's at 0x4D1387, the
	// recorder's and the replayer's TPacket.Compress). Returns the unpacked length, or kBadFrame when
	// the data ends before that mark or does not fit.
	inline int Unpack(std::uint8_t* to, std::size_t capacity, const std::uint8_t* from, std::size_t length,
		const std::uint8_t* dictionary)
	{
		std::uint8_t window[kWindowSize];
		if (dictionary)
			std::memcpy(window, dictionary, sizeof(window));
		else
			std::memset(window, 0, sizeof(window));

		std::size_t in = 0, out = 0, at = 1;
		for (;;)
		{
			if (in >= length)
				return kBadFrame;
			const unsigned flags = from[in++];
			for (int item = 0; item < 8; ++item)
			{
				if (!(flags >> item & 1))
				{
					if (in >= length || out >= capacity)
						return kBadFrame;
					to[out++] = window[at] = from[in++];
					at = (at + 1) % kWindowSize;
					continue;
				}

				if (length - in < 2)
					return kBadFrame;
				const unsigned reference = from[in] | from[in + 1] << 8;
				in += 2;
				const unsigned position = reference >> 4;
				if (position == 0)
					return static_cast<int>(out);
				const unsigned count = (reference & 0xF) + 2;
				if (capacity - out < count)
					return kBadFrame;
				for (unsigned i = 0; i < count; ++i)
				{
					to[out++] = window[at] = window[(position + i) % kWindowSize];
					at = (at + 1) % kWindowSize;
				}
			}
		}
	}

	// A frame's contents, after its 3-byte header, into the engine's block. Returns their length.
	inline int Decode(std::uint8_t kind, std::uint8_t* to, std::size_t capacity, const std::uint8_t* from,
		std::size_t length, const std::uint8_t* dictionary)
	{
		if (kind == kPackedFrame)
			return Unpack(to, capacity, from, length, dictionary);
		if (length > capacity)
			return kBadFrame;
		std::memcpy(to, from, length);
		return static_cast<int>(length);
	}

	// ---- Messages (the dispatcher at 0x453D40) ----

	const std::uint8_t kUnitUpdate = 0x2C;

	// A unit update carries its own 16-bit length. Its handler (0x48B920) reads the code, the length
	// and the 32-bit game time, then a 16-bit unit index or the 0xFFFF that ends the list.
	const std::size_t kUnitUpdateMin = 1 + 2 + 4 + 2;

	// A player's message. `lengths` is the engine's table (0x512AD8), a dword for each code up to
	// kUnitUpdate; the engine uses the low word. No code above that has a handler.
	inline bool PlayerMessageLongEnough(const std::uint8_t* message, std::size_t length, const std::uint32_t* lengths)
	{
		if (length < 1)
			return false;
		if (message[0] == kUnitUpdate)
			return length >= kUnitUpdateMin && length >= (message[1] | static_cast<std::size_t>(message[2]) << 8);
		return message[0] > kUnitUpdate || length >= (lengths[message[0]] & 0xFFFF);
	}

	// DirectPlay's own messages, by what their cases read (0x453F20, 0x45413F, 0x454425, 0x45469E,
	// 0x454685). These are DPMSG_* of dplay.h.
	enum : std::uint32_t
	{
		kCreatePlayer = 0x003,
		kDestroyPlayer = 0x005,
		kSetPlayerData = 0x102,
		kSetPlayerName = 0x103,
		kSetSessionDesc = 0x104,
	};
	const std::uint32_t kPlayer = 1;              // DPMSG_*.dwPlayerType: a player, not a group
	const std::size_t kPlayerInfoSize = 0xB9;     // copied whole at 0x454552

	inline std::uint32_t Get32(const std::uint8_t* p)
	{
		std::uint32_t v;
		std::memcpy(&v, p, sizeof(v));
		return v;
	}

	inline bool SystemMessageLongEnough(const std::uint8_t* message, std::size_t length)
	{
		if (length < 4)
			return false;
		switch (Get32(message))
		{
		case kCreatePlayer:
			return length >= 0x18;                    // to dwDataSize (0x454315)
		case kDestroyPlayer:
			return length >= 0x0C;                    // to dpId
		case kSetPlayerData:
			// lpData and dwDataSize at 0x0C and 0x10. The handler ignores a group's.
			return length >= 0x14 && (Get32(message + 4) != kPlayer ||
				(Get32(message + 0x0C) != 0 && Get32(message + 0x10) >= kPlayerInfoSize));
		case kSetPlayerName:
			return length >= 0x1C;                    // to dpnName.lpszLongNameA
		case kSetSessionDesc:
			return length >= 4 + 0x50;                // a DPSESSIONDESC2
		default:
			return true;                              // no handler
		}
	}

	// ---- The list of games (the callback at 0x4C9C50) ----

	const std::size_t kGameNameSize = 0x20;

	// A game's name into its row, cut to what the row holds. The list shows 16 characters of it as the
	// game's name and the next 15 as its map (0x44162A-0x4416B5), so a cut name shows the same.
	inline void StoreGameName(char (&row)[kGameNameSize], const char* name)
	{
		std::size_t length = 0;
		if (name)
			while (length < kGameNameSize - 1 && name[length])
				++length;
		std::memcpy(row, name ? name : "", length);
		row[length] = 0;
	}
}
