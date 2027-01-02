#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

namespace CommanderInitialSyncLogic
{
	constexpr uint8_t  kChatOpcode = 0x05;
	constexpr uint8_t  kCreateUnitOpcode = 0x09;
	constexpr uint8_t  kUnitStatMoveOpcode = 0x2C;
	constexpr uint8_t  kProtocolVersion = 1;
	constexpr uint8_t  kFlagPostWarp = 0x01;
	constexpr uint8_t  kFlagHasMoverSpeed = 0x02;
	constexpr int32_t  kLegacyAssistTick = 90;
	constexpr int32_t  kLegacyWarpRelocateThreshold = 64;
	constexpr int32_t  kStaleSyncMarginTicks = 2;

	constexpr size_t   kMaxDeferredPackets = 4096;
	constexpr size_t   kMaxDeferredBytes = 512u * 1024u;
	constexpr size_t   kMaxSingleDeferredPacketBytes = 8192u;

#pragma pack(push, 1)
	struct CommanderInitialSyncPacket
	{
		uint8_t  chatByte;      // 0x05 (TA chat opcode)
		uint8_t  nullText;      // 0x00 (empty chat text -> ignored by stock TA and older TADR)
		uint8_t  msgId;         // ChatHijackId::CommanderInitialSync (0x43)
		uint8_t  size;          // sizeof(CommanderInitialSyncPacket) == 65
		uint8_t  version;       // kProtocolVersion (1)
		uint8_t  ownerSlot;     // sender's local Players[] index (0..9; informational only, never matches receiver slot)
		uint16_t unitIndex;     // slot 0's UnitInGameIndex
		uint16_t unitDefId;     // slot 0's UnitID (UnitDef index)
		int16_t  health;        // UnitStruct::Health
		float    nanoframe;     // UnitStruct::Nanoframe (normally 0.0f)
		uint8_t  stateFlags;    // UnitStruct::cIsCloaked low byte (0x11 flags)
		uint8_t  occupancy;     // UnitStruct::UnitSelected & 0x03
		uint8_t  flags;         // kFlagPostWarp | kFlagHasMoverSpeed
		uint8_t  reserved0;     // 0
		int32_t  posX;          // 16.16 fixed-point X (+0x6A)
		int32_t  posZ;          // 16.16 fixed-point Z altitude (+0x6E)
		int32_t  posY;          // 16.16 fixed-point Y map depth (+0x72)
		uint16_t turnX;         // pitch (+0x64)
		uint16_t turnY;         // yaw (+0x66)
		uint16_t turnZ;         // roll (+0x68)
		uint32_t moverSpeed;    // UnitMoverStruct::Speed (+0x20) when kFlagHasMoverSpeed
		int32_t  gameTime;      // sender's GameTime when snapshot was captured
		uint8_t  pad[19];       // zero; final byte terminates TA's 65-byte chat buffer
	};

	struct CreateUnitPacket09
	{
		uint8_t  opcode;        // 0x09
		uint16_t unitDefId;     // +0x01
		uint16_t unitIndex;     // +0x03
		int32_t  posX;          // +0x05
		int32_t  posZ;          // +0x09
		int32_t  posY;          // +0x0D
		uint16_t turnX;         // +0x11
		uint16_t turnY;         // +0x13
		uint16_t turnZ;         // +0x15
	};
#pragma pack(pop)

	static_assert(sizeof(CommanderInitialSyncPacket) == 65,
		"CommanderInitialSyncPacket must fit one 65-byte TA CHAT_05 packet");
	static_assert(offsetof(CommanderInitialSyncPacket, pad) + sizeof(CommanderInitialSyncPacket::pad) == 65,
		"CommanderInitialSyncPacket must end with zero-initialized pad (byte 64 terminates TA chat)");
	static_assert(sizeof(CreateUnitPacket09) == 23,
		"CreateUnitPacket09 must match TA's 0x17-byte CREATE_UNIT packet");

	// Bounds-checked LSB-first bitstream reader matching TotalA.exe SerialBitArrayRead (0x00415DC0)
	// without ever reading past byteLen.
	struct BitReader
	{
		const uint8_t* data = nullptr;
		size_t         totalBits = 0;
		size_t         bitPos = 0;

		BitReader() = default;
		BitReader(const uint8_t* buf, size_t byteLen, size_t startBit = 0)
			: data(buf), totalBits(byteLen * 8u), bitPos(startBit)
		{
		}

		bool ReadBits(unsigned count, uint32_t& out)
		{
			if (!data || count == 0 || count > 32 || bitPos > totalBits || count > totalBits - bitPos)
				return false;
			uint32_t value = 0;
			for (unsigned i = 0; i < count; ++i)
			{
				const size_t pos = bitPos + i;
				const uint32_t bit = (static_cast<uint32_t>(data[pos >> 3]) >> (pos & 7u)) & 1u;
				value |= (bit << i);
			}
			bitPos += count;
			out = value;
			return true;
		}
	};

	// Exact TA grid coordinate formula from FUN_00485a40 (0x485BA0..0x485BCD) and
	// FUN_0048b3f0 (0x48B619..0x48B64A):
	//   (int16_t)((fixedPos + footprintTiles * -0x80000 + 0x80000) >> 20)
	inline int16_t ComputeGridPos(int32_t fixedPos, int16_t footprintTiles)
	{
		const int64_t adjusted = static_cast<int64_t>(fixedPos)
			- static_cast<int64_t>(footprintTiles) * 0x80000LL
			+ 0x80000LL;
		return static_cast<int16_t>(adjusted >> 20);
	}

	inline bool IsWorldCoordInMap(int32_t x, int32_t y, int32_t mapSizeX, int32_t mapSizeY)
	{
		return mapSizeX > 0 && mapSizeY > 0
			&& x > 0 && x < mapSizeX
			&& y > 0 && y < mapSizeY;
	}

	inline bool IsFixedCoordInMap(int32_t fixedX, int32_t fixedY, int32_t mapSizeX, int32_t mapSizeY)
	{
		return IsWorldCoordInMap(fixedX >> 16, fixedY >> 16, mapSizeX, mapSizeY);
	}

	// Decides whether the very first creation into a remote player's slot 0 during the
	// initial sync cycle should initialize complete (fullHp = 1) instead of as a nanoframe.
	// Deliberately does NOT require WholeUnitsCounters == 0: in historical replays where a
	// remote player's initial 0x09 was not recorded, they often place a building (slot 1 ->
	// WholeUnitsCounters = 1) before their commander's first 0x2C dirty-create arrives.
	// Callers track alreadySawSlot0 across ALL creations into slot 0 (commander or not),
	// so a recycled slot 0 after death never gets promoted.
	inline bool ShouldPromoteRemoteSlot0ToComplete(
		int fullHp,
		bool isRemoteActive,
		bool isSlot0,
		bool alreadySawSlot0,
		int32_t gameTime,
		uint16_t playerUnitsSkim,
		bool isStartingCommander)
	{
		if (fullHp != 0 || !isRemoteActive || !isSlot0 || alreadySawSlot0)
			return false;
		if (playerUnitsSkim == 0 || gameTime >= static_cast<int32_t>(playerUnitsSkim))
			return false;
		return isStartingCommander;
	}

	// Guards Packet_Dispatcher case 0x09 against retransmitted/duplicate initial commander
	// 0x09 packets (observed in real replays recorded at the DirectPlay layer below TA's
	// sequence deduplicator, and possible when a delayed 0x09 arrives after 0x2C dirty-create).
	// Without this guard, UNITS_CreateFromNetwork kills the live slot-0 commander and
	// recreates it as a fullHp=0 nanoframe that flashes for the entire first sync cycle.
	inline bool ShouldIgnoreDuplicateSlot0Create09(
		bool isRemoteActive,
		bool isSlot0,
		bool isUnitAlive,
		uint16_t currentUnitId,
		float currentNanoframe,
		uint16_t pktUnitDefId,
		int32_t gameTime,
		uint16_t playerUnitsSkim,
		bool isStartingCommander)
	{
		if (!isRemoteActive || !isSlot0 || !isUnitAlive)
			return false;
		if (playerUnitsSkim == 0 || gameTime >= static_cast<int32_t>(playerUnitsSkim))
			return false;
		if (pktUnitDefId == 0 || currentUnitId != pktUnitDefId)
			return false;
		if (currentNanoframe != 0.0f)
			return false;
		return isStartingCommander;
	}

	enum class Create09Action
	{
		PassThrough,
		NormalizeOwnerSlot,
		SkipDuplicate
	};

	// Classifies an incoming Packet_Dispatcher 0x09 create against the target unit's actual
	// owner block (BeginUnitsArray_p[pkt.unitIndex].cOwnerID):
	//   - SkipDuplicate: drops retransmitted initial slot-0 commander 0x09 packets (even if
	//     a transport/recorder re-queue misattributed wireOwnerSlot).
	//   - NormalizeOwnerSlot: if an initial remote slot-0 commander 0x09 arrives under a
	//     different sender slot (e.g. tplayx.dll Overflow correction 2 replacing lpidFrom),
	//     replaces arg1 ownerSlot with targetUnitOwnerSlot so UNITS_CreateFromNetwork (0x4861D0)
	//     credits the slot's true owner block instead of drifting two players' UnitsNumber counts.
	//   - PassThrough: forwards unchanged to 0x4861D0.
	inline Create09Action DecideCreate09Action(
		uint32_t wireOwnerSlot,
		bool isTargetUnitRemoteActive,
		uint8_t targetUnitOwnerSlot,
		bool isTargetUnitSlot0,
		bool isTargetUnitAlive,
		uint16_t currentUnitId,
		float currentNanoframe,
		uint16_t pktUnitDefId,
		int32_t gameTime,
		uint16_t playerUnitsSkim,
		bool isStartingCommander)
	{
		if (ShouldIgnoreDuplicateSlot0Create09(
				isTargetUnitRemoteActive,
				isTargetUnitSlot0,
				isTargetUnitAlive,
				currentUnitId,
				currentNanoframe,
				pktUnitDefId,
				gameTime,
				playerUnitsSkim,
				isStartingCommander))
		{
			return Create09Action::SkipDuplicate;
		}

		if (isTargetUnitRemoteActive &&
			isTargetUnitSlot0 &&
			isStartingCommander &&
			playerUnitsSkim > 0 &&
			gameTime < static_cast<int32_t>(playerUnitsSkim) &&
			targetUnitOwnerSlot < 10 &&
			targetUnitOwnerSlot != (wireOwnerSlot & 0xFFu))
		{
			return Create09Action::NormalizeOwnerSlot;
		}

		return Create09Action::PassThrough;
	}

	inline bool ShouldRestoreZeroHealthOnNanoCompletion(
		bool nanoCompletedNow,
		int16_t currentHealth,
		int16_t pktHealth)
	{
		return nanoCompletedNow && currentHealth <= 0 && pktHealth > 0;
	}

	struct SeatTargetInfo
	{
		bool     active = false;
		uint8_t  playerType = 0;
		uint32_t dpid = 0;
	};

	// Selects a destination DirectPlayID for replaying a deferred 0x05 message through
	// Packet_Dispatcher: 0x453E1F rejects 0xFFFFFFFF, 0x453E4F requires My_PlayerType != 0,
	// and 0x454821 requires PlayerActive != 0. Prefers the local human seat so deferral
	// avoids the racy shared ta->hapinet.toDpid field during concurrent state-5 pumps.
	inline uint32_t SelectDeferredReceiveToDpid(
		uint32_t localPlayerIndex,
		const SeatTargetInfo (&seats)[10],
		uint32_t fallbackDpid)
	{
		const auto isUsable = [](const SeatTargetInfo& s) {
			return s.active && s.playerType != 0 && s.dpid != 0 && s.dpid != 0xFFFFFFFFu;
		};
		if (localPlayerIndex < 10 && isUsable(seats[localPlayerIndex]))
			return seats[localPlayerIndex].dpid;
		for (uint32_t i = 0; i < 10; ++i)
		{
			if (isUsable(seats[i]))
				return seats[i].dpid;
		}
		return (fallbackDpid != 0xFFFFFFFFu) ? fallbackDpid : 0u;
	}

	// Exact byte length of legacy GhostComFixAssist's tick-90 synthetic 0x2C packet:
	//   8 (0x2c) + 16 (size) + 32 (gameTime=90) + 16 (unitIndex=0) + sigBits (unitDefId)
	//   + 3 (bits=4) + 64 (fromX,fromY,toX,toY) + 16 (0xFFFF) = 155 + sigBits bits.
	// Genuine Send_UnitStatAndMove_2C (0x0048B710) unconditionally appends a '1' full-sync bit
	// followed by UnitMove_Serialize (0x0048B200), so its byte length is always strictly larger
	// and its trailing full-sync bit is always 1.
	inline size_t LegacyGhostComAssistPacketBytes(unsigned sigBits)
	{
		return (155u + sigBits + 7u) / 8u;
	}

	struct LegacyGhostComAssist2C
	{
		int32_t  wireGameTime = 0;
		uint16_t unitDefId = 0;
		uint16_t fromX = 0;
		uint16_t fromY = 0;
		uint16_t toX = 0;
		uint16_t toY = 0;
	};

	inline bool ParseLegacyGhostComAssist2C(
		const uint8_t* data,
		size_t bufCap,
		unsigned sigBits,
		LegacyGhostComAssist2C& out)
	{
		if (!data || bufCap < 3 || data[0] != kUnitStatMoveOpcode || sigBits == 0 || sigBits > 16)
			return false;

		const uint16_t declaredLen = static_cast<uint16_t>(
			static_cast<uint16_t>(data[1]) | (static_cast<uint16_t>(data[2]) << 8));
		const size_t expectedLen = LegacyGhostComAssistPacketBytes(sigBits);
		if (declaredLen != expectedLen || declaredLen > bufCap)
			return false;

		BitReader br(data, declaredLen);
		uint32_t opcode = 0, size = 0, wireTime = 0, unitIdx = 0;
		uint32_t defId = 0, bits = 0, fx = 0, fy = 0, tx = 0, ty = 0, sentinel = 0;

		if (!br.ReadBits(8, opcode) || opcode != kUnitStatMoveOpcode) return false;
		if (!br.ReadBits(16, size) || size != declaredLen) return false;
		if (!br.ReadBits(32, wireTime) || static_cast<int32_t>(wireTime) != kLegacyAssistTick) return false;
		if (!br.ReadBits(16, unitIdx) || unitIdx != 0) return false;
		if (!br.ReadBits(sigBits, defId) || defId == 0) return false;
		if (!br.ReadBits(3, bits) || bits != 4u) return false;
		if (!br.ReadBits(16, fx) || !br.ReadBits(16, fy)) return false;
		if (!br.ReadBits(16, tx) || !br.ReadBits(16, ty)) return false;
		if (!br.ReadBits(16, sentinel) || sentinel != 0xFFFFu) return false;

		// If the trailing full-sync bit falls inside declaredLen, it must be 0.
		if (br.bitPos < br.totalBits)
		{
			uint32_t fullSyncBit = 1;
			if (!br.ReadBits(1, fullSyncBit) || fullSyncBit != 0)
				return false;
		}

		out.wireGameTime = static_cast<int32_t>(wireTime);
		out.unitDefId = static_cast<uint16_t>(defId);
		out.fromX = static_cast<uint16_t>(fx);
		out.fromY = static_cast<uint16_t>(fy);
		out.toX = static_cast<uint16_t>(tx);
		out.toY = static_cast<uint16_t>(ty);
		return true;
	}

	// Non-mutating peek of MoveClassRemoteLand's first waypoint (fromX, fromY) at the current
	// SerialBitArray cursor inside Receive_UnitStatAndMove_2C (0x0048B9B6).
	inline bool PeekGroundDirty2CPosition(
		const uint8_t* pktData,
		size_t declaredLen,
		unsigned dwordOfs,
		unsigned bitOfs,
		uint16_t& outX,
		uint16_t& outY)
	{
		if (!pktData || declaredLen < 3 || bitOfs >= 32)
			return false;
		const size_t startBit = static_cast<size_t>(dwordOfs) * 32u + static_cast<size_t>(bitOfs);
		BitReader br(pktData, declaredLen, startBit);
		uint32_t blocked = 0, pointCount = 0, fx = 0, fy = 0;
		if (!br.ReadBits(1, blocked)) return false;
		if (!br.ReadBits(2, pointCount) || pointCount == 0) return false;
		if (!br.ReadBits(16, fx) || !br.ReadBits(16, fy)) return false;
		outX = static_cast<uint16_t>(fx);
		outY = static_cast<uint16_t>(fy);
		return true;
	}

	enum class LegacyAssistAction
	{
		Drop,
		CreateAtFrom,
		RelocateWarp,
		IgnoreBenign
	};

	inline LegacyAssistAction DecideLegacyAssistAction(
		int32_t localGameTime,
		uint16_t playerUnitsSkim,
		int32_t priorLastUnitStateTick,
		uint16_t currentUnitId,
		bool isTransported,
		int32_t currentX,
		int32_t currentY,
		const LegacyGhostComAssist2C& pkt)
	{
		if (playerUnitsSkim == 0 || localGameTime >= static_cast<int32_t>(playerUnitsSkim))
			return LegacyAssistAction::Drop;
		if (isTransported)
			return LegacyAssistAction::Drop;
		if (currentUnitId == 0)
			return LegacyAssistAction::CreateAtFrom;
		if (currentUnitId != pkt.unitDefId)
			return LegacyAssistAction::Drop;
		if (priorLastUnitStateTick > pkt.wireGameTime + kStaleSyncMarginTicks)
			return LegacyAssistAction::IgnoreBenign;

		const int32_t dx = currentX - static_cast<int32_t>(pkt.fromX);
		const int32_t dy = currentY - static_cast<int32_t>(pkt.fromY);
		if (dx > kLegacyWarpRelocateThreshold || dx < -kLegacyWarpRelocateThreshold ||
			dy > kLegacyWarpRelocateThreshold || dy < -kLegacyWarpRelocateThreshold)
		{
			return LegacyAssistAction::RelocateWarp;
		}
		return LegacyAssistAction::IgnoreBenign;
	}

	// Sender identity is bound by the caller resolving fromDpid -> owner and verified by
	// globally unique expectedSlot0UnitIndex. pkt.ownerSlot is the sender's local Players[]
	// slot (always 0 for a remote human, while the receiver sees that player in slots 1..9),
	// so it is bounds-checked (< 10) rather than compared against the receiver's slot index.
	inline bool ValidateCommanderInitialSyncPacket(
		const CommanderInitialSyncPacket& pkt,
		uint8_t expectedMsgId,
		uint16_t expectedSlot0UnitIndex,
		uint32_t unitDefCount,
		int32_t mapSizeX,
		int32_t mapSizeY)
	{
		if (pkt.chatByte != kChatOpcode || pkt.nullText != 0x00 ||
			pkt.msgId != expectedMsgId || pkt.size != sizeof(CommanderInitialSyncPacket) ||
			pkt.version != kProtocolVersion)
			return false;
		if (pkt.ownerSlot >= 10)
			return false;
		if (pkt.unitIndex == 0 || pkt.unitIndex != expectedSlot0UnitIndex)
			return false;
		if (pkt.unitDefId == 0 || static_cast<uint32_t>(pkt.unitDefId) >= unitDefCount)
			return false;
		if (pkt.health < 0)
			return false;
		if (!std::isfinite(pkt.nanoframe) || pkt.nanoframe < 0.0f || pkt.nanoframe > 1.0f)
			return false;
		if (pkt.gameTime < 0)
			return false;
		if (!IsFixedCoordInMap(pkt.posX, pkt.posY, mapSizeX, mapSizeY))
			return false;
		return true;
	}

	enum class SyncApplyAction
	{
		Reject,
		CreateAndApplyFull,
		ApplyFull,
		RepairNanoframeAndStateOnly
	};

	inline SyncApplyAction DecideCommanderInitialSyncAction(
		int32_t localGameTime,
		uint16_t playerUnitsSkim,
		int32_t ownerLastUnitStateTick,
		uint16_t currentUnitId,
		bool isTransported,
		const CommanderInitialSyncPacket& pkt)
	{
		if (playerUnitsSkim == 0 || localGameTime >= static_cast<int32_t>(playerUnitsSkim))
			return SyncApplyAction::Reject;
		if (isTransported)
			return SyncApplyAction::Reject;
		if (currentUnitId == 0)
			return SyncApplyAction::CreateAndApplyFull;
		if (currentUnitId != pkt.unitDefId)
			return SyncApplyAction::Reject;

		const bool isPostWarp = (pkt.flags & kFlagPostWarp) != 0;
		if (!isPostWarp && ownerLastUnitStateTick > pkt.gameTime + kStaleSyncMarginTicks)
			return SyncApplyAction::RepairNanoframeAndStateOnly;
		return SyncApplyAction::ApplyFull;
	}

	struct DeferredPacket
	{
		uint32_t             fromDpid = 0;
		uint32_t             toDpid = 0;
		std::vector<uint8_t> bytes;
	};

	class DeferredPacketQueue
	{
	public:
		bool Push(uint32_t fromDpid, uint32_t toDpid, const uint8_t* data, size_t len)
		{
			if (!data || len == 0 || len > kMaxSingleDeferredPacketBytes)
			{
				++m_dropped;
				return false;
			}
			if (m_queue.size() >= kMaxDeferredPackets || m_totalBytes + len > kMaxDeferredBytes)
			{
				++m_dropped;
				return false;
			}
			DeferredPacket pkt;
			pkt.fromDpid = fromDpid;
			pkt.toDpid = toDpid;
			pkt.bytes.assign(data, data + len);
			m_totalBytes += len;
			m_queue.push_back(std::move(pkt));
			return true;
		}

		bool Pop(DeferredPacket& out)
		{
			if (m_queue.empty())
				return false;
			out = std::move(m_queue.front());
			m_totalBytes -= out.bytes.size();
			m_queue.pop_front();
			return true;
		}

		void Clear()
		{
			m_queue.clear();
			m_totalBytes = 0;
		}

		bool Empty() const { return m_queue.empty(); }
		size_t Count() const { return m_queue.size(); }
		size_t TotalBytes() const { return m_totalBytes; }
		size_t DroppedCount() const { return m_dropped; }

	private:
		std::deque<DeferredPacket> m_queue;
		size_t                     m_totalBytes = 0;
		size_t                     m_dropped = 0;
	};
}
