#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

#include <string>

// TA's text files -- .tdf, .fbi, .ota and .gui, which all have one grammar and one parser -- are read by
// TADR's own parser (TdfParse.h) in place of the engine's.
//
// THE BUG. The engine's parser is the constructor of a section, 0x4C3E40, which calls itself for each
// section inside. DISASSEMBLED from the stock exe:
//   * a syntax error is put into words in 0x7D0 bytes of stack, the section's name among them, with no
//     bound (0x4C4243). The name is whatever the file has between '[' and ']', so a long one writes past
//     the frame. The function does not return from there, the fatal box 0x4B6290 ends the game; but the
//     write can reach the exception records above and run off the stack, and the access violation that
//     raises is dispatched through them: the same way in as TntGuard.h describes for a map's names;
//   * each level of nesting takes 0x820 bytes of stack, so a file of 2 KB that opens some 500 sections
//     runs the thread out of it.
// A map's .ota is among these files, and is read when the map is only listed.
//
// WHAT THIS DOES. Install() replaces the parser whole. A text it reads gives the tree the engine's gives,
// to the byte: the checksum in it is part of the CRC that multiplayer compares units by, and of two keys
// that differ in case only, which one is found is kept. test/tdf_parse_test.cpp runs the two side by side.
// A syntax error ends the game as it did, with the same words, cut to what the box's buffer holds. Nesting
// is refused where the engine's own stack would have ended, and nowhere below: the game reads nothing
// deeper than a map's units (four levels), but a file that loaded before still loads.
//
// What the values mean, and whether the code that reads them can take them, is not the parser's to say. That
// is for the guards of the same switch, each described in its header: MapGuard, WeaponGuard, FeatureGuard,
// UnitGuard, GuiGuard, MissionGuard (campaigns and briefings), DataGuard (sides, sight tables, sounds,
// help), AiProfileGuard, TranslationGuard and PathGuard (the names of files).
//
// Where the engine is not the code this was written against, nothing is installed; one line is logged
// either way. A lobby may mix builds with and without it; only a value mended in a damaged file can differ,
// and the maxdamage of a few types that have no script and are never made (ProTA's MAKENUKEARM and its
// like, Mayhem's EMPMAKENUKE: 1, where it was 0).
namespace TdfGuard
{
	void Install();
	void Shutdown();
	bool Installed();

	// The engine's read of a file into `tdf`, its own object (0x4C2F60), for a caller that can do without
	// it: a syntax error gives false and the words in `why`, and does not end the game. False with `why`
	// empty: the file is not there, is empty or cannot be read. `tdf` is freed as usual either way.
	bool ReadFile(void* tdf, const char* path, std::string& why);
}

#endif
