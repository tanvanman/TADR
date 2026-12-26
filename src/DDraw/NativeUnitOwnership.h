#pragma once
#include <Windows.h>
#include <cstdint>

// Conservative ownership for a bounded rectangle in an existing software
// framebuffer. PAGE_GUARD fires on reads as well as writes: either disqualifies
// the page. In particular an equal-colour write cannot escape detection.
// No instruction stepping, code patching, allocation redirection or pixel writes.
namespace NativeUnitOwnership
{
    struct Page { uintptr_t address=0; volatile LONG touched=0; bool armed=false; };
    struct Watch
    {
        Page pages[256];unsigned count=0;volatile LONG active=0;
        const BYTE* pixels=nullptr;int pitch=0;RECT rect={};
    };
    inline Watch& Current(){static Watch watch;return watch;}
    inline LONG CALLBACK Exception(EXCEPTION_POINTERS* exception)
    {
        if(exception->ExceptionRecord->ExceptionCode!=STATUS_GUARD_PAGE_VIOLATION ||
            exception->ExceptionRecord->NumberParameters<2)return EXCEPTION_CONTINUE_SEARCH;
        Watch& watch=Current();
        if(!InterlockedCompareExchange(&watch.active,0,0))return EXCEPTION_CONTINUE_SEARCH;
        uintptr_t address=exception->ExceptionRecord->ExceptionInformation[1];
        for(unsigned i=0;i<watch.count;++i)
            if(address>=watch.pages[i].address && address-watch.pages[i].address<4096)
            {InterlockedExchange(&watch.pages[i].touched,1);return EXCEPTION_CONTINUE_EXECUTION;}
        return EXCEPTION_CONTINUE_SEARCH;
    }
    inline bool Stop()
    {
        Watch& watch=Current();bool stopped=true;
        // Leave the handler active until our last guard has been removed.
        for(unsigned i=0;i<watch.count;++i)
        {
            if(!watch.pages[i].armed)continue;
            MEMORY_BASIC_INFORMATION info={};DWORD previous;
            if(VirtualQuery(reinterpret_cast<void*>(watch.pages[i].address),&info,sizeof(info)) &&
                (info.Protect&PAGE_GUARD))
                if(!VirtualProtect(reinterpret_cast<void*>(watch.pages[i].address),4096,info.Protect&~PAGE_GUARD,&previous))
                {InterlockedExchange(&watch.pages[i].touched,1);stopped=false;continue;}
            watch.pages[i].armed=false;
        }
        if(stopped)InterlockedExchange(&watch.active,0);
        return stopped;
    }
    inline bool Start(const void* pixels,int pitch,const RECT& rect)
    {
        if(!Stop())return false;
        Watch& watch=Current();watch.count=0;watch.pixels=static_cast<const BYTE*>(pixels);watch.pitch=pitch;watch.rect=rect;
        if(!pixels || pitch<1 || rect.left<0 || rect.top<0 || rect.right<=rect.left || rect.bottom<=rect.top ||
            rect.right>pitch || rect.bottom>8192 || pitch>16384)return false;
        SYSTEM_INFO system={};GetSystemInfo(&system);if(system.dwPageSize!=4096)return false;
        uintptr_t previousPage=0;
        for(LONG y=rect.top;y<rect.bottom;++y)
        {
            uintptr_t begin=reinterpret_cast<uintptr_t>(pixels)+static_cast<size_t>(y)*pitch+rect.left;
            uintptr_t end=begin+(rect.right-rect.left)-1;
            for(uintptr_t page=begin&~uintptr_t(4095);page<=(end&~uintptr_t(4095));page+=4096)
            {
                if(page==previousPage)continue;
                if(watch.count==256){Stop();return false;}
                MEMORY_BASIC_INFORMATION info={};
                if(!VirtualQuery(reinterpret_cast<void*>(page),&info,sizeof(info)) || info.State!=MEM_COMMIT || info.Type!=MEM_PRIVATE ||
                    info.Protect!=PAGE_READWRITE){Stop();return false;}
                Page& entry=watch.pages[watch.count++];entry.address=page;entry.armed=false;InterlockedExchange(&entry.touched,0);
                previousPage=page;
            }
        }
        InterlockedExchange(&watch.active,1);
        for(unsigned i=0;i<watch.count;++i)
        {
            DWORD protection;
            watch.pages[i].armed=true;
            if(!VirtualProtect(reinterpret_cast<void*>(watch.pages[i].address),4096,PAGE_READWRITE|PAGE_GUARD,&protection))
            {watch.pages[i].armed=false;Stop();return false;}
        }
        return true;
    }
    inline bool Untouched(int x,int y)
    {
        Watch& watch=Current();uintptr_t address=reinterpret_cast<uintptr_t>(watch.pixels)+static_cast<size_t>(y)*watch.pitch+x;
        for(unsigned i=0;i<watch.count;++i)
            if(address>=watch.pages[i].address && address-watch.pages[i].address<4096)
                return !InterlockedCompareExchange(&watch.pages[i].touched,0,0);
        return false;
    }
}
