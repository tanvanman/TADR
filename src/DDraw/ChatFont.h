#pragma once

struct _OFFSCREEN;

// A crisp, resizable replacement font for in-game chat text.
//
// The engine renders chat with a low-res bitmap (GAF) font, hattfont12.gaf,
// which Cavedog rasterised from Haettenschweiler. This module rasterises that
// same TrueType face when the player's system has it installed, else the
// ESCFONT bundled in the DLL (registered privately for the process), via
// GDI into an in-memory bitmap that is independent of the game's DirectDraw
// surface, so it works under cnc-ddraw. The 8bpp glyph atlas is built once per
// size, then the glyphs are blitted straight into the chat surface. No
// antialiasing.
namespace ChatFont
{
	// Build (or rebuild) the glyph atlas for the given pixel cell height.
	// Cheap no-op when already built for that height. Returns false if the
	// font could not be rasterised (caller should fall back to the engine font).
	bool Ensure(int pixelHeight);

	// Width of str in pixels with the current atlas (0 if none): from the x
	// DrawString is given to where its pen ends.
	int Measure(const char* str);

	// Blit str into the 8bpp OFFSCREEN using palette index colorIndex. The
	// first inked glyph's ink starts at x (leading spaces advance first); the
	// atlas' topmost ink row is at y.
	void DrawString(_OFFSCREEN* offscreen, const char* str, int x, int y, int colorIndex);

	// One line describing the last build: the face and size, or why the
	// native font is used instead. For the log.
	const char* Status();

	// Log sink, defined by the module that owns logging (ChatLayout.cpp).
	// Ensure() reports each atlas build or failure through it, at most 16
	// times per process.
	void Log(const char* line);

	// Metrics of the current atlas (for alignment diagnostics).
	int CellHeight();
	int Ascent();
	int InkTop();

	// Rows between the atlas' topmost ink (accented capitals) and the top of
	// the ASCII ink, for placing the letters a line actually shows.
	int AsciiInkOffset();
}
