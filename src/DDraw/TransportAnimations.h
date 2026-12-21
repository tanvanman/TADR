#pragma once

#include "config.h"

class SingleHook;
struct UnitStruct;

namespace TransportAnimations
{
	void Install();
	void Shutdown();
	void NotifyTransportScript(const UnitStruct* carrier);
#if HARDWARE_RENDERER_ENABLE
	const SingleHook* DrawCallHook();
	void SetDrawTarget(unsigned long target);
#endif
}
