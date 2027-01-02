#pragma once

// Bounds on the messages about units that other players' machines send: creates, attachments, damage,
// deaths, shots, script starts, switches, finished builds, gifts, and features damaged. A message with an
// index outside the engine's arrays, or that the engine would fault on, is dropped and logged once per
// kind; every other message is handled as before. The rules are UnitMessage.h's.
//
// It says nothing about who may send what, but for one case it asks LeaverCargoFix about.

struct PlayerStruct;

namespace UnitMessageGuard
{
	// Idempotent. Each site is checked and patched on its own, and logged when its bytes are not stock.
	void Install();
	void Shutdown();

	// The step that a 0x2C makes after its list, 0x48BA28..0x48BA5D: of every unit of its sender's.
	void StepUnits(const PlayerStruct& player);
}
