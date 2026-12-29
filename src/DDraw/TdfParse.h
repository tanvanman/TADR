#pragma once

// TA's text format, read into the tree the engine's own code walks and frees: .tdf, .fbi, .ota and
// .gui alike. No engine or Windows dependency, so that test/tdf_parse_test.cpp runs it offline, and
// against the engine's parser itself. TdfGuard.h says where it is used and what it replaces.
//
// For every text the engine's parser 0x4C3E40 reads without a fault, the tree is the same one: the
// same sections, keys, order, values and checksums. Text it ends the game over is an error here too.

#include <cstddef>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#ifdef _MSC_VER
#define TDF_PARSE_CALL __cdecl                 // tdraw is built with /Gz, and the engine's are not
#else
#define TDF_PARSE_CALL
#endif

namespace TdfParse
{
	// The engine's records, byte for byte (the constructor 0x4C3E40, the destructors 0x4C32F0 and
	// 0x4C42A0, the getters 0x4C4440..0x4C48C0).
#pragma pack(push, 1)
	struct Pair { char* key; char* value; };   // each counted: the count is the 4 bytes in front
	struct Section
	{
		char* name;
		std::uint32_t unused04;                // the vectors' empty allocators
		Section** sections;                    // in the file's order
		Section** sectionsEnd;
		Section** sectionsCap;
		std::uint8_t unused14;
		std::uint32_t unused15;
		Pair* pairs;                           // sorted, see Put()
		Pair* pairsEnd;
		Pair* pairsCap;
		std::uint32_t checksum;                // of the section's text: part of a unit's CRC
	};
	struct Reader                              // the engine's object for a file it reads
	{
		Section* root;
		Section* selected;                     // the last one 0x4C3410 found; 0x4C3E10 clears it
		std::uint32_t unknown08;
	};
#pragma pack(pop)
	static_assert(sizeof(void*) != 4 || (sizeof(Section) == 0x29 && offsetof(Section, sections) == 0x08
		&& offsetof(Section, pairs) == 0x19 && offsetof(Section, checksum) == 0x25), "the engine's section");
	static_assert(sizeof(void*) != 4 || (sizeof(Reader) == 0x0C && offsetof(Reader, selected) == 0x04), "the engine's reader");

	// Where the tree's memory comes from: the engine's two allocators in the game, as the engine's
	// code frees it. Null when there is none.
	struct Memory
	{
		void* (TDF_PARSE_CALL *block)(std::size_t bytes);     // a section, its name, its two arrays
		void* (TDF_PARSE_CALL *string)(std::size_t bytes);    // a key or a value, with its count
		void (TDF_PARSE_CALL *freeString)(void* block);
		char* empty;                           // the one empty string, counted like the rest
	};

	// What a level of nesting costs the engine's parser, which calls itself for each: 0x7FC of locals,
	// 4 saved registers, 4 arguments and the return address.
	const std::size_t kStackPerLevel = 0x7FC + 0x10 + 0x10 + 4;

	// The engine's words (0x50A6A8..0x50A730).
	const char* const kNoClose = "End of file - nextblock not zero";
	const char* const kNoOpen = "Sub-record - opening '{' not found";
	const char* const kNoBracket = "Sub-record - closing ']' not found";
	const char* const kNoSemicolon = "Data field - ';' not found";
	const char* const kNoEquals = "Data field - '=' not found";
	// Ours, for what the engine has no words for.
	const char* const kTooDeep = "Sub-record - nested deeper than the game can read";
	const char* const kNoMemory = "there is no memory for it";

	struct Result
	{
		const char* error;                     // null: the tree is whole
		const char* section;                   // the name of the section the error is in, any length
	};

	inline bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

	// _stricmp 0x4F8A70 in the C locale, the order of the getters' search.
	inline int Compare(const char* a, const char* b)
	{
		for (;; ++a, ++b)
		{
			unsigned char x = static_cast<unsigned char>(*a), y = static_cast<unsigned char>(*b);
			if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
			if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
			if (x != y)
				return x < y ? -1 : 1;
			if (!x)
				return 0;
		}
	}

	// 0x4B6BA0.
	inline std::uint32_t Checksum(const char* text, std::size_t length)
	{
		std::uint8_t sum = 0, exor = 0, sumOfXor = 0, xorOfSum = 0;
		for (std::size_t i = 0; i < length; ++i)
		{
			const std::uint8_t c = static_cast<std::uint8_t>(text[i]), n = static_cast<std::uint8_t>(i);
			sum = static_cast<std::uint8_t>(sum + c);
			exor ^= c;
			sumOfXor = static_cast<std::uint8_t>(sumOfXor + (n ^ c));
			xorOfSum ^= static_cast<std::uint8_t>(n + c);
		}
		return static_cast<std::uint32_t>(xorOfSum) << 24 | static_cast<std::uint32_t>(sumOfXor) << 16
			| static_cast<std::uint32_t>(exor) << 8 | sum;
	}

	namespace Detail
	{
		struct Open                            // a section whose end has not been read yet
		{
			Section* section;
			const char* start;
			std::vector<Section*> sections;
			std::vector<Pair> pairs;
		};

		// 0x4C4340: [from, to) without the space around it.
		inline void Trim(const char*& from, const char*& to)
		{
			while (from < to && IsSpace(*from)) ++from;
			while (to > from && IsSpace(to[-1])) --to;
		}

		// 0x4C91B0: counted, the empty one shared.
		inline char* Trimmed(const Memory& memory, const char* from, const char* to)
		{
			Trim(from, to);
			const std::size_t n = static_cast<std::size_t>(to - from);
			std::uint32_t count = 1;
			if (!n)
			{
				std::memcpy(&count, memory.empty - 4, 4);
				++count;
				std::memcpy(memory.empty - 4, &count, 4);
				return memory.empty;
			}
			char* const block = static_cast<char*>(memory.string(n + 5));
			if (!block)
				return nullptr;
			std::memcpy(block, &count, 4);
			std::memcpy(block + 4, from, n);
			block[4 + n] = 0;
			return block + 4;
		}

		inline Section* NewSection(const Memory& memory, const char* name, std::size_t length)
		{
			Section* const s = static_cast<Section*>(memory.block(sizeof(Section)));
			char* const copy = s ? static_cast<char*>(memory.block(length + 1)) : nullptr;
			if (!copy)
				return nullptr;
			std::memset(s, 0, sizeof(*s));
			std::memcpy(copy, name, length);
			copy[length] = 0;
			s->name = copy;
			return s;
		}

		// 0x4C9390.
		inline void Release(const Memory& memory, char* text)
		{
			std::uint32_t count;
			std::memcpy(&count, text - 4, 4);
			--count;
			std::memcpy(text - 4, &count, 4);
			if (!count)
				memory.freeString(text - 4);
		}

		// 0x4C3F4A..0x4C4046. The search takes a key in any case, but only one spelled the same is
		// given the new value: another spelling goes in front, where the getters find it first.
		inline void Put(const Memory& memory, std::vector<Pair>& pairs, const Pair& pair)
		{
			const auto at = std::lower_bound(pairs.begin(), pairs.end(), pair,
				[](const Pair& a, const Pair& b) { return Compare(a.key, b.key) < 0; });
			if (at != pairs.end() && std::strcmp(at->key, pair.key) == 0)
			{
				Release(memory, at->value);
				Release(memory, pair.key);
				at->value = pair.value;
			}
			else
				pairs.insert(at, pair);
		}

		template <class T>
		bool Store(const Memory& memory, const std::vector<T>& from, T*& begin, T*& end, T*& cap)
		{
			if (from.empty())
				return true;                   // all null, as the constructor leaves them
			T* const block = static_cast<T*>(memory.block(from.size() * sizeof(T)));
			if (!block)
				return false;
			std::memcpy(block, from.data(), from.size() * sizeof(T));
			begin = block;
			end = cap = block + from.size();
			return true;
		}

		inline bool StoreRead(const Memory& memory, const Open& open)
		{
			Section& s = *open.section;
			return Store(memory, open.sections, s.sections, s.sectionsEnd, s.sectionsCap)
				&& Store(memory, open.pairs, s.pairs, s.pairsEnd, s.pairsCap);
		}

		// The section's text ends at `end`. The checksum leaves out its last two characters, as the
		// engine's does (0x4C4175, 0x4C4264).
		inline bool Close(const Memory& memory, Open& open, const char* end)
		{
			const std::size_t length = static_cast<std::size_t>(end - open.start);
			open.section->checksum = length > 2 ? Checksum(open.start, length - 2) : 0;
			return StoreRead(memory, open);
		}
	}

	// `text`, its comments already blanked (0x4C33A0), into `root`, whose 0x29 bytes are the caller's.
	// `depth` is how many sections may be open at once, the root among them. After an error the tree
	// holds what was read before it, and is freed like any other; `result.section` points into it.
	inline Result Parse(const Memory& memory, Section* root, const char* name, const char* text, std::size_t depth)
	{
		using namespace Detail;
		std::memset(root, 0, sizeof(*root));
		const std::size_t length = std::strlen(name);
		root->name = static_cast<char*>(memory.block(length + 1));
		if (!root->name)
			return { kNoMemory, name };
		std::memcpy(root->name, name, length + 1);

		std::vector<Open> open(1);
		open.back().section = root;
		open.back().start = text;
		for (const char* p = text;;)
		{
			Open& in = open.back();
			const auto fail = [&](const char* why)
			{
				for (Open& each : open)
					StoreRead(memory, each);
				return Result{ why, open.back().section->name };
			};
			while (IsSpace(*p)) ++p;
			// The file's end, or a '}' too many, which ends the file there and is no error (0x4C4165).
			if (open.size() == 1 && (!*p || *p == '}'))
				return Close(memory, in, p) ? Result{ nullptr, nullptr } : fail(kNoMemory);
			if (!*p)
				return fail(kNoClose);
			if (*p == '}')
			{
				if (!Close(memory, in, p))
					return fail(kNoMemory);
				++p;
				open.pop_back();
			}
			else if (*p == '[')
			{
				const char* const end = std::strchr(p, ']');
				if (!end)
					return fail(kNoBracket);
				const char* from = p + 1;
				const char* to = end;
				Trim(from, to);
				for (p = end + 1; IsSpace(*p); ++p) {}
				if (*p != '{')
					return fail(kNoOpen);
				if (open.size() >= depth)
					return fail(kTooDeep);
				Section* const section = NewSection(memory, from, static_cast<std::size_t>(to - from));
				if (!section)
					return fail(kNoMemory);
				in.sections.push_back(section);
				open.emplace_back();           // `in` is stale from here on
				open.back().section = section;
				open.back().start = ++p;
			}
			else
			{
				const char* const equals = std::strchr(p, '=');
				if (!equals)
					return fail(kNoEquals);
				const char* const end = std::strchr(equals + 1, ';');
				if (!end)
					return fail(kNoSemicolon);
				Pair pair;
				pair.key = Trimmed(memory, p, equals);
				pair.value = Trimmed(memory, equals + 1, end);
				if (!pair.key || !pair.value)
				{
					if (pair.key) Release(memory, pair.key);
					if (pair.value) Release(memory, pair.value);
					return fail(kNoMemory);
				}
				Put(memory, in.pairs, pair);
				p = end + 1;
			}
		}
	}
}
