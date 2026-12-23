#include "FactoryControl.h"

#include "config.h"

#if FACTORY_CONTROL_ENABLE

#include "oddraw.h"
#include "ChatHijackIds.h"
#include "Gaf.h"
#include "GameTickHook.h"
#include "PacketChatRouter.h"
#include "TenPlayerReplay.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
	constexpr DWORD kBuildingBuildState0EmptyAddr    = 0x0040278Bu; // 5 bytes: mov eax,[esi+3Ah]; test eax,eax
	constexpr DWORD kBuildingBuildState0DeactSkip    = 0x0040279Bu; // mov eax,5; pop..; ret 0Ch
	constexpr DWORD kBuildingBuildState2Addr         = 0x004027D9u; // 8 bytes: mov edi,[esp+44h]; push 0; push 0
	constexpr DWORD kBuildingBuildState3Addr         = 0x004029CAu; // 5 bytes: mov ebx,[esi+16h]; test ebx,ebx
	constexpr DWORD kBuildingBuildState3WaitExit     = 0x00402AD8u; // 1-tick wait return 2
	constexpr DWORD kBuildingBuildState3CompleteExit = 0x00402AF8u; // return 1 -> advance to state 4
	constexpr DWORD kBuildingBuildState4DecAddr      = 0x00402B34u; // 5 bytes: mov ecx,[esi+3Ah]; push edi; dec ecx
	constexpr DWORD kGetBuiltState2Addr              = 0x00402F31u; // 7 bytes: mov eax,[esp+24h]; test ah,80h
	constexpr DWORD kGetBuiltWaitExit                = 0x00402F3Au; // 30-tick non-decay wait return 2
	constexpr DWORD kUpdateOrdersButtonsAddr         = 0x0041A120u; // 5 bytes: mov eax,[00511DE8h]
	constexpr DWORD kHandleOrdersClickAddr           = 0x0041A490u; // 6 bytes: mov edx,[00511DE8h]
	constexpr DWORD kDrawButtonFrameAddr             = 0x004A6110u; // 7 bytes: mov si,[edi+138h]

	constexpr uint32_t kUnitAliveMask        = 0x10000000u;
	constexpr uint32_t kUnitBuildingMask     = 0x20000000u;
	constexpr uint32_t kUnitCanCloakMask     = 0x00002000u; // UnitDefStruct::UnitTypeMask_1
	constexpr uint32_t kOrderInsertAfterMask = 0x00001000u;
	constexpr int kMaxRepeatQueueNodes       = 512;
	constexpr int kMaxPacketUnits            = 24;

	static_assert(offsetof(UnitDefStruct, nWorkerTime) == 0x1FE, "nWorkerTime offset");
	static_assert(offsetof(UnitStruct, UnitOrders) == 0x5C, "UnitOrders offset");
	static_assert(offsetof(UnitStruct, UnitType) == 0x92, "UnitType offset");
	static_assert(offsetof(UnitStruct, UnitInGameIndex) == 0xA8, "UnitInGameIndex offset");
	static_assert(offsetof(UnitOrdersStruct, COBHandler_index) == 0x04, "COBHandler_index offset");
	static_assert(offsetof(UnitOrdersStruct, State) == 0x05, "State offset");
	static_assert(offsetof(UnitOrdersStruct, unknow_0) == 0x0A, "unknow_0 offset");
	static_assert(offsetof(UnitOrdersStruct, AttackTargat) == 0x16, "AttackTargat offset");
	static_assert(offsetof(UnitOrdersStruct, BuildUnitID) == 0x36, "BuildUnitID offset");
	static_assert(offsetof(UnitOrdersStruct, Order_State) == 0x42, "Order_State offset");
	static_assert(offsetof(PlayerStruct, Units) == 0x67, "PlayerStruct::Units offset");
	static_assert(offsetof(PlayerStruct, UnitsAry_End) == 0x6B, "PlayerStruct::UnitsAry_End offset");
	static_assert(offsetof(PlayerStruct, AllyFlagAry) == 0x108, "PlayerStruct::AllyFlagAry offset");
	static_assert(offsetof(TAdynmemStruct, desktopGUI) == 0x519, "TAdynmemStruct::desktopGUI offset");
	static_assert(offsetof(GUIInfo, TheActive_GUIMEM) == 0x18, "GUIInfo::TheActive_GUIMEM offset");
	static_assert(offsetof(GUIInfo, UIChange_f) == 0x60, "GUIInfo::UIChange_f offset");
	static_assert(offsetof(GUIMEMSTRUCT, ControlsAry) == 0x04, "GUIMEMSTRUCT::ControlsAry offset");
	static_assert(sizeof(GUI0IDControl) == 0x15B, "GUI0IDControl size");
	static_assert(offsetof(GUI1IDControl, name) == 0x02, "GUI1IDControl::name offset");
	static_assert(offsetof(GUI1IDControl, xpos) == 0x13, "GUI1IDControl::xpos offset");
	static_assert(offsetof(GUI1IDControl, ypos) == 0x15, "GUI1IDControl::ypos offset");
	static_assert(offsetof(GUI1IDControl, width) == 0x17, "GUI1IDControl::width offset");
	static_assert(offsetof(GUI1IDControl, height) == 0x19, "GUI1IDControl::height offset");
	static_assert(offsetof(GUI1IDControl, attribs) == 0x1B, "GUI1IDControl::attribs offset");
	static_assert(offsetof(GUI1IDControl, stages) == 0x136, "GUI1IDControl::stages offset");
	static_assert(offsetof(GUI1IDControl, status_init) == 0x138, "GUI1IDControl::status_init offset");

	typedef void (__stdcall* FnInsertOrder)(
		BYTE orderIdx, int queueFlag, UnitStruct* unit, int targetUnit,
		void* pos3, int buildUnitId, int count);
	typedef int (__stdcall* FnSearchGadget)(void* gadgetsBase, const char* substr);
	typedef void (__stdcall* FnGetGadgetName)(void* gadgetsBase, char* out17, int index);
	typedef void (__stdcall* FnSetGadgetActive)(GUIInfo* gui, int idx, int active);
	typedef void (__stdcall* FnSetButtonStage)(GUIInfo* gui, int idx, short stage);
	typedef void (__stdcall* FnSetButtonGrayed)(GUIInfo* gui, int idx, BYTE grayed);
	typedef void (__stdcall* FnMarkGUIUpdated)(GUIInfo* gui);
	typedef void (__stdcall* FnPlaySound)(const char* name, int arg2);
	typedef void* (__stdcall* FnLoadGaf)(const char* path);
	typedef GAFSequence* (__stdcall* FnFindGafEntry)(void* gafPtr, const char* entryName);
	typedef void (__thiscall* FnCobEmitSignal)(UnitStruct* unit, int signal, int value);
	typedef void (__stdcall* FnUpdateOrdersButtons)(UnitStruct* singleUnit);
	typedef int (__stdcall* FnHandleOrdersClick)(GUIInfo* gui, void* gadgetsBase);

	const FnInsertOrder      EngineInsertOrder      = reinterpret_cast<FnInsertOrder>(0x0043ADC0u);
	const FnSearchGadget     EngineSearchGadget     = reinterpret_cast<FnSearchGadget>(0x0049FE60u);
	const FnGetGadgetName    EngineGetGadgetName    = reinterpret_cast<FnGetGadgetName>(0x0049FED0u);
	const FnSetGadgetActive  EngineSetGadgetActive  = reinterpret_cast<FnSetGadgetActive>(0x004A03F0u);
	const FnSetButtonStage   EngineSetButtonStage   = reinterpret_cast<FnSetButtonStage>(0x004A11C0u);
	const FnSetButtonGrayed  EngineSetButtonGrayed  = reinterpret_cast<FnSetButtonGrayed>(0x004A1200u);
	const FnMarkGUIUpdated   EngineMarkGUIUpdated   = reinterpret_cast<FnMarkGUIUpdated>(0x0049FA90u);
	const FnPlaySound        EnginePlaySound        = reinterpret_cast<FnPlaySound>(0x0047F1A0u);
	const FnLoadGaf          EngineLoadGaf          = reinterpret_cast<FnLoadGaf>(0x004B8C60u);
	const FnFindGafEntry     EngineFindGafEntry     = reinterpret_cast<FnFindGafEntry>(0x004B8D40u);
	const FnCobEmitSignal    EngineCobEmitSignal    = reinterpret_cast<FnCobEmitSignal>(0x0048B090u);

	struct FactorySlot
	{
		bool     valid = false;
		uint16_t unitTypeId = 0;
		uint8_t  ownerId = 0;
		int32_t  posX = 0;
		int32_t  posZ = 0;
		bool     repeatEnabled = false;
		bool     pauseEnabled = false;
		bool     keptOpenWhilePaused = false;
	};

	struct SelectionSummary
	{
		int totalSelected = 0;
		int factoryCount = 0;
		int cloakCapableCount = 0;
		int repeatOnCount = 0;
		int pauseOnCount = 0;
		bool showFactoryButtons = false;
		int repeatState = 0; // 0=OFF, 1=ON, 2=MIXED
		int pauseState = 0;  // 0=OFF, 1=ON, 2=MIXED
		std::vector<UnitStruct*> selectedFactories;
	};

#pragma pack(push, 1)
	struct FactoryControlPacket
	{
		uint8_t  chatByte;        // 0x05
		uint8_t  nullText;        // 0x00
		uint8_t  msgId;           // ChatHijackId::FactoryControl
		uint16_t size;            // sizeof == 65
		uint8_t  commandMask;     // bit0: setRepeat, bit1: repeatValue, bit2: setPause, bit3: pauseValue
		uint8_t  ownerSlot;
		uint8_t  count;           // <= kMaxPacketUnits
		uint16_t unitIndices[kMaxPacketUnits];
		uint8_t  padding[65 - 8 - kMaxPacketUnits * 2];
	};
#pragma pack(pop)
	static_assert(sizeof(FactoryControlPacket) == 65, "FactoryControlPacket must match 65-byte chat packet");

	std::vector<FactorySlot> g_slots;
	int g_lastGameTime = -1;
	int g_lastShownRepeat = -1;
	int g_lastShownPause = -1;
	int g_lastShownMode = -1;
	const void* g_lastGadgetsBase = nullptr;
	int g_lastRepeatIdx = -1;
	int g_lastPauseIdx = -1;
	bool g_lastOverlapsCloak = false;
	const void* g_cloakHiddenBase = nullptr;
	int g_cloakHiddenIdx = -1;
	char g_cloakSavedActive = 0;

	// Loaded at most once per process from static HPI archives and reused across games.
	void* g_armGenGaf = nullptr;
	void* g_corGenGaf = nullptr;
	bool  g_armGenGafTried = false;
	bool  g_corGenGafTried = false;
	GAFSequence* g_armRepeatSeq = nullptr;
	GAFSequence* g_armPauseSeq  = nullptr;
	GAFSequence* g_corRepeatSeq = nullptr;
	GAFSequence* g_corPauseSeq  = nullptr;
	bool  g_armRepeatSeqTried = false;
	bool  g_armPauseSeqTried  = false;
	bool  g_corRepeatSeqTried = false;
	bool  g_corPauseSeqTried  = false;

	void ResetGuiTracking()
	{
		g_lastShownMode = -1;
		g_lastShownRepeat = -1;
		g_lastShownPause = -1;
		g_lastGadgetsBase = nullptr;
		g_lastRepeatIdx = -1;
		g_lastPauseIdx = -1;
		g_lastOverlapsCloak = false;
		g_cloakHiddenBase = nullptr;
		g_cloakHiddenIdx = -1;
		g_cloakSavedActive = 0;
	}

	bool IsInGame()
	{
		return DataShare != nullptr && DataShare->TAProgress == TAInGame;
	}

	BYTE* g_updateOrdersTrampoline = nullptr;
	BYTE* g_handleClickTrampoline = nullptr;

	std::unique_ptr<InlineSingleHook> g_state0EmptyHook;
	std::unique_ptr<InlineSingleHook> g_state2Hook;
	std::unique_ptr<InlineSingleHook> g_state3Hook;
	std::unique_ptr<InlineSingleHook> g_state4Hook;
	std::unique_ptr<InlineSingleHook> g_getBuiltDecayHook;
	std::unique_ptr<SingleHook>       g_updateButtonsHook;
	std::unique_ptr<SingleHook>       g_handleClickHook;
	std::unique_ptr<InlineSingleHook> g_drawButtonFrameHook;

	bool MatchesBytes(DWORD addr, const BYTE* expected, size_t len)
	{
		return std::memcmp(reinterpret_cast<const void*>(addr), expected, len) == 0;
	}

	BYTE* AllocTrampoline(DWORD origAddr, const BYTE* stolenBytes, size_t stolenLen)
	{
		BYTE* mem = static_cast<BYTE*>(VirtualAlloc(nullptr, stolenLen + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		if (!mem)
			return nullptr;
		std::memcpy(mem, stolenBytes, stolenLen);
		mem[stolenLen] = 0xE9;
		const DWORD nextOrig = origAddr + static_cast<DWORD>(stolenLen);
		const DWORD rel = nextOrig - reinterpret_cast<DWORD>(mem + stolenLen + 5);
		std::memcpy(mem + stolenLen + 1, &rel, 4);
		return mem;
	}

	bool IsRelevantFactory(const UnitStruct* u)
	{
		if (!u || u->UnitID == 0)
			return false;
		if ((u->UnitSelected & (kUnitAliveMask | kUnitBuildingMask)) != (kUnitAliveMask | kUnitBuildingMask))
			return false;
		const UnitDefStruct* def = u->UnitType;
		if (!def || def->GUINum == 0 || !def->CANBUILD_ptr || def->nWorkerTime == 0)
			return false;
		return true;
	}

	bool IsUnitAlive(const UnitStruct* u)
	{
		return u && u->UnitID != 0 && (u->UnitSelected & kUnitAliveMask) != 0;
	}

	size_t GetUnitArrayCount(const TAdynmemStruct* ta)
	{
		if (!ta || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p
			|| ta->EndOfUnitsArray_p < ta->BeginUnitsArray_p)
			return 0;
		// InitInGameUnitArray (0x4854A0) sets EndOfUnitsArray_p to the last valid unit slot (inclusive).
		const uintptr_t bytes = reinterpret_cast<uintptr_t>(ta->EndOfUnitsArray_p)
			- reinterpret_cast<uintptr_t>(ta->BeginUnitsArray_p);
		if (bytes % sizeof(UnitStruct) != 0)
			return 0;
		return static_cast<size_t>(bytes / sizeof(UnitStruct) + 1);
	}

	size_t GetSlotIndex(const TAdynmemStruct* ta, const UnitStruct* u)
	{
		if (GetUnitArrayCount(ta) == 0 || !u)
			return static_cast<size_t>(-1);
		const uintptr_t addr = reinterpret_cast<uintptr_t>(u);
		const uintptr_t base = reinterpret_cast<uintptr_t>(ta->BeginUnitsArray_p);
		const uintptr_t end  = reinterpret_cast<uintptr_t>(ta->EndOfUnitsArray_p);
		if (addr < base || addr > end || (addr - base) % sizeof(UnitStruct) != 0)
			return static_cast<size_t>(-1);
		return static_cast<size_t>((addr - base) / sizeof(UnitStruct));
	}

	int32_t RawFixedX(const UnitStruct* u)
	{
		int32_t v = 0;
		std::memcpy(&v, &u->XPos__, sizeof(v));
		return v;
	}

	int32_t RawFixedZ(const UnitStruct* u)
	{
		int32_t v = 0;
		std::memcpy(&v, &u->YPos__, sizeof(v));
		return v;
	}

	void EnsureEpoch(const TAdynmemStruct* ta)
	{
		if (!ta)
			return;
		if (ta->GameTime < g_lastGameTime)
		{
			g_slots.clear();
			ResetGuiTracking();
		}
		g_lastGameTime = ta->GameTime;
	}

	FactorySlot* ValidateSlot(const TAdynmemStruct* ta, const UnitStruct* u, bool createIfMissing)
	{
		EnsureEpoch(ta);
		const size_t idx = GetSlotIndex(ta, u);
		if (idx == static_cast<size_t>(-1))
			return nullptr;
		if (idx >= g_slots.size())
		{
			if (!createIfMissing)
				return nullptr;
			g_slots.resize(idx + 256);
		}
		FactorySlot& slot = g_slots[idx];
		if (!IsUnitAlive(u) || !IsRelevantFactory(u))
		{
			slot = FactorySlot{};
			return nullptr;
		}
		const int32_t rx = RawFixedX(u);
		const int32_t rz = RawFixedZ(u);
		const bool sameUnit = slot.valid
			&& slot.unitTypeId == static_cast<uint16_t>(u->UnitID)
			&& slot.ownerId == static_cast<uint8_t>(u->cOwnerID)
			&& slot.posX == rx
			&& slot.posZ == rz;
		if (!sameUnit)
		{
			if (!createIfMissing)
			{
				slot = FactorySlot{};
				return nullptr;
			}
			slot = FactorySlot{};
			slot.valid = true;
			slot.unitTypeId = static_cast<uint16_t>(u->UnitID);
			slot.ownerId = static_cast<uint8_t>(u->cOwnerID);
			slot.posX = rx;
			slot.posZ = rz;
		}
		return &slot;
	}

	bool IsFactoryRepeat(const TAdynmemStruct* ta, const UnitStruct* u)
	{
		const FactorySlot* s = ValidateSlot(ta, u, false);
		return s && s->repeatEnabled;
	}

	bool IsFactoryPaused(const TAdynmemStruct* ta, const UnitStruct* u)
	{
		const FactorySlot* s = ValidateSlot(ta, u, false);
		return s && s->pauseEnabled;
	}

	bool IsBuildingBuildOrder(const UnitOrdersStruct* o)
	{
		if (!o || !COBSciptHandler_Begin || !COBSciptHandler_End)
			return false;
		const COBHandle* begin = *COBSciptHandler_Begin;
		const COBHandle* end   = *COBSciptHandler_End;
		if (!begin || !end || end <= begin)
			return false;
		if (o->COBHandler_index >= static_cast<size_t>(end - begin))
			return false;
		return begin[o->COBHandler_index].orderFunctionPointer == reinterpret_cast<void*>(0x00402640u);
	}

	void ApplyFactoryStates(TAdynmemStruct* ta, UnitStruct* u,
		bool setRepeat, bool repeatVal, bool setPause, bool pauseVal)
	{
		if (!IsRelevantFactory(u))
			return;
		FactorySlot* slot = ValidateSlot(ta, u, true);
		if (!slot)
			return;

		if (setRepeat)
			slot->repeatEnabled = repeatVal;

		if (setPause)
		{
			const bool wasPaused = slot->pauseEnabled;
			slot->pauseEnabled = pauseVal;
			if (!pauseVal && wasPaused)
			{
				const bool hadKeptOpen = slot->keptOpenWhilePaused;
				slot->keptOpenWhilePaused = false;
				UnitOrdersStruct* head = u->UnitOrders;
				if (head && IsBuildingBuildOrder(head) && head->BuildCount > 0)
				{
					head->WakeMask |= 1u;
					head->mask |= 1u;
					head->unknow_0 = 0xFFFFFFFFu;
					if (head->AttackTargat && IsUnitAlive(head->AttackTargat))
					{
						// Prevent a stray GetBuilt decay tick during resume transition.
						head->AttackTargat->BuildWorkFlags |= 0x80u;
					}
				}
				else if (hadKeptOpen && u->UnitType)
				{
					EngineCobEmitSignal(u, 1, 0);
				}
			}
			else if (pauseVal && !wasPaused)
			{
				UnitOrdersStruct* head = u->UnitOrders;
				if (head && IsBuildingBuildOrder(head))
				{
					head->WakeMask |= 1u;
					head->mask |= 1u;
					head->unknow_0 = 0xFFFFFFFFu;
				}
			}
		}
	}

	void HandleRepeatOnBuildComplete(UnitStruct* factory, UnitOrdersStruct* finishedOrder)
	{
		if (!factory || !finishedOrder || !IsBuildingBuildOrder(finishedOrder))
			return;
		if (finishedOrder->BuildCount <= 0)
			return;

		const BYTE buildIdx = finishedOrder->COBHandler_index;
		const int buildUnitId = static_cast<int>(finishedOrder->BuildUnitID);

		UnitOrdersStruct* lastLaterBuild = nullptr;
		int buildNodeCount = 0;
		for (UnitOrdersStruct* cur = finishedOrder->NextOrder; cur; cur = cur->NextOrder)
		{
			if (cur->COBHandler_index == buildIdx && cur->BuildCount > 0)
			{
				lastLaterBuild = cur;
				++buildNodeCount;
			}
		}

		if (!lastLaterBuild)
		{
			// Only one active build node in the factory's queue: keep count balanced so it loops cleanly.
			finishedOrder->BuildCount += 1;
			return;
		}

		if (static_cast<int>(lastLaterBuild->BuildUnitID) == buildUnitId)
		{
			lastLaterBuild->BuildCount += 1;
			return;
		}

		if (buildNodeCount >= kMaxRepeatQueueNodes)
			return;

		// Place new repeated build order immediately after lastLaterBuild, ahead of any QMove/QPatrol rally orders.
		std::vector<UnitOrdersStruct*> prevMarked;
		for (UnitOrdersStruct* cur = factory->UnitOrders; cur; cur = cur->NextOrder)
		{
			if ((cur->Order_State & kOrderInsertAfterMask) != 0)
			{
				prevMarked.push_back(cur);
				cur->Order_State &= ~kOrderInsertAfterMask;
			}
		}
		lastLaterBuild->Order_State |= kOrderInsertAfterMask;
		EngineInsertOrder(buildIdx, 1, factory, 0, nullptr, buildUnitId, 1);

		// Restore insert-after marker only if caller had one on a still-present later node (leave newly inserted tail marked).
		if (!prevMarked.empty())
		{
			for (UnitOrdersStruct* cur = factory->UnitOrders; cur; cur = cur->NextOrder)
				cur->Order_State &= ~kOrderInsertAfterMask;
			for (UnitOrdersStruct* m : prevMarked)
			{
				for (UnitOrdersStruct* cur = factory->UnitOrders; cur; cur = cur->NextOrder)
				{
					if (cur == m)
					{
						cur->Order_State |= kOrderInsertAfterMask;
						break;
					}
				}
			}
		}
	}

	bool GadgetsOverlap(const GUI1IDControl& a, const GUI1IDControl& b)
	{
		if (a.width <= 0 || a.height <= 0 || b.width <= 0 || b.height <= 0)
			return false;
		const int aRight  = static_cast<int>(a.xpos) + static_cast<int>(a.width);
		const int aBottom = static_cast<int>(a.ypos) + static_cast<int>(a.height);
		const int bRight  = static_cast<int>(b.xpos) + static_cast<int>(b.width);
		const int bBottom = static_cast<int>(b.ypos) + static_cast<int>(b.height);
		return static_cast<int>(a.xpos) < bRight && aRight > static_cast<int>(b.xpos)
			&& static_cast<int>(a.ypos) < bBottom && aBottom > static_cast<int>(b.ypos);
	}

	bool PanelButtonsOverlapCloak(const GUI1IDControl* gadgets, int idxRepeat, int idxPause, int idxCloak)
	{
		if (!gadgets || idxCloak == -1 || idxRepeat == -1 || idxPause == -1)
			return false;
		return GadgetsOverlap(gadgets[idxRepeat], gadgets[idxCloak])
			|| GadgetsOverlap(gadgets[idxPause], gadgets[idxCloak]);
	}

	SelectionSummary CollectSelectionSummary(const TAdynmemStruct* ta, UnitStruct* singleUnitHint, bool deferToCloak)
	{
		SelectionSummary out;
		if (!ta)
			return out;

		auto visitUnit = [&](UnitStruct* u)
		{
			if (!IsUnitAlive(u))
				return;
			++out.totalSelected;
			if (u->UnitType && (u->UnitType->UnitTypeMask_1 & kUnitCanCloakMask) != 0)
				++out.cloakCapableCount;
			if (IsRelevantFactory(u))
			{
				++out.factoryCount;
				out.selectedFactories.push_back(u);
				if (IsFactoryRepeat(ta, u))
					++out.repeatOnCount;
				if (IsFactoryPaused(ta, u))
					++out.pauseOnCount;
			}
		};

		const size_t maxUnits = GetUnitArrayCount(ta);
		if (ta->ShowRangeUnitIndex != 0 && singleUnitHint && IsUnitAlive(singleUnitHint)
			&& (singleUnitHint->UnitSelected & UnitSelected_State) != 0)
		{
			visitUnit(singleUnitHint);
		}
		else if (ta->ShowRangeUnitIndex != 0 && !singleUnitHint
			&& static_cast<size_t>(ta->ShowRangeUnitIndex) < maxUnits)
		{
			UnitStruct* u = &ta->BeginUnitsArray_p[ta->ShowRangeUnitIndex];
			if (IsUnitAlive(u) && (u->UnitSelected & UnitSelected_State) != 0)
				visitUnit(u);
		}
		else if (maxUnits > 0)
		{
			const unsigned me = static_cast<unsigned char>(ta->LocalHumanPlayer_PlayerID);
			if (me < 10u)
			{
				const PlayerStruct& p = ta->Players[me];
				if (p.Units && p.UnitsAry_End
					&& p.Units >= ta->BeginUnitsArray_p
					&& p.UnitsAry_End <= ta->EndOfUnitsArray_p
					&& p.Units <= p.UnitsAry_End)
				{
					// PlayerStruct::UnitsAry_End is inclusive.
					for (UnitStruct* u = p.Units; u <= p.UnitsAry_End; ++u)
					{
						if ((u->UnitSelected & UnitSelected_State) != 0)
							visitUnit(u);
					}
				}
			}
		}

		out.showFactoryButtons = (out.factoryCount > 0 && (!deferToCloak || out.cloakCapableCount == 0));
		out.repeatState = (out.repeatOnCount == 0) ? 0 : (out.repeatOnCount == out.factoryCount ? 1 : 2);
		out.pauseState  = (out.pauseOnCount == 0)  ? 0 : (out.pauseOnCount == out.factoryCount ? 1 : 2);
		return out;
	}

	bool ContainsIgnoreCase(const char* haystack, const char* needle)
	{
		if (!haystack || !needle)
			return false;
		const size_t nlen = std::strlen(needle);
		if (nlen == 0)
			return true;
		for (const char* p = haystack; *p; ++p)
		{
			size_t i = 0;
			while (i < nlen && p[i] && std::toupper(static_cast<unsigned char>(p[i])) == std::toupper(static_cast<unsigned char>(needle[i])))
				++i;
			if (i == nlen)
				return true;
		}
		return false;
	}

	void EnsureGadgetGafSequence(GUI1IDControl* gadget, const char* gadgetName)
	{
		const bool isCore   = ContainsIgnoreCase(gadgetName, "COR");
		const bool isRepeat = ContainsIgnoreCase(gadgetName, "REPEAT");
		const bool isPause  = !isRepeat && ContainsIgnoreCase(gadgetName, "PAUSE");
		if (!isRepeat && !isPause)
			return;

		GAFSequence*& cachedSeq = isCore
			? (isRepeat ? g_corRepeatSeq : g_corPauseSeq)
			: (isRepeat ? g_armRepeatSeq : g_armPauseSeq);
		bool& seqTried = isCore
			? (isRepeat ? g_corRepeatSeqTried : g_corPauseSeqTried)
			: (isRepeat ? g_armRepeatSeqTried : g_armPauseSeqTried);

		if (!seqTried)
		{
			seqTried = true;
			void*& gafPtr = isCore ? g_corGenGaf : g_armGenGaf;
			bool& gafTried = isCore ? g_corGenGafTried : g_armGenGafTried;
			if (!gafTried)
			{
				gafTried = true;
				gafPtr = EngineLoadGaf(isCore ? "anims\\CORGEN.GAF" : "anims\\ARMGEN.GAF");
			}
			if (gafPtr)
			{
				const char* exactName = isCore
					? (isRepeat ? "CORREPEAT" : "CORPAUSE")
					: (isRepeat ? "ARMREPEAT" : "ARMPAUSE");
				cachedSeq = EngineFindGafEntry(gafPtr, exactName);
			}
		}

		if (cachedSeq && gadget->gafSequence != cachedSeq)
		{
			gadget->gafSequence = cachedSeq;
			// Restore full dimensions from the GAF frame in case TA fell back to BUTTONS0 (16x16) on unit build GUIs.
			if (cachedSeq->Frames > 0 && cachedSeq->PtrFrameAry[0].PtrFrame
				&& cachedSeq->PtrFrameAry[0].PtrFrame->Width > 0
				&& cachedSeq->PtrFrameAry[0].PtrFrame->Height > 0)
			{
				gadget->width  = static_cast<__int16>(cachedSeq->PtrFrameAry[0].PtrFrame->Width);
				gadget->height = static_cast<__int16>(cachedSeq->PtrFrameAry[0].PtrFrame->Height);
			}
			else if (gadget->width <= 16 || gadget->height <= 16)
			{
				gadget->width  = isRepeat ? 56 : 57;
				gadget->height = 21;
			}
			gadget->stages = 0;
			gadget->attribs &= ~0x4000;
		}
	}

	void SyncFactoryGUIButtons(UnitStruct* singleUnitHint)
	{
		if (!IsInGame())
		{
			ResetGuiTracking();
			return;
		}
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!ta)
			return;
		GUIInfo* gui = &ta->desktopGUI;
		GUIMEMSTRUCT* activeMem = gui->TheActive_GUIMEM;
		if (!activeMem || !activeMem->ControlsAry)
		{
			ResetGuiTracking();
			return;
		}
		void* gadgetsBase = activeMem->ControlsAry;
		GUI1IDControl* gadgets = reinterpret_cast<GUI1IDControl*>(activeMem->ControlsAry);

		const int idxRepeat = EngineSearchGadget(gadgetsBase, "REPEAT");
		const int idxPause  = EngineSearchGadget(gadgetsBase, "PAUSE");
		if (idxRepeat == -1 || idxPause == -1)
		{
			ResetGuiTracking();
			return;
		}
		const int idxCloak = EngineSearchGadget(gadgetsBase, "CLOAK");

		GUI1IDControl* repeatGadget = &gadgets[idxRepeat];
		GUI1IDControl* pauseGadget  = &gadgets[idxPause];
		char repeatName[17] = {};
		char pauseName[17]  = {};
		EngineGetGadgetName(gadgetsBase, repeatName, idxRepeat);
		EngineGetGadgetName(gadgetsBase, pauseName, idxPause);
		EnsureGadgetGafSequence(repeatGadget, repeatName);
		EnsureGadgetGafSequence(pauseGadget, pauseName);

		const bool overlapsCloak = PanelButtonsOverlapCloak(gadgets, idxRepeat, idxPause, idxCloak);
		const SelectionSummary sum = CollectSelectionSummary(ta, singleUnitHint, overlapsCloak);

		if (sum.showFactoryButtons)
		{
			if (overlapsCloak)
			{
				if (g_cloakHiddenBase != gadgetsBase || g_cloakHiddenIdx != idxCloak)
				{
					g_cloakSavedActive = gadgets[idxCloak].active;
					g_cloakHiddenBase = gadgetsBase;
					g_cloakHiddenIdx = idxCloak;
				}
				if (gadgets[idxCloak].active != 0)
					EngineSetGadgetActive(gui, idxCloak, 0);
			}
			EngineSetGadgetActive(gui, idxRepeat, 1);
			EngineSetGadgetActive(gui, idxPause, 1);
			EngineSetButtonGrayed(gui, idxRepeat, 0);
			EngineSetButtonGrayed(gui, idxPause, 0);

			repeatGadget->frameIndex = static_cast<unsigned char>(sum.repeatState * 2);
			pauseGadget->frameIndex  = static_cast<unsigned char>(sum.pauseState * 2);
		}
		else
		{
			EngineSetGadgetActive(gui, idxRepeat, 0);
			EngineSetGadgetActive(gui, idxPause, 0);
			if (idxCloak != -1 && g_cloakHiddenBase == gadgetsBase && g_cloakHiddenIdx == idxCloak)
			{
				if (gadgets[idxCloak].active != g_cloakSavedActive)
					EngineSetGadgetActive(gui, idxCloak, g_cloakSavedActive ? 1 : 0);
				g_cloakHiddenBase = nullptr;
				g_cloakHiddenIdx = -1;
				g_cloakSavedActive = 0;
			}
		}

		g_lastShownMode     = sum.showFactoryButtons ? 1 : 0;
		g_lastShownRepeat   = sum.repeatState;
		g_lastShownPause    = sum.pauseState;
		g_lastGadgetsBase   = gadgetsBase;
		g_lastRepeatIdx     = idxRepeat;
		g_lastPauseIdx      = idxPause;
		g_lastOverlapsCloak = overlapsCloak;
		EngineMarkGUIUpdated(gui);
	}

	bool CanLocalPlayerIssueFactoryCommands(const TAdynmemStruct* ta)
	{
		if (!ta || (DataShare && DataShare->PlayingDemo))
			return false;
		const unsigned meSlot = static_cast<unsigned char>(ta->LocalHumanPlayer_PlayerID);
		if (meSlot >= 10u)
			return false;
		const PlayerStruct& me = ta->Players[meSlot];
		if (!me.PlayerActive)
			return false;
		if (me.PlayerInfo && (me.PlayerInfo->PropertyMask & WATCH) != 0)
			return false;
		return true;
	}

	void BroadcastAndApply(TAdynmemStruct* ta, const std::vector<UnitStruct*>& factories,
		bool setRepeat, bool repeatVal, bool setPause, bool pauseVal)
	{
		if (!CanLocalPlayerIssueFactoryCommands(ta) || factories.empty())
			return;
		for (UnitStruct* u : factories)
			ApplyFactoryStates(ta, u, setRepeat, repeatVal, setPause, pauseVal);

		const unsigned meSlot = static_cast<unsigned char>(ta->LocalHumanPlayer_PlayerID);
		const PlayerStruct& me = ta->Players[meSlot];
		if (me.DirectPlayID == 0)
			return;

		for (size_t off = 0; off < factories.size(); off += kMaxPacketUnits)
		{
			FactoryControlPacket pkt{};
			pkt.chatByte = 0x05;
			pkt.nullText = 0x00;
			pkt.msgId    = ChatHijackId::FactoryControl;
			pkt.size     = sizeof(pkt);
			pkt.commandMask = (setRepeat ? 1u : 0u)
				| (repeatVal ? 2u : 0u)
				| (setPause  ? 4u : 0u)
				| (pauseVal  ? 8u : 0u);
			pkt.ownerSlot = static_cast<uint8_t>(meSlot);
			const size_t batch = (std::min)(static_cast<size_t>(kMaxPacketUnits), factories.size() - off);
			pkt.count = static_cast<uint8_t>(batch);
			for (size_t i = 0; i < batch; ++i)
				pkt.unitIndices[i] = static_cast<uint16_t>(factories[off + i]->UnitInGameIndex);
			HAPI_BroadcastMessage(me.DirectPlayID, reinterpret_cast<const char*>(&pkt), sizeof(pkt));
		}
	}

	void HandleIncomingPacket(unsigned fromDpid, const void* buf)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!ta || !buf || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p)
			return;

		const auto* pkt = reinterpret_cast<const FactoryControlPacket*>(buf);
		if (pkt->chatByte != 0x05 || pkt->nullText != 0x00 || pkt->msgId != ChatHijackId::FactoryControl
			|| pkt->size != sizeof(FactoryControlPacket))
			return;
		if (pkt->ownerSlot >= 10u || pkt->count == 0 || pkt->count > kMaxPacketUnits)
			return;

		PlayerStruct& owner = ta->Players[pkt->ownerSlot];
		if (!owner.PlayerActive)
			return;
		if (owner.PlayerInfo && (owner.PlayerInfo->PropertyMask & WATCH) != 0)
			return;
		if (!DataShare || !DataShare->PlayingDemo)
		{
			const unsigned meSlot = static_cast<unsigned char>(ta->LocalHumanPlayer_PlayerID);
			if (meSlot < 10u && ta->Players[meSlot].DirectPlayID == fromDpid && fromDpid != 0)
				return; // Local sender already applied immediately.
			if (owner.DirectPlayID != fromDpid)
				return;		// each client sends for its own player only
		}
		else if (InferredPlayerTypeIsLocal(&owner) && !TenPlayerReplay_IsFunnelPlayer(&owner))
			return;			// a recording plays other players' factories, or the tenth player's on the
							// viewer's row; this machine's own take no orders from outside

		const bool setRepeat = (pkt->commandMask & 1u) != 0;
		const bool repeatVal = (pkt->commandMask & 2u) != 0;
		const bool setPause  = (pkt->commandMask & 4u) != 0;
		const bool pauseVal  = (pkt->commandMask & 8u) != 0;

		const size_t maxUnits = GetUnitArrayCount(ta);

		for (uint8_t i = 0; i < pkt->count; ++i)
		{
			const uint16_t unitIdx = pkt->unitIndices[i];
			if (unitIdx >= maxUnits)
				continue;
			UnitStruct* u = &ta->BeginUnitsArray_p[unitIdx];
			if (!IsRelevantFactory(u) || static_cast<uint8_t>(u->cOwnerID) != pkt->ownerSlot)
				continue;
			ApplyFactoryStates(ta, u, setRepeat, repeatVal, setPause, pauseVal);
		}
		SyncFactoryGUIButtons(nullptr);
	}

	void __stdcall OnGameTick(int gameTime)
	{
		if (!IsInGame())
		{
			ResetGuiTracking();
			return;
		}
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!ta)
			return;
		EnsureEpoch(ta);

		const size_t maxUnits = GetUnitArrayCount(ta);
		if (maxUnits > 0)
		{
			const size_t bound = (std::min)(g_slots.size(), maxUnits);
			for (size_t i = 0; i < bound; ++i)
			{
				if (g_slots[i].valid)
					ValidateSlot(ta, &ta->BeginUnitsArray_p[i], false);
			}
		}

		// Keep visible Orders panel synced if state changed externally, via network, or page switch.
		const GUIInfo* gui = &ta->desktopGUI;
		const GUIMEMSTRUCT* activeMem = gui->TheActive_GUIMEM;
		const void* gadgetsBase = activeMem ? activeMem->ControlsAry : nullptr;
		const SelectionSummary sum = CollectSelectionSummary(ta, nullptr, g_lastOverlapsCloak);
		const int mode = sum.showFactoryButtons ? 1 : 0;
		if (gadgetsBase != g_lastGadgetsBase || mode != g_lastShownMode || sum.repeatState != g_lastShownRepeat || sum.pauseState != g_lastShownPause)
			SyncFactoryGUIButtons(nullptr);
	}

	int __stdcall BuildingBuildState0EmptyProc(PInlineX86StackBuffer pBuf)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitOrdersStruct* order = reinterpret_cast<UnitOrdersStruct*>(pBuf->Esi);
		UnitStruct* factory = reinterpret_cast<UnitStruct*>(pBuf->Ecx);
		if (!ta || !order || !factory)
			return 0;
		if (order->BuildCount <= 0 && IsRelevantFactory(factory) && IsFactoryPaused(ta, factory))
		{
			if (FactorySlot* s = ValidateSlot(ta, factory, true))
				s->keptOpenWhilePaused = true;
			pBuf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kBuildingBuildState0DeactSkip);
			return X86STRACKBUFFERCHANGE;
		}
		return 0;
	}

	int __stdcall BuildingBuildState2Proc(PInlineX86StackBuffer pBuf)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitOrdersStruct* order = reinterpret_cast<UnitOrdersStruct*>(pBuf->Esi);
		UnitStruct* factory = *reinterpret_cast<UnitStruct**>(pBuf->Esp + 0x44u);
		if (!ta || !order || !factory)
			return 0;
		if (IsRelevantFactory(factory) && IsFactoryPaused(ta, factory))
		{
			pBuf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kBuildingBuildState3WaitExit);
			return X86STRACKBUFFERCHANGE;
		}
		return 0;
	}

	int __stdcall BuildingBuildState3Proc(PInlineX86StackBuffer pBuf)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitOrdersStruct* order = reinterpret_cast<UnitOrdersStruct*>(pBuf->Esi);
		UnitStruct* factory = *reinterpret_cast<UnitStruct**>(pBuf->Esp + 0x44u);
		if (!ta || !order || !factory)
			return 0;
		UnitStruct* product = order->AttackTargat;
		if (!product)
			return 0;
		if (IsRelevantFactory(factory) && IsFactoryPaused(ta, factory))
		{
			if (product->Nanoframe == 0.0f)
			{
				pBuf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kBuildingBuildState3CompleteExit);
				return X86STRACKBUFFERCHANGE;
			}
			pBuf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kBuildingBuildState3WaitExit);
			return X86STRACKBUFFERCHANGE;
		}
		return 0;
	}

	int __stdcall BuildingBuildState4DecProc(PInlineX86StackBuffer pBuf)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitOrdersStruct* order = reinterpret_cast<UnitOrdersStruct*>(pBuf->Esi);
		UnitStruct* factory = reinterpret_cast<UnitStruct*>(pBuf->Edi);
		if (!ta || !order || !factory)
			return 0;
		if (IsRelevantFactory(factory) && IsFactoryRepeat(ta, factory))
			HandleRepeatOnBuildComplete(factory, order);
		return 0;
	}

	int __stdcall GetBuiltDecayProc(PInlineX86StackBuffer pBuf)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitStruct* product = reinterpret_cast<UnitStruct*>(pBuf->Edi);
		UnitOrdersStruct* order = reinterpret_cast<UnitOrdersStruct*>(pBuf->Esi);
		const uint32_t gate = *reinterpret_cast<uint32_t*>(pBuf->Esp + 0x24u);
		if (!ta || !product || !order)
			return 0;
		if ((gate & 0x8000u) == 0 && (gate & 1u) != 0)
		{
			UnitStruct* builder = order->AttackTargat;
			if (builder && IsUnitAlive(builder) && builder->UnitOrders && builder->UnitOrders->AttackTargat == product
				&& IsRelevantFactory(builder) && IsFactoryPaused(ta, builder))
			{
				pBuf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kGetBuiltWaitExit);
				return X86STRACKBUFFERCHANGE;
			}
		}
		return 0;
	}

	int __stdcall DrawButtonFrameProc(PInlineX86StackBuffer pBuf)
	{
		if (!IsInGame())
			return 0;
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		GUI1IDControl* gadget = reinterpret_cast<GUI1IDControl*>(pBuf->Edi);
		if (!ta || !gadget)
			return 0;
		const GUIMEMSTRUCT* activeMem = ta->desktopGUI.TheActive_GUIMEM;
		const void* gadgetsBase = activeMem ? activeMem->ControlsAry : nullptr;
		if (!gadgetsBase || gadgetsBase != g_lastGadgetsBase || g_lastRepeatIdx == -1 || g_lastPauseIdx == -1)
			return 0;
		const GUI1IDControl* gadgets = reinterpret_cast<const GUI1IDControl*>(gadgetsBase);
		const bool isRepeat = (gadget == &gadgets[g_lastRepeatIdx]);
		const bool isPause  = (gadget == &gadgets[g_lastPauseIdx]);
		if (!isRepeat && !isPause)
			return 0;

		EnsureGadgetGafSequence(gadget, gadget->name);
		// DrawButton already loaded gadget->gafSequence into EAX before 0x4A6110; keep EAX in sync on first draw.
		if (gadget->gafSequence)
			pBuf->Eax = reinterpret_cast<DWORD>(gadget->gafSequence);

		int state = 0;
		if (g_lastShownMode == 1 && g_lastShownRepeat >= 0 && g_lastShownPause >= 0)
		{
			state = isRepeat ? g_lastShownRepeat : g_lastShownPause;
		}
		else
		{
			const SelectionSummary sum = CollectSelectionSummary(ta, nullptr, g_lastOverlapsCloak);
			state = isRepeat ? sum.repeatState : sum.pauseState;
		}
		unsigned char baseFrame = static_cast<unsigned char>(state * 2);
		const GAFSequence* seq = gadget->gafSequence;
		if (seq && seq->Frames > 0)
		{
			const uint16_t maxFrames = seq->Frames;
			const short pressed = gadget->status_init;
			if (baseFrame + (pressed ? 1 : 0) >= maxFrames)
				baseFrame = static_cast<unsigned char>(state < maxFrames ? state : 0);
		}
		gadget->frameIndex = baseFrame;
		return 0;
	}

	void __stdcall UpdateOrdersButtons_Wrapper(UnitStruct* singleUnit)
	{
		if (g_updateOrdersTrampoline)
			reinterpret_cast<FnUpdateOrdersButtons>(g_updateOrdersTrampoline)(singleUnit);
		SyncFactoryGUIButtons(singleUnit);
	}

	int __stdcall HandleOrdersClick_Wrapper(GUIInfo* gui, void* gadgetsBase)
	{
		if (IsInGame() && gui && gadgetsBase)
		{
			const int activeIdx = gui->UIChange_f;
			if (activeIdx != -1)
			{
				char clickedName[17] = {};
				EngineGetGadgetName(gadgetsBase, clickedName, activeIdx);
				const bool isRepeat = ContainsIgnoreCase(clickedName, "REPEAT");
				const bool isPause  = !isRepeat && ContainsIgnoreCase(clickedName, "PAUSE");
				if (isRepeat || isPause)
				{
					TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
					const size_t maxUnits = GetUnitArrayCount(ta);
					UnitStruct* singleUnit = (ta && ta->ShowRangeUnitIndex != 0
						&& static_cast<size_t>(ta->ShowRangeUnitIndex) < maxUnits)
						? &ta->BeginUnitsArray_p[ta->ShowRangeUnitIndex]
						: nullptr;
					const int idxRepeat = EngineSearchGadget(gadgetsBase, "REPEAT");
					const int idxPause  = EngineSearchGadget(gadgetsBase, "PAUSE");
					const int idxCloak  = EngineSearchGadget(gadgetsBase, "CLOAK");
					const bool overlapsCloak = PanelButtonsOverlapCloak(
						reinterpret_cast<const GUI1IDControl*>(gadgetsBase), idxRepeat, idxPause, idxCloak);
					const SelectionSummary sum = CollectSelectionSummary(ta, singleUnit, overlapsCloak);
					if (sum.showFactoryButtons)
					{
						if (!CanLocalPlayerIssueFactoryCommands(ta))
							return 1;
						const uint8_t meSlot = static_cast<uint8_t>(ta->LocalHumanPlayer_PlayerID);
						std::vector<UnitStruct*> ownedFactories;
						ownedFactories.reserve(sum.selectedFactories.size());
						int ownedRepeatOn = 0;
						int ownedPauseOn = 0;
						for (UnitStruct* u : sum.selectedFactories)
						{
							if (static_cast<uint8_t>(u->cOwnerID) != meSlot)
								continue;
							ownedFactories.push_back(u);
							if (IsFactoryRepeat(ta, u))
								++ownedRepeatOn;
							if (IsFactoryPaused(ta, u))
								++ownedPauseOn;
						}
						if (ownedFactories.empty())
							return 1;
						if (isRepeat)
						{
							const bool nextVal = (ownedRepeatOn < static_cast<int>(ownedFactories.size()));
							BroadcastAndApply(ta, ownedFactories, true, nextVal, false, false);
						}
						else
						{
							const bool nextVal = (ownedPauseOn < static_cast<int>(ownedFactories.size()));
							BroadcastAndApply(ta, ownedFactories, false, false, true, nextVal);
						}
						EnginePlaySound("specialorders", 0);
						SyncFactoryGUIButtons(singleUnit);
						return 1;
					}
				}
			}
		}
		if (g_handleClickTrampoline)
			return reinterpret_cast<FnHandleOrdersClick>(g_handleClickTrampoline)(gui, gadgetsBase);
		return 0;
	}
}

namespace FactoryControl
{
	void Install()
	{
		if (g_state2Hook)
			return;

		static const BYTE kState0Bytes[]   = { 0x8B, 0x46, 0x3A, 0x85, 0xC0 };
		static const BYTE kState2Bytes[]   = { 0x8B, 0x7C, 0x24, 0x44, 0x6A, 0x00, 0x6A, 0x00 };
		static const BYTE kState3Bytes[]   = { 0x8B, 0x5E, 0x16, 0x85, 0xDB };
		static const BYTE kState4Bytes[]   = { 0x8B, 0x4E, 0x3A, 0x57, 0x49 };
		static const BYTE kGetBuiltBytes[] = { 0x8B, 0x44, 0x24, 0x24, 0xF6, 0xC4, 0x80 };
		static const BYTE kUpdateBtnBytes[]= { 0xA1, 0xE8, 0x1D, 0x51, 0x00 };
		static const BYTE kClickBytes[]    = { 0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00 };
		static const BYTE kDrawBtnBytes[]  = { 0x66, 0x8B, 0xB7, 0x38, 0x01, 0x00, 0x00 };

		const bool simOk =
			MatchesBytes(kBuildingBuildState0EmptyAddr, kState0Bytes, sizeof(kState0Bytes))
			&& MatchesBytes(kBuildingBuildState2Addr, kState2Bytes, sizeof(kState2Bytes))
			&& MatchesBytes(kBuildingBuildState3Addr, kState3Bytes, sizeof(kState3Bytes))
			&& MatchesBytes(kBuildingBuildState4DecAddr, kState4Bytes, sizeof(kState4Bytes))
			&& MatchesBytes(kGetBuiltState2Addr, kGetBuiltBytes, sizeof(kGetBuiltBytes));

		if (!simOk)
		{
			IDDrawSurface::OutptTxt("FactoryControl: signature mismatch on simulation hooks; skipped");
			return;
		}

		g_state0EmptyHook.reset(new InlineSingleHook(kBuildingBuildState0EmptyAddr, sizeof(kState0Bytes), INLINE_5BYTESLAGGERJMP, BuildingBuildState0EmptyProc));
		g_state2Hook.reset(new InlineSingleHook(kBuildingBuildState2Addr, sizeof(kState2Bytes), INLINE_5BYTESLAGGERJMP, BuildingBuildState2Proc));
		g_state3Hook.reset(new InlineSingleHook(kBuildingBuildState3Addr, sizeof(kState3Bytes), INLINE_5BYTESLAGGERJMP, BuildingBuildState3Proc));
		g_state4Hook.reset(new InlineSingleHook(kBuildingBuildState4DecAddr, sizeof(kState4Bytes), INLINE_5BYTESLAGGERJMP, BuildingBuildState4DecProc));
		g_getBuiltDecayHook.reset(new InlineSingleHook(kGetBuiltState2Addr, sizeof(kGetBuiltBytes), INLINE_5BYTESLAGGERJMP, GetBuiltDecayProc));

		if (MatchesBytes(kUpdateOrdersButtonsAddr, kUpdateBtnBytes, sizeof(kUpdateBtnBytes))
			&& MatchesBytes(kHandleOrdersClickAddr, kClickBytes, sizeof(kClickBytes))
			&& MatchesBytes(kDrawButtonFrameAddr, kDrawBtnBytes, sizeof(kDrawBtnBytes)))
		{
			g_updateOrdersTrampoline = AllocTrampoline(kUpdateOrdersButtonsAddr, kUpdateBtnBytes, sizeof(kUpdateBtnBytes));
			g_handleClickTrampoline  = AllocTrampoline(kHandleOrdersClickAddr, kClickBytes, sizeof(kClickBytes));
			if (g_updateOrdersTrampoline && g_handleClickTrampoline)
			{
				g_updateButtonsHook.reset(new SingleHook(kUpdateOrdersButtonsAddr, sizeof(kUpdateBtnBytes), INLINE_SINGLEJMP, reinterpret_cast<LPBYTE>(&UpdateOrdersButtons_Wrapper)));
				g_handleClickHook.reset(new SingleHook(kHandleOrdersClickAddr, sizeof(kClickBytes), INLINE_SINGLEJMP, reinterpret_cast<LPBYTE>(&HandleOrdersClick_Wrapper)));
				g_drawButtonFrameHook.reset(new InlineSingleHook(kDrawButtonFrameAddr, sizeof(kDrawBtnBytes), INLINE_5BYTESLAGGERJMP, DrawButtonFrameProc));
			}
			else
			{
				if (g_updateOrdersTrampoline)
				{
					VirtualFree(g_updateOrdersTrampoline, 0, MEM_RELEASE);
					g_updateOrdersTrampoline = nullptr;
				}
				if (g_handleClickTrampoline)
				{
					VirtualFree(g_handleClickTrampoline, 0, MEM_RELEASE);
					g_handleClickTrampoline = nullptr;
				}
			}
		}

		PacketChatRouter::GetInstance()->RegisterHandler(ChatHijackId::FactoryControl, HandleIncomingPacket, true);
		GameTickHook::GetInstance()->addCallback(OnGameTick);
	}

	void Shutdown()
	{
		g_drawButtonFrameHook.reset();
		g_handleClickHook.reset();
		g_updateButtonsHook.reset();
		g_getBuiltDecayHook.reset();
		g_state4Hook.reset();
		g_state3Hook.reset();
		g_state2Hook.reset();
		g_state0EmptyHook.reset();

		if (g_updateOrdersTrampoline)
		{
			VirtualFree(g_updateOrdersTrampoline, 0, MEM_RELEASE);
			g_updateOrdersTrampoline = nullptr;
		}
		if (g_handleClickTrampoline)
		{
			VirtualFree(g_handleClickTrampoline, 0, MEM_RELEASE);
			g_handleClickTrampoline = nullptr;
		}
		g_slots.clear();
		g_lastGameTime = -1;
		ResetGuiTracking();
	}
}

#endif // FACTORY_CONTROL_ENABLE
