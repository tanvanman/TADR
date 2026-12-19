#pragma once

#include <cstdint>
#include <vector>

namespace BuildRectangleGeometry
{
    struct Point
    {
        int x;
        int y;
    };

    // Queue the first corner first. Follow the drag across the first horizontal
    // row, then alternate direction to start each row beside the previous one.
    // The caller reserves its own sentinel slot outside this capacity.
    inline bool Generate(int startX, int startY, int endX, int endY,
        int footprintX, int footprintY, int spacing,
        int capacity, std::vector<Point>& points)
    {
        points.clear();
        if (footprintX <= 0 || footprintY <= 0 || spacing < 0 || capacity <= 0)
            return false;

        using Coordinate = std::int64_t;
        const Coordinate deltaX = Coordinate(endX) - startX;
        const Coordinate deltaY = Coordinate(endY) - startY;
        const Coordinate stepX = (Coordinate(footprintX) + spacing) * 16;
        const Coordinate stepY = (Coordinate(footprintY) + spacing) * 16;
        const Coordinate columns = (deltaX < 0 ? -deltaX : deltaX) / stepX + 1;
        const Coordinate rows = (deltaY < 0 ? -deltaY : deltaY) / stepY + 1;
        // Reject the entire rectangle, so previews and orders describe the
        // same complete shape. Division also avoids multiplying large counts.
        if (columns > capacity || rows > capacity || columns > capacity / rows)
            return false;

        const Coordinate incrementX = deltaX < 0 ? -stepX : stepX;
        const Coordinate incrementY = deltaY < 0 ? -stepY : stepY;

        points.reserve(static_cast<std::size_t>(columns * rows));
        for (Coordinate row = 0; row < rows; ++row)
        {
            const Coordinate y = startY + row * incrementY;
            for (Coordinate column = 0; column < columns; ++column)
            {
                const Coordinate offset = row % 2 == 0 ? column : columns - 1 - column;
                const Coordinate x = startX + offset * incrementX;
                points.push_back({static_cast<int>(x), static_cast<int>(y)});
            }
        }
        return true;
    }
}
