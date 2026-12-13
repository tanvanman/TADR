#!/usr/bin/env python3
"""Run the production prepared-click wrapper inside a Win32 native caller.

The caller reproduces _TAMapClick's saved registers, argument cleanup, guarded
call/return addresses and success continuation. This checks the real MSVC
return-address intrinsic; the portable planner tests cannot validate that ABI.
"""
import os
from pathlib import Path
import subprocess
import tempfile

from mex_upgrade_test import extract

ROOT = Path(__file__).resolve().parent.parent

HARNESS = r'''
#include <windows.h>
#include <intrin.h>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <initializer_list>
static_assert(sizeof(void*)==4,"Run this test with the Win32 MSVC toolchain");
struct MOUSEEVENT { unsigned x,y,fwKeys; };
struct TAdynmemStruct {};
TAdynmemStruct ta;
TAdynmemStruct* current=&ta;
TAdynmemStruct** TAmainStruct_PtrPtr=&current;
static bool mockHandled=false,mockApplied=false;
static unsigned nativeCalls=0,acknowledgements=0;
static unsigned prepareOrder=14;
// Reserve the native addresses in this test executable before the CRT creates
// heaps. A late fixed-address VirtualAlloc can collide with those allocations.
#pragma section(".caller", read, write)
__declspec(allocate(".caller")) unsigned char nativeCallerRegion[0x200000];
namespace MexUpgrade {
bool TryPreparedBuild(TAdynmemStruct* world,unsigned keys,bool* out) {
    assert(world==&ta && (keys==0 || keys==4));*out=mockApplied;return mockHandled;
}
}
void __stdcall MockNativeBuild(const void*){++nativeCalls;}
void __stdcall MockSound(const char* name,int flags){
    assert(reinterpret_cast<std::uintptr_t>(name)==0x00509660u && flags==0);
    ++acknowledgements;
}

// PRODUCTION_WRAPPER

void RelativeCall(unsigned char* at,const void* target){
    at[0]=0xE8;
    const auto displacement=static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(target)
        -reinterpret_cast<std::uintptr_t>(at+5));
    std::memcpy(at+1,&displacement,4);
}
void RelativeJump(unsigned char* at,const void* target){
    RelativeCall(at,target);at[0]=0xE9;
}
int main(){
    auto* memory=reinterpret_cast<unsigned char*>(0x00490000u);
    assert(nativeCallerRegion<=memory && nativeCallerRegion+sizeof(nativeCallerRegion)>=memory+0x10000);
    DWORD codeProtection=0;
    assert(VirtualProtect(memory,0x10000,PAGE_EXECUTE_READWRITE,&codeProtection));
    std::memset(memory,0x90,0x10000);
    auto* entry=memory+0x8F70;
    const BYTE savedRegisters[]={0x51,0x56,0x8B,0x74,0x24,0x0C}; // push ecx; push esi; load message
    std::memcpy(entry,savedRegisters,sizeof(savedRegisters));
    memory[0x8F97]=0x56; // push esi (one stdcall argument)
    RelativeCall(memory+0x8F98,reinterpret_cast<void*>(&DispatchPreparedExtractorBuild));
    const BYTE success[]={0x6A,0x00,0x68,0x60,0x96,0x50,0x00};
    std::memcpy(memory+0x8F9D,success,sizeof(success));
    RelativeCall(memory+0x8FA4,reinterpret_cast<void*>(&MockSound));
    // Preserve build mode for native Shift; ordinary acceptance exits it.
    const BYTE shiftTest[]={0xF6,0x46,0x08,0x04,0x0F,0x85};
    std::memcpy(memory+0x8FA9,shiftTest,sizeof(shiftTest));
    DWORD displacement=0x004990F6u-0x00498FB3u;
    std::memcpy(memory+0x8FAF,&displacement,4);
    memory[0x8FB3]=0xC7;memory[0x8FB4]=0x05; // mov [prepareOrder],1
    DWORD address=static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(&prepareOrder));
    std::memcpy(memory+0x8FB5,&address,4);DWORD stop=1;
    std::memcpy(memory+0x8FB9,&stop,4);
    RelativeJump(memory+0x8FBD,reinterpret_cast<void*>(0x004990F6u));
    const BYTE exit[]={0x5E,0x59,0xC2,0x04,0x00}; // original caller epilogue
    std::memcpy(memory+0x90F6,exit,sizeof(exit));
    assert(FlushInstructionCache(GetCurrentProcess(),memory,0x10000));
    SYSTEM_INFO system={};GetSystemInfo(&system);
    auto* data=static_cast<unsigned char*>(VirtualAlloc(nullptr,system.dwPageSize*2,
        MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));assert(data);
    DWORD previous=0;assert(VirtualProtect(data+system.dwPageSize,system.dwPageSize,PAGE_NOACCESS,&previous));
    // Only three DWORDs are readable, exactly as in the upstream row tool.
    auto* message=reinterpret_cast<MOUSEEVENT*>(data+system.dwPageSize-sizeof(MOUSEEVENT));
    using Caller=void (__stdcall*)(const void*);
    const auto call=reinterpret_cast<Caller>(entry);
    for(unsigned keys:{0u,4u})for(int outcome=0;outcome<3;++outcome){
        mockHandled=outcome!=0;mockApplied=outcome==1;
        message->x=message->y=0;message->fwKeys=keys;
        const auto oldNative=nativeCalls,oldAck=acknowledgements;
        for(int repeat=0;repeat<1000;++repeat){
            prepareOrder=14;DWORD before=0,after=0;
            __asm mov before,esp
            call(message);
            __asm mov after,esp
            assert(before==after);
            assert(prepareOrder==((outcome==2 || keys==4)?14u:1u));
        }
        assert(nativeCalls-oldNative==(outcome==0?1000u:0u));
        assert(acknowledgements-oldAck==(outcome==2?0u:1000u));
    }
    assert(VirtualFree(data,0,MEM_RELEASE));
    assert(VirtualProtect(memory,0x10000,codeProtection,&codeProtection));
    std::puts("Prepared click Win32 ABI: accepted/native/refused, Shift, short buffers and stack cleanup passed");
}
'''


def main():
    if os.name != 'nt':
        raise SystemExit('This check requires the Windows Win32 MSVC toolchain')
    source = (ROOT / 'TABugFix.cpp').read_text(encoding='utf-8')
    wrapper = extract(source, 'void __stdcall DispatchPreparedExtractorBuild(')
    native = 'reinterpret_cast<void (__stdcall*)(const void*)>(0x00419670u)'
    assert wrapper.count(native) == 1
    wrapper = wrapper.replace(native, 'MockNativeBuild')
    with tempfile.TemporaryDirectory(prefix='mex-prepared-abi-') as folder:
        folder = Path(folder)
        cpp = folder / 'prepared.cpp'
        binary = folder / 'prepared.exe'
        cpp.write_text(HARNESS.replace('// PRODUCTION_WRAPPER', wrapper), encoding='utf-8')
        subprocess.run(['cl', '/nologo', '/std:c++17', '/EHsc', '/W4', '/WX', '/O2', '/MD',
            str(cpp), '/Fe:' + str(binary), '/Fo:' + str(folder / 'prepared.obj'),
            '/link', '/BASE:0x00400000', '/DYNAMICBASE:NO', '/FIXED', 'kernel32.lib'], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
