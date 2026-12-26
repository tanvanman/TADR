#include "oddraw.h"
#include "config.h"
#include "FactoryExitDepth.h"

#if FACTORY_EXIT_DEPTH_ENABLE

#include "FactoryExitDepthCore.h"

#include <cstddef>
#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "IncreaseCompositeSize.h"
#include "LimitCrack.h"
#include "iddrawsurface.h"
#include "tafunctions.h"

static_assert(offsetof(GAFFrame, pZBuffer) == 0x14, "GAFFrame.pZBuffer offset");
static_assert(offsetof(UnitStruct, XPos__) == 0x6A, "UnitStruct.XPos__ offset");
static_assert(offsetof(TAdynmemStruct, SeaLevel) == 0x1427F, "TAdynmemStruct.SeaLevel offset");
static_assert(offsetof(TAProgramStruct, BLUE_TABLE) == 0xD0, "TAProgramStruct.BLUE_TABLE offset");

namespace
{
	// 00469975: mov edx, [esp+0x14]; test edx, edx (entry of Pass-A ground-unit draw loop)
	const DWORD kPassABeginAddr = 0x00469975u;
	const BYTE kExpectedPassABeginBytes[6] = { 0x8B, 0x54, 0x24, 0x14, 0x85, 0xD2 };

	// 00469AFD: call 0x00471F90 (particle layer 5 call immediately after Pass-A loop, disjoint from ModelRenderer 0x00469AF6)
	const DWORD kPassALoopEndAddr = 0x00469AFDu;
	const BYTE kExpectedPassALoopEndBytes[5] = { 0xE8, 0x8E, 0x84, 0x00, 0x00 };

	// 004596D8: call 0x004B90A0 (DrawFrameDepth inside FUN_00459200 attached-child loop)
	const DWORD kChildCompositeDrawAddr = 0x004596D8u;
	const BYTE kExpectedChildCompositeDrawBytes[5] = { 0xE8, 0xC3, 0xF9, 0x05, 0x00 };

	const int kDefaultCompositeDim = 600;

	std::unique_ptr<InlineSingleHook> g_passABeginHook;
	std::unique_ptr<InlineSingleHook> g_passALoopEndHook;
	std::unique_ptr<InlineSingleHook> g_childCompositeHook;
	FactoryExitDepth::PassAState g_state;
	bool g_installed = false;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
		{
			return true;
		}
		IDDrawSurface::OutptFmtTxt(
			"[FactoryExitDepth] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	int __stdcall EnterPassAProc(PInlineX86StackBuffer buf)
	{
		g_state.Restore();
		if (!buf)
		{
			return 0;
		}

		TAdynmemStruct* const ta = TAmainStruct_PtrPtr ? *TAmainStruct_PtrPtr : nullptr;
		if (!ta)
		{
			return 0;
		}

		const DWORD esp = buf->Esp;
		const int rowCount = *reinterpret_cast<const int*>(esp + 0x14);
		const int startBucket = *reinterpret_cast<const int*>(esp + 0x68);
		const int isDrawUnit = *reinterpret_cast<const int*>(esp + 0x228);
		if (rowCount <= 0 || isDrawUnit == 0)
		{
			return 0;
		}
		if (buf->Edi != reinterpret_cast<DWORD>(&ta->DrawRowBuckets_p))
		{
			return 0;
		}

		int maxCompWidth = kDefaultCompositeDim;
		int maxCompHeight = kDefaultCompositeDim;
		if (NowCrackLimit && NowCrackLimit->NowIncreaseCompositeBuf)
		{
			if (static_cast<int>(NowCrackLimit->NowIncreaseCompositeBuf->CurtX) > maxCompWidth)
			{
				maxCompWidth = static_cast<int>(NowCrackLimit->NowIncreaseCompositeBuf->CurtX);
			}
			if (static_cast<int>(NowCrackLimit->NowIncreaseCompositeBuf->CurtY) > maxCompHeight)
			{
				maxCompHeight = static_cast<int>(NowCrackLimit->NowIncreaseCompositeBuf->CurtY);
			}
		}

		FactoryExitDepth::DrawRowTableView grid;
		grid.buckets = ta->DrawRowBuckets_p;
		grid.writePtrs = ta->DrawRowWritePtrs_p;
		grid.counts = ta->DrawRowCounts_p;
		grid.capacity = ta->DrawRowWidth;
		grid.numRows = ta->DrawRows;

		g_state.BeginPassA(
			grid,
			startBucket,
			rowCount,
			maxCompWidth,
			maxCompHeight,
			ta->SeaLevel,
			ta->LOS_Sight_PlayerID);
		return 0;
	}

	int __stdcall LeavePassAProc(PInlineX86StackBuffer)
	{
		g_state.Restore();
		return 0;
	}

	int __stdcall ChildCompositeDrawProc(PInlineX86StackBuffer buf)
	{
		if (!buf || !g_state.inPassA)
		{
			return 0;
		}

		UnitStruct* const childUnit = reinterpret_cast<UnitStruct*>(buf->Esi);
		const FactoryExitDepth::AttachedExitChild* const childInfo = g_state.FindAttachedExitChild(childUnit);
		if (!childInfo)
		{
			return 0;
		}

		Object3doStruct* const parentObj = reinterpret_cast<Object3doStruct*>(buf->Ebp);
		UnitStruct* const parentUnit = parentObj ? parentObj->ThisUnit : nullptr;
		TAdynmemStruct* const ta = TAmainStruct_PtrPtr ? *TAmainStruct_PtrPtr : nullptr;
		TAProgramStruct* const program = TAProgramStruct_PtrPtr ? *TAProgramStruct_PtrPtr : nullptr;
		if (!parentUnit || !ta || !program)
		{
			return 0;
		}

		const DWORD esp = buf->Esp;
		const GAFFrame* const uBitmap = *reinterpret_cast<GAFFrame* const*>(esp + 0x00);
		GAFFrame* const compBuf = *reinterpret_cast<GAFFrame* const*>(esp + 0x04);
		const int relScreenX = *reinterpret_cast<const int*>(esp + 0x08);
		const int relScreenY = *reinterpret_cast<const int*>(esp + 0x0C);
		const int relH = *reinterpret_cast<const int*>(esp + 0x10);
		OFFSCREEN* targetOffscreen = *reinterpret_cast<OFFSCREEN* const*>(esp + 0x48);
		const int fScreenY = *reinterpret_cast<const int*>(esp + 0x4C);
		const short fRelX = *reinterpret_cast<const short*>(esp + 0x52);
		if (!targetOffscreen)
		{
			targetOffscreen = program->CurrentOFFSCREEN;
		}

		if (childInfo->isSubmergedUnderSurfaceFactory)
		{
			if (FactoryExitDepth::CompositeSubmergedChildIntoParent(
				childUnit,
				parentUnit,
				uBitmap,
				compBuf,
				relScreenX,
				relScreenY,
				relH,
				ta->SeaLevel,
				program->BLUE_TABLE))
			{
				// Skip stock call 0x004B90A0 (ret 0x14): 0x004596DD reads only callee-saved esi.
				buf->Esp += 0x14u;
				buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(
					kChildCompositeDrawAddr + sizeof(kExpectedChildCompositeDrawBytes));
				return X86STRACKBUFFERCHANGE;
			}
			return 0;
		}

		const int groundAlt = GetPosHeight
			? GetPosHeight(reinterpret_cast<Position_Dword*>(&childUnit->XPos__))
			: -1;

		FactoryExitDepth::DrawAttachedUnitShadowBeforeComposite(
			childUnit,
			parentUnit,
			uBitmap,
			compBuf,
			relScreenX,
			relScreenY,
			relH,
			targetOffscreen,
			fScreenY,
			fRelX,
			ta->SeaLevel,
			groundAlt,
			static_cast<unsigned char>(ta->GameOptionMask),
			ta->mapDebugMode,
			static_cast<unsigned int>(program->IsFullScreen_mask),
			program->ALPHA_TABLE);

		const int sea = static_cast<int>(ta->SeaLevel);
		const int uAlt = static_cast<int>(static_cast<short>(childUnit->ZPos));
		const int fAlt = static_cast<int>(static_cast<short>(parentUnit->ZPos));
		if (uAlt < sea && fAlt >= sea)
		{
			if (FactoryExitDepth::CompositePartlySubmergedChildIntoParent(
				childUnit,
				parentUnit,
				uBitmap,
				compBuf,
				relScreenX,
				relScreenY,
				relH,
				ta->SeaLevel,
				ta->LOS_Sight_PlayerID,
				program->BLUE_TABLE))
			{
				buf->Esp += 0x14u;
				buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(
					kChildCompositeDrawAddr + sizeof(kExpectedChildCompositeDrawBytes));
				return X86STRACKBUFFERCHANGE;
			}
		}
		return 0;
	}
}

namespace FactoryExitDepth
{
	void Install()
	{
		if (g_installed)
		{
			return;
		}

		if (!HasExpectedBytes(kPassABeginAddr, kExpectedPassABeginBytes, sizeof(kExpectedPassABeginBytes)) ||
			!HasExpectedBytes(kPassALoopEndAddr, kExpectedPassALoopEndBytes, sizeof(kExpectedPassALoopEndBytes)) ||
			!HasExpectedBytes(kChildCompositeDrawAddr, kExpectedChildCompositeDrawBytes, sizeof(kExpectedChildCompositeDrawBytes)))
		{
			return;
		}

		g_passABeginHook.reset(new InlineSingleHook(
			kPassABeginAddr,
			static_cast<int>(sizeof(kExpectedPassABeginBytes)),
			INLINE_5BYTESLAGGERJMP,
			EnterPassAProc));
		g_passALoopEndHook.reset(new InlineSingleHook(
			kPassALoopEndAddr,
			static_cast<int>(sizeof(kExpectedPassALoopEndBytes)),
			INLINE_5BYTESLAGGERJMP,
			LeavePassAProc));
		g_childCompositeHook.reset(new InlineSingleHook(
			kChildCompositeDrawAddr,
			static_cast<int>(sizeof(kExpectedChildCompositeDrawBytes)),
			INLINE_5BYTESLAGGERJMP,
			ChildCompositeDrawProc));
		g_installed = true;
	}

	void Shutdown()
	{
		g_state.Restore();
		if (!g_installed)
		{
			return;
		}

		g_childCompositeHook.reset();
		g_passALoopEndHook.reset();
		g_passABeginHook.reset();
		g_installed = false;
	}

	bool IsInstalled()
	{
		return g_installed;
	}

	bool HasTemporaryExitChildren(const UnitStruct* factoryUnit)
	{
		return g_installed && g_state.HasTemporaryExitChildren(factoryUnit);
	}

	bool IsAttachedExitChild(const UnitStruct* unit)
	{
		return g_installed && g_state.IsAttachedExitChild(unit);
	}

	bool IsSubmergedExitChild(const UnitStruct* unit)
	{
		if (!g_installed)
		{
			return false;
		}
		const AttachedExitChild* const info = g_state.FindAttachedExitChild(unit);
		return info != nullptr && info->isSubmergedUnderSurfaceFactory;
	}

	bool IsStandardExitChild(const UnitStruct* unit)
	{
		if (!g_installed)
		{
			return false;
		}
		const AttachedExitChild* const info = g_state.FindAttachedExitChild(unit);
		return info != nullptr && !info->isSubmergedUnderSurfaceFactory;
	}

	bool ShouldCastHardwareExitShadow(
		const UnitStruct* childUnit,
		const UnitStruct* parentUnit,
		int& outShadowDeltaY)
	{
		outShadowDeltaY = 0;
		if (!g_installed || !IsStandardExitChild(childUnit))
		{
			return false;
		}
		TAdynmemStruct* const ta = TAmainStruct_PtrPtr ? *TAmainStruct_PtrPtr : nullptr;
		TAProgramStruct* const program = TAProgramStruct_PtrPtr ? *TAProgramStruct_PtrPtr : nullptr;
		if (!ta || !program)
		{
			return false;
		}
		if (!ShouldCastAttachedExitShadow(
			childUnit,
			parentUnit,
			static_cast<unsigned char>(ta->GameOptionMask),
			ta->mapDebugMode,
			static_cast<unsigned int>(program->IsFullScreen_mask),
			program->ALPHA_TABLE))
		{
			return false;
		}

		const int uAlt = static_cast<int>(static_cast<short>(childUnit->ZPos));
		const int groundAlt = GetPosHeight
			? GetPosHeight(const_cast<Position_Dword*>(reinterpret_cast<const Position_Dword*>(&childUnit->XPos__)))
			: -1;
		if (groundAlt >= 0)
		{
			int delta = (uAlt >> 1) - (groundAlt >> 1);
			if (delta < 0)
			{
				delta = 0;
			}
			else if (delta > kMaxShadowDeltaY)
			{
				delta = kMaxShadowDeltaY;
			}
			outShadowDeltaY = delta;
		}
		return true;
	}
}

#endif
