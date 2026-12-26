#include "config.h"

#if PCX_GUARD_ENABLE

#include "PictureGuard.h"

#include <cstring>
#include <vector>

#include "EngineFiles.h"
#include "PcxFile.h"
#include "SitePatches.h"
#include "TellOnce.h"
#include "iddrawsurface.h"
#include "PCX.H"
#include "tafunctions.h"

namespace
{
	// What is replaced, what it called, and the two callers that end the game without a picture.
	const StockRange kRelied[] = {
		{ 0x004CAF30u, 0x14Eu, 0x5779A09Fu, "the load of a picture" },
		{ 0x004CB080u, 0x0EBu, 0x81D58C49u, "the load of a palette" },
		{ 0x004CAA40u, 0x1FAu, 0xE90A076Du, "the reader of a picture" },
		{ 0x004C69F0u, 0x069u, 0xD1BC9634u, "the maker of a surface" },
		{ 0x004292B0u, 0x025u, 0x8F439525u, "the load of a screen" },
		{ 0x00429330u, 0x0AAu, 0xB982C0D0u, "the load of a palette by name" },
		{ 0x00425B80u, 0x1F1u, 0xDEB23802u, "the sparks of the main menu" },
	};

	SitePatches g_patches;

	typedef OFFSCREEN* (__stdcall *SurfaceFn)(const char* tag, int width, int height);
	const SurfaceFn EngineSurface = reinterpret_cast<SurfaceFn>(0x004C69F0u);

	void Tell(const char* path, const char* what)
	{
		static TellOnce told;
		if (told.First(path))
			IDDrawSurface::OutptFmtTxt("[PictureGuard] %.200s is damaged: %s", path, what);
	}

	// The 256 colours of a file, or the game's when it has none: red, green, blue and 0 each.
	void FillPalette(const char* path, const std::vector<BYTE>& bytes, PALETTEENTRY* palette)
	{
		const BYTE* colour = PcxFile::Palette(bytes.data(), bytes.size());
		if (!colour)
		{
			Tell(path, "it has no palette, and is given the game's");
			std::memcpy(palette, TAPalette, 256 * sizeof(PALETTEENTRY));
			return;
		}
		for (int i = 0; i < 256; ++i, colour += 3)
			palette[i] = PALETTEENTRY{ colour[0], colour[1], colour[2], 0 };
	}

	// For 0x4CAF30. Null for a picture that is not there.
	OFFSCREEN* __stdcall LoadPicture(const char* path, PALETTEENTRY* palette)
	{
		std::vector<BYTE> bytes;
		if (!ReadWhole(path, bytes))
			return nullptr;
		PcxFile::Size size;
		if (!PcxFile::Known(bytes.data(), bytes.size()) || !PcxFile::Fits(bytes.data(), bytes.size(), size))
		{
			Tell(path, "it is no picture, or not of the size it gives, and is not used");
			return nullptr;
		}
		const size_t count = static_cast<size_t>(size.width) * size.height;
		// With two rows more than it has: a unit's in the battle room is drawn from the pixel (1, 1), whatever its size
		// (0x4A2137). The engine writes to the surface with no look at whether there was memory for it (0x4C6A14).
		const size_t taken = count + 2 * size.width;
		void* const room = AllocOrNull(path, taken + sizeof(OFFSCREEN));
		if (!room)
		{
			Tell(path, "there is no memory for a picture of its size, and it is not used");
			return nullptr;
		}
		EngineFree(room);
		OFFSCREEN* const surface = EngineSurface(path, size.width, size.height + 2);
		surface->Height = size.height;
		surface->ScreenRect.bottom = size.height - 1;
		BYTE* const pixels = static_cast<BYTE*>(surface->lpSurface);
		const size_t done = PcxFile::Pixels(bytes.data(), bytes.size(), size, true, pixels);
		std::memset(pixels + done, 0, taken - done);
		if (done < count)
			Tell(path, "it is cut short, and the rest of it is black");
		if (palette)
			FillPalette(path, bytes, palette);
		return surface;
	}

	// For 0x4CB080. 0 for a palette that is not there, at which its caller ends the game.
	int __stdcall LoadPalette(const char* path, PALETTEENTRY* palette)
	{
		std::vector<BYTE> bytes;
		if (!ReadWhole(path, bytes))
			return 0;
		if (!PcxFile::Known(bytes.data(), bytes.size()))
			bytes.clear();
		FillPalette(path, bytes, palette);
		return 1;
	}

	// For 0x4292BD, the load of a screen, whose caller ends the game without one.
	OFFSCREEN* __stdcall LoadScreen(const char* path, PALETTEENTRY* palette)
	{
		OFFSCREEN* surface = LoadPicture(path, palette);
		if (surface)
			return surface;
		const POPENTAFILE file = EngineOpen(path);
		if (!file)
			return nullptr;
		fclose_HPI(file);
		const int width = 640, height = 480;               // the menus' own size
		surface = EngineSurface(path, width, height);
		std::memset(surface->lpSurface, 0, width * height);
		if (palette)
			std::memcpy(palette, TAPalette, 256 * sizeof(PALETTEENTRY));
		return surface;
	}

	bool HoldsMenu(const OFFSCREEN* surface)
	{
		return surface && static_cast<long long>(surface->Width) * surface->Height >= 640 * 480;
	}

	// The picture behind the main menu, which its sparks (0x425B80) read, or null for no sparks: they are
	// drawn at any of 640 by 480 places, on the menu and from the picture, whatever size each is.
	const OFFSCREEN* __stdcall SparksPicture(const GUIMEMSTRUCT* menu)
	{
		const OFFSCREEN* const window = reinterpret_cast<const OFFSCREEN*>(menu->ControlsAry->OFFSCREEN_p);
		return HoldsMenu(menu->Background) && HoldsMenu(window) ? menu->Background : nullptr;
	}

	// For the 5 bytes at 0x425B8F: eax the menu, which stays; ebx is 0. The picture in ecx, compared with 0.
	__declspec(naked) void SparksStub()
	{
		__asm
		{
			push  eax
			push  eax
			call  SparksPicture
			mov   ecx, eax
			pop   eax
			cmp   ecx, ebx
			ret
		}
	}
}

namespace PictureGuard
{
	void Install()
	{
		if (!g_patches.Ready("[PictureGuard]", kRelied, "a damaged picture"))
			return;
		g_patches.Jump(0x004CAF30u, &LoadPicture);
		g_patches.Jump(0x004CB080u, &LoadPalette);
		g_patches.Call(0x004292BDu, &LoadScreen);
		g_patches.Call(0x00425B8Fu, &SparksStub);
		if (!g_patches.Placed("[PictureGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[PictureGuard] installed: a PCX picture is read no further than its file (0x4CAF30, 0x4CB080, 0x4292BD, 0x425B8F)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
