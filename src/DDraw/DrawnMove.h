#pragma once

namespace DrawnMove
{
    // No-op stubs when DRAWN_MOVE_FORMATIONS_ENABLE is 0.
    void LogBuild();
    // A gesture is active: give it messages before any overlay.
    bool OwnsInput();
    // A press could start a gesture: key held and not disabled in the ini.
    bool WantsPress();
    // Virtual-key code of the formation key (default Alt); 0 disables.
    void SetKey(int virtualKey);
    bool Message(HWND window, UINT message, WPARAM keys, LPARAM position, bool allowStart, bool fromMegamap = false);
    void Draw(LPDIRECTDRAWSURFACE surface);
}
