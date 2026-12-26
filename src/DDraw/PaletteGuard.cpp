#include "config.h"

#if PALETTE_GUARD_ENABLE

#include "PaletteGuard.h"

#include <cstring>

#include "EngineFiles.h"
#include "PaletteFile.h"
#include "SitePatches.h"
#include "TellOnce.h"
#include "iddrawsurface.h"
#include "PCX.H"
#include "tafunctions.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x00429330u, 0x136u, 0xCB18F07Fu, "the load of the game's palette, whose branch for a file is ours" },
		{ 0x0042A400u, 0x032u, 0x130CC9C8u, "the copy of the game's palette" },
		{ 0x0042E140u, 0x1B0u, 0xF60A50D0u, "the loads of the colour tables" },
		{ 0x004BAAD0u, 0x08Bu, 0x3E407EBFu, "the copies of the colour tables" },
		{ 0x004BA750u, 0x126u, 0x417C9E90u, "the making of the alpha table" },
		{ 0x004BADF0u, 0x13Du, 0x80D3DED7u, "the making of the shade table" },
		{ 0x004BABD0u, 0x151u, 0x206CD47Eu, "the making of the light table" },
		{ 0x00491382u, 0x046u, 0x8FFD8EA8u, "the calls of the colour tables' loads, with the game's palette" },
		{ 0x0049810Eu, 0x048u, 0xBDE91DC2u, "a battle's read of the menus' palette" },
		{ 0x004AC7D0u, 0x023u, 0xFD5AA481u, "the copy of the menus' palette" },
		{ 0x004264E8u, 0x01Au, 0x1C069E7Eu, "the reading of the menus' palette" },
		{ 0x004B6290u, 0x02Eu, 0x587F9CEEu, "the box that ends the game" },
	};

	typedef BYTE* (__stdcall *MakeTableFn)(const BYTE* palette);         // the live table, or null when unused
	typedef BYTE* (__stdcall *LoadPaletteFn)(const char* name);
	const MakeTableFn EngineMakeAlpha = reinterpret_cast<MakeTableFn>(0x004BA750u);
	const MakeTableFn EngineMakeShade = reinterpret_cast<MakeTableFn>(0x004BADF0u);
	const MakeTableFn EngineMakeLight = reinterpret_cast<MakeTableFn>(0x004BABD0u);
	const LoadPaletteFn EngineLoadPalette = reinterpret_cast<LoadPaletteFn>(0x00429330u);

	SitePatches g_patches;

	// In TA's main block: the game's palette (0x42A415) and the menus' one (0x4AC7DE).
	const BYTE* GamePalette() { return reinterpret_cast<const BYTE*>((*TAmainStruct_PtrPtr)->WorldPalette); }
	const BYTE* MenuPalette() { return (*TAmainStruct_PtrPtr)->desktopGUI.MenuPalette; }

	void Tell(const char* path, const char* what)
	{
		static TellOnce told;
		if (told.First(path))
			IDDrawSurface::OutptFmtTxt("[PaletteGuard] %.200s is damaged: %s", path, what);
	}

	// What was read, or, when it is short of `size` bytes, a block of `size` that is `fallback` under it, or 0
	// without one. Null only when nothing was read and there is no fallback.
	BYTE* Mended(const char* path, BYTE* read, int got, DWORD size, const BYTE* fallback)
	{
		if (read && got >= static_cast<int>(size))
			return read;
		if (!read && !fallback)
			return nullptr;
		BYTE* const block = static_cast<BYTE*>(EngineAlloc("palette", size));
		if (fallback)
			std::memcpy(block, fallback, size);
		else
			std::memset(block, 0, size);
		if (read)
		{
			PaletteFile::Overlay(read, got > 0 ? got : 0, block, size);
			EngineFree(read);
			Tell(path, fallback ? "it is short, and the colours it lacks are the game's own" : "it is short, and what it lacks is 0");
		}
		else
			Tell(path, "it cannot be read, and the game's own colours are used");
		return block;
	}

	// A whole palette, of which the engine copies 0x400 bytes with no look at how much was read. One that cannot be
	// read ends the game, as the engine does for the game's own (0x429389).
	BYTE* ReadPalette(const char* path, const BYTE* fallback)
	{
		int got = 0;
		BYTE* const read = EngineReadFile(path, &got);
		if (!read)
			EngineFatal(path);
		return Mended(path, read, got, PaletteFile::kPalette, fallback);
	}

	// For the call of 0x429330 at 0x42A407, which copies 0x400 bytes from what it gives (0x42A420). Its branch for a
	// palette file (0x429330..0x42939B), with the size; one that is not there is the engine's, from a picture.
	BYTE* __stdcall LoadGamePalette(const char* name)
	{
		char path[0x100];
		EnginePath(path, "palettes", name, "PAL");
		if (EngineLength(path) == 0)
			return EngineLoadPalette(name);
		return ReadPalette(path, reinterpret_cast<const BYTE*>(TAPalette));   // GamePalette() is what this fills
	}

	// For the calls of 0x4BBE50 in the loads of the tables, made only when the file is there (0x42E16C). The
	// engine copies the table's size from what is read (0x4BAAD0, 0x4BAB00, 0x4BAB30), then frees it.
	BYTE* ReadTable(const char* path, DWORD size, MakeTableFn make)
	{
		int got = 0;
		BYTE* const read = EngineReadFile(path, &got);
		if (read && got >= static_cast<int>(size))
			return read;
		const BYTE* const made = make(GamePalette());   // what 0x42E1AD, 0x42E23D, 0x42E2CD do without a file
		BYTE* const block = Mended(path, read, got, size, made);
		if (block)
			return block;
		return static_cast<BYTE*>(std::memset(EngineAlloc("palette", size), 0, size));   // unused: the table is off
	}

	BYTE* __stdcall ReadAlpha(const char* path, int*) { return ReadTable(path, PaletteFile::kAlpha, EngineMakeAlpha); }
	BYTE* __stdcall ReadShade(const char* path, int*) { return ReadTable(path, PaletteFile::kShade, EngineMakeShade); }
	BYTE* __stdcall ReadLight(const char* path, int*) { return ReadTable(path, PaletteFile::kLight, EngineMakeLight); }

	// For 0x4264EF, when the game starts (0x42651A). There is no palette yet to take the colours it lacks from: they are 0.
	BYTE* __stdcall ReadFirstMenuPalette(const char* path, int*) { return ReadPalette(path, nullptr); }

	// For 0x49812E: each battle's loading screen reads it again (0x4AC7F1), with no look even at whether it was read.
	BYTE* __stdcall ReadBattleMenuPalette(const char* path, int*) { return ReadPalette(path, MenuPalette()); }
}

namespace PaletteGuard
{
	void Install()
	{
		if (!g_patches.Ready("[PaletteGuard]", kRelied, "a short palette or colour table"))
			return;
		g_patches.Call(0x0042A407u, &LoadGamePalette);
		g_patches.Call(0x0042E175u, &ReadAlpha);
		g_patches.Call(0x0042E205u, &ReadShade);
		g_patches.Call(0x0042E295u, &ReadLight);
		g_patches.Call(0x004264EFu, &ReadFirstMenuPalette);
		g_patches.Call(0x0049812Eu, &ReadBattleMenuPalette);
		if (!g_patches.Placed("[PaletteGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[PaletteGuard] installed: a palette or colour table is read no further than its file (0x4264EF, 0x42A407, 0x42E175, 0x42E205, 0x42E295, 0x49812E)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
