#!/usr/bin/env python3
"""Execute reviewed selection/card bytes through the real Win32 hook library.

Requires the existing Win32 MSVC environment. No game is launched or attached.
The test executable lives at 0x10000000. Reviewed TA fixture addresses are
rebased by +0x20000000 to avoid Windows NLS mappings at the retail addresses.
Instruction bytes and relative branches stay identical except for relocation
of absolute x87 zero operands. Production hook addresses/comparison signatures
are rebased in the generated test copy only. The original reviewed snapshots
are retained and checked against that narrowly defined relocation.
Only the selection section and card acceptance test execute, ending at harmless
test RET instructions. This does not test construction, rendering, production
queues or multiplayer simulation.

--emit DIRECTORY writes the generated files without requiring Windows, for
inspection. Normal execution compiles and runs the fixture using cl.
"""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from factory_prequeue_test import SPANS

ROOT = Path(__file__).resolve().parent.parent
REBASE = 0x20000000

# Literal independent disassembly: 48AE13..48AE5E, followed by a test RET.
TICK_ADDRESS = 0x0048AE13
TICK = bytes.fromhex('''
    8b 8e 10 01 00 00 f6 c1 10 74 41 f6 c1 20 74 33
    d9 86 04 01 00 00 d8 1d 48 d7 4f 00 df e0 f6 c4 40
    74 20 8b 86 fb 00 00 00 85 c0 75 16 8b 86 86 00
    00 00 85 c0 74 15 f7 80 10 01 00 00 00 00 00 40
    75 09 83 e1 ef 89 8e 10 01 00 00 c3
''')
# Actual card test. Its native rejection branch targets 41AC73.
CARD_ADDRESS = 0x0041ABD9
CARD = bytes.fromhex('8b 8d 10 01 00 00 c1 e9 04 f6 c1 01 0f 84 88 00 00 00')


def relocate_x87(data):
    """Change only the absolute zero address in one reviewed FLD/FCOMP span."""
    assert len(data) == 14 and data[:2] in (b'\xd9\x85', b'\xd9\x82', b'\xd9\x81', b'\xd9\x86')
    assert data[2:8] == bytes.fromhex('04 01 00 00 d8 1d') and data[12:] == b'\xdf\xe0'
    absolute = struct.unpack_from('<I', data, 8)[0]
    assert absolute in (0x004FD748, 0x004FD758, 0x004FCC88)
    relocated = data[:8] + struct.pack('<I', absolute + REBASE) + data[12:]
    assert relocated[:8] == data[:8] and relocated[12:] == data[12:]
    assert struct.unpack_from('<I', relocated, 8)[0] - REBASE == absolute
    return relocated


def rebase_literals(source):
    return re.sub(r'0x004[0-9a-fA-F]{5}(?![0-9a-fA-F])',
                  lambda match: f'0x{int(match[0], 16) + REBASE:08x}', source)


def adapted_production():
    source = (ROOT / 'FactoryPrequeue.cpp').read_text(encoding='utf-8')
    # Keep native packing assertions, SEH, eligibility and routers intact.
    source = '\n'.join(line for line in source.splitlines()
                       if not line.startswith('#include'))
    reviewed = {bytes.fromhex(encoded) for _, encoded in SPANS
                if len(bytes.fromhex(encoded)) == 14}
    def comparison(match):
        original = bytes(int(value, 16) for value in re.findall(r'0x([0-9a-fA-F]{2})', match[2]))
        assert original in reviewed, f'Unreviewed comparison signature: {match[1]}'
        return match[1] + byte_array(relocate_x87(original)) + match[3]
    source, count = re.subn(r'(constexpr unsigned char kCompare\w+\[\]\s*=\s*\{)([^}]+)(\};)',
                            comparison, source)
    assert count == 5, f'Unexpected comparison signature count: {count}'
    return rebase_literals(source)


HARNESS = r'''
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <vector>
#include "hook/hook.h"
#include "FactoryPrequeue.h"
static_assert(sizeof(void*)==4,"Use the Win32 MSVC environment");
constexpr int TAInGame=6,Player_LocalHuman=1;
constexpr unsigned WATCH=0x40,builder=0x40;
struct PlayerInfo {unsigned PropertyMask=0;};
struct PlayerStruct {
    int PlayerActive=1,My_PlayerType=Player_LocalHuman;
    ::PlayerInfo* PlayerInfo=nullptr;
};
#pragma pack(push,1)
struct UnitDefStruct {
    BYTE toGui[0x22e]={};BYTE GUINum=1,bmcode=0;
    BYTE toFlags[0x241-0x230]={};unsigned UnitTypeMask_0=builder;
    BYTE tail[4]={};
};
struct UnitStruct {
    int IsUnit=0;BYTE toOrders[0x5c-4]={};void* UnitOrders=nullptr;
    BYTE toTransport[0x86-0x60]={};UnitStruct* Transporter=nullptr;
    BYTE toType[0x92-0x8a]={};UnitDefStruct* UnitType=nullptr;
    PlayerStruct* Owner_PlayerPtr0=nullptr;void* script=nullptr;void* object=nullptr;
    DWORD order=0;short UnitID=1,UnitInGameIndex=1;
    BYTE toCooldown[0xfb-0xaa]={};DWORD TransferCooldown=0;
    BYTE cOwnerID=1;BYTE toNano[4]={};float Nanoframe=0.75f;
    short Health=1;BYTE toState[6]={};DWORD UnitSelected=0x30000030u;
    BYTE tail[4]={};
};
#pragma pack(pop)
static_assert(sizeof(UnitDefStruct)==0x249,"Native definition stride");
static_assert(offsetof(UnitStruct,Transporter)==0x86,"Native transport field");
static_assert(offsetof(UnitStruct,TransferCooldown)==0xfb,"Native transfer cooldown");
struct TAdynmemStruct {
    UnitStruct* BeginUnitsArray_p=nullptr;UnitStruct* EndOfUnitsArray_p=nullptr;
    UnitDefStruct* UnitDef=nullptr;unsigned UNITINFOCount=0;
    int GameTime=100;char LocalHumanPlayer_PlayerID=1;
    PlayerStruct Players[10];
};
struct Shared {int TAProgress=TAInGame;bool PlayingDemo=false;int ehaOff=0;} shared;
Shared* DataShare=&shared;
TAdynmemStruct* currentWorld=nullptr;
TAdynmemStruct** TAmainStruct_PtrPtr=&currentWorld;
struct IDDrawSurface {static void OutptTxt(const char* text){std::puts(text);}};

// PRODUCTION

struct NativeSpan {unsigned reviewedAddress,address;const BYTE* reviewed;const BYTE* bytes;std::size_t size;};
// SPAN_ARRAYS
const NativeSpan nativeSpans[]={
// SPAN_TABLE
};
// Reserve only regions containing the rebased reviewed instructions/data.
static const unsigned nativeRegionBases[]={// REGION_BASES
};
constexpr std::size_t nativeRegionSize=0x10000u;
static const BYTE tickBytes[]={// TICK_BYTES
};
static const BYTE cardBytes[]={// CARD_BYTES
};
static void* tickEntry=reinterpret_cast<void*>(0x0048ae13u);
static void* cardEntry=reinterpret_cast<void*>(0x0041abd9u);
static DWORD beforeEsp=0,afterEsp=0;
static DWORD resultEsi=0,resultEbp=0,resultEbx=0,resultEdi=0,resultEdx=0,resultEcx=0;

// A real native CALL enters the mapped instructions. Sentinel registers and
// stack capture catch corruption by the hook wrapper/relocated fallback.
__declspec(naked) void __cdecl RunTick(UnitStruct*) {
    __asm {
        pushad
        pushfd
        mov esi,dword ptr [esp+40]
        mov ebp,0x12345678
        mov ebx,0x23456789
        mov edi,0x3456789a
        mov edx,0x456789ab
        mov ecx,0x56789abc
        mov eax,0x6789abcd
        mov beforeEsp,esp
        call dword ptr [tickEntry]
        mov afterEsp,esp
        mov resultEsi,esi
        mov resultEbp,ebp
        mov resultEbx,ebx
        mov resultEdi,edi
        mov resultEdx,edx
        mov resultEcx,ecx
        popfd
        popad
        ret
    }
}
__declspec(naked) DWORD __cdecl RunCard(UnitStruct*) {
    __asm {
        pushad
        pushfd
        mov ebp,dword ptr [esp+40]
        call dword ptr [cardEntry]
        mov dword ptr [esp+32],eax
        popfd
        popad
        ret
    }
}

template<class T>std::vector<BYTE> Image(const T& value){
    const auto* bytes=reinterpret_cast<const BYTE*>(&value);
    return {bytes,bytes+sizeof(value)};
}
void Flush(){assert(FlushInstructionCache(GetCurrentProcess(),nullptr,0));}

struct Fixture {
    TAdynmemStruct world;UnitStruct units[4];UnitDefStruct definitions[3];PlayerInfo info;
    Fixture(){
        world.BeginUnitsArray_p=units;world.EndOfUnitsArray_p=units+3;
        world.UnitDef=definitions;world.UNITINFOCount=3;
        world.Players[1].PlayerInfo=&info;
        for(unsigned i=1;i<4;++i){
            units[i].UnitInGameIndex=static_cast<short>(i);
            units[i].UnitType=definitions+1;
            units[i].Owner_PlayerPtr0=&world.Players[1];
        }
        currentWorld=&world;
    }
    UnitStruct* Lab(){return units+1;}
};

void CheckTick(Fixture& fixture,bool selected,unsigned repeats=1){
    auto* lab=fixture.Lab();
    const auto ownerBefore=Image(fixture.world.Players[1]);
    const auto definitionBefore=Image(fixture.definitions[1]);
    for(unsigned i=0;i<repeats;++i){
        UnitStruct expected=*lab;
        if(selected)expected.UnitSelected|=0x10u;
        else expected.UnitSelected&=~0x10u;
        WORD fpBefore=0,fpAfter=0;
        __asm fnstsw fpBefore
        RunTick(lab);
        __asm fnstsw fpAfter
        assert(beforeEsp==afterEsp);
        assert(resultEsi==reinterpret_cast<DWORD>(lab));
        assert(resultEbp==0x12345678u&&resultEbx==0x23456789u);
        assert(resultEdi==0x3456789au&&resultEdx==0x456789abu);
        assert(resultEcx==expected.UnitSelected);
        assert((fpBefore&0x3800u)==(fpAfter&0x3800u)); // x87 stack balanced
        assert(Image(*lab)==Image(expected)); // Nano and all other fields unchanged
        assert(RunCard(lab)==(selected?1u:0u));
        assert(Image(fixture.world.Players[1])==ownerBefore);
        assert(Image(fixture.definitions[1])==definitionBefore);
    }
}

void NativeGuards(){
    {Fixture f;f.Lab()->Nanoframe=0;CheckTick(f,true,100);}
    {Fixture f;f.Lab()->TransferCooldown=1;CheckTick(f,false);}
    {Fixture f;f.Lab()->UnitSelected&=~0x20u;CheckTick(f,false);}
    {Fixture f;f.Lab()->Transporter=f.units+2;CheckTick(f,false);}
    {Fixture f;f.Lab()->Transporter=f.units+2;
        f.units[2].UnitSelected|=0x40000000u;CheckTick(f,true);}
    {Fixture f;f.Lab()->Owner_PlayerPtr0=&f.world.Players[2];CheckTick(f,false);}
    {Fixture f;f.Lab()->cOwnerID=2;CheckTick(f,false);}
    {Fixture f;f.Lab()->Health=0;CheckTick(f,false);}
    {Fixture f;f.Lab()->UnitSelected&=~0x10000000u;CheckTick(f,false);}
    {Fixture f;f.Lab()->UnitSelected|=0x4000u;CheckTick(f,false);}
    {Fixture f;f.Lab()->IsUnit=1;CheckTick(f,false);}
    {Fixture f;f.definitions[1].bmcode=1;CheckTick(f,false);}
    {Fixture f;f.definitions[1].GUINum=0;CheckTick(f,false);}
    {Fixture f;f.definitions[1].UnitTypeMask_0=0;CheckTick(f,false);}
    {Fixture f;f.info.PropertyMask=WATCH;CheckTick(f,false);}
    {Fixture f;f.Lab()->UnitSelected&=~0x10u;CheckTick(f,false);}
}

BYTE* ReserveNativeRegion(unsigned address){
    auto* requested=reinterpret_cast<BYTE*>(address);
    auto* memory=static_cast<BYTE*>(VirtualAlloc(requested,nativeRegionSize,
        MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    if(memory==requested)return memory;
    const DWORD error=GetLastError();
    std::fprintf(stderr,"Native fixture allocation failed: requested=%p size=0x%zx error=%lu returned=%p module=%p\n",
        requested,nativeRegionSize,error,memory,GetModuleHandleW(nullptr));
    // Report every occupied/free interval intersecting this one 64KB request,
    // without changing or borrowing another allocation's memory.
    auto* cursor=requested;
    const auto* end=requested+nativeRegionSize;
    while(cursor<end){
        MEMORY_BASIC_INFORMATION info={};
        if(!VirtualQuery(cursor,&info,sizeof(info))){
            std::fprintf(stderr,"  VirtualQuery(%p) failed: error=%lu\n",cursor,GetLastError());
            break;
        }
        std::fprintf(stderr,"  range=%p+0x%zx allocation=%p state=0x%lx type=0x%lx protect=0x%lx\n",
            info.BaseAddress,static_cast<std::size_t>(info.RegionSize),info.AllocationBase,
            info.State,info.Type,info.Protect);
        auto* next=static_cast<BYTE*>(info.BaseAddress)+info.RegionSize;
        if(next<=cursor)break;
        cursor=next;
    }
    std::fflush(stderr);
    if(memory)assert(VirtualFree(memory,0,MEM_RELEASE));
    return nullptr;
}

int __cdecl main(){
    BYTE* regions[std::size(nativeRegionBases)]={};
    unsigned reserved=0;
    for(unsigned address:nativeRegionBases){
        auto* memory=ReserveNativeRegion(address);
        if(!memory){
            for(unsigned i=0;i<reserved;++i)assert(VirtualFree(regions[i],0,MEM_RELEASE));
            return 1; // Fail the check; never skip native execution on collision.
        }
        regions[reserved++]=memory;
        std::memset(memory,0xcc,nativeRegionSize);
    }
    for(const auto& span:nativeSpans){
        assert(span.address==span.reviewedAddress+0x20000000u);
        for(std::size_t i=0;i<span.size;++i){
            const bool operand=span.size==14&&span.reviewed[0]==0xd9&&i>=8&&i<12;
            if(!operand)assert(span.reviewed[i]==span.bytes[i]);
        }
        std::memcpy(reinterpret_cast<void*>(span.address),span.bytes,span.size);
    }
    // The only test changes to retail flow are RET endpoints and card result
    // markers, after the literal reviewed instructions under test.
    std::memcpy(reinterpret_cast<void*>(0x0048ae13u),tickBytes,sizeof(tickBytes));
    std::memcpy(reinterpret_cast<void*>(0x0041abd9u),cardBytes,sizeof(cardBytes));
    const BYTE accepted[]={0xb8,0x01,0,0,0,0xc3};
    const BYTE rejected[]={0x31,0xc0,0xc3};
    std::memcpy(reinterpret_cast<void*>(0x0041abebu),accepted,sizeof(accepted));
    std::memcpy(reinterpret_cast<void*>(0x0041ac73u),rejected,sizeof(rejected));
    for(const auto& span:nativeSpans)
        assert(std::memcmp(reinterpret_cast<void*>(span.address),span.bytes,span.size)==0);
    Flush();
    {
        Fixture f;FactoryPrequeue::Install();assert(g_installed&&kHookCount==6);
        unsigned tickIndex=kHookCount;
        for(unsigned i=0;i<kHookCount;++i)if(kSites[i].address==0x0048ae31u)tickIndex=i;
        assert(tickIndex<kHookCount&&g_hooks[tickIndex]);
        // Reproduce v1: the five UI hooks exist, but the tick hook is absent.
        g_hooks[tickIndex].reset();Flush();
        assert(FactoryPrequeue::CanSelect(f.Lab()));
        assert(RunCard(f.Lab())==1);CheckTick(f,false,100);
        std::puts("Native v1 regression reproduced: tick clears selection; card rejects");
        FactoryPrequeue::Shutdown();
        for(const auto& span:nativeSpans)
            assert(std::memcmp(reinterpret_cast<void*>(span.address),span.bytes,span.size)==0);
        FactoryPrequeue::Install();assert(g_installed);Flush();
        f.Lab()->UnitSelected|=0x10u;CheckTick(f,true,100);
        NativeGuards();
        FactoryPrequeue::Shutdown();Flush();
        for(const auto& span:nativeSpans)
            assert(std::memcmp(reinterpret_cast<void*>(span.address),span.bytes,span.size)==0);
    }
    for(auto* memory:regions)assert(VirtualFree(memory,0,MEM_RELEASE));
    std::puts("Rebased native Win32 factory prequeue: real hooks, tick/card acceptance, fallback guards, stack/registers, x87 balance and unchanged Nano passed");
}
'''


def byte_array(data):
    return ','.join(f'0x{value:02x}' for value in data)


def emit(folder):
    folder.mkdir(parents=True, exist_ok=True)
    arrays, table = [], []
    for index, (address, encoded) in enumerate(SPANS):
        data = bytes.fromhex(encoded)
        relocated = relocate_x87(data) if len(data) == 14 else data
        arrays.append(f'static const BYTE reviewedSpan{index}[]={{' + byte_array(data) + '};')
        arrays.append(f'static const BYTE span{index}[]={{' + byte_array(relocated) + '};')
        table.append(f'    {{0x{address:08x}u,0x{address + REBASE:08x}u,reviewedSpan{index},span{index},sizeof(span{index})}},')
    assert len(TICK) == 0x48AE60 - TICK_ADDRESS
    assert len(CARD) == 0x41ABEB - CARD_ADDRESS
    tick_guard = next(bytes.fromhex(encoded) for address, encoded in SPANS
                      if address == 0x0048AE31)
    assert TICK[0x48AE31 - TICK_ADDRESS:0x48AE36 - TICK_ADDRESS] == tick_guard
    # Rebase harness code-address literals before adding the original snapshot
    # metadata, whose retail addresses must remain independently reviewable.
    source = rebase_literals(HARNESS).replace('// PRODUCTION', adapted_production())
    source = source.replace('// SPAN_ARRAYS', '\n'.join(arrays))
    source = source.replace('// SPAN_TABLE', '\n'.join(table))
    ranges = [(address, len(bytes.fromhex(encoded))) for address, encoded in SPANS]
    ranges.extend(((TICK_ADDRESS, len(TICK)), (CARD_ADDRESS, len(CARD)),
                   (0x0041ABEB, 6), (0x0041AC73, 3)))
    regions = sorted({point & ~0xffff for address, size in ranges
                      for point in (address, address + size - 1)})
    assert regions == [0x00410000, 0x00480000, 0x004f0000]
    source = source.replace('// REGION_BASES', ','.join(f'0x{base + REBASE:08x}u' for base in regions))
    relocated_tick = TICK[:16] + relocate_x87(TICK[16:30]) + TICK[30:]
    assert relocated_tick[:24] == TICK[:24] and relocated_tick[28:] == TICK[28:]
    source = source.replace('// TICK_BYTES', byte_array(relocated_tick))
    source = source.replace('// CARD_BYTES', byte_array(CARD))
    cpp = folder / 'factory-prequeue-native.cpp'
    cpp.write_text(source, encoding='utf-8')
    hooks = []
    preamble = '#include <windows.h>\n#include <cstdio>\n#include <cstring>\ntypedef unsigned char byte;\n'
    for name in ('Hook.cpp', 'InlineHook.cpp', 'etc.cpp'):
        original = (ROOT / 'hook' / name).read_text(encoding='utf-8')
        include = '#include "..\\oddraw.h"'
        assert original.count(include) == 1
        copied = folder / name
        copied.write_text(original.replace(include, preamble), encoding='utf-8')
        hooks.append(copied)
    return cpp, hooks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--emit', type=Path)
    args = parser.parse_args()
    if args.emit:
        cpp, _ = emit(args.emit.resolve())
        print(f'Generated native fixture: {cpp}')
        return
    if os.name != 'nt':
        raise SystemExit('This check requires the existing Windows Win32 MSVC toolchain')
    with tempfile.TemporaryDirectory(prefix='factory-prequeue-native-') as directory:
        folder = Path(directory)
        cpp, hooks = emit(folder)
        binary = folder / 'factory-prequeue-native.exe'
        # Match ddraw.vcxproj's CallingConvention=StdCall: the unchanged
        # hook header relies on /Gz for GetOpCodeSize's declaration, while
        # its implementation explicitly declares __stdcall.
        subprocess.run(['cl', '/nologo', '/std:c++17', '/EHsc', '/W3', '/O2', '/Gz',
            '/Oy-', '/MT', '/DFACTORY_PREQUEUE_ENABLE=1', '/D_CRT_SECURE_NO_WARNINGS',
            '/I' + str(ROOT), '/I' + str(ROOT / 'hook'), str(cpp),
            *(str(hook) for hook in hooks), '/Fe:' + str(binary),
            '/link', '/BASE:0x10000000', '/DYNAMICBASE:NO', '/FIXED',
            'kernel32.lib', 'user32.lib', 'advapi32.lib'], cwd=folder, check=True)
        subprocess.run([str(binary)], cwd=folder, check=True)


if __name__ == '__main__':
    main()
