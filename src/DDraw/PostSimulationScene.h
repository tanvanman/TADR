#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Rendering input captured after an in-play simulation batch. The packet
// owns its inputs and is usable without a game-memory mapping.
namespace PostSimulationScene
{
    constexpr unsigned MaxRows=1024;
    constexpr unsigned MaxSortSlots=256*1024;

    struct View
    {
        uint32_t tick=0;
        int32_t cameraX=0,cameraZ=0;
        unsigned rowWidth=0,rows=0,featureRows=0;
    };

    struct HotUnit
    {
        uint16_t slot=0;
        int16_t feetZ=0;
        bool firstSweep=false;
        bool hasScript=false;
    };

    struct Visit
    {
        uint16_t slot=0;
        bool firstSweep=false;
        bool operator==(const Visit& other)const
        {
            return slot==other.slot && firstSweep==other.firstSweep;
        }
    };

    struct Packet
    {
        View view;
        std::vector<HotUnit> hotUnits;
        std::vector<Visit> stockVisits;
    };

    // The stock rows may run into the following row's storage. Start each
    // append at its own row base and preserve the resulting traversal order.
    // Refuse a frame for which the stock write would exceed the sort arena.
    // Code-Herder's Impure Patch tagpu_nodraw.c describes the two sweeps.
    inline bool DrawOrder(const Packet& packet,std::vector<Visit>& visits)
    {
        visits.clear();
        const auto& view=packet.view;
        if(!view.rowWidth || !view.rows || view.rows>MaxRows ||
            view.rowWidth>MaxSortSlots/view.rows || !view.featureRows || packet.hotUnits.size()>65535)return false;

        std::vector<unsigned> count(view.rows);
        std::vector<int> sorted(view.rowWidth*view.rows,-1);
        for(size_t i=0;i<packet.hotUnits.size();++i)
        {
            const auto& unit=packet.hotUnits[i];
            const auto row=(static_cast<int64_t>(unit.feetZ)-view.cameraZ)/16+16;
            if(row<0 || row>=view.rows)continue;
            const auto rowIndex=static_cast<unsigned>(row);
            const size_t index=static_cast<size_t>(rowIndex)*view.rowWidth+count[rowIndex];
            if(index>=sorted.size())return false;
            sorted[index]=static_cast<int>(i);
            ++count[rowIndex];
        }

        const int64_t first=static_cast<int64_t>(view.cameraZ)/16-16;
        const unsigned firstRow=static_cast<unsigned>((std::min<int64_t>)(view.rows,(std::max<int64_t>)(0,-first)));
        const unsigned lastRow=static_cast<unsigned>((std::min<int64_t>)(view.rows,(std::max<int64_t>)(0,static_cast<int64_t>(view.featureRows)-1-first)));
        for(bool firstSweep:{true,false})
        {
            const unsigned start=firstSweep?firstRow:0;
            const unsigned end=firstSweep?lastRow:view.rows;
            for(unsigned row=start;row<end;++row)
            {
                const size_t base=static_cast<size_t>(row)*view.rowWidth;
                for(unsigned col=0;col<count[row];++col)
                {
                    const int i=sorted[base+col];
                    if(i<0)return false;
                    const auto& unit=packet.hotUnits[i];
                    if(unit.hasScript && unit.firstSweep==firstSweep)
                        visits.push_back({unit.slot,firstSweep});
                }
            }
        }
        return true;
    }
}
