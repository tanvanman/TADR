#pragma once

// What a GAF file (pictures: features, effects, cursors, fonts, menus, textures, logos) must hold before
// the engine's loader (0x4B8C60) may turn its offsets into pointers and the game may draw from it. No
// engine or Windows dependency, so that test/gaf_file_test.cpp runs it offline. SpriteGuard.h says where
// it is used.
//
// Every offset counts from the file's first byte.
//   file      +4 number of sequences (short), +0xC their offsets
//   sequence  +0 number of frames (word), +2 not 0: it loops, +8 name[32], +0x28 the frames, 8 bytes each:
//             offset, duration (word)
//   frame     +0 width, +2 height (words), +4 x, +6 y, +8 clear colour, +9 compressed, +0xA number of
//             sub-frames, +0x10 offset of its pixels, or with sub-frames of their offsets
//   row       of compressed pixels: length (word), then codes: odd, skip code / 2 pixels; else bit 1 set,
//             the next byte code / 4 + 1 times; else code / 4 + 1 bytes as they are

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ByteClaims.h"
#include "LeBytes.h"

namespace GafFile
{
	// Nothing the engine reads of a file's frame is after +0x13: most have a dword more, which is anything,
	// but those of the game's own terrain.gaf are 0x14 bytes apart.
	const std::uint32_t kHeader = 0xC, kSequence = 0x28, kEntry = 8, kFrame = 0x14;
	const std::uint32_t kName = 8, kNameBytes = 32;
	const std::uint32_t kBlankPixel = 0x18, kBlank = kBlankPixel + 4;   // a frame of one pixel, that is clear

	// 0x4C7580, which draws the menus' pictures, the textures and the logos, takes corners in signed 16.16, and those
	// of a player's logo are its whole width and height (0x467C34).
	const std::uint32_t kMostAcross = 0x7FFF;
	// It also takes as they are, width times height, the pixels of every texture and logo, compressed or not; so
	// does the sight by circles (0x481CB4). Two real textures are compressed and shorter than that: the file is
	// followed by as many zeros as it takes, no more than this, 256 times what they need. A menu's picture that is
	// not compressed is taken so too, sub-frames or not (0x4A4A68).
	const std::uint32_t kMostZeros = 0x100000;
	// Codes read for each byte of the file. All the frames of a real file read each of its bytes once;
	// without a limit, frames that share their pixels could keep the load busy for hours.
	const std::uint32_t kMostReads = 64;

	using LeBytes::Read16;
	using LeBytes::Read32;
	using LeBytes::Write16;
	using LeBytes::Write32;

	// A frame of one pixel, which is clear: `bytes` of it 0 first, its pixel at `pixel`.
	inline void WriteBlank(std::uint8_t* frame, std::uint32_t bytes, std::uint32_t pixel)
	{
		std::memset(frame, 0, bytes);
		Write16(frame, 1);
		Write16(frame + 2, 1);
		Write32(frame + 0x10, pixel);
	}

	struct Result
	{
		std::uint32_t sequences = 0, frames = 0, names = 0;   // left out or cut short; made blank; ended
		std::uint32_t empty = 0;                              // sequences without a frame, as real files have: given one
		std::uint32_t marked = 0;                             // said to be compressed, for a menu to look at their sub-frames
		std::uint32_t blank = 0;                              // where the mended file wants its blank frame
		std::uint32_t end = 0;                                // the bytes the file must be given, zeros after its own
		bool Mended() const { return sequences || frames || names; }
	};

	class Checker
	{
	public:
		// `raw`: the pixels of its frames are also read uncompressed.
		Checker(std::uint8_t* file, std::uint32_t size, bool raw)
			: m_file(file), m_size(size), m_raw(raw), m_claims(size), m_reads(static_cast<std::uint64_t>(size) * kMostReads)
		{
			m_result.end = size;
			m_result.blank = (size + 3) & ~3u;
		}

		// Mends what cannot be loaded or drawn. Not a byte of a sound file is changed here.
		Result Run()
		{
			Sequences();
			for (const std::uint32_t at : m_sequences)
				for (std::uint32_t frame = Read16(m_file + at); frame-- > 0;)
					Entry(at + kSequence + frame * kEntry, false);
			// The pixels last: none of their codes may be in what the loader writes to.
			for (const std::uint32_t frame : m_frames)
				if (!Pixels(frame))
					Blank(frame);
			if (m_result.frames || m_result.empty)
				m_result.end = (std::max)(m_result.end, m_result.blank + kBlank + m_result.empty * (kSequence + kEntry));
			return m_result;
		}

	private:
		// What the first byte of each is marked.
		enum : std::uint8_t { kSequenceStart = ByteClaims::kTaken + 1, kFrameStart };

		bool Inside(std::uint64_t at, std::uint64_t length) const { return m_claims.Inside(at, length); }
		// The loader adds the file's address to every offset where it is: two things in one place would
		// break each other.
		bool Take(std::uint64_t at, std::uint64_t length, std::uint8_t start = ByteClaims::kTaken)
		{
			return !length || m_claims.Take(at, length, start);
		}

		// Those that cannot be loaded are left out of the table, which ends where the first of them starts.
		void Sequences()
		{
			const std::uint32_t listed = Read16(m_file + 4);
			if (listed > 0x7FFF)                  // the engine takes it for a file without any
				return;
			Take(0, kHeader);
			std::uint32_t kept = 0;
			for (std::uint32_t i = 0; i < listed && Take(kHeader + i * 4, 4); ++i)
			{
				const std::uint32_t at = Read32(m_file + kHeader + i * 4);
				if (!Sequence(at))
					continue;
				if (kept != i)
					Write32(m_file + kHeader + kept * 4, at);
				m_result.empty += !Read16(m_file + at);
				++kept;
			}
			if (kept != listed)
			{
				Write16(m_file + 4, kept);
				m_result.sequences += listed - kept;
			}
		}

		bool Sequence(std::uint32_t at)
		{
			if (at < m_size && m_claims.Mark(at) == kSequenceStart)
				return true;
			if (!Inside(at, kSequence + kEntry))  // without frames, its first duration is read all the same (0x4B8B5B)
				return false;
			const std::uint32_t listed = Read16(m_file + at), list = at + kSequence;
			std::uint32_t frames = listed;
			if (!Inside(list, listed * kEntry))
			{
				// Too many: in a real file the first frame follows the list.
				const std::uint32_t first = Read32(m_file + list);
				frames = ((first > list && first < m_size ? first : m_size) - list) / kEntry;
			}
			// A texture without frames is drawn from whatever follows its name (0x42A28D).
			if ((!frames && m_raw) || !Take(at, kSequence + frames * kEntry, kSequenceStart))
				return false;
			if (frames != listed)
			{
				Write16(m_file + at, frames);
				++m_result.sequences;
			}
			m_sequences.push_back(at);
			std::uint8_t* const name = m_file + at + kName;
			if (!std::memchr(name, 0, kNameBytes))
			{
				name[kNameBytes - 1] = 0;
				++m_result.names;
			}
			return true;
		}

		// What points to a frame points to the blank one when the frame itself cannot be mended.
		void Entry(std::uint32_t entry, bool sub)
		{
			const std::uint32_t at = Read32(m_file + entry);
			if (Frame(at, sub))
				return;
			Write32(m_file + entry, m_result.blank);
			++m_result.frames;
		}

		bool Frame(std::uint32_t at, bool sub)
		{
			// The sub-frames of a sub-frame are never given their addresses (0x4B8CCC): it would be drawn
			// from offsets.
			if (!Inside(at, kFrame) || (sub && m_file[at + 0xA]))
				return false;
			if (m_claims.Mark(at) == kFrameStart)
				return true;
			if (!Take(at, kFrame, kFrameStart))
				return false;

			const std::uint32_t subs = m_file[at + 0xA], table = Read32(m_file + at + 0x10);
			if (!Take(table, subs * 4))
			{
				Blank(at);
				return true;
			}
			m_frames.push_back(at);
			for (std::uint32_t i = 0; i < subs; ++i)
				Entry(table + i * 4, true);
			return true;
		}

		void Blank(std::uint32_t at)
		{
			WriteBlank(m_file + at, kFrame, m_result.blank + kBlankPixel);
			++m_result.frames;
		}

		bool Pixels(std::uint32_t at)
		{
			const std::uint32_t width = Read16(m_file + at), height = Read16(m_file + at + 2);
			const std::uint32_t pixels = Read32(m_file + at + 0x10);
			// One of no size: the menus lay pictures side by side until a place is full (0x4A273B, 0x4A285C,
			// 0x4A2947, 0x4B03E2), for ever; and a texture is drawn from its corner at -1, 64 KB away (0x4CD997).
			if (!width || !height || width > kMostAcross || height > kMostAcross)
				return false;
			const bool compressed = m_file[at + 9] != 0, composite = m_file[at + 0xA] != 0;
			if (!composite && !(compressed ? Rows(pixels, width, height) : Inside(pixels, width * height)))
				return false;
			if (compressed && !m_raw)
				return true;
			// A menu draws its picture from (1, 1), whatever its size (0x4A4A0A).
			const std::uint64_t end = static_cast<std::uint64_t>(pixels) + width * (std::max)(height, 2u) + (width == 1);
			if (end > m_result.end)
			{
				if (end <= static_cast<std::uint64_t>(m_size) + kMostZeros)
					m_result.end = static_cast<std::uint32_t>(end);
				else if (m_raw)
					return false;
				else
				{
					m_file[at + 9] = 1;                // the menu then draws it by its sub-frames, as all else does
					++m_result.marked;
				}
			}
			return true;
		}

		// As the engine reads them (0x4CC51D, 0x4CC3D0, 0x4CC057, 0x4CC1BF): a row is read until it has its
		// pixels, whatever its length, and the next one is where its length says.
		bool Rows(std::uint64_t row, std::uint32_t width, std::uint32_t height)
		{
			for (; height; --height)
			{
				if (!Code(row) || !Code(row + 1))
					return false;
				const std::uint32_t length = Read16(m_file + row);
				std::uint64_t at = row + 2;
				row = at + length;
				for (std::uint32_t x = 0; length && x < width;)
				{
					if (!Code(at))
						return false;
					const std::uint32_t code = m_file[at++];
					const std::uint32_t run = code & 1 ? code >> 1 : (code >> 2) + 1;
					if (!(code & 1))
						at += code & 2 ? 1 : (std::min)(run, width - x);
					if (at > m_size)
						return false;
					x += run;
				}
			}
			return row <= m_size;
		}
		bool Code(std::uint64_t at) { return at < m_size && m_claims.Mark(at) == ByteClaims::kFree && m_reads-- > 0; }

		std::uint8_t* const m_file;
		const std::uint32_t m_size;
		const bool m_raw;
		ByteClaims m_claims;                      // what is at each byte
		std::vector<std::uint32_t> m_sequences, m_frames;
		std::int64_t m_reads;
		Result m_result;
	};

	// After Run(), with the file in a block of `result.end` bytes: the blank frame, when something uses it, and a
	// copy of each sequence without a frame, with that one. The engine takes the first frame of whatever sequence it
	// finds (0x4B7EE0, 0x4B7F30), and divides by the number of them (0x478A2B).
	inline void PutBlank(std::uint8_t* file, const Result& result)
	{
		if (!result.frames && !result.empty)
			return;
		WriteBlank(file + result.blank, kBlank, result.blank + kBlankPixel);
		std::uint32_t to = result.blank + kBlank;
		for (std::uint32_t slot = kHeader, left = result.empty; left; slot += 4)
		{
			const std::uint32_t from = Read32(file + slot);
			if (Read16(file + from))
				continue;
			std::memcpy(file + to, file + from, kSequence);
			Write16(file + to, 1);
			Write32(file + to + kSequence, result.blank);
			Write32(file + to + kSequence + 4, Read32(file + from + kSequence + 4));   // the duration the engine reads (0x4B8B5B)
			Write32(file + slot, to);
			to += kSequence + kEntry;
			--left;
		}
	}

	// The loader's offsets into addresses, each of them once, however many times it is used.
	inline void Relocate(std::uint8_t* file, std::uint32_t end, std::uint32_t address)
	{
		ByteClaims done(end);
		const auto first = [&done](std::uint32_t at) { return done.Take(at, 1); };
		const auto move = [file, address](std::uint32_t at) { Write32(file + at, Read32(file + at) + address); };

		const std::int16_t count = static_cast<std::int16_t>(Read16(file + 4));
		for (std::int32_t i = 0; i < count; ++i)
		{
			const std::uint32_t sequence = Read32(file + kHeader + i * 4);
			move(kHeader + i * 4);
			if (!first(sequence))
				continue;
			const std::uint32_t frames = Read16(file + sequence);
			for (std::uint32_t j = 0; j < frames; ++j)
			{
				const std::uint32_t entry = sequence + kSequence + j * kEntry, frame = Read32(file + entry);
				move(entry);
				if (!first(frame))
					continue;
				const std::uint32_t table = Read32(file + frame + 0x10), subs = file[frame + 0xA];
				move(frame + 0x10);
				for (std::uint32_t k = 0; k < subs; ++k)
				{
					const std::uint32_t sub = Read32(file + table + k * 4);
					move(table + k * 4);
					if (first(sub))
						move(sub + 0x10);
				}
			}
		}
	}

	// A looping cursor is moved on until it has time left (0x4B8C11): for ever when its durations never add
	// up to any. The sum is kept in a short.
	inline bool NeverEnds(const std::uint8_t* sequence)
	{
		const std::uint32_t frames = Read16(sequence);
		std::uint32_t sum = 0;
		bool negative = false, positive = false;
		for (std::uint32_t i = 0; i < frames; ++i)
		{
			const std::int16_t each = static_cast<std::int16_t>(Read16(sequence + kSequence + i * kEntry + 4));
			sum += static_cast<std::uint32_t>(each);
			negative |= each < 0;
			positive |= each > 0;
		}
		return sequence[2] && frames > 1 && !(sum & 0x7FFF) && (negative || !positive);
	}
}
