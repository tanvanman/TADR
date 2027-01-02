#pragma once

// FactoryPadFacing -- a unit made on a factory's pad faces the pad from the moment it is created
// and attached, across single-player, multiplayer, offline replays, and live replays.
//
// Root causes in stock TotalA.exe:
//   1. Attach leaves heading alone: BuildingBuild (0x402640) creates the new unit (0x485F50 at
//      0x4028EA) with its def's BuildAngle as its heading (def +0x210 to unit +0x66 at
//      0x4860E6..0x4860ED; 0x4862FA..0x486301 for CreateFromNetwork 0x4861D0). Few mobile units set
//      the tag, so that is 0, north. It attaches the unit to the pad piece at once (0x48AAC0 at
//      0x402948, applying 0x0A through AttachUnit_Apply 0x48AB70), and the attach leaves the unit's
//      turn alone until the unit's movement pass (0x43D6D0 -> 0x43E180).
//   2. Subpacket pacer splits 0x09 and 0x0A across ticks: in multiplayer, .tad replays, and TAF
//      live replays, the queued network splitter (0x463790, called by 0x462F30) schedules subpackets
//      from a single aggregate frame onto consecutive GameTime ticks (its last-tick field at
//      this+0 is never updated after init in 0x462D90, so dt clamps to 30 and rate defaults to
//      1 subpacket/tick; even at higher rates the initial threshold 0 advances the tick after
//      subpacket 0). Thus 0x09 (CreateUnit) runs on tick T while the immediately following 0x0A
//      (AttachUnit) is held back until tick T+1, rendering the unit unattached and facing north on
//      tick T before 0x48ACA7 ever runs.
//   3. Separate-packet 0x09 / 0x0A delivery: local AI builds send 0x09 from the AI's DPID and 0x0A
//      from the host's DPID (0x44FDB0), and 0x4628D0's 1066-byte frame boundary or raw receive mode
//      can also deliver 0x09 in an earlier packet than 0x0A.
//   4. Hardware-renderer smooth-motion interpolation: when a unit renders facing north on tick T
//      (or reuses a recently freed unit slot and Object3do address) and snaps to the pad's heading
//      on attach, ModelCapture's pose history interpolates Turn() 180 degrees across tick T+1.
//
// Fix:
//   - Hook AttachUnit_Apply at 0x0048ACA7 (6 bytes, `mov [esi+0x110],edx`): whenever an unfinished
//     unit (Nanoframe != 0.0f) is attached to a visible piece (piece >= 0) of any carrier, apply
//     0x43E180(&child->Turn, carrier, piece) and clear HW pose history for child->Object3do.
//     Stock BuildingBuild checks UnitStructure_State at 0x40277B, so non-structure carriers only
//     reach 0x48ACA7 via scripted or custom attaches; dropping the structure check is harmless and
//     matches the movement pass (0x43D78E..0x43D7A1), which writes the same turn for any carrier.
//     Finished units (transport cargo, aircraft on air repair pads, and save-game load attach at
//     0x4871FF) have Nanoframe == 0.0f and are untouched.
//   - When FACTORY_PAD_FACING_PACER_ENABLE is 1, hook the subpacket pacer's tick advance at
//     0x00463A82 (6 bytes, `mov edx,[esp+34h]; mov ecx,ebp`, in 0x463790's paced loop; disjoint
//     from NetTransportGuard's 0x4638DB..0x463951 and 0x463ABB..0x463BA0): when a 0x09 CreateUnit
//     is immediately followed in the same frame by a 0x0A AttachUnit attaching that same unit slot
//     to a non-zero carrier, jump to 0x463A8F (the stock "not due" target) so both messages share
//     tick T. On that paired 0x0A, compensate dueTick and ebx if stock would have advanced twice
//     across the pair, so every later subpacket in the frame keeps its exact stock tick. Receive-
//     side only, so mixed DLL versions interoperate. When FACTORY_PAD_FACING_PACER_ENABLE is 0,
//     0x463A82 stays stock.
//   - Redirect CreateFromNetwork's call to AdjustUnitAltitude at 0x00486306 (`call 0x0048A870`,
//     after 0x486301 writes BuildAngle; disjoint from UnitIdentity/unitrotate 0x4861D0,
//     CommanderInitialSync 0x4862B8/0x486312, ExtraWeapons/Recorder 0x4862C4): clear HW pose
//     history for the freshly created Object3do, match the raw 0x09 pad position against same-
//     owner finished builders' pieces via 0x43E060 before 0x48A870 can alter altitude, invoke
//     0x48A870 with the stock BuildAngle so ground-plate altitude sampling (0x48A490) stays stock,
//     and only then write the matched pad's Turn via 0x43E180. Only the network create (0x453D40)
//     and unit resync (0x48B3F0, 0x48B920) reach 0x4861D0; local creation does not.
//   - ModelCapture drops a unit's previous pose when its last capture was finished (raw Nanoframe 0)
//     and it is now a nanoframe: a new unit in a recycled slot and Object3do block, created locally
//     or remotely, then never interpolates from the dead unit's pose.

namespace FactoryPadFacing
{
	void Install();
	void Shutdown();
}
