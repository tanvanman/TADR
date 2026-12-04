#pragma once

#include "config.h"

#if MULTI_TRANSPORT_ORDERS_ENABLE

// MultiTransportOrders -- coordinated per-click Load and Unload assignment when multiple
// transports are selected.
//
// Loading (2+ transports selected, Load command or pure-transport smart-click Load):
//   - Immediately assigns each clicked target to the nearest eligible, unassigned transport
//     (2D XZ distance from projected end-of-queue position when Shift-queuing, deterministic
//     tie-break by UnitInGameIndex), allocating one pickup per eligible transport per
//     operation without hardcoding capacity==1 or regressing single-transport multi-load.
//   - Blocks duplicate target clicks (already assigned in session, already targeted by a
//     selected transport's pending Pickup, or already carried).
//   - Terminates Load mode via TA's native STOP reset (0x004990A3) once every eligible
//     transport has been assigned.
//
// Unloading (2+ transports selected, Unload command):
//   - Immediately assigns each clicked destination to one eligible transport, ordered strictly
//     by chronological successful pickup order (tracked per cargo slot on AttachUnit_Apply
//     for the local human player only, preserved across deselection/reselection).
//   - Supports early Shift-queued Unloads before pickups complete (en-route transports with
//     unpaired pending Pickup orders sort deterministically behind already-loaded transports).
//   - Terminates Unload mode via TA's native STOP reset once every eligible transport has
//     been assigned.
//
// Pure local UI command dispatch using TA's native ORDERS_NewMainOrder2Unit (0x0043AFC0):
// no new network packets, no simulation state changes, replay/watcher safe, and resets
// cleanly across games in the same process.
//
// Four byte-verified hooks (disjoint from Recorder plugins and other DDraw hooks):
//   - 0x0048AD25 (5-byte CALL 0x0048C9B0 in AttachUnit_Apply): local pickup-order tracking
//   - 0x0048CF30 (7 bytes, MOUSE_EVENT_2UnitOrder_ entry): coordinated Load/Unload dispatch
//   - 0x0048D220 (6 bytes, ResolveSelectionCursor entry): cursor gating & session reset
//   - 0x00499092 (5 bytes, battlefield click Shift-latch): native STOP reset on exhaustion

namespace MultiTransportOrders
{
	void Install();
	void Shutdown();
}

#endif // MULTI_TRANSPORT_ORDERS_ENABLE
