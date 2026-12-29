// Offline unit test for MegamapFeatureFilter.h: verifies that static map-initial
// indestructible features (metal patches, geothermals, spires, walls/ruins/props)
// are baked into the megamap terrain image while runtime battle smudges, explosion
// craters, and destroyed-prop remnants are excluded.
//
//   g++ -std=c++17 -O1 -g -fsanitize=address,undefined megamap_feature_filter_test.cpp -o t && ./t
//   cl /std:c++17 /EHsc /O2 megamap_feature_filter_test.cpp

#include "../MegamapFeatureFilter.h"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace MegamapFeatureFilter;

static int g_failures = 0;
#define CHECK(cond, ...) \
	do { \
		if (!(cond)) { \
			++g_failures; \
			std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
			std::printf(__VA_ARGS__); \
			std::puts(""); \
		} \
	} while (0)

static constexpr std::uint8_t kNeutralCellFlags  = static_cast<std::uint8_t>(10u << 3); // 0x50
static constexpr std::uint8_t kPlayer11CellFlags = static_cast<std::uint8_t>(11u << 3); // 0x58 (ProTA DrawPlayer11DT TNT feature)
static constexpr std::uint8_t kPlayer0CellFlags  = static_cast<std::uint8_t>(0u << 3);
static constexpr std::uint8_t kPlayer9CellFlags  = static_cast<std::uint8_t>(9u << 3);

static FeatureDefInfo MakeDef(
	const char* name,
	const char* desc,
	std::int16_t fx,
	std::int16_t fz,
	float metal,
	std::uint16_t mask)
{
	FeatureDefInfo d;
	d.name = name;
	d.description = desc;
	d.footprintX = fx;
	d.footprintZ = fz;
	d.metal = metal;
	d.featureMask = mask;
	return d;
}

static void TestLegitimateMapFeaturesKept()
{
	const std::uint16_t kInd = kMaskIndestructible;
	const std::uint16_t kGeo = kMaskIndestructible | kMaskGeothermal;
	const std::uint16_t kBlk = kMaskIndestructible | 0x0040; // blocking
	const std::uint16_t kNdi = kMaskIndestructible | 0x0400; // nodisplayinfo

	// TNT feature table: indices 0..7
	const int tntCount = 8;
	const char* otaNames[] = { "OtaMetalPatch", "OtaGeoVent" };

	const FeatureDefInfo defs[] = {
		MakeDef("RockMetal1",    "Metal",        3, 3, 127.0f, kInd),        // 0: surface metal patch
		MakeDef("AcidAquaOre2",  "Metal",        3, 3, 127.0f, kInd),        // 1: underwater metal patch
		MakeDef("inviso_metal1", "Metal",        6, 6, 150.0f, kNdi),        // 2: nodisplayinfo metal patch
		MakeDef("Geothermal",    "Thermal Vent", 1, 1,   0.0f, kGeo),        // 3: geothermal vent
		MakeDef("LavaSpire01",   "Spire",        2, 2,   0.0f, kBlk),        // 4: spire
		MakeDef("DryRuin06",     "Ruins",        3, 3,   0.0f, kBlk),        // 5: indestructible wall/ruin
		MakeDef("MoonCrater01",  "Crater",      12,10,   0.0f, kBlk | 0x400),// 6: map crater
		MakeDef("anemone01",     "Anemone",      2, 2,   0.0f, kNdi),        // 7: non-blocking map prop
		MakeDef("OtaMetalPatch", "Metal",        3, 3, 200.0f, kInd),        // 8: OTA schema metal patch
		MakeDef("OtaGeoVent",    "Thermal Vent", 1, 1,   0.0f, kGeo),        // 9: OTA schema geo vent
	};

	for (int i = 0; i < 10; ++i)
	{
		CHECK(ShouldBakeFeatureDef(i, defs[i], tntCount, otaNames, 2),
			"legitimate map feature %s (idx %d) should be baked", defs[i].name, i);
	}

	// Case-insensitive OTA schema match
	const FeatureDefInfo otaCase = MakeDef("otametalpatch", "Metal", 3, 3, 100.0f, kInd);
	CHECK(ShouldBakeFeatureDef(10, otaCase, tntCount, otaNames, 2),
		"OTA schema match should be case-insensitive");
}

static void TestReclaimableAndDestructibleRejected()
{
	const int tntCount = 4;
	const FeatureDefInfo tree = MakeDef("Tree1", "Tree", 1, 1, 0.0f, kMaskReclaimable | 0x0040);
	const FeatureDefInfo rock = MakeDef("Rock1a", "Rock", 2, 2, 100.0f, kMaskReclaimable | 0x0040);
	const FeatureDefInfo indRecl = MakeDef("WeirdRecl", "Rock", 2, 2, 50.0f, kMaskIndestructible | kMaskReclaimable);
	const FeatureDefInfo stockSmudge = MakeDef("Smudge01", "Damaged Terrain", 1, 1, 0.0f, 0);

	CHECK(!ShouldBakeFeatureDef(0, tree, tntCount, nullptr, 0), "tree should be skipped");
	CHECK(!ShouldBakeFeatureDef(1, rock, tntCount, nullptr, 0), "reclaimable rock should be skipped");
	CHECK(!ShouldBakeFeatureDef(2, indRecl, tntCount, nullptr, 0), "indestructible+reclaimable should be skipped");
	CHECK(!ShouldBakeFeatureDef(3, stockSmudge, tntCount, nullptr, 0), "destructible stock smudge should be skipped");
}

static void TestBattleSmudgesAndRuntimeRemnantsRejected()
{
	const std::uint16_t kInd = kMaskIndestructible;
	const std::uint16_t kBlk = kMaskIndestructible | 0x0040;
	const int tntCount = 10;

	// Post-TNT runtime-loaded battle smudges, craters, and destroyed-prop remnants
	const FeatureDefInfo runtimeDefs[] = {
		MakeDef("armah_smudge",    "Damaged Terrain", 0,  0, 0.0f, kInd), // hover/amphib corpse-chain smudge (0x0)
		MakeDef("corkrog_smudge",  "Damaged Terrain", 0,  0, 0.0f, kInd), // krogoth smudge (0x0)
		MakeDef("armvader_dead",   "Damaged Terrain", 2,  2, 0.0f, kBlk), // crawling-bomb crater (blocking=1)
		MakeDef("Smudge01",        "Damaged Terrain", 1,  1, 0.0f, kInd), // modded indestructible smudge01
		MakeDef("Smudge04",        "Damaged Terrain", 1,  1, 0.0f, kInd), // modded indestructible smudge04
		MakeDef("EGShroom1smudge", "Damaged Terrain", 2,  2, 0.0f, kInd), // destroyed-shroom smudge
		MakeDef("ZhonPlant10a",    "Dead Groundcover",1,  1, 0.0f, kInd), // destroyed-plant remnant
		MakeDef("AraFence01a",     "Ruined Fence",    1,  1, 0.0f, kInd), // destroyed-fence remnant
		MakeDef("CreBuild01b",     "Destroyed Palace",19,13, 0.0f, kBlk), // destroyed-building ruin
	};

	for (int i = 0; i < static_cast<int>(sizeof(runtimeDefs) / sizeof(runtimeDefs[0])); ++i)
	{
		CHECK(!ShouldBakeFeatureDef(tntCount + i, runtimeDefs[i], tntCount, nullptr, 0),
			"runtime battle remnant %s should be rejected by map-initial gate", runtimeDefs[i].name);
	}

	// Defense-in-depth: even if a map itself references a smudge def in TNT
	// (defIndex < tntCount) or tntCount is unavailable (-1), smudge defs are still rejected.
	const FeatureDefInfo inTntSmudges[] = {
		MakeDef("armah_smudge",  "Damaged Terrain", 0, 0, 0.0f, kInd),
		MakeDef("armvader_dead", "Damaged Terrain", 2, 2, 0.0f, kBlk),
		MakeDef("Smudge01",      "Damaged Terrain", 1, 1, 0.0f, kInd),
		MakeDef("smudge02_01",   "Charred Land",    1, 1, 0.0f, kInd),
		MakeDef("custom_zero",   "Stub",            0, 0, 0.0f, kInd),
	};
	for (int i = 0; i < static_cast<int>(sizeof(inTntSmudges) / sizeof(inTntSmudges[0])); ++i)
	{
		CHECK(!ShouldBakeFeatureDef(i, inTntSmudges[i], tntCount, nullptr, 0),
			"smudge def %s should be rejected even when index < tntCount", inTntSmudges[i].name);
		CHECK(!ShouldBakeFeatureDef(i, inTntSmudges[i], -1, nullptr, 0),
			"smudge def %s should be rejected even when tntCount == -1", inTntSmudges[i].name);
	}

	// Never drop a metal patch or geothermal even if its description/name looks unusual.
	const FeatureDefInfo weirdMetal = MakeDef("smudge_metal", "Damaged Terrain", 0, 0, 86.0f, kInd);
	const FeatureDefInfo weirdGeo   = MakeDef("Steam crater open", "Damaged Terrain", 1, 1, 0.0f, kInd | kMaskGeothermal);
	CHECK(ShouldBakeFeatureDef(0, weirdMetal, tntCount, nullptr, 0), "metal deposit must never be filtered out");
	CHECK(ShouldBakeFeatureDef(1, weirdGeo, tntCount, nullptr, 0), "geothermal vent must never be filtered out");
}

static void TestCellOwnerAndSentinels()
{
	std::vector<std::uint8_t> eligible = { 1, 0, 1 };

	// Neutral map-initial feature (owner 10 in field_0c bits 3..6), and ProTA's
	// DrawPlayer11DT TNT feature (owner 11), with or without other flag bits set.
	CHECK(ShouldBakeFeatureCell(0, kNeutralCellFlags, 3, eligible.data()), "neutral cell should bake");
	CHECK(ShouldBakeFeatureCell(0, static_cast<std::uint8_t>(kNeutralCellFlags | 0x07u | 0x80u), 3, eligible.data()),
		"neutral cell with draw/yard/record/high bits should still bake");
	CHECK(ShouldBakeFeatureCell(0, kPlayer11CellFlags, 3, eligible.data()), "owner-11 (ProTA TNT) cell should bake");
	CHECK(ShouldBakeFeatureCell(0, static_cast<std::uint8_t>(kPlayer11CellFlags | 0x07u | 0x80u), 3, eligible.data()),
		"owner-11 cell with draw/yard/record/high bits should still bake");

	// Player-owned cells (0..9, stamped by unit death 0x486360) must never bake.
	for (unsigned int slot = 0; slot < kPlayerSlotCount; ++slot)
	{
		const std::uint8_t flags = static_cast<std::uint8_t>((slot << 3) | 0x04u);
		CHECK(!ShouldBakeFeatureCell(0, flags, 3, eligible.data()),
			"player-owned cell (slot %u) should not bake", slot);
	}

	// Ineligible def, out-of-bounds index, and engine sentinels 0xFFFB..0xFFFF.
	CHECK(!ShouldBakeFeatureCell(1, kNeutralCellFlags, 3, eligible.data()), "ineligible def should not bake");
	CHECK(!ShouldBakeFeatureCell(3, kNeutralCellFlags, 3, eligible.data()), "out-of-range def should not bake");
	CHECK(!ShouldBakeFeatureCell(0xFFFB, kNeutralCellFlags, 65536, eligible.data()), "0xFFFB sentinel should not bake");
	CHECK(!ShouldBakeFeatureCell(0xFFFC, kNeutralCellFlags, 65536, eligible.data()), "0xFFFC void should not bake");
	CHECK(!ShouldBakeFeatureCell(0xFFFD, kNeutralCellFlags, 65536, eligible.data()), "0xFFFD border should not bake");
	CHECK(!ShouldBakeFeatureCell(0xFFFE, kNeutralCellFlags, 65536, eligible.data()), "0xFFFE fringe should not bake");
	CHECK(!ShouldBakeFeatureCell(0xFFFF, kNeutralCellFlags, 65536, eligible.data()), "0xFFFF empty should not bake");
	CHECK(!ShouldBakeFeatureCell(0, kPlayer0CellFlags, 3, eligible.data()), "player 0 cell should not bake");
	CHECK(!ShouldBakeFeatureCell(2, kPlayer9CellFlags, 3, eligible.data()), "player 9 cell should not bake");
}

static void TestBoundedFixedWidthBuffers()
{
	// Non-NUL-terminated 20-byte Description and 128-byte Name buffers must not over-read.
	char nonTerminatedDesc[kFeatureDescCap];
	std::memset(nonTerminatedDesc, 'X', sizeof(nonTerminatedDesc));
	char nonTerminatedName[kFeatureNameCap];
	std::memset(nonTerminatedName, 'A', sizeof(nonTerminatedName));

	const FeatureDefInfo fullBuf = MakeDef(
		nonTerminatedName, nonTerminatedDesc, 2, 2, 0.0f, kMaskIndestructible);
	CHECK(ShouldBakeFeatureDef(0, fullBuf, 1, nullptr, 0),
		"non-NUL-terminated legitimate feature buffers should be handled safely");

	char smudgeName[kFeatureNameCap];
	std::memset(smudgeName, '9', sizeof(smudgeName));
	std::memcpy(smudgeName, "SmUdGe", 6);
	const FeatureDefInfo nonTermSmudge = MakeDef(
		smudgeName, nonTerminatedDesc, 1, 1, 0.0f, kMaskIndestructible);
	CHECK(!ShouldBakeFeatureDef(0, nonTermSmudge, 1, nullptr, 0),
		"non-NUL-terminated smudge prefix should still be detected safely");

	// Non-NUL-terminated OTA feature name matching a non-NUL-terminated FeatureDef name.
	char otaExact[kFeatureNameCap];
	std::memset(otaExact, 'a', sizeof(otaExact));
	const char* otaList[] = { otaExact };
	CHECK(ShouldBakeFeatureDef(5, fullBuf, 1, otaList, 1),
		"bounded case-insensitive OTA name match should succeed");
}

int main()
{
	TestLegitimateMapFeaturesKept();
	TestReclaimableAndDestructibleRejected();
	TestBattleSmudgesAndRuntimeRemnantsRejected();
	TestCellOwnerAndSentinels();
	TestBoundedFixedWidthBuffers();

	if (g_failures != 0)
	{
		std::printf("%d failure(s)\n", g_failures);
		return 1;
	}
	std::puts("megamap_feature_filter_test: all tests passed");
	return 0;
}
