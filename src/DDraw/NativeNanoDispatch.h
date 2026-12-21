#pragma once
#include <Windows.h>
#include <cstring>

// One guarded retail call site. Avoid the general hook router's thread-buffer
// lookup/copy and observer machinery for every opaque nanospray dot. The
// integer handler never allocates. Preserve the complete engine FP/SIMD state,
// registers, direction flag and last error; unhandled calls use the real stub.
namespace NativeNanoDispatch
{
    using Handler=DWORD(__stdcall*)(const DWORD*);
    inline BYTE* Create(Handler handler,const void* bypass,const void* continuation,const volatile LONG* candidate=nullptr)
    {
        BYTE* code=static_cast<BYTE*>(VirtualAlloc(nullptr,160,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        if(!code)return nullptr;unsigned n=0;
        auto byte=[&](BYTE value){code[n++]=value;};
        auto word=[&](DWORD value){memcpy(code+n,&value,4);n+=4;};
        auto call=[&](const void* target){byte(0xE8);word(reinterpret_cast<DWORD>(target)-reinterpret_cast<DWORD>(code+n+4));};
        auto jump=[&](const void* target){byte(0xE9);word(reinterpret_cast<DWORD>(target)-reinterpret_cast<DWORD>(code+n+4));};
        byte(0x9C); // pushfd
        if(candidate)
        {
            byte(0x83);byte(0x3D);word(reinterpret_cast<DWORD>(candidate));byte(0); // cmp dword ptr [candidate],0
            byte(0x75);byte(6); // jne save_registers (popfd + near jump)
            byte(0x9D);jump(bypass);
        }
        byte(0x60); // pushad: original args at ebp+36
        byte(0x8B);byte(0xEC);byte(0xFC); // mov ebp,esp / cld
        byte(0x81);byte(0xEC);word(528);byte(0x83);byte(0xE4);byte(0xF0);
        byte(0x0F);byte(0xAE);byte(0x04);byte(0x24); // fxsave [esp]
        call(reinterpret_cast<const void*>(&GetLastError));byte(0x50);
        byte(0x8D);byte(0x45);byte(36);byte(0x50);call(reinterpret_cast<const void*>(handler));
        byte(0x8B);byte(0xF0); // esi=result; last error already on stack
        call(reinterpret_cast<const void*>(&SetLastError));
        byte(0x0F);byte(0xAE);byte(0x0C);byte(0x24); // fxrstor [esp]
        byte(0x85);byte(0xF6);byte(0x0F);byte(0x84);unsigned fallback=n;word(0);
        byte(0xC7);byte(0x45);byte(28);word(1); // saved EAX=stock successful fill
        byte(0x8B);byte(0xE5);byte(0x61);byte(0x9D);
        byte(0x8D);byte(0x64);byte(0x24);byte(12);jump(continuation);
        *reinterpret_cast<DWORD*>(code+fallback)=n-fallback-4;
        byte(0x8B);byte(0xE5);byte(0x61);byte(0x9D);jump(bypass);
        DWORD old=0;
        if(!VirtualProtect(code,160,PAGE_EXECUTE_READ,&old)){VirtualFree(code,0,MEM_RELEASE);return nullptr;}
        FlushInstructionCache(GetCurrentProcess(),code,n);return code;
    }
}
