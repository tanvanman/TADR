#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "../VisualMotion.h"

namespace
{
	UnitPose::Sample MakeSample(uint64_t identity, uint32_t tick, int64_t clock)
	{
		UnitPose::Sample s;
		s.identity = identity;
		s.model = 0x12345678ull;
		s.epoch = 1;
		s.tick = tick;
		s.tickStart = clock;
		return s;
	}

	bool Near(float a, float b, float eps = 1e-4f)
	{
		return std::fabs(a - b) <= eps;
	}

	// Mirrors GpuModels::ChildMotionDelta without requiring Windows.h.
	UnitPose::Vec3 ComputeChildMotionDelta(
		const VisualMotion::Track& rt,
		const VisualMotion::Track& ct,
		bool isShadow,
		UnitPose::Vec3 origin,
		int64_t now,
		int64_t freq)
	{
		float childScreenX = static_cast<float>(ct.anchorX + (isShadow ? 5 : 0));
		float childScreenY = static_cast<float>(isShadow ? ct.shadowAnchorY : ct.anchorY);
		float rootScreenX = static_cast<float>(rt.anchorX);
		float rootScreenY = static_cast<float>(rt.anchorY);
		const auto cm = VisualMotion::Offset(ct, now, freq, isShadow);
		const auto rm = VisualMotion::Offset(rt, now, freq, false);
		childScreenX += cm.x;
		childScreenY += cm.y;
		rootScreenX += rm.x;
		rootScreenY += rm.y;
		const float tileProjX = origin.x;
		const float tileProjY = -origin.z - 0.5f * origin.y;
		return {(childScreenX - rootScreenX) - tileProjX, (childScreenY - rootScreenY) - tileProjY, 0.f};
	}
}

int main()
{
	const int64_t freq = 1000000; // 1 MHz QPC
	const int64_t tickStep = 33333; // ~30 Hz sim tick
	const std::array<int32_t, 3> cam = {100 << 16, 0, 200 << 16};
	const float scales[] = {1.0f, 1.25f, 4.0f / 3.0f, 1.5f, 1.6f, 2.0f};

	// Test 1: Stationary odd-height structure (e.g. shipyard on odd SeaLevel) produces zero offset
	// on both body and shadow, matching stock truncated integer anchors across all display scales.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> oddWorld = {320 << 16, 25 << 16, 420 << 16};
		const std::array<int32_t, 3> oddFracWorld = {320 << 16, (25 << 16) + 12345, 420 << 16};

		for (uint32_t tick = 1; tick <= 4; ++tick)
		{
			auto t1 = history.Capture(MakeSample(101, tick, tick * tickStep), oddWorld, cam, true, 25);
			auto t2 = history.Capture(MakeSample(102, tick, tick * tickStep), oddFracWorld, cam, true, 25);
			for (const auto& t : {t1, t2})
			{
				assert(t.Empty());
				assert(!t.interpolate);
				assert(!t.shadowInterpolate);
				assert(t.x == 0.f && t.y == 0.f && t.shadowY == 0.f);
				const auto bodyOff = VisualMotion::Offset(t, tick * tickStep + tickStep / 2, freq, false);
				const auto shadOff = VisualMotion::Offset(t, tick * tickStep + tickStep / 2, freq, true);
				assert(bodyOff.x == 0.f && bodyOff.y == 0.f);
				assert(shadOff.x == 0.f && shadOff.y == 0.f);
				for (float s : scales)
				{
					const auto gBody = VisualMotion::OnDisplayGrid(t, bodyOff, s, s, false, 0, 0);
					const auto gShad = VisualMotion::OnDisplayGrid(t, shadOff, s, s, true, 0, 0);
					assert(gBody.x == 0.f && gBody.y == 0.f);
					assert(gShad.x == 0.f && gShad.y == 0.f);
				}
			}
		}
		std::printf("[PASS] Test 1: Stationary odd-height structures have zero offset across all display scales\n");
	}

	// Test 2: Stationary mobile unit at fractional subpixel coordinates (e.g. +0.75 X, +0.85 Z)
	// stays locked to its stock integer anchor with zero jump when toggling Smooth Motion.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> fracEven = {(301 << 16) + 0xC000, 20 << 16, (401 << 16) + 0xD999};
		const std::array<int32_t, 3> fracOdd = {(301 << 16) + 0xC000, (25 << 16) + 0x4000, (401 << 16) + 0x1000};

		for (uint32_t tick = 1; tick <= 4; ++tick)
		{
			for (const auto& w : {fracEven, fracOdd})
			{
				const uint64_t id = (w == fracEven) ? 201 : 202;
				const int gnd = (w == fracEven) ? 20 : 25;
				auto t = history.Capture(MakeSample(id, tick, tick * tickStep), w, cam, true, gnd);
				assert(t.Empty());
				assert(t.x == 0.f && t.y == 0.f && t.shadowY == 0.f);
				const auto off = VisualMotion::Offset(t, tick * tickStep + 10000, freq, false);
				assert(off.x == 0.f && off.y == 0.f);
				for (float s : scales)
				{
					const auto snapped = VisualMotion::OnDisplayGrid(t, off, s, s, false, 0, 0);
					assert(snapped.x == 0.f && snapped.y == 0.f);
				}
			}
		}
		std::printf("[PASS] Test 2: Stationary fractional mobile units stay locked to stock anchors\n");
	}

	// Test 3: OnDisplayGrid never shifts zero-offset axes at non-integer scales (prevents
	// stationary factory shift when a Track is present for FactoryExitDepth child alignment).
	{
		VisualMotion::Track t;
		t.anchorX = 201;
		t.anchorY = 301;
		t.shadowAnchorY = 301;
		t.displayGrid = true;

		for (float s : scales)
		{
			const auto zero = VisualMotion::OnDisplayGrid(t, {0.f, 0.f, 0.f}, s, s, false, 0, 0);
			assert(zero.x == 0.f && zero.y == 0.f);

			const auto onlyX = VisualMotion::OnDisplayGrid(t, {0.4f, 0.f, 0.f}, s, s, false, 0, 0);
			assert(onlyX.y == 0.f);

			const auto onlyY = VisualMotion::OnDisplayGrid(t, {0.f, -0.4f, 0.f}, s, s, false, 0, 0);
			assert(onlyY.x == 0.f);
		}
		std::printf("[PASS] Test 3: OnDisplayGrid preserves zero-offset axes at all display scales\n");
	}

	// Test 4: Unit moving due east on a slope (alternating flat and height-stepping ticks)
	// with fractional Z=0.9 keeps both remainders across every moving tick so body Y,
	// shadow Y, and selection outline stay continuous without vertical jumps.
	{
		VisualMotion::History history;
		const int32_t zFrac = static_cast<int32_t>(std::lround(0.9 * 65536.0));
		const std::array<int32_t, 3> w0 = {300 << 16, 20 << 16, (400 << 16) + zFrac};
		const std::array<int32_t, 3> w1 = {(301 << 16) + 0x8000, 20 << 16, (400 << 16) + zFrac};
		const std::array<int32_t, 3> w2 = {303 << 16, 21 << 16, (400 << 16) + zFrac};
		const std::array<int32_t, 3> w3 = {(304 << 16) + 0x8000, 21 << 16, (400 << 16) + zFrac};

		auto t0 = history.Capture(MakeSample(301, 1, 1 * tickStep), w0, cam, true, 20);
		assert(t0.Empty());

		// Flat tick at height 20: body Y and shadow Y hold 0.9; outline Y fraction cancels to 0.
		auto t1 = history.Capture(MakeSample(301, 2, 2 * tickStep), w1, cam, true, 20);
		assert(!t1.Empty() && t1.interpolate && t1.shadowInterpolate);
		assert(Near(t1.dx, 1.5f) && t1.dy == 0.f && t1.shadowDy == 0.f);
		assert(Near(t1.x, 0.5f));
		assert(Near(t1.y, 0.9f, 1e-3f) && Near(t1.shadowY, 0.9f, 1e-3f));
		const auto mid1Body = VisualMotion::Offset(t1, 2 * tickStep + tickStep / 2, freq, false);
		const auto mid1Shad = VisualMotion::Offset(t1, 2 * tickStep + tickStep / 2, freq, true);
		assert(Near(mid1Body.y, 0.9f, 1e-3f) && Near(mid1Shad.y, 0.9f, 1e-3f));

		// Selection outline fraction check (ModelRenderer::OutlineFractions formula with whole corner offset).
		auto checkOutlineCancels = [&](const std::array<int32_t, 3>& w, const VisualMotion::Track& t) {
			const int64_t relX = static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(w[0]) - static_cast<uint32_t>(cam[0]))) + (8ll << 16);
			const int64_t relZ = static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(w[2]) - static_cast<uint32_t>(cam[2]))) - (8ll << 16);
			const int64_t h = static_cast<int64_t>(w[1]);
			const int expectedX = static_cast<int16_t>(static_cast<uint32_t>(relX) >> 16) + 128;
			const int expectedY = static_cast<int16_t>(static_cast<uint32_t>(relZ) >> 16) - (static_cast<int16_t>(static_cast<uint32_t>(h) >> 16) >> 1) + 32;
			const float fracOutX = static_cast<float>(relX / 65536.0 + 128.0 - t.x - expectedX);
			const float fracOutY = static_cast<float>((relZ - h * 0.5) / 65536.0 + 32.0 - t.y - expectedY);
			assert(Near(fracOutX, 0.f, 1e-3f));
			assert(Near(fracOutY, 0.f, 1e-3f));
		};
		checkOutlineCancels(w1, t1);

		// Slope step 20 -> 21: eases smoothly from 0.9 to 0.4 on both body and shadow.
		auto t2 = history.Capture(MakeSample(301, 3, 3 * tickStep), w2, cam, true, 21);
		assert(t2.interpolate && t2.shadowInterpolate);
		assert(Near(t2.dy, -0.5f) && Near(t2.shadowDy, -0.5f));
		assert(Near(t2.y, 0.4f, 1e-3f) && Near(t2.shadowY, 0.4f, 1e-3f));
		assert(Near(VisualMotion::Offset(t2, 3 * tickStep, freq, false).y, 0.9f, 1e-3f));
		assert(Near(VisualMotion::Offset(t2, 3 * tickStep + tickStep / 2, freq, false).y, 0.65f, 1e-3f));
		assert(Near(VisualMotion::Offset(t2, 4 * tickStep, freq, false).y, 0.4f, 1e-3f));
		assert(Near(VisualMotion::Offset(t2, 3 * tickStep, freq, true).y, 0.9f, 1e-3f));
		assert(Near(VisualMotion::Offset(t2, 4 * tickStep, freq, true).y, 0.4f, 1e-3f));
		checkOutlineCancels(w2, t2);

		// Next flat tick at height 21: stays continuously at 0.4 on both body and shadow (no jump back to 0).
		auto t3 = history.Capture(MakeSample(301, 4, 4 * tickStep), w3, cam, true, 21);
		assert(t3.interpolate && t3.shadowInterpolate);
		assert(t3.dy == 0.f && t3.shadowDy == 0.f);
		assert(Near(t3.y, 0.4f, 1e-3f) && Near(t3.shadowY, 0.4f, 1e-3f));
		assert(Near(VisualMotion::Offset(t3, 4 * tickStep + tickStep / 2, freq, false).y, 0.4f, 1e-3f));
		assert(Near(VisualMotion::Offset(t3, 4 * tickStep + tickStep / 2, freq, true).y, 0.4f, 1e-3f));
		checkOutlineCancels(w3, t3);
		std::printf("[PASS] Test 4: East/west movement across slope steps stays continuous on body, shadow, and outline\n");
	}

	// Test 5: Vertical-only motion keeps both remainders for outline consistency, leaves
	// unmoved shadow at zero, and stopping retires cleanly to zero offset.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> w0 = {(300 << 16) + 0xC000, 20 << 16, 400 << 16};
		const std::array<int32_t, 3> w1 = {(300 << 16) + 0xC000, 24 << 16, 400 << 16};

		history.Capture(MakeSample(401, 1, 1 * tickStep), w0, cam, true, 20);
		auto tMove = history.Capture(MakeSample(401, 2, 2 * tickStep), w1, cam, true, 20);
		assert(tMove.interpolate);
		assert(tMove.dx == 0.f && Near(tMove.x, 0.75f));
		assert(Near(tMove.dy, -2.0f));
		assert(!tMove.shadowInterpolate);
		const auto shadOff = VisualMotion::Offset(tMove, 2 * tickStep + tickStep / 2, freq, true);
		assert(shadOff.x == 0.f && shadOff.y == 0.f);

		// One tick later at same position (== span): still within last interval.
		history.Capture(MakeSample(401, 3, 3 * tickStep), w1, cam, true, 20);
		// Second unchanged tick (> span): retires to stationary with zero offset.
		auto tStopped = history.Capture(MakeSample(401, 4, 4 * tickStep), w1, cam, true, 20);
		assert(tStopped.Empty());
		assert(!tStopped.interpolate);
		assert(tStopped.x == 0.f && tStopped.y == 0.f && tStopped.shadowY == 0.f);
		std::printf("[PASS] Test 5: Vertical-only motion preserves remainders, locks shadow, and stopping retires to zero\n");
	}

	// Test 6: Shadow cliff jump (|groundDelta| > 128) does not leak body subpixel X onto live
	// non-interpolated shadow, while archived frozen shadows (ModelFrameArchive) stay preserved.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> w0 = {300 << 16, 20 << 16, 400 << 16};
		const std::array<int32_t, 3> w1 = {(301 << 16) + 0xC000, 20 << 16, 400 << 16};
		history.Capture(MakeSample(501, 1, 1 * tickStep), w0, cam, true, 20);
		auto t = history.Capture(MakeSample(501, 2, 2 * tickStep), w1, cam, true, 200);
		assert(t.interpolate);
		assert(!t.shadowInterpolate);
		const auto shadOff = VisualMotion::Offset(t, 2 * tickStep + tickStep / 2, freq, true);
		assert(shadOff.x == 0.f && shadOff.y == 0.f);

		// Frozen archive shadow (ModelFrameArchive.inl:188-189 pattern).
		VisualMotion::Track archived;
		archived.x = 0.6f;
		archived.y = -0.25f;
		archived.shadowY = -0.35f;
		archived.interpolate = false;
		archived.shadowInterpolate = false;
		const auto archShad = VisualMotion::Offset(archived, 0, freq, true);
		assert(Near(archShad.x, 0.6f) && Near(archShad.y, -0.35f));
		std::printf("[PASS] Test 6: Live shadow cliff jumps zero out while frozen archived shadows are preserved\n");
	}

	// Test 7: Stationary shipyard + smoothly exiting Skeeter (FactoryExitDepth):
	// shipyard stays at exact stock anchor across all scales while Skeeter interpolates smoothly.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> syPosEven = {321 << 16, 20 << 16, 421 << 16};
		const std::array<int32_t, 3> syPosOdd = {321 << 16, 25 << 16, 421 << 16};
		const std::array<int32_t, 3> sk0 = {321 << 16, 20 << 16, 420 << 16};
		const std::array<int32_t, 3> sk1 = {(321 << 16) + 0x8000, 20 << 16, (418 << 16) + 0x4000};

		for (int variant = 0; variant < 2; ++variant)
		{
			const auto& syPos = (variant == 0) ? syPosEven : syPosOdd;
			const int syGround = (variant == 0) ? 20 : 25;
			const uint64_t syId = 600u + variant;
			const uint64_t skId = 700u + variant;

			history.Capture(MakeSample(syId, 1, 1 * tickStep), syPos, cam, true, syGround);
			history.Capture(MakeSample(skId, 1, 1 * tickStep), sk0, cam, true, 20);

			auto syTrack = history.Capture(MakeSample(syId, 2, 2 * tickStep), syPos, cam, true, syGround);
			auto skTrack = history.Capture(MakeSample(skId, 2, 2 * tickStep), sk1, cam, true, 20);

			assert(syTrack.Empty());
			assert(!skTrack.Empty() && skTrack.interpolate);

			// Stationary root carries anchor for ChildMotionDelta with displayGrid=false.
			syTrack.displayGrid = false;
			const int64_t midTime = 2 * tickStep + tickStep / 2;
			const auto syOff = VisualMotion::Offset(syTrack, midTime, freq, false);
			assert(syOff.x == 0.f && syOff.y == 0.f);
			for (float s : scales)
			{
				const auto syGrid = VisualMotion::OnDisplayGrid(syTrack, syOff, s, s, false, 0, 0);
				assert(syGrid.x == 0.f && syGrid.y == 0.f);
			}

			// ModelCapture integer child offset.
			auto deltaAxis = [&](unsigned axis) {
				return static_cast<float>(std::floor((static_cast<double>(sk1[axis]) - syPos[axis]) / 65536.0));
			};
			const UnitPose::Vec3 origin = {deltaAxis(0), deltaAxis(1), -deltaAxis(2)};
			const auto childDelta = ComputeChildMotionDelta(syTrack, skTrack, false, origin, midTime, freq);

			// Final child screen position inside parent tile must equal standalone Skeeter screen position.
			const auto skOff = VisualMotion::Offset(skTrack, midTime, freq, false);
			const float childInParentX = syTrack.anchorX + origin.x + childDelta.x;
			const float childInParentY = syTrack.anchorY + (-origin.z - 0.5f * origin.y) + childDelta.y;
			assert(Near(childInParentX, skTrack.anchorX + skOff.x));
			assert(Near(childInParentY, skTrack.anchorY + skOff.y));
			// Midpoint between sk0 (321.0, 420.0) and sk1 (321.5, 418.25) at height 20.
			assert(Near(childInParentX, (321.25f - 100.f) + 128.f));
			assert(Near(childInParentY, (419.125f - 200.f) - 10.f + 32.f));
		}
		std::printf("[PASS] Test 7: Stationary shipyard stays unshifted while exiting Skeeter interpolates smoothly\n");
	}

	// Test 8: Exact projection cancellation (dx==0 and dZ == 0.5 * dHeight, e.g. moving
	// due south at 0.5/tick while terrain rises by 1) keeps body and shadow remainders
	// active instead of dropping to zero for that tick.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> w0 = {(300 << 16) + 0xC000, 20 << 16, (400 << 16) + 0x4000};
		const std::array<int32_t, 3> w1 = {(300 << 16) + 0xC000, 21 << 16, (400 << 16) + 0xC000}; // dZ = +0.5, dH = +1 -> dy = 0

		history.Capture(MakeSample(801, 1, 1 * tickStep), w0, cam, true, 20);
		auto t = history.Capture(MakeSample(801, 2, 2 * tickStep), w1, cam, true, 21);
		assert(t.dx == 0.f && t.dy == 0.f && t.shadowDy == 0.f);
		assert(t.interpolate && t.shadowInterpolate);
		assert(!t.Empty());
		assert(Near(t.x, 0.75f));
		assert(Near(t.y, 0.25f));
		assert(Near(t.shadowY, 0.25f));

		const int64_t mid = 2 * tickStep + tickStep / 2;
		const auto bodyOff = VisualMotion::Offset(t, mid, freq, false);
		const auto shadOff = VisualMotion::Offset(t, mid, freq, true);
		assert(Near(bodyOff.x, 0.75f) && Near(bodyOff.y, 0.25f));
		assert(Near(shadOff.x, 0.75f) && Near(shadOff.y, 0.25f));
		std::printf("[PASS] Test 8: Exact projection cancellation keeps remainders active on body and shadow\n");
	}

	std::printf("ALL VISUAL MOTION TESTS PASSED!\n");
	return 0;
}
