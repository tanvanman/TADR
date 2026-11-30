#include "../AlliedCursorMotion.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>

using AlliedCursorMotion::Motion;
using AlliedCursorProtocol::Point;

static Point At(int x, int y = 0, int z = 0)
{
    Point point; point.x = x; point.y = y; point.z = z; return point;
}
static void Expect(Point point, int x, int y = 0, int z = 0)
{
    assert(point.x == x && point.y == y && point.z == z);
}
static void TestShortEaseAndStoppedTarget()
{
    Motion motion;
    Expect(motion.Sample(1000), 0);
    motion.Receive(At(100, 200, 30), 1000);
    Expect(motion.Sample(1000), 100, 200, 30);
    motion.Receive(At(170, 130, 100), 1100);
    Expect(motion.Sample(1100), 100, 200, 30);
    Expect(motion.Sample(1135), 135, 165, 65);
    Expect(motion.Sample(1170), 170, 130, 100);
    Expect(motion.Sample(2000), 170, 130, 100); // No extrapolation or drift.
}
static void TestIrregularArrivalAndHeartbeats()
{
    Motion motion; motion.Receive(At(100), 1000);
    motion.Receive(At(170), 1100);
    Expect(motion.Sample(1120), 120);
    motion.Receive(At(240), 1120); // A later network sample arrives in a burst.
    Expect(motion.Sample(1120), 120); // No discontinuity on retargeting.
    Expect(motion.Sample(1155), 180);
    motion.Receive(At(240), 1155); // Same-position samples do not prolong easing.
    Expect(motion.Sample(1190), 240);
    motion.Receive(At(170), 1300);
    Expect(motion.Sample(1335), 205);
    Expect(motion.Sample(1370), 170);
}
static void TestResetGapAndLargeJumps()
{
    Motion motion; motion.Receive(At(10), 1000);
    motion.Receive(At(522), 1100); Expect(motion.Sample(1100), 522);
    motion.Receive(At(0), 1200); Expect(motion.Sample(1200), 0);
    motion.Receive(At(400, 400), 1300); Expect(motion.Sample(1300), 400, 400);
    motion.Receive(At(400, 400, 512), 1400); Expect(motion.Sample(1400), 400, 400, 512);
    motion.Receive(At(410, 410, 500), 3400); // Invisible gap: first fresh sample snaps.
    Expect(motion.Sample(3400), 410, 410, 500);
    motion.Reset(); assert(!motion.valid);
    motion.Receive(At(420), 3401); Expect(motion.Sample(3401), 420);
}
static void TestClockWrapAndIntegerBounds()
{
    Motion motion; motion.Receive(At(100), 0xFFFFFF00u);
    motion.Receive(At(170), 0xFFFFFFF0u);
    Expect(motion.Sample(0x13u), 135);
    Expect(motion.Sample(0x36u), 170);
    motion.Receive(At(180), 0x7C0u); // Exactly 2000ms since last receive.
    Expect(motion.Sample(0x7C0u), 180);
    const int lo = (std::numeric_limits<std::int32_t>::min)();
    const int hi = (std::numeric_limits<std::int32_t>::max)();
    motion.Receive(At(lo, lo, lo), 3000);
    motion.Receive(At(hi, hi, hi), 3001);
    Expect(motion.Sample(3001), hi, hi, hi);
    motion.Receive(At(hi - 70, hi - 140, hi - 210), 3100);
    Expect(motion.Sample(3135), hi - 35, hi - 70, hi - 105);
    // 32-bit clock discontinuities settle instead of predicting wildly.
    Expect(motion.Sample(3000), hi - 70, hi - 140, hi - 210);
}
int main()
{
    TestShortEaseAndStoppedTarget(); TestIrregularArrivalAndHeartbeats();
    TestResetGapAndLargeJumps(); TestClockWrapAndIntegerBounds();
    std::cout << "Allied cursor 70ms motion: continuity, stop, snap, reset and wrap passed\n";
}
