#pragma once

struct TAdynmemStruct;
struct _OFFSCREEN;
struct UnitStruct;
struct UnitOrdersStruct;
struct UnitDefStruct;
struct PlayerStruct;

namespace MexUpgrade
{
    // Startup reads configuration before installing native hooks. User input
    // and previews stay disabled until every required hook is ready.
    bool Configured();
    bool Enabled();
    void SetHooksReady(bool ready);
    bool CheckingSite();
    void OnGameTeardown();
    void DrawFeedback(TAdynmemStruct* ta, _OFFSCREEN* surface);
    bool IsQueuedBuild(const TAdynmemStruct* ta, const UnitStruct* constructor, const UnitOrdersStruct* preceding);
    bool ProbePreparedBuild(TAdynmemStruct* ta, UnitDefStruct* definition, unsigned packed,
        int ignoredSlot, PlayerStruct* owner, bool& valid);
    // handled distinguishes native fallthrough; applied reports a queued
    // build/cancellation, so a rejected prepared click can retain build mode.
    bool TryPreparedBuild(TAdynmemStruct* ta, unsigned keys, bool* applied = nullptr);
}
