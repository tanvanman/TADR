#pragma once

// The one test SoundGuard adds to the engine's walk through a WAV file's chunks. No engine or Windows
// dependency, so that test/wav_file_test.cpp runs it offline. SoundGuard.h says where the engine walks.
//
// The engine looks for "fmt " and then for "data" the same way (0x4D0348..0x4D03AD, 0x4D0429..0x4D048E):
// it reads the header at 12, and while the id is not the one it wants, it reads the next header at this
// one + 8 + its size, in 32 bits, until that is at or past the RIFF size + 8. A size of -8 gives the same
// header again, and other sizes that step back go round a loop. A header past the end of the file is
// read as nothing, which leaves the id and size read before: never the chunk wanted, and steps of the same
// size again, 8 bytes at a time up to 4 GB for a size of 0.
//
// Goes(): the next header must be past this one and start inside the file. A walk that keeps to that is the
// engine's, step for step, and ends within the file's length in steps. No real sound steps back (1475 looked at),
// and past the end of the file the engine reads only what it read before, which was not the chunk.

#include <cstdint>

namespace WavFile
{
	// `header`, where the engine read the last one; `next`, where it would read the next; `length`, the file's.
	inline bool Goes(std::uint32_t header, std::uint32_t next, std::uint32_t length) { return next > header && next < length; }
}
