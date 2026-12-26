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
	// Maps the shared substituted draw model (&g_view.header) back to the
	// real transport's Object3doStruct* so per-unit renderer identity does
	// not collide when multiple remote transports animate in the same frame.
	const void* CanonicalObject(const void* object);
#endif
}
