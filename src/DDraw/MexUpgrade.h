#pragma once

struct TAdynmemStruct;
struct _MOUSEEVENT;
struct _OFFSCREEN;
struct UnitStruct;
struct UnitOrdersStruct;
struct UnitDefStruct;
struct PlayerStruct;

namespace MexUpgrade
{
    struct Preview
    {
        int type = 0;
        int x = 0, y = 0, z = 0;
        bool valid = false;
    };

    // Startup reads configuration before installing native hooks. User input
    // and previews stay disabled until every required hook is ready.
    bool Configured();
    bool Enabled();
    void SetHooksReady(bool ready);
    bool CheckingSite();
    void OnGameTeardown();
    void ClearPreview();
    bool GetPreview(TAdynmemStruct* ta, Preview& preview);
    void DrawFeedback(TAdynmemStruct* ta, _OFFSCREEN* surface);
    bool IsQueuedBuild(const TAdynmemStruct* ta, const UnitStruct* constructor, const UnitOrdersStruct* preceding);
    bool TryCommand(TAdynmemStruct* ta, const _MOUSEEVENT* mouse);
    bool ProbePreparedBuild(TAdynmemStruct* ta, UnitDefStruct* definition, unsigned packed,
        int ignoredSlot, PlayerStruct* owner, bool& valid);
    // handled distinguishes native fallthrough; applied reports a queued
    // build/cancellation, so a rejected prepared click can retain build mode.
    bool TryPreparedBuild(TAdynmemStruct* ta, unsigned keys, bool* applied = nullptr);
}
