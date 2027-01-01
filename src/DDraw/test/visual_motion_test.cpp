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

	// Test 4: Pure horizontal movement on odd height keeps smooth X interpolation while Y and
	// shadowY stay at exact 0 (no -0.5 vertical odd-height shift).
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> w0 = {300 << 16, 25 << 16, 400 << 16};
		const std::array<int32_t, 3> w1 = {(301 << 16) + 0x8000, 25 << 16, 400 << 16};

		auto t0 = history.Capture(MakeSample(301, 1, 1 * tickStep), w0, cam, true, 25);
		assert(t0.Empty());

		auto t1 = history.Capture(MakeSample(301, 2, 2 * tickStep), w1, cam, true, 25);
		assert(!t1.Empty());
		assert(t1.interpolate);
		assert(t1.shadowInterpolate);
		assert(Near(t1.dx, 1.5f));
		assert(t1.dy == 0.f && t1.y == 0.f);
		assert(t1.shadowDy == 0.f && t1.shadowY == 0.f);
		assert(Near(t1.x, 0.5f));

		const auto startBody = VisualMotion::Offset(t1, 2 * tickStep, freq, false);
		const auto midBody = VisualMotion::Offset(t1, 2 * tickStep + tickStep / 2, freq, false);
		const auto endBody = VisualMotion::Offset(t1, 3 * tickStep, freq, false);
		assert(Near(t1.anchorX + startBody.x, 300 - 100 + 128 + 0.0f));
		assert(Near(t1.anchorX + midBody.x, 300 - 100 + 128 + 0.75f));
		assert(Near(t1.anchorX + endBody.x, 300 - 100 + 128 + 1.5f));
		assert(startBody.y == 0.f && midBody.y == 0.f && endBody.y == 0.f);

		const auto midShad = VisualMotion::Offset(t1, 2 * tickStep + tickStep / 2, freq, true);
		assert(Near(t1.anchorX + midShad.x, 300 - 100 + 128 + 0.75f));
		assert(midShad.y == 0.f);
		for (float s : scales)
		{
			const auto g = VisualMotion::OnDisplayGrid(t1, midBody, s, s, false, 0, 0);
			assert(g.y == 0.f);
		}
		std::printf("[PASS] Test 4: Horizontal movement on odd height interpolates X smoothly with zero Y shift\n");
	}

	// Test 5: Moving unit retires cleanly to zero offset after stopping, and vertical-only
	// motion on fractional X keeps X locked and shadow unmoved.
	{
		VisualMotion::History history;
		const std::array<int32_t, 3> w0 = {(300 << 16) + 0xC000, 20 << 16, 400 << 16};
		const std::array<int32_t, 3> w1 = {(300 << 16) + 0xC000, 24 << 16, 400 << 16};

		history.Capture(MakeSample(401, 1, 1 * tickStep), w0, cam, true, 20);
		auto tMove = history.Capture(MakeSample(401, 2, 2 * tickStep), w1, cam, true, 20);
		assert(tMove.interpolate);
		assert(tMove.dx == 0.f && tMove.x == 0.f);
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
		std::printf("[PASS] Test 5: Vertical-only motion locks X/shadow and stopping retires cleanly to zero\n");
	}

	// Test 6: Shadow cliff jump (|groundDelta| > 128) does not leak body subpixel X onto non-interpolated shadow.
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
		std::printf("[PASS] Test 6: Non-interpolated shadow does not leak body subpixel remainder\n");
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

	std::printf("ALL VISUAL MOTION TESTS PASSED!\n");
	return 0;
}
