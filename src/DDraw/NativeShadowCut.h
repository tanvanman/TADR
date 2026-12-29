#pragma once
#include "ModelReplayState.h"
#include <algorithm>
#include <cstdint>
namespace NativeShadowCut
{
    using Frame=ModelReplayState::Frame;
    inline bool Cut(const Frame* source,Frame* destination,int x,int y)
    {
        Frame s={},d={};const Frame* linked=nullptr;const void* owner=nullptr;DWORD bytes=0;
        if(!ModelReplayState::Copy(&s,source,sizeof(s)) || !ModelReplayState::Copy(&d,destination,sizeof(d)) ||
            s.compressed || s.children || s.pixels!=reinterpret_cast<const BYTE*>(source+1) || !s.width || !s.height || static_cast<uint64_t>(s.width)*s.height>16*1024*1024 ||
            d.compressed || d.children || d.pixels!=reinterpret_cast<BYTE*>(destination+1) || !d.depth || d.depth<=d.pixels ||
            reinterpret_cast<uintptr_t>(d.depth)-reinterpret_cast<uintptr_t>(d.pixels)>16*1024*1024 ||
            static_cast<uint64_t>(d.width)*d.height>reinterpret_cast<uintptr_t>(d.depth)-reinterpret_cast<uintptr_t>(d.pixels))return false;
        if(!ModelReplayState::Copy(&owner,reinterpret_cast<const BYTE*>(source)-8,4) || !ModelReplayState::Copy(&bytes,reinterpret_cast<const BYTE*>(source)-4,4) ||
            !owner || !ModelReplayState::Copy(&linked,owner,4) || linked!=source || bytes<32ull+static_cast<uint64_t>(s.width)*s.height)return false;
        int64_t dx=static_cast<int64_t>(x)+s.x-d.x,dy=static_cast<int64_t>(d.y)-s.y-y;
        int64_t sx=(std::max)(int64_t(0),dx),tx=(std::max)(int64_t(0),-dx),sy=(std::max)(int64_t(0),-dy),ty=(std::max)(int64_t(0),dy);
        int64_t width=(std::min)(s.width-sx,d.width-tx),height=(std::min)(s.height-sy,d.height-ty);
        if(width<=0 || height<=0)return true;
        __try
        {
            for(int64_t row=0;row<height;++row)for(int64_t col=0;col<width;++col)
                if(s.pixels[(sy+row)*s.width+sx+col]!=s.key)d.pixels[(ty+row)*d.width+tx+col]=d.key;
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
}
