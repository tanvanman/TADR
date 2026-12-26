#pragma once

// The game's palettes and colour tables, as read from palettes\: no header, only the bytes the engine copies
// whole from what it read, with no look at how much that was. Every byte of each is a colour (a palette's red,
// green, blue and a fourth one) or a colour's index, so any value is one the engine draws with.
//
// Engine-free, for the offline test (test/palette_file_test.cpp).

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace PaletteFile
{
	const std::size_t kPalette = 0x400;      // PALETTE.PAL, GUIPAL.PAL: 256 colours of 4 bytes (0x42A420, 0x4AC7F1)
	const std::size_t kAlpha = 0x10000;      // PALETTE.ALP: a colour for each pair of colours (0x4BAAF4)
	const std::size_t kShade = 0x2000;       // PALETTE.SHD: 32 shades of each colour (0x4BAB24)
	const std::size_t kLight = 0x2000;       // PALETTE.LHT: 32 lights of each colour (0x4BAB54)

	// Puts the first `fileSize` bytes of `file`, no more than `size`, over `table`, which holds what the game uses
	// without the file. True when the file has all `size` bytes: `table` is then its first `size` bytes, which is
	// what the engine takes from it, and a longer file's other bytes are left as the engine leaves them.
	inline bool Overlay(const std::uint8_t* file, std::size_t fileSize, std::uint8_t* table, std::size_t size)
	{
		const std::size_t taken = fileSize < size ? fileSize : size;
		if (taken)
			std::memcpy(table, file, taken);
		return fileSize >= size;
	}
}
