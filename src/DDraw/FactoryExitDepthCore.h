#pragma once

#include <cstdlib>
#include <vector>

#include "oddraw.h"
#include "Gaf.h"
#include "tamem.h"

// Header-only Pass-A factory-exit depth grouping and shadow helper so unit tests
// in src/DDraw/test/ exercise the exact production logic without TotalA.exe hooks.
namespace FactoryExitDepth
{
	const unsigned int kUnitStateMoveLayerMask = 0x3u;
	const unsigned int kUnitStateMoveLayerGround = 0x1u;
	const unsigned int kUnitStateSonarVisible = 0x200u;
	const unsigned int kUnitStateHidden = 0x20000u;
	const unsigned int kUnitStateStructure = 0x20000000u;

	const unsigned long kUnitTypeBuilderBit = UNITINFOMASK_0::builder; // 0x40 (tamem.h)
	const unsigned long kUnitTypeSkipShadowMask = 0x02081000u; // canhover (0x1000) | floater (0x80000) | NoShadow (0x02000000)
	const unsigned long kUnitTypeDiggerBit = 0x40000000u;

	const unsigned short kUnitCloakedBit = 0x4u;
	const unsigned char kZBufferEnabledBit = 0x1u;
	const unsigned char kYardMapBlockedMask = 0x6u;

	const unsigned char kGameOptionUnitShadowsMask = 0x0Cu; // bit 2: shadows | bit 3: unit shadows
	const unsigned int kFullScreenAlphaTableBit = 0x20u;

	const int kHeightBiasDefault = 0x32;
	const int kHeightBiasDigger = 0x7D;
	const int kShadowOffsetX = 5;
	const int kShadowPadHeightMargin = 6;
	const int kMaxShadowDeltaY = 32;

	const int kMaxFactoryChildren = 15;
	const int kMaxHardwareRadius = 820;
	const int kMaxVerticalDelta = 120;
	const int kMaxUnderwaterNegativeRelH = 16;
	const int kSubmergedPadClearMargin = 2;
	const int kMinModelRadius = 16;
	const int kMaxModelRadius = 512;
	const int kMinMobileHorizRadius = 8;
	const int kMaxMobileHorizRadius = 160;
	const int kMaxYardMapCells = 4096;

	struct SavedUnitLinks
	{
		UnitStruct* unit;
		UnitStruct* origCarrier;
		UnitStruct* origCarried;
		UnitStruct* origNextSibling;
		bool invalidateSpriteCache;
	};

	struct SavedBucketSlot
	{
		UnitStruct** slot;
		UnitStruct* origValue;
	};

	struct SavedBucketHeader
	{
		unsigned short* countSlot;
		unsigned short origCount;
		UnitStruct*** writePtrSlot;
		UnitStruct** origWritePtr;
	};

	struct FactoryCandidate
	{
		UnitStruct* unit;
		int bucket;
		int slotIndex;
		int posX;
		int posY;
		int posZ;
		int footMinX;
		int footMaxX;
		int footMinZ;
		int footMaxZ;
		int minX;
		int maxX;
		int maxY;
		int minZ;
		int maxZ;
		int radius;
		int existingChildCount;
		UnitStruct* tailChild;
	};

	struct MobileCandidate
	{
		UnitStruct* unit;
		int bucket;
		int slotIndex;
		int posX;
		int posY;
		int posZ;
		int minX;
		int maxX;
		int maxY;
		int minZ;
		int maxZ;
		int radius;
		int assignedFactory;
		bool submergedUnderSurfaceFactory;
	};

	struct StructureBox
	{
		const UnitStruct* unit;
		int bucket;
		int slotIndex;
		int minX;
		int maxX;
		int minZ;
		int maxZ;
	};

	struct AttachedExitChild
	{
		const UnitStruct* unit;
		const UnitStruct* parent;
		bool isSubmergedUnderSurfaceFactory;
	};

	struct DrawRowTableView
	{
		UnitStruct** buckets;
		UnitStruct*** writePtrs;
		unsigned short* counts;
		int capacity;
		int numRows;
	};

	inline bool IsFactoryOrOpenYardBuilding(const UnitStruct* u)
	{
		const UnitDefStruct* def = u->UnitType;
		if (!def)
		{
			return false;
		}
		if (def->canbuildCount > 0 || (def->UnitTypeMask_0 & kUnitTypeBuilderBit) != 0u || u->FirstTransportedUnit_p != nullptr)
		{
			return true;
		}
		if (!def->YardMap)
		{
			return false;
		}
		const int footX = (u->SizeFootX > 0) ? static_cast<int>(u->SizeFootX) : static_cast<int>(def->FootX);
		const int footZ = (u->SizeFootZ > 0) ? static_cast<int>(u->SizeFootZ) : static_cast<int>(def->FootY);
		const int cells = footX * footZ;
		if (cells <= 0 || cells > kMaxYardMapCells)
		{
			return false;
		}
		for (int i = 0; i < cells; ++i)
		{
			const unsigned char mask = static_cast<unsigned char>(def->YardMap[i]);
			if ((mask & kYardMapBlockedMask) != kYardMapBlockedMask)
			{
				return true;
			}
		}
		return false;
	}

	inline bool InspectExistingFactoryCargo(UnitStruct* f, int& outCount, UnitStruct*& outTail)
	{
		outCount = 0;
		outTail = nullptr;
		UnitStruct* cur = f->FirstTransportedUnit_p;
		UnitStruct* seen[kMaxFactoryChildren + 1];
		while (cur)
		{
			if (outCount >= kMaxFactoryChildren || cur == f || (cur->cIsCloaked & kUnitCloakedBit) != 0u)
			{
				return false;
			}
			for (int i = 0; i < outCount; ++i)
			{
				if (seen[i] == cur)
				{
					return false;
				}
			}
			seen[outCount++] = cur;
			outTail = cur;
			cur = cur->pNextUnitInSortBucket;
		}
		return true;
	}

	inline void ReadUnitDefBox(const UnitDefStruct* def, int& minX, int& maxX, int& maxY, int& minZ, int& maxZ, int& radius)
	{
		const short rawMinX = static_cast<short>(def->ModelBoundsFx[0] >> 16);
		const short rawMinY = static_cast<short>(def->ModelBoundsFx[1] >> 16);
		const short rawMinZ = static_cast<short>(def->ModelBoundsFx[2] >> 16);
		const short rawMaxX = static_cast<short>(def->ModelBoundsFx[3] >> 16);
		const short rawMaxY = static_cast<short>(def->ModelBoundsFx[4] >> 16);
		const short rawMaxZ = static_cast<short>(def->ModelBoundsFx[5] >> 16);

		minX = (rawMinX <= rawMaxX) ? rawMinX : rawMaxX;
		maxX = (rawMinX <= rawMaxX) ? rawMaxX : rawMinX;
		maxY = (rawMinY <= rawMaxY) ? rawMaxY : rawMinY;
		minZ = (rawMinZ <= rawMaxZ) ? rawMinZ : rawMaxZ;
		maxZ = (rawMinZ <= rawMaxZ) ? rawMaxZ : rawMinZ;

		const int extX = (std::abs(static_cast<int>(rawMinX)) > std::abs(static_cast<int>(rawMaxX)))
			? std::abs(static_cast<int>(rawMinX)) : std::abs(static_cast<int>(rawMaxX));
		const int extY = (std::abs(static_cast<int>(rawMinY)) > std::abs(static_cast<int>(rawMaxY)))
			? std::abs(static_cast<int>(rawMinY)) : std::abs(static_cast<int>(rawMaxY));
		const int extZ = (std::abs(static_cast<int>(rawMinZ)) > std::abs(static_cast<int>(rawMaxZ)))
			? std::abs(static_cast<int>(rawMinZ)) : std::abs(static_cast<int>(rawMaxZ));
		const int horiz = (extX > extZ) ? extX : extZ;
		radius = (horiz > (extY >> 1)) ? horiz : (extY >> 1);
		if (radius < kMinModelRadius)
		{
			radius = kMinModelRadius;
		}
		else if (radius > kMaxModelRadius)
		{
			radius = kMaxModelRadius;
		}
	}

	inline bool FitsCompositeAndHardwareBounds(
		const FactoryCandidate& f,
		const MobileCandidate& u,
		int maxCompWidth,
		int maxCompHeight)
	{
		const int dx = u.posX - f.posX;
		const int dy = u.posY - f.posY;
		const int dz = u.posZ - f.posZ;
		if (std::abs(dy) > kMaxVerticalDelta)
		{
			return false;
		}

		// Hardware renderer caps combined child-group radius at 900; keep integer margin at 820.
		if (f.radius > kMaxHardwareRadius || u.radius > kMaxHardwareRadius)
		{
			return false;
		}
		const long long maxDist = static_cast<long long>(kMaxHardwareRadius - u.radius);
		const long long distSq =
			static_cast<long long>(dx) * dx +
			static_cast<long long>(dy) * dy +
			static_cast<long long>(dz) * dz;
		if (distSq > maxDist * maxDist)
		{
			return false;
		}

		// Software renderer FUN_004589c0 expands the union sprite symmetrically around
		// the parent origin inside CompositeBuffer.
		const int screenX = std::abs(dx) + u.radius + 32;
		const int screenY = std::abs(dz - (dy >> 1)) + u.radius + 32;
		const int reqWidth = ((f.radius > screenX) ? f.radius : screenX) * 2;
		const int reqHeight = ((f.radius > screenY) ? f.radius : screenY) * 2;
		return reqWidth <= maxCompWidth - 16 && reqHeight <= maxCompHeight - 16;
	}

	inline bool IsSubmergedMobile(const MobileCandidate& mc, int seaLevel)
	{
		if (mc.posY >= seaLevel)
		{
			return false;
		}
		// Match TA's submerged model-top threshold (posY + modelTop <= seaLevel), and also
		// catch mostly-submerged hulls whose origin sits deeper than half their height below sea.
		return (mc.posY + mc.maxY <= seaLevel) || (mc.posY + (mc.maxY >> 1) < seaLevel);
	}

	inline bool IsSubmergedFactory(const FactoryCandidate& fc, int seaLevel)
	{
		return (fc.posY < seaLevel) && (fc.posY + fc.maxY <= seaLevel);
	}

	inline bool IsUnderwaterVisibleToViewer(const UnitStruct* u, char viewPlayerId)
	{
		return (static_cast<char>(u->cOwnerID) == viewPlayerId) ||
			((u->UnitSelected & kUnitStateSonarVisible) != 0u);
	}

	// FUN_00459200 runs one waterline tint/erase pass on CompositeBuffer using only the parent
	// factory's altitude, owner, and sonar bit, and FUN_004b90a0 depth-tests children with relH.
	// - Un-sonared submerged enemy units must never be attached to a surface or visible factory.
	// - Friendly / sonar-visible submerged units overlapping a floating shipyard (fc.posY <= seaLevel)
	//   are flagged so ChildCompositeDrawProc composites them with BLUE_TABLE tint and pad-clearing depth.
	// - Submerged units are never attached to dry-land factories above sea level.
	inline bool IsWaterlineCompatible(
		const FactoryCandidate& fc,
		const MobileCandidate& mc,
		int seaLevel,
		char viewPlayerId,
		bool& outSubmergedUnderSurfaceFactory)
	{
		outSubmergedUnderSurfaceFactory = false;
		const bool fcSubmerged = IsSubmergedFactory(fc, seaLevel);
		const bool mcSubmerged = IsSubmergedMobile(mc, seaLevel);
		if (fcSubmerged != mcSubmerged)
		{
			if (!fcSubmerged && mcSubmerged &&
				fc.posY <= seaLevel &&
				IsUnderwaterVisibleToViewer(mc.unit, viewPlayerId))
			{
				outSubmergedUnderSurfaceFactory = true;
				return true;
			}
			return false;
		}
		if (fcSubmerged && mc.posY < fc.posY - kMaxUnderwaterNegativeRelH)
		{
			return false;
		}
		if (fc.posY < seaLevel && mc.posY < seaLevel)
		{
			if (IsUnderwaterVisibleToViewer(fc.unit, viewPlayerId) !=
				IsUnderwaterVisibleToViewer(mc.unit, viewPlayerId))
			{
				return false;
			}
		}
		return true;
	}

	inline bool IsOrderStrictlyBetween(int aBucket, int aSlot, int bBucket, int bSlot, int midBucket, int midSlot)
	{
		if (aBucket < bBucket || (aBucket == bBucket && aSlot < bSlot))
		{
			const bool afterA = (midBucket > aBucket) || (midBucket == aBucket && midSlot > aSlot);
			const bool beforeB = (midBucket < bBucket) || (midBucket == bBucket && midSlot < bSlot);
			return afterA && beforeB;
		}
		if (aBucket > bBucket || (aBucket == bBucket && aSlot > bSlot))
		{
			const bool afterB = (midBucket > bBucket) || (midBucket == bBucket && midSlot > bSlot);
			const bool beforeA = (midBucket < aBucket) || (midBucket == aBucket && midSlot < aSlot);
			return afterB && beforeA;
		}
		return false;
	}

	inline bool HasInterveningStructure(
		const MobileCandidate& mc,
		const FactoryCandidate& fc,
		const std::vector<StructureBox>& structures)
	{
		for (size_t i = 0; i < structures.size(); ++i)
		{
			const StructureBox& s = structures[i];
			if (s.unit == fc.unit)
			{
				continue;
			}
			if (!IsOrderStrictlyBetween(mc.bucket, mc.slotIndex, fc.bucket, fc.slotIndex, s.bucket, s.slotIndex))
			{
				continue;
			}
			if (mc.minX < s.maxX && mc.maxX > s.minX && mc.minZ < s.maxZ && mc.maxZ > s.minZ)
			{
				return true;
			}
		}
		return false;
	}

	struct PassAState
	{
		bool inPassA = false;
		std::vector<FactoryCandidate> factories;
		std::vector<MobileCandidate> mobiles;
		std::vector<StructureBox> structures;
		std::vector<SavedUnitLinks> savedUnits;
		std::vector<SavedBucketSlot> savedSlots;
		std::vector<SavedBucketHeader> savedHeaders;
		std::vector<AttachedExitChild> attachedChildren;

		void SaveUnit(UnitStruct* u, bool invalidateCache)
		{
			for (size_t i = 0; i < savedUnits.size(); ++i)
			{
				if (savedUnits[i].unit == u)
				{
					if (invalidateCache)
					{
						savedUnits[i].invalidateSpriteCache = true;
					}
					return;
				}
			}

			SavedUnitLinks saved;
			saved.unit = u;
			saved.origCarrier = u->TransporterUnit_p;
			saved.origCarried = u->FirstTransportedUnit_p;
			saved.origNextSibling = u->pNextUnitInSortBucket;
			saved.invalidateSpriteCache = invalidateCache;
			savedUnits.push_back(saved);
		}

		void SaveSlot(UnitStruct** slot)
		{
			for (size_t i = 0; i < savedSlots.size(); ++i)
			{
				if (savedSlots[i].slot == slot)
				{
					return;
				}
			}

			SavedBucketSlot saved;
			saved.slot = slot;
			saved.origValue = *slot;
			savedSlots.push_back(saved);
		}

		void SaveHeader(unsigned short* countSlot, UnitStruct*** writePtrSlot)
		{
			for (size_t i = 0; i < savedHeaders.size(); ++i)
			{
				if (savedHeaders[i].countSlot == countSlot)
				{
					return;
				}
			}

			SavedBucketHeader saved;
			saved.countSlot = countSlot;
			saved.origCount = *countSlot;
			saved.writePtrSlot = writePtrSlot;
			saved.origWritePtr = writePtrSlot ? *writePtrSlot : nullptr;
			savedHeaders.push_back(saved);
		}

		const AttachedExitChild* FindAttachedExitChild(const UnitStruct* u) const
		{
			if (!inPassA || !u || attachedChildren.empty())
			{
				return nullptr;
			}
			for (size_t i = 0; i < attachedChildren.size(); ++i)
			{
				if (attachedChildren[i].unit == u)
				{
					return &attachedChildren[i];
				}
			}
			return nullptr;
		}

		bool HasTemporaryExitChildren(const UnitStruct* factoryUnit) const
		{
			if (!inPassA || !factoryUnit || attachedChildren.empty())
			{
				return false;
			}
			for (size_t i = 0; i < attachedChildren.size(); ++i)
			{
				if (attachedChildren[i].parent == factoryUnit)
				{
					return true;
				}
			}
			return false;
		}

		bool IsAttachedExitChild(const UnitStruct* u) const
		{
			return FindAttachedExitChild(u) != nullptr;
		}

		void Restore()
		{
			for (size_t i = savedSlots.size(); i > 0; --i)
			{
				const SavedBucketSlot& s = savedSlots[i - 1];
				if (s.slot)
				{
					*s.slot = s.origValue;
				}
			}
			savedSlots.clear();

			for (size_t i = savedHeaders.size(); i > 0; --i)
			{
				const SavedBucketHeader& h = savedHeaders[i - 1];
				if (h.countSlot)
				{
					*h.countSlot = h.origCount;
				}
				if (h.writePtrSlot)
				{
					*h.writePtrSlot = h.origWritePtr;
				}
			}
			savedHeaders.clear();

			for (size_t i = savedUnits.size(); i > 0; --i)
			{
				const SavedUnitLinks& s = savedUnits[i - 1];
				if (s.unit)
				{
					s.unit->TransporterUnit_p = s.origCarrier;
					s.unit->FirstTransportedUnit_p = s.origCarried;
					s.unit->pNextUnitInSortBucket = s.origNextSibling;
					if (s.invalidateSpriteCache && s.unit->Object3do)
					{
						s.unit->Object3do->TimeVisible = 0;
					}
				}
			}
			savedUnits.clear();
			attachedChildren.clear();
			inPassA = false;
		}

		void BeginPassA(
			const DrawRowTableView& grid,
			int startBucket,
			int rowCount,
			int maxCompWidth,
			int maxCompHeight,
			unsigned char seaLevel = 0,
			char viewPlayerId = 0)
		{
			Restore();
			inPassA = true;
			const int seaLevelInt = static_cast<int>(seaLevel);

			if (!grid.buckets || !grid.counts || grid.capacity <= 0 || grid.numRows <= 0)
			{
				return;
			}

			const int firstBucket = (startBucket > 0) ? startBucket : 0;
			const long long rawEnd = static_cast<long long>(startBucket) + static_cast<long long>(rowCount);
			const int endBucket = (rawEnd < static_cast<long long>(grid.numRows))
				? static_cast<int>(rawEnd)
				: grid.numRows;
			if (firstBucket >= endBucket)
			{
				return;
			}

			factories.clear();
			mobiles.clear();
			structures.clear();

			for (int b = firstBucket; b < endBucket; ++b)
			{
				const int count = static_cast<int>(grid.counts[b]);
				if (count <= 0)
				{
					continue;
				}
				const int cappedCount = (count <= grid.capacity) ? count : grid.capacity;
				UnitStruct** const rowUnits = grid.buckets + static_cast<size_t>(b) * grid.capacity;

				for (int s = 0; s < cappedCount; ++s)
				{
					UnitStruct* const u = rowUnits[s];
					if (!u)
					{
						continue;
					}
					const unsigned int state = u->UnitSelected;
					if ((state & kUnitStateMoveLayerMask) != kUnitStateMoveLayerGround ||
						(state & kUnitStateHidden) != 0u)
					{
						continue;
					}
					if (!u->UnkPTR2 || !u->Object3do || !u->UnitType)
					{
						continue;
					}
					if (u->TransporterUnit_p != nullptr || (u->cIsCloaked & kUnitCloakedBit) != 0u)
					{
						continue;
					}
					if ((u->UnitType->UnitTypeMask_0 & kUnitTypeDiggerBit) != 0u)
					{
						continue;
					}

					const int posX = static_cast<int>(static_cast<short>(u->XPos));
					const int posY = static_cast<int>(static_cast<short>(u->ZPos));
					const int posZ = static_cast<int>(static_cast<short>(u->YPos));
					const int footX = (u->SizeFootX > 0) ? static_cast<int>(u->SizeFootX) : static_cast<int>(u->UnitType->FootX);
					const int footZ = (u->SizeFootZ > 0) ? static_cast<int>(u->SizeFootZ) : static_cast<int>(u->UnitType->FootY);
					const int footMinX = static_cast<int>(u->XGridPos) * 16;
					const int footMaxX = (static_cast<int>(u->XGridPos) + footX) * 16;
					const int footMinZ = static_cast<int>(u->YGridPos) * 16;
					const int footMaxZ = (static_cast<int>(u->YGridPos) + footZ) * 16;

					int defMinX = 0, defMaxX = 0, defMaxY = 0, defMinZ = 0, defMaxZ = 0, radius = kMinModelRadius;
					ReadUnitDefBox(u->UnitType, defMinX, defMaxX, defMaxY, defMinZ, defMaxZ, radius);

					if ((state & kUnitStateStructure) != 0u)
					{
						StructureBox sb;
						sb.unit = u;
						sb.bucket = b;
						sb.slotIndex = s;
						sb.minX = (footMinX < posX + defMinX) ? footMinX : (posX + defMinX);
						sb.maxX = (footMaxX > posX + defMaxX) ? footMaxX : (posX + defMaxX);
						sb.minZ = (footMinZ < posZ + defMinZ) ? footMinZ : (posZ + defMinZ);
						sb.maxZ = (footMaxZ > posZ + defMaxZ) ? footMaxZ : (posZ + defMaxZ);
						structures.push_back(sb);

						if (u->Nanoframe != 0.0f)
						{
							continue;
						}
						if ((u->ZBufferFlag & kZBufferEnabledBit) == 0u)
						{
							continue;
						}
						if (!IsFactoryOrOpenYardBuilding(u))
						{
							continue;
						}
						int existingChildren = 0;
						UnitStruct* tailChild = nullptr;
						if (!InspectExistingFactoryCargo(u, existingChildren, tailChild))
						{
							continue;
						}

						FactoryCandidate fc;
						fc.unit = u;
						fc.bucket = b;
						fc.slotIndex = s;
						fc.posX = posX;
						fc.posY = posY;
						fc.posZ = posZ;
						fc.footMinX = footMinX;
						fc.footMaxX = footMaxX;
						fc.footMinZ = footMinZ;
						fc.footMaxZ = footMaxZ;
						fc.minX = (footMinX < posX + defMinX) ? footMinX : (posX + defMinX);
						fc.maxX = (footMaxX > posX + defMaxX) ? footMaxX : (posX + defMaxX);
						fc.maxY = defMaxY;
						fc.minZ = (footMinZ < posZ + defMinZ) ? footMinZ : (posZ + defMinZ);
						fc.maxZ = (footMaxZ > posZ + defMaxZ) ? footMaxZ : (posZ + defMaxZ);
						const int halfSpan = ((fc.maxX - fc.minX) > (fc.maxZ - fc.minZ))
							? ((fc.maxX - fc.minX) >> 1) : ((fc.maxZ - fc.minZ) >> 1);
						fc.radius = (radius > halfSpan) ? radius : halfSpan;
						fc.existingChildCount = existingChildren;
						fc.tailChild = tailChild;
						factories.push_back(fc);
					}
					else
					{
						if (u->FirstTransportedUnit_p != nullptr)
						{
							continue;
						}
						const int extX = (std::abs(defMinX) > std::abs(defMaxX)) ? std::abs(defMinX) : std::abs(defMaxX);
						const int extZ = (std::abs(defMinZ) > std::abs(defMaxZ)) ? std::abs(defMinZ) : std::abs(defMaxZ);
						int horizRad = (extX > extZ) ? extX : extZ;
						if (horizRad < kMinMobileHorizRadius)
						{
							horizRad = kMinMobileHorizRadius;
						}
						else if (horizRad > kMaxMobileHorizRadius)
						{
							horizRad = kMaxMobileHorizRadius;
						}

						MobileCandidate mc;
						mc.unit = u;
						mc.bucket = b;
						mc.slotIndex = s;
						mc.posX = posX;
						mc.posY = posY;
						mc.posZ = posZ;
						mc.minX = (footMinX < posX - horizRad) ? footMinX : (posX - horizRad);
						mc.maxX = (footMaxX > posX + horizRad) ? footMaxX : (posX + horizRad);
						mc.maxY = defMaxY;
						mc.minZ = (footMinZ < posZ - horizRad) ? footMinZ : (posZ - horizRad);
						mc.maxZ = (footMaxZ > posZ + horizRad) ? footMaxZ : (posZ + horizRad);
						mc.radius = radius;
						mc.assignedFactory = -1;
						mc.submergedUnderSurfaceFactory = false;
						mobiles.push_back(mc);
					}
				}
			}

			if (factories.empty() || mobiles.empty())
			{
				return;
			}

			// Pass 1: Direct overlap between mobile units and factories.
			int attachedTotal = 0;
			for (size_t m = 0; m < mobiles.size(); ++m)
			{
				MobileCandidate& mc = mobiles[m];
				int bestFactory = -1;
				bool bestSubmergedUnderSurface = false;
				bool bestCenterInside = false;
				int bestOverlapArea = 0;
				int bestBucket = -1;

				for (size_t f = 0; f < factories.size(); ++f)
				{
					const FactoryCandidate& fc = factories[f];
					if (fc.existingChildCount >= kMaxFactoryChildren)
					{
						continue;
					}
					const int overX = ((mc.maxX < fc.maxX) ? mc.maxX : fc.maxX) - ((mc.minX > fc.minX) ? mc.minX : fc.minX);
					const int overZ = ((mc.maxZ < fc.maxZ) ? mc.maxZ : fc.maxZ) - ((mc.minZ > fc.minZ) ? mc.minZ : fc.minZ);
					if (overX <= 0 || overZ <= 0)
					{
						continue;
					}
					bool submergedUnderSurface = false;
					if (!IsWaterlineCompatible(fc, mc, seaLevelInt, viewPlayerId, submergedUnderSurface))
					{
						continue;
					}
					if (!FitsCompositeAndHardwareBounds(fc, mc, maxCompWidth, maxCompHeight))
					{
						continue;
					}

					const bool centerInside =
						(mc.posX >= fc.footMinX && mc.posX <= fc.footMaxX &&
						 mc.posZ >= fc.footMinZ && mc.posZ <= fc.footMaxZ);
					if (!centerInside && HasInterveningStructure(mc, fc, structures))
					{
						continue;
					}
					const int area = overX * overZ;
					if (bestFactory < 0 ||
						(centerInside && !bestCenterInside) ||
						(centerInside == bestCenterInside && (area > bestOverlapArea || (area == bestOverlapArea && fc.bucket >= bestBucket))))
					{
						bestFactory = static_cast<int>(f);
						bestSubmergedUnderSurface = submergedUnderSurface;
						bestCenterInside = centerInside;
						bestOverlapArea = area;
						bestBucket = fc.bucket;
					}
				}

				if (bestFactory >= 0)
				{
					mc.assignedFactory = bestFactory;
					mc.submergedUnderSurfaceFactory = bestSubmergedUnderSurface;
					factories[bestFactory].existingChildCount++;
					attachedTotal++;
				}
			}

			if (attachedTotal == 0)
			{
				return;
			}

			// Pass 2: Transitive overlap with unattached mobile units in intermediate Z-rows
			// between an attached unit's original row and its factory's row.
			bool addedTransitive = true;
			while (addedTransitive)
			{
				addedTransitive = false;
				for (size_t m = 0; m < mobiles.size(); ++m)
				{
					MobileCandidate& mc = mobiles[m];
					if (mc.assignedFactory >= 0)
					{
						continue;
					}
					for (size_t otherIdx = 0; otherIdx < mobiles.size(); ++otherIdx)
					{
						const MobileCandidate& attached = mobiles[otherIdx];
						if (attached.assignedFactory < 0)
						{
							continue;
						}
						FactoryCandidate& fc = factories[attached.assignedFactory];
						if (fc.existingChildCount >= kMaxFactoryChildren)
						{
							continue;
						}
						const int minRow = (attached.bucket < fc.bucket) ? attached.bucket : fc.bucket;
						const int maxRow = (attached.bucket > fc.bucket) ? attached.bucket : fc.bucket;
						if (mc.bucket < minRow || mc.bucket > maxRow)
						{
							continue;
						}
						const int overX = ((mc.maxX < attached.maxX) ? mc.maxX : attached.maxX) - ((mc.minX > attached.minX) ? mc.minX : attached.minX);
						const int overZ = ((mc.maxZ < attached.maxZ) ? mc.maxZ : attached.maxZ) - ((mc.minZ > attached.minZ) ? mc.minZ : attached.minZ);
						if (overX <= 0 || overZ <= 0)
						{
							continue;
						}
						bool submergedUnderSurface = false;
						if (!IsWaterlineCompatible(fc, mc, seaLevelInt, viewPlayerId, submergedUnderSurface))
						{
							continue;
						}
						if (!FitsCompositeAndHardwareBounds(fc, mc, maxCompWidth, maxCompHeight))
						{
							continue;
						}
						if (HasInterveningStructure(mc, fc, structures))
						{
							continue;
						}

						mc.assignedFactory = attached.assignedFactory;
						mc.submergedUnderSurfaceFactory = submergedUnderSurface;
						fc.existingChildCount++;
						addedTransitive = true;
						break;
					}
				}
			}

			// Link attached mobile units into each factory's FirstTransportedUnit_p chain in North-to-South order.
			for (size_t m = 0; m < mobiles.size(); ++m)
			{
				const MobileCandidate& mc = mobiles[m];
				if (mc.assignedFactory < 0)
				{
					continue;
				}
				FactoryCandidate& fc = factories[mc.assignedFactory];
				SaveUnit(fc.unit, false);
				if (fc.tailChild)
				{
					SaveUnit(fc.tailChild, false);
				}
				// FUN_00459670 redraws attached children into BodyImage with mode -1 (baking
				// dont-cache limbs/turrets too). Always clear TimeVisible on restore so
				// standalone rendering rebuilds a cached-only image without stale double limbs.
				SaveUnit(mc.unit, true);

				mc.unit->TransporterUnit_p = fc.unit;
				mc.unit->pNextUnitInSortBucket = nullptr;
				if (fc.tailChild)
				{
					fc.tailChild->pNextUnitInSortBucket = mc.unit;
				}
				else
				{
					fc.unit->FirstTransportedUnit_p = mc.unit;
				}
				fc.tailChild = mc.unit;
				AttachedExitChild childInfo;
				childInfo.unit = mc.unit;
				childInfo.parent = fc.unit;
				childInfo.isSubmergedUnderSurfaceFactory = mc.submergedUnderSurfaceFactory;
				attachedChildren.push_back(childInfo);

				// Keep selected north-exiting units' selection boxes visible above the factory pad.
				if ((mc.unit->UnitSelected & UnitSelected_State) != 0u)
				{
					UnitStruct** const srcRow = grid.buckets + static_cast<size_t>(mc.bucket) * grid.capacity;
					UnitStruct** const dstRow = grid.buckets + static_cast<size_t>(fc.bucket) * grid.capacity;
					if (mc.bucket < fc.bucket)
					{
						const unsigned short srcCount = grid.counts[mc.bucket];
						const unsigned short dstCount = grid.counts[fc.bucket];
						if (static_cast<int>(srcCount) <= grid.capacity &&
							static_cast<int>(dstCount) < grid.capacity &&
							srcRow[mc.slotIndex] == mc.unit)
						{
							SaveSlot(&srcRow[mc.slotIndex]);
							srcRow[mc.slotIndex] = nullptr;

							SaveHeader(&grid.counts[fc.bucket], grid.writePtrs ? &grid.writePtrs[fc.bucket] : nullptr);
							SaveSlot(&dstRow[dstCount]);
							dstRow[dstCount] = mc.unit;
							grid.counts[fc.bucket] = static_cast<unsigned short>(dstCount + 1);
							if (grid.writePtrs)
							{
								grid.writePtrs[fc.bucket] = &dstRow[dstCount + 1];
							}
						}
					}
					else if (mc.bucket == fc.bucket && mc.slotIndex < fc.slotIndex)
					{
						if (dstRow[mc.slotIndex] == mc.unit && dstRow[fc.slotIndex] == fc.unit)
						{
							SaveSlot(&dstRow[mc.slotIndex]);
							SaveSlot(&dstRow[fc.slotIndex]);
							dstRow[mc.slotIndex] = fc.unit;
							dstRow[fc.slotIndex] = mc.unit;
							fc.slotIndex = mc.slotIndex;
						}
					}
				}
			}

			// Compact NULL gaps left in source buckets where selected units moved after their factory.
			if (!savedSlots.empty())
			{
				for (int b = firstBucket; b < endBucket; ++b)
				{
					const int count = static_cast<int>(grid.counts[b]);
					if (count <= 0 || count > grid.capacity)
					{
						continue;
					}
					const int cappedCount = count;
					UnitStruct** const rowUnits = grid.buckets + static_cast<size_t>(b) * grid.capacity;
					bool hasNull = false;
					for (int s = 0; s < cappedCount; ++s)
					{
						if (rowUnits[s] == nullptr)
						{
							hasNull = true;
							break;
						}
					}
					if (!hasNull)
					{
						continue;
					}
					SaveHeader(&grid.counts[b], grid.writePtrs ? &grid.writePtrs[b] : nullptr);
					int writeIdx = 0;
					for (int s = 0; s < cappedCount; ++s)
					{
						if (rowUnits[s] != nullptr)
						{
							if (writeIdx != s)
							{
								SaveSlot(&rowUnits[writeIdx]);
								rowUnits[writeIdx] = rowUnits[s];
							}
							++writeIdx;
						}
					}
					grid.counts[b] = static_cast<unsigned short>(writeIdx);
					if (grid.writePtrs)
					{
						grid.writePtrs[b] = &rowUnits[writeIdx];
					}
				}
			}
		}
	};

	inline bool ShouldCastAttachedExitShadow(
		const UnitStruct* childUnit,
		const UnitStruct* parentUnit,
		unsigned char gameOptionMask,
		unsigned char mapDebugMode,
		unsigned int fullScreenMask,
		const unsigned char* shadeTable)
	{
		if (!childUnit || !parentUnit || !childUnit->UnitType || !parentUnit->UnitType)
		{
			return false;
		}
		if ((childUnit->UnitSelected & kUnitStateStructure) != 0u)
		{
			return false;
		}
		// Units under construction (Nanoframe != 0.0f) must not cast shadows.
		if (childUnit->Nanoframe != 0.0f)
		{
			return false;
		}
		if ((childUnit->cIsCloaked & kUnitCloakedBit) != 0u)
		{
			return false;
		}
		if ((childUnit->UnitType->UnitTypeMask_0 & kUnitTypeSkipShadowMask) != 0u)
		{
			return false;
		}
		if ((gameOptionMask & kGameOptionUnitShadowsMask) != kGameOptionUnitShadowsMask || mapDebugMode != 0u)
		{
			return false;
		}
		if ((fullScreenMask & kFullScreenAlphaTableBit) == 0u || !shadeTable)
		{
			return false;
		}
		return true;
	}

	inline void DrawAttachedUnitShadowBeforeComposite(
		const UnitStruct* childUnit,
		const UnitStruct* parentUnit,
		const GAFFrame* uBitmap,
		GAFFrame* compBuf,
		int relScreenX,
		int relScreenY,
		int relH,
		OFFSCREEN* targetOffscreen,
		int fScreenY,
		short fRelX,
		unsigned char seaLevel,
		int groundAlt,
		unsigned char gameOptionMask,
		unsigned char mapDebugMode,
		unsigned int fullScreenMask,
		const unsigned char* shadeTable)
	{
		if (!uBitmap || !compBuf || !uBitmap->PtrFrameBits || !compBuf->PtrFrameBits)
		{
			return;
		}
		if (!ShouldCastAttachedExitShadow(childUnit, parentUnit, gameOptionMask, mapDebugMode, fullScreenMask, shadeTable))
		{
			return;
		}

		const int uW = static_cast<int>(uBitmap->Width);
		const int uH = static_cast<int>(uBitmap->Height);
		const int compW = static_cast<int>(compBuf->Width);
		const int compH = static_cast<int>(compBuf->Height);
		if (uW <= 0 || uH <= 0 || compW <= 0 || compH <= 0)
		{
			return;
		}

		const unsigned char* const uPixels = uBitmap->PtrFrameBits;
		const unsigned char* const uZBuf = uBitmap->pZBuffer;
		unsigned char* const compPixels = compBuf->PtrFrameBits;
		const unsigned char* const compZBuf = compBuf->pZBuffer;
		const unsigned char uTrans = uBitmap->Background;
		const unsigned char compTrans = compBuf->Background;

		const int uBias = ((childUnit->UnitType->UnitTypeMask_0 & kUnitTypeDiggerBit) != 0u) ? kHeightBiasDigger : kHeightBiasDefault;
		const int fBias = ((parentUnit->UnitType->UnitTypeMask_0 & kUnitTypeDiggerBit) != 0u) ? kHeightBiasDigger : kHeightBiasDefault;
		const int biasDelta = fBias - uBias;

		const int uAlt = static_cast<int>(static_cast<short>(childUnit->ZPos));
		const int waterDepth = static_cast<int>(seaLevel) - uAlt;
		const int waterZCutoff = (waterDepth > 0) ? (waterDepth + uBias) : -1;

		// Match FUN_00459200's ground-projected shadow vertical offset: (uAlt >> 1) - (groundAlt >> 1).
		int shadowDeltaY = 0;
		if (groundAlt >= 0)
		{
			shadowDeltaY = (uAlt >> 1) - (groundAlt >> 1);
			if (shadowDeltaY < 0)
			{
				shadowDeltaY = 0;
			}
			else if (shadowDeltaY > kMaxShadowDeltaY)
			{
				shadowDeltaY = kMaxShadowDeltaY;
			}
		}

		const int compStartX =
			static_cast<int>(static_cast<short>(compBuf->xPosition)) -
			static_cast<int>(static_cast<short>(uBitmap->xPosition)) +
			relScreenX;
		const int compStartY =
			static_cast<int>(static_cast<short>(compBuf->yPosition)) -
			static_cast<int>(static_cast<short>(uBitmap->yPosition)) +
			relScreenY;

		const int screenOriginX =
			static_cast<int>(fRelX) + 0x80 - static_cast<int>(static_cast<short>(compBuf->xPosition));
		const int screenOriginY =
			fScreenY - static_cast<int>(static_cast<short>(compBuf->yPosition));

		unsigned char* const dstSurface = (targetOffscreen && targetOffscreen->lpSurface && targetOffscreen->lPitch > 0)
			? reinterpret_cast<unsigned char*>(targetOffscreen->lpSurface)
			: nullptr;
		const int dstPitch = targetOffscreen ? targetOffscreen->lPitch : 0;
		const int clipLeft = targetOffscreen ? static_cast<int>(targetOffscreen->ScreenRect.left) : 0;
		const int clipTop = targetOffscreen ? static_cast<int>(targetOffscreen->ScreenRect.top) : 0;
		const int clipRight = targetOffscreen ? static_cast<int>(targetOffscreen->ScreenRect.right) : -1;
		const int clipBottom = targetOffscreen ? static_cast<int>(targetOffscreen->ScreenRect.bottom) : -1;
		const int surfW = targetOffscreen ? targetOffscreen->Width : 0;
		const int surfH = targetOffscreen ? targetOffscreen->Height : 0;

		for (int uy = 0; uy < uH; ++uy)
		{
			const int uRowOff = uy * uW;
			const int sy = compStartY + uy + shadowDeltaY;
			const bool syInComp = (sy >= 0 && sy < compH);
			const int compRowOff = syInComp ? (sy * compW) : 0;
			const int dstY = screenOriginY + sy;
			const bool dstYInScreen =
				dstSurface != nullptr &&
				dstY >= clipTop && dstY <= clipBottom &&
				dstY >= 0 && dstY < surfH;
			const int selfUy = uy + shadowDeltaY;
			const bool selfUyInUnit = (selfUy >= 0 && selfUy < uH);
			const int selfRowOff = selfUyInUnit ? (selfUy * uW) : 0;

			for (int ux = 0; ux < uW; ++ux)
			{
				const int uIdx = uRowOff + ux;
				if (uPixels[uIdx] == uTrans)
				{
					continue;
				}
				if (waterZCutoff >= 0 && uZBuf && static_cast<int>(uZBuf[uIdx]) <= waterZCutoff)
				{
					continue;
				}
				if (selfUyInUnit && ux + kShadowOffsetX < uW && uPixels[selfRowOff + ux + kShadowOffsetX] != uTrans)
				{
					continue;
				}

				const int sx = compStartX + ux + kShadowOffsetX;
				if (syInComp && sx >= 0 && sx < compW)
				{
					const int cIdx = compRowOff + sx;
					const unsigned char cPix = compPixels[cIdx];
					if (cPix != compTrans)
					{
						if (compZBuf && uZBuf)
						{
							const int fZ = static_cast<int>(compZBuf[cIdx]);
							const int uZ = static_cast<int>(uZBuf[uIdx]) + relH + biasDelta;
							if (fZ <= uZ + kShadowPadHeightMargin)
							{
								compPixels[cIdx] = shadeTable[cPix];
							}
						}
						continue;
					}
				}

				if (dstYInScreen)
				{
					const int dstX = screenOriginX + sx;
					if (dstX >= clipLeft && dstX <= clipRight && dstX >= 0 && dstX < surfW)
					{
						unsigned char& dstPix = dstSurface[dstY * dstPitch + dstX];
						dstPix = shadeTable[dstPix];
					}
				}
			}
		}
	}

	inline bool CompositeSubmergedChildIntoParent(
		const UnitStruct* childUnit,
		const UnitStruct* parentUnit,
		const GAFFrame* uBitmap,
		GAFFrame* compBuf,
		int relScreenX,
		int relScreenY,
		int relH,
		unsigned char seaLevel,
		const unsigned char* blueTable)
	{
		if (!childUnit || !parentUnit || !childUnit->UnitType || !parentUnit->UnitType)
		{
			return false;
		}
		if (!uBitmap || !compBuf || !uBitmap->PtrFrameBits || !uBitmap->pZBuffer ||
			!compBuf->PtrFrameBits || !compBuf->pZBuffer)
		{
			return false;
		}

		const int uW = static_cast<int>(uBitmap->Width);
		const int uH = static_cast<int>(uBitmap->Height);
		const int compW = static_cast<int>(compBuf->Width);
		const int compH = static_cast<int>(compBuf->Height);
		if (uW <= 0 || uH <= 0 || compW <= 0 || compH <= 0)
		{
			return false;
		}

		const unsigned char* const uPixels = uBitmap->PtrFrameBits;
		const unsigned char* const uZBuf = uBitmap->pZBuffer;
		unsigned char* const compPixels = compBuf->PtrFrameBits;
		unsigned char* const compZBuf = compBuf->pZBuffer;
		const unsigned char uTrans = uBitmap->Background;

		int minSubZ = 256;
		const int totalPixels = uW * uH;
		for (int i = 0; i < totalPixels; ++i)
		{
			if (uPixels[i] != uTrans)
			{
				const int z = static_cast<int>(uZBuf[i]);
				if (z < minSubZ)
				{
					minSubZ = z;
				}
			}
		}
		if (minSubZ > 255)
		{
			return true;
		}

		const int uBias = ((childUnit->UnitType->UnitTypeMask_0 & kUnitTypeDiggerBit) != 0u) ? kHeightBiasDigger : kHeightBiasDefault;
		const int fBias = ((parentUnit->UnitType->UnitTypeMask_0 & kUnitTypeDiggerBit) != 0u) ? kHeightBiasDigger : kHeightBiasDefault;
		const int sea = static_cast<int>(seaLevel);
		const int uAlt = static_cast<int>(static_cast<short>(childUnit->ZPos));
		const int fAlt = static_cast<int>(static_cast<short>(parentUnit->ZPos));

		// Shift the submerged unit's depth keys so its hull clears the shipyard's surface/inner pad
		// (and sits above parentWaterThreshold = (sea - fAlt) + fBias so FUN_00459200's parent
		// waterline pass will neither double-tint nor erase it), while keeping tall walls, cranes,
		// gantries, and nano turrets in front of the submarine.
		const int targetBaseZ = (sea - fAlt) + fBias + kSubmergedPadClearMargin;
		int depthRelH = targetBaseZ - minSubZ;
		if (depthRelH <= relH)
		{
			depthRelH = relH + 1;
		}

		const int childWaterDepth = sea - uAlt;
		const int childWaterZCutoff = (childWaterDepth > 0) ? (childWaterDepth + uBias) : -1;

		const int compStartX =
			static_cast<int>(static_cast<short>(compBuf->xPosition)) -
			static_cast<int>(static_cast<short>(uBitmap->xPosition)) +
			relScreenX;
		const int compStartY =
			static_cast<int>(static_cast<short>(compBuf->yPosition)) -
			static_cast<int>(static_cast<short>(uBitmap->yPosition)) +
			relScreenY;

		for (int uy = 0; uy < uH; ++uy)
		{
			const int sy = compStartY + uy;
			if (sy < 0 || sy >= compH)
			{
				continue;
			}
			const int uRowOff = uy * uW;
			const int compRowOff = sy * compW;
			for (int ux = 0; ux < uW; ++ux)
			{
				const int sx = compStartX + ux;
				if (sx < 0 || sx >= compW)
				{
					continue;
				}
				const int uIdx = uRowOff + ux;
				const unsigned char uPix = uPixels[uIdx];
				if (uPix == uTrans)
				{
					continue;
				}
				const int uZ = static_cast<int>(uZBuf[uIdx]);
				int shiftedZ = uZ + depthRelH;
				if (shiftedZ < 1)
				{
					shiftedZ = 1;
				}
				else if (shiftedZ > 255)
				{
					shiftedZ = 255;
				}

				const int cIdx = compRowOff + sx;
				if (static_cast<int>(compZBuf[cIdx]) <= shiftedZ)
				{
					const bool tintBlue = (blueTable != nullptr) && (childWaterZCutoff >= 0) && (uZ <= childWaterZCutoff);
					compPixels[cIdx] = tintBlue ? blueTable[uPix] : uPix;
					compZBuf[cIdx] = static_cast<unsigned char>(shiftedZ);
				}
			}
		}
		return true;
	}

	// Composite a partly submerged exit child (uAlt < seaLevel) into a factory at or above
	// sea level (fAlt >= seaLevel), where FUN_00459200 skips its parent waterline pass.
	// Applies the child's own underwater BLUE_TABLE tint (friendly / sonar-visible) or
	// erase (enemy without sonar), matching standalone software and hardware rendering.
	inline bool CompositePartlySubmergedChildIntoParent(
		const UnitStruct* childUnit,
		const UnitStruct* parentUnit,
		const GAFFrame* uBitmap,
		GAFFrame* compBuf,
		int relScreenX,
		int relScreenY,
		int relH,
		unsigned char seaLevel,
		char viewPlayerId,
		const unsigned char* blueTable)
	{
		if (!childUnit || !parentUnit || !childUnit->UnitType || !parentUnit->UnitType)
		{
			return false;
		}
		if (!uBitmap || !compBuf || !uBitmap->PtrFrameBits || !uBitmap->pZBuffer ||
			!compBuf->PtrFrameBits || !compBuf->pZBuffer)
		{
			return false;
		}

		const int uW = static_cast<int>(uBitmap->Width);
		const int uH = static_cast<int>(uBitmap->Height);
		const int compW = static_cast<int>(compBuf->Width);
		const int compH = static_cast<int>(compBuf->Height);
		if (uW <= 0 || uH <= 0 || compW <= 0 || compH <= 0)
		{
			return false;
		}

		const int uBias = ((childUnit->UnitType->UnitTypeMask_0 & kUnitTypeDiggerBit) != 0u) ? kHeightBiasDigger : kHeightBiasDefault;
		const int sea = static_cast<int>(seaLevel);
		const int uAlt = static_cast<int>(static_cast<short>(childUnit->ZPos));
		const int childWaterDepth = sea - uAlt;
		const int childWaterZCutoff = (childWaterDepth > 0) ? (childWaterDepth + uBias) : -1;
		const bool underwaterVisible = IsUnderwaterVisibleToViewer(childUnit, viewPlayerId);

		const unsigned char* const uPixels = uBitmap->PtrFrameBits;
		const unsigned char* const uZBuf = uBitmap->pZBuffer;
		unsigned char* const compPixels = compBuf->PtrFrameBits;
		unsigned char* const compZBuf = compBuf->pZBuffer;
		const unsigned char uTrans = uBitmap->Background;

		const int compStartX =
			static_cast<int>(static_cast<short>(compBuf->xPosition)) -
			static_cast<int>(static_cast<short>(uBitmap->xPosition)) +
			relScreenX;
		const int compStartY =
			static_cast<int>(static_cast<short>(compBuf->yPosition)) -
			static_cast<int>(static_cast<short>(uBitmap->yPosition)) +
			relScreenY;

		for (int uy = 0; uy < uH; ++uy)
		{
			const int sy = compStartY + uy;
			if (sy < 0 || sy >= compH)
			{
				continue;
			}
			const int uRowOff = uy * uW;
			const int compRowOff = sy * compW;
			for (int ux = 0; ux < uW; ++ux)
			{
				const int sx = compStartX + ux;
				if (sx < 0 || sx >= compW)
				{
					continue;
				}
				const int uIdx = uRowOff + ux;
				const unsigned char uPix = uPixels[uIdx];
				if (uPix == uTrans)
				{
					continue;
				}
				const int uZ = static_cast<int>(uZBuf[uIdx]);
				const bool underWater = (childWaterZCutoff >= 0) && (uZ <= childWaterZCutoff);
				if (underWater && !underwaterVisible)
				{
					continue;
				}
				const int mergedZ = uZ + relH;
				const int cIdx = compRowOff + sx;
				if (static_cast<int>(compZBuf[cIdx]) <= mergedZ)
				{
					const unsigned char clampedZ = (mergedZ < 0)
						? 0u
						: ((mergedZ > 255) ? 255u : static_cast<unsigned char>(mergedZ));
					compPixels[cIdx] = (underWater && blueTable != nullptr) ? blueTable[uPix] : uPix;
					compZBuf[cIdx] = clampedZ;
				}
			}
		}
		return true;
	}
}
