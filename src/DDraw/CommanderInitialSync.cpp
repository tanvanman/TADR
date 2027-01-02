#include "config.h"
#include "CommanderInitialSync.h"

#if COMMANDER_INITIAL_SYNC_ENABLE

#include "CommanderInitialSyncLogic.h"
#include "ChatHijackIds.h"
#include "GameTickHook.h"
#include "PacketChatRouter.h"
#include "StockCode.h"
#include "TenPlayerReplay.h"
#include "iddrawsurface.h"
#include "oddraw.h"
#include "commanderwarp.h"
#include "tafunctions.h"
#include "tamem.h"
#include "hook/hook.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>

namespace
{
	using namespace CommanderInitialSyncLogic;

	// ---- Engine addresses & verified stock bytes (retail TotalA.exe) ----------

	// 1. Packet_Dispatcher (0x453D40) packet-dequeue call at 0x453D94:
	//    E8 47 F7 FF FF   call 0x004534E0
	constexpr DWORD kDequeueCallSite = 0x00453D94u;
	constexpr DWORD kDequeueTarget   = 0x004534E0u;

	// 2. Packet_Dispatcher (0x453D40) state-5 drop branch at 0x45477F (9 bytes):
	//    83 FA 05            cmp edx, 5
	//    0F 84 C8 17 00 00   je  0x00455F50
	constexpr DWORD kState5DropSite = 0x0045477Fu;
	constexpr BYTE  kState5DropStock[9] = { 0x83, 0xFA, 0x05, 0x0F, 0x84, 0xC8, 0x17, 0x00, 0x00 };
	DWORD g_state5NotFiveTarget  = 0x00454788u;
	DWORD g_state5DispatchTarget = 0x004547ADu;
	DWORD g_state5DropTarget     = 0x00455F50u;

	// 3. Loading->InGame handoff in FUN_00497f40 at 0x49842F:
	//    E8 5C E3 FF FF   call 0x00496790
	constexpr DWORD kFirstFrameCallSite = 0x0049842Fu;
	constexpr DWORD kFirstFrameTarget   = 0x00496790u;

	// 4. UNITS_CreateFromNetwork (0x4861D0) call to unit init at 0x4862B8:
	//    E8 83 F7 FF FF   call 0x00485A40
	constexpr DWORD kRemoteInitCallSite = 0x004862B8u;
	constexpr DWORD kRemoteInitTarget   = 0x00485A40u;

	// 5. UNITS_CreateFromNetwork (0x4861D0) call to Los_RevealNewUnit at 0x486312:
	//    E8 A9 C7 FF FF   call 0x00482AC0
	constexpr DWORD kRemoteRevealCallSite = 0x00486312u;
	constexpr DWORD kRemoteRevealTarget   = 0x00482AC0u;

	// 6. Packet_Dispatcher (0x453D40) opcode 0x09 handler call at 0x4553E4:
	//    E8 E7 0D 03 00   call 0x004861D0
	//    Uses a naked tail-jump stub so UnitIdentity at 0x4861D0 still observes [esp]==0x4553E9.
	constexpr DWORD kCreate09CallSite = 0x004553E4u;
	constexpr DWORD kCreate09Target   = 0x004861D0u;
	DWORD g_create09TargetAddr        = kCreate09Target;

	// 7. Packet_Dispatcher (0x453D40) opcode 0x2C handler call at 0x4553F4:
	//    E8 27 65 03 00   call 0x0048B920
	constexpr DWORD kReceive2CCallSite = 0x004553F4u;
	constexpr DWORD kReceive2CTarget   = 0x0048B920u;

	// 8. Receive_UnitStatAndMove_2C (0x48B920) dirty-create arm at 0x48B9B6 (7 bytes):
	//    66 8B 96 A8 00 00 00   mov dx, word ptr [esi + 0xA8]
	//    Disjoint from UnitIdentity (0x48B9AD, 7 bytes).
	constexpr DWORD kDirtyCreateSeedSite = 0x0048B9B6u;
	constexpr BYTE  kDirtyCreateSeedStock[7] = { 0x66, 0x8B, 0x96, 0xA8, 0x00, 0x00, 0x00 };

	// Verified stack-save instructions inside Packet_Dispatcher (0x453D40) read by State5DispatchStub:
	//   0x453DB7: 89 74 24 1C       mov dword ptr [esp+1Ch], esi  (fromDpid captured from hapinet)
	//   0x453E7F: C6 44 24 38 0A    mov byte ptr [esp+38h], 0Ah   (toSlot local; 0..9 or 0x0A)
	constexpr DWORD kFromDpidSaveSite       = 0x00453DB7u;
	constexpr BYTE  kFromDpidSaveStock[4]   = { 0x89, 0x74, 0x24, 0x1C };
	constexpr DWORD kToSlotDefaultSite      = 0x00453E7Fu;
	constexpr BYTE  kToSlotDefaultStock[5]  = { 0xC6, 0x44, 0x24, 0x38, 0x0A };

	// Engine packet descriptor tables initialized by FUN_00451fd0 (declared in tafunctions.h).
	// Verified at 0x463931: 66 8B 04 85 D8 2A 51 00 (mov ax, word ptr [0x00512AD8 + eax*4]).
	// Verified at 0x454758: F6 04 8D C0 2B 51 00 02 (test byte ptr [0x00512BC0 + ecx*4], 2).
	constexpr DWORD kPacketSizeLookupSite      = 0x00463931u;
	constexpr BYTE  kPacketSizeLookupStock[8]  = { 0x66, 0x8B, 0x04, 0x85, 0xD8, 0x2A, 0x51, 0x00 };
	constexpr DWORD kPacketMaskLookupSite      = 0x00454758u;
	constexpr BYTE  kPacketMaskLookupStock[8]  = { 0xF6, 0x04, 0x8D, 0xC0, 0x2B, 0x51, 0x00, 0x02 };
	constexpr unsigned kMaxEngineOpcode = 0x2Du;

	// Engine function pointers (calling conventions verified against TotalA.exe disassembly).
	typedef int          (__stdcall*  DequeuePacketFn)();
	typedef void         (__stdcall*  RunFirstFrameFn)();
	typedef void         (__stdcall*  UnitInitFn)(UnitStruct* unit, int posX, int posZ, int posY, int fullHp);
	typedef UnitStruct*  (__stdcall*  CreateFromNetworkFn)(uint32_t ownerSlot, const void* pkt09);
	typedef void         (__stdcall*  Receive2CFn)(PlayerStruct* player, unsigned char* data);
	typedef void         (__fastcall* SetUnitStateFlagsFn)(UnitStruct* unit, int ignoredEdx, uint32_t mask, int setFlag);
	typedef void         (__stdcall*  UnitUnaryFn)(UnitStruct* unit);

	const DequeuePacketFn     kOrigDequeuePacket     = reinterpret_cast<DequeuePacketFn>(kDequeueTarget);
	const RunFirstFrameFn     kOrigRunFirstFrame     = reinterpret_cast<RunFirstFrameFn>(kFirstFrameTarget);
	const UnitInitFn          kOrigUnitInit          = reinterpret_cast<UnitInitFn>(kRemoteInitTarget);
	const CreateFromNetworkFn kCreateFromNetwork     = reinterpret_cast<CreateFromNetworkFn>(0x004861D0u);
	const Receive2CFn         kOrigReceive2C         = reinterpret_cast<Receive2CFn>(kReceive2CTarget);
	const SetUnitStateFlagsFn kSetUnitStateFlags     = reinterpret_cast<SetUnitStateFlagsFn>(0x0048B090u);
	const UnitUnaryFn         kClearMapTileOccupancy = reinterpret_cast<UnitUnaryFn>(0x0047D0E0u);
	const UnitUnaryFn         kLinkToSpatialGrid     = reinterpret_cast<UnitUnaryFn>(0x0047CC30u);
	const UnitUnaryFn         kUpdateUnitSight       = reinterpret_cast<UnitUnaryFn>(0x004827B0u);
	const UnitUnaryFn         kRevealNewUnit         = reinterpret_cast<UnitUnaryFn>(kRemoteRevealTarget);
	const UnitUnaryFn         kConformUnitToTerrain  = reinterpret_cast<UnitUnaryFn>(0x0048A870u);

	// ---- Module state ---------------------------------------------------------

	bool g_installed = false;
	bool g_callbacksRegistered = false;
	bool g_lockInitialized = false;
	CRITICAL_SECTION g_fifoLock;
	DeferredPacketQueue g_deferredFifo;

	// True only during the first-frame FUN_00496790 call at 0x49842F (after loader thread
	// exit, before 0x498445 writes State_GUI_CallBack = 6).
	volatile LONG g_loadReadyToDispatch = 0;

	// Thread-local handoff from 0x4862B8 (init) to 0x486312 (reveal) inside FUN_004861d0.
	thread_local UnitStruct* t_activateRemoteCommander = nullptr;

	// Per-game sender & initial-spawn tracking (main thread only).
	uint32_t g_sentSyncMask = 0;
	uint32_t g_remoteSlot0SeenMask = 0;
	bool     g_warpActiveSeen = false;
	int      g_lastTickGameTime = -1;

	// Active hooks & their patch storage.
	BYTE g_dequeueRel[4] = {};
	BYTE g_state5Patch[9] = {};
	BYTE g_firstFrameRel[4] = {};
	BYTE g_remoteInitRel[4] = {};
	BYTE g_remoteRevealRel[4] = {};
	BYTE g_create09Rel[4] = {};
	BYTE g_receive2CRel[4] = {};

	std::unique_ptr<SingleHook>       g_dequeueHook;
	std::unique_ptr<SingleHook>       g_state5Hook;
	std::unique_ptr<SingleHook>       g_firstFrameHook;
	std::unique_ptr<SingleHook>       g_remoteInitHook;
	std::unique_ptr<SingleHook>       g_remoteRevealHook;
	std::unique_ptr<SingleHook>       g_create09Hook;
	std::unique_ptr<SingleHook>       g_receive2CHook;
	std::unique_ptr<InlineSingleHook> g_dirtyCreateSeedHook;

	// ---- Helpers --------------------------------------------------------------

	inline TAdynmemStruct* GetTA()
	{
		return TAmainStruct_PtrPtr ? *TAmainStruct_PtrPtr : nullptr;
	}

	inline int32_t ReadFixed16(unsigned short fracPart, unsigned short wholePart)
	{
		return static_cast<int32_t>(
			(static_cast<uint32_t>(wholePart) << 16) | static_cast<uint32_t>(fracPart));
	}

	inline void WriteFixed16(int32_t fixedVal, unsigned short& fracPart, unsigned short& wholePart)
	{
		const uint32_t u = static_cast<uint32_t>(fixedVal);
		fracPart = static_cast<unsigned short>(u & 0xFFFFu);
		wholePart = static_cast<unsigned short>((u >> 16) & 0xFFFFu);
	}

	void ResetPerGameTracking()
	{
		g_sentSyncMask = 0;
		g_remoteSlot0SeenMask = 0;
		g_warpActiveSeen = false;
		g_lastTickGameTime = -1;
		t_activateRemoteCommander = nullptr;
	}

	void ClearDeferredFifo()
	{
		if (!g_lockInitialized)
			return;
		EnterCriticalSection(&g_fifoLock);
		g_deferredFifo.Clear();
		LeaveCriticalSection(&g_fifoLock);
	}

	void PushDeferredPacket(uint32_t fromDpid, uint32_t toDpid, const uint8_t* data, size_t len)
	{
		if (!g_lockInitialized)
			return;
		EnterCriticalSection(&g_fifoLock);
		g_deferredFifo.Push(fromDpid, toDpid, data, len);
		LeaveCriticalSection(&g_fifoLock);
	}

	bool PopDeferredPacket(DeferredPacket& out)
	{
		if (!g_lockInitialized)
			return false;
		EnterCriticalSection(&g_fifoLock);
		const bool ok = g_deferredFifo.Pop(out);
		LeaveCriticalSection(&g_fifoLock);
		return ok;
	}

	// TA identifies commanders by matching RaceSideDataAry[r].commanderUnitName (0x4864b0).
	// Also fall back to TA's commander-display bit pair (showplayername & hidedamage) for custom
	// mods that spawn a commander variant not listed in SIDEDATA.TDF. Decoy commanders share that
	// bit pair, which is safe because every caller restricts it to slot 0's first creation within
	// GameTime < PlayerUnitsNumber_Skim (or the owner's starting slot-0 unit at tick 1).
	bool IsStartingCommanderDef(const TAdynmemStruct* ta, const UnitDefStruct* def)
	{
		if (!ta || !def)
			return false;
		const unsigned raceCount = (std::min)(ta->RaceCounter, 5u);
		for (unsigned r = 0; r < raceCount; ++r)
		{
			const char* comName = ta->RaceSideDataAry[r].commanderUnitName;
			if (comName[0] != '\0' && _stricmp(def->UnitName, comName) == 0)
				return true;
		}
		if ((def->UnitTypeMask_1 & showplayername) != 0 &&
			(def->UnitTypeMask_0 & hidedamage) != 0)
		{
			return true;
		}
		return false;
	}

	bool IsRemoteActivePlayer(const PlayerStruct* p)
	{
		if (!p || !p->PlayerActive)
			return false;
		if (p->My_PlayerType != Player_RemoteHuman && p->My_PlayerType != Player_RemoteAI)
			return false;
		if (!(DataShare && TenPlayerReplay_IsFunnelPlayer(p)) &&
			p->PlayerInfo && (p->PlayerInfo->PropertyMask & WATCH) != 0)
			return false;
		if (!p->Units || !p->UnitsAry_End || p->Units > p->UnitsAry_End)
			return false;
		return true;
	}

	bool ShouldInitRemoteCommanderComplete(
		const TAdynmemStruct* ta,
		const UnitStruct* unit,
		int fullHp,
		bool alreadySawSlot0)
	{
		if (!ta || !unit || unit->cOwnerID >= 10)
			return false;
		const PlayerStruct* owner = &ta->Players[unit->cOwnerID];
		const bool isRemote = IsRemoteActivePlayer(owner);
		const bool isSlot0 = isRemote && (unit == owner->Units);
		const bool isCommander =
			unit->UnitID > 0 &&
			static_cast<unsigned>(unit->UnitID) < ta->UNITINFOCount &&
			ta->UnitDef != nullptr &&
			IsStartingCommanderDef(ta, &ta->UnitDef[unit->UnitID]);
		return ShouldPromoteRemoteSlot0ToComplete(
			fullHp,
			isRemote,
			isSlot0,
			alreadySawSlot0,
			ta->GameTime,
			ta->PlayerUnitsNumber_Skim,
			isCommander);
	}

	UnitStruct* CreateRemoteUnitAt(
		uint32_t ownerSlot,
		const UnitStruct* slotUnit,
		uint16_t unitDefId,
		int32_t posX,
		int32_t posZ,
		int32_t posY,
		uint16_t turnX,
		uint16_t turnY,
		uint16_t turnZ)
	{
		CreateUnitPacket09 pkt09{};
		pkt09.opcode = 0x09;
		pkt09.unitDefId = unitDefId;
		pkt09.unitIndex = static_cast<uint16_t>(slotUnit->UnitInGameIndex);
		pkt09.posX = posX;
		pkt09.posZ = posZ;
		pkt09.posY = posY;
		pkt09.turnX = turnX;
		pkt09.turnY = turnY;
		pkt09.turnZ = turnZ;
		return kCreateFromNetwork(ownerSlot & 0xFFu, &pkt09);
	}

	// Applies authoritative unit state using the exact native sequence from
	// UnitMove_DeserializeAndUpdate (0x0048B3F0). Never modifies MoveClass paths.
	void ApplyFullStateToRemoteUnit(
		UnitStruct* unit,
		const CommanderInitialSyncPacket& pkt,
		bool applyPositionAndTurn)
	{
		if (!unit || (unit->UnitSelected & UnitAlive_State) == 0)
			return;

		if (unit->Object3do)
			unit->Object3do->BodyImage = nullptr;

		if (applyPositionAndTurn)
			unit->Health = pkt.health;

		bool nanoCompletedNow = false;
		if (unit->Nanoframe != pkt.nanoframe)
		{
			if (applyPositionAndTurn || (unit->Nanoframe > 0.0f && pkt.nanoframe == 0.0f))
			{
				if (unit->Nanoframe > 0.0f && pkt.nanoframe == 0.0f)
					nanoCompletedNow = true;
				unit->Nanoframe = pkt.nanoframe;
				unit->UnitSelected |= UnitNanoDirty_State;
			}
		}

		// Safe: FUN_0048b090 never broadcasts 0x11 for Player_RemoteHuman / Player_RemoteAI.
		kSetUnitStateFlags(unit, 0, pkt.stateFlags, 1);
		kSetUnitStateFlags(unit, 0, static_cast<uint8_t>(~pkt.stateFlags), 0);

		if (applyPositionAndTurn)
		{
			const int16_t newGridX = ComputeGridPos(pkt.posX, unit->SizeFootX);
			const int16_t newGridY = ComputeGridPos(pkt.posY, unit->SizeFootZ);
			const uint32_t newOcc = static_cast<uint32_t>(pkt.occupancy & 0x03u);
			const bool relink = (newGridX != unit->XGridPos) ||
				(newGridY != unit->YGridPos) ||
				(newOcc != (unit->UnitSelected & 0x03u));

			if (relink)
			{
				kClearMapTileOccupancy(unit);
				WriteFixed16(pkt.posX, unit->XPos__, unit->XPos);
				WriteFixed16(pkt.posZ, unit->ZPos__, unit->ZPos);
				WriteFixed16(pkt.posY, unit->YPos__, unit->YPos);
				unit->XGridPos = newGridX;
				unit->YGridPos = newGridY;
				unit->UnitSelected = (unit->UnitSelected & ~0x03u) | newOcc;
				kLinkToSpatialGrid(unit);
			}
			else
			{
				WriteFixed16(pkt.posX, unit->XPos__, unit->XPos);
				WriteFixed16(pkt.posZ, unit->ZPos__, unit->ZPos);
				WriteFixed16(pkt.posY, unit->YPos__, unit->YPos);
			}

			// Set orientation before terrain-conform so FUN_0048a490 computes post-warp ZPos
			// and slope pitch/roll using Turn.Y, and conform before kUpdateUnitSight so True
			// LOS (0x4827B0) reads the conformed altitude.
			unit->Turn.X = pkt.turnX;
			unit->Turn.Y = pkt.turnY;
			unit->Turn.Z = pkt.turnZ;

			unit->UnitSelected |= UnitTerrainConform_State;
			if ((pkt.flags & kFlagPostWarp) != 0 &&
				unit->UnitType && (unit->UnitType->UnitTypeMask_0 & canfly) == 0)
			{
				kConformUnitToTerrain(unit);
			}

			if (relink || nanoCompletedNow)
				kUpdateUnitSight(unit);

			if ((pkt.flags & kFlagHasMoverSpeed) != 0 && unit->Mover != nullptr)
			{
				unit->Mover->Speed = pkt.moverSpeed;
			}
		}
		else if (nanoCompletedNow)
		{
			if (ShouldRestoreZeroHealthOnNanoCompletion(nanoCompletedNow, unit->Health, pkt.health))
				unit->Health = pkt.health;
			kUpdateUnitSight(unit);
		}
	}

	// Native-equivalent ground relocation for historical Commander Warp tick-90 packets.
	void RelocateRemoteUnitToWorldXY(UnitStruct* unit, uint16_t worldX, uint16_t worldY)
	{
		if (!unit || (unit->UnitSelected & UnitAlive_State) == 0)
			return;
		const int32_t fixedX = static_cast<int32_t>(static_cast<uint32_t>(worldX) << 16);
		const int32_t fixedY = static_cast<int32_t>(static_cast<uint32_t>(worldY) << 16);
		const int16_t newGridX = ComputeGridPos(fixedX, unit->SizeFootX);
		const int16_t newGridY = ComputeGridPos(fixedY, unit->SizeFootZ);

		kClearMapTileOccupancy(unit);
		WriteFixed16(fixedX, unit->XPos__, unit->XPos);
		WriteFixed16(fixedY, unit->YPos__, unit->YPos);
		unit->XGridPos = newGridX;
		unit->YGridPos = newGridY;
		kLinkToSpatialGrid(unit);
		unit->UnitSelected |= UnitTerrainConform_State;
		if (unit->UnitType && (unit->UnitType->UnitTypeMask_0 & canfly) == 0)
			kConformUnitToTerrain(unit);
		kUpdateUnitSight(unit);
	}

	// ---- Component 1: State-5 Loading Packet Deferral -------------------------

	int __stdcall PacketDispatcherDequeue()
	{
		TAdynmemStruct* ta = GetTA();
		if (ta && g_installed)
		{
			const int state = ta->State_GUI_CallBack;
			if (state != 5 && state != 6)
			{
				ClearDeferredFifo();
				ResetPerGameTracking();
			}
			else if (state == 6 || InterlockedCompareExchange(&g_loadReadyToDispatch, 0, 0) != 0)
			{
				DeferredPacket pkt;
				while (PopDeferredPacket(pkt))
				{
					if (ta->PacketBuffer_p && pkt.bytes.size() <= ta->PacketBufferSize)
					{
						std::memcpy(ta->PacketBuffer_p, pkt.bytes.data(), pkt.bytes.size());
						ta->hapinet.fromDpid = pkt.fromDpid;
						ta->hapinet.toDpid = pkt.toDpid;
						return 1;
					}
				}
			}
		}
		return kOrigDequeuePacket();
	}

	// Called from State5DispatchStub when State_GUI_CallBack == 5 and the packet did not have
	// the state-5 mask bit (0x02). Uses Packet_Dispatcher's per-frame stack locals (fromDpid at
	// [esp+0x1C], toSlot at [esp+0x38]) instead of shared ta->hapinet so concurrent state-5
	// pumps on the loader and game threads cannot cross-contaminate deferred packet senders.
	// Returns 1 to dispatch immediately via 0x4547AD, 0 to skip/buffer.
	int __stdcall State5PacketDecision(const uint8_t* pkt, uint32_t fromDpid, uint32_t toSlot)
	{
		if (!g_installed || !pkt)
			return 0;

		TAdynmemStruct* ta = GetTA();
		if (!ta)
			return 0;

		const uint8_t op = pkt[0];
		if (op >= kMaxEngineOpcode)
			return 0;

		// Only defer/allow genuine state-6 gameplay packets (mask bit 0x04).
		if ((PacketStateMaskTable[op] & 4u) == 0)
			return 0;

		// Once loader thread has finished and FUN_00497f40 enters its first FUN_00496790 call,
		// dispatch natively instead of dropping.
		if (InterlockedCompareExchange(&g_loadReadyToDispatch, 0, 0) != 0)
			return 1;

		size_t len = 0;
		if (op == kUnitStatMoveOpcode)
		{
			if (ta->PacketBufferSize < 3)
				return 0;
			len = static_cast<size_t>(pkt[1]) | (static_cast<size_t>(pkt[2]) << 8);
			if (len < 3 || len > ta->PacketBufferSize)
				return 0;
		}
		else
		{
			len = static_cast<size_t>(PacketSizeTable[op] & 0xFFFFu);
			if (len == 0 || len > ta->PacketBufferSize)
				return 0;
			if (op == kCreateUnitOpcode && len != sizeof(CreateUnitPacket09))
				return 0;
		}

		uint32_t toDpid = 0;
		const unsigned dstSlot = toSlot & 0xFFu;
		if (dstSlot < 10 && ta->Players[dstSlot].PlayerActive)
			toDpid = static_cast<uint32_t>(ta->Players[dstSlot].DirectPlayID);

		PushDeferredPacket(fromDpid, toDpid, pkt, len);
		return 0;
	}

	// Replaces 9 bytes at 0x45477F (cmp edx, 5; je 0x455F50).
	// At entry: EDX = State_GUI_CallBack, [ESP+0x10] = PacketBuffer_p, [ESP+0x1C] = fromDpid,
	// [ESP+0x38] = toSlot (low byte). pushad+pushfd shifts ESP by +0x24.
	__declspec(naked) void State5DispatchStub()
	{
		__asm
		{
			cmp   edx, 5
			jne   not_state5
			pushad
			pushfd
			movzx edx, byte ptr [esp + 0x5C]
			mov   ecx, dword ptr [esp + 0x40]
			mov   eax, dword ptr [esp + 0x34]
			push  edx
			push  ecx
			push  eax
			call  State5PacketDecision
			test  eax, eax
			jnz   do_dispatch
			popfd
			popad
			jmp   dword ptr [g_state5DropTarget]
		do_dispatch:
			popfd
			popad
			jmp   dword ptr [g_state5DispatchTarget]
		not_state5:
			jmp   dword ptr [g_state5NotFiveTarget]
		}
	}

	void __stdcall FirstInGameFrameHook()
	{
		ResetPerGameTracking();
		InterlockedExchange(&g_loadReadyToDispatch, 1);
		kOrigRunFirstFrame();
		InterlockedExchange(&g_loadReadyToDispatch, 0);
	}

	// ---- Component 2: Initial Remote Commander Complete Spawn -----------------

	void __stdcall InitRemoteUnitHook(UnitStruct* unit, int posX, int posZ, int posY, int fullHp)
	{
		TAdynmemStruct* ta = GetTA();
		const bool isSlot0 = g_installed && ta && unit && unit->cOwnerID < 10 &&
			ta->Players[unit->cOwnerID].Units != nullptr &&
			unit == ta->Players[unit->cOwnerID].Units;
		const bool alreadySawSlot0 = isSlot0 && ((g_remoteSlot0SeenMask & (1u << unit->cOwnerID)) != 0);
		if (isSlot0)
			g_remoteSlot0SeenMask |= (1u << unit->cOwnerID);

		if (isSlot0 && ShouldInitRemoteCommanderComplete(ta, unit, fullHp, alreadySawSlot0))
		{
			t_activateRemoteCommander = unit;
			kOrigUnitInit(unit, posX, posZ, posY, 1);
			return;
		}
		t_activateRemoteCommander = nullptr;
		kOrigUnitInit(unit, posX, posZ, posY, fullHp);
	}

	void __stdcall RevealRemoteUnitHook(UnitStruct* unit)
	{
		if (t_activateRemoteCommander == unit)
		{
			t_activateRemoteCommander = nullptr;
			TAdynmemStruct* ta = GetTA();
			if (g_installed && ta && unit && unit->UnitType &&
				unit->cOwnerID < 10 &&
				(ta->Players[unit->cOwnerID].My_PlayerType == Player_RemoteHuman ||
				 ta->Players[unit->cOwnerID].My_PlayerType == Player_RemoteAI) &&
				(unit->UnitType->UnitTypeMask_0 & activatewhenbuilt) != 0 &&
				(unit->cIsCloaked & 1u) == 0)
			{
				kSetUnitStateFlags(unit, 0, 1u, 1);
			}
		}
		kRevealNewUnit(unit);
	}

	int __stdcall FilterCreateFromNetwork09(uint32_t* ioOwnerSlot, const void* pkt09)
	{
		if (!g_installed || !ioOwnerSlot || !pkt09)
			return 0;
		TAdynmemStruct* ta = GetTA();
		if (!ta || !ta->BeginUnitsArray_p || !ta->UnitDef || ta->UNITINFOCount == 0 ||
			ta->PacketBufferSize < sizeof(CreateUnitPacket09))
			return 0;

		CreateUnitPacket09 pkt{};
		std::memcpy(&pkt, pkt09, sizeof(pkt));
		if (pkt.opcode != kCreateUnitOpcode || pkt.unitIndex == 0 ||
			static_cast<unsigned>(pkt.unitIndex) >= ta->UnitArraySlots)
			return 0;

		// Inspect the unit slot's actual owner block rather than trusting *ioOwnerSlot:
		// a recorder/transport buffer-growth re-queue (e.g. tplayx.dll Overflow correction 2)
		// can deliver a remote player's initial 0x09 under a different sender DPID.
		const UnitStruct* targetUnit = &ta->BeginUnitsArray_p[pkt.unitIndex];
		const unsigned targetOwnerSlot = targetUnit->cOwnerID;
		if (targetOwnerSlot >= 10)
			return 0;
		const PlayerStruct* targetOwner = &ta->Players[targetOwnerSlot];
		const bool isRemoteActive = IsRemoteActivePlayer(targetOwner);
		const bool isSlot0 = isRemoteActive && (targetUnit == targetOwner->Units);
		if (!isSlot0)
			return 0;

		const bool isCommander =
			pkt.unitDefId > 0 &&
			static_cast<unsigned>(pkt.unitDefId) < ta->UNITINFOCount &&
			IsStartingCommanderDef(ta, &ta->UnitDef[pkt.unitDefId]);

		const Create09Action action = DecideCreate09Action(
			*ioOwnerSlot,
			isRemoteActive,
			static_cast<uint8_t>(targetOwnerSlot),
			isSlot0,
			(targetUnit->UnitSelected & UnitAlive_State) != 0,
			static_cast<uint16_t>(targetUnit->UnitID),
			targetUnit->Nanoframe,
			pkt.unitDefId,
			ta->GameTime,
			ta->PlayerUnitsNumber_Skim,
			isCommander);

		if (action == Create09Action::SkipDuplicate)
			return 1;
		if (action == Create09Action::NormalizeOwnerSlot)
			*ioOwnerSlot = targetOwnerSlot;
		return 0;
	}

	// Tail-jump wrapper for Packet_Dispatcher's call to UNITS_CreateFromNetwork at 0x4553E4.
	// Preserves [esp]==0x004553E9 on normal calls so UnitIdentity's return-address classifier
	// continues to report "via 0x09".
	__declspec(naked) void CreateFromNetwork09Stub()
	{
		__asm
		{
			pushad
			pushfd
			mov   eax, dword ptr [esp + 0x2C]
			lea   ecx, dword ptr [esp + 0x28]
			push  eax
			push  ecx
			call  FilterCreateFromNetwork09
			test  eax, eax
			jnz   skip_dup
			popfd
			popad
			jmp   dword ptr [g_create09TargetAddr]
		skip_dup:
			popfd
			popad
			xor   eax, eax
			ret   8
		}
	}

	// ---- Component 3: Safe Empty-Slot 0x2C Seeding & Legacy Tick-90 Guard -----

	bool TryHandleLegacyGhostComAssist2C(TAdynmemStruct* ta, PlayerStruct* player, const unsigned char* data)
	{
		if (!ta || !IsRemoteActivePlayer(player) || !data)
			return false;

		const size_t bufCap = ta->PacketBufferSize ? static_cast<size_t>(ta->PacketBufferSize) : 0x2000u;
		LegacyGhostComAssist2C legacy{};
		if (!ParseLegacyGhostComAssist2C(data, bufCap, ta->UNITINFOCount_SignificantBitsCount, legacy))
			return false;

		const int32_t priorLastTick = player->LastUnitStateTick;
		// Only update LastUnitStateTick forward; never rewind.
		if (legacy.wireGameTime > player->LastUnitStateTick)
			player->LastUnitStateTick = legacy.wireGameTime;

		if (legacy.unitDefId == 0 || static_cast<unsigned>(legacy.unitDefId) >= ta->UNITINFOCount)
			return true;

		UnitStruct* unit0 = player->Units;
		const LegacyAssistAction action = DecideLegacyAssistAction(
			ta->GameTime,
			ta->PlayerUnitsNumber_Skim,
			priorLastTick,
			static_cast<uint16_t>(unit0->UnitID),
			unit0->TransporterUnit_p != nullptr,
			unit0->XPos,
			unit0->YPos,
			legacy);

		switch (action)
		{
		case LegacyAssistAction::CreateAtFrom:
			if (ta->UnitDef &&
				IsStartingCommanderDef(ta, &ta->UnitDef[legacy.unitDefId]) &&
				IsWorldCoordInMap(legacy.fromX, legacy.fromY, ta->MapSizeX, ta->MapSizeY))
			{
				const int32_t fx = static_cast<int32_t>(static_cast<uint32_t>(legacy.fromX) << 16);
				const int32_t fy = static_cast<int32_t>(static_cast<uint32_t>(legacy.fromY) << 16);
				CreateRemoteUnitAt(
					static_cast<uint32_t>(static_cast<unsigned char>(player->PlayerAryIndex)),
					unit0,
					legacy.unitDefId,
					fx, 0, fy,
					0, 0, 0);
			}
			break;

		case LegacyAssistAction::RelocateWarp:
			if (IsWorldCoordInMap(legacy.fromX, legacy.fromY, ta->MapSizeX, ta->MapSizeY))
			{
				RelocateRemoteUnitToWorldXY(unit0, legacy.fromX, legacy.fromY);
			}
			break;

		case LegacyAssistAction::Drop:
		case LegacyAssistAction::IgnoreBenign:
			break;
		}
		return true;
	}

	void __stdcall ReceiveUnitStatAndMove2CHook(PlayerStruct* player, unsigned char* data)
	{
		TAdynmemStruct* ta = GetTA();
		if (g_installed && TryHandleLegacyGhostComAssist2C(ta, player, data))
			return;
		kOrigReceive2C(player, data);
	}

	// Observer at 0x48B9B6 (dirty-create arm of Receive_UnitStatAndMove_2C):
	//   ESI = UnitStruct* unit, AX = wireDefId, EDI = PlayerStruct* player,
	//   [ESP + 0x10] = SerialBitArrayStruct positioned at the MoveClass payload.
	// Only seeds coordinates when unit->UnitID == 0 (never touches an already-live unit).
	int __stdcall DirtyCreateSeedPositionProc(PInlineX86StackBuffer pBuf)
	{
		if (!g_installed)
			return 0;

		TAdynmemStruct* ta = GetTA();
		if (!ta || !ta->UnitDef || ta->UNITINFOCount == 0)
			return 0;

		PlayerStruct* player = reinterpret_cast<PlayerStruct*>(pBuf->Edi);
		UnitStruct* unit = reinterpret_cast<UnitStruct*>(pBuf->Esi);
		if (!IsRemoteActivePlayer(player) || !unit)
			return 0;
		if (unit < player->Units || unit > player->UnitsAry_End)
			return 0;
		if (unit->UnitID != 0)
			return 0;

		const uint16_t wireDefId = static_cast<uint16_t>(pBuf->Eax & 0xFFFFu);
		if (wireDefId == 0 || static_cast<unsigned>(wireDefId) >= ta->UNITINFOCount)
			return 0;

		const UnitDefStruct& def = ta->UnitDef[wireDefId];
		if (def.bmcode != 1 || (def.UnitTypeMask_0 & canfly) != 0)
			return 0;

		const SerialBitArrayStruct* sba = reinterpret_cast<const SerialBitArrayStruct*>(pBuf->Esp + 0x10);
		if (!sba || !sba->data)
			return 0;
		const size_t maxBuf = ta->PacketBufferSize ? static_cast<size_t>(ta->PacketBufferSize) : 0x2000u;
		if (maxBuf < 3)
			return 0;
		const uint16_t declaredLen = static_cast<uint16_t>(
			static_cast<uint16_t>(sba->data[1]) | (static_cast<uint16_t>(sba->data[2]) << 8));
		if (declaredLen < 3 || declaredLen > maxBuf)
			return 0;

		uint16_t fromX = 0, fromY = 0;
		if (!PeekGroundDirty2CPosition(sba->data, declaredLen, sba->dword_ofs, sba->bit_ofs, fromX, fromY))
			return 0;
		if (!IsWorldCoordInMap(fromX, fromY, ta->MapSizeX, ta->MapSizeY))
			return 0;

		unit->XPos__ = 0;
		unit->XPos = fromX;
		unit->ZPos__ = 0;
		unit->ZPos = 0;
		unit->YPos__ = 0;
		unit->YPos = fromY;
		return 0;
	}

	uint32_t ResolveDeferredReceiveToDpid(const TAdynmemStruct* ta)
	{
		if (!ta)
			return 0;
		SeatTargetInfo seats[10]{};
		for (unsigned i = 0; i < 10; ++i)
		{
			seats[i].active = ta->Players[i].PlayerActive != 0;
			seats[i].playerType = static_cast<uint8_t>(ta->Players[i].My_PlayerType);
			seats[i].dpid = static_cast<uint32_t>(ta->Players[i].DirectPlayID);
		}
		return SelectDeferredReceiveToDpid(
			static_cast<uint32_t>(ta->LocalHumanPlayer_PlayerID),
			seats,
			static_cast<uint32_t>(ta->hapinet.toDpid));
	}

	// ---- Component 4: Authoritative CHAT_05 (0x43) Initial Commander Sync -----

	void ReceiveCommanderInitialSync(unsigned fromDpid, const void* buf)
	{
		if (!g_installed || !buf)
			return;
		TAdynmemStruct* ta = GetTA();
		if (!ta)
			return;

		CommanderInitialSyncPacket pkt{};
		std::memcpy(&pkt, buf, sizeof(pkt));
		if (pkt.chatByte != kChatOpcode || pkt.nullText != 0x00 ||
			pkt.msgId != ChatHijackId::CommanderInitialSync ||
			pkt.size != sizeof(CommanderInitialSyncPacket) ||
			pkt.version != kProtocolVersion)
			return;

		// If the loader thread is still running, defer through the same ordered FIFO so this
		// packet replays cleanly after loading completes. Packet_Dispatcher resolves toDpid
		// against active seats (0x453E19) and drops the message at 0x454821 if it does not
		// match one, so queue the local active seat's DirectPlayID rather than 0 or the
		// racy shared ta->hapinet.toDpid.
		if (ta->State_GUI_CallBack == 5 && InterlockedCompareExchange(&g_loadReadyToDispatch, 0, 0) == 0)
		{
			const uint32_t toDpid = ResolveDeferredReceiveToDpid(ta);
			if (toDpid != 0)
				PushDeferredPacket(fromDpid, toDpid, reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
			return;
		}
		if (ta->State_GUI_CallBack != 6 && InterlockedCompareExchange(&g_loadReadyToDispatch, 0, 0) == 0)
			return;
		if (!ta->BeginUnitsArray_p || !ta->UnitDef || ta->UNITINFOCount == 0)
			return;

		// Resolve sender exclusively from DirectPlayID (never trust a spoofed ownerSlot).
		int ownerSlot = -1;
		for (int i = 0; i < 10; ++i)
		{
			const PlayerStruct& cand = ta->Players[i];
			if (cand.PlayerActive &&
				(cand.My_PlayerType == Player_RemoteHuman || cand.My_PlayerType == Player_RemoteAI) &&
				static_cast<unsigned>(cand.DirectPlayID) == fromDpid)
			{
				ownerSlot = i;
				break;
			}
		}
		if (ownerSlot < 0)
			return;

		PlayerStruct* owner = &ta->Players[ownerSlot];
		if (!IsRemoteActivePlayer(owner))
			return;

		UnitStruct* unit0 = owner->Units;
		if (!ValidateCommanderInitialSyncPacket(
				pkt,
				ChatHijackId::CommanderInitialSync,
				static_cast<uint16_t>(unit0->UnitInGameIndex),
				ta->UNITINFOCount,
				ta->MapSizeX,
				ta->MapSizeY))
			return;
		if (!IsStartingCommanderDef(ta, &ta->UnitDef[pkt.unitDefId]))
			return;

		const SyncApplyAction action = DecideCommanderInitialSyncAction(
			ta->GameTime,
			ta->PlayerUnitsNumber_Skim,
			owner->LastUnitStateTick,
			static_cast<uint16_t>(unit0->UnitID),
			unit0->TransporterUnit_p != nullptr,
			pkt);

		switch (action)
		{
		case SyncApplyAction::CreateAndApplyFull:
			CreateRemoteUnitAt(
				static_cast<uint32_t>(ownerSlot),
				unit0,
				pkt.unitDefId,
				pkt.posX, pkt.posZ, pkt.posY,
				pkt.turnX, pkt.turnY, pkt.turnZ);
			if (static_cast<uint16_t>(unit0->UnitID) == pkt.unitDefId)
				ApplyFullStateToRemoteUnit(unit0, pkt, /*applyPositionAndTurn=*/true);
			break;

		case SyncApplyAction::ApplyFull:
			ApplyFullStateToRemoteUnit(unit0, pkt, /*applyPositionAndTurn=*/true);
			break;

		case SyncApplyAction::RepairNanoframeAndStateOnly:
			ApplyFullStateToRemoteUnit(unit0, pkt, /*applyPositionAndTurn=*/false);
			break;

		case SyncApplyAction::Reject:
			break;
		}
	}

	void OnGameTick(int gameTime)
	{
		if (!g_installed)
			return;
		TAdynmemStruct* ta = GetTA();
		if (!ta || !DataShare || ta->State_GUI_CallBack != 6)
			return;

		if (gameTime < g_lastTickGameTime)
			ResetPerGameTracking();
		g_lastTickGameTime = gameTime;

		if (DataShare->PlayingDemo)
			return;
		if (ta->PlayerUnitsNumber_Skim == 0 ||
			gameTime >= static_cast<int>(ta->PlayerUnitsNumber_Skim))
			return;

		if (DataShare->CommanderWarp == ENABLED || DataShare->CommanderWarp == CLIENTDONE)
		{
			g_warpActiveSeen = true;
			return;
		}

		// Send once at the first active simulation tick (or immediately after Commander Warp
		// completes and the game unpauses). Mask bit 0 only: bits 1..2 of +0x38A51 are lag
		// catchup and speed-below-target flags (0x49527A, 0x49535C). Never send from a packet handler.
		if (gameTime < 1 || (ta->IsGamePaused & 1u) != 0)
			return;

		for (int slot = 0; slot < 10; ++slot)
		{
			if ((g_sentSyncMask & (1u << slot)) != 0)
				continue;

			PlayerStruct* p = &ta->Players[slot];
			if (!p->PlayerActive || p->DirectPlayID == 0 || !p->PlayerInfo ||
				(p->PlayerInfo->PropertyMask & WATCH) != 0)
				continue;
			if (p->My_PlayerType != Player_LocalHuman && p->My_PlayerType != Player_LocalAI)
				continue;
			if (!p->Units || !p->UnitsAry_End || p->Units > p->UnitsAry_End)
				continue;

			UnitStruct* unit0 = p->Units;
			if ((unit0->UnitSelected & UnitAlive_State) == 0 ||
				unit0->UnitID <= 0 ||
				static_cast<unsigned>(unit0->UnitID) >= ta->UNITINFOCount ||
				unit0->TransporterUnit_p != nullptr ||
				!ta->UnitDef ||
				!IsStartingCommanderDef(ta, &ta->UnitDef[unit0->UnitID]))
				continue;

			CommanderInitialSyncPacket pkt{};
			pkt.chatByte = kChatOpcode;
			pkt.nullText = 0x00;
			pkt.msgId = ChatHijackId::CommanderInitialSync;
			pkt.size = sizeof(CommanderInitialSyncPacket);
			pkt.version = kProtocolVersion;
			pkt.ownerSlot = static_cast<uint8_t>(slot);
			pkt.unitIndex = static_cast<uint16_t>(unit0->UnitInGameIndex);
			pkt.unitDefId = static_cast<uint16_t>(unit0->UnitID);
			pkt.health = unit0->Health;
			pkt.nanoframe = unit0->Nanoframe;
			pkt.stateFlags = static_cast<uint8_t>(unit0->cIsCloaked & 0xFFu);
			pkt.occupancy = static_cast<uint8_t>(unit0->UnitSelected & 0x03u);
			pkt.flags = g_warpActiveSeen ? kFlagPostWarp : 0u;
			pkt.posX = ReadFixed16(unit0->XPos__, unit0->XPos);
			pkt.posZ = ReadFixed16(unit0->ZPos__, unit0->ZPos);
			pkt.posY = ReadFixed16(unit0->YPos__, unit0->YPos);
			pkt.turnX = unit0->Turn.X;
			pkt.turnY = unit0->Turn.Y;
			pkt.turnZ = unit0->Turn.Z;
			if (unit0->Mover != nullptr)
			{
				pkt.flags |= kFlagHasMoverSpeed;
				pkt.moverSpeed = unit0->Mover->Speed;
			}
			pkt.gameTime = gameTime;

			if (!IsFixedCoordInMap(pkt.posX, pkt.posY, ta->MapSizeX, ta->MapSizeY))
				continue;

			HAPI_BroadcastMessage(p->DirectPlayID, reinterpret_cast<const char*>(&pkt), sizeof(pkt));
			g_sentSyncMask |= (1u << slot);
		}
	}

	// ---- Byte verification & installation -------------------------------------

	bool VerifyBytes(DWORD address, const BYTE* expected, size_t len)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, len) == 0)
			return true;
		IDDrawSurface::OutptFmtTxt("[CommanderInitialSync] Disabled: unexpected bytes at %08X", address);
		return false;
	}

	bool VerifyCall(DWORD site, DWORD target)
	{
		if (StockCode::CallsTo(site, target))
			return true;
		IDDrawSurface::OutptFmtTxt("[CommanderInitialSync] Disabled: unexpected call at %08X (expected %08X)",
			site, target);
		return false;
	}

	void UninstallHooksOnly()
	{
		g_dirtyCreateSeedHook.reset();
		g_receive2CHook.reset();
		g_create09Hook.reset();
		g_remoteRevealHook.reset();
		g_remoteInitHook.reset();
		g_firstFrameHook.reset();
		g_state5Hook.reset();
		g_dequeueHook.reset();
		FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
	}
}

namespace CommanderInitialSync
{
	void Install()
	{
		if (g_installed)
			return;

		if (!VerifyCall(kDequeueCallSite, kDequeueTarget) ||
			!VerifyBytes(kState5DropSite, kState5DropStock, sizeof(kState5DropStock)) ||
			!VerifyBytes(kFromDpidSaveSite, kFromDpidSaveStock, sizeof(kFromDpidSaveStock)) ||
			!VerifyBytes(kToSlotDefaultSite, kToSlotDefaultStock, sizeof(kToSlotDefaultStock)) ||
			!VerifyBytes(kPacketSizeLookupSite, kPacketSizeLookupStock, sizeof(kPacketSizeLookupStock)) ||
			!VerifyBytes(kPacketMaskLookupSite, kPacketMaskLookupStock, sizeof(kPacketMaskLookupStock)) ||
			!VerifyCall(kFirstFrameCallSite, kFirstFrameTarget) ||
			!VerifyCall(kRemoteInitCallSite, kRemoteInitTarget) ||
			!VerifyCall(kRemoteRevealCallSite, kRemoteRevealTarget) ||
			!VerifyCall(kCreate09CallSite, kCreate09Target) ||
			!VerifyCall(kReceive2CCallSite, kReceive2CTarget) ||
			!VerifyBytes(kDirtyCreateSeedSite, kDirtyCreateSeedStock, sizeof(kDirtyCreateSeedStock)))
		{
			return;
		}

		if (!g_lockInitialized)
		{
			InitializeCriticalSection(&g_fifoLock);
			g_lockInitialized = true;
		}

		const DWORD state5Rel = reinterpret_cast<DWORD>(&State5DispatchStub) - (kState5DropSite + 5u);
		g_state5Patch[0] = 0xE9;
		std::memcpy(g_state5Patch + 1, &state5Rel, sizeof(state5Rel));
		g_state5Patch[5] = 0x90;
		g_state5Patch[6] = 0x90;
		g_state5Patch[7] = 0x90;
		g_state5Patch[8] = 0x90;

		g_state5Hook.reset(new SingleHook(kState5DropSite, sizeof(g_state5Patch),
			INLINE_UNPROTECTEVINMENT, g_state5Patch));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(kState5DropSite), sizeof(g_state5Patch));

		const bool ok =
			StockCode::Placed(g_state5Hook.get(), sizeof(g_state5Patch)) &&
			StockCode::Redirect(g_dequeueHook, g_dequeueRel, kDequeueCallSite,
				reinterpret_cast<const void*>(&PacketDispatcherDequeue)) &&
			StockCode::Redirect(g_firstFrameHook, g_firstFrameRel, kFirstFrameCallSite,
				reinterpret_cast<const void*>(&FirstInGameFrameHook)) &&
			StockCode::Redirect(g_remoteInitHook, g_remoteInitRel, kRemoteInitCallSite,
				reinterpret_cast<const void*>(&InitRemoteUnitHook)) &&
			StockCode::Redirect(g_remoteRevealHook, g_remoteRevealRel, kRemoteRevealCallSite,
				reinterpret_cast<const void*>(&RevealRemoteUnitHook)) &&
			StockCode::Redirect(g_create09Hook, g_create09Rel, kCreate09CallSite,
				reinterpret_cast<const void*>(&CreateFromNetwork09Stub)) &&
			StockCode::Redirect(g_receive2CHook, g_receive2CRel, kReceive2CCallSite,
				reinterpret_cast<const void*>(&ReceiveUnitStatAndMove2CHook)) &&
			StockCode::Observe(g_dirtyCreateSeedHook, kDirtyCreateSeedSite,
				sizeof(kDirtyCreateSeedStock), DirtyCreateSeedPositionProc);

		if (!ok)
		{
			UninstallHooksOnly();
			IDDrawSurface::OutptTxt("[CommanderInitialSync] Disabled: failed to place one or more hooks");
			return;
		}

		if (!g_callbacksRegistered)
		{
			PacketChatRouter::GetInstance()->RegisterHandler(
				ChatHijackId::CommanderInitialSync,
				ReceiveCommanderInitialSync,
				/*fireInDemo=*/true,
				/*fireForWatchers=*/true);
			GameTickHook::GetInstance()->addCallback(OnGameTick);
			g_callbacksRegistered = true;
		}

		ResetPerGameTracking();
		ClearDeferredFifo();
		InterlockedExchange(&g_loadReadyToDispatch, 0);
		g_installed = true;
		IDDrawSurface::OutptTxt("[CommanderInitialSync] Installed");
	}

	void Shutdown()
	{
		g_installed = false;
		InterlockedExchange(&g_loadReadyToDispatch, 0);
		UninstallHooksOnly();
		ClearDeferredFifo();
		ResetPerGameTracking();
		if (g_lockInitialized)
		{
			DeleteCriticalSection(&g_fifoLock);
			g_lockInitialized = false;
		}
	}

	bool IsInstalled()
	{
		return g_installed;
	}
}

#endif
