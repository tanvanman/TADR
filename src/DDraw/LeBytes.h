#pragma once

// Little-endian numbers in a file's bytes, at any place: the readers of the game's binary files share them.
// No engine or Windows dependency, so that the offline tests (test/*_file_test.cpp) use them too.

#include <cstdint>
#include <cstring>

namespace LeBytes
{
	inline std::uint32_t Read16(const std::uint8_t* at) { return at[0] | (at[1] << 8); }
	inline std::uint32_t Read32(const std::uint8_t* at)
	{
		std::uint32_t v;
		std::memcpy(&v, at, 4);
		return v;
	}
	inline void Write16(std::uint8_t* at, std::uint32_t v)
	{
		at[0] = static_cast<std::uint8_t>(v);
		at[1] = static_cast<std::uint8_t>(v >> 8);
	}
	inline void Write32(std::uint8_t* at, std::uint32_t v) { std::memcpy(at, &v, 4); }
}
