#pragma once

// The wrapping of a text into lines, as 0x4AC4C0 does it for a briefing, a message box and the restart
// menu. No engine or Windows dependency, so that test/word_wrap_test.cpp runs it offline.
//
// The engine goes back from a word that does not fit to the last space or dash and breaks there. With
// none in the line it goes back past the line's start, and wraps the same words again for ever, each
// round writing one more byte than its block has. Here such a word is cut where it stops fitting, which
// is the only text whose lines are not the engine's.

#include <cstddef>
#include <string>

namespace WordWrap
{
	// `fits`: whether a line is narrower than the region.
	template <class Fits>
	std::string Wrap(const char* text, Fits fits)
	{
		std::string out;
		std::size_t line = 0;                    // where the line being written starts
		const char* at = text;
		while (*at && static_cast<unsigned char>(*at) != 0xFF)
		{
			out += *at++;
			if ((*at == ' ' || *at == '\n' || *at == '-') && !fits(out.c_str() + line))
			{
				std::size_t end = out.size();
				while (end > line && out[end - 1] != ' ' && out[end - 1] != '-')
					--end;
				if (end > line)                  // the space or dash itself is dropped
				{
					at -= out.size() - end;
					out.resize(end - 1);
					out += "\r\n";
				}
				else
				{
					const std::string word = out.substr(line);
					out.resize(line);
					std::string piece;
					for (const char c : word)    // at least one character in each line, if none fits
					{
						piece += c;
						if (piece.size() > 1 && !fits(piece.c_str()))
						{
							piece.pop_back();
							out += piece + "\r\n";
							piece = c;
						}
					}
					line = out.size();
					out += piece;
					if (*at == '\n')
						line = out.size() + 1;
					continue;
				}
				line = out.size();
			}
			if (*at == '\n')
				line = out.size() + 1;
		}
		return out;
	}

	// A briefing's highlights (0x476CD0): "&Rtext&" in red, G and Y the same. One open at the end of a
	// line is closed there and opened again on the next.
	inline std::string SplitHighlights(const std::string& text)
	{
		std::string out;
		bool open = false;
		char colour = 0;
		for (std::size_t i = 0; i < text.size() && static_cast<unsigned char>(text[i]) != 0xFF; ++i)
		{
			if (text[i] == '&')
			{
				colour = i + 1 < text.size() ? text[i + 1] : 0;
				open = !open;
			}
			if (text[i] != '\n' || !open)
			{
				out += text[i];
				continue;
			}
			if (!out.empty())                    // the CR before it
				out.pop_back();
			out += "&\r\n&";
			out += colour;
		}
		return out;
	}
}
