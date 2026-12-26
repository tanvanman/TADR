#pragma once
#include <Windows.h>
#include <cstring>

// Function-entry RET16, unlike the nano call-site gate. A declined preflight
// (return 0) enters the existing observer; accepted retained-world draws
// (return 1) return immediately without touching the shared stack buffer;
// fast non-overlapping stock draws (return 2 when bypass != nullptr) jump
// directly to the original engine function without entering X86InlineHookRouter.
// Preserve EAX, flags, stack, last error, and complete x87/SSE state.
namespace NativeGafDispatch
{
    using Handler=DWORD(__stdcall*)(const DWORD*,DWORD);
    inline BYTE* Create(Handler handler,DWORD kind,const void* observe,const volatile LONG* retained,const void* bypass=nullptr)
    {
        BYTE* code=static_cast<BYTE*>(VirtualAlloc(nullptr,256,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!code)return nullptr;unsigned n=0;
        auto byte=[&](BYTE v){code[n++]=v;};auto word=[&](DWORD v){memcpy(code+n,&v,4);n+=4;};
        auto call=[&](const void* target){byte(0xE8);word(reinterpret_cast<DWORD>(target)-reinterpret_cast<DWORD>(code+n+4));};
        auto jump=[&](const void* target){byte(0xE9);word(reinterpret_cast<DWORD>(target)-reinterpret_cast<DWORD>(code+n+4));};
        byte(0x9C);byte(0x83);byte(0x3D);word(reinterpret_cast<DWORD>(retained));byte(0);byte(0x0F);byte(0x84);unsigned inactive=n;word(0);byte(0x9D);
        byte(0x9C);byte(0x60);byte(0x8B);byte(0xEC);byte(0xFC);
        byte(0x81);byte(0xEC);word(528);byte(0x83);byte(0xE4);byte(0xF0);
        byte(0x0F);byte(0xAE);byte(0x04);byte(0x24);
        call(reinterpret_cast<const void*>(&GetLastError));byte(0x50);
        byte(0x68);word(kind);byte(0x8D);byte(0x45);byte(36);byte(0x50);call(reinterpret_cast<const void*>(handler));
        byte(0x8B);byte(0xF0);call(reinterpret_cast<const void*>(&SetLastError));
        byte(0x0F);byte(0xAE);byte(0x0C);byte(0x24);
        // esi == 1 -> skip draw (RET 16)
        byte(0x83);byte(0xFE);byte(1);byte(0x0F);byte(0x84);unsigned skipRet=n;word(0);
        unsigned fastBypass=0;
        if(bypass)
        {
            // esi == 2 -> jump straight to original stock function
            byte(0x83);byte(0xFE);byte(2);byte(0x0F);byte(0x84);fastBypass=n;word(0);
        }
        // esi == 0 -> enter full observer
        byte(0x8B);byte(0xE5);byte(0x61);byte(0x9D);jump(observe);
        *reinterpret_cast<DWORD*>(code+skipRet)=n-skipRet-4;
        byte(0x8B);byte(0xE5);byte(0x61);byte(0x9D);byte(0xC2);byte(16);byte(0);
        if(bypass)
        {
            *reinterpret_cast<DWORD*>(code+fastBypass)=n-fastBypass-4;
            byte(0x8B);byte(0xE5);byte(0x61);byte(0x9D);jump(bypass);
        }
        *reinterpret_cast<DWORD*>(code+inactive)=n-inactive-4;byte(0x9D);jump(observe);
        DWORD old=0;if(!VirtualProtect(code,256,PAGE_EXECUTE_READ,&old)){VirtualFree(code,0,MEM_RELEASE);return nullptr;}
        FlushInstructionCache(GetCurrentProcess(),code,n);return code;
    }
}
