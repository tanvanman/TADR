#pragma once

// What UnitSyncTurns and UnitSyncTail go by of a ground unit's course.

#include <windows.h>

#include <algorithm>

#include "UnitTail.h"
#include "tamem.h"

namespace UnitSyncCourse
{
	const DWORD kOwnGround = 0x004FD458u;       // the tables of a ground unit's course: its owner's,
	const DWORD kCopyGround = 0x004FD488u;      // and a copy's
	const BYTE kHeldUpBit = 4;                  // refused a taken cell: of the mover's flags, and of the course's as sent last

	inline DWORD TableOf(const void* course) { return *static_cast<const DWORD*>(course); }

	// Of an owner's ground unit, what 0x44F4A0 sends of it.
	inline UnitTail::Path PathOf(const void* course)
	{
		const GroundCourseStruct& of = *static_cast<const GroundCourseStruct*>(course);
		UnitTail::Path path;
		if (of.Flags & 1)
			path.points = (std::max)(0, (std::min)(3, of.PointCount));
		for (int i = 0; i < path.points; ++i)
		{
			path.x[i] = of.Points[i][0];
			path.z[i] = of.Points[i][1];
		}
		return path;
	}
}
