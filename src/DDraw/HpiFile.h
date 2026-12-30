#pragma once

// What an archive (HPI, UFO, CCX, GP3) must hold before the engine may look files up in it and read them.
// No engine or Windows dependency, so that test/hpi_file_test.cpp runs it offline. ArchiveGuard.h says
// where it is used.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ByteClaims.h"
#include "LeBytes.h"

namespace HpiFile
{
	// The header: "HAPI", the version, the directory's size from the file's first byte, the key, the root folder.
	const std::uint32_t kHeader = 0x14, kOffSize = 0x08, kOffKey = 0x0C, kOffRoot = 0x10;
	// The directory, every offset from the file's first byte. A folder: how many entries, where they are.
	// An entry: its name, its folder or its file, 1 for a folder. A file: where its data is, how long it is
	// unpacked, whether it is packed.
	const std::uint32_t kFolder = 8, kEntry = 9, kFile = 9;
	// A packed file is pieces of 0x10000 bytes: a table of their packed sizes, then the pieces, each with a
	// header: "SQSH", a version, the method, whether it is scrambled, the packed size, the size, the sum.
	const std::uint32_t kPiece = 0x10000, kPieceHeader = 0x13;
	// A path has 0x100 bytes everywhere in the engine, so no file is reached through more folders than that.
	// The engine itself goes down them all, by recursion (0x4BE3B0).
	const std::uint32_t kPath = 0x100, kDepth = kPath;

	using LeBytes::Read32;
	using LeBytes::Write32;
	inline std::uint32_t Pieces(std::uint32_t size) { return (size + (kPiece - 1)) / kPiece; }

	// What the header's key is when the archive is read (0x4BDF29): 0 is an archive that is not scrambled.
	inline std::uint8_t Key(std::uint8_t stored)
	{
		return stored ? static_cast<std::uint8_t>(~(stored << 2 | stored >> 6)) : 0;
	}

	// `at`: the bytes' place in the archive (0x4BDF6F, 0x4BB4AA, 0x4BB940, 0x4BBB67).
	inline void Unscramble(std::uint8_t* bytes, std::uint32_t count, std::uint8_t key, std::uint32_t at)
	{
		if (key)
			for (std::uint32_t i = 0; i < count; ++i)
				bytes[i] = static_cast<std::uint8_t>((at + i) ^ key ^ ~bytes[i]);
	}

	// The directory made ready for the engine, which follows it without a test: as 0x4BDF85 and 0x4BE010 do,
	// each offset becomes a pointer, `base` being where the block will be read. An entry the engine cannot
	// use is left out, and counted in `dropped`: a name, a folder or a file outside the directory, a folder
	// met before (the engine would add `base` to its entries twice), a file whose data is not all in
	// the archive. False when the root itself is not whole.
	// `block`: `size` bytes, unscrambled, then one that is 0, which ends the last name whatever it is.
	class Directory
	{
	public:
		Directory(std::uint8_t* block, std::uint32_t size, std::uint32_t base, std::uint32_t archive)
			: m_block(block), m_size(size), m_base(base), m_archive(archive), m_claims(size) {}

		bool Ready()
		{
			if (!m_claims.Take(0, kHeader) || !Folder(Read32(m_block + kOffRoot)))
				return false;
			Write32(m_block + kOffRoot, Read32(m_block + kOffRoot) + m_base);
			// Not by recursion: a chain of folders is as long as the directory allows.
			for (std::size_t i = 0; i < m_folders.size(); ++i)
			{
				const std::uint32_t depth = m_folders[i].second;
				Keep(m_folders[i].first, [&](std::uint8_t* entry)
				{
					const std::uint32_t name = Read32(entry), data = Read32(entry + 4);
					if (name >= m_size)
						return false;
					if (entry[8] & 1)
					{
						if (depth + 1 >= kDepth || !Folder(data))
							return false;
						m_folders.back().second = depth + 1;
					}
					else if (!m_claims.Inside(data, kFile))
						return false;
					Write32(entry, name + m_base);
					Write32(entry + 4, data + m_base);
					return true;
				});
			}
			// Only now is it known what the engine changes as it runs: the folders and their entries.
			for (const auto& folder : m_folders)
			{
				std::map<std::string, int> last;       // of the folders of each name
				Keep(folder.first, [&](const std::uint8_t* entry) { if (entry[8] & 1) ++last[Name(entry)]; return true; });
				Keep(folder.first, [&](const std::uint8_t* entry)
				{
					if (entry[8] & 1)
						return --last[Name(entry)] == 0 && Searchable(Read32(entry) - m_base);
					return Readable(Read32(entry + 4) - m_base);
				});
			}
			return true;
		}

		std::uint32_t dropped = 0;

	private:
		bool Folder(std::uint32_t at)
		{
			if (!m_claims.Take(at, kFolder))
				return false;
			const std::int32_t count = static_cast<std::int32_t>(Read32(m_block + at));
			const std::uint32_t first = Read32(m_block + at + 4);
			if (count > 0 && (static_cast<std::uint32_t>(count) > m_size / kEntry || !m_claims.Take(first, count * kEntry)))
				return false;
			// Fewer than none is none, but the engine tests the count only once it has taken 1 from it (0x4BE34F, 0x4BE3B5,
			// 0x4BB533): the lowest there is would become the highest.
			if (count < 0)
				Write32(m_block + at, 0);
			Write32(m_block + at + 4, first + m_base);
			m_folders.emplace_back(at, 0);
			return true;
		}

		// The entries of a folder that `good` finds so, in their order: the last of one name is the one found.
		template <class Good> void Keep(std::uint32_t folder, Good good)
		{
			const std::int32_t count = static_cast<std::int32_t>(Read32(m_block + folder));
			if (count <= 0)
				return;
			std::uint8_t* const entries = m_block + (Read32(m_block + folder + 4) - m_base);
			std::int32_t kept = 0;
			for (std::int32_t i = 0; i < count; ++i)
			{
				std::uint8_t entry[kEntry];
				std::memcpy(entry, entries + i * kEntry, kEntry);
				if (good(entry))
					std::memcpy(entries + kept++ * kEntry, entry, kEntry);
			}
			Write32(m_block + folder, kept);
			dropped += count - kept;
		}

		bool Readable(std::uint32_t at) const
		{
			if (!m_claims.Free(at, kFile))
				return false;
			const std::int32_t data = static_cast<std::int32_t>(Read32(m_block + at));
			const std::int32_t size = static_cast<std::int32_t>(Read32(m_block + at + 4));
			if (size == 0)
				return true;
			const std::uint32_t stored = m_block[at + 8] ? Pieces(size) * 4 : size;
			return data >= 0 && size > 0 && static_cast<std::uint32_t>(data) <= m_archive && stored <= m_archive - data;
		}

		// As the engine compares them, without case (0x4BC800), and no longer than a path.
		std::string Name(const std::uint8_t* entry) const
		{
			const char* const text = reinterpret_cast<const char*>(m_block + (Read32(entry) - m_base));
			std::string name(text, strnlen(text, kPath));
			for (char& c : name)
				if (c >= 'A' && c <= 'Z')
					c += 'a' - 'A';
			return name;
		}

		// At startup the engine searches every folder (0x4BE400), each by its path, which leads to the last of a name.
		// Two of one name, or one whose name is itself a path, have it search the same folder twice, and a few KB of
		// those in one another keep it busy for ever. The name, and the 0 that ends it, must also share no byte
		// with a count or an entry: leaving out an entry changes those.
		bool Searchable(std::uint32_t name) const
		{
			const char* const text = reinterpret_cast<const char*>(m_block + name);
			const std::uint32_t length = static_cast<std::uint32_t>(strnlen(text, kPath));
			return length < kPath && m_claims.Free(name, (std::min)(length + 1, m_size - name)) && !std::strpbrk(text, "\\/");
		}

		std::uint8_t* const m_block;
		const std::uint32_t m_size, m_base, m_archive;
		ByteClaims m_claims;                                                 // each byte for one use only
		std::vector<std::pair<std::uint32_t, std::uint32_t>> m_folders;      // where, how deep
	};

	// Whether the table of a file's pieces is one the engine could read by: each has its header, and all
	// of them are in the archive, whose first one is at `data`.
	inline bool Whole(const std::uint32_t* table, std::uint32_t pieces, std::uint32_t data, std::uint32_t archive)
	{
		std::uint64_t end = data;
		for (std::uint32_t i = 0; i < pieces; ++i)
		{
			if (table[i] < kPieceHeader)
				return false;
			end += table[i];
		}
		return !pieces || end <= archive;                // an empty file is nowhere
	}

	// Method 1 (0x4D1480): a flag byte, then for each of its bits, from the lowest, a byte as it is or a word:
	// four bits of length less 2, twelve of the place in the last 4096 bytes written, of which 0 is the end.
	// Returns how much came out, or -1 when either side runs out, which the engine does not test.
	inline std::int32_t UnpackLz77(std::uint8_t* out, std::uint32_t room, const std::uint8_t* in, std::uint32_t size)
	{
		std::uint8_t last[0x1000] = {};
		std::uint32_t done = 0, at = 1;
		for (const std::uint8_t* const end = in + size; in < end; )
		{
			const std::uint32_t flags = *in++;
			for (std::uint32_t bit = 1; bit < 0x100; bit <<= 1)
			{
				std::uint32_t from = 0, count = 1;
				const bool copy = (flags & bit) != 0;
				if (end - in < (copy ? 2 : 1))
					return -1;
				if (copy)
				{
					from = (in[0] | in[1] << 8) >> 4;
					count = (in[0] & 0xF) + 2;
					in += 2;
					if (!from)
						return static_cast<std::int32_t>(done);
				}
				if (count > room - done)
					return -1;
				for (std::uint32_t i = 0; i < count; ++i)
				{
					const std::uint8_t byte = copy ? last[(from + i) & 0xFFF] : *in++;
					out[done++] = last[at] = byte;
					at = (at + 1) & 0xFFF;
				}
			}
		}
		return -1;
	}

	// Method 2, zlib's. The engine's own inflate is of 1996 (1.0.4): it follows a null pointer for a block
	// with no code of distances, and reads before its window when the header names a small one.
	class Inflate
	{
	public:
		Inflate(std::uint8_t* out, std::uint32_t room, const std::uint8_t* in, std::uint32_t size)
			: m_out(out), m_room(room), m_in(in), m_end(in + size) {}

		// How much came out, up to a fault, the end of either side or the end of the stream, which sets `ended`.
		std::uint32_t Run()
		{
			if (m_end - m_in < 2 || (m_in[0] & 0xF) != 8 || m_in[0] >> 4 > 7 || (m_in[0] << 8 | m_in[1]) % 31 || m_in[1] & 0x20)
				return 0;
			m_in += 2;
			for (bool last = false, good = true; good && !last; ended = good && last)
			{
				last = Bits(1) != 0;
				const std::uint32_t type = Bits(2);
				good = type == 0 ? Stored() : type == 1 ? Fixed() : type == 2 && Dynamic();
			}
			return m_done;
		}

		bool ended = false;

	private:
		struct Codes
		{
			// False for lengths no code has: too many of them, or too few, but for a single code of one bit.
			bool Make(const std::uint8_t* lengths, std::uint32_t count)
			{
				std::memset(this, 0, sizeof(*this));
				for (std::uint32_t i = 0; i < count; ++i)
					++counts[lengths[i]];
				const std::uint32_t used = count - counts[0];
				counts[0] = 0;
				std::int32_t left = 1;
				std::uint16_t first[16] = {}, next[16] = {};
				for (std::uint32_t length = 1; length < 16; ++length)
				{
					left = left * 2 - counts[length];
					if (left < 0)
						return false;
					first[length] = static_cast<std::uint16_t>(first[length - 1] + counts[length - 1]);
					next[length] = static_cast<std::uint16_t>((next[length - 1] + counts[length - 1]) << 1);
				}
				for (std::uint32_t i = 0; i < count; ++i)
					if (const std::uint32_t length = lengths[i])
					{
						symbols[first[length]++] = static_cast<std::uint16_t>(i);
						std::uint32_t reversed = 0;
						for (std::uint32_t bit = 0, code = next[length]++; bit < length; ++bit)
							reversed |= (code >> bit & 1) << (length - 1 - bit);
						if (length <= kFast)
							for (std::uint32_t at = reversed; at < 1u << kFast; at += 1u << length)
								fast[at] = static_cast<std::uint16_t>(i << 4 | length);
					}
				return left == 0 || (used == 1 && counts[1] == 1) || used == 0;
			}

			static const std::uint32_t kFast = 9;
			std::uint16_t fast[1u << kFast];          // by the next bits: the symbol, and its length in the low 4
			std::uint16_t counts[16], symbols[288];
		};

		// The bits past the end are 0, and Over() says they were used.
		void Fill(std::uint32_t count)
		{
			for (; m_count < count; m_count += 8)
			{
				if (m_in < m_end)
					m_bits |= static_cast<std::uint32_t>(*m_in++) << m_count;
				else
					m_past += 8;
			}
		}
		bool Over() const { return m_past > m_count; }
		std::uint32_t Bits(std::uint32_t count)
		{
			Fill(count);
			const std::uint32_t bits = m_bits & ((1u << count) - 1);
			m_bits >>= count;
			m_count -= count;
			return bits;
		}

		std::int32_t Symbol(const Codes& codes)
		{
			Fill(15);
			if (const std::uint32_t found = codes.fast[m_bits & ((1u << Codes::kFast) - 1)])
			{
				Bits(found & 0xF);
				return Over() ? -1 : static_cast<std::int32_t>(found >> 4);
			}
			std::int32_t code = 0, first = 0, index = 0;
			for (std::uint32_t length = 1; length < 16; ++length)
			{
				code |= static_cast<std::int32_t>(m_bits >> (length - 1) & 1);
				const std::int32_t count = codes.counts[length];
				if (code - first < count)
				{
					Bits(length);
					return Over() ? -1 : codes.symbols[index + code - first];
				}
				index += count;
				first = (first + count) << 1;
				code <<= 1;
			}
			return -1;
		}

		bool Stored()
		{
			Bits(m_count & 7);
			const std::uint32_t size = Bits(16), inverse = Bits(16);
			if (Over() || size != (inverse ^ 0xFFFF))
				return false;
			// None of what follows is in m_bits: it held 18 bits at most, 16 once whole bytes, and the two sizes took them.
			const std::uint32_t there = (std::min)({ size, static_cast<std::uint32_t>(m_end - m_in), m_room - m_done });
			std::memcpy(m_out + m_done, m_in, there);
			m_in += there;
			m_done += there;
			return there == size;
		}

		// The codes of a fixed block, the same for all.
		struct FixedCodes
		{
			FixedCodes()
			{
				std::uint8_t lengths[288];
				for (std::uint32_t i = 0; i < 288; ++i)
					lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
				literals.Make(lengths, 288);
				std::memset(lengths, 5, 30);
				distances.Make(lengths, 30);
			}
			Codes literals, distances;
		};

		bool Fixed()
		{
			static const FixedCodes kFixed;
			return Block(kFixed.literals, kFixed.distances);
		}

		bool Dynamic()
		{
			static const std::uint8_t kOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			const std::uint32_t literals = Bits(5) + 257, distances = Bits(5) + 1, codes = Bits(4) + 4;
			if (literals > 286 || distances > 30)
				return false;
			std::uint8_t lengths[286 + 30] = {};
			for (std::uint32_t i = 0; i < codes; ++i)
				lengths[kOrder[i]] = static_cast<std::uint8_t>(Bits(3));
			if (!m_literals.Make(lengths, 19))
				return false;
			for (std::uint32_t i = 0; i < literals + distances; )
			{
				const std::int32_t symbol = Symbol(m_literals);
				if (symbol < 0)
					return false;
				const std::uint8_t length = static_cast<std::uint8_t>(symbol < 16 ? symbol : symbol == 16 && i ? lengths[i - 1] : 0);
				const std::uint32_t count = symbol < 16 ? 1 : symbol == 16 ? 3 + Bits(2) : symbol == 17 ? 3 + Bits(3) : 11 + Bits(7);
				if ((symbol == 16 && !i) || count > literals + distances - i)
					return false;
				std::memset(lengths + i, length, count);
				i += count;
			}
			return m_literals.Make(lengths, literals) && m_distances.Make(lengths + literals, distances) && Block(m_literals, m_distances);
		}

		bool Block(const Codes& literals, const Codes& distances)
		{
			static const std::uint16_t kLengths[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
				35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
			static const std::uint16_t kDistances[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
				257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
			for (;;)
			{
				const std::int32_t symbol = Symbol(literals);
				if (symbol == 256)
					return true;
				if (symbol < 0 || symbol > 256 + 29 || m_done == m_room)
					return false;
				if (symbol < 256)
				{
					m_out[m_done++] = static_cast<std::uint8_t>(symbol);
					continue;
				}
				const std::uint32_t l = symbol - 257;
				const std::uint32_t length = kLengths[l] + (l < 8 || l == 28 ? 0 : Bits(l / 4 - 1));
				const std::int32_t d = Symbol(distances);
				if (d < 0 || d > 29)
					return false;
				const std::uint32_t distance = kDistances[d] + (d < 4 ? 0 : Bits(d / 2 - 1));
				if (Over() || distance > m_done)
					return false;
				// Byte by byte, since what is copied may be copied again; by locals, since most of what unpacks comes from here.
				const std::uint32_t here = (std::min)(length, m_room - m_done);
				std::uint8_t* const out = m_out + m_done;
				for (std::uint32_t i = 0; i < here; ++i)
					out[i] = *(out + i - distance);
				m_done += here;
				if (here < length)
					return false;
			}
		}

		std::uint8_t* const m_out;
		const std::uint32_t m_room;
		const std::uint8_t* m_in;
		const std::uint8_t* const m_end;
		std::uint32_t m_bits = 0;                 // 23 of them at most: Fill() is asked for 16 or fewer
		std::uint32_t m_count = 0, m_past = 0, m_done = 0;
		Codes m_literals, m_distances;
	};

	// One piece of a file (0x4D1970) into kPiece bytes, 0 past what it unpacks to. `piece`: what the table says it
	// has, kPieceHeader or more, unscrambled. Null, or why it cannot be read, and then `out` is anything.
	inline const char* Unpack(std::uint8_t* out, std::uint8_t* piece, std::uint32_t stored)
	{
		if (std::memcmp(piece, "SQSH", 4) != 0)
			return "it has no marker";
		std::uint8_t* const data = piece + kPieceHeader;
		const std::uint32_t packed = Read32(piece + 7), size = Read32(piece + 11);
		if (packed > stored - kPieceHeader || size > kPiece)
			return "its sizes are wrong";
		std::uint32_t sum = 0;
		for (std::uint32_t i = 0; i < packed; ++i)
			sum += data[i];
		if (sum != Read32(piece + 15))
			return "its sum is wrong";
		if (piece[6])
			for (std::uint32_t i = 0; i < packed; ++i)
				data[i] = static_cast<std::uint8_t>((data[i] - i) ^ i);
		std::uint32_t done = 0;
		if (piece[5] == 1)
		{
			// Up to what the table gives it: the engine does not stop at the packed size either.
			if (UnpackLz77(out, size, data, stored - kPieceHeader) != static_cast<std::int32_t>(size))
				return "it does not unpack";
			done = size;
		}
		else if (piece[5] == 2)
		{
			// What came before a fault is taken, as the engine does (0x4D1A6C), for the sum says this is what was
			// packed. A stream that ends too soon it refuses.
			Inflate inflate(out, size, data, packed);
			done = inflate.Run();
			if (done != size && (!done || inflate.ended))
				return "it does not unpack";
		}
		else
			return "it is packed in no way known";
		std::memset(out + done, 0, kPiece - done);
		return nullptr;
	}
}
