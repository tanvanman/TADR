// Offline unit tests for EconomyView::Preferences (live vs replay view persistence).
// Contributed by TAG_Venom.
#include "../EconomyViewState.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

using namespace EconomyView;

static void TestConversionsAndClamping()
{
    // Button states: 0=Incomes, 1=Totals, 2=Both, 3=Off(Hidden)
    CHECK(FromButtonState(0) == Incomes);
    CHECK(FromButtonState(1) == Totals);
    CHECK(FromButtonState(2) == Both);
    CHECK(FromButtonState(3) == Hidden);

    CHECK(ToButtonState(Incomes) == 0);
    CHECK(ToButtonState(Totals) == 1);
    CHECK(ToButtonState(Both) == 2);
    CHECK(ToButtonState(Hidden) == 3);

    for (int m = 0; m < 4; ++m)
        CHECK(FromButtonState(ToButtonState(m)) == static_cast<Mode>(m));

    CHECK(ClampLive(Hidden) == Hidden);
    CHECK(ClampLive(Incomes) == Incomes);
    CHECK(ClampLive(Totals) == Incomes);
    CHECK(ClampLive(Both) == Incomes);

    CHECK(Effective(Both, true) == Both);
    CHECK(Effective(Totals, true) == Totals);
    CHECK(Effective(Incomes, true) == Incomes);
    CHECK(Effective(Hidden, true) == Hidden);
    CHECK(Effective(Both, false) == Incomes);
    CHECK(Effective(Totals, false) == Incomes);
    CHECK(Effective(Incomes, false) == Incomes);
    CHECK(Effective(Hidden, false) == Hidden);
}

static void TestLoadAndUpgradeDefaults()
{
    Preferences p;

    // Fresh install (neither key present)
    p.Load(false, 0, false, 0);
    CHECK(p.replay == Both);
    CHECK(p.live == Incomes);

    // Upgrade from older release: only EconomyView present
    p.Load(true, ToButtonState(Both), false, 0);
    CHECK(p.replay == Both);
    CHECK(p.live == Incomes);

    p.Load(true, ToButtonState(Totals), false, 0);
    CHECK(p.replay == Totals);
    CHECK(p.live == Incomes);

    p.Load(true, ToButtonState(Incomes), false, 0);
    CHECK(p.replay == Incomes);
    CHECK(p.live == Incomes);

    p.Load(true, ToButtonState(Hidden), false, 0);
    CHECK(p.replay == Hidden);
    CHECK(p.live == Hidden);

    // Separate EconomyLiveView present
    p.Load(true, ToButtonState(Both), true, ToButtonState(Hidden));
    CHECK(p.replay == Both);
    CHECK(p.live == Hidden);

    // Corrupted / hand-edited EconomyLiveView claiming Totals or Both must clamp to Incomes
    p.Load(true, ToButtonState(Both), true, ToButtonState(Totals));
    CHECK(p.live == Incomes);
    p.Load(true, ToButtonState(Both), true, ToButtonState(Both));
    CHECK(p.live == Incomes);
    CHECK(p.SaveLiveButtonState() == ToButtonState(Incomes));
}

static void TestLiveGamePreservesReplayPreference()
{
    Preferences p;
    p.Load(true, ToButtonState(Both), false, 0);

    // Entering a live game uses Incomes, never Totals/Both, and keeps replay = Both
    CHECK(p.ForSession(false) == Incomes);
    CHECK(p.DisplayMode(/*inGame=*/true, /*replaySession=*/false, /*totalsCategoriesEnabled=*/true) == Incomes);
    CHECK(p.replay == Both);

    // Clicking Show in a live game skips Totals/Both -> Off, leaving replay = Both
    int next = p.OnButtonClick(/*rawNextState=*/1, true, false, true);
    CHECK(next == ToButtonState(Hidden));
    CHECK(p.live == Hidden);
    CHECK(p.ForSession(false) == Hidden);
    CHECK(p.replay == Both);

    // Clicking Show again in a live game -> Incomes, leaving replay = Both
    next = p.OnButtonClick(/*rawNextState=*/0, true, false, true);
    CHECK(next == ToButtonState(Incomes));
    CHECK(p.live == Incomes);
    CHECK(p.replay == Both);

    // F4 hiding in a live game does not alter replay preference
    p.SetForSession(Hidden, false);
    CHECK(p.live == Hidden);
    CHECK(p.replay == Both);

    // Restore in a live game restores live to Incomes without touching replay
    CHECK(p.OnRestore(true, false, true) == Incomes);
    CHECK(p.live == Incomes);
    CHECK(p.replay == Both);

    // Round-trip save & reload after playing a live game
    const int savedReplay = p.SaveReplayButtonState();
    const int savedLive = p.SaveLiveButtonState();
    Preferences reloaded;
    reloaded.Load(true, savedReplay, true, savedLive);
    CHECK(reloaded.ForSession(true) == Both);
    CHECK(reloaded.ForSession(false) == Incomes);
}

static void TestReplaySessionPreservesLivePreference()
{
    Preferences p;
    p.Load(true, ToButtonState(Both), true, ToButtonState(Hidden));

    // Entering a replay restores Both while keeping live = Hidden
    CHECK(p.ForSession(true) == Both);
    CHECK(p.DisplayMode(true, true, true) == Both);
    CHECK(p.live == Hidden);

    // F4 / mouse wheel in replay updates replay only
    p.SetForSession(Totals, true);
    CHECK(p.replay == Totals);
    CHECK(p.live == Hidden);

    // Clicking Show in replay cycles normally through Totals -> Both -> Off -> Incomes
    int state = p.OnButtonClick(ToButtonState(Both), true, true, true);
    CHECK(state == ToButtonState(Both));
    CHECK(p.replay == Both);
    CHECK(p.live == Hidden);

    // Restore in replay restores Both without touching live
    p.SetForSession(Hidden, true);
    CHECK(p.OnRestore(true, true, true) == Both);
    CHECK(p.replay == Both);
    CHECK(p.live == Hidden);
}

static void TestUncheckingTotalsCategoriesDoesNotClobberReplayPreference()
{
    Preferences p;
    p.Load(true, ToButtonState(Both), true, ToButtonState(Incomes));

    // Temporarily unchecking all three totals categories clamps displayed mode to Incomes
    CHECK(p.DisplayMode(true, true, false) == Incomes);
    CHECK(Effective(p.ForSession(true), false) == Incomes);
    CHECK(p.replay == Both);

    // Re-checking any totals category brings Both right back
    CHECK(p.DisplayMode(true, true, true) == Both);
    CHECK(Effective(p.ForSession(true), true) == Both);

    // Explicitly clicking Show while all categories are off skips Totals/Both -> Off
    int state = p.OnButtonClick(1, true, true, false);
    CHECK(state == ToButtonState(Hidden));
    CHECK(p.replay == Hidden);
}

static void TestPreGameMenuBehavior()
{
    Preferences p;
    p.Load(true, ToButtonState(Both), true, ToButtonState(Hidden));

    // Outside a match, Show displays the replay/general preference
    CHECK(p.DisplayMode(/*inGame=*/false, /*replaySession=*/false, true) == Both);
    CHECK(p.DisplayMode(/*inGame=*/false, /*replaySession=*/false, false) == Incomes);

    // Clicking Show -> Off in pre-game menu disables both replay and live
    int state = p.OnButtonClick(ToButtonState(Hidden), false, false, true);
    CHECK(state == ToButtonState(Hidden));
    CHECK(p.replay == Hidden);
    CHECK(p.live == Hidden);

    // Clicking Show -> Incomes re-enables both replay and live
    state = p.OnButtonClick(ToButtonState(Incomes), false, false, true);
    CHECK(state == ToButtonState(Incomes));
    CHECK(p.replay == Incomes);
    CHECK(p.live == Incomes);

    // Clicking Show -> Totals sets replay = Totals and keeps live unchanged
    p.live = Hidden;
    state = p.OnButtonClick(ToButtonState(Totals), false, false, true);
    CHECK(state == ToButtonState(Totals));
    CHECK(p.replay == Totals);
    CHECK(p.live == Hidden);

    // Clicking Show -> Both sets replay = Both and enables live incomes
    state = p.OnButtonClick(ToButtonState(Both), false, false, true);
    CHECK(state == ToButtonState(Both));
    CHECK(p.replay == Both);
    CHECK(p.live == Incomes);

    // Restore in pre-game menu restores both replay and live
    p.replay = Hidden;
    p.live = Hidden;
    CHECK(p.OnRestore(false, false, true) == Both);
    CHECK(p.replay == Both);
    CHECK(p.live == Incomes);
}

static void TestF4Cycle()
{
    auto advance = [](Mode& mode, bool& scoreboard, int enabled) {
        F4Step step = NextF4(mode, enabled);
        mode = step.mode;
        if (step.passToTA) scoreboard = !scoreboard;
    };

    // Live game (Incomes only): 4-step Off -> Incomes -> K/L+Off -> K/L+Incomes -> Off
    {
        Mode mode = Hidden;
        bool sb = false;
        advance(mode, sb, Incomes); CHECK(mode == Incomes && !sb);
        advance(mode, sb, Incomes); CHECK(mode == Hidden && sb);
        advance(mode, sb, Incomes); CHECK(mode == Incomes && sb);
        advance(mode, sb, Incomes); CHECK(mode == Hidden && !sb);
    }

    // Replay with totals enabled (Both): 8-step Off -> Incomes -> Totals -> Both -> K/L+... -> Off
    {
        Mode mode = Hidden;
        bool sb = false;
        advance(mode, sb, Both); CHECK(mode == Incomes && !sb);
        advance(mode, sb, Both); CHECK(mode == Totals && !sb);
        advance(mode, sb, Both); CHECK(mode == Both && !sb);
        advance(mode, sb, Both); CHECK(mode == Hidden && sb);
        advance(mode, sb, Both); CHECK(mode == Incomes && sb);
        advance(mode, sb, Both); CHECK(mode == Totals && sb);
        advance(mode, sb, Both); CHECK(mode == Both && sb);
        advance(mode, sb, Both); CHECK(mode == Hidden && !sb);
    }

    // Totals-only edge case: 4-step Off -> Totals -> K/L+Off -> K/L+Totals -> Off
    {
        Mode mode = Hidden;
        bool sb = false;
        advance(mode, sb, Totals); CHECK(mode == Totals && !sb);
        advance(mode, sb, Totals); CHECK(mode == Hidden && sb);
        advance(mode, sb, Totals); CHECK(mode == Totals && sb);
        advance(mode, sb, Totals); CHECK(mode == Hidden && !sb);
    }
}

int main()
{
    TestConversionsAndClamping();
    TestLoadAndUpgradeDefaults();
    TestLiveGamePreservesReplayPreference();
    TestReplaySessionPreservesLivePreference();
    TestUncheckingTotalsCategoriesDoesNotClobberReplayPreference();
    TestPreGameMenuBehavior();
    TestF4Cycle();
    std::printf("economy_view_state_test: all checks passed\n");
    return 0;
}
