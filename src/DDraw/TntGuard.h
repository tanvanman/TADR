#pragma once

#include "config.h"

#if TNT_GUARD_ENABLE

#include <string>
#include <vector>

// A map's TNT file is checked when it is read: whole when a level loads it, and the stored picture
// when a menu shows it, and the header when a lobby works out the map's checksum.
//
// THE BUG. LoadTNTFile 0x429660 reads the file into a block and returns it without its size, and
// LoadMap 0x483610 takes the file's word for everything. DISASSEMBLED from the stock exe:
//   * five offsets are added to the block unchecked (0x4836AD..0x4836F6; version 1 0x483735..0x483782),
//     so the tiles, the tile map, the cells, the names and the picture are read from anywhere;
//   * the grid is width * height * 13 bytes (0x483989..0x48399D) and the picture w * h + 0x18
//     (0x4B8DB0), both modulo 2^32: a small block, then written at the size the file asked for;
//   * a feature name no feature file has is formatted with no bound into 256 bytes of stack
//     (0x422504..0x422512). A name is 128 bytes and needs no terminator, so the string runs on
//     through the records after it until a zero turns up, and the write passes the end of the frame.
//     It is not the return address that carries it: 0x422522 calls the fatal box, which ends at
//     0x4B62B3 in exit(1), so the frame is never returned through. What a long enough name reaches
//     is the exception registration record above the frame, dispatched by the access violation the
//     same write raises once it runs off the stack -- code of the file's choice in an exe whose
//     addresses never move. A crafted map did exactly that, in the game, with EIP = 41414141;
//   * a cell's feature indexes the feature definitions (0x423CCF), and a tile the tile set
//     (0x4840EF), neither compared with its count;
//   * a small picture is read past its end (0x4B95A0), and a map too small or too large takes the
//     border mask 0x4833B0 and the spatial hash 0x482C20 outside their blocks.
// And before any level is loaded, a menu that shows the map reads its stored picture through
// 0x4295B0, from an offset and into a block it takes from the file, and 0x4665D0 scales it in that
// block: a picture smaller than the box on the screen is written past its end. Selecting a crafted
// map in the list (SELMAP.GUI), or opening the window that shows a lobby's map (VIEWMAP.GUI), was
// enough: see TntFile::PreviewFits().
// The file's own read adds each result to its place in the block, -1 for a failed one, so that a
// file cut short is written in front of the block (0x4296BE).
//
// WHAT THIS DOES. Install() replaces LoadTNTFile with the same reads, each one's result checked, and
// then TntFile::Check (TntFile.h), which every later reader, LoadMap and TADR's megamap (the hook at
// 0x483638) alike, relies on. A file it refuses ends the game with a box that says which and why, by
// the call LoadMap makes for a TNT version it does not know (0x4B6290): a level has no terrain to go
// on with. What it mends in one it does not refuse it logs. A whole file is loaded exactly as before.
// It replaces 0x4295B0 too: a picture that cannot be shown safely is not shown, and the menu goes on.
//
// The third reader of a map file is the checksum 0x4373A0, by which a multiplayer lobby tells that
// its players have the same map. It is worked out for each map the host only moves past in the list,
// and by each player for the one the host chose. It seeks to two places the header gives, and in a
// packed map one past the end makes the read after it a copy of about 1 GB over the heap. Its one call
// that reads the header (0x43742A) is replaced: a header that points outside the file, or has a size
// no level could load, gets no checksum, 0, as a version 1 map does. Such a map can still be chosen,
// and is refused when a level loads it. For every other map the engine's own code works the checksum
// out, so a lobby that mixes builds agrees on every map that can be played here.
//
// LoadTNTFile has one caller in the exe, 0x483633. TADR's recorder calls it too (MapExtensions.pas):
// for a map's .tdf, and in SwapTNT, where the file must also be at least the size of the map it
// replaces, since SwapTNT reads it by the loaded map's size.
// Only a map is validated. One thing is put right for every caller and every kind of file, the .tdf
// included: a read that fails no longer walks the write backwards through the heap, as the stock
// function's -1 does. A short file is finished by the eleventh read either way, and only a map is
// refused when it still does not add up -- a .tdf that arrives short is returned as the stock
// function returned it, with whatever the heap left in its tail.
//
// MIXED VERSIONS. A map that loads here plays the same game as it does on a build without this
// module, so a lobby may mix the two. Nothing mended reaches the simulation: the tile map and the
// stored picture are drawn, never walked, and the one fault whose repair would change which features
// spawn -- a cell naming a feature the file does not carry -- is refused instead of mended. The name
// mend is the one case worth spelling out: a name filling its 128 bytes is cut at the 127th here,
// while without this module it runs on into the records after it, so the two look up different keys.
// The longest name in the 391 maps surveyed is 23 characters. Unless a map brings a feature file of
// its own with a name that long, neither key is found and the engine stops at 0x4224B0's box either
// way: here cleanly, there after the formatter has overrun its stack. If it does bring one, one of the
// two players stops at the box. Neither case leaves two players in a game that disagrees.
//
// Where the engine is not the code this module was written against, nothing is installed, or checking
// stops; one line is logged either way.
namespace TntGuard
{
	void Install();
	void Shutdown();

	// Why the map file at `path` cannot be loaded, null when it can: for a menu, before a level asks.
	// `whole`: read and checked as a level's is; otherwise only that it is there, and its header. Null
	// too when the guard is not installed: then nothing is known.
	// `features`, for a whole file: the names in its table of features, for the caller to look up.
	const char* Problem(const char* path, bool whole, std::vector<std::string>* features = nullptr);
}

#endif
