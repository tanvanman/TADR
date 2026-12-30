#pragma once

// Reads a PCX picture of 256 colours from a file's bytes, never past them or past the picture. No engine
// or Windows dependency, so that test/pcx_file_test.cpp runs it offline. PictureGuard.h says where the
// engine's pictures use it; TADR's own are read with it in pcxread.cpp and PCX.CPP.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "LeBytes.h"

namespace PcxFile
{
	const std::size_t kHeader = 0x80;        // the pixels follow it
	const std::size_t kPalette = 0x300;      // the file's last bytes: red, green and blue of 256 colours

	struct Size { int width, height; };

	// What the engine tests (0x4CAF6C): it ignores the header's bits, planes and bytes a row, and reads
	// every picture as one byte a pixel.
	inline bool Known(const std::uint8_t* file, std::size_t length) { return length >= kHeader && file[0] == 0x0A && file[1] == 5; }

	// From the corners in the header, as the engine takes them (0x4CAF82). Needs kHeader bytes.
	inline Size SizeOf(const std::uint8_t* file)
	{
		const auto at = [file](int offset) { return static_cast<int>(LeBytes::Read16(file + offset)); };
		return Size{ at(8) - at(4) + 1, at(10) - at(6) + 1 };
	}

	// Whether the file can hold a picture of that size at all, were every two bytes the longest run there
	// is, of 63 pixels. No room is taken for one that it cannot.
	inline bool Holds(std::size_t length, Size size)
	{
		// 0x4C7580, which draws a unit's in the battle room, takes corners in signed 16.16. Within that the engine's
		// size, a 32-bit product (imul, 0x4C69F0), cannot wrap.
		return size.width > 0 && size.height > 0 && size.width <= 0x8000 && size.height <= 0x8000 && length > kHeader &&
			static_cast<std::uint64_t>(size.width) * size.height * 2 <= static_cast<std::uint64_t>(length - kHeader) * 63;
	}

	// The size of the picture in a file that has a header and can hold it (Holds); false for one that cannot.
	inline bool Fits(const std::uint8_t* file, std::size_t length, Size& size)
	{
		if (length < kHeader)
			return false;
		size = SizeOf(file);
		return Holds(length, size);
	}

	// Reads the whole picture of a file that Fits, its width times its height in pixels, into `out`: how many
	// the file has, the rest left as it is. `rows`: a run goes no further than its row, as in the engine
	// (0x4CAB7B); TADR's readers let it go on in the next. `end`, when given, is where the pixels end in the file.
	inline std::size_t Pixels(const std::uint8_t* file, std::size_t length, Size size, bool rows, std::uint8_t* out, std::size_t* end = nullptr)
	{
		const std::size_t pixels = static_cast<std::size_t>(size.width) * size.height;
		const std::size_t row = rows ? static_cast<std::size_t>(size.width) : pixels;
		std::size_t at = kHeader, done = 0;
		while (done < pixels && at < length)
		{
			const std::uint8_t value = file[at++];
			if (value < 0xC0)
			{
				out[done++] = value;
				continue;
			}
			if (at == length)
				break;
			const std::size_t left = row - done % row, most = value & 0x3F, run = most < left ? most : left;
			std::memset(out + done, file[at++], run);
			done += run;
		}
		if (end)
			*end = at;
		return done;
	}

	// Null when the file is too short to have one.
	inline const std::uint8_t* Palette(const std::uint8_t* file, std::size_t length)
	{
		return length >= kHeader + kPalette ? file + length - kPalette : nullptr;
	}
}
