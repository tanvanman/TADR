#pragma once
#include <Windows.h>
#include <algorithm>
#include <cstdint>
#include <climits>

namespace NativeStockDraws
{
    struct PolygonFootprint {RECT rect={};bool wide=false,arithmeticRisk=false;};
    struct PolygonProfile {uint64_t wide=0,offscreen=0,conservative=0;};
    inline PolygonProfile& PolygonStatistics(){static PolygonProfile value;return value;}
    // Half-open clip. The caller protects pointer reads with its existing SEH
    // guard. Stock polygon kernels first reject disjoint bounds, then clip their
    // scanlines. Large offscreen coordinates do not invalidate a native frame.
    inline int PolygonBounds(const LONG* points,int count,const RECT& clip,PolygonFootprint& out)
    {
        out=PolygonFootprint();if(count<0 || count>4096 || (count && !points))return -1;
        if(!count || clip.left>=clip.right || clip.top>=clip.bottom)return 0;
        int64_t left=LONG_MAX,top=LONG_MAX,right=LONG_MIN,bottom=LONG_MIN;
        for(int n=0;n<count;++n)
        {
            int64_t x=points[n*2],y=points[n*2+1];
            out.wide=out.wide || x< -16384 || x>16384 || y< -16384 || y>16384;
            left=(std::min)(left,x);top=(std::min)(top,y);right=(std::max)(right,x);bottom=(std::max)(bottom,y);
        }
        int64_t l=(std::max)(left-1,static_cast<int64_t>(clip.left)),t=(std::max)(top-1,static_cast<int64_t>(clip.top));
        int64_t r=(std::min)(right+2,static_cast<int64_t>(clip.right)),b=(std::min)(bottom+2,static_cast<int64_t>(clip.bottom));
        if(l>=r || t>=b)return 0;
        // Retail scan conversion uses signed16.16 edge arithmetic. Do not infer
        // a narrow footprint when an intermediate can wrap. A clipped row band
        // (or the whole clip for unsafe Y) safely includes such stock writes.
        bool xRisk=left< -32768 || right>32767 || right-left>32767;
        bool yRisk=top< -32768 || bottom>32767 || bottom-top>32767;
        out.arithmeticRisk=xRisk || yRisk;
        if(xRisk){l=clip.left;r=clip.right;}
        if(yRisk){l=clip.left;r=clip.right;t=clip.top;b=clip.bottom;}
        out.rect={static_cast<LONG>(l),static_cast<LONG>(t),static_cast<LONG>(r),static_cast<LONG>(b)};return 1;
    }
}
