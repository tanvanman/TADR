#pragma once

// What a map's TNT file must hold before the engine's map load may read it. No engine or Windows
// dependency, so that test/tnt_file_test.cpp runs it offline. TntGuard.h says where it is used.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace TntFile
{
	// Every offset counts from the file's first byte. Both versions share +0x00..+0x24. mapParse.h's
	// TNTHeaderStruct covers the same 0x40 bytes for the megamap, field for field: kOffTileMap is
	// PTRmapdata, kOffCells PTRmapattr, kOffTiles PTRtilegfx, kOffTileCount tiles, kOffPictureV2
	// PTRminimap, kOffFlagsV2 unknown1. Its `tileanims` and `PTRtileanim` are this header's
	// kOffNameCount and kOffNames: the feature names, not tile animations (MapParse.cpp rebases
	// PTRtileanim as a file offset, which is what reading it as the name table amounts to).
	const std::uint32_t kHeader = 0x40;           // TADR's megamap copies this much
	const std::uint32_t kVersion1 = 0x1020;
	const std::uint32_t kVersion2 = 0x2000;
	const std::uint32_t kOffWidth = 0x04, kOffHeight = 0x08;                 // in 16-pixel cells
	const std::uint32_t kOffTileMap = 0x0C, kOffCells = 0x10, kOffTiles = 0x14, kOffTileCount = 0x18;
	const std::uint32_t kOffNameCount = 0x1C, kOffNames = 0x20;
	// The two fields the versions keep in different places (0x4836E5/0x4836F3 against 0x483771/0x483782).
	const std::uint32_t kOffPictureV2 = 0x28, kOffFlagsV2 = 0x2C;
	const std::uint32_t kOffPictureV1 = 0x38, kOffFlagsV1 = 0x3C;
	const std::uint32_t kTileBytes = 0x400;       // 32 x 32 pixels
	const std::uint32_t kNameRecord = 0x84;       // a dword, then 128 bytes of name

	inline std::uint32_t OffPicture(bool v2) { return v2 ? kOffPictureV2 : kOffPictureV1; }
	inline std::uint32_t OffFlags(bool v2) { return v2 ? kOffFlagsV2 : kOffFlagsV1; }
	// LoadMap spawns a cell's feature when it is below this: a word at +1 of a 4-byte cell against
	// 0xFFFB (0x483B1D), a byte at +2 of an 8-byte cell against 0xFC (0x483A5F). At or above it the
	// value is a marker (void, none) and names no feature.
	inline std::uint32_t FirstMarker(bool v2) { return v2 ? 0xFFFBu : 0xFCu; }

	// THE LIMITS. Only what the engine's own arithmetic forces. A file it would read and play is not
	// refused for being unusual: the 391 maps surveyed run from 64 to 1290 cells an axis, and the one
	// ceiling below leaves room for a map 2.5 times the area of the largest of them.
	//
	// The floors are where the engine's derived sizes stop working. The border mask 0x4833B0 walks
	// each column until a row's projected height is inside the map, and from 8 rows down takes a NULL
	// cell. TADR's megamap halves the map and subtracts (StretchTATNTDataToMiniMap), so it divides by zero
	// below 10 rows and 4 columns. Played in the game, the minimap clicked in each: 4 x 10, 5 x 11,
	// 6 x 12, 10 x 10 and up; and the megamap opened at 4 x 10. The radar has a floor of its own that
	// depends on the shape, not on one axis: see Drawable().
	const std::uint32_t kMinWidth = 4;
	const std::uint32_t kMinHeight = 10;
	// The one hard ceiling, and the engine's own: the spatial hash 0x482C84 holds the map's pixels in
	// signed 16.16 and rounds up by 0x7FFFFF. 2040 * 16 is the last size that does not overflow
	// (32640 << 16 | 0x7FFFFF is 0x7FFFFFFF exactly). At 2041 the hash takes a negative size into
	// unsigned loops and writes through the heap; far past it the shift wraps to a small positive
	// instead and the hash buckets the whole map into one corner. No build can play such a map.
	const std::uint32_t kMaxCells = 2040;
	// The largest stored minimap TADR's megamap will draw (MapParse.cpp). It is also what keeps
	// w * h inside 32 bits, where 0x4B8DA0 sizes the block from the full dwords and 0x4B7F90 copies
	// by the same values truncated to 16 bits. The GAF frame's own 16-bit extent is a separate and
	// much looser limit, which this bound already satisfies -- it is not the reason for 4096.
	const std::uint32_t kMaxPicture = 4096;
	// Half of what a feature's 16-bit index can name. The rest is for the features the game adds to
	// the same table as it plays (wrecks, what a feature burns or regrows into): 0x4224B0 gives each
	// the next index, and tests it against nothing but 0xFFFF (0x4231D6). A file with 65534 names
	// would have the next one numbered 0xFFFE, which in the grid means "part of the feature so many
	// rows and columns back": 0x4246BE steps back by the cell's own bytes, and out of the grid. Each
	// feature is added once, whatever asks for it, so this leaves room for 32000 different ones. (Feature
	// files that define more than that are their archive's fault, not the map's, and out of reach here.) The
	// maps surveyed carry at most 196 names.
	const std::uint32_t kMaxNames = 0x8000;

	// TntGuard gives this one too, before it allocates.
	const char* const kTooShort = "it is too short to be a map";

	inline std::uint32_t Read32(const std::uint8_t* at)
	{
		std::uint32_t v;
		std::memcpy(&v, at, 4);
		return v;
	}
	inline std::uint32_t Read16(const std::uint8_t* at) { return at[0] | (at[1] << 8); }
	inline void Write16(std::uint8_t* at, std::uint32_t v)
	{
		at[0] = static_cast<std::uint8_t>(v);
		at[1] = static_cast<std::uint8_t>(v >> 8);
	}

	struct Span
	{
		std::uint64_t from, length;
		bool Inside(std::uint32_t size) const { return from + length <= size; }
		// An empty span meets nothing: a file with no features has a name table the engine never
		// reads, wherever its offset points.
		bool Meets(const Span& o) const
		{
			return length && o.length && from < o.from + o.length && o.from < from + length;
		}
	};

	// Null `refused`: the file may be loaded. The counts are what Check() mended in it. Nothing
	// mended changes what the simulation does: the tile map and the picture are drawn, never walked,
	// and a name the feature files lack stops the load in the engine either way. So a mended map and
	// an unmended one play the same game, and a player on an older build is not out of step.
	struct Result
	{
		const char* refused;
		std::uint32_t tiles, names;
		bool picture;
		bool Mended() const { return tiles || names || picture; }
	};

	// What Validate() read out of the header, for the mending pass.
	struct Layout
	{
		bool v2;
		std::uint32_t tileEntries, cells, cellBytes, tileCount, nameCount;
		Span tileMap, cellMap, names;
		bool overlaps;                 // only matters where Mend() is about to write
	};

	// The built-in minimap's size, as 0x466780 works it out: the longer axis of the scrollable map
	// is 126 pixels. A map long enough beside its width scales its short axis to nothing, which
	// Validate() refuses.
	inline void RadarSize(std::uint32_t width, std::uint32_t height, std::uint32_t& w, std::uint32_t& h)
	{
		// Width 2 by height 8 leaves both extents 0. Validate()'s floor comes first, so the engine is
		// never reached with it, but this and PictureFits() are public: do not divide by zero here.
		if (width * 16 <= 0x20u || height * 16 <= 0x80u) { w = h = 0; return; }
		const std::uint32_t x = width * 16 - 0x20, y = height * 16 - 0x80;
		w = x < y ? x * 126 / y : 126;
		h = x < y ? 126 : y * 126 / x;
	}

	// A size whose derived sizes all work out: the one rule for the load and for the menu's picture.
	//
	// A map about 126 times longer than it is wide, its margins taken off, has a radar with a side
	// of 0. The engine's own two routines take that (0x4C69F0, 0x4B95A0); TADR does not. CMapRect
	// (maprect.cpp) works out the same size, asks DirectDraw for a surface of 0 pixels, and paints on
	// the null it gets back, so 16 x 1800 and 4 x 2040 crash the load. Every release does that, so
	// such a map is refused here rather than mended there. With a side of 1 it plays: 16 x 1772 and
	// 2040 x 25, the megamap opened in both.
	inline bool Holdable(std::uint32_t width, std::uint32_t height)
	{
		return width >= kMinWidth && height >= kMinHeight && width <= kMaxCells && height <= kMaxCells;
	}
	inline bool Drawable(std::uint32_t width, std::uint32_t height)
	{
		std::uint32_t w, h;
		RadarSize(width, height, w, h);
		return w && h;
	}

	// The stored minimap picture, {u32 w, u32 h, pixels}, is whole and large enough for 0x4B95A0,
	// which shrinks it two to one and reads twice the minimap's size whatever the picture's is.
	// Only for a file whose header Validate() has already accepted.
	//
	// radarWidth and radarHeight are the extents of the map that will draw the radar. For a
	// replacement that is the map already loaded, not the one in this file: SwapTNT takes every size
	// it uses from TNTMemStruct and never updates them (TileMapSize, MapExtensions.pas).
	inline bool PictureFits(const std::uint8_t* file, std::uint32_t size,
		std::uint32_t radarWidth, std::uint32_t radarHeight)
	{
		const bool v2 = Read32(file) == kVersion2;
		const std::uint64_t at = Read32(file + OffPicture(v2));
		if (at + 8 > size)
			return false;
		const std::uint32_t w = Read32(file + at), h = Read32(file + at + 4);
		std::uint32_t radarW, radarH;
		RadarSize(radarWidth, radarHeight, radarW, radarH);
		return w >= radarW * 2 && h >= radarH * 2 && w <= kMaxPicture && h <= kMaxPicture
			&& at + 8 + static_cast<std::uint64_t>(w) * h <= size;
	}

	// Everything that would take LoadMap 0x483610, or TADR's megamap, outside the file or outside
	// the blocks they size from it: the reason to refuse, or null. The file is const, so a refused
	// file is left exactly as it was read -- the one thing the two passes must not get wrong.
	inline const char* Validate(const std::uint8_t* file, std::uint32_t size, Layout& out)
	{
		if (size < kHeader)
			return kTooShort;

		const std::uint32_t version = Read32(file);
		if (version != kVersion1 && version != kVersion2)
			return "it is not a version of map the game knows";
		out.v2 = version == kVersion2;

		const std::uint32_t width = Read32(file + kOffWidth), height = Read32(file + kOffHeight);
		if (!Holdable(width, height))
			return "its size is not one the game can hold";
		if (!Drawable(width, height))
			return "its shape is not one the game can draw";

		out.tileCount = Read32(file + kOffTileCount);
		out.nameCount = Read32(file + kOffNameCount);
		// The tiles have no ceiling: the span check below caps them at what the file carries, and one
		// past what 16 bits can name is loaded and never used.
		if (out.tileCount == 0)
			return "its number of tiles is not valid";
		if (out.nameCount > kMaxNames)
			return "it names more features than the game can number";

		// Two cells to a tile, each axis rounded down, as the engine sizes its copy (0x483950).
		out.tileEntries = (width / 2) * (height / 2);
		out.cells = width * height;
		out.cellBytes = out.v2 ? 4 : 8;
		const Span header = { 0, kHeader };
		const Span tiles = { Read32(file + kOffTiles), static_cast<std::uint64_t>(out.tileCount) * kTileBytes };
		out.tileMap = Span{ Read32(file + kOffTileMap), static_cast<std::uint64_t>(out.tileEntries) * 2 };
		out.cellMap = Span{ Read32(file + kOffCells), static_cast<std::uint64_t>(out.cells) * out.cellBytes };
		out.names = Span{ Read32(file + kOffNames), static_cast<std::uint64_t>(out.nameCount) * kNameRecord };
		if (!out.tileMap.Inside(size) || !out.cellMap.Inside(size) || !tiles.Inside(size)
			|| (out.nameCount && !out.names.Inside(size)))
			return "a part of it lies outside the file";
		// Overlap among the parts that get mended is recorded, not refused: the engine reads
		// overlapping sections without complaint, so a file that needs no mending is none of our
		// business. Mend() refuses only when it is actually about to write, where one repair could
		// undo a value already checked. The tiles and the picture are left out because nothing
		// writes to them -- they are read, never mended -- so being inside the file is all they need.
		out.overlaps = out.tileMap.Meets(header) || out.cellMap.Meets(header)
			|| out.tileMap.Meets(out.cellMap) || out.names.Meets(header)
			|| out.names.Meets(out.tileMap) || out.names.Meets(out.cellMap);

		// 0x423C50 indexes the feature definitions with a cell's feature, never comparing it with
		// the count. Refused rather than mended: it is the one fault whose repair would change which
		// features spawn, and so what the simulation does (see Result).
		const std::uint32_t marker = FirstMarker(out.v2);
		const std::uint8_t* at = file + out.cellMap.from;
		for (std::uint32_t n = out.cells; n; --n, at += out.cellBytes)
		{
			const std::uint32_t feature = out.v2 ? Read16(at + 1) : at[2];
			if (feature < marker && feature >= out.nameCount)
				return "it places a feature it does not carry";
		}
		return nullptr;
	}

	// Whether Mend() would write anything at all. Only asked of a file whose mended parts overlap,
	// where a repair in one could undo a value already checked in another.
	inline bool NeedsMending(const std::uint8_t* file, std::uint32_t size, const Layout& l)
	{
		const std::uint8_t* at = file + l.tileMap.from;
		for (std::uint32_t n = l.tileEntries; n; --n, at += 2)
			if (Read16(at) >= l.tileCount)
				return true;
		if (l.nameCount)
		{
			at = file + l.names.from;
			for (std::uint32_t n = l.nameCount; n; --n, at += kNameRecord)
				if (!std::memchr(at + 4, 0, kNameRecord - 4))
					return true;
		}
		return (file[OffFlags(l.v2)] & 1)
			&& !PictureFits(file, size, Read32(file + kOffWidth), Read32(file + kOffHeight));
	}

	// Puts right the single values the engine would read harmlessly but out of range, each with a
	// value the engine itself has for it, so that maps people may be playing today still load:
	//   - a tile the set lacks is tile 0, as the engine's own minimap build takes it (0x46690D);
	//   - a name that fills its 128 bytes ends at the 127th: 0x4224B0 formats it into 256 bytes of
	//     stack, with no bound, when no feature file has it (0x422512);
	//   - a picture that does not fit is dropped, and the engine draws its minimap from the tiles.
	// Only for a file Validate() passed.
	inline Result Mend(std::uint8_t* file, std::uint32_t size, const Layout& l)
	{
		Result r = {};
		if (l.overlaps && NeedsMending(file, size, l))
		{
			r.refused = "parts of it overlap, and parts of it need putting right";
			return r;
		}
		std::uint8_t* at = file + l.tileMap.from;
		for (std::uint32_t n = l.tileEntries; n; --n, at += 2)
			if (Read16(at) >= l.tileCount)
			{
				Write16(at, 0);
				++r.tiles;
			}

		// Only once there is a table: with no names its offset was never checked, and forming a
		// pointer from it would be undefined even though nothing would read it.
		if (l.nameCount)
		{
			at = file + l.names.from;
			for (std::uint32_t n = l.nameCount; n; --n, at += kNameRecord)
				if (!std::memchr(at + 4, 0, kNameRecord - 4))
				{
					at[kNameRecord - 1] = 0;
					++r.names;
				}
		}

		std::uint8_t& flags = file[OffFlags(l.v2)];
		if ((flags & 1) && !PictureFits(file, size, Read32(file + kOffWidth), Read32(file + kOffHeight)))
		{
			flags &= ~1;
			r.picture = true;
		}
		return r;
	}

	// Refuses a file the engine could not read safely, and otherwise mends what it can.
	inline Result Check(std::uint8_t* file, std::uint32_t size)
	{
		Layout layout = {};
		Result refused = {};
		refused.refused = Validate(file, size, layout);
		return refused.refused ? refused : Mend(file, size, layout);
	}

	// Whether the menus may show a map's stored picture in a box of boxWidth by boxHeight. They read
	// the file on their own, long before LoadMap does (0x4295B0, called from 0x444B24), as a version 2
	// whatever it says it is. `header` is its first kHeader bytes; `picture` the 8 at kOffPictureV2,
	// the picture's width and height.
	//
	// 0x4665D0 then scales the picture inside its own block: it copies the pixels out, gives the block
	// the box's size, clears that much of it and draws the copy back in, the map's shape kept. So the
	// block has to hold the box, and nothing in the engine asks: a picture of 1 x 1 is 1 byte, and
	// clearing a 125 x 125 box writes 15624 past it. The shape is worked out by dividing by the map's
	// longer side less its margin, which a map of 2 x 8 makes 0.
	inline bool PreviewFits(const std::uint8_t* header, const std::uint8_t* picture, std::uint32_t size,
		int boxWidth, int boxHeight)
	{
		const std::uint32_t width = Read32(header + kOffWidth), height = Read32(header + kOffHeight);
		const std::uint32_t w = Read32(picture), h = Read32(picture + 4);
		if (!Holdable(width, height) || !Drawable(width, height)
			|| boxWidth <= 0 || boxHeight <= 0 || w > kMaxPicture || h > kMaxPicture)
			return false;
		const std::uint64_t pixels = static_cast<std::uint64_t>(w) * h;
		if (pixels < static_cast<std::uint64_t>(boxWidth) * boxHeight
			|| static_cast<std::uint64_t>(Read32(header + kOffPictureV2)) + 8 + pixels > size)
			return false;
		// The part of the picture drawn has the map's shape, and its last row and column are one less:
		// with none at all they are -1, in front of the copy.
		const std::uint32_t x = width * 16 - 0x20, y = height * 16 - 0x80;
		return x >= y ? y * h / x != 0 : x * w / y != 0;
	}

	// Whether the checksum a lobby compares (0x4373A0) may be worked out from a version 2 file. It
	// reads the cells and the names by the header's word, each into a block of the size it asks for.
	// But it seeks to them first, and in a packed file a place past the end is taken (0x4BB733): the
	// read after it finds less than nothing left (0x4BB7F2), and copies that many bytes as an unsigned
	// count. Every file Check() passes passes here too.
	inline bool ChecksumFits(const std::uint8_t* header, std::uint32_t size)
	{
		const std::uint32_t width = Read32(header + kOffWidth), height = Read32(header + kOffHeight);
		const std::uint32_t count = Read32(header + kOffNameCount);
		if (!Holdable(width, height) || count > kMaxNames)
			return false;
		const Span cells = { Read32(header + kOffCells), static_cast<std::uint64_t>(width) * height * 4 };
		const Span names = { Read32(header + kOffNames), static_cast<std::uint64_t>(count) * kNameRecord };
		return cells.Inside(size) && (!count || names.Inside(size));
	}

	// For a file Check() passed that takes the place of the loaded map's. The recorder's SwapTNT
	// (MapExtensions.pas) reads it by the loaded map's size, as a version 2 -- a byte of height from
	// each 4-byte cell -- and rebuilds the radar from the stored picture whatever the flag says,
	// ending in InitRadar, which shrinks that picture two to one.
	inline bool Replaces(const std::uint8_t* file, std::uint32_t size, int width, int height)
	{
		// At least as large, not exactly: SwapTNT takes every size from the loaded map's TNTMemStruct
		// and copies out of this file, so a bigger file is read well within itself and only a
		// smaller one overruns. The picture is judged by the loaded map, which still owns the radar.
		if (size < kHeader
			|| Read32(file) != kVersion2
			|| Read32(file + kOffWidth) < static_cast<std::uint32_t>(width)
			|| Read32(file + kOffHeight) < static_cast<std::uint32_t>(height)
			|| !PictureFits(file, size, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)))
			return false;
		// SwapTNT sizes its copy of the tile map as width * height / 2 (TileMapSize, MapExtensions.pas, where
		// Pascal reads the expression left to right), and the engine sizes its own as
		// 2 * (width/2) * (height/2) (0x483950). The two agree on every even map, and differ by
		// height/2 when the width is odd, width/2 when the height is odd, and by both when both are,
		// so on an odd map SwapTNT reads past the span Validate() checked. The figure below is
		// computed, not read off that difference. Ask for the wider of the two readings rather than
		// leave this one reader out of what the file was promised to satisfy.
		const std::uint64_t swap = (static_cast<std::uint64_t>(width) * height) / 2;
		return Read32(file + kOffTileMap) + swap <= size;
	}
}
