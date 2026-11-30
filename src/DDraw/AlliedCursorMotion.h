#pragma once

#include "AlliedCursorProtocol.h"
#include <cstdint>

// Presentation state only: protocol coordinates and packet timing stay intact.
// A new sample starts a short ease from the point currently being displayed.
// There is no interpolation buffer and no prediction beyond the latest sample.
namespace AlliedCursorMotion
{
    using AlliedCursorProtocol::Point;
    const std::uint32_t EaseMs = 70;
    const std::int64_t SnapDistance = 512;

    inline bool FarApart(const Point& a, const Point& b)
    {
        const std::int64_t dx = static_cast<std::int64_t>(a.x) - b.x;
        const std::int64_t dy = static_cast<std::int64_t>(a.y) - b.y;
        const std::int64_t dz = static_cast<std::int64_t>(a.z) - b.z;
        // Check each axis before squaring, including for arbitrary int32 input.
        if (dx <= -SnapDistance || dx >= SnapDistance
            || dy <= -SnapDistance || dy >= SnapDistance
            || dz <= -SnapDistance || dz >= SnapDistance) return true;
        return dx * dx + dy * dy + dz * dz >= SnapDistance * SnapDistance;
    }

    inline std::int32_t Between(std::int32_t from, std::int32_t to, std::uint32_t elapsed)
    {
        const std::int64_t delta = static_cast<std::int64_t>(to) - from;
        return static_cast<std::int32_t>(from + delta * elapsed / EaseMs);
    }

    struct Motion
    {
        Point origin, target;
        std::uint32_t startedAt = 0, receivedAt = 0;
        bool valid = false;

        void Reset() { *this = Motion(); }

        Point Sample(std::uint32_t now) const
        {
            if (!valid) return {};
            const std::uint32_t elapsed = now - startedAt;
            if (elapsed >= EaseMs) return target;
            Point point;
            point.x = Between(origin.x, target.x, elapsed);
            point.y = Between(origin.y, target.y, elapsed);
            point.z = Between(origin.z, target.z, elapsed);
            return point;
        }

        void Receive(const Point& next, std::uint32_t now)
        {
            const Point current = Sample(now);
            const bool snap = !valid || now - receivedAt >= AlliedCursorProtocol::VisibleMs
                || FarApart(current, next);
            if (snap)
            {
                origin = target = next;
                startedAt = now;
            }
            else if (!AlliedCursorProtocol::Same(target, next))
            {
                origin = current;
                target = next;
                startedAt = now;
            }
            // A same-position heartbeat must not restart an unfinished ease.
            receivedAt = now;
            valid = true;
        }
    };
}
