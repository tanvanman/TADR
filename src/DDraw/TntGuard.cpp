#include "config.h"

#if TNT_GUARD_ENABLE

#include "TntGuard.h"

#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <memory>

#include "FunctionPatch.h"
#include "TntFile.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "Gaf.h"
#include "tamem.h"
#include "tafunctions.h"
#include "taHPI.h"
#if HARDWARE_RENDERER_ENABLE
#include "ModelRenderer.h"
#endif

namespace
{
	const DWORD VA_LOAD_TNT_FILE = 0x00429660u;
	const DWORD VA_LOADMAP_CALL = 0x00483633u;     // LoadMap's call, the only one in the exe
	const DWORD VA_LOADMAP_RETURN = VA_LOADMAP_CALL + 5;
	const DWORD VA_LOAD_PREVIEW = 0x004295B0u;
	const DWORD VA_CHECKSUM_HEADER = 0x0043742Au;   // the checksum's read of the header, a call of 0x4BB7C0

	// The engine code this guard relies on without replacing it. TntFile.h's limits are not generic
	// hardening: each is a model of one of these instruction sequences, so a build whose arithmetic
	// differs from the one they were derived from must not be certified against them. The call at
	// 0x483633 is here too, since LoadTntFile() tells LoadMap's call from the recorder's by the
	// return address it pushes. Every one is byte-identical in the stock exe and in the Escalation,
	// ProTA, TA Zero, Twilight, Total Mayhem, gammata and TAF builds, so no mod loses the guard here.
	//
	// They are tested at Install(), and again at every map file loaded. TADR's own recorder
	// is a second DLL loaded after this one, and its MinimapExpand, not registered today (Plugins.pas),
	// would patch 0x466799 and 0x4833DC inside these ranges, so an install-time test alone could miss
	// it. The radar one matters most: MinimapExpand widens the radar past the 126 that RadarSize()
	// models, and the picture bound derived from it would then be too small for 0x4B95A0 to read within.
	const StockRange kRelied[] = {
		{ 0x00483633u, 0x005u, 0x6459DF98u, "LoadMap's call of the loader" },
		{ 0x0048369Bu, 0x105u, 0xA84E9968u, "the header's offsets, both versions" },
		{ 0x00483950u, 0x052u, 0x71536639u, "the tile map's and the grid's sizes" },
		// Less the three bytes at 0x483A75, 0x483AD3 and 0x483B31: the owner a map's feature is given, 10,
		// which no limit here depends on. ProTA's own dplayx.dll (its patch loader) makes it 11, for
		// TABugFix's DrawPlayer11DT to draw those features regardless of line of sight.
		{ 0x00483A3Eu, 0x037u, 0x84E33F5Au, "the cell walk, its strides and its markers" },
		{ 0x00483A76u, 0x05Du, 0x0485530Du, "the cell walk, its strides and its markers" },
		{ 0x00483AD4u, 0x05Du, 0x9940CBD2u, "the cell walk, its strides and its markers" },
		{ 0x00483B32u, 0x00Fu, 0xF8EBB64Du, "the cell walk, its strides and its markers" },
		{ 0x004833B0u, 0x042u, 0x07C70873u, "the scroll extents at 0x4833BF and 0x4833DA, which the "
			"radar's size and the border mask both come from" },
		{ 0x00482C7Eu, 0x022u, 0x0129492Cu, "the spatial hash's 16.16 rounding" },
		{ 0x00466780u, 0x062u, 0xE6FFEB18u, "the radar's size" },
		{ 0x004B8DA0u, 0x022u, 0xCF9F790Fu, "the stored picture's block" },
		{ 0x004B95A0u, 0x060u, 0x238309CCu, "the stored picture's two-to-one shrink" },
		{ 0x004224B5u, 0x093u, 0x1FF80385u, "the feature name's format on the stack, and its table's growth" },
		{ 0x004B7F90u, 0x041u, 0xC84769DFu, "the stored picture's copy by 16-bit sizes" },
		{ 0x004668EBu, 0x036u, 0xB0F8247Au, "the minimap built from the tiles, and its tile clamp" },
		{ 0x00423CBDu, 0x023u, 0xBBE833C1u, "the feature definition's index" },
		{ 0x004840DFu, 0x021u, 0x25564484u, "the tile's index" },
	};

	// The same for the menus' picture: TntFile::PreviewFits() models the scaling, and LoadPreview()
	// looks the box up as its one caller does. Tested at Install() only: the recorder patches none of it.
	const StockRange kPreviewRelied[] = {
		{ 0x00444ACEu, 0x085u, 0x7D339C3Eu, "the menu's call for a map's picture" },
		// Its two halves, either side of the call at 0x4666C0: TABugFix puts its own copy of the picture
		// there (CopyMapPreviewFrame), which moves the same width * height bytes as the stock one.
		{ 0x004665D0u, 0x0F0u, 0xED2F29D5u, "the scaling of a map's picture, up to its copy" },
		{ 0x004666C5u, 0x0B4u, 0x9AA2AA7Eu, "the scaling of a map's picture, from its copy on" },
		{ 0x004B8DA0u, 0x022u, 0xCF9F790Fu, "the stored picture's block" },
	};

	// And for the checksum, whose one call this replaces: the whole of the rest of it runs as it is.
	const StockRange kChecksumRelied[] = {
		{ 0x004373A0u, 0x1DDu, 0x052207BEu, "the map's checksum" },
	};

	// The read (0x4BB7C0), the close (0x4BB5D0) and the length (0x4BBD00) come from taHPI.h, whose
	// read and length this change retyped from unsigned to signed: both return -1 on failure, and
	// that -1 is one of the things this guard exists to catch. Only what taHPI.h does not name is
	// declared here: the open at 0x4BB5B0 (fopen_HPI there is 0x4BB2E0, a different entry), the
	// allocator and the fatal box. All six are reached by a rel32 inside kStock, so the fingerprint pins them.
	typedef POPENTAFILE (__stdcall *OpenFn)(const char* path);
	typedef void* (__cdecl *AllocFn)(const char* tag, DWORD bytes);
	typedef void (__stdcall *FatalFn)(const char* text);                // a message box, then exit(1)
	// The next three only the menus' picture needs; kPreviewRelied and kStockPreview pin them.
	typedef int (__stdcall *SeekFn)(POPENTAFILE file, DWORD at);
	typedef GAFFrame* (__stdcall *NewFrameFn)(const char* tag, DWORD width, DWORD height);   // null: no memory
	typedef _GUI0IDControl* (__stdcall *GadgetFn)(_GUI0IDControl* controls, const char* name);

	const OpenFn EngineOpen = reinterpret_cast<OpenFn>(0x004BB5B0u);
	const AllocFn EngineAlloc = reinterpret_cast<AllocFn>(0x004D83B0u);
	const FatalFn EngineFatal = reinterpret_cast<FatalFn>(0x004B6290u);
	const SeekFn EngineSeek = reinterpret_cast<SeekFn>(0x004BB710u);
	const NewFrameFn EngineNewFrame = reinterpret_cast<NewFrameFn>(0x004B8DA0u);
	const GadgetFn EngineGadget = reinterpret_cast<GadgetFn>(0x004A0280u);

	const BYTE kStock[0x97] = {
		0x51, 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x14, 0x57, 0x56, 0xE8, 0x41, 0x1F, 0x09, 0x00, 0x8B,
		0xF8, 0x85, 0xFF, 0x75, 0x06, 0x56, 0xE8, 0x15, 0xCC, 0x08, 0x00, 0x57, 0xE8, 0x7F, 0x26, 0x09,
		0x00, 0x8B, 0xC8, 0xB8, 0x67, 0x66, 0x66, 0x66, 0xF7, 0xE9, 0xC1, 0xFA, 0x02, 0x8B, 0xC2, 0x51,
		0xC1, 0xE8, 0x1F, 0x03, 0xD0, 0x56, 0x89, 0x4C, 0x24, 0x18, 0x89, 0x54, 0x24, 0x20, 0xE8, 0x0D,
		0xED, 0x0A, 0x00, 0x83, 0xC4, 0x08, 0x8B, 0xE8, 0x33, 0xF6, 0xBB, 0x09, 0x00, 0x00, 0x00, 0x8B,
		0x4C, 0x24, 0x18, 0x8D, 0x14, 0x2E, 0x51, 0x52, 0x57, 0xE8, 0x02, 0x21, 0x09, 0x00, 0x03, 0xF0,
		0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x88, 0x98, 0x70, 0x8D, 0x03, 0x00, 0x83, 0xC3, 0x09, 0x83, 0xFB,
		0x5A, 0x7E, 0xDC, 0x8B, 0x44, 0x24, 0x10, 0x3B, 0xF0, 0x7D, 0x0C, 0x2B, 0xC6, 0x03, 0xF5, 0x50,
		0x56, 0x57, 0xE8, 0xD9, 0x20, 0x09, 0x00, 0x57, 0xE8, 0xE3, 0x1E, 0x09, 0x00, 0x5F, 0x8B, 0xC5,
		0x5E, 0x5D, 0x5B, 0x59, 0xC2, 0x04, 0x00 };

	const BYTE kStockPreview[0xA8] = {
		0x8B, 0x44, 0x24, 0x04, 0x83, 0xEC, 0x4C, 0x56, 0x50, 0xE8, 0xF2, 0x1F, 0x09, 0x00, 0x8B, 0xF0,
		0x85, 0xF6, 0x75, 0x07, 0x5E, 0x83, 0xC4, 0x4C, 0xC2, 0x0C, 0x00, 0x57, 0x56, 0xE8, 0x2E, 0x27,
		0x09, 0x00, 0x8D, 0x4C, 0x24, 0x14, 0x6A, 0x40, 0x51, 0x56, 0xE8, 0xE1, 0x21, 0x09, 0x00, 0xF6,
		0x44, 0x24, 0x40, 0x01, 0x74, 0x44, 0x8B, 0x54, 0x24, 0x3C, 0x52, 0x56, 0xE8, 0x1F, 0x21, 0x09,
		0x00, 0x8D, 0x44, 0x24, 0x08, 0x6A, 0x08, 0x50, 0x56, 0xE8, 0xC2, 0x21, 0x09, 0x00, 0x8B, 0x4C,
		0x24, 0x0C, 0x8B, 0x54, 0x24, 0x08, 0x51, 0x52, 0x68, 0xAC, 0x33, 0x50, 0x00, 0xE8, 0x8E, 0xF7,
		0x08, 0x00, 0x8B, 0xF8, 0x8B, 0x44, 0x24, 0x08, 0x0F, 0xAF, 0x44, 0x24, 0x0C, 0x8B, 0x4F, 0x10,
		0x50, 0x51, 0x56, 0xE8, 0x98, 0x21, 0x09, 0x00, 0xEB, 0x02, 0x33, 0xFF, 0x8B, 0x4C, 0x24, 0x5C,
		0x85, 0xC9, 0x74, 0x14, 0x8B, 0x44, 0x24, 0x60, 0x85, 0xC0, 0x74, 0x0C, 0x8B, 0x54, 0x24, 0x18,
		0x89, 0x11, 0x8B, 0x4C, 0x24, 0x1C, 0x89, 0x08, 0x56, 0xE8, 0x82, 0x1F, 0x09, 0x00, 0x8B, 0xC7,
		0x5F, 0x5E, 0x83, 0xC4, 0x4C, 0xC2, 0x0C, 0x00 };

	FunctionPatch g_patch("[TntGuard]", VA_LOAD_TNT_FILE, kStock, sizeof(kStock));
	FunctionPatch g_previewPatch("[TntGuard]", VA_LOAD_PREVIEW, kStockPreview, sizeof(kStockPreview));

	// Stopping the game is the only honest answer: the callers take the returned block and read it
	// at once, with no test (LoadMap 0x483638, the recorder's SwapTNT), so returning null
	// would only move the crash. The engine answers an unknown TNT version the same way. The open
	// file is left as it is on purpose: the process does not come back from here.
	__declspec(noreturn) void Refuse(const char* path, const char* why)
	{
		IDDrawSurface::OutptFmtTxt("[TntGuard] %.200s refused: %s", path, why);
		char text[512];
		_snprintf_s(text, sizeof(text), _TRUNCATE,
			"The map file %.200s is damaged or unsafe, and was not loaded:\n%s.", path, why);
		EngineFatal(text);
		ExitProcess(1);   // EngineFatal does not return
	}

#if HARDWARE_RENDERER_ENABLE
	// Checks kRelied, accounting for ModelRenderer's verified 6-byte entry splice
	// on CopyGafToContext (0x004B7F90) so TntGuard stays active with the hardware
	// renderer while still rejecting any unknown patch to that range.
	const StockRange* FirstNotStockWithRenderer(const StockRange* ranges, size_t count)
	{
		for (size_t i = 0; i < count; ++i)
		{
			const BYTE* p = reinterpret_cast<const BYTE*>(ranges[i].at);
			DWORD h = 0x811C9DC5u;
			const BYTE* origBytes = nullptr;
			DWORD origLen = 0;
			if (ranges[i].at == 0x004B7F90u && ModelRenderer::CopyGafHookOriginalBytes(origBytes, origLen) &&
				origBytes && origLen <= ranges[i].len)
			{
				for (DWORD n = 0; n < origLen; ++n)
					h = (h ^ origBytes[n]) * 0x01000193u;
				for (DWORD n = origLen; n < ranges[i].len; ++n)
					h = (h ^ p[n]) * 0x01000193u;
			}
			else
			{
				for (DWORD n = ranges[i].len; n; --n)
					h = (h ^ *p++) * 0x01000193u;
			}
			if (h != ranges[i].fnv)
				return &ranges[i];
		}
		return nullptr;
	}
#endif

	// kRelied, tested again at every map file, after every other DLL is in. False when any of it has
	// changed: the limits no longer describe the engine, so nothing is certified against them and the
	// game goes on as it would without this module.
	bool StillStock()
	{
		// Every file, not once per process: a patch can arrive at any moment, and whether this answer
		// still holds is the whole question. Fourteen FNV walks over about 0x500 bytes, against a load
		// that already copies 13 * width * height, is not worth remembering.
#if HARDWARE_RENDERER_ENABLE
		const StockRange* const changed = FirstNotStockWithRenderer(kRelied, _countof(kRelied));
#else
		const StockRange* const changed = FirstNotStock(kRelied, _countof(kRelied));
#endif
		if (!changed)
			return true;
		IDDrawSurface::OutptFmtTxt("[TntGuard] %s is no longer the stock code; this map file is not checked, "
			"and a damaged or malicious one can crash the game", changed->what);
		return false;
	}

	bool IsTnt(const char* path)
	{
		const size_t n = std::strlen(path);
		return n >= 4 && _stricmp(path + n - 4, ".tnt") == 0;
	}

	void* __stdcall LoadTntFile(const char* path)
	{
		const bool loadMap = reinterpret_cast<DWORD>(_ReturnAddress()) == VA_LOADMAP_RETURN;

		const POPENTAFILE file = EngineOpen(path);
		if (!file)
		{
			EngineFatal(path);   // the stock function's own answer
			ExitProcess(1);
		}
		// Only a map is checked, and only a map is worth stopping the game for. Every other caller
		// of this entry point -- the recorder loads a map's .tdf through it (MapExtensions.pas) --
		// is answered as the stock function answered it.
		const bool check = (loadMap || IsTnt(path)) && StillStock();
		const int size = filelen_HPI(file);
		if (size < 0)
		{
			if (check)
				Refuse(path, "its length could not be read");
			fclose_HPI(file);
			return NULL;
		}
		// Check() has this too, but a zero-length file would not reach it: it would be refused for
		// want of memory rather than for being no map at all.
		if (check && static_cast<DWORD>(size) < TntFile::kHeader)
			Refuse(path, TntFile::kTooShort);

		BYTE* const block = static_cast<BYTE*>(EngineAlloc(path, size));
		if (!block)
		{
			if (check)
				Refuse(path, "there is no memory for it");
			fclose_HPI(file);
			return block;
		}

		// Ten reads and the rest, as the stock function makes them, each result added to the offset
		// as it adds it (0x4296BE) -- so a short read is finished by the eleventh -- but never a
		// failure's -1, which walks the write backwards through the heap. The loading screen, and
		// the other players of a network game, follow the bar.
		TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		const int chunk = size / 10;
		int done = 0;
		const auto read = [&](int want)
		{
			if (want <= 0)
				return;
			const int got = read_HPI(file, block + done, want);
			if (got > 0)
				done += got < want ? got : want;   // never a failure's -1
		};
		for (int part = 1; part <= 10; ++part)
		{
			read(chunk);
			ta->LoadProgress = static_cast<BYTE>(part * 9);
		}
		read(size - done);
		fclose_HPI(file);

		if (check)
		{
			if (done != size)
				Refuse(path, "it could not be read whole");
			const TntFile::Result result = TntFile::Check(block, size);
			if (result.refused)
				Refuse(path, result.refused);
			if (!loadMap && !TntFile::Replaces(block, size, ta->FeatureMapSizeX, ta->FeatureMapSizeY))
				Refuse(path, "it does not fit the map it replaces");
			if (result.Mended())
				IDDrawSurface::OutptFmtTxt("[TntGuard] %.200s mended: %u tiles and %u names out of range%s",
					path, result.tiles, result.names,
					result.picture ? "; its minimap picture dropped" : "");
		}
		return block;
	}

	// The file's header, in a buffer of zeros; false when the file is too short to have one. The length
	// is asked first: a read that finds nothing left in a compressed file takes it for 65536 chunks
	// (0x4BB817..0x4BB83F), and ends the game on the first, which is not there.
	bool ReadHeader(POPENTAFILE file, BYTE* header)
	{
		std::memset(header, 0, TntFile::kHeader);
		return filelen_HPI(file) >= static_cast<int>(TntFile::kHeader)
			&& read_HPI(file, header, TntFile::kHeader) == static_cast<int>(TntFile::kHeader);
	}

	// The picture itself, or null when it cannot be shown.
	GAFFrame* ReadPreview(const char* path, POPENTAFILE file, const BYTE* header, int size)
	{
		// Bit 0 says there is a picture. The stock function reads both fields where a version 2 has
		// them, and so does this one.
		if (!(header[TntFile::kOffFlagsV2] & 1))
			return NULL;
		const DWORD at = TntFile::Read32(header + TntFile::kOffPictureV2);
		BYTE extent[8];
		// The seek is checked against the file first: one past the end of a packed file is taken, and
		// the read after it works out a negative length.
		bool fits = at <= static_cast<DWORD>(size) && static_cast<DWORD>(size) - at >= sizeof(extent);
		if (fits)
		{
			EngineSeek(file, at);
			// The box the caller is about to scale into (0x444AE2): 125 x 125 in most mods' menus,
			// 252 x 252 in others. The engine ends the game itself if the menu has none.
			const _GUI0IDControl* const box = EngineGadget(
				(*TAmainStruct_PtrPtr)->desktopGUI.TheActive_GUIMEM->ControlsAry, "MAPPIC");
			fits = read_HPI(file, extent, sizeof(extent)) == sizeof(extent)
				&& TntFile::PreviewFits(header, extent, size, box->width, box->height);
		}
		if (!fits)
		{
			IDDrawSurface::OutptFmtTxt("[TntGuard] %.200s: its picture is not shown, it is damaged or too small", path);
			return NULL;
		}
		const DWORD w = TntFile::Read32(extent), h = TntFile::Read32(extent + 4);
		GAFFrame* const frame = EngineNewFrame("RADARPIC", w, h);
		if (!frame)
			return NULL;
		BYTE* const pixels = frame->PtrFrameBits;
		const int got = read_HPI(file, pixels, w * h);
		// What a failed read leaves is the heap's: shown as the stock function shows it, but cleared.
		if (got < static_cast<int>(w * h))
			std::memset(pixels + (got > 0 ? got : 0), 0, w * h - (got > 0 ? got : 0));
		return frame;
	}

	// 0x4295B0: the picture a menu shows for the map selected in it. A map it cannot show is only
	// shown without a picture, as one that carries none is: whether the map may be played is
	// LoadTntFile()'s to say, and a player looking through a list has not asked to play it.
	GAFFrame* __stdcall LoadPreview(const char* path, int* width, int* height)
	{
		const POPENTAFILE file = EngineOpen(path);
		if (!file)
			return NULL;
		BYTE header[TntFile::kHeader];
		GAFFrame* frame = NULL;
		if (ReadHeader(file, header))
			frame = ReadPreview(path, file, header, filelen_HPI(file));
		if (width && height)
		{
			*width = TntFile::Read32(header + TntFile::kOffWidth);
			*height = TntFile::Read32(header + TntFile::kOffHeight);
		}
		fclose_HPI(file);
		return frame;
	}

	// In place of the read of the header in the checksum 0x4373A0, which goes on only with a version 2
	// file. For one it can read safely nothing changes, and the checksum is the one every other build
	// works out. Any other gets 0 from 0x437439, as a version 1 always has: a damaged version 2 is given
	// no version for that. The function returns from there without closing the file, and a lobby asks
	// again on every pass, so the file is closed here.
	// The caller asks for kHeader bytes, and does not look at the result.
	int __stdcall ReadChecksumHeader(POPENTAFILE file, BYTE* header, int want)
	{
		const bool whole = ReadHeader(file, header);
		const bool version2 = TntFile::Read32(header) == TntFile::kVersion2;
		if (whole && version2 && TntFile::ChecksumFits(header, filelen_HPI(file)))
			return want;
		fclose_HPI(file);
		if (version2)
		{
			static BYTE last[TntFile::kHeader];   // said once for each file
			if (std::memcmp(last, header, sizeof(last)) != 0)
			{
				std::memcpy(last, header, sizeof(last));
				IDDrawSurface::OutptFmtTxt("[TntGuard] the selected map is damaged: no checksum is worked out for it");
			}
			std::memset(header, 0, TntFile::kHeader);
		}
		return 0;
	}

	std::unique_ptr<SingleHook> g_checksumCall;
	BYTE g_checksumCallBytes[5];

	void InstallChecksum()
	{
		if (g_checksumCall)
			return;
		if (const StockRange* const changed = FirstNotStock(kChecksumRelied, _countof(kChecksumRelied)))
		{
			IDDrawSurface::OutptFmtTxt("[TntGuard] the map's checksum is NOT guarded: %s is not the stock code",
				changed->what);
			return;
		}
		const DWORD target = reinterpret_cast<DWORD>(&ReadChecksumHeader) - (VA_CHECKSUM_HEADER + 5);
		g_checksumCallBytes[0] = 0xE8;
		std::memcpy(g_checksumCallBytes + 1, &target, sizeof(target));
		g_checksumCall = std::make_unique<SingleHook>(VA_CHECKSUM_HEADER, sizeof(g_checksumCallBytes),
			INLINE_UNPROTECTEVINMENT, g_checksumCallBytes);
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(VA_CHECKSUM_HEADER), sizeof(g_checksumCallBytes));
		if (std::memcmp(reinterpret_cast<const void*>(VA_CHECKSUM_HEADER), g_checksumCallBytes, sizeof(g_checksumCallBytes)) != 0)
		{
			g_checksumCall.reset();
			IDDrawSurface::OutptFmtTxt("[TntGuard] the map's checksum is NOT guarded: the call did not read back");
			return;
		}
		IDDrawSurface::OutptFmtTxt("[TntGuard] installed: the header a map's checksum goes by is checked (0x43742A)");
	}

	void InstallPreview()
	{
		if (const StockRange* const changed = FirstNotStock(kPreviewRelied, _countof(kPreviewRelied)))
		{
			IDDrawSurface::OutptFmtTxt("[TntGuard] the menus' map picture is NOT checked: %s is not the stock code",
				changed->what);
			return;
		}
		g_previewPatch.Install(reinterpret_cast<const void*>(&LoadPreview),
			"installed: the picture a menu shows for a map is checked (0x4295B0)");
	}
}

namespace TntGuard
{
	void Install()
	{
		InstallPreview();   // each on its own: none of the three needs another
		InstallChecksum();
		// Nothing is certified against limits that may no longer describe the code: if any of the
		// engine arithmetic TntFile.h models has changed, the guard stays out of the way and says so,
		// rather than passing files it can no longer vouch for.
#if HARDWARE_RENDERER_ENABLE
		if (const StockRange* const changed = FirstNotStockWithRenderer(kRelied, _countof(kRelied)))
#else
		if (const StockRange* const changed = FirstNotStock(kRelied, _countof(kRelied)))
#endif
		{
			IDDrawSurface::OutptFmtTxt("[TntGuard] DISABLED: %s is not the stock code; a damaged or malicious "
				"map file can still crash the game", changed->what);
			return;
		}
		g_patch.Install(reinterpret_cast<const void*>(&LoadTntFile),
			"installed: a map's TNT file is checked when it is read (0x429660)");
	}

	const char* Problem(const char* path, bool whole, std::vector<std::string>* features)
	{
		if (!g_patch.Installed() || !StillStock())
			return nullptr;
		const POPENTAFILE file = EngineOpen(path);
		if (!file)
			return "its terrain (.tnt) is missing";
		const int size = filelen_HPI(file);
		const char* why = nullptr;
		BYTE header[TntFile::kHeader];
		if (!ReadHeader(file, header))
			why = TntFile::kTooShort;
		else if (!whole)
		{
			if (TntFile::Read32(header) == TntFile::kVersion2 && !TntFile::ChecksumFits(header, size))
				why = "its terrain (.tnt) is damaged";
		}
		else
		{
			const std::unique_ptr<BYTE[]> block(new (std::nothrow) BYTE[size]);
			EngineSeek(file, 0);
			if (!block)
				why = "there is no memory for its terrain (.tnt)";
			else if (read_HPI(file, block.get(), size) != size)
				why = "its terrain (.tnt) could not be read whole";
			else if (!(why = TntFile::Check(block.get(), size).refused) && features)
			{
				const DWORD count = TntFile::Read32(block.get() + TntFile::kOffNameCount);
				const BYTE* const names = block.get() + TntFile::Read32(block.get() + TntFile::kOffNames);
				for (DWORD i = 0; i < count; ++i)   // Check() has cut each inside its 128 bytes
					features->push_back(reinterpret_cast<const char*>(names + i * TntFile::kNameRecord + 4));
			}
		}
		fclose_HPI(file);
		return why;
	}

	void Shutdown()
	{
		g_checksumCall.reset();   // ~SingleHook() restores the engine's call
		g_previewPatch.Remove();
		g_patch.Remove();
	}
}

#endif
