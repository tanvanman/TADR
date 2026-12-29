#pragma once

// Mends and draws a font of the engine's (.FNT) from a file's bytes. No engine or Windows dependency, so
// that test/fnt_file_test.cpp runs it offline. FontGuard.h says where the engine's fonts use it.
//
// A font: its height in rows, a byte not used, a signed byte of how far above its line it is drawn, and
// the first letter it has. Then for each letter from that one to the 255th the offset of its glyph from
// the start of the font, or 0 for none. A glyph: its width, then its rows of pixels, one bit each, the
// first the highest, running on from one row into the next. A letter before the first, or with no
// glyph, is drawn as nothing and takes no room.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "LeBytes.h"

namespace FntFile
{
	const std::size_t kHeader = 4;

	// Where the table of glyphs ends, for a font whose first letter is `first`.
	inline std::size_t TableEnd(std::uint8_t first) { return kHeader + 2 * (256 - first); }

	// The bytes of the pixels of a glyph.
	inline std::size_t Bits(int height, int width) { return (static_cast<std::size_t>(height) * width + 7) / 8; }

	// The offsets are words: nothing is drawn from past the largest glyph at the last of them.
	const std::size_t kMost = 0xFFFF + 1 + Bits(255, 255);

	// A text ends at a 0, whose glyph is never read. The engine ends it at a line feed too, but not TADR's EconomyPanels.
	inline bool Drawn(int letter) { return letter != 0; }

	// Where the glyph of the letter `index` past the first is.
	inline unsigned Offset(const std::uint8_t* font, int index) { return LeBytes::Read16(font + kHeader + 2 * index); }

	// What a font was mended of.
	enum Fault : unsigned
	{
		kShort = 1,       // too short for its header: no letter is drawn
		kTable = 2,       // its table is cut short: the letters past the end have no glyph
		kFlat = 4,        // its height is 0, with which the engine draws a glyph for ever (0x4CCFF2): 1 row, blank
		kOutside = 8,     // a glyph is past its end: the letter has none
		kNarrow = 16,     // a glyph's width is 0, which the engine draws 256 wide (0x4CCFE9): it has none
		kCut = 32,        // a glyph's pixels run past its end: the rest of them are blank
	};

	// Gives what is wrong with the font of `length` bytes and, when anything is, the font mended in `out`:
	// one the engine can draw every letter of, reading nothing past its end. Whatever can still be drawn
	// is where it was; a font with nothing wrong is left as it is.
	inline unsigned Mend(const std::uint8_t* file, std::size_t length, std::vector<std::uint8_t>& out)
	{
		out.clear();
		length = (std::min)(length, kMost);
		if (length < kHeader)
		{
			out.assign(TableEnd(0), 0);
			out[0] = length > 0 && file[0] ? file[0] : 1;
			return kShort;
		}
		const int height = file[0];
		const std::uint8_t first = file[3];
		const int letters = 256 - first;
		const std::size_t table = TableEnd(first);
		unsigned faults = length < table ? static_cast<unsigned>(kTable) : 0u;
		const auto offset = [&](int index) -> unsigned
		{
			return kHeader + 2 * index + 2 <= length ? Offset(file, index) : 0;
		};

		if (height == 0)
		{
			// No glyph has a pixel. Each letter keeps its width, with a blank glyph of 1 row. A font with no
			// glyph keeps its height.
			out.assign(file, file + kHeader);
			out.resize(table, 0);
			for (int i = 0; i < letters; ++i)
			{
				const unsigned at = Drawn(first + i) ? offset(i) : 0;
				if (!at)
					continue;
				if (at >= length || file[at] == 0)
				{
					faults |= at >= length ? kOutside : kNarrow;
					continue;
				}
				LeBytes::Write16(&out[kHeader + 2 * i], static_cast<unsigned>(out.size()));
				out.push_back(file[at]);
				out.resize(out.size() + Bits(1, file[at]), 0);
			}
			if (out.size() > table)
			{
				faults |= kFlat;
				out[0] = 1;
			}
			if (!faults)
				out.clear();
			return faults;
		}

		// Mended where it is: what is past its end reads as 0, and as no glyph in the table.
		std::size_t end = length > table ? length : table;
		out.assign(file, file + length);
		out.resize(end, 0);
		if (length < table && length % 2)                    // half an offset is none
			out[length - 1] = 0;
		for (int i = 0; i < letters; ++i)
		{
			const unsigned at = Drawn(first + i) ? offset(i) : 0;
			if (!at)
				continue;
			if (at >= length || file[at] == 0)
			{
				faults |= at >= length ? kOutside : kNarrow;
				LeBytes::Write16(&out[kHeader + 2 * i], 0);
				continue;
			}
			const std::size_t last = at + 1 + Bits(height, file[at]);
			if (last > length)
			{
				faults |= kCut;
				end = last > end ? last : end;
			}
		}
		if (!faults)
		{
			out.clear();
			return 0;
		}
		out.resize(end, 0);
		// A glyph may begin in the table, with a width now 0.
		for (bool again = true; again;)
		{
			again = false;
			for (int i = 0; i < letters; ++i)
			{
				const unsigned at = Drawn(first + i) ? Offset(out.data(), i) : 0;
				if (at && out[at] == 0)
				{
					faults |= kNarrow;
					LeBytes::Write16(&out[kHeader + 2 * i], 0);
					again = true;
				}
			}
		}
		return faults;
	}

	// Draws `text` as the engine does (0x4CCF60), from `x` and the line `y` on a surface of `pitch` bytes a
	// row, up to its end or a line feed, but no row outside [top, bottom). The engine tests that the
	// text's rows from its line on are on the surface (0x4C1697, 0x4C1709), but draws them from as far
	// above as the font says, which may be well off it. A glyph of width or height 0 is not drawn.
	inline void Draw(std::uint8_t* surface, int pitch, const std::uint8_t* font, const std::uint8_t* text, int x, int y,
		std::uint8_t fore, std::uint8_t back, std::uint8_t clear, int top, int bottom)
	{
		const int height = font[0];
		const std::uint8_t first = font[3];
		const int start = y - static_cast<std::int8_t>(font[2]);
		for (; *text && *text != '\n'; ++text)
		{
			if (*text < first)
				continue;
			const unsigned at = Offset(font, *text - first);
			if (!at)
				continue;
			const int width = font[at];
			if (!width || !height)
				continue;
			const std::uint8_t* bits = font + at + 1;
			for (int row = 0, bit = 0; row < height; ++row, bit += width)
			{
				const int line = start + row;
				if (line < top || line >= bottom)
					continue;
				std::uint8_t* const to = surface + static_cast<std::ptrdiff_t>(line) * pitch + x;
				for (int column = 0; column < width; ++column)
				{
					const int n = bit + column;
					const std::uint8_t colour = (bits[n >> 3] & (0x80 >> (n & 7))) ? fore : back;
					if (colour != clear)
						to[column] = colour;
				}
			}
			x += width;
		}
	}
}
