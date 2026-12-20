#pragma once

// The path of a game file, made from its folder, its name and its extension (0x4290F0): what every
// loader of the engine's calls for a weapon, a feature, a unit, its script, model, art and sounds, with
// the folder's name from the exe, so that a mod's own folders are covered too. The engine copies a name
// of any length into a buffer of 0x100 bytes; here a path that does not fit is cut to one no file has,
// so that the caller does what it does for a missing file.
//
// The names an archive has for its files are of any length too, and everything that searches for files
// joins what it finds to its folder in 0x100 bytes: the search through folders, the saved games, the CD.
// So the finder (0x4BC4B0, 0x4BC640) passes over what does not fit there, in an archive or on the disk,
// and a search for a longer path finds nothing.

#include <cstddef>

namespace PathGuard
{
	const size_t kPath = 0x100;

	// What the engine's sort of a list of names, 0x4AEFA0, has room for: names, and bytes of them all.
	const int kSortedNames = 0x2EE0 / 4;       // 0x4AEFD3
	const size_t kSortedBytes = 0x17700;       // 0x4AEFA7

	// The engine's answer: the language's own file if there is one, otherwise the plain one, which need
	// not be there. False, with `out` the cut path, when that does not fit.
	bool Find(char (&out)[kPath], const char* dir, const char* name, const char* ext);

	void Install();
	void Shutdown();
}
