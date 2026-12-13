#include "../DrawnMoveGeometry.h"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <random>
#include <set>
using namespace DrawnMoveGeometry;
bool near(double a,double b) { return std::abs(a-b)<1e-8; }
void expect(Point p,double x,double y) { assert(near(p.x,x) && near(p.y,y)); }
double Cross(Point o,Point a,Point b) { return (a.x-o.x)*(b.y-o.y)-(a.y-o.y)*(b.x-o.x); }
// Proper segment crossing; shared endpoints don't count.
bool Crosses(Point a1,Point a2,Point b1,Point b2) {
    const double d1=Cross(b1,b2,a1), d2=Cross(b1,b2,a2), d3=Cross(a1,a2,b1), d4=Cross(a1,a2,b2);
    return ((d1>0&&d2<0)||(d1<0&&d2>0)) && ((d3>0&&d4<0)||(d3<0&&d4>0));
}
std::size_t Crossings(const std::vector<Point>& u,const std::vector<Point>& s,const std::vector<std::size_t>& a) {
    std::size_t count=0;
    for (std::size_t i=0;i<u.size();++i) for (std::size_t j=i+1;j<u.size();++j)
        if (Crosses(u[i],s[a[i]],u[j],s[a[j]])) ++count;
    return count;
}
double Travel(const std::vector<Point>& u,const std::vector<Point>& s,const std::vector<std::size_t>& a) {
    double total=0;
    for (std::size_t i=0;i<u.size();++i) total+=Distance(u[i],s[a[i]]);
    return total;
}
// The first version's assignment, kept as a baseline.
std::vector<std::size_t> OldAssign(const std::vector<Point>& units,const std::vector<Point>& slots) {
    std::vector<std::size_t> result;
    std::vector<bool> used(slots.size(),false);
    for (const Point& unit : units) {
        double best=1e300; std::size_t chosen=0;
        for (std::size_t j=0;j<slots.size();++j) {
            const double cost=DistanceSquared(unit,slots[j]);
            if (!used[j] && cost<best) { best=cost; chosen=j; }
        }
        used[chosen]=true; result.push_back(chosen);
    }
    for (int pass=0;pass<2;++pass) {
        bool changed=false;
        for (std::size_t i=0;i<units.size();++i) for (std::size_t j=i+1;j<units.size();++j) {
            const double o=DistanceSquared(units[i],slots[result[i]])+DistanceSquared(units[j],slots[result[j]]);
            const double n=DistanceSquared(units[i],slots[result[j]])+DistanceSquared(units[j],slots[result[i]]);
            if (n+0.01<o) { std::swap(result[i],result[j]); changed=true; }
        }
        if (!changed) break;
    }
    return result;
}
bool IsPermutation(const std::vector<std::size_t>& a,std::size_t n) {
    return a.size()==n && std::set<std::size_t>(a.begin(),a.end()).size()==n
        && std::all_of(a.begin(),a.end(),[n](std::size_t v){return v<n;});
}
int main() {
    // Resample: equal spacing along the path.
    assert(Resample({},10).empty());
    assert(Resample({{0,0}},0).empty());
    auto straight=Resample({{0,0},{120,0}},5);
    for (std::size_t i=0;i<straight.size();++i) expect(straight[i],i*30.0,0);
    expect(Resample({{0,0},{100,0}},1)[0],50,0);
    auto corner=Resample({{0,0},{60,0},{60,40}},6);
    expect(corner[0],0,0); expect(corner[1],20,0); expect(corner[3],60,0); expect(corner[4],60,20); expect(corner[5],60,40);
    auto duplicate=Resample({{3,7},{3,7},{3,7}},7);
    for (auto p:duplicate) expect(p,3,7);
    auto trailing=Resample({{0,0},{0,0},{100,0},{100,0}},3);
    expect(trailing[0],0,0); expect(trailing[1],50,0); expect(trailing[2],100,0);
    auto reversed=Resample({{120,0},{0,0}},5);
    for (std::size_t i=0;i<5;++i) expect(reversed[i],straight[4-i].x,0);

    // Assign: basic contract.
    assert(Assign({{0,0}},{}).empty());
    assert(Assign({},{}).empty());
    assert((Assign({{5,5}},{{9,9}})==std::vector<std::size_t>{0}));
    auto crossing=Assign({{100,0},{0,0}},{{0,100},{100,100}});
    assert(crossing[0]==1 && crossing[1]==0);
    auto improved=Assign({{40,0},{0,0}},{{0,0},{100,0}});
    assert(improved[0]==1 && improved[1]==0);

    // A line across: left/right order is kept.
    {
        std::vector<Point> u={{100,100},{150,100},{200,100}};
        std::vector<Point> s={{172,268},{272,268},{372,268}};
        auto a=Assign(u,s);
        assert((a==std::vector<std::size_t>{0,1,2}));
        // Same result whichever way the line was drawn.
        std::vector<Point> r(s.rbegin(),s.rend());
        auto b=Assign(u,r);
        assert((b==std::vector<std::size_t>{2,1,0}));
        auto order=DispatchOrder(u,s,a);
        assert((order==std::vector<std::size_t>{0,1,2}));
    }
    // A line ahead of a column: front unit nearest, rear unit farthest.
    {
        std::vector<Point> u={{100,300},{100,340},{100,380}};   // unit 0 in front
        std::vector<Point> s={{172,268},{172,168},{172,68}};
        auto a=Assign(u,s);
        assert((a==std::vector<std::size_t>{0,1,2}));          // front -> nearest, rear -> farthest
        assert(DispatchOrder(u,s,a).front()==0);                // nearest position ordered first
        for (Point& p : s) p.x=100;                             // the line straight up the column's axis
        assert((Assign(u,s)==std::vector<std::size_t>{0,1,2}));
        // Exactly collinear (a tie): still front to nearest.
        std::vector<Point> cu={{0,0},{0,10},{0,20}};
        std::vector<Point> cs={{0,-100},{0,-110},{0,-120}};
        assert((Assign(cu,cs)==std::vector<std::size_t>{0,1,2}));
        // A rough column and a slightly slanted stroke.
        std::vector<Point> wu={{103,300},{98,341},{101,379},{96,420}};
        std::vector<Point> ws={{110,262},{116,202},{122,142},{128,82}};
        assert((Assign(wu,ws)==std::vector<std::size_t>{0,1,2,3}));
        assert(ColumnMarch(wu,ws));
    }
    // Each condition alone turns the march off.
    {
        // Reference: a vertical file, line ahead.
        std::vector<Point> u={{100,300},{100,340},{100,380}};
        std::vector<Point> s={{100,260},{100,180},{100,100}};
        Point axis={0,0};
        assert(ColumnMarch(u,s,&axis) && near(axis.x,0) && near(axis.y,-1));
        // two units side by side (no single file)
        assert(!ColumnMarch({{100,300},{130,300},{100,360}},s));
        // stacked units count as side by side
        assert(!ColumnMarch({{100,300},{100,300},{100,380}},s));
        // a slot level with or behind the front unit
        assert(!ColumnMarch(u,{{100,300},{100,220},{100,140}}));
        assert(ColumnMarch(u,{{100,299},{100,220},{100,140}}));
        // the line across the file's path, far ahead (a wall): not along the axis
        assert(!ColumnMarch(u,{{40,-900},{100,-900},{160,-900}}));
        // along the axis but more than 27 degrees off it
        assert(!ColumnMarch(u,{{100,200},{160,100},{220,0}}));
        // parallel to the axis but far to one side (cone: 25 degrees from straight ahead)
        assert(!ColumnMarch(u,{{300,200},{300,140},{300,80}}));
        assert(ColumnMarch(u,{{180,200},{180,140},{180,80}}));
        // fewer than two units, or a slot count that does not match
        assert(!ColumnMarch({{1,1}},{{1,-50}}));
        assert(!ColumnMarch(u,{{100,200},{100,100}}));
        // all slots on one point (no line)
        assert(!ColumnMarch(u,{{100,100},{100,100},{100,100}}));
        // two units side by side facing a line ahead of one of them still uncross
        std::vector<Point> su={{-5,0},{5,0}};
        std::vector<Point> ss={{1,10},{-1,20}};
        assert(!ColumnMarch(su,ss));
        assert((Assign(su,ss)==std::vector<std::size_t>{1,0}));
        assert(Crossings(su,ss,Assign(su,ss))==0);
        // a column walking to a wall across its path
        std::vector<Point> cu={{0,0},{0,40},{0,80}};
        std::vector<Point> cs={{-60,-100},{0,-100},{60,-100}};
        assert(!ColumnMarch(cu,cs));
        assert(Crossings(cu,cs,Assign(cu,cs))==0);
    }
    // Positions recorded in game: only the real single files may march.
    {
        struct Case { const char* name; std::vector<Point> units, path; bool march; };
        const Case cases[]={
            {"F1 3x2 block, line ahead along its length",
             {{596,10588},{656,10588},{716,10588},{596,10648},{656,10648},{716,10648}}, {{1426,10488},{1926,10488}}, false},
            {"F3 loose blob after a group move",
             {{608,10464},{657,10479},{657,10512},{640,10544},{512,10497},{704,10464}}, {{1426,10558},{1926,10558}}, false},
            {"left-run megamap blob",
             {{673,10480},{622,10480},{608,10511},{632,10512},{642,10453},{577,10479}}, {{1520,9344},{2528,9344}}, false},
            {"V1 horizontal row, vertical line (wall across)",
             {{1775,10655},{1680,10657},{1442,10673},{1376,10656},{1871,10655},{1616,10672}}, {{1676,10758},{1676,11058}}, false},
            {"F2 row left by F1, curve running on to the west",
             {{1728,10496},{1519,10497},{1424,10496},{1919,10497},{1824,10496},{1632,10496}},
             {{626,10508},{776,10438},{926,10438},{1076,10508}}, true},
            {"R2 row, line drawn right to left further along it",
             {{705,10511},{784,10511},{945,10511},{1023,10512},{625,10511},{864,10512}}, {{1876,10658},{1376,10658}}, true},
            {"V2 column, line straight away from it",
             {{1680,10880},{1680,10767},{1681,10991},{1679,11056},{1681,10944},{1679,10819}}, {{1676,10708},{1676,10408}}, true},
        };
        for (const Case& c : cases) {
            const auto slots=Resample(c.path,c.units.size());
            const auto a=Assign(c.units,slots);
            const bool march=ColumnMarch(c.units,slots);
            if (march!=c.march) { std::cerr << c.name << ": march=" << march << std::endl; assert(false); }
            assert(IsPermutation(a,c.units.size()));
            if (!c.march) assert(Crossings(c.units,slots,a)==0);
            else {
                // the unit nearest the line takes the nearest slot, and so on
                Point axis={0,0}; ColumnMarch(c.units,slots,&axis);
                for (std::size_t i=0;i<c.units.size();++i) for (std::size_t j=0;j<c.units.size();++j) {
                    const double ui=c.units[i].x*axis.x+c.units[i].y*axis.y, uj=c.units[j].x*axis.x+c.units[j].y*axis.y;
                    const double si=slots[a[i]].x*axis.x+slots[a[i]].y*axis.y, sj=slots[a[j]].x*axis.x+slots[a[j]].y*axis.y;
                    if (ui>uj) assert(si<sj);
                }
            }
        }
    }
    assert(!AlignedWith({0,0},{1,0}) && !AlignedWith({1,0},{0,0}));
    assert(AlignedWith({1,0.9},{1,0}) && !AlignedWith({1,1.1},{1,0}) && AlignedWith({-1,0.5},{1,0}));
    // The nearest slot goes to a nearby unit, not one across the group.
    {
        std::vector<Point> u,s;
        for (int i=0;i<10;++i) u.push_back({double(i%5)*30,double(i/5)*30});      // 5x2 blob
        for (int i=0;i<10;++i) s.push_back({500,-170.0+i*40});                        // wall to the right
        auto a=Assign(u,s);
        std::size_t nearestSlot=0;
        for (std::size_t j=0;j<s.size();++j) if (Distance(Centroid(u),s[j])<Distance(Centroid(u),s[nearestSlot])) nearestSlot=j;
        std::size_t holder=0; for (std::size_t i=0;i<u.size();++i) if (a[i]==nearestSlot) holder=i;
        std::size_t closer=0;      // units closer to that slot than its holder
        for (std::size_t i=0;i<u.size();++i) if (Distance(u[i],s[nearestSlot])<Distance(u[holder],s[nearestSlot])) ++closer;
        assert(closer<4);          // one of the units nearest to it, not one from the far side
        assert(Crossings(u,s,a)==0);
    }

    // Random: valid, deterministic, no crossings, less travel than the baseline.
    std::mt19937 rng(712);
    std::uniform_real_distribution<double> coord(0,8000);
    std::size_t oldCrossings=0,newCrossings=0,marches=0;
    double oldTravel=0,newTravel=0;
    for (int trial=0;trial<300;++trial) {
        const int n=2+trial%60;
        std::vector<Point> units,slots;
        const double ox=coord(rng),oy=coord(rng);
        for(int i=0;i<n;++i) units.push_back({ox+coord(rng)/16,oy+coord(rng)/16});      // a group
        std::vector<Point> stroke={{coord(rng),coord(rng)},{coord(rng),coord(rng)},{coord(rng),coord(rng)}};
        slots=Resample(stroke,n);                                                        // a drawn line
        auto assigned=Assign(units,slots);
        assert(IsPermutation(assigned,n));
        assert(assigned==Assign(units,slots));
        auto order=DispatchOrder(units,slots,assigned);
        assert(IsPermutation(order,n));
        for (std::size_t k=1;k<order.size();++k)
            assert(DistanceSquared(units[order[k-1]],slots[assigned[order[k-1]]])
                <= DistanceSquared(units[order[k]],slots[assigned[order[k]]]));
        if (ColumnMarch(units,slots)) ++marches;
        else newCrossings+=Crossings(units,slots,assigned);
        auto old=OldAssign(units,slots);
        oldCrossings+=Crossings(units,slots,old);
        newTravel+=Travel(units,slots,assigned); oldTravel+=Travel(units,slots,old);
    }
    std::cout << "random groups (300): crossing paths old=" << oldCrossings << " new=" << newCrossings
              << " outside column marches (" << marches << " of 300 were marches)"
              << ", total travel old=" << long(oldTravel) << " new=" << long(newTravel) << std::endl;
    assert(newCrossings==0);
    assert(newTravel<=oldTravel);
    // Random files: a line ahead marches in order; across or beside, no crossings.
    {
        std::uniform_real_distribution<double> jit(-6,6), turn(0,6.283185307), gap(40,90);
        int fired=0;
        for (int trial=0;trial<300;++trial) {
            const int n=2+trial%20;
            const double a=turn(rng), dx=std::cos(a), dy=std::sin(a);
            std::vector<Point> u; double at=0;
            for (int i=0;i<n;++i) { at+=gap(rng); u.push_back({4000+dx*at-dy*jit(rng), 4000+dy*at+dx*jit(rng)}); }
            const double s0=at+120, s1=s0+60*n;
            const auto ahead=Resample({{4000+dx*s0,4000+dy*s0},{4000+dx*s1,4000+dy*s1}},n);
            Point axis={0,0};
            if (ColumnMarch(u,ahead,&axis)) {
                ++fired;
                const auto r=Assign(u,ahead);
                for (int i=1;i<n;++i) assert(r[i]<r[i-1]);          // unit n-1 is the front: it takes slot 0
            }
            const double mx=(s0+s1)/2, half=30*n;
            const auto across=Resample({{4000+dx*mx-dy*half,4000+dy*mx+dx*half},{4000+dx*mx+dy*half,4000+dy*mx-dx*half}},n);
            assert(!ColumnMarch(u,across));
            assert(Crossings(u,across,Assign(u,across))==0);
        }
        std::cout << "random single files (300): the march rule fired " << fired << " times" << std::endl;
        assert(fired>=270);
    }
    // Very large selections still return a valid permutation.
    for (int n : {500,1500}) {
        std::vector<Point> units,slots;
        for(int i=0;i<n;++i) { units.push_back({coord(rng),coord(rng)}); slots.push_back({coord(rng),coord(rng)}); }
        assert(IsPermutation(Assign(units,slots),n));
    }
    std::cout << "Drawn move geometry tests passed\n";
}
