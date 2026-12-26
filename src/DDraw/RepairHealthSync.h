#pragma once

struct UnitStruct;

namespace RepairHealthSync
{
	void Install();
	void Shutdown();
	bool IsInstalled();
	// Called by the shared nanoframe-render entry hook. Any temporary display
	// substitution is restored by this module's matching renderer-exit hooks.
	void BeginNanoframeDraw(UnitStruct* unit);
	// Read-only accessor matching BeginNanoframeDraw's exact validity conditions
	// without mutating UnitStruct::Nanoframe or internal correction state.
	float DisplayNanoframe(const UnitStruct* unit);
}
