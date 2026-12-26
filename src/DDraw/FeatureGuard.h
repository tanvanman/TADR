#pragma once

// Feature files (features\...) whose definition the engine's loader 0x4224B0 leaves part of unset, or
// cannot find again by the name it keeps of it, and more features than its 16-bit numbers can tell apart.
// The loader stays the engine's: here a new definition starts cleared, and what it cannot keep is no
// feature.

namespace FeatureGuard
{
	// The engine's pool of wrecks (0x1420B): a feature that is no wreck has another number where a wreck
	// has its place in it.
	const unsigned kWrecks = 0x800;

	void Install();
	void Shutdown();
}
