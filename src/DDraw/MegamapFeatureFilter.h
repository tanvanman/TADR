#pragma once

#include <cstddef>
#include <cstdint>

namespace MegamapFeatureFilter
{
	// FeatureMasks bits (verified against TotalA.exe LoadFeature 0x4224B0 and tamem.h).
	static constexpr std::uint16_t kMaskGeothermal     = 0x0020;
	static constexpr std::uint16_t kMaskReclaimable    = 0x0080;
	static constexpr std::uint16_t kMaskIndestructible = 0x0200;

	// FeatureStruct::FeatureDefIndex sentinels: 0xFFFF none, 0xFFFE footprint fringe,
	// 0xFFFD border mask, 0xFFFC void (engine treats >= 0xFFFB as no feature).
	static constexpr std::uint16_t kFeatureSentinelFloor = 0xFFFB;

	// FeatureStruct::field_0c bits 3..6 store the placer/owner nibble:
	// - LoadMap (0x483610) and OTA schema (0x423160) stamp 10 (neutral), except
	//   ProTA's patch loader / DrawPlayer11DT (TntGuard.cpp, TABugFix.cpp) patches
	//   LoadMap to stamp 11 on TNT map features so they draw regardless of LOS.
	// - Unit death (0x486360) stamps unit->cOwnerID (0..9).
	// - Saved-game load initially stamps 10 in 0x424C00, then 0x484E80 restores
	//   the saved owner bits so a reloaded corpse carries 0..9 again.
	// Reject only owner < 10 (do not tighten to owner == 10, which would drop
	// ProTA's owner-11 TNT map features).
	static constexpr unsigned int kPlayerSlotCount = 10;

	// Fixed-width engine buffers in FeatureDefStruct / MapFeatureStruct.
	static constexpr std::size_t kFeatureNameCap = 0x80;
	static constexpr std::size_t kFeatureDescCap = 20;

	struct FeatureDefInfo
	{
		const char*  name;
		const char*  description;
		std::int16_t footprintX;
		std::int16_t footprintZ;
		float        metal;
		std::uint16_t featureMask;
	};

	inline unsigned char AsciiUpper(unsigned char c)
	{
		return (c >= 'a' && c <= 'z') ? static_cast<unsigned char>(c - 32) : c;
	}

	// Bounded case-insensitive equality for fixed-width engine strings.
	inline bool AsciiEqIN(const char* a, std::size_t maxA, const char* b, std::size_t maxB)
	{
		if (!a || !b) return false;
		std::size_t i = 0;
		for (; i < maxA && i < maxB; ++i)
		{
			const unsigned char ca = static_cast<unsigned char>(a[i]);
			const unsigned char cb = static_cast<unsigned char>(b[i]);
			if (ca == '\0' && cb == '\0') return true;
			if (ca == '\0' || cb == '\0') return false;
			if (AsciiUpper(ca) != AsciiUpper(cb)) return false;
		}
		const bool endA = (i == maxA) || (a[i] == '\0');
		const bool endB = (i == maxB) || (b[i] == '\0');
		return endA && endB;
	}

	inline bool AsciiEqILiteral(const char* a, std::size_t maxA, const char* literal)
	{
		if (!a || !literal) return false;
		std::size_t i = 0;
		for (; i < maxA && literal[i] != '\0'; ++i)
		{
			const unsigned char ca = static_cast<unsigned char>(a[i]);
			if (ca == '\0') return false;
			if (AsciiUpper(ca) != AsciiUpper(static_cast<unsigned char>(literal[i]))) return false;
		}
		if (literal[i] != '\0') return false;
		return (i == maxA) || (a[i] == '\0');
	}

	inline bool AsciiStartsWithILiteral(const char* s, std::size_t maxS, const char* prefix)
	{
		if (!s || !prefix) return false;
		std::size_t i = 0;
		for (; prefix[i] != '\0'; ++i)
		{
			if (i >= maxS) return false;
			const unsigned char cs = static_cast<unsigned char>(s[i]);
			if (cs == '\0') return false;
			if (AsciiUpper(cs) != AsciiUpper(static_cast<unsigned char>(prefix[i]))) return false;
		}
		return true;
	}

	// Defense-in-depth classification for battle smudges / explosion scars that
	// carry indestructible=1 and reclaimable=0 (e.g. 0x0 hover/amphib/krog
	// *_smudge corpse intermediates, crawling-bomb craters with description
	// "Damaged Terrain", or modded indestructible smudge01..04).
	inline bool IsBattleSmudgeOrScarDef(const FeatureDefInfo& def)
	{
		// Never discard metal deposits (surface or underwater) or geothermal vents.
		if (def.metal > 0.0f) return false;
		if ((def.featureMask & kMaskGeothermal) != 0) return false;

		if (def.footprintX <= 0 || def.footprintZ <= 0) return true;
		if (AsciiEqILiteral(def.description, kFeatureDescCap, "Damaged Terrain")) return true;
		if (AsciiStartsWithILiteral(def.name, kFeatureNameCap, "smudge")) return true;

		return false;
	}

	// Returns true when defIndex belongs to the map's initial feature set:
	//   - [0, tntFeatureDefCount) are the TNT file's feature defs (0x421F20),
	//   - extra schema-placed map features live in GameingState::mapFeatures (0x423160).
	// Unit corpses (0x42BF40) and featuredead/featurereclamate/featureburnt successors
	// (0x422EA0) are appended afterward, so runtime-only smudges, craters, and
	// destroyed-prop remnants do not pass this check.
	// When tntFeatureDefCount < 0 (TNT count unavailable), skip this gate.
	inline bool IsMapInitialFeatureDef(
		int defIndex,
		const char* defName,
		int tntFeatureDefCount,
		const char* const* otaFeatureNames,
		int otaFeatureCount)
	{
		if (tntFeatureDefCount < 0) return true;
		if (defIndex >= 0 && defIndex < tntFeatureDefCount) return true;
		if (defName && defName[0] != '\0' && otaFeatureNames && otaFeatureCount > 0)
		{
			for (int i = 0; i < otaFeatureCount; ++i)
			{
				const char* otaName = otaFeatureNames[i];
				if (otaName && otaName[0] != '\0' &&
					AsciiEqIN(defName, kFeatureNameCap, otaName, kFeatureNameCap))
				{
					return true;
				}
			}
		}
		return false;
	}

	inline bool IsPlayerOwnedFeatureCell(std::uint8_t field0c)
	{
		const unsigned int owner = (static_cast<unsigned int>(field0c) >> 3) & 0x0Fu;
		return owner < kPlayerSlotCount;
	}

	inline bool ShouldBakeFeatureDef(
		int defIndex,
		const FeatureDefInfo& def,
		int tntFeatureDefCount,
		const char* const* otaFeatureNames,
		int otaFeatureCount)
	{
		const bool indestructible = (def.featureMask & kMaskIndestructible) != 0;
		const bool reclaimable = (def.featureMask & kMaskReclaimable) != 0;
		if (!(indestructible && !reclaimable)) return false;

		if (!IsMapInitialFeatureDef(defIndex, def.name, tntFeatureDefCount,
			otaFeatureNames, otaFeatureCount))
		{
			return false;
		}

		if (IsBattleSmudgeOrScarDef(def))
		{
			return false;
		}

		return true;
	}

	inline bool ShouldBakeFeatureCell(
		std::uint16_t defIndex,
		std::uint8_t field0c,
		int numFeatureDefs,
		const std::uint8_t* defEligible)
	{
		if (defIndex >= kFeatureSentinelFloor) return false;
		if (static_cast<int>(defIndex) >= numFeatureDefs) return false;
		if (!defEligible || defEligible[defIndex] == 0) return false;
		if (IsPlayerOwnedFeatureCell(field0c)) return false;
		return true;
	}
}
