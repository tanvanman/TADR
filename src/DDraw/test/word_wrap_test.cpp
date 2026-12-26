// Test of WordWrap.h against the engine's own steps (0x4AC4C0, 0x476CD0), written out below.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined word_wrap_test.cpp -o t && ./t [seed] [rounds]

#include "../WordWrap.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

// A font of differing widths, and one character with none.
static int Width(const char* s) { int w = 0; for (; *s; ++s) w += *s == 'z' ? 0 : 3 + (*s & 3); return w; }

// 0x4AC4C0 as it is; false where it would write before or past its block.
static bool Engine(const char* text, int width, std::string& result)
{
	const int length = static_cast<int>(std::strlen(text)), cols = width / Width("d");
	if (!cols) return false;
	std::vector<char> block(length + 3 * (length / cols) + 2);
	long esi = 0, line = 0;
	const char* edi = text;
	const auto in = [&](long at) { return at >= 0 && at < static_cast<long>(block.size()); };
	while (*edi && *edi != '\xFF')
	{
		if (!in(esi)) return false;
		block[esi++] = *edi++;
		if (*edi == ' ' || *edi == '\n' || *edi == '-')
		{
			if (!in(esi)) return false;
			bool wrapped = false;
			if (width <= Width(&block[line]))
			{
				wrapped = true;
				char last;
				do
				{
					if (!in(esi) || edi == text) return false;
					block[esi--] = 0;
					last = *--edi;
				} while (last != ' ' && last != '-');
				if (!in(esi) || !in(esi + 1)) return false;
				block[esi++] = '\r';
				block[esi++] = '\n';
				++edi;
			}
			if (wrapped) line = esi;
		}
		if (*edi == '\n') line = esi + 1;
	}
	if (!in(esi)) return false;
	result.assign(block.data(), esi);
	return true;
}

static std::string EngineHighlights(const std::string& t)
{
	std::vector<char> b(t.size() * 4 + 8);
	std::size_t o = 1;                           // one byte in front, where a first LF writes
	bool open = false; char colour = 0;
	for (std::size_t i = 0; i < t.size() && t[i] != '\xFF'; ++i, ++o)
	{
		b[o] = t[i];
		if (t[i] == '&') { colour = i + 1 < t.size() ? t[i + 1] : 0; open = !open; }
		if (t[i] == '\n' && open) { b[o - 1] = '&'; b[o++] = '\r'; b[o++] = '\n'; b[o++] = '&'; b[o] = colour; }
	}
	return std::string(b.data() + 1, o - 1);
}

int main(int argc, char** argv)
{
	std::mt19937 random(argc > 1 ? std::atoi(argv[1]) : 1);
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 200000;
	int same = 0, differ = 0, unsafe = 0, bad = 0;
	for (int r = 0; r < rounds; ++r)
	{
		static const char kinds[] = "abcdefgz&\xE9     -\n\n";
		std::string text;
		const int length = random() % 120, width = 1 + random() % 120, longest = 1 + random() % 40;
		for (int i = 0, word = 0; i < length; ++i)
		{
			char c = kinds[random() % (sizeof(kinds) - 1)];
			if (++word > longest) c = ' ';
			if (c == ' ' || c == '\n' || c == '-') word = 0;
			if (c == '\n' && random() % 2) text += '\r';
			text += c;
		}
		const auto fits = [&](const char* line) { return Width(line) < width; };
		const std::string ours = WordWrap::Wrap(text.c_str(), fits);
		std::string engine;
		if (!Engine(text.c_str(), width, engine)) ++unsafe;
		else if (engine == ours) ++same;
		else if (++differ <= 5) std::printf("DIFFER width %d\n[%s]\nengine [%s]\nours [%s]\n", width, text.c_str(), engine.c_str(), ours.c_str());
		// Nothing but spaces, dashes and line ends is lost.
		std::string a, b;
		for (char c : text) if (!std::strchr(" -\r\n", c)) a += c;
		for (char c : ours) if (!std::strchr(" -\r\n", c)) b += c;
		if (a != b && ++bad <= 5) std::printf("LOST width %d [%s] -> [%s]\n", width, text.c_str(), ours.c_str());
		const std::string marks = WordWrap::SplitHighlights(ours);
		if (ours.empty() || ours[0] != '\n')
			if (marks != EngineHighlights(ours) && ++bad <= 5) std::printf("HIGHLIGHTS [%s]\n", ours.c_str());
	}
	std::printf("%d the same as the engine's, %d not, %d the engine cannot do, %d wrong\n", same, differ, unsafe, bad);
	return differ || bad;
}
