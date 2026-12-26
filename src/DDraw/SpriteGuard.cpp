#include "config.h"

#if GAF_GUARD_ENABLE

#include "SpriteGuard.h"

#include <cstring>
#include <new>

#include "EngineFiles.h"
#include "GafFile.h"
#include "SitePatches.h"
#include "StockCode.h"
#include "iddrawsurface.h"
#include "Gaf.h"
#include "tafunctions.h"

namespace
{
	const DWORD VA_LOAD = 0x004B8C60u, VA_FIND = 0x004B8D40u, VA_FRAME = 0x004B7F30u;
	const DWORD VA_BANKS = 0x00429870u, kBanks = 0x624u;   // the loading of effects, cursors and the rest

	const StockRange kRelied[] = {
		{ VA_LOAD, 0x0D8u, 0x3AB68E8Au, "the loading of a picture file" },
		{ VA_FIND, 0x055u, 0xDD8B31D0u, "the search of a picture file" },
		{ VA_FRAME, 0x024u, 0x52F52BBDu, "the frame of a sequence" },
		{ 0x004D8E50u, 0x010u, 0x788F1600u, "the handler of missing memory" },
		{ VA_BANKS, kBanks, 0xF6474653u, "the sequences the game asks for" },
	};

	typedef void* (__cdecl *ReallocFn)(void* block, const char* tag, DWORD size);
	typedef GAFSequence* (__stdcall *FindFn)(void* gaf, const char* name);
	const ReallocFn EngineRealloc = reinterpret_cast<ReallocFn>(0x004D84A0u);
	const FindFn EngineFind = reinterpret_cast<FindFn>(VA_FIND);

	SitePatches g_patches;

	BYTE g_clear;
	GAFFrame g_blankFrame = { 1, 1, 0, 0, 0, 0, 0, 0, &g_clear, 0 };
	GAFSequence g_blank = { 1, 0, 0, {}, { { &g_blankFrame, 1 } } };

	// ---- the file ----

	// Makes the file ready for the game, in its block or another. False, or a bad_alloc, when there is no memory.
	bool Ready(BYTE*& file, DWORD size, const char* path, bool raw)
	{
		const GafFile::Result result = GafFile::Checker(file, size, raw).Run();
		if (result.Mended())
			IDDrawSurface::OutptFmtTxt("[SpriteGuard] %s is damaged: %u sequences left out or cut short, %u frames made clear, %u names cut",
				path, result.sequences, result.frames, result.names);
		if (result.end > size)
		{
			const MayLackMemory may;
			BYTE* const larger = static_cast<BYTE*>(EngineRealloc(file, "GAF file", result.end + 2));   // as FileRoom in ArchiveGuard.cpp
			if (!larger)
				return false;
			file = larger;
			std::memset(file + size, 0, result.end - size);
			GafFile::PutBlank(file, result);
		}
		GafFile::Relocate(file, result.end, reinterpret_cast<DWORD>(file));
		return true;
	}

	void* Load(char* path, bool raw)
	{
		int read = 0;
		BYTE* file = EngineReadFile(path, &read);
		if (!file)                                // there is none, or it is empty: the caller's matter
			return nullptr;
		const DWORD size = read;
		if (size < GafFile::kHeader)
		{
			// A file without sequences: without a file at all, the game would stop for some (0x429778).
			IDDrawSurface::OutptFmtTxt("[SpriteGuard] %s is too short to hold any picture", path);
			file = static_cast<BYTE*>(EngineRealloc(file, "GAF file", GafFile::kHeader));
			std::memset(file, 0, GafFile::kHeader);
			return file;
		}

		try
		{
			if (Ready(file, size, path, raw))
				return file;
		}
		catch (const std::bad_alloc&) {}
		IDDrawSurface::OutptFmtTxt("[SpriteGuard] %s is too large to check in the memory there is, and counts as missing", path);
		EngineFree(file);
		return nullptr;
	}

	// The cursor and what is under it are kept in three blocks of this many bytes (0x4C2C06).
	const int kCursorPixels = 0x640;

	// A cursor, or the megamap's icon of a path, as the game asks for it. Not each of the file's: the game's own has
	// one it never uses, which is too large ("cursorprotect", 51 by 51).
	void MendCursor(GAFSequence* sequence, const char* name, bool cursor)
	{
		const bool stuck = GafFile::NeverEnds(reinterpret_cast<const BYTE*>(sequence));
		int cleared = 0, durations = 0;
		for (int i = 0; i < sequence->Frames; ++i)
		{
			GAFENTRY& each = sequence->PtrFrameAry[i];
			if (cursor && each.PtrFrame->Width * each.PtrFrame->Height > kCursorPixels)
			{
				each.PtrFrame = &g_blankFrame;
				++cleared;
			}
			if (stuck && each.Animated != 1)
			{
				each.Animated = 1;
				++durations;
			}
		}
		// The megamap divides by the first duration, the word after it included.
		int& first = sequence->PtrFrameAry[0].Animated;
		if (first <= 0 || first > 0xFFFF)
		{
			first = (first & 0xFFFF) ? (first & 0xFFFF) : 1;
			++durations;
		}
		if (cleared || durations)
			IDDrawSurface::OutptFmtTxt("[SpriteGuard] %s is damaged: %d frames too big for a cursor made clear, %d durations mended", name, cleared, durations);
	}

	void* __stdcall LoadGaf(char* path)
	{
		const char* const slash = std::strrchr(path, '\\');
		const char* const name = slash ? slash + 1 : path;
		// The game's own name for the masks of sight, which it reads uncompressed too (0x481CB4).
		return Load(path, _stricmp(name, "vismasks.gaf") == 0);
	}
	void* __stdcall LoadTextures(char* path) { return Load(path, true); }

	// Text is drawn with the first sequence of a font, one frame for each character, and its height is
	// that of the 'I', never tested (0x4A1C27 and forty others).
	void* __stdcall LoadFont(char* path)
	{
		struct Font { int signature; short count, unused; int zero; GAFSequence* first; GAFSequence letters; GAFENTRY rest[255]; };

		void* const file = LoadGaf(path);
		const Font* const loaded = static_cast<const Font*>(file);
		const GAFSequence* const given = loaded && loaded->count > 0 ? loaded->first : nullptr;
		if (given && given->Frames > 'I')
			return file;

		IDDrawSurface::OutptFmtTxt("[SpriteGuard] the font %s lacks letters: they are left clear", path);
		Font* const font = static_cast<Font*>(EngineAlloc("GAF file", sizeof(Font)));
		std::memset(font, 0, sizeof(Font));
		font->count = 1;
		font->first = &font->letters;
		font->letters.Frames = 256;
		for (int i = 0; i < 256; ++i)             // what there is stays in the file's own block
			font->letters.PtrFrameAry[i] = given && i < given->Frames ? given->PtrFrameAry[i] : g_blank.PtrFrameAry[0];
		return font;
	}

	// ---- what is asked of it ----

	// One for each player's colour, taken by the number of the colour without a test (0x467C24).
	const int kColours = 10;
	struct Colours { const char* name; GAFSequence sequence; GAFENTRY rest[kColours - 1]; };
	Colours g_colours[] = { { "32xlogos" }, { "radlogo" }, { "nuclogo" } };

	GAFSequence* Coloured(GAFSequence* sequence, const char* name)
	{
		for (Colours& each : g_colours)
			if (_stricmp(each.name, name) == 0 && sequence->Frames < kColours)
			{
				std::memcpy(&each.sequence, sequence, offsetof(GAFSequence, PtrFrameAry));
				for (int i = 0; i < kColours; ++i)
					each.sequence.PtrFrameAry[i] = i < sequence->Frames ? sequence->PtrFrameAry[i] : g_blank.PtrFrameAry[0];
				each.sequence.Frames = kColours;
				return &each.sequence;
			}
		return sequence;
	}

	// For what the engine uses without a test.
	GAFSequence* __stdcall Named(void* gaf, const char* name)
	{
		GAFSequence* const sequence = EngineFind(gaf, name);
		const bool cursor = _strnicmp(name, "cursor", 6) == 0;
		if (sequence && (cursor || _stricmp(name, "pathicon") == 0))      // the dots of a route, no cursor, but timed as one
			MendCursor(sequence, name, cursor);
		return Coloured(sequence ? sequence : &g_blank, name);
	}

	GAFFrame* __stdcall FrameOrBlank(const GAFSequence* sequence, int index)
	{
		return sequence && index >= 0 && index < sequence->Frames ? sequence->PtrFrameAry[index].PtrFrame : &g_blankFrame;
	}

	const struct { DWORD at, stock; const void* to; } kCalls[] = {
		{ 0x0042A4FFu, VA_LOAD, &LoadTextures }, { 0x004318E4u, VA_LOAD, &LoadTextures },   // textures, logos
		{ 0x004AEE51u, VA_LOAD, &LoadFont },
		{ 0x00431906u, VA_FIND, &Named },                                                   // 32xlogos
		{ 0x004783B4u, VA_FIND, &Named }, { 0x004783E7u, VA_FIND, &Named },                 // Side0, Side1
		{ 0x0046001Bu, VA_FRAME, &FrameOrBlank }, { 0x004679EBu, VA_FRAME, &FrameOrBlank }, // LIGHTBAR
		{ 0x00498748u, VA_FRAME, &FrameOrBlank },
		{ 0x00478B0Au, VA_FRAME, &FrameOrBlank },                                           // Panmask
		{ 0x004A26E7u, VA_FRAME, &FrameOrBlank }, { 0x004A271Au, VA_FRAME, &FrameOrBlank }, // a slider drawn
		{ 0x004A276Eu, VA_FRAME, &FrameOrBlank }, { 0x004A27A7u, VA_FRAME, &FrameOrBlank },
		{ 0x004A2843u, VA_FRAME, &FrameOrBlank }, { 0x004A28AFu, VA_FRAME, &FrameOrBlank },
		{ 0x004A28F5u, VA_FRAME, &FrameOrBlank }, { 0x004A292Bu, VA_FRAME, &FrameOrBlank },
		{ 0x004A2979u, VA_FRAME, &FrameOrBlank }, { 0x004A29B4u, VA_FRAME, &FrameOrBlank },
		{ 0x004A86F2u, VA_FRAME, &FrameOrBlank }, { 0x004A87E1u, VA_FRAME, &FrameOrBlank }, // a slider loaded
		{ 0x004A8883u, VA_FRAME, &FrameOrBlank }, { 0x004A88D1u, VA_FRAME, &FrameOrBlank },
		{ 0x004A891Fu, VA_FRAME, &FrameOrBlank },
	};
}

namespace SpriteGuard
{
	void Install()
	{
		if (!g_patches.Ready("[SpriteGuard]", kRelied, "a damaged picture file"))
			return;
		for (const auto& each : kCalls)
			if (!StockCode::CallsTo(each.at, each.stock))
			{
				IDDrawSurface::OutptFmtTxt("[SpriteGuard] DISABLED: the call at 0x%06X is not the stock code; a damaged picture file can still crash the game", each.at);
				return;
			}

		g_patches.Jump(VA_LOAD, &LoadGaf);
		for (const auto& each : kCalls)
			g_patches.Call(each.at, each.to);
		int named = 0;
		for (DWORD at = VA_BANKS; at + 5 <= VA_BANKS + kBanks; ++at)
			if (StockCode::CallsTo(at, VA_FIND))
			{
				g_patches.Call(at, &Named);
				++named;
				at += 4;
			}
		if (!g_patches.Placed("[SpriteGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[SpriteGuard] installed: picture files are checked as they are loaded (0x4B8C60, 0x42A4FF, 0x4318E4, 0x4AEE51), and what the game takes from them is there (%d names in 0x4298A1..0x429E89, 0x431906, 0x4783B4, 0x4783E7; frames at 0x46001B, 0x4679EB, 0x478B0A, 0x498748, 0x4A26E7..0x4A29B4, 0x4A86F2..0x4A891F)", named);
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
