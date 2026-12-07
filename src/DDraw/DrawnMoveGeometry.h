#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <vector>

// No engine dependencies, so the tests run it natively.
namespace DrawnMoveGeometry
{
    struct Point { double x, y; };
    inline double DistanceSquared(Point a, Point b) {
        const double x = a.x-b.x, y = a.y-b.y;
        return x*x+y*y;
    }
    inline double Distance(Point a, Point b) { return std::sqrt(DistanceSquared(a,b)); }
    inline std::vector<Point> Resample(const std::vector<Point>& path, std::size_t count) {
        std::vector<Point> result;
        if (path.empty() || count == 0) return result;
        std::vector<double> lengths(path.size(), 0.0);
        for (std::size_t i=1; i<path.size(); ++i)
            lengths[i] = lengths[i-1] + std::sqrt(DistanceSquared(path[i-1],path[i]));
        const double total = lengths.back();
        std::size_t segment = 1;
        for (std::size_t i=0; i<count; ++i) {
            const double distance = total * (count == 1 ? 0.5 : double(i)/double(count-1));
            while (segment < path.size() && lengths[segment] <= distance) ++segment;
            if (segment == path.size()) { result.push_back(path.back()); continue; }
            const double span = lengths[segment]-lengths[segment-1];
            const double t = span > 0 ? (distance-lengths[segment-1])/span : 0;
            result.push_back({path[segment-1].x + t*(path[segment].x-path[segment-1].x),
                              path[segment-1].y + t*(path[segment].y-path[segment-1].y)});
        }
        return result;
    }
    inline Point Centroid(const std::vector<Point>& points) {
        Point c = {0,0};
        if (points.empty()) return c;
        for (const Point& p : points) { c.x += p.x; c.y += p.y; }
        c.x /= double(points.size()); c.y /= double(points.size());
        return c;
    }
    // Slot indices, nearest to the group's centre first (ties: lower index).
    inline std::vector<std::size_t> FillOrder(const std::vector<Point>& units, const std::vector<Point>& slots) {
        const Point centre = Centroid(units);
        std::vector<double> key(slots.size());
        for (std::size_t j=0; j<slots.size(); ++j) key[j] = DistanceSquared(centre,slots[j]);
        std::vector<std::size_t> order(slots.size());
        std::iota(order.begin(),order.end(),std::size_t(0));
        std::stable_sort(order.begin(),order.end(),[&](std::size_t a, std::size_t b) { return key[a] < key[b]; });
        return order;
    }
    // Cap on uncrossing pair checks (at least one pass), so a 1000-unit release
    // fits in one 30 fps frame.
    const std::size_t UncrossBudget = 1500000;
    const int MaxUncrossPasses = 16;
    // v is within 45 degrees of the line along t; a zero vector never is.
    inline bool AlignedWith(Point v, Point t) {
        const double along = v.x*t.x + v.y*t.y, across = v.x*t.y - v.y*t.x;
        return std::abs(across) < std::abs(along);
    }
    // tan(25 degrees): how far off straight ahead the line may sit.
    const double ColumnConeTan = 0.4663;
    // True for a single file with the line running on ahead of it: every unit pair
    // within 45 degrees of the long axis, every slot beyond the front unit, slots
    // spread 2x more along the axis than across, their centre within 25 degrees of
    // ahead. axisOut: unit vector from the file towards the line.
    inline bool ColumnMarch(const std::vector<Point>& units, const std::vector<Point>& slots, Point* axisOut=nullptr) {
        const std::size_t n = units.size();
        if (n < 2 || slots.size() != n) return false;
        const Point centre = Centroid(units), target = Centroid(slots);
        double sxx=0, syy=0, sxy=0;
        for (const Point& p : units) {
            const double x=p.x-centre.x, y=p.y-centre.y;
            sxx+=x*x; syy+=y*y; sxy+=x*y;
        }
        if (sxx+syy <= 0) return false;
        const double angle = 0.5*std::atan2(2*sxy, sxx-syy);
        Point axis = {std::cos(angle), std::sin(angle)};
        const Point ahead = {target.x-centre.x, target.y-centre.y};
        if (ahead.x*axis.x + ahead.y*axis.y < 0) { axis.x=-axis.x; axis.y=-axis.y; }
        const auto along = [&](Point p) { return (p.x-centre.x)*axis.x + (p.y-centre.y)*axis.y; };
        const auto across = [&](Point p) { return (p.x-centre.x)*axis.y - (p.y-centre.y)*axis.x; };
        double front = along(units[0]);
        for (const Point& p : units) front = (std::max)(front, along(p));
        double nearAlong=along(slots[0]), farAlong=nearAlong, low=across(slots[0]), high=low;
        for (const Point& p : slots) {
            nearAlong=(std::min)(nearAlong,along(p)); farAlong=(std::max)(farAlong,along(p));
            low=(std::min)(low,across(p)); high=(std::max)(high,across(p));
        }
        if (nearAlong <= front) return false;
        if (farAlong-nearAlong < 2*(high-low) || farAlong-nearAlong <= 0) return false;
        if (std::abs(across(target)) > ColumnConeTan*along(target)) return false;
        for (std::size_t i=0; i<n; ++i) for (std::size_t j=i+1; j<n; ++j)
            if (!AlignedWith({units[j].x-units[i].x, units[j].y-units[i].y}, axis)) return false;
        if (axisOut) *axisOut = axis;
        return true;
    }
    // result[unit] = slot. Slots nearest the group are filled first, each by its
    // nearest free unit; pairs then swap while that shortens travel (uncrossing,
    // capped). A ColumnMarch keeps file order instead: front unit, nearest slot.
    inline std::vector<std::size_t> Assign(const std::vector<Point>& units, const std::vector<Point>& slots) {
        if (units.size() != slots.size()) return {};
        const std::size_t n = units.size();
        std::vector<std::size_t> result(n, 0);
        Point axis = {0,0};
        if (ColumnMarch(units,slots,&axis)) {
            std::vector<std::size_t> unitOrder(n), slotOrder(n);
            std::iota(unitOrder.begin(),unitOrder.end(),std::size_t(0));
            std::iota(slotOrder.begin(),slotOrder.end(),std::size_t(0));
            const auto along = [&](Point p) { return p.x*axis.x + p.y*axis.y; };
            std::stable_sort(unitOrder.begin(),unitOrder.end(),[&](std::size_t a, std::size_t b) { return along(units[a]) > along(units[b]); });
            std::stable_sort(slotOrder.begin(),slotOrder.end(),[&](std::size_t a, std::size_t b) { return along(slots[a]) < along(slots[b]); });
            for (std::size_t k=0; k<n; ++k) result[unitOrder[k]] = slotOrder[k];
            return result;
        }
        std::vector<bool> taken(n, false);
        for (std::size_t slot : FillOrder(units,slots)) {
            double best = (std::numeric_limits<double>::max)();
            std::size_t chosen = 0;
            for (std::size_t i=0; i<n; ++i) {
                if (taken[i]) continue;
                const double cost = DistanceSquared(units[i],slots[slot]);
                if (cost < best) { best=cost; chosen=i; }
            }
            taken[chosen]=true;
            result[chosen]=slot;
        }
        if (n < 2) return result;
        const std::size_t pairs = n*(n-1)/2;
        const int passes = static_cast<int>((std::min)(std::size_t(MaxUncrossPasses),
            (std::max)(std::size_t(1), UncrossBudget/pairs)));
        for (int pass=0; pass<passes; ++pass) {
            bool changed=false;
            for (std::size_t i=0; i<n; ++i) for (std::size_t j=i+1; j<n; ++j) {
                const Point& a=slots[result[i]];
                const Point& b=slots[result[j]];
                const double oldCost=Distance(units[i],a)+Distance(units[j],b);
                const double newCost=Distance(units[i],b)+Distance(units[j],a);
                // Tie (units in a line): prefer equal trips. A looser tolerance would leave
                // nearly tied pairs crossed.
                const bool shorter=newCost+1e-6 < oldCost;
                const bool evener=!shorter && newCost <= oldCost+1e-9
                    && DistanceSquared(units[i],b)+DistanceSquared(units[j],a)+0.01
                       < DistanceSquared(units[i],a)+DistanceSquared(units[j],b);
                if (shorter || evener) { std::swap(result[i],result[j]); changed=true; }
            }
            if (!changed) break;
        }
        return result;
    }
    // Order of the per-unit commands: shortest trip first (ties: unit index).
    inline std::vector<std::size_t> DispatchOrder(const std::vector<Point>& units, const std::vector<Point>& slots,
        const std::vector<std::size_t>& assignment) {
        std::vector<std::size_t> order(units.size());
        std::iota(order.begin(),order.end(),std::size_t(0));
        if (assignment.size() != units.size()) return order;
        std::vector<double> trip(units.size());
        for (std::size_t i=0; i<units.size(); ++i) trip[i]=DistanceSquared(units[i],slots[assignment[i]]);
        std::stable_sort(order.begin(),order.end(),[&](std::size_t a, std::size_t b) { return trip[a] < trip[b]; });
        return order;
    }
}
