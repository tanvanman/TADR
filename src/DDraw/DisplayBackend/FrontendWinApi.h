#pragma once
#include "../config.h"
#include <windows.h>
#include <type_traits>

// TDraw's game-facing calls must use the same logical coordinates/focus/palette
// as the executable. The embedded backend intentionally leaves its own IAT
// native, so its render thread and real_* functions never recurse through here.
// Explicit call sites keep module loading and graphics-context operations native.
#if HARDWARE_RENDERER_ENABLE
extern "C" {
#include "cnc-ddraw/inc/winapi_hooks.h"
}
#endif
namespace DisplayFrontend {
#if HARDWARE_RENDERER_ENABLE
#define TDRAW_FRONTEND_API(name) \
    static_assert(std::is_same<decltype(&::name),decltype(&::fake_##name)>::value, "WinAPI signature mismatch"); \
    static constexpr auto name = &::fake_##name;
#else
#define TDRAW_FRONTEND_API(name) using ::name;
#endif
TDRAW_FRONTEND_API(GetCursorPos)
TDRAW_FRONTEND_API(GetSystemMetrics)
TDRAW_FRONTEND_API(GetWindowRect)
TDRAW_FRONTEND_API(GetClientRect)
TDRAW_FRONTEND_API(ClientToScreen)
TDRAW_FRONTEND_API(GetWindowLongA)
TDRAW_FRONTEND_API(ScreenToClient)
TDRAW_FRONTEND_API(SetWindowLongA)
TDRAW_FRONTEND_API(CreateFontA)
TDRAW_FRONTEND_API(SendMessageA)
TDRAW_FRONTEND_API(SelectPalette)
TDRAW_FRONTEND_API(GetAsyncKeyState)
TDRAW_FRONTEND_API(GetKeyState)
TDRAW_FRONTEND_API(GetForegroundWindow)
TDRAW_FRONTEND_API(SetForegroundWindow)
#undef TDRAW_FRONTEND_API
}
