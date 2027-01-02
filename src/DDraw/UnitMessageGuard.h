#pragma once

// Bounds on the messages about units that other players' machines send: creates, attachments, damage,
// deaths, shots, script starts, switches, finished builds, gifts, and features damaged. A message with an
// index outside the engine's arrays, or that the engine would fault on, is dropped and logged once per
// kind; every other message is handled as before. The rules are UnitMessage.h's.
//
// It says nothing about who may send what, but for the case it asks LeaverCargoFix and LuaUnits about.

namespace UnitMessageGuard
{
	// Idempotent. Each site is checked and patched on its own, and logged when its bytes are not stock.
	void Install();
	void Shutdown();

	// What a create that passed goes to in place of the engine's 0x4861D0(player, record), which ends as
	// that does or jumps on to it: UnitIdentity looks for the return address. Null: the engine's again.
	void CreateThrough(void (*create)());
}
