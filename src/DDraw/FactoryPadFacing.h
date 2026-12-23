#pragma once

// FactoryPadFacing -- a unit made on a factory's pad faces the pad from the moment it is attached.
//
// Root cause in stock TotalA.exe:
//   - BuildingBuild (0x402640) creates the new unit (0x485F50 at 0x4028EA) with its def's BuildAngle
//     as its heading (def +0x210 to unit +0x66 at 0x4860E6..0x4860ED; 0x4862FA..0x486301 for a unit
//     made from the network). Few mobile units set the tag, so that is 0, north. It attaches the unit
//     to the pad piece at once (0x48AAC0 at 0x402948, which applies the 0x0A record through
//     AttachUnit_Apply 0x48AB70), and the attach leaves the unit's turn alone.
//   - The unit takes the pad's turn only in its own movement pass, whose placement 0x43D6D0 copies
//     0x43E180(carrier, piece) -- the carrier's turn plus the piece's -- onto +0x64..+0x69
//     (0x43D78E..0x43D7A1). A remote unit, and so every unit in a replay, has that pass only when its
//     owner's 0x2C arrives (0x48BA46). A local one has it in its own tick, which is the next one when
//     its slot is below the factory's.
//   - A frame drawn in between shows the unit facing north, then turned to the pad. It happens at any
//     factory, a south-facing one (0x8000) included, and lasts one to three ticks.
//
// Fix:
//   - Hook the attach-only branch of AttachUnit_Apply at 0x0048ACA7 (6 bytes, `mov [esi+0x110],edx`,
//     after the links are made; disjoint from VtolPickupContentionFix at 0x48AC88, the detach-side
//     0x48ACAF and MultiTransportOrders at 0x48AD25).
//   - When a structure carries a unit still being built, give the unit the turn its placement would
//     give it, by the engine's own 0x43E180. The placement writes it again on the unit's next pass.
//     A transport's cargo and an aircraft on a repair pad are finished units, and are left alone.
//   - Every way a factory's unit is attached goes through 0x48AB70: the local build, the 0x0A record
//     from a remote owner (0x4553FE) or a replay, and the 0x2C full-state entry (0x48B58B). A saved
//     game's attach (0x4871FF) does too, on a unit still marked finished: its build fraction comes
//     back later (0x48727C), so the turn the save restored (0x4871A4) stands.
//   - What can read the turn before that pass is a script (XZ_ATAN at 0x480981, the recorder's
//     TURNX/TURNZ). In stock what it gets there depends on slot order and on when packets arrive.

namespace FactoryPadFacing
{
	void Install();
	void Shutdown();
}
