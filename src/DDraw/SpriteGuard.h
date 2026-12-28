#pragma once

// GAF files, the game's pictures: the engine's loader 0x4B8C60 turns the offsets of every sequence, frame
// and sub-frame into addresses without looking at the file's size, and nothing that draws tests them
// either. Here the file is checked whole as it is loaded, once, so that nothing is tested while drawing:
// a frame that cannot be drawn becomes one that is clear, a sequence that cannot be read is left out or
// cut short, one without a frame is given a clear one, and the rest of the file is used as it is.
// GafFile.h has the rules. Every file comes through here: features, effects, cursors, fonts, menus,
// textures, logos, and what TADR loads itself.
//
// The engine also takes for granted that its files have the sequences and the frames it asks for by name
// and by number. Where it uses what it finds without a test, it now finds a clear picture instead of none.

namespace SpriteGuard
{
	void Install();
	void Shutdown();
}
