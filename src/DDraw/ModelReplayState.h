#pragma once
#include "config.h"
#ifndef TADR_MODEL_TEST
#include "tamem.h"
#endif
#include <Windows.h>
#include <vector>
#include <cstring>

// DrawObjectPicture overwrites the renderer's shared +10 composite, including
// its header. A caller suspended in an image observer may still be using it.
// Recovery must put that exact borrowed image back before the caller resumes.
namespace ModelReplayState
{
#ifndef TADR_MODEL_TEST
    constexpr size_t kObjectTimeVisibleOff = offsetof(Object3doStruct, TimeVisible);
    constexpr size_t kObjectOwnerOff       = offsetof(Object3doStruct, ThisUnit);
    constexpr size_t kObjectBodyImageOff   = offsetof(Object3doStruct, BodyImage);
    constexpr size_t kObjectShadowImageOff = offsetof(Object3doStruct, ShadowImage);
    constexpr size_t kUnitCloakedOff       = offsetof(UnitStruct, cIsCloaked);
    constexpr size_t kContextScratchOff    = offsetof(ModelDrawContext, scratch);
#else
    constexpr size_t kObjectTimeVisibleOff = 0x04;
    constexpr size_t kObjectOwnerOff       = 0x0C;
    constexpr size_t kObjectBodyImageOff   = 0x10;
    constexpr size_t kObjectShadowImageOff = 0x14;
    constexpr size_t kUnitCloakedOff       = 0x10E;
    constexpr size_t kContextScratchOff    = 0x10;
#endif
    #pragma pack(push,1)
    struct Frame {WORD width,height;SHORT x,y;BYTE key,compressed;WORD children;DWORD reserved;BYTE* pixels;BYTE* depth;};
    #pragma pack(pop)
    static_assert(sizeof(Frame)==24,"retail frame layout");
    inline bool Copy(void* destination,const void* source,size_t bytes)
    {__try{if(bytes)memcpy(destination,source,bytes);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
    inline bool ValidCachedSource(const void* object,const void* expected=nullptr,const BYTE* expectedPixels=nullptr)
    {
        Frame* frame=nullptr;Frame header={};const void* owner=nullptr;DWORD bytes=0;
        if(!object || !Copy(&frame,static_cast<const BYTE*>(object)+kObjectBodyImageOff,4) || !frame ||
            (expected && frame!=expected) || !Copy(&header,frame,sizeof(header)) ||
            !Copy(&owner,reinterpret_cast<const BYTE*>(frame)-8,4) || !Copy(&bytes,reinterpret_cast<const BYTE*>(frame)-4,4))return false;
        size_t area=static_cast<size_t>(header.width)*header.height;
        return owner==static_cast<const BYTE*>(object)+kObjectBodyImageOff && !header.compressed && !header.children &&
            area && area<=16*1024*1024 && header.pixels==reinterpret_cast<BYTE*>(frame+1) &&
            (!expectedPixels || header.pixels==expectedPixels) &&
            (!header.depth || header.depth==header.pixels+area) && bytes>=32+area*(header.depth?2:1);
    }
    inline bool FitsCachedBlock(const Frame* frame,int width,int height)
    {
        DWORD bytes=0;if(width<=0 || height<=0 || width>8192 || height>8192 || !frame || !Copy(&bytes,reinterpret_cast<const BYTE*>(frame)-4,4))return false;
        return 32ull+static_cast<unsigned long long>(width)*height*2<=bytes;
    }
    inline bool DropInvalidCachedSource(void* object)
    {
        Frame* frame=nullptr;if(!object || !Copy(&frame,static_cast<BYTE*>(object)+kObjectBodyImageOff,4) || !frame || ValidCachedSource(object))return false;
        // Drop handles, never edit or free a block now owned by another object.
        // The engine recreates its body cache on the next ordinary cache pass.
        // 45894D increments this render counter after the guarded call returns;
        // -1 becomes 0, which schedules the cache build even for unlit objects.
        Frame* empty=nullptr;int rebuild=-1;return Copy(static_cast<BYTE*>(object)+kObjectBodyImageOff,&empty,4) && Copy(static_cast<BYTE*>(object)+kObjectShadowImageOff,&empty,4) && Copy(static_cast<BYTE*>(object)+kObjectTimeVisibleOff,&rebuild,4);
    }
    struct OpaqueBody
    {
        BYTE* address=nullptr;WORD flags=0;bool changed=false;
        bool Begin(const void* object)
        {
            BYTE* owner=nullptr;
            if(!object || !Copy(&owner,static_cast<const BYTE*>(object)+kObjectOwnerOff,4) || !owner)return false;
            address=owner+kUnitCloakedOff;if(!Copy(&flags,address,2))return false;
            changed=(flags&4)!=0;WORD opaque=flags&~4;
            return !changed || Copy(address,&opaque,2);
        }
        bool Restore(){return !changed || Copy(address,&flags,2);}
    };
    struct Snapshot
    {
        Frame* address=nullptr;Frame header={};std::vector<BYTE> pixels,depth;
        bool Save(const void* renderer)
        {
            address=nullptr;
            Frame* frame=nullptr;
            return renderer && Copy(&frame,static_cast<const BYTE*>(renderer)+kContextScratchOff,4) && SaveFrame(frame);
        }
        bool SaveFrame(Frame* frame)
        {
            address=frame;if(!address || !Copy(&header,address,sizeof(header)))return false;
            size_t area=static_cast<size_t>(header.width)*header.height;
            if(header.compressed || header.children || header.width>8192 || header.height>8192 || area>16*1024*1024 || (area && !header.pixels))return false;
            pixels.resize(area);depth.resize(header.depth?area:0);
            return Copy(pixels.data(),header.pixels,area) && Copy(depth.data(),header.depth,depth.size());
        }
        bool Restore()
        {
            // Restore the original pointers' bytes, then the header. Recovery
            // may have changed dimensions/hotspot/key while borrowing them.
            return address && Copy(header.pixels,pixels.data(),pixels.size()) &&
                Copy(header.depth,depth.data(),depth.size()) && Copy(address,&header,sizeof(header));
        }
    };
}
