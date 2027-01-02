#pragma once

#include <cstddef>
#include <cstdint>

namespace FactoryPadFacingCore
{
	constexpr uint8_t kMsgCreateUnit = 0x09u;
	constexpr uint8_t kMsgAttachUnit = 0x0Au;
	constexpr uint32_t kCreateUnitMsgSize = 23u;
	constexpr uint32_t kAttachUnitMsgSize = 7u;

	constexpr uint32_t kUnitAliveFlag = 0x10000000u;
	constexpr uint32_t kUnitDefBuilderFlag = 0x00000040u;

	// Factory build-pad matching tolerances in 16.16 world fixed-point units:
	// BuildingBuild (0x402640) copies 0x43E060(factory, padPiece) directly into the 0x09
	// create record, so X and Z match identically (2 px tolerance covers minor pad motion;
	// 16 px vertical tolerance covers slight platform elevation skew on remote peers).
	constexpr int64_t kBuilderSearchRadiusFx = 256LL << 16;
	constexpr int64_t kPadMatchHorizontalTolFx = 2LL << 16;
	constexpr int64_t kPadMatchVerticalTolFx = 16LL << 16;

	inline uint16_t ReadLe16(const uint8_t* p)
	{
		return static_cast<uint16_t>(
			static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
	}

	inline int64_t AbsDiff64(int32_t a, int32_t b)
	{
		const int64_t d = static_cast<int64_t>(a) - static_cast<int64_t>(b);
		return d < 0 ? -d : d;
	}

	// Returns true when the subpacket pacer (0x463790) has just queued a 0x09 CreateUnit
	// and the immediately following subpacket in the same aggregate frame is a 0x0A
	// AttachUnit attaching that exact newly-created unit slot to a non-zero carrier.
	// Holding the pacer's dueTick unchanged between those two subpackets ensures both
	// arrive in the same network pump tick, before any frame renders.
	inline bool ShouldKeepCreateAndAttachSameTick(
		const uint8_t* cur,
		uint32_t curLen,
		int remaining,
		const uint8_t* bufBegin,
		uint32_t bufCap)
	{
		if (!cur || remaining <= 1 || curLen != kCreateUnitMsgSize)
			return false;
		if (cur[0] != kMsgCreateUnit)
			return false;
		if (bufBegin && bufCap > 0)
		{
			if (cur < bufBegin)
				return false;
			const size_t offset = static_cast<size_t>(cur - bufBegin);
			if (offset > bufCap || (bufCap - offset) < (kCreateUnitMsgSize + kAttachUnitMsgSize))
				return false;
		}
		const uint8_t* const next = cur + curLen;
		if (next[0] != kMsgAttachUnit)
			return false;
		const uint16_t createdSlot = ReadLe16(cur + 3);
		const uint16_t attachChild = ReadLe16(next + 1);
		const uint16_t attachParent = ReadLe16(next + 3);
		return createdSlot != 0u && attachChild == createdSlot && attachParent != 0u;
	}

	// When a 0x09 CreateUnit skipped its tick advance so its paired 0x0A AttachUnit could share
	// tick T, check whether stock 0x463790 would have advanced a second time on the 0x0A itself
	// (after adding `rate` to `ebx` on the 0x09). Returning true lets the hook add the skipped
	// tick and rate before stock runs the second advance, so every later subpacket in the frame
	// stays on its exact stock tick.
	inline bool ShouldAdvanceTwiceAfterPairedAttach(uint32_t scaledCount, uint32_t ebx, uint32_t rate)
	{
		if (rate > 0xFFFFFFFFu - ebx)
			return false;
		return scaledCount >= (ebx + rate);
	}

	inline bool IsCandidatePadBuilder(
		uint32_t unitSelected,
		float nanoframe,
		uint32_t defTypeMask0,
		int32_t builderX,
		int32_t builderZ,
		int32_t childX,
		int32_t childZ)
	{
		if ((unitSelected & kUnitAliveFlag) == 0u)
			return false;
		if (nanoframe != 0.0f)
			return false;
		if ((defTypeMask0 & kUnitDefBuilderFlag) == 0u)
			return false;
		return AbsDiff64(builderX, childX) <= kBuilderSearchRadiusFx &&
			AbsDiff64(builderZ, childZ) <= kBuilderSearchRadiusFx;
	}

	inline bool IsFactoryPadPositionMatch(
		int32_t pieceX,
		int32_t pieceY,
		int32_t pieceZ,
		int32_t childX,
		int32_t childY,
		int32_t childZ,
		uint64_t& outScore)
	{
		const int64_t dx = AbsDiff64(pieceX, childX);
		const int64_t dy = AbsDiff64(pieceY, childY);
		const int64_t dz = AbsDiff64(pieceZ, childZ);
		if (dx > kPadMatchHorizontalTolFx || dz > kPadMatchHorizontalTolFx || dy > kPadMatchVerticalTolFx)
			return false;
		outScore = static_cast<uint64_t>(dx) + static_cast<uint64_t>(dz) + (static_cast<uint64_t>(dy) >> 2);
		return true;
	}

	// Prefer strictly closer matches; on an exact tie (e.g. root piece 0 "base" and child
	// piece k "pad"/"slip" sharing the origin), prefer a non-zero piece index so a rotating
	// pad piece wins over the stationary base piece. Because 0x09 does not name the piece,
	// if another non-zero fixed piece also shares the pad's exact origin at a lower index,
	// its turn is used briefly until 0x0A arrives (no worse than facing north).
	inline bool IsBetterPadPiece(bool hasBest, uint64_t bestScore, int bestPiece, uint64_t score, int piece)
	{
		if (!hasBest)
			return true;
		if (score < bestScore)
			return true;
		return score == bestScore && bestPiece == 0 && piece > 0;
	}
}
