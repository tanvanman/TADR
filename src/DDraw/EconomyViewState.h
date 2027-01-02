#pragma once

// Separate live-game and replay view preferences for enhanced resource bars.
// Contributed by TAG_Venom.
namespace EconomyView
{
    enum Mode
    {
        Hidden = 0,
        Incomes = 1,
        Totals = 2,
        Both = 3
    };

    // Button state ordering in Ctrl-F2 > Resources > Show:
    //   0 = Incomes, 1 = Totals, 2 = Both, 3 = Off (Hidden)
    inline Mode FromButtonState(int state)
    {
        return static_cast<Mode>(((state & 3) + 1) & 3);
    }

    inline int ToButtonState(int mode)
    {
        return ((mode & 3) + 3) & 3;
    }

    // Live games can only show Incomes or Hidden (Off).
    inline Mode ClampLive(int mode)
    {
        return (mode & 3) == Hidden ? Hidden : Incomes;
    }

    // Effective mode on screen given whether Totals are currently available
    // (replay session AND at least one totals category enabled).
    // Never mutates any saved preference.
    inline Mode Effective(int requested, bool totalsAvailable)
    {
        const Mode m = static_cast<Mode>(requested & 3);
        if (!totalsAvailable && (m == Totals || m == Both))
            return Incomes;
        return m;
    }

    struct F4Step
    {
        Mode mode;
        bool passToTA;
    };

    // Advance one F4 press given the currently available panels (enabled bitmask)
    // and the current display mode. Both scoreboard-off and scoreboard-on follow
    // the exact same progression, toggling TA's kills/losses scoreboard at the end
    // of each half:
    //   Off -> Incomes -> Totals -> Both -> (toggle scoreboard, Off)
    inline F4Step NextF4(int currentMode, int enabled)
    {
        const int masked = enabled & 3;
        const Mode mode = static_cast<Mode>(currentMode & masked);
        if (!masked) return { mode, true };
        if (mode == Hidden) return { (masked & Incomes) ? Incomes : Totals, false };
        if (mode == Incomes && (masked & Totals)) return { Totals, false };
        if (mode == Totals && masked == Both) return { Both, false };
        return { Hidden, true }; // toggle TA's scoreboard and enter Off
    }

    struct Preferences
    {
        Mode replay = Both;
        Mode live = Incomes;

        // Decode persisted registry button states.
        // hasReplay: whether "EconomyView" existed with a valid state (0..3).
        // hasLive:   whether "EconomyLiveView" existed with a valid state (0..3).
        // When EconomyLiveView is absent (upgrade from an older release), derive
        // live preference from replay preference: Off stays Off, any visible
        // view (Incomes/Totals/Both) maps to Incomes.
        void Load(bool hasReplay, int replayButtonState, bool hasLive, int liveButtonState)
        {
            replay = (hasReplay && replayButtonState >= 0 && replayButtonState < 4)
                ? FromButtonState(replayButtonState)
                : Both;
            if (hasLive && liveButtonState >= 0 && liveButtonState < 4)
                live = ClampLive(FromButtonState(liveButtonState));
            else
                live = ClampLive(replay);
        }

        int SaveReplayButtonState() const { return ToButtonState(replay); }
        int SaveLiveButtonState() const { return ToButtonState(ClampLive(live)); }

        // Mode to request for the active in-game session (replay vs live).
        Mode ForSession(bool replaySession) const
        {
            return replaySession ? replay : ClampLive(live);
        }

        // Effective mode to display on the Ctrl-F2 "Show" button.
        // Outside a match (pre-game menu): shows the replay/general preference
        // (clamped visually to Incomes if all totals categories are unchecked).
        // In a live game: shows the live preference (Incomes or Off).
        // In a replay: shows the replay preference (clamped if no totals enabled).
        Mode DisplayMode(bool inGame, bool replaySession, bool totalsCategoriesEnabled) const
        {
            if (inGame && !replaySession)
                return ClampLive(live);
            return Effective(replay, totalsCategoriesEnabled);
        }

        // Update saved preference from an explicit in-game view change
        // (F4 cycle or mouse wheel swap). Never alters the other session's mode.
        void SetForSession(int mode, bool replaySession)
        {
            const Mode m = static_cast<Mode>(mode & 3);
            if (replaySession)
                replay = m;
            else
                live = ClampLive(m);
        }

        // Handle user clicking the Ctrl-F2 "Show" button (rawNextState is
        // the incremented button state 0..3). Returns the resulting button
        // state to display.
        int OnButtonClick(int rawNextState, bool inGame, bool replaySession, bool totalsCategoriesEnabled)
        {
            const bool totalsUnavailable = !totalsCategoriesEnabled || (inGame && !replaySession);
            int state = rawNextState & 3;
            if ((state == 1 || state == 2) && totalsUnavailable)
                state = 3; // skip Totals and Both -> Off

            const Mode chosen = FromButtonState(state);
            if (inGame)
            {
                SetForSession(chosen, replaySession);
            }
            else
            {
                // Pre-game menu edits the replay/general preference. Also keep
                // live preference aligned when turning bars Off or selecting a
                // mode that includes Incomes (Incomes or Both).
                replay = chosen;
                if (chosen == Hidden)
                    live = Hidden;
                else if (chosen == Incomes || chosen == Both)
                    live = Incomes;
            }
            return state;
        }

        // Handle Restore button in Ctrl-F2.
        // Returns the effective display mode to apply immediately.
        Mode OnRestore(bool inGame, bool replaySession, bool totalsCategoriesEnabled)
        {
            const Mode replayRestored = totalsCategoriesEnabled ? Both : Incomes;
            if (!inGame)
            {
                replay = replayRestored;
                live = Incomes;
                return replayRestored;
            }
            if (replaySession)
            {
                replay = replayRestored;
                return replayRestored;
            }
            live = Incomes;
            return Incomes;
        }
    };
}
