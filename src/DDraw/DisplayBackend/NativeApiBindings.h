#pragma once
#include <windows.h>
// Resolve stable API entry points before compatibility hooks can rewrite IATs.
BOOL __cdecl TDrawDisplayBindNativeApis(void);
