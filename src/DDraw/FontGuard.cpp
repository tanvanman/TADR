#include "config.h"

#if FONT_GUARD_ENABLE

#include "FontGuard.h"

#include <cstring>
#include <string>
#include <vector>

#include "EngineFiles.h"
#include "FntFile.h"
#include "SitePatches.h"
#include "TellOnce.h"
#include "iddrawsurface.h"
#include "tafunctions.h"

namespace
{
	// What is replaced or redirected, and what is called. The text's drawing (0x4C14F0) is taken without
	// the two calls UnicodeSupport.cpp may hook (0x4C16D4, 0x4C1744), and the drawing of letters without its
	// first six bytes, which ModelRenderer.cpp hooks to see each text (0x4CCF60).
	const StockRange kRelied[] = {
		{ 0x004CCF66u, 0x0A9u, 0x7F742BC6u, "the drawing of letters" },
		{ 0x004C14F0u, 0x1E4u, 0x3F2AA9E2u, "the drawing of a text" },
		{ 0x004C16D9u, 0x06Bu, 0x80176DDAu, "the drawing of a text, on a surface given" },
		{ 0x004C1749u, 0x00Eu, 0xC78C8965u, "the end of the drawing of a text" },
		{ 0x00491378u, 0x005u, 0x82BB4D68u, "the call after the fonts are read" },
		{ 0x0042A320u, 0x088u, 0x9DB84DA5u, "the reading of COMIX and smlfont" },
		{ 0x00431BE7u, 0x028u, 0x57AD7646u, "the reading of a side's font" },
		{ 0x004A8F80u, 0x01Bu, 0x1817895Eu, "the reading of a menu's font" },
		{ 0x004A8FCFu, 0x012u, 0xF050ABF6u, "the reading of a menu's font by its own path" },
		{ 0x004A9562u, 0x060u, 0x5DB019FFu, "the freeing of a menu's gadgets" },
		{ 0x004A189Au, 0x00Eu, 0xE42AB353u, "the font of a menu without one" },
		{ 0x004C1420u, 0x018u, 0xC9CE72C4u, "the choice of a font" },
	};

	SitePatches g_patches;

	typedef void (__stdcall *AfterFontsFn)();
	const AfterFontsFn EngineAfterFonts = reinterpret_cast<AfterFontsFn>(0x0042A400u);

	void Tell(const char* path, unsigned faults)
	{
		static TellOnce told;
		if (!told.First(path))
			return;
		std::string what;
		const auto add = [&](unsigned fault, const char* text) { if (faults & fault) what += what.empty() ? text : std::string("; ") + text; };
		add(FntFile::kShort, "it is too short to be a font, and draws no letter");
		add(FntFile::kTable, "its table is cut short, and the letters past it have no glyph");
		add(FntFile::kFlat, "its height is 0, and it is 1, blank");
		add(FntFile::kOutside, "a letter's glyph is past its end, and it has none");
		add(FntFile::kNarrow, "a letter's glyph is 0 wide, and it has none");
		add(FntFile::kCut, "a glyph is cut short, and blank past it");
		IDDrawSurface::OutptFmtTxt("[FontGuard] %.200s is damaged: %s", path, what.c_str());
	}

	// The font of `size` bytes read from `path`, or a block of the engine's in its place with it mended,
	// and `size` its.
	BYTE* Mended(const char* path, BYTE* font, int& size)
	{
		std::vector<std::uint8_t> out;
		const unsigned faults = FntFile::Mend(font, size > 0 ? size : 0, out);
		if (!faults)
			return font;
		BYTE* const block = static_cast<BYTE*>(EngineAlloc("font", static_cast<DWORD>(out.size())));
		EngineFree(font);
		std::memcpy(block, out.data(), out.size());
		size = static_cast<int>(out.size());
		Tell(path, faults);
		return block;
	}

	// For 0x431BF1, a side's font, whose caller ends the game without it, and for 0x4A8F8F and 0x4A8FDC, the two
	// kinds of menu gadget that read one into their slot (+D6h): the first from fonts\, the second from the path the
	// layout gives. Null for one that is missing or cannot be read: such a menu draws with the font before (0x4C1420).
	BYTE* __stdcall ReadFont(const char* path, int* size)
	{
		int read = 0;
		BYTE* font = EngineReadFile(path, &read);
		if (font)
			font = Mended(path, font, read);
		if (size)
			*size = read;
		return font;
	}

	// COMIX and smlfont are read by 0x42A320, or by the recorder in its place (ExtensionsMem.pas): each is
	// read again here, and what was read replaced when it is damaged.
	void MendLoaded(void*& slot, const char* name)
	{
		if (!slot)
			return;
		char path[MAX_PATH] = {};
		EnginePath(path, "fonts", name, "FNT");
		int size = 0;
		BYTE* const read = EngineReadFile(path, &size);
		if (!read)
			return;
		BYTE* const mended = Mended(path, read, size);   // another block when it is damaged
		if (mended == read)
			EngineFree(read);
		else
		{
			EngineFree(slot);
			slot = mended;
		}
	}

	// For 0x491378, the call that follows the reading of COMIX and smlfont.
	void __stdcall AfterFonts()
	{
		TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		if (ta)
		{
			MendLoaded(ta->COMIXFontHandle, "COMIX");
			MendLoaded(ta->smalFontHandle, "smlfont");
		}
		EngineAfterFonts();
	}

	// For 0x4A95A7, which frees what a closed menu's gadget has, a font among it. The next menu's own may be
	// missing, and it then draws with the one chosen last (0x4C1425): not with a freed one, but the default (0x4A189A).
	void __cdecl FreeOfGadget(void* block)
	{
		unsigned char* const* const desktop = *reinterpret_cast<unsigned char* const* const*>(0x0051FBA4u);
		unsigned char*& chosen = (*TAProgramStruct_PtrPtr)->fontHandle;
		if (block && chosen == block && desktop && *desktop)
			chosen = *desktop;
		EngineFree(block);
	}

	// What 0x4C14F0 gives the drawer of letters, 0x4CCF60.
	struct Letters
	{
		BYTE* surface;
		int pitch;
		const BYTE* font;
		const BYTE* text;
		int x, y, fore, back, clear;
	};

	// The rows a text may be drawn on are those of the surface. The place the engine tested the text is in
	// (0x4C1697, 0x4C1709) can reach past them: TADR's own surfaces give a bottom one row too far.
	void __stdcall DrawLetters(const OFFSCREEN* screen, const Letters* letters)
	{
		FntFile::Draw(letters->surface, letters->pitch, letters->font, letters->text, letters->x, letters->y, static_cast<BYTE>(letters->fore),
			static_cast<BYTE>(letters->back), static_cast<BYTE>(letters->clear), 0, screen->Height);
	}

	// For 0x4CCF66, past the frame the engine has made (push ebp; mov ebp, esp; add esp, -10h), in place of the
	// rest. Its two callers, both in 0x4C14F0, have the surface in edi, or with none given (0x4C1661) a copy of
	// the screen's at their esp + 38h (0x4C166D), which is 64h above ebp: 24h of arguments, the return and ebp.
	__declspec(naked) void DrawLettersStub()
	{
		__asm
		{
			mov   eax, edi
			test  eax, eax
			jnz   given
			lea   eax, [ebp + 64h]
		given:
			lea   ecx, [ebp + 8]
			push  ecx
			push  eax
			call  DrawLetters
			mov   esp, ebp
			pop   ebp
			ret
		}
	}
}

namespace FontGuard
{
	void Install()
	{
		if (!g_patches.Ready("[FontGuard]", kRelied, "a damaged font"))
			return;
		g_patches.Call(0x00491378u, &AfterFonts);
		g_patches.Call(0x00431BF1u, &ReadFont);
		g_patches.Call(0x004A8F8Fu, &ReadFont);
		g_patches.Call(0x004A8FDCu, &ReadFont);
		g_patches.Call(0x004A95A7u, &FreeOfGadget);
		g_patches.Jump(0x004CCF66u, &DrawLettersStub);
		if (!g_patches.Placed("[FontGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[FontGuard] installed: a font is mended when read (0x491378, 0x431BF1, 0x4A8F8F, 0x4A8FDC), not used once freed (0x4A95A7), and drawn on its surface only (0x4CCF66)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
