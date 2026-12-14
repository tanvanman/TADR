#include "../BuildRectangleGeometry.h"

#include <cassert>
#include <climits>
#include <cstdlib>
#include <iostream>
#include <set>
#include <utility>

using BuildRectangleGeometry::Generate;
using BuildRectangleGeometry::Point;

namespace
{
    void ExpectOrder(const std::vector<Point>& actual, const std::vector<Point>& expected)
    {
        assert(actual.size() == expected.size());
        for (std::size_t i = 0; i < actual.size(); ++i)
        {
            assert(actual[i].x == expected[i].x);
            assert(actual[i].y == expected[i].y);
        }
    }

    void ExpectGrid(const std::vector<Point>& points, const std::vector<int>& xs,
        const std::vector<int>& ys)
    {
        std::set<std::pair<int, int>> expected;
        for (int x : xs)
            for (int y : ys) expected.insert(std::make_pair(x, y));
        std::set<std::pair<int, int>> actual;
        for (const Point& point : points) actual.insert(std::make_pair(point.x, point.y));
        assert(points.size() == actual.size());
        assert(actual == expected);
    }

    void ExpectAdjacent(const std::vector<Point>& points, int stepX, int stepY)
    {
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            const int dx = std::abs(points[i].x - points[i - 1].x);
            const int dy = std::abs(points[i].y - points[i - 1].y);
            assert((dx == stepX && dy == 0) || (dx == 0 && dy == stepY));
        }
    }

    void TestAllDragQuadrants()
    {
        std::vector<Point> points;
        // Unequal footprints with one square of spacing. The first row always
        // starts at the click and runs horizontally in the drag direction.
        for (int directionX : {-1, 1})
        {
            for (int directionY : {-1, 1})
            {
                const int midX = 160 + directionX * 48;
                const int endX = 160 + directionX * 96;
                const int midY = 320 + directionY * 64;
                const int endY = 320 + directionY * 128;
                assert(Generate(160, 320, endX, endY, 2, 3, 1, 999, points));
                ExpectOrder(points, {{160,320}, {midX,320}, {endX,320},
                                     {endX,midY}, {midX,midY}, {160,midY},
                                     {160,endY}, {midX,endY}, {endX,endY}});
            }
        }

        // An even row count changes the last corner, never the first one.
        assert(Generate(0, 0, 64, 32, 2, 2, 0, 999, points));
        ExpectOrder(points, {{0,0}, {32,0}, {64,0}, {64,32}, {32,32}, {0,32}});

        // Discard partial steps at the moving end, even when dragging up-left.
        assert(Generate(101, 203, 0, 40, 2, 3, 1, 999, points));
        ExpectOrder(points, {{101,203}, {53,203}, {5,203},
                             {5,139}, {53,139}, {101,139},
                             {101,75}, {53,75}, {5,75}});
    }

    void TestDegenerateRectangles()
    {
        std::vector<Point> points;
        assert(Generate(96, 0, 0, 0, 2, 3, 0, 999, points));
        ExpectOrder(points, {{96,0}, {64,0}, {32,0}, {0,0}});
        assert(Generate(0, 0, 96, 0, 2, 3, 0, 999, points));
        ExpectOrder(points, {{0,0}, {32,0}, {64,0}, {96,0}});
        assert(Generate(0, 96, 0, 0, 3, 2, 0, 999, points));
        ExpectOrder(points, {{0,96}, {0,64}, {0,32}, {0,0}});
        assert(Generate(0, 0, 0, 96, 3, 2, 0, 999, points));
        ExpectOrder(points, {{0,0}, {0,32}, {0,64}, {0,96}});
        assert(Generate(17, 29, 17, 29, 2, 3, 0, 1, points));
        ExpectOrder(points, {{17,29}});
        assert(Generate(17, 29, 48, 76, 2, 3, 0, 1, points));
        ExpectOrder(points, {{17,29}});
    }

    void TestSpacingAndFootprints()
    {
        std::vector<Point> points;
        assert(Generate(0, 0, 160, 160, 2, 3, 0, 999, points));
        ExpectGrid(points, {0,32,64,96,128,160}, {0,48,96,144});
        ExpectAdjacent(points, 32, 48);
        assert(Generate(0, 0, 160, 160, 2, 3, 1, 999, points));
        ExpectGrid(points, {0,48,96,144}, {0,64,128});
        ExpectAdjacent(points, 48, 64);
        assert(Generate(0, 0, 160, 160, 2, 3, 10, 999, points));
        ExpectOrder(points, {{0,0}});
        assert(Generate(0, 0, 64, 160, 1, 4, 2, 999, points));
        ExpectGrid(points, {0,48}, {0,96});
        ExpectAdjacent(points, 48, 96);
    }

    void TestCapacityAndInvalidInputs()
    {
        std::vector<Point> points;
        assert(Generate(0, 0, 64, 64, 2, 2, 0, 9, points));
        assert(points.size() == 9);
        assert(!Generate(0, 0, 64, 64, 2, 2, 0, 8, points));
        assert(points.empty());
        assert(Generate(0, 0, 998 * 16, 0, 1, 1, 0, 999, points));
        assert(points.size() == 999);
        assert(!Generate(0, 0, 999 * 16, 0, 1, 1, 0, 999, points));
        assert(points.empty());
        assert(!Generate(0, 0, 31 * 16, 31 * 16, 1, 1, 0, 999, points));
        assert(points.empty());
        const int invalid[][4] = {
            {0, 2, 0, 999}, {-1, 2, 0, 999}, {2, 0, 0, 999},
            {2, -1, 0, 999}, {2, 2, -1, 999}, {2, 2, 0, 0}, {2, 2, 0, -1}
        };
        for (const auto& values : invalid)
        {
            points.push_back({1,2});
            assert(!Generate(0, 0, 0, 0, values[0], values[1], values[2],
                values[3], points));
            assert(points.empty());
        }
    }

    void TestCoordinateExtremes()
    {
        std::vector<Point> points;
        assert(!Generate(INT_MIN, INT_MIN, INT_MAX, INT_MAX, 1, 1, 0, 999, points));
        assert(points.empty());
        assert(Generate(INT_MIN, INT_MIN, INT_MAX, INT_MAX, INT_MAX, INT_MAX,
            INT_MAX, 1, points));
        ExpectOrder(points, {{INT_MIN,INT_MIN}});
        assert(Generate(INT_MAX - 100, INT_MIN, INT_MAX, INT_MIN + 47,
            2, 3, 0, 999, points));
        ExpectGrid(points, {INT_MAX-100, INT_MAX-68, INT_MAX-36, INT_MAX-4}, {INT_MIN});
    }
}

int main()
{
    TestAllDragQuadrants();
    TestDegenerateRectangles();
    TestSpacingAndFootprints();
    TestCapacityAndInvalidInputs();
    TestCoordinateExtremes();
    std::cout << "Rectangle build geometry tests passed\n";
}
