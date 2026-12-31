#pragma once
#include <Windows.h>
#include <cstring>
// x86 entry guard: skip the C++ hook router while no native candidate exists.
// Both branches restore flags and leave registers/stack unchanged.
namespace NativeDrawGate
{
    // Software recovery runs inside an observer. Re-entering the legacy router
    // would reuse its outer saved-register buffer, even if C++ immediately exits.
    // Bypass that router before it touches state; retain the shadow exclusion.
    inline BYTE* CreateReplayGuard(const volatile LONG* enabled,const void* bypass,const void* observe,
        const volatile LONG* replay,bool shadow=false,DWORD shadowLow=0x459200,DWORD shadowHigh=0x4597B0,unsigned replayReturnBytes=0,DWORD callerLow=0,DWORD callerHigh=0,
        const volatile LONG* hwCursorSkip=nullptr,const volatile LONG* hwCursorObserve=nullptr)
    {
        BYTE* code=static_cast<BYTE*>(VirtualAlloc(nullptr,256,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        if(!code)return nullptr;unsigned n=0;
        auto byte=[&](BYTE value){code[n++]=value;};
        auto word=[&](DWORD value){memcpy(code+n,&value,4);n+=4;};
        auto condition=[&](BYTE op){byte(0x0F);byte(op);unsigned at=n;word(0);return at;};
        auto label=[&](unsigned at){*reinterpret_cast<DWORD*>(code+at)=n-at-4;};
        auto jump=[&](const void* target){byte(0xE9);word(reinterpret_cast<DWORD>(target)-reinterpret_cast<DWORD>(code+n+4));};
        byte(0x9C); // pushfd
        if(hwCursorSkip)
        {
            // While Windows' hardware cursor owns the pointer, skip TA's
            // asynchronous mouse-thread cursor blits (0x4C24B0..0x4C2867,
            // including 0x4C2732 -> ret 0x4C2737) on any thread in ~2 ns,
            // even while the main thread has `replaying` set for recovery.
            byte(0x83);byte(0x3D);word(reinterpret_cast<DWORD>(hwCursorSkip));byte(0);
            unsigned noSkip=condition(0x84);
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(0x004C24B0u);
            unsigned below=condition(0x82);
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(0x004C2868u);
            unsigned above=condition(0x83);
            byte(0x9D);byte(0xC2);byte(16);byte(0); // popfd; ret 16
            label(noSkip);label(below);label(above);
        }
        byte(0x83);byte(0x3D);word(reinterpret_cast<DWORD>(replay));byte(0);
        unsigned recovery=condition(0x85); // jne replay
        byte(0x83);byte(0x3D);word(reinterpret_cast<DWORD>(enabled));byte(0);
        unsigned observer=condition(0x85);
        unsigned flipObserver=0;
        if(hwCursorObserve)
        {
            // Even when WorldComposeGate == 0 (e.g. a non-compose frame while
            // in-game), still route main-thread flip cursor blits (0x4C687D ->
            // ret 0x4C6882) through the observer so hardware cursor ownership
            // never drops or leaks a duplicate software cursor.
            byte(0x83);byte(0x3D);word(reinterpret_cast<DWORD>(hwCursorObserve));byte(0);
            unsigned noObs=condition(0x84);
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(0x004C6882u);
            flipObserver=condition(0x84);
            label(noObs);
        }
        byte(0x9D);jump(bypass);
        label(observer);
        if(hwCursorObserve)label(flipObserver);
        if(callerLow)
        {
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(callerLow);unsigned lower=condition(0x82);
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(callerHigh);unsigned upper=condition(0x87);
            byte(0x9D);jump(observe);label(lower);label(upper);byte(0x9D);jump(bypass);
        }
        else {byte(0x9D);jump(observe);}
        label(recovery);
        if(replayReturnBytes)
        {
            byte(0xB8);word(1); // Existing cache was validated before replay.
            byte(0x9D);byte(0xC2);byte(static_cast<BYTE>(replayReturnBytes));byte(0);
        }
        unsigned low=0,high=0;
        if(shadow)
        {
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(shadowLow);low=condition(0x82);
            byte(0x81);byte(0x7C);byte(0x24);byte(4);word(shadowHigh);high=condition(0x83);
            byte(0x9D);byte(0xC2);byte(16);byte(0); // this draw's shadow is already present
            label(low);label(high);
        }
        byte(0x9D);jump(bypass);
        DWORD old;
        if(n>256 || !VirtualProtect(code,256,PAGE_EXECUTE_READ,&old)){VirtualFree(code,0,MEM_RELEASE);return nullptr;}
        FlushInstructionCache(GetCurrentProcess(),code,n);return code;
    }
    inline BYTE* Create(const volatile LONG* enabled,const void* bypass,const void* observe)
    {
        BYTE* code=static_cast<BYTE*>(VirtualAlloc(nullptr,22,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        if(!code)return nullptr;
        const BYTE templateBytes[22]={0x9C,0x83,0x3D,0,0,0,0,0,0x75,6,0x9D,0xE9,0,0,0,0,0x9D,0xE9,0,0,0,0};
        memcpy(code,templateBytes,22);
        *reinterpret_cast<DWORD*>(code+3)=reinterpret_cast<DWORD>(enabled);
        *reinterpret_cast<DWORD*>(code+12)=reinterpret_cast<DWORD>(bypass)-reinterpret_cast<DWORD>(code+16);
        *reinterpret_cast<DWORD*>(code+18)=reinterpret_cast<DWORD>(observe)-reinterpret_cast<DWORD>(code+22);
        DWORD old;
        if(!VirtualProtect(code,22,PAGE_EXECUTE_READ,&old)){VirtualFree(code,0,MEM_RELEASE);return nullptr;}
        FlushInstructionCache(GetCurrentProcess(),code,22);return code;
    }
}
