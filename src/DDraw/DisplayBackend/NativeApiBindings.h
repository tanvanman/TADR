#pragma once
#include <windows.h>
// Resolve stable API entry points before compatibility hooks can rewrite IATs.
BOOL __cdecl TDrawDisplayBindNativeApis(void);
// One line in tdrawlog.txt per startup step, so a log that stops shows where; address may be NULL.
#ifdef __cplusplus
extern "C"
#endif
void __cdecl TDrawStartupLog(const char* step, const void* address);
