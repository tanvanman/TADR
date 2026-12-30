#pragma once

// FactoryExitDepth — display-only Pass-A fix so units exiting or moving across factories
// render above the build pad regardless of direction while keeping tall factory walls,
// doors, gantries, and elevated turrets properly height-occluded via CompositeBuffer.
//
// Root cause in stock TotalA.exe:
//   - Pass A (0x00469975..0x00469AF6) draws ground units in north-to-south row buckets.
//   - While under construction, a unit is linked into the factory's FirstTransportedUnit_p
//     (+0x8A) list so FUN_00459200 composites both models through CompositeBuffer using
//     per-pixel vertical height (pZBuffer / DrawFrameDepth @0x004B90A0).
//   - At 100% completion, the engine unlinks the unit. Any unit whose row bucket is north
//     of (or ordered before) the factory's row then draws before the factory, so the entire
//     factory sprite—including the flat build pad—overwrites the unit.
//
// Fix (display-only, zero simulation impact):
//   - Hook Pass-A unit draw entry (0x00469975, 6 bytes) and particle layer 5 call
//     (0x00469AFD, 5 bytes, strictly before particle layer 5 and Pass B, and disjoint from
//     ModelRenderer's 0x00469AF6 EffectsPass hook) to temporarily link overlapping completed
//     ground/sea units into their factory's FirstTransportedUnit_p chain, then restore all
//     modified unit links and selected-unit bucket slots immediately upon leaving Pass A.
//   - Hook FUN_00459200's child DrawFrameDepth call (0x004596D8, 5 bytes) for software-mode
//     exiting-unit shadows and blue-tinted pad-clearing submarine compositing, and expose
//     read-only Pass-A state queries so the hardware renderer (ModelCapture.cpp) matches the
//     same shadow and submerged-depth behavior on Vulkan and OpenGL.
//   - All three hook sites are byte-checked before patching and fail closed with a log line.
//   - Verified disjoint from nearby hooks in src/DDraw and src/Recorder:
//       * ModelRenderer.cpp SceneVisitFirst @0x00469A00 / EffectsPass @0x00469AF6 (6B: 0x00469AF6..0x00469AFB)
//       * GUIEnhancements.pas DrawUnitSelectBox @0x004699EB / 0x00469B8A
//       * TABugFix.cpp DrawPlayer11DT @0x00469A7B
//       * Builders.pas @0x0045961B
//       * HardCodeFunctions.cpp SafeModelAddr @0x004596EB

struct UnitStruct;

namespace FactoryExitDepth
{
	void Install();
	void Shutdown();
	bool IsInstalled();

	// Read-only Pass-A queries for the hardware renderer (ModelCapture.cpp / ModelRenderer.cpp).
	bool HasTemporaryExitChildren(const UnitStruct* factoryUnit);
	bool IsAttachedExitChild(const UnitStruct* unit);
	bool IsSubmergedExitChild(const UnitStruct* unit);
	bool IsStandardExitChild(const UnitStruct* unit);
	bool ShouldCastHardwareExitShadow(
		const UnitStruct* childUnit,
		const UnitStruct* parentUnit,
		int& outShadowDeltaY);
}
