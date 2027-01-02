#include "../oddraw.h"
#include "../FactoryExitDepthCore.h"
#include "../GpuModels.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
	void SetDefBounds(UnitDefStruct& def, short minX, short maxX, short minY, short maxY, short minZ, short maxZ)
	{
		def.ModelBoundsFx[0] = static_cast<int>(minX) << 16;
		def.ModelBoundsFx[1] = static_cast<int>(minY) << 16;
		def.ModelBoundsFx[2] = static_cast<int>(minZ) << 16;
		def.ModelBoundsFx[3] = static_cast<int>(maxX) << 16;
		def.ModelBoundsFx[4] = static_cast<int>(maxY) << 16;
		def.ModelBoundsFx[5] = static_cast<int>(maxZ) << 16;
	}

	UnitStruct MakeFactory(UnitDefStruct& def, Object3doStruct& obj, short x, short y, short z, short footX, short footZ)
	{
		UnitStruct u = {};
		u.XPos = static_cast<unsigned short>(x);
		u.ZPos = static_cast<unsigned short>(y);
		u.YPos = static_cast<unsigned short>(z);
		u.XGridPos = static_cast<short>((x / 16) - (footX / 2));
		u.YGridPos = static_cast<short>((z / 16) - (footZ / 2));
		u.SizeFootX = footX;
		u.SizeFootZ = footZ;
		u.UnitType = &def;
		u.UnkPTR2 = reinterpret_cast<LPVOID>(1);
		u.Object3do = &obj;
		u.Nanoframe = 0.0f;
		u.cIsCloaked = 0;
		u.UnitSelected = 0x30000001u; // alive + structure + Pass A ground
		u.ZBufferFlag = 1;
		obj.ThisUnit = &u;
		obj.TimeVisible = 100;
		return u;
	}

	UnitStruct MakeMobile(
		UnitDefStruct& def,
		Object3doStruct& obj,
		short x,
		short y,
		short z,
		short footX = 2,
		short footZ = 2,
		unsigned char zBufFlag = 1)
	{
		UnitStruct u = {};
		u.XPos = static_cast<unsigned short>(x);
		u.ZPos = static_cast<unsigned short>(y);
		u.YPos = static_cast<unsigned short>(z);
		u.XGridPos = static_cast<short>((x / 16) - (footX / 2));
		u.YGridPos = static_cast<short>((z / 16) - (footZ / 2));
		u.SizeFootX = footX;
		u.SizeFootZ = footZ;
		u.UnitType = &def;
		u.UnkPTR2 = reinterpret_cast<LPVOID>(1);
		u.Object3do = &obj;
		u.Nanoframe = 0.0f;
		u.cIsCloaked = 0;
		u.UnitSelected = 0x10000001u; // alive + mobile + Pass A ground
		u.ZBufferFlag = zBufFlag;
		obj.ThisUnit = &u;
		obj.TimeVisible = 200;
		return u;
	}

	struct MockDrawGrid
	{
		static const int kNumRows = 32;
		static const int kCapacity = 16;
		UnitStruct* storage[kNumRows * kCapacity];
		UnitStruct** writePtrs[kNumRows];
		unsigned short counts[kNumRows];

		MockDrawGrid()
		{
			std::memset(storage, 0, sizeof(storage));
			std::memset(counts, 0, sizeof(counts));
			for (int i = 0; i < kNumRows; ++i)
			{
				writePtrs[i] = &storage[i * kCapacity];
			}
		}

		void AddUnit(int bucket, UnitStruct* u)
		{
			const int idx = counts[bucket]++;
			storage[bucket * kCapacity + idx] = u;
			writePtrs[bucket] = &storage[bucket * kCapacity + counts[bucket]];
		}

		FactoryExitDepth::DrawRowTableView View()
		{
			FactoryExitDepth::DrawRowTableView v;
			v.buckets = storage;
			v.writePtrs = writePtrs;
			v.counts = counts;
			v.capacity = kCapacity;
			v.numRows = kNumRows;
			return v;
		}
	};
}

int main()
{
	UnitDefStruct facDef = {};
	facDef.FootX = 6;
	facDef.FootY = 6;
	facDef.canbuildCount = 10;
	facDef.UnitTypeMask_0 = UNITINFOMASK_0::builder;
	SetDefBounds(facDef, -48, 48, 0, 56, -48, 48);

	UnitDefStruct mobDef = {};
	mobDef.FootX = 2;
	mobDef.FootY = 2;
	mobDef.canbuildCount = 0;
	mobDef.UnitTypeMask_0 = 0x01u;
	SetDefBounds(mobDef, -16, 16, 0, 24, -16, 16);

	FactoryExitDepth::PassAState state;

	// Test 1: North-exiting attachment, spatial-hash restoration, and ZBuffer=0 vs ZBuffer=1 cache reset
	{
		MockDrawGrid grid;
		Object3doStruct fObj = {}, u1Obj = {}, u0Obj = {};
		UnitStruct dummySpatialNext = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct mobZ1 = MakeMobile(mobDef, u1Obj, 310, 20, 280, 2, 2, 1);
		UnitStruct mobZ0 = MakeMobile(mobDef, u0Obj, 330, 20, 280, 2, 2, 0);
		mobZ1.pNextUnitInSortBucket = &dummySpatialNext;

		grid.AddUnit(10, &mobZ1);
		grid.AddUnit(10, &mobZ0);
		grid.AddUnit(13, &fac);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);

		assert(fac.FirstTransportedUnit_p == &mobZ1);
		assert(mobZ1.TransporterUnit_p == &fac);
		assert(mobZ1.pNextUnitInSortBucket == &mobZ0);
		assert(mobZ0.TransporterUnit_p == &fac);
		assert(mobZ0.pNextUnitInSortBucket == nullptr);
		assert(state.IsAttachedExitChild(&mobZ1));
		assert(state.IsAttachedExitChild(&mobZ0));

		state.Restore();

		assert(fac.FirstTransportedUnit_p == nullptr);
		assert(mobZ1.TransporterUnit_p == nullptr);
		assert(mobZ1.pNextUnitInSortBucket == &dummySpatialNext);
		assert(u1Obj.TimeVisible == 0);   // ZBuffer=1 also invalidated (mode -1 bakes dont-cache limbs)
		assert(u0Obj.TimeVisible == 0);   // ZBuffer=0 invalidated sprite cache
		assert(fObj.TimeVisible == 100);
		assert(!state.IsAttachedExitChild(&mobZ1));

		// Bit 0x4 is NOT UNITINFOMASK_0::builder (0x40); non-factory structures with bit 0x4 must be ignored.
		UnitDefStruct nonFactoryDef = {};
		nonFactoryDef.FootX = 4;
		nonFactoryDef.FootY = 4;
		nonFactoryDef.canbuildCount = 0;
		nonFactoryDef.UnitTypeMask_0 = 0x4u;
		Object3doStruct nfObj = {};
		UnitStruct nonFactory = MakeFactory(nonFactoryDef, nfObj, 320, 20, 320, 4, 4);
		assert(!FactoryExitDepth::IsFactoryOrOpenYardBuilding(&nonFactory));
		std::printf("[PASS] Test 1: North-exiting attachment, restoration, cache reset & builder bit check\n");
	}

	// Test 2: Same-bucket & south-exiting unit attached while on pad/doorway, unattached once clear
	{
		MockDrawGrid grid;
		Object3doStruct fObj = {}, uSameObj = {}, uSouthObj = {}, uClearObj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct mobSameRow = MakeMobile(mobDef, uSameObj, 320, 20, 324, 2, 2);
		UnitStruct mobSouthDoor = MakeMobile(mobDef, uSouthObj, 320, 20, 360, 2, 2);
		UnitStruct mobCleared = MakeMobile(mobDef, uClearObj, 320, 20, 410, 2, 2);

		grid.AddUnit(13, &mobSameRow); // before factory in same row (brief south-exit pad dip!)
		grid.AddUnit(13, &fac);
		grid.AddUnit(15, &mobSouthDoor);
		grid.AddUnit(18, &mobCleared);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);

		assert(fac.FirstTransportedUnit_p == &mobSameRow);
		assert(mobSameRow.pNextUnitInSortBucket == &mobSouthDoor);
		assert(mobSouthDoor.TransporterUnit_p == &fac);
		assert(mobCleared.TransporterUnit_p == nullptr);

		state.Restore();
		std::printf("[PASS] Test 2: Same-row and south-doorway units attached; cleared unit unattached\n");
	}

	// Test 3: Existing unit under construction preserved at head + North-to-South sibling chain
	{
		MockDrawGrid grid;
		Object3doStruct fObj = {}, buildObj = {}, northObj = {}, southObj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct buildingUnit = MakeMobile(mobDef, buildObj, 320, 20, 320, 2, 2);
		buildingUnit.Nanoframe = 0.5f;
		UnitStruct northUnit = MakeMobile(mobDef, northObj, 320, 20, 276, 2, 2);
		UnitStruct southUnit = MakeMobile(mobDef, southObj, 320, 20, 356, 2, 2);

		fac.FirstTransportedUnit_p = &buildingUnit;
		buildingUnit.TransporterUnit_p = &fac;
		buildingUnit.pNextUnitInSortBucket = nullptr;

		grid.AddUnit(10, &northUnit);
		grid.AddUnit(13, &fac);
		grid.AddUnit(13, &buildingUnit);
		grid.AddUnit(15, &southUnit);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);

		assert(fac.FirstTransportedUnit_p == &buildingUnit);
		assert(buildingUnit.pNextUnitInSortBucket == &northUnit);
		assert(northUnit.pNextUnitInSortBucket == &southUnit);
		assert(southUnit.pNextUnitInSortBucket == nullptr);
		// Genuine construction child is NOT marked as one of our temporarily-attached exit children!
		assert(!state.IsAttachedExitChild(&buildingUnit));
		assert(state.IsAttachedExitChild(&northUnit));
		assert(state.IsAttachedExitChild(&southUnit));

		state.Restore();

		assert(fac.FirstTransportedUnit_p == &buildingUnit);
		assert(buildingUnit.TransporterUnit_p == &fac);
		assert(buildingUnit.pNextUnitInSortBucket == nullptr);
		assert(northUnit.TransporterUnit_p == nullptr);
		assert(southUnit.TransporterUnit_p == nullptr);
		std::printf("[PASS] Test 3: Existing construction unit preserved & excluded from exit-child set\n");
	}

	// Test 4: Transitive overlap with intermediate-row mobile unit
	{
		MockDrawGrid grid;
		Object3doStruct fObj = {}, u1Obj = {}, u2Obj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct u1 = MakeMobile(mobDef, u1Obj, 360, 20, 280, 2, 2);
		UnitStruct u2 = MakeMobile(mobDef, u2Obj, 388, 20, 288, 2, 2);

		grid.AddUnit(10, &u1);
		grid.AddUnit(11, &u2);
		grid.AddUnit(13, &fac);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);

		assert(fac.FirstTransportedUnit_p == &u1);
		assert(u1.pNextUnitInSortBucket == &u2);
		assert(u2.TransporterUnit_p == &fac);

		state.Restore();
		assert(u1.TransporterUnit_p == nullptr);
		assert(u2.TransporterUnit_p == nullptr);
		std::printf("[PASS] Test 4: Transitive intermediate-row overlap attached and restored\n");
	}

	// Test 5: Selected north-exiting unit bucket reorder and exact restore
	{
		MockDrawGrid grid;
		Object3doStruct fObj = {}, uObj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct mob = MakeMobile(mobDef, uObj, 320, 20, 280, 2, 2);
		mob.UnitSelected |= UnitSelected_State;

		grid.AddUnit(10, &mob);
		grid.AddUnit(13, &fac);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);

		assert(grid.counts[10] == 0);
		assert(grid.counts[13] == 2);
		assert(grid.storage[13 * MockDrawGrid::kCapacity + 0] == &fac);
		assert(grid.storage[13 * MockDrawGrid::kCapacity + 1] == &mob);

		state.Restore();

		assert(grid.counts[10] == 1);
		assert(grid.storage[10 * MockDrawGrid::kCapacity + 0] == &mob);
		assert(grid.counts[13] == 1);
		assert(grid.storage[13 * MockDrawGrid::kCapacity + 0] == &fac);
		std::printf("[PASS] Test 5: Selected unit bucket reorder and restoration\n");
	}

	// Test 6: Adjacent factories tie-breaking by unit center
	{
		MockDrawGrid grid;
		Object3doStruct f1Obj = {}, f2Obj = {}, uObj = {};
		UnitStruct fac1 = MakeFactory(facDef, f1Obj, 320, 20, 320, 6, 6);
		UnitStruct fac2 = MakeFactory(facDef, f2Obj, 416, 20, 320, 6, 6);
		UnitStruct mob = MakeMobile(mobDef, uObj, 372, 20, 290, 2, 2);

		grid.AddUnit(10, &mob);
		grid.AddUnit(13, &fac1);
		grid.AddUnit(13, &fac2);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);

		assert(mob.TransporterUnit_p == &fac2);
		assert(fac1.FirstTransportedUnit_p == nullptr);
		assert(fac2.FirstTransportedUnit_p == &mob);

		state.Restore();
		std::printf("[PASS] Test 6: Adjacent factories tie-breaking selects center factory\n");
	}

	// Test 7: Shadow casting on build pad, tall wall protection, terrain spill, altitude delta & Nanoframe gate
	{
		Object3doStruct fObj = {}, uObj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct mob = MakeMobile(mobDef, uObj, 320, 24, 300, 2, 2); // uAlt=24, groundAlt=20 => shadowDeltaY=+2

		const int compW = 32, compH = 20;
		std::vector<unsigned char> compPixels(compW * compH, 9);
		std::vector<unsigned char> compZ(compW * compH, 0);
		for (int y = 0; y < compH; ++y)
		{
			for (int x = 0; x < 20; ++x)
			{
				compPixels[y * compW + x] = 40;
				compZ[y * compW + x] = 52;
			}
		}
		// Tall wall at x=14, y=10 (sy = uy(8) + shadowDeltaY(2) = 10)
		compPixels[10 * compW + 14] = 80;
		compZ[10 * compW + 14] = 95;

		GAFFrame compBuf = {};
		compBuf.Width = compW;
		compBuf.Height = compH;
		compBuf.xPosition = 16;
		compBuf.yPosition = 8;
		compBuf.Background = 9;
		compBuf.PtrFrameBits = compPixels.data();
		compBuf.pZBuffer = compZ.data();

		const int uW = 24, uH = 16;
		std::vector<unsigned char> uPixels(uW * uH, 9);
		std::vector<unsigned char> uZ(uW * uH, 0);
		for (int x = 4; x <= 6; ++x)
		{
			uPixels[5 * uW + x] = 12;
			uZ[5 * uW + x] = 60;
		}
		uPixels[8 * uW + 9] = 12;
		uZ[8 * uW + 9] = 60;
		uPixels[10 * uW + 18] = 12;
		uZ[10 * uW + 18] = 60;

		GAFFrame uBitmap = {};
		uBitmap.Width = uW;
		uBitmap.Height = uH;
		uBitmap.xPosition = 16;
		uBitmap.yPosition = 8;
		uBitmap.Background = 9;
		uBitmap.PtrFrameBits = uPixels.data();
		uBitmap.pZBuffer = uZ.data();

		const int surfW = 100, surfH = 100;
		std::vector<unsigned char> screenBuf(surfW * surfH, 25);
		OFFSCREEN offscreen = {};
		offscreen.Width = surfW;
		offscreen.Height = surfH;
		offscreen.lPitch = surfW;
		offscreen.lpSurface = screenBuf.data();
		offscreen.ScreenRect.left = 0;
		offscreen.ScreenRect.top = 0;
		offscreen.ScreenRect.right = surfW - 1;
		offscreen.ScreenRect.bottom = surfH - 1;

		unsigned char shadeTable[256];
		for (int i = 0; i < 256; ++i)
		{
			shadeTable[i] = static_cast<unsigned char>(i + 100);
		}

		// 7a. Unfinished unit (Nanoframe > 0) must NOT cast shadow even with alive bit set!
		mob.Nanoframe = 0.4f;
		FactoryExitDepth::DrawAttachedUnitShadowBeforeComposite(
			&mob, &fac, &uBitmap, &compBuf, 0, 0, 4,
			&offscreen, 30, static_cast<short>(20 - 0x80),
			0, 20, 0x0Cu, 0, 0x20u, shadeTable);
		assert(compPixels[7 * compW + 9] == 40);
		assert(screenBuf[34 * surfW + 27] == 25);

		// 7b. Completed unit (Nanoframe == 0) casts shadow at +5 X and +2 Y (shadowDeltaY)
		mob.Nanoframe = 0.0f;
		FactoryExitDepth::DrawAttachedUnitShadowBeforeComposite(
			&mob, &fac, &uBitmap, &compBuf, 0, 0, 4,
			&offscreen, 30, static_cast<short>(20 - 0x80),
			0, 20, 0x0Cu, 0, 0x20u, shadeTable);

		// Build pad at sy=5+2=7, sx=9..11 darkened (40 -> 140)
		assert(compPixels[7 * compW + 9] == 140);
		assert(compPixels[7 * compW + 10] == 140);
		assert(compPixels[7 * compW + 11] == 140);
		// Tall wall at sy=8+2=10, sx=14 NOT darkened (stays 80)
		assert(compPixels[10 * compW + 14] == 80);
		// Bare terrain spill at dstY = (30 - 8) + (10 + 2) = 34, dstX = (20 - 16) + 23 = 27 darkened (25 -> 125)
		assert(screenBuf[34 * surfW + 27] == 125);
		// Terrain underneath build pad untouched
		assert(screenBuf[29 * surfW + 13] == 25);
		std::printf("[PASS] Test 7: Shadow pad darkening, tall wall protection, terrain spill, altitude Y & Nanoframe gate\n");
	}

	// Test 8: Genuine air/sea transport cargo is never treated as our exit child
	{
		Object3doStruct tObj = {}, cObj = {};
		UnitStruct airTransport = MakeMobile(mobDef, tObj, 400, 120, 400, 2, 2);
		airTransport.UnitSelected = 0x10000002u; // Pass B airborne
		UnitStruct cargo = MakeMobile(mobDef, cObj, 400, 100, 400, 2, 2);
		airTransport.FirstTransportedUnit_p = &cargo;
		cargo.TransporterUnit_p = &airTransport;

		// Outside Pass A (e.g., Pass B) -> false
		assert(!state.IsAttachedExitChild(&cargo));

		// Even during Pass A when another factory has an exiting unit -> cargo is still false
		MockDrawGrid grid;
		Object3doStruct fObj = {}, eObj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		UnitStruct exiting = MakeMobile(mobDef, eObj, 320, 20, 280, 2, 2);
		grid.AddUnit(10, &exiting);
		grid.AddUnit(13, &fac);
		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);
		assert(state.IsAttachedExitChild(&exiting));
		assert(!state.IsAttachedExitChild(&cargo));
		state.Restore();
		std::printf("[PASS] Test 8: Genuine air/sea transport cargo never triggers exit shadow hook\n");
	}

	// Test 9: Integer bounds check rejects vertical delta > 120 and radius overflow without FPU sqrt
	{
		FactoryExitDepth::FactoryCandidate fc = {};
		fc.posX = 320; fc.posY = 20; fc.posZ = 320; fc.radius = 64;
		FactoryExitDepth::MobileCandidate mc = {};
		mc.posX = 320; mc.posY = 200; mc.posZ = 320; mc.radius = 24;
		assert(!FactoryExitDepth::FitsCompositeAndHardwareBounds(fc, mc, 600, 600)); // dy=180 > 120

		mc.posY = 20;
		mc.posX = 1200; // dx=880 > 820-24
		assert(!FactoryExitDepth::FitsCompositeAndHardwareBounds(fc, mc, 2048, 2048));

		mc.posX = 350;
		assert(FactoryExitDepth::FitsCompositeAndHardwareBounds(fc, mc, 600, 600));
		std::printf("[PASS] Test 9: Integer hardware & CompositeBuffer bounds checks\n");
	}

	// Test 10: Friendly/sonared submarines attach to floating shipyards as submerged children;
	// un-sonared enemy subs and subs near dry-land factories stay detached; surface ships attach normally
	{
		const unsigned char seaLevel = 80;
		UnitDefStruct shipyardDef = facDef;
		SetDefBounds(shipyardDef, -56, 56, 0, 48, -56, 56);

		UnitDefStruct shipDef = mobDef;
		SetDefBounds(shipDef, -24, 24, 0, 36, -24, 24);

		UnitDefStruct boatDef = mobDef;
		SetDefBounds(boatDef, -12, 12, 0, 12, -12, 12);

		UnitDefStruct subDef = mobDef;
		SetDefBounds(subDef, -16, 16, 0, 12, -16, 16);

		UnitDefStruct periscopeSubDef = mobDef;
		SetDefBounds(periscopeSubDef, -16, 16, 0, 28, -16, 16);

		MockDrawGrid grid;
		Object3doStruct syObj = {}, landObj = {}, shipObj = {}, boatObj = {}, subObj = {}, periObj = {}, enemySubObj = {}, cliffSubObj = {};
		UnitStruct shipyard = MakeFactory(shipyardDef, syObj, 320, 80, 320, 8, 8);
		shipyard.cOwnerID = 0;

		UnitStruct cliffLandLab = MakeFactory(facDef, landObj, 600, 96, 320, 6, 6); // posY > seaLevel (dry land)
		cliffLandLab.cOwnerID = 0;

		UnitStruct surfaceShip = MakeMobile(shipDef, shipObj, 310, 72, 280, 4, 4);          // Waterline=8, maxY=36 -> above water
		UnitStruct lowBoat = MakeMobile(boatDef, boatObj, 330, 76, 280, 2, 2);              // Waterline=4, maxY=12 -> above water
		UnitStruct friendlySub = MakeMobile(subDef, subObj, 320, 50, 290, 2, 2);            // Own sub exiting north
		friendlySub.cOwnerID = 0;
		UnitStruct sonaredPeriSub = MakeMobile(periscopeSubDef, periObj, 320, 55, 350, 2, 2); // Sonared enemy sub
		sonaredPeriSub.cOwnerID = 1;
		sonaredPeriSub.UnitSelected |= FactoryExitDepth::kUnitStateSonarVisible;
		UnitStruct hiddenEnemySub = MakeMobile(subDef, enemySubObj, 316, 50, 292, 2, 2);    // Un-sonared enemy sub -> must NOT attach!
		hiddenEnemySub.cOwnerID = 1;
		UnitStruct subNearLandLab = MakeMobile(subDef, cliffSubObj, 600, 50, 290, 2, 2);    // Sub near dry-land lab -> must NOT attach!
		subNearLandLab.cOwnerID = 0;

		grid.AddUnit(10, &surfaceShip);
		grid.AddUnit(10, &lowBoat);
		grid.AddUnit(11, &friendlySub);
		grid.AddUnit(11, &hiddenEnemySub);
		grid.AddUnit(11, &subNearLandLab);
		grid.AddUnit(13, &shipyard);
		grid.AddUnit(13, &cliffLandLab);
		grid.AddUnit(15, &sonaredPeriSub);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600, seaLevel, 0);

		assert(surfaceShip.TransporterUnit_p == &shipyard);
		assert(lowBoat.TransporterUnit_p == &shipyard);
		assert(friendlySub.TransporterUnit_p == &shipyard);
		assert(sonaredPeriSub.TransporterUnit_p == &shipyard);
		assert(hiddenEnemySub.TransporterUnit_p == nullptr);
		assert(subNearLandLab.TransporterUnit_p == nullptr);

		const FactoryExitDepth::AttachedExitChild* shipInfo = state.FindAttachedExitChild(&surfaceShip);
		const FactoryExitDepth::AttachedExitChild* subInfo = state.FindAttachedExitChild(&friendlySub);
		const FactoryExitDepth::AttachedExitChild* periInfo = state.FindAttachedExitChild(&sonaredPeriSub);
		assert(shipInfo != nullptr && !shipInfo->isSubmergedUnderSurfaceFactory);
		assert(subInfo != nullptr && subInfo->isSubmergedUnderSurfaceFactory);
		assert(periInfo != nullptr && periInfo->isSubmergedUnderSurfaceFactory);

		state.Restore();
		std::printf("[PASS] Test 10: Friendly/sonared subs attach to floating shipyards; un-sonared enemies & land-lab subs stay detached\n");
	}

	// Test 11: Underwater factory respects sonar/owner visibility, depth margin, and surface mismatch
	{
		const unsigned char seaLevel = 80;
		UnitDefStruct uwFacDef = facDef;
		SetDefBounds(uwFacDef, -48, 48, 0, 20, -48, 48);

		UnitDefStruct uwUnitDef = mobDef;
		SetDefBounds(uwUnitDef, -16, 16, 0, 16, -16, 16);

		UnitDefStruct surfaceShipDef = mobDef;
		SetDefBounds(surfaceShipDef, -20, 20, 0, 30, -20, 20);

		MockDrawGrid grid;
		Object3doStruct fObj = {}, ownObj = {}, hiddenEnemyObj = {}, sonaredEnemyObj = {}, deepObj = {}, surfObj = {};
		UnitStruct uwFac = MakeFactory(uwFacDef, fObj, 320, 40, 320, 6, 6);
		uwFac.cOwnerID = 0;

		UnitStruct ownUw = MakeMobile(uwUnitDef, ownObj, 320, 40, 284, 2, 2);
		ownUw.cOwnerID = 0;

		UnitStruct hiddenEnemySub = MakeMobile(uwUnitDef, hiddenEnemyObj, 324, 40, 288, 2, 2);
		hiddenEnemySub.cOwnerID = 1; // Not viewer (0) and no sonar bit (0x200)

		UnitStruct sonaredEnemySub = MakeMobile(uwUnitDef, sonaredEnemyObj, 316, 40, 288, 2, 2);
		sonaredEnemySub.cOwnerID = 1;
		sonaredEnemySub.UnitSelected |= FactoryExitDepth::kUnitStateSonarVisible;

		UnitStruct tooDeepSub = MakeMobile(uwUnitDef, deepObj, 320, 15, 290, 2, 2);
		tooDeepSub.cOwnerID = 0; // relH = -25 < -16

		UnitStruct surfaceShipAbove = MakeMobile(surfaceShipDef, surfObj, 320, 80, 290, 4, 4);
		surfaceShipAbove.cOwnerID = 0;

		grid.AddUnit(10, &ownUw);
		grid.AddUnit(10, &hiddenEnemySub);
		grid.AddUnit(10, &sonaredEnemySub);
		grid.AddUnit(10, &tooDeepSub);
		grid.AddUnit(10, &surfaceShipAbove);
		grid.AddUnit(13, &uwFac);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600, seaLevel, 0);

		assert(ownUw.TransporterUnit_p == &uwFac);
		assert(sonaredEnemySub.TransporterUnit_p == &uwFac);
		assert(hiddenEnemySub.TransporterUnit_p == nullptr);
		assert(tooDeepSub.TransporterUnit_p == nullptr);
		assert(surfaceShipAbove.TransporterUnit_p == nullptr);

		state.Restore();
		std::printf("[PASS] Test 11: Underwater factory enforces sonar visibility, depth margin & surface separation\n");
	}

	// Test 12: CompositeSubmergedChildIntoParent renders blue-tinted sub above inner pad,
	// behind tall shipyard cranes, and guarantees the subsequent FUN_004b90a0 call is a no-op
	{
		const unsigned char seaLevel = 80;
		Object3doStruct syObj = {}, subObj = {};
		UnitStruct shipyard = MakeFactory(facDef, syObj, 320, 80, 320, 8, 8);
		UnitStruct sub = MakeMobile(mobDef, subObj, 320, 50, 290, 2, 2); // relH = -30

		const int compW = 16, compH = 16;
		std::vector<unsigned char> compPixels(compW * compH, 9);
		std::vector<unsigned char> compZ(compW * compH, 0);
		// Inner shipyard slipway / build pad at Y = -8..0 (compZ = 42..50)
		for (int y = 0; y < compH; ++y)
		{
			for (int x = 0; x < 10; ++x)
			{
				compPixels[y * compW + x] = 33;
				compZ[y * compW + x] = (x < 5) ? 42 : 50;
			}
		}
		// Tall shipyard crane / nano turret at x = 10..15 (compZ = 80)
		for (int y = 0; y < compH; ++y)
		{
			for (int x = 10; x < compW; ++x)
			{
				compPixels[y * compW + x] = 77;
				compZ[y * compW + x] = 80;
			}
		}

		GAFFrame compBuf = {};
		compBuf.Width = compW;
		compBuf.Height = compH;
		compBuf.xPosition = 8;
		compBuf.yPosition = 8;
		compBuf.Background = 9;
		compBuf.PtrFrameBits = compPixels.data();
		compBuf.pZBuffer = compZ.data();

		const int uW = 16, uH = 16;
		std::vector<unsigned char> uPixels(uW * uH, 9);
		std::vector<unsigned char> uZ(uW * uH, 0);
		// Submarine hull pixels spanning pad (x=4..9) and overlapping tall crane (x=10..12)
		for (int x = 4; x <= 12; ++x)
		{
			uPixels[6 * uW + x] = 20;
			uZ[6 * uW + x] = (x == 4) ? 46 : 56; // minSubZ = 46 -> depthRelH = 52 - 46 = +6 -> shiftedZ = 52 / 62
		}

		GAFFrame uBitmap = {};
		uBitmap.Width = uW;
		uBitmap.Height = uH;
		uBitmap.xPosition = 8;
		uBitmap.yPosition = 8;
		uBitmap.Background = 9;
		uBitmap.PtrFrameBits = uPixels.data();
		uBitmap.pZBuffer = uZ.data();

		unsigned char blueTable[256];
		for (int i = 0; i < 256; ++i)
		{
			blueTable[i] = static_cast<unsigned char>(i + 200);
		}

		const int relH = -30;
		const bool handled = FactoryExitDepth::CompositeSubmergedChildIntoParent(
			&sub, &shipyard, &uBitmap, &compBuf, 0, 0, relH, seaLevel, blueTable);
		assert(handled);

		// Over inner pad (x=4..9): blue-tinted submarine (20 -> 220) wins!
		for (int x = 4; x <= 9; ++x)
		{
			assert(compPixels[6 * compW + x] == 220);
			assert(compZ[6 * compW + x] == ((x == 4) ? 52 : 62));
		}
		// Behind tall crane (x=10..12): crane (77, z=80) stays in front!
		for (int x = 10; x <= 12; ++x)
		{
			assert(compPixels[6 * compW + x] == 77);
			assert(compZ[6 * compW + x] == 80);
		}

		// Simulate FUN_004b90a0 running immediately afterward with original relH = -30:
		// Must not overwrite a single pixel!
		for (int x = 4; x <= 12; ++x)
		{
			const int cIdx = 6 * compW + x;
			if (static_cast<int>(compZ[cIdx]) <= static_cast<int>(uZ[cIdx]) + relH)
			{
				compPixels[cIdx] = uPixels[cIdx];
				compZ[cIdx] = static_cast<unsigned char>(uZ[cIdx] + relH);
			}
		}
		for (int x = 4; x <= 9; ++x)
		{
			assert(compPixels[6 * compW + x] == 220);
		}
		for (int x = 10; x <= 12; ++x)
		{
			assert(compPixels[6 * compW + x] == 77);
		}
		// Missing pZBuffer returns false so caller can fall back to stock 0x4B90A0.
		GAFFrame noZBitmap = uBitmap;
		noZBitmap.pZBuffer = nullptr;
		assert(!FactoryExitDepth::CompositeSubmergedChildIntoParent(
			&sub, &shipyard, &noZBitmap, &compBuf, 0, 0, relH, seaLevel, blueTable));
		std::printf("[PASS] Test 12: Submerged child composites blue-tinted above inner pad, behind cranes & falls back cleanly without pZBuffer\n");
	}

	// Test 13: HasTemporaryExitChildren flags only factories with temporary exit children
	// (so HW SimulationModel stays fast for idle factories and construction-only factories)
	{
		MockDrawGrid grid;
		Object3doStruct f1Obj = {}, f2Obj = {}, f3Obj = {}, buildObj = {}, exitObj = {};
		UnitStruct facWithExit = MakeFactory(facDef, f1Obj, 320, 20, 320, 6, 6);
		UnitStruct facBuildOnly = MakeFactory(facDef, f2Obj, 520, 20, 320, 6, 6);
		UnitStruct facIdle = MakeFactory(facDef, f3Obj, 720, 20, 320, 6, 6);
		UnitStruct buildingUnit = MakeMobile(mobDef, buildObj, 520, 20, 320, 2, 2);
		buildingUnit.Nanoframe = 0.5f;
		facBuildOnly.FirstTransportedUnit_p = &buildingUnit;
		buildingUnit.TransporterUnit_p = &facBuildOnly;
		UnitStruct exitingUnit = MakeMobile(mobDef, exitObj, 320, 20, 284, 2, 2);

		grid.AddUnit(10, &exitingUnit);
		grid.AddUnit(13, &facWithExit);
		grid.AddUnit(13, &facBuildOnly);
		grid.AddUnit(13, &buildingUnit);
		grid.AddUnit(13, &facIdle);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600, 0, 0);

		assert(state.HasTemporaryExitChildren(&facWithExit));
		assert(!state.HasTemporaryExitChildren(&facBuildOnly));
		assert(!state.HasTemporaryExitChildren(&facIdle));

		state.Restore();
		assert(!state.HasTemporaryExitChildren(&facWithExit));
		std::printf("[PASS] Test 13: HasTemporaryExitChildren scopes HW SimulationModel invalidation\n");
	}

	// Test 14: Partly submerged unit (uAlt < seaLevel) linked to factory at/above seaLevel
	// preserves BLUE_TABLE tint for friendly/sonared units and erases underwater pixels for un-sonared enemies.
	{
		const unsigned char seaLevel = 80;
		const int compW = 16, compH = 16;
		std::vector<unsigned char> compPixels(compW * compH, 255);
		std::vector<unsigned char> compZ(compW * compH, 0);
		std::vector<unsigned char> uPixels(compW * compH, 255);
		std::vector<unsigned char> uZ(compW * compH, 0);
		unsigned char blueTable[256];
		for (int i = 0; i < 256; ++i)
		{
			blueTable[i] = static_cast<unsigned char>((i + 150) & 0xFF);
		}

		// Factory pad at z=46 (below ship deck z=58-8=50, below keel z=55-8=47) and tall wall at x=12 (z=80).
		for (int x = 3; x <= 13; ++x)
		{
			compPixels[6 * compW + x] = (x >= 11) ? 77 : 33;
			compZ[6 * compW + x] = (x >= 11) ? 80 : 46;
		}
		// Ship at uAlt=72 (sea=80 -> waterZCutoff = (80 - 72) + 50 = 58), relH = 72 - 80 = -8:
		// x=4..6: underwater keel (uZ=56 <= 58, mergedZ=48 > 46)
		// x=7..12: above-water hull (uZ=64 > 58, mergedZ=56 > 46, behind wall z=80 at x=11..12)
		for (int x = 4; x <= 12; ++x)
		{
			uPixels[6 * compW + x] = 20;
			uZ[6 * compW + x] = (x <= 6) ? 56 : 64;
		}

		GAFFrame uBitmap = {}, compBuf = {};
		uBitmap.Width = compW;
		uBitmap.Height = compH;
		uBitmap.xPosition = 8;
		uBitmap.yPosition = 8;
		uBitmap.Background = 255;
		uBitmap.PtrFrameBits = uPixels.data();
		uBitmap.pZBuffer = uZ.data();

		compBuf.Width = compW;
		compBuf.Height = compH;
		compBuf.xPosition = 8;
		compBuf.yPosition = 8;
		compBuf.Background = 255;
		compBuf.PtrFrameBits = compPixels.data();
		compBuf.pZBuffer = compZ.data();

		Object3doStruct syObj = {}, shipObj = {};
		UnitStruct shipyard = MakeFactory(facDef, syObj, 320, 80, 320, 6, 6);
		UnitStruct ship = MakeMobile(mobDef, shipObj, 320, 72, 300, 3, 3);
		ship.cOwnerID = 0; // friendly to viewer 0

		assert(FactoryExitDepth::CompositePartlySubmergedChildIntoParent(
			&ship, &shipyard, &uBitmap, &compBuf, 0, 0, -8, seaLevel, 0, blueTable));
		for (int x = 4; x <= 6; ++x)
		{
			assert(compPixels[6 * compW + x] == blueTable[20]); // underwater keel tinted blue
		}
		for (int x = 7; x <= 10; ++x)
		{
			assert(compPixels[6 * compW + x] == 20); // above-water hull untinted
		}
		for (int x = 11; x <= 12; ++x)
		{
			assert(compPixels[6 * compW + x] == 77); // tall wall stays in front
		}

		// Reset compBuf and test un-sonared enemy: underwater pixels must be erased (not drawn)!
		for (int x = 3; x <= 13; ++x)
		{
			compPixels[6 * compW + x] = (x >= 11) ? 77 : 33;
			compZ[6 * compW + x] = (x >= 11) ? 80 : 46;
		}
		ship.cOwnerID = 1; // enemy without sonar bit
		assert(FactoryExitDepth::CompositePartlySubmergedChildIntoParent(
			&ship, &shipyard, &uBitmap, &compBuf, 0, 0, -8, seaLevel, 0, blueTable));
		for (int x = 4; x <= 6; ++x)
		{
			assert(compPixels[6 * compW + x] == 33); // underwater keel erased
		}
		for (int x = 7; x <= 10; ++x)
		{
			assert(compPixels[6 * compW + x] == 20); // above-water hull still visible
		}
		GAFFrame noZ = uBitmap;
		noZ.pZBuffer = nullptr;
		assert(!FactoryExitDepth::CompositePartlySubmergedChildIntoParent(
			&ship, &shipyard, &noZ, &compBuf, 0, 0, -8, seaLevel, 0, blueTable));
		std::printf("[PASS] Test 14: Partly submerged child preserves waterline tint/erase over sea-level factory\n");
	}

	// Test 15: Intervening structure blocks grazing & Pass-2 transitive attachment across intermediate rows
	// while still allowing a unit centered on the factory pad to attach.
	{
		MockDrawGrid grid;
		UnitDefStruct wallDef = {};
		wallDef.FootX = 2;
		wallDef.FootY = 2;
		wallDef.canbuildCount = 0;
		wallDef.UnitTypeMask_0 = 0;
		SetDefBounds(wallDef, -16, 16, 0, 40, -16, 16);

		Object3doStruct fObj = {}, wObj = {}, grazeObj = {}, padObj = {};
		UnitStruct fac = MakeFactory(facDef, fObj, 320, 20, 320, 6, 6);
		// Intervening non-factory structure in row 11 overlapping grazing unit at row 10
		UnitStruct wall = MakeFactory(wallDef, wObj, 260, 20, 280, 2, 2);
		// Grazing unit at row 10: center (260, 268) is outside factory footprint (272..368, 272..368),
		// overlaps factory outer box and overlaps wall in row 11.
		UnitStruct grazing = MakeMobile(mobDef, grazeObj, 260, 20, 268, 2, 2);
		// Pad unit at row 10: center (320, 280) is inside factory footprint.
		UnitStruct onPad = MakeMobile(mobDef, padObj, 320, 20, 280, 2, 2);

		grid.AddUnit(10, &grazing);
		grid.AddUnit(10, &onPad);
		grid.AddUnit(11, &wall);
		grid.AddUnit(13, &fac);

		state.BeginPassA(grid.View(), 0, MockDrawGrid::kNumRows, 600, 600);
		assert(!state.IsAttachedExitChild(&grazing));
		assert(state.IsAttachedExitChild(&onPad));
		state.Restore();
		std::printf("[PASS] Test 15: Intervening structure blocks grazing attachment while pad exit still attaches\n");
	}

	// Test 16: GpuModels::ChildMotionDelta aligns a moving exiting child (and its shadow)
	// inside a stationary factory tile without shifting the factory root.
	{
		VisualMotion::History history;
		const int64_t freq = 1000000;
		const int64_t step = 33333;
		const std::array<int32_t, 3> cam = {100 << 16, 0, 200 << 16};
		const std::array<int32_t, 3> facPos = {321 << 16, 25 << 16, 421 << 16};
		const std::array<int32_t, 3> childPos0 = {321 << 16, 25 << 16, 420 << 16};
		const std::array<int32_t, 3> childPos1 = {(321 << 16) + 0x8000, 25 << 16, (418 << 16) + 0x4000};

		UnitPose::Sample sFac1 = {}, sFac2 = {}, sChild1 = {}, sChild2 = {};
		sFac1.identity = 10; sFac1.model = 1; sFac1.epoch = 1; sFac1.tick = 1; sFac1.tickStart = 1 * step;
		sFac2.identity = 10; sFac2.model = 1; sFac2.epoch = 1; sFac2.tick = 2; sFac2.tickStart = 2 * step;
		sChild1.identity = 20; sChild1.model = 2; sChild1.epoch = 1; sChild1.tick = 1; sChild1.tickStart = 1 * step;
		sChild2.identity = 20; sChild2.model = 2; sChild2.epoch = 1; sChild2.tick = 2; sChild2.tickStart = 2 * step;

		history.Capture(sFac1, facPos, cam, true, 25);
		history.Capture(sChild1, childPos0, cam, true, 25);
		auto rootTrack = history.Capture(sFac2, facPos, cam, true, 25);
		auto childTrack = history.Capture(sChild2, childPos1, cam, true, 25);

		assert(rootTrack.Empty());
		assert(!childTrack.Empty() && childTrack.interpolate);
		rootTrack.displayGrid = false;

		GpuModels::Instance rootInst;
		rootInst.motion = std::make_shared<const VisualMotion::Track>(rootTrack);
		GpuModels::Instance childInst;
		childInst.motion = std::make_shared<const VisualMotion::Track>(childTrack);
		GpuModels::Instance childShadowInst = childInst;
		childShadowInst.shadow = 3;

		const int64_t mid = 2 * step + step / 2;
		const auto rootOff = VisualMotion::Offset(rootTrack, mid, freq, false);
		assert(rootOff.x == 0.f && rootOff.y == 0.f);
		const auto rootGrid = VisualMotion::OnDisplayGrid(rootTrack, rootOff, 1.5f, 1.5f, false, 0, 0);
		assert(rootGrid.x == 0.f && rootGrid.y == 0.f);

		const UnitPose::Vec3 bodyOrigin = {0.f, 0.f, 3.f}; // floor((418.25 - 421)) = -3 -> origin.z = +3
		const auto bodyDelta = GpuModels::ChildMotionDelta(&rootInst, childInst, bodyOrigin, mid, freq, true);
		const auto childOff = VisualMotion::Offset(childTrack, mid, freq, false);
		const float placedX = rootTrack.anchorX + bodyOrigin.x + bodyDelta.x;
		const float placedY = rootTrack.anchorY + (-bodyOrigin.z - 0.5f * bodyOrigin.y) + bodyDelta.y;
		assert(std::fabs(placedX - (childTrack.anchorX + childOff.x)) < 1e-4f);
		assert(std::fabs(placedY - (childTrack.anchorY + childOff.y)) < 1e-4f);

		const UnitPose::Vec3 shadowOrigin = {5.f, 0.f, 3.f};
		const auto shadowDelta = GpuModels::ChildMotionDelta(&rootInst, childShadowInst, shadowOrigin, mid, freq, true);
		const auto childShadowOff = VisualMotion::Offset(childTrack, mid, freq, true);
		const float placedShadX = rootTrack.anchorX + shadowOrigin.x + shadowDelta.x;
		const float placedShadY = rootTrack.anchorY + (-shadowOrigin.z - 0.5f * shadowOrigin.y) + shadowDelta.y;
		assert(std::fabs(placedShadX - (childTrack.anchorX + 5 + childShadowOff.x)) < 1e-4f);
		assert(std::fabs(placedShadY - (childTrack.shadowAnchorY + childShadowOff.y)) < 1e-4f);
		std::printf("[PASS] Test 16: GpuModels::ChildMotionDelta aligns exiting child and shadow inside unshifted factory tile\n");
	}

	std::printf("ALL FACTORY EXIT DEPTH TESTS PASSED!\n");
	return 0;
}
