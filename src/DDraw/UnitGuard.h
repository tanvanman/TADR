#pragma once

// Unit files (the engine's units folder, whatever a mod has named it), the movement classes and the
// build lists, where the engine reads or writes past its memory, divides by zero or stops reading the
// rest for one bad file. The loaders stay the engine's. A file without [UNITINFO] is left out alone;
// a value the engine cannot hold becomes the nearest one it can, or the one an absent key has.

namespace UnitGuard
{
	void Install();
	void Shutdown();
}
