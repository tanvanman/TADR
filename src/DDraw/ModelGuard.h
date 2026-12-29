#pragma once

// A damaged 3DO model, of a unit, a feature or a weapon, cannot crash the game or run code.
//
// The engine reads the file whole and turns the offsets in it into pointers where they lie (0x4CB560),
// with no test of an offset, a count or a vertex number, there or where the model is drawn. Here the
// file is mended first (ModelFile.h): a face that cannot be drawn is dropped, a link to nowhere or in
// a circle is cut, and a piece keeps its name, which the unit's script finds it by. A file too short
// to be a model gives a piece with nothing to draw. A missing one still ends the game. A model that is
// whole is loaded as before, but for a face of few points, whose list is lengthened, and the selection of a
// piece without faces (ModelFile.h, Result::harmless). Neither changes where a shipped unit stands or how it
// tilts: the fit to the ground (0x48A490) reads the same corners of every shipped unit's root piece.
//
// What depends on the size it is drawn at cannot be told from the file, and is tested there: a
// polygon that takes more rows than the engine has room for is not drawn; a unit larger than the
// picture it is put together in is drawn piece by piece, as one the cache has no room for; its shadow
// is left out, as is one that might not fit packed, at the worst.
//
// Two changes reach the simulation. A unit script that names a piece its model lacks as the place to aim at
// (0x43E3F4) gets the unit's own place, where the engine read past the model's pieces. What it read there could
// differ from one player to the next already; a player with this and one without can differ too, for such a unit.
// And the fit to the ground of a unit no game here ships, whose root piece has a selection but no faces, or a
// selection face of fewer than four points followed by bytes something else holds: the first is no longer fitted,
// the second fits by its last point repeated (vertex 0 when it has none), where the engine read on into those
// bytes. Such a unit can stand or tilt differently with this and without it, and in a recording made without it.

namespace ModelGuard
{
	void Install();
	void Shutdown();
}
