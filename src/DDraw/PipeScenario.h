#pragma once

#ifdef TADR_DEBUG_PIPE

#include "PipeDriving.h"

// scenario_apply: a tacli scenario wire (tasim_wire v1) applied on TA's thread at the in-play frame
// callback, the way Impure's applier applies it. The job, or NULL with the reason in `err`.
std::unique_ptr<PipeJob> PipeScenarioApply(const std::string& path, std::string& err);

// The in-play frame callback, before the queue drains there: issues what an earlier apply left for
// later, the delayed orders and the scheduled creates.
void PipeScenarioTick();

// The level teardown 0x491B60, on the game thread: what is pending belongs to the level that ended.
void PipeScenarioLevelEnded();

#endif // TADR_DEBUG_PIPE
