#pragma once

struct UnitStruct;

namespace TransportAnimations
{
	void Install();
	void Shutdown();
	void NotifyTransportScript(const UnitStruct* carrier);
}
