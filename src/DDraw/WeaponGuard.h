#pragma once

// Weapon files (the engine's weapons folder, whatever a mod has named it) that the engine's loader
// 0x42E440 writes outside its tables for, and weapons it loads that end the game in play: a division by
// zero or a null pointer. The loader stays the engine's. A weapon it has no room for is left out; what
// is too long for its place, or missing, is as if the file did not name it. The rest is let through and
// caught where it is used: mods ship such weapons on purpose (a missile with no model, for one never
// fired), so nothing of theirs is changed.

namespace WeaponGuard
{
	void Install();
	void Shutdown();
}
