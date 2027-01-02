// Offline unit test for CommanderInitialSyncLogic.h.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined commander_initial_sync_test.cpp -o t && ./t
//   cl /EHsc /O2 commander_initial_sync_test.cpp

#include "../CommanderInitialSyncLogic.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

using namespace CommanderInitialSyncLogic;

namespace
{
	int g_failures = 0;
	int g_checks = 0;

	#define CHECK(cond, ...) \
		do { \
			++g_checks; \
			if (!(cond)) { \
				++g_failures; \
				std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
				std::printf(__VA_ARGS__); \
				std::puts(""); \
			} \
		} while (0)

	CommanderInitialSyncPacket MakeValidSyncPacket(
		uint8_t senderLocalSlot,
		uint16_t unitIndex,
		uint16_t unitDefId = 172,
		int16_t health = 3075,
		float nanoframe = 0.0f,
		uint8_t flags = kFlagHasMoverSpeed,
		int32_t gameTime = 5)
	{
		CommanderInitialSyncPacket pkt{};
		pkt.chatByte = kChatOpcode;
		pkt.nullText = 0x00;
		pkt.msgId = 0x43;
		pkt.size = sizeof(CommanderInitialSyncPacket);
		pkt.version = kProtocolVersion;
		pkt.ownerSlot = senderLocalSlot;
		pkt.unitIndex = unitIndex;
		pkt.unitDefId = unitDefId;
		pkt.health = health;
		pkt.nanoframe = nanoframe;
		pkt.stateFlags = 0x01;
		pkt.occupancy = 0x01;
		pkt.flags = flags;
		pkt.posX = 3793 << 16;
		pkt.posZ = 85 << 16;
		pkt.posY = 6527 << 16;
		pkt.turnX = 0;
		pkt.turnY = 0;
		pkt.turnZ = 0;
		pkt.moverSpeed = 0x00018000u;
		pkt.gameTime = gameTime;
		return pkt;
	}

	void TestValidateChat0x43AcceptsRemoteHumanSlot0()
	{
		// Every remote human sends pkt.ownerSlot == 0 (their local Players[0]), while the
		// receiver sees them in slots 1..9 and identifies them by fromDpid + unitIndex.
		for (uint16_t slot = 1; slot < 10; ++slot)
		{
			const uint16_t uIdx = static_cast<uint16_t>(slot * 1500u + 1u);
			const CommanderInitialSyncPacket pkt = MakeValidSyncPacket(/*senderLocalSlot=*/0, uIdx);
			const auto* raw = reinterpret_cast<const uint8_t*>(&pkt);
			CHECK(raw[64] == 0x00, "byte 64 of 0x43 chat envelope must stay NUL");
			CHECK(ValidateCommanderInitialSyncPacket(pkt, 0x43, uIdx, 500, 12000, 12000),
				"remote human 0x43 with senderLocalSlot=0 must pass for receiver slot %u", slot);
		}

		// Local AI hosted on sender slot 3 is also valid when unitIndex matches.
		const CommanderInitialSyncPacket aiPkt = MakeValidSyncPacket(/*senderLocalSlot=*/3, 9001);
		CHECK(ValidateCommanderInitialSyncPacket(aiPkt, 0x43, 9001, 500, 12000, 12000),
			"remote AI 0x43 with senderLocalSlot=3 must pass");

		// Reject wrong unitIndex (cross-player spoofing).
		const CommanderInitialSyncPacket wrongIdx = MakeValidSyncPacket(0, 1501);
		CHECK(!ValidateCommanderInitialSyncPacket(wrongIdx, 0x43, 9001, 500, 12000, 12000),
			"wrong unitIndex must be rejected");

		// Reject out-of-range ownerSlot (>= 10).
		const CommanderInitialSyncPacket badSlot = MakeValidSyncPacket(10, 9001);
		CHECK(!ValidateCommanderInitialSyncPacket(badSlot, 0x43, 9001, 500, 12000, 12000),
			"ownerSlot >= 10 must be rejected");

		// Reject negative health.
		const CommanderInitialSyncPacket negHp = MakeValidSyncPacket(0, 9001, 172, -1);
		CHECK(!ValidateCommanderInitialSyncPacket(negHp, 0x43, 9001, 500, 12000, 12000),
			"negative health must be rejected");

		// Reject NaN / out-of-range nanoframe.
		const CommanderInitialSyncPacket nanNano =
			MakeValidSyncPacket(0, 9001, 172, 3075, std::numeric_limits<float>::quiet_NaN());
		CHECK(!ValidateCommanderInitialSyncPacket(nanNano, 0x43, 9001, 500, 12000, 12000),
			"NaN nanoframe must be rejected");

		const CommanderInitialSyncPacket overNano = MakeValidSyncPacket(0, 9001, 172, 3075, 1.5f);
		CHECK(!ValidateCommanderInitialSyncPacket(overNano, 0x43, 9001, 500, 12000, 12000),
			"nanoframe > 1.0 must be rejected");

		// Reject out-of-map coordinates.
		CommanderInitialSyncPacket oob = MakeValidSyncPacket(0, 9001);
		oob.posX = 13000 << 16;
		CHECK(!ValidateCommanderInitialSyncPacket(oob, 0x43, 9001, 500, 12000, 12000),
			"out-of-map posX must be rejected");
	}

	void TestDecideCreate09ActionAmethystAbyssRegression()
	{
		// Exact replay 210782.tad scenario:
		//   TAG_MEALS is slot 8 (uIdx=9001, CORCOM def=172).
		//   tplayx.dll Overflow correction 2 delivers Pkt[1469]'s two 0x09(9001) subpackets
		//   with wireOwnerSlot = 1 (N_Flip).

		// 1st 0x09(9001) with wireOwnerSlot=1 while unit[9001] is empty -> normalize to slot 8
		// so UNITS_CreateFromNetwork increments Players[8].UnitsNumber instead of Players[1].
		CHECK(DecideCreate09Action(
			/*wireOwnerSlot=*/1,
			/*isTargetUnitRemoteActive=*/true,
			/*targetUnitOwnerSlot=*/8,
			/*isTargetUnitSlot0=*/true,
			/*isTargetUnitAlive=*/false,
			/*currentUnitId=*/0,
			/*currentNanoframe=*/0.0f,
			/*pktUnitDefId=*/172,
			/*gameTime=*/0,
			/*playerUnitsSkim=*/1500,
			/*isStartingCommander=*/true) == Create09Action::NormalizeOwnerSlot,
			"first misattributed slot-0 commander 0x09 must normalize ownerSlot to slot 8");

		// 2nd 0x09(9001) with wireOwnerSlot=1 after unit[9001] was created complete -> skip!
		CHECK(DecideCreate09Action(
			/*wireOwnerSlot=*/1,
			/*isTargetUnitRemoteActive=*/true,
			/*targetUnitOwnerSlot=*/8,
			/*isTargetUnitSlot0=*/true,
			/*isTargetUnitAlive=*/true,
			/*currentUnitId=*/172,
			/*currentNanoframe=*/0.0f,
			/*pktUnitDefId=*/172,
			/*gameTime=*/0,
			/*playerUnitsSkim=*/1500,
			/*isStartingCommander=*/true) == Create09Action::SkipDuplicate,
			"second misattributed slot-0 commander 0x09 must be skipped as duplicate");

		// 3rd..14th 0x09(9001) with true wireOwnerSlot=8 -> also skipped as duplicate.
		CHECK(DecideCreate09Action(
			/*wireOwnerSlot=*/8,
			/*isTargetUnitRemoteActive=*/true,
			/*targetUnitOwnerSlot=*/8,
			/*isTargetUnitSlot0=*/true,
			/*isTargetUnitAlive=*/true,
			/*currentUnitId=*/172,
			/*currentNanoframe=*/0.0f,
			/*pktUnitDefId=*/172,
			/*gameTime=*/0,
			/*playerUnitsSkim=*/1500,
			/*isStartingCommander=*/true) == Create09Action::SkipDuplicate,
			"subsequent same-owner slot-0 commander 0x09 must be skipped as duplicate");

		// Normal first 0x09 with matching wireOwnerSlot=8 -> PassThrough.
		CHECK(DecideCreate09Action(
			/*wireOwnerSlot=*/8,
			/*isTargetUnitRemoteActive=*/true,
			/*targetUnitOwnerSlot=*/8,
			/*isTargetUnitSlot0=*/true,
			/*isTargetUnitAlive=*/false,
			/*currentUnitId=*/0,
			/*currentNanoframe=*/0.0f,
			/*pktUnitDefId=*/172,
			/*gameTime=*/0,
			/*playerUnitsSkim=*/1500,
			/*isStartingCommander=*/true) == Create09Action::PassThrough,
			"normal matching-owner initial commander 0x09 must pass through unchanged");

		// Upper garbage bits in wireOwnerSlot must be masked to low byte (matching 0x4861D8).
		CHECK(DecideCreate09Action(
			/*wireOwnerSlot=*/0x12345608u,
			/*isTargetUnitRemoteActive=*/true,
			/*targetUnitOwnerSlot=*/8,
			/*isTargetUnitSlot0=*/true,
			/*isTargetUnitAlive=*/false,
			/*currentUnitId=*/0,
			/*currentNanoframe=*/0.0f,
			/*pktUnitDefId=*/172,
			/*gameTime=*/0,
			/*playerUnitsSkim=*/1500,
			/*isStartingCommander=*/true) == Create09Action::PassThrough,
			"matching low-byte wireOwnerSlot with upper stack garbage must pass through");

		// Non-slot-0 unit or non-commander or post-Skim or non-remote must PassThrough.
		CHECK(DecideCreate09Action(1, true, 8, false, false, 0, 0.0f, 172, 0, 1500, true) == Create09Action::PassThrough,
			"non-slot-0 unit must pass through");
		CHECK(DecideCreate09Action(1, true, 8, true, false, 0, 0.0f, 45, 0, 1500, false) == Create09Action::PassThrough,
			"non-commander unit must pass through");
		CHECK(DecideCreate09Action(1, true, 8, true, false, 0, 0.0f, 172, 1500, 1500, true) == Create09Action::PassThrough,
			"post-Skim 0x09 must pass through");
		CHECK(DecideCreate09Action(1, false, 0, true, false, 0, 0.0f, 172, 0, 1500, true) == Create09Action::PassThrough,
			"local player slot 0 must never be normalized or skipped");
	}

	void TestRestoreZeroHealthOnNanoCompletion()
	{
		CHECK(ShouldRestoreZeroHealthOnNanoCompletion(true, 0, 3075),
			"repairing a 0-HP nanoframe to complete must restore authoritative HP");
		CHECK(!ShouldRestoreZeroHealthOnNanoCompletion(true, 2500, 3075),
			"must not overwrite non-zero combat HP on nanoframe repair");
		CHECK(!ShouldRestoreZeroHealthOnNanoCompletion(false, 0, 3075),
			"must not touch HP if nanoframe did not just complete");
		CHECK(!ShouldRestoreZeroHealthOnNanoCompletion(true, 0, 0),
			"must not write non-positive pkt health");
	}

	void TestSyncActionsAndPromotion()
	{
		CHECK(ShouldPromoteRemoteSlot0ToComplete(0, true, true, false, 0, 1500, true),
			"first remote slot-0 commander creation before Skim must promote to fullHp=1");
		CHECK(!ShouldPromoteRemoteSlot0ToComplete(0, true, true, true, 10, 1500, true),
			"second slot-0 creation after death must not promote");
		CHECK(!ShouldPromoteRemoteSlot0ToComplete(0, true, true, false, 1500, 1500, true),
			"creation at or after Skim must not promote");

		const CommanderInitialSyncPacket stalePkt = MakeValidSyncPacket(0, 9001, 172, 3075, 0.0f, kFlagHasMoverSpeed, 5);
		CHECK(DecideCommanderInitialSyncAction(10, 1500, 12, 172, false, stalePkt) ==
			SyncApplyAction::RepairNanoframeAndStateOnly,
			"non-post-warp 0x43 behind LastUnitStateTick should only repair nanoframe and state");

		const CommanderInitialSyncPacket postWarpPkt =
			MakeValidSyncPacket(0, 9001, 172, 3075, 0.0f, kFlagPostWarp | kFlagHasMoverSpeed, 5);
		CHECK(DecideCommanderInitialSyncAction(10, 1500, 12, 172, false, postWarpPkt) ==
			SyncApplyAction::ApplyFull,
			"post-warp 0x43 must apply full position and orientation");

		CHECK(DecideCommanderInitialSyncAction(10, 1500, 0, 0, false, stalePkt) ==
			SyncApplyAction::CreateAndApplyFull,
			"missing slot-0 commander must trigger CreateAndApplyFull");

		CHECK(DecideCommanderInitialSyncAction(10, 1500, 0, 172, true, postWarpPkt) ==
			SyncApplyAction::Reject,
			"transported commander must be rejected");
	}

	void TestDeferredPacketQueue()
	{
		DeferredPacketQueue q;
		const uint8_t p1[4] = { 0x09, 0xAC, 0x00, 0x29 };
		const uint8_t p2[4] = { 0x11, 0x29, 0x23, 0x01 };
		CHECK(q.Push(0x1111u, 0u, p1, sizeof(p1)), "push p1");
		CHECK(q.Push(0x2222u, 0x3333u, p2, sizeof(p2)), "push p2");
		CHECK(q.Count() == 2 && q.TotalBytes() == 8, "queue tracks count and bytes");

		DeferredPacket out;
		CHECK(q.Pop(out) && out.fromDpid == 0x1111u && out.toDpid == 0u && out.bytes.size() == 4,
			"FIFO preserves first packet and DPIDs");
		CHECK(q.Pop(out) && out.fromDpid == 0x2222u && out.toDpid == 0x3333u && out.bytes.size() == 4,
			"FIFO preserves second packet and DPIDs");
		CHECK(q.Empty() && q.TotalBytes() == 0, "queue drains cleanly");

		std::vector<uint8_t> oversize(kMaxSingleDeferredPacketBytes + 1, 0x55);
		CHECK(!q.Push(1, 0, oversize.data(), oversize.size()) && q.DroppedCount() == 1,
			"oversize single packet must be rejected");
	}

	void TestSelectDeferredReceiveToDpid()
	{
		SeatTargetInfo seats[10]{};
		seats[0] = { true, 1, 0x1001u };
		seats[1] = { true, 3, 0x1002u };

		// Prefers the local active seat rather than racy fallback or 0.
		CHECK(SelectDeferredReceiveToDpid(0, seats, 0x9999u) == 0x1001u,
			"must prefer active local seat DPID");

		// Works when local human seat is turned remote (10-player replay funnel).
		seats[0] = { true, 3, 0x1001u };
		CHECK(SelectDeferredReceiveToDpid(0, seats, 0x9999u) == 0x1001u,
			"must accept active remote-converted seat 0 DPID");

		// Rejects inactive / playerType==0 / invalid DPID local seat and falls back to active seat.
		seats[0] = { false, 1, 0x1001u };
		CHECK(SelectDeferredReceiveToDpid(0, seats, 0x9999u) == 0x1002u,
			"inactive local seat must fall back to another active seat");
		seats[0] = { true, 0, 0x1001u };
		CHECK(SelectDeferredReceiveToDpid(0, seats, 0x9999u) == 0x1002u,
			"playerType==0 local seat must fall back (0x453E4F skips it)");
		seats[0] = { true, 1, 0xFFFFFFFFu };
		CHECK(SelectDeferredReceiveToDpid(0, seats, 0x9999u) == 0x1002u,
			"0xFFFFFFFF DPID must be rejected (0x453E1F skips it)");

		// Out-of-range localPlayerIndex falls back to first active seat.
		CHECK(SelectDeferredReceiveToDpid(10, seats, 0x9999u) == 0x1002u,
			"out-of-range localPlayerIndex must fall back to active seat");

		// If no active seat exists, falls back to valid fallbackDpid (rejecting 0xFFFFFFFF).
		SeatTargetInfo empty[10]{};
		CHECK(SelectDeferredReceiveToDpid(0, empty, 0x7777u) == 0x7777u,
			"empty seats must fall back to valid fallbackDpid");
		CHECK(SelectDeferredReceiveToDpid(0, empty, 0xFFFFFFFFu) == 0u,
			"0xFFFFFFFF fallbackDpid must return 0");
	}

	void TestGridPosAndLegacyAssist()
	{
		CHECK(ComputeGridPos(3793 << 16, 2) == static_cast<int16_t>(((static_cast<int64_t>(3793 << 16) - 2LL * 0x80000LL + 0x80000LL) >> 20)),
			"ComputeGridPos matches TA formula");
		CHECK(LegacyGhostComAssistPacketBytes(9) == 21, "sigBits=9 legacy assist is 21 bytes");
		CHECK(LegacyGhostComAssistPacketBytes(10) == 21, "sigBits=10 legacy assist is 21 bytes");
	}
}

int main()
{
	TestValidateChat0x43AcceptsRemoteHumanSlot0();
	TestDecideCreate09ActionAmethystAbyssRegression();
	TestRestoreZeroHealthOnNanoCompletion();
	TestSyncActionsAndPromotion();
	TestDeferredPacketQueue();
	TestSelectDeferredReceiveToDpid();
	TestGridPosAndLegacyAssist();

	if (g_failures == 0)
	{
		std::printf("commander_initial_sync_test: PASS (%d checks)\n", g_checks);
		return 0;
	}
	std::printf("commander_initial_sync_test: FAIL (%d of %d checks failed)\n", g_failures, g_checks);
	return 1;
}
