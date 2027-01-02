#include "config.h"
#include "FactoryPadFacing.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <memory>

#include "FactoryPadFacingCore.h"
#include "FunctionPatch.h"
#include "StockCode.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"
#if HARDWARE_RENDERER_ENABLE
#include "ModelCapture.h"
#endif

namespace
{
	// 1. AttachUnit_Apply @0x0048AB70, attach-only branch:
	//    0048ACA7: mov [esi+0x110], edx (after links are made and hidden bit computed)
	const DWORD kAttachUnitAttachedAddr = 0x0048ACA7u;
	const BYTE kExpectedAttachBytes[6] = {
		0x89, 0x96, 0x10, 0x01, 0x00, 0x00
	};

#if FACTORY_PAD_FACING_PACER_ENABLE
	// 2. Queued subpacket pacer @0x00463790, paced tick-advance branch:
	//    00463A82: mov edx, dword ptr [esp+34h] ; 8B 54 24 34
	//    00463A86: mov ecx, ebp                 ; 8B CD
	//    00463A88: add ebx, edx                 ; 03 DA
	//    00463A8A: inc ecx                      ; 41
	//    00463A8B: mov dword ptr [esp+2Ch], ecx ; 89 4C 24 2C
	//    00463A8F: mov edx, dword ptr [esp+28h] ; resume after tick advance
	const DWORD kPacerAdvanceAddr = 0x00463A82u;
	const DWORD kPacerSkipAdvanceAddr = 0x00463A8Fu;
	const BYTE kExpectedPacerBytes[6] = {
		0x8B, 0x54, 0x24, 0x34, 0x8B, 0xCD
	};
#endif

	// 3. CreateFromNetwork @0x004861D0:
	//    00486306: call 0x0048A870 (AdjustUnitAltitude, right after 0x486301 writes BuildAngle)
	const DWORD kCreateFromNetAdjustCallSite = 0x00486306u;
	const DWORD kAdjustUnitAltitudeAddr = 0x0048A870u;

	// 0x43E180(out, carrier, piece), stdcall, ret 0xC: writes carrier's turn plus piece's turn.
	const DWORD kCarrierPieceTurnAddr = 0x0043E180u;
	typedef Volume_Word* (__stdcall* CarrierPieceTurnFn)(Volume_Word* out, UnitStruct* carrier, int piece);

	// 0x43E060(out3, unit, piece), stdcall, ret 0xC: writes piece's world (X, Y-alt, Z-depth).
	const DWORD kCarrierPiecePosAddr = 0x0043E060u;
	typedef void (__stdcall* CarrierPiecePosFn)(int32_t* out3, UnitStruct* unit, int piece);

	typedef void (__stdcall* AdjustUnitAltitudeFn)(UnitStruct* unit);

	const StockRange kAttachRelied[] = {
		{ kCarrierPieceTurnAddr, 0x60u, 0xE0AE8F82u, "the turn of a carrier's piece" },
	};

#if FACTORY_PAD_FACING_PACER_ENABLE
	const StockRange kPacerRelied[] = {
		{ 0x00463A5Bu, 0x50u, 0x1840C29Cu, "the subpacket pacer's tick advance" },
	};
#endif

	const StockRange kCreateRelied[] = {
		{ kCarrierPieceTurnAddr, 0x60u, 0xE0AE8F82u, "the turn of a carrier's piece" },
		{ kCarrierPiecePosAddr, 0x4Au, 0xCFFE8331u, "the position of a carrier's piece" },
	};

	std::unique_ptr<InlineSingleHook> g_attachHook;
#if FACTORY_PAD_FACING_PACER_ENABLE
	std::unique_ptr<InlineSingleHook> g_pacerHook;
	const uint8_t* g_pairedAttachPtr = nullptr;
#endif
	std::unique_ptr<SingleHook> g_createAdjustHook;
	BYTE g_createAdjustRel[4] = {};
	bool g_installed = false;

	inline TAdynmemStruct* GetTA()
	{
		return *reinterpret_cast<TAdynmemStruct* const*>(0x00511DE8u);
	}

	inline void ReadUnitPosFx(const UnitStruct* unit, int32_t& outX, int32_t& outYAlt, int32_t& outZDepth)
	{
		std::memcpy(&outX, &unit->XPos__, sizeof(outX));
		std::memcpy(&outYAlt, &unit->ZPos__, sizeof(outYAlt));
		std::memcpy(&outZDepth, &unit->YPos__, sizeof(outZDepth));
	}

	inline void ForgetHardwarePose(const UnitStruct* unit)
	{
#if HARDWARE_RENDERER_ENABLE
		if (unit && unit->Object3do)
			ModelCapture::ForgetPoseHistory(unit->Object3do);
#else
		(void)unit;
#endif
	}

	int __stdcall AttachUnitAttachedProc(PInlineX86StackBuffer buf)
	{
		// At 0x0048ACA7: Esi = UnitStruct* child, Edi = UnitStruct* carrier, both alive and linked;
		// the child's piece byte is already stored (0x48AC68).
		UnitStruct* child = reinterpret_cast<UnitStruct*>(buf->Esi);
		UnitStruct* carrier = reinterpret_cast<UnitStruct*>(buf->Edi);
		if (!child || !carrier || child->Nanoframe == 0.0f)
			return 0;

		// 0x43E180 reads the piece's record unbounded; -1 is the hidden piece.
		const int piece = child->CarrierPiece;
		if (!carrier->Object3do || piece < 0 || piece >= carrier->Object3do->NumParts)
			return 0;

		reinterpret_cast<CarrierPieceTurnFn>(kCarrierPieceTurnAddr)(&child->Turn, carrier, piece);
		ForgetHardwarePose(child);
		return 0;
	}

#if FACTORY_PAD_FACING_PACER_ENABLE
	int __stdcall PacerAdvanceProc(PInlineX86StackBuffer buf)
	{
		// At 0x00463A82:
		//   Esi = current subpacket pointer just queued
		//   Eax = current subpacket length (masked to u16 at 0x463A53)
		//   Edi = subpackets queued so far (including current); Ebx = next tick threshold
		//   Ebp = current dueTick ([Esp+0x2C]); [Esp+0x34] = rate added to Ebx per tick
		//   [Esp+0x10] = pacer state `this` (+0x04 = buffer capacity, +0x0C = copy buffer base)
		//   [Esp+0x24] = validated subpackets remaining in this aggregate frame (including current)
		const uint8_t* const cur = reinterpret_cast<const uint8_t*>(buf->Esi);
		const bool wasPairedAttach = (g_pairedAttachPtr != nullptr && g_pairedAttachPtr == cur);
		g_pairedAttachPtr = nullptr;

		if (wasPairedAttach)
		{
			// The preceding 0x09 skipped its tick advance so this 0x0A could share tick T.
			// Compensate if stock would also have advanced on this 0x0A (after 0x09 added rate
			// to ebx), so every subsequent subpacket in the frame keeps its exact stock tick.
			const uint32_t rate = *reinterpret_cast<const uint32_t*>(buf->Esp + 0x34u);
			const uint32_t scaledCount = buf->Edi << 4;
			if (FactoryPadFacingCore::ShouldAdvanceTwiceAfterPairedAttach(scaledCount, buf->Ebx, rate))
			{
				buf->Ebx += rate;
				buf->Ebp += 1u;
			}
			return 0;
		}

		const uint32_t curLen = buf->Eax & 0xFFFFu;
		const int remaining = *reinterpret_cast<const int*>(buf->Esp + 0x24u);
		const uint8_t* const self = *reinterpret_cast<const uint8_t* const*>(buf->Esp + 0x10u);
		const uint8_t* const bufBegin = self ? *reinterpret_cast<const uint8_t* const*>(self + 0x0Cu) : nullptr;
		const uint32_t bufCap = self ? *reinterpret_cast<const uint32_t*>(self + 0x04u) : 0u;

		if (FactoryPadFacingCore::ShouldKeepCreateAndAttachSameTick(cur, curLen, remaining, bufBegin, bufCap))
		{
			g_pairedAttachPtr = cur + curLen;
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kPacerSkipAdvanceAddr);
			return X86STRACKBUFFERCHANGE;
		}
		return 0;
	}
#endif

	struct MatchedPad
	{
		UnitStruct* builder = nullptr;
		int piece = -1;
	};

	MatchedPad FindRemoteFactoryPad(UnitStruct* child)
	{
		MatchedPad none;
		if (!child || child->Nanoframe == 0.0f)
			return none;
		if ((child->UnitSelected & UnitStructure_State) != 0u || child->TransporterUnit_p != nullptr)
			return none;

		TAdynmemStruct* const ta = GetTA();
		if (!ta || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p)
			return none;
		const unsigned ownerIdx = child->cOwnerID;
		if (ownerIdx >= 10u)
			return none;

		UnitStruct* begin = ta->Players[ownerIdx].Units;
		UnitStruct* end = ta->Players[ownerIdx].UnitsAry_End;
		if (!begin || !end || begin > end)
			return none;
		if (begin < ta->BeginUnitsArray_p)
			begin = ta->BeginUnitsArray_p;
		// Player.UnitsAry_End is inclusive; the global EndOfUnitsArray_p bound is exclusive.
		if (end >= ta->EndOfUnitsArray_p)
			end = ta->EndOfUnitsArray_p - 1;
		if (begin > end)
			return none;

		int32_t childX = 0, childYAlt = 0, childZDepth = 0;
		ReadUnitPosFx(child, childX, childYAlt, childZDepth);

		UnitStruct* bestBuilder = nullptr;
		int bestPiece = -1;
		uint64_t bestScore = 0;

		for (UnitStruct* u = begin; u <= end; ++u)
		{
			if (u == child || !u->UnitType || !u->Object3do)
				continue;

			int32_t bx = 0, by = 0, bz = 0;
			ReadUnitPosFx(u, bx, by, bz);
			if (!FactoryPadFacingCore::IsCandidatePadBuilder(
				u->UnitSelected, u->Nanoframe, u->UnitType->UnitTypeMask_0,
				bx, bz, childX, childZDepth))
			{
				continue;
			}

			const int numParts = u->Object3do->NumParts;
			if (numParts <= 0 || numParts > 256)
				continue;

			for (int p = 0; p < numParts; ++p)
			{
				int32_t piecePos[3] = {};
				reinterpret_cast<CarrierPiecePosFn>(kCarrierPiecePosAddr)(piecePos, u, p);
				uint64_t score = 0;
				if (!FactoryPadFacingCore::IsFactoryPadPositionMatch(
					piecePos[0], piecePos[1], piecePos[2],
					childX, childYAlt, childZDepth, score))
				{
					continue;
				}
				if (FactoryPadFacingCore::IsBetterPadPiece(bestBuilder != nullptr, bestScore, bestPiece, score, p))
				{
					bestBuilder = u;
					bestPiece = p;
					bestScore = score;
				}
			}
		}

		return { bestBuilder, bestPiece };
	}

	void __stdcall CreateFromNetworkAdjustAltitudeHook(UnitStruct* child)
	{
		ForgetHardwarePose(child);
		// Match against the raw 0x09 position before 0x48A870 adjusts altitude (+0x6E),
		// then run 0x48A870 with the stock BuildAngle so ground-plate sampling (0x48A490)
		// writes the exact stock altitude, and only apply the pad's turn afterwards.
		const MatchedPad pad = FindRemoteFactoryPad(child);
		reinterpret_cast<AdjustUnitAltitudeFn>(kAdjustUnitAltitudeAddr)(child);
		if (child && pad.builder && pad.builder->Object3do &&
			pad.piece >= 0 && pad.piece < pad.builder->Object3do->NumParts)
		{
			reinterpret_cast<CarrierPieceTurnFn>(kCarrierPieceTurnAddr)(&child->Turn, pad.builder, pad.piece);
		}
	}
}

namespace FactoryPadFacing
{
	void Install()
	{
		if (g_installed)
			return;
		g_installed = true;

		const StockRange* const attachChanged = FirstNotStock(kAttachRelied, _countof(kAttachRelied));
		if (attachChanged || std::memcmp(reinterpret_cast<const void*>(kAttachUnitAttachedAddr),
			kExpectedAttachBytes, sizeof(kExpectedAttachBytes)) != 0)
		{
			IDDrawSurface::OutptFmtTxt("[FactoryPadFacing] attach hook disabled: %s is not the stock code",
				attachChanged ? attachChanged->what : "the attach at 0x0048ACA7");
		}
		else
		{
			g_attachHook.reset(new InlineSingleHook(
				kAttachUnitAttachedAddr,
				static_cast<int>(sizeof(kExpectedAttachBytes)),
				INLINE_5BYTESLAGGERJMP,
				AttachUnitAttachedProc));
		}

#if FACTORY_PAD_FACING_PACER_ENABLE
		const StockRange* const pacerChanged = FirstNotStock(kPacerRelied, _countof(kPacerRelied));
		if (pacerChanged || std::memcmp(reinterpret_cast<const void*>(kPacerAdvanceAddr),
			kExpectedPacerBytes, sizeof(kExpectedPacerBytes)) != 0)
		{
			IDDrawSurface::OutptFmtTxt("[FactoryPadFacing] pacer hook disabled: %s is not the stock code",
				pacerChanged ? pacerChanged->what : "the pacer advance at 0x00463A82");
		}
		else
		{
			g_pairedAttachPtr = nullptr;
			g_pacerHook.reset(new InlineSingleHook(
				kPacerAdvanceAddr,
				static_cast<int>(sizeof(kExpectedPacerBytes)),
				INLINE_5BYTESLAGGERJMP,
				PacerAdvanceProc));
		}
#endif

		const StockRange* const createChanged = FirstNotStock(kCreateRelied, _countof(kCreateRelied));
		if (createChanged || !StockCode::CallsTo(kCreateFromNetAdjustCallSite, kAdjustUnitAltitudeAddr))
		{
			IDDrawSurface::OutptFmtTxt("[FactoryPadFacing] remote-create hook disabled: %s is not the stock code",
				createChanged ? createChanged->what : "the call at 0x00486306");
		}
		else
		{
			StockCode::Redirect(g_createAdjustHook, g_createAdjustRel,
				kCreateFromNetAdjustCallSite, &CreateFromNetworkAdjustAltitudeHook);
		}
	}

	void Shutdown()
	{
		if (!g_installed)
			return;

		g_createAdjustHook.reset();
#if FACTORY_PAD_FACING_PACER_ENABLE
		g_pacerHook.reset();
		g_pairedAttachPtr = nullptr;
#endif
		g_attachHook.reset();
		g_installed = false;
	}
}
