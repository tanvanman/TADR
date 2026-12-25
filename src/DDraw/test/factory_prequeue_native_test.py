#!/usr/bin/env python3
"""Execute reviewed selection/card bytes through the real Win32 hook library.

Requires the existing Win32 MSVC environment. No game is launched or attached.
The test executable lives at 0x10000000. Reviewed TA fixture addresses are
rebased by +0x20000000 to avoid Windows NLS mappings at the retail addresses.
Instruction bytes and relative branches stay identical except for relocation
of absolute x87 zero operands. Production hook addresses/comparison signatures
are rebased in the generated test copy only. The original reviewed snapshots
are retained and checked against that narrowly defined relocation.
Only reviewed per-unit selection sections and the card acceptance test execute,
ending at harmless test RET instructions. Squad/category changes are checked
immediately, without a cleanup tick, including additive selection and recall.
This does not test construction, rendering, production queues or multiplayer
simulation.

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

from factory_prequeue_test import SPANS, check_engine as check_preflight_engine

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

# GiveSelectUnits' complete per-unit loop. Its collection/recipient setup and
# outer cleanup are outside this fixture. GiveUnit is a recording bridge; all
# filtering, native iteration and the new per-unit hook execute unchanged.
SHARE_ADDRESS = 0x0049343F
SHARE = bytes.fromhex('''
    8b 16 8b 82 10 01 00 00 83 e0 03 3c 02 74 3d 8b 82 8a 00 00 00 85 c0
    75 33 8b 82 86 00 00 00 85 c0 75 29 66 8b 82 a6 00 00 00 bd 01 00 00
    00 25 ff ff 00 00 8b c8 83 e1 1f d3 e5 c1 e8 05 85 2c 87 75 09 6a 00
    53 52 e8 e5 50 ff ff 8b 44 24 18 83 c6 04 3b f0 75 a9
''')

# Independent literal disassembly through each original next-unit endpoint.
# No surrounding game calls run. Relative branches retain their retail targets;
# only the x87 zero operand is rebased, and a RET replaces the next-unit code.
SELECTION_BLOCKS = (
    ('squad', 0x0048DB28, 0x0048DBD1, 0x0048DB48, 0, bytes.fromhex('''
        8b 96 10 01 00 00 f6 c2 20 0f 84 9a 00 00 00
        d9 86 04 01 00 00 d8 1d 58 d7 4f 00 df e0 f6 c4 40
        0f 84 83 00 00 00 8b 86 fb 00 00 00 85 c0 75 79
        8b 86 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00
        00 00 00 40 74 63 8b 4c 24 24 8b 86 ac 00 00 00
        3b c1 75 44 8b 44 24 14 85 c0 74 30 66 8b 86 a6
        00 00 00 bd 01 00 00 00 25 ff ff 00 00 8b c8 83 e1
        1f d3 e5 8b 4c 24 1c c1 e8 05 85 2c 81 75 20 83
        ca 10 43 89 96 10 01 00 00 eb 1d 83 ca 10 43 89
        96 10 01 00 00 eb 11 8b 44 24 28 85 c0 75 09 83
        e2 ef 89 96 10 01 00 00
    ''')),
    ('category', 0x0048BF75, 0x0048BFE9, 0x0048BF8E, 1, bytes.fromhex('''
        8b 9a 10 01 00 00 f6 c3 20 74 69 d9 82 04 01 00
        00 d8 1d 58 d7 4f 00 df e0 f6 c4 40 74 56 8b 82
        fb 00 00 00 85 c0 75 4c 8b 82 86 00 00 00 85 c0
        74 0c f7 80 10 01 00 00 00 00 00 40 74 36 66 8b
        82 a6 00 00 00 bd 01 00 00 00 25 ff ff 00 00 8b
        c8 83 e1 1f d3 e5 c1 e8 05 85 2c 86 74 05 83 cb
        10 eb 0b 8b 44 24 18 85 c0 75 09 83 e3 ef 89 9a
        10 01 00 00
    ''')),
    ('same type', 0x0048BE89, 0x0048BEED, 0x0048BEA2, 2, bytes.fromhex('''
        8b 9a 10 01 00 00 f6 c3 20 74 59 d9 82 04 01 00
        00 d8 1d 58 d7 4f 00 df e0 f6 c4 40 74 46 8b 82
        fb 00 00 00 85 c0 75 3c 8b 82 86 00 00 00 85 c0
        74 08 85 b0 10 01 00 00 74 2a 33 ff 0f bf 82 a6
        00 00 00 47 8b c8 d3 e7 c1 e8 05 85 7c 84 0c 74
        13 eb 08 90 90 90 90 90 90 90 90 83 cb 10 89 9a
        10 01 00 00
    ''')),
)


# The complete retail per-unit rectangle loop, 48C4A7..48C594, then a test RET.
# Its x87 zero and its reload of the world pointer are the only operands moved.
RECTANGLE_ADDRESS = 0x0048C4A7
RECTANGLE = bytes.fromhex('''
    8b 99 10 01 00 00 f6 c3 20 0f 84 cc 00 00 00 d9 81 04 01 00
    00 d8 1d 58 d7 4f 00 df e0 f6 c4 40 0f 84 b5 00 00 00 8b 81
    fb 00 00 00 85 c0 0f 85 a7 00 00 00 8b 81 86 00 00 00 85 c0
    74 10 f7 80 10 01 00 00 00 00 00 40 0f 84 8d 00 00 00 0f bf
    51 6c 8b ae 1f 43 01 00 0f bf 41 74 2b d5 8b ae 23 43 01 00
    2b c5 81 c2 80 00 00 00 0f bf 69 70 d1 fd 2b c5 83 c0 20 3b
    d7 7c 46 3b 54 24 10 7f 40 3b 44 24 14 7c 3a 3b 44 24 18 7f
    34 8b 44 24 20 85 c0 75 0b 83 cb 10 89 99 10 01 00 00 eb 13
    8b c3 8b d3 f7 d0 33 d0 83 e2 10 33 d3 89 91 10 01 00 00 8b
    35 e8 1d 51 00 c7 44 24 1c 01 00 00 00 8b 81 10 01 00 00 c1
    e8 04 a8 01 74 0d 8b 44 24 30 89 4c 24 28 40 89 44 24 30 8b
    54 24 24 81 c1 18 01 00 00 3b 4a 6b 0f 86 12 ff ff ff
''')
RECTANGLE_WORLD = 0x0048C55C - RECTANGLE_ADDRESS

# The complete unit cycling routine. Its one call, the menu refresh 0x491D70, is a stub that counts.
CYCLE_ADDRESS = 0x0048D790
CYCLE = bytes.fromhex('''
    53 55 56 57 8b 3d e8 1d 51 00 33 c9 8b d7 33 db 8a 8f 43 2a
    00 00 8b c1 03 d1 c1 e0 05 03 c1 8d 04 80 8b b4 42 ca 1b 00
    00 8d ac 42 63 1b 00 00 8b 94 42 ce 1b 00 00 3b f2 0f 87 95
    00 00 00 8b 8e 10 01 00 00 f6 c1 20 74 3e d9 86 04 01 00 00
    d8 1d 58 d7 4f 00 df e0 f6 c4 40 74 2b 8b 86 fb 00 00 00 85
    c0 75 21 8b 86 86 00 00 00 85 c0 74 09 f6 80 13 01 00 00 40
    74 0e 85 db 75 02 8b de c1 e9 04 f6 c1 01 75 0c 81 c6 18 01
    00 00 3b f2 76 ad eb 40 8b 87 57 43 01 00 8b 8f 5b 43 01 00
    3b c1 77 23 b9 2f ff ff ff 8b b8 10 01 00 00 05 18 01 00 00
    23 f9 89 78 f8 8b 15 e8 1d 51 00 3b 82 5b 43 01 00 76 e2 6a
    00 e8 12 45 00 00 8b 3d e8 1d 51 00 85 db ba 10 00 00 00 0f
    84 97 00 00 00 8b 4d 6b 81 c6 18 01 00 00 3b f1 77 76 f6 86
    10 01 00 00 20 74 33 d9 86 04 01 00 00 d8 1d 58 d7 4f 00 df
    e0 f6 c4 40 74 20 8b 86 fb 00 00 00 85 c0 75 16 8b 86 86 00
    00 00 85 c0 74 18 f7 80 10 01 00 00 00 00 00 40 75 0c 81 c6
    18 01 00 00 3b f1 77 30 eb b8 8b 86 10 01 00 00 0b c2 89 86
    10 01 00 00 a1 e8 1d 51 00 66 c7 80 9c 7e 03 00 00 00 8b 3d
    e8 1d 51 00 66 09 97 be 7e 03 00 5f 5e 5d 5b c3 8b 83 10 01
    00 00 0b c2 89 83 10 01 00 00 8b 3d e8 1d 51 00 66 09 97 be
    7e 03 00 5f 5e 5d 5b c3
''')
CYCLE_ZEROS = (0x0048D7DA, 0x0048D887)
CYCLE_WORLDS = (0x0048D796, 0x0048D84B, 0x0048D860, 0x0048D8D5, 0x0048D8E4, 0x0048D904)


def relocate_x87(data):
    """Change only the absolute zero address in one reviewed FLD/FCOMP span."""
    assert len(data) == 14 and data[:2] in (b'\xd9\x85', b'\xd9\x82', b'\xd9\x81', b'\xd9\x86', b'\xd9\x87')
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
    assert count == 6, f'Unexpected comparison signature count: {count}'
    return rebase_literals(source)


HARNESS = r'''
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <map>
#include <mutex>
#include <utility>
#include <vector>
#include "hook/hook.h"
#include "FactoryPrequeue.h"
static_assert(sizeof(void*)==4,"Use the Win32 MSVC environment");
constexpr int TAInGame=6,Player_LocalHuman=1;
constexpr unsigned WATCH=0x40,builder=0x40;
struct PlayerInfo {unsigned PropertyMask=0;};
struct PlayerStruct {
    int PlayerActive=1;BYTE toPlayerType[0x73-4]={};
    char My_PlayerType=Player_LocalHuman;
    ::PlayerInfo* PlayerInfo=nullptr;
};
static_assert(offsetof(PlayerStruct,My_PlayerType)==0x73,"Native owner kind");
#pragma pack(push,1)
struct Position_Dword { int X=0,Z=0,Y=0; };
struct UnitOrdersStruct {
    void* functionPtrPtr=nullptr;BYTE COBHandler_index=0,State=0;WORD unknow_1=0,field_8=0;
    DWORD unknow_0=0;UnitStruct* Unit_ptr=nullptr;DWORD field_12=0;
    UnitStruct* AttackTargat=nullptr;DWORD field_1A=0;UnitOrdersStruct* ThisPTR=nullptr;
    Position_Dword Pos;BYTE data3[4]={};short RemeberX=0,RemeberY=0;
    DWORD BuildUnitID=0;int BuildCount=0,OrderParameter3=0;
    DWORD Order_State=0,StartTime=0;UnitOrdersStruct* NextOrder=nullptr;
    DWORD mask=0,Order_CallBack=0;
};
struct COBHandle {BYTE prefix[0x15]={};const char* technicalName=nullptr;};
constexpr unsigned WTM_Stockpile=1u<<28,cancloak=0x2000,UnitSelected_State=0x10;
struct WeaponStruct {BYTE toMask[0x111]={};unsigned WeaponTypeMask=0;};
struct UnitDefStruct {
    BYTE toWeapons[0x1ee]={};WeaponStruct *weapon1=nullptr,*weapon2=nullptr,*weapon3=nullptr;
    BYTE toGui[0x22e-0x1fa]={};BYTE GUINum=1,bmcode=0;
    BYTE toFlags[0x241-0x230]={};unsigned UnitTypeMask_0=builder,UnitTypeMask_1=0;
};
struct UnitStruct {
    int IsUnit=0;BYTE toOrders[0x5c-4]={};UnitOrdersStruct* UnitOrders=nullptr;
    BYTE toTransport[0x86-0x60]={};
    union {UnitStruct* Transporter=nullptr;UnitStruct* TransporterUnit_p;};
    BYTE toType[0x92-0x8a]={};UnitDefStruct* UnitType=nullptr;
    PlayerStruct* Owner_PlayerPtr0=nullptr;
    union {void* script=nullptr;void* UnkPTR2;};
    union {void* object=nullptr;void* Object3do;};
    DWORD order=0;short UnitID=1,UnitInGameIndex=1;
    BYTE toSquad[0xac-0xaa]={};DWORD SquadNumber=1;
    BYTE toCooldown[0xfb-0xb0]={};DWORD TransferCooldown=0;
    BYTE cOwnerID=1;BYTE toNano[4]={};float Nanoframe=0.75f;
    short Health=1;BYTE toState[6]={};DWORD UnitSelected=0x30000030u;
    BYTE tail[4]={};
};
#pragma pack(pop)
static_assert(sizeof(UnitDefStruct)==0x249,"Native definition stride");
static_assert(offsetof(UnitStruct,Transporter)==0x86,"Native transport field");
static_assert(offsetof(UnitStruct,TransferCooldown)==0xfb,"Native transfer cooldown");
static_assert(offsetof(UnitStruct,SquadNumber)==0xac,"Native squad membership");
static_assert(sizeof(UnitOrdersStruct)==0x56,"Native order stride");
static_assert(sizeof(COBHandle)==0x19,"Native action-table stride");
struct TAdynmemStruct {
    UnitStruct* BeginUnitsArray_p=nullptr;UnitStruct* EndOfUnitsArray_p=nullptr;
    UnitDefStruct* UnitDef=nullptr;unsigned UNITINFOCount=0;
    int GameTime=100;char LocalHumanPlayer_PlayerID=1;
    unsigned short ShowRangeUnitIndex=0;
    void* FeatureMap=nullptr;
    PlayerStruct Players[10];
};
struct Shared {int TAProgress=TAInGame;bool PlayingDemo=false;int ehaOff=0;} shared;
Shared* DataShare=&shared;
TAdynmemStruct* currentWorld=nullptr;
TAdynmemStruct** TAmainStruct_PtrPtr=&currentWorld;
COBHandle* actionBegin=nullptr;
COBHandle* actionEnd=nullptr;
COBHandle** COBSciptHandler_Begin=&actionBegin;
COBHandle** COBSciptHandler_End=&actionEnd;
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
static const BYTE shareBytes[]={// SHARE_BYTES
};
static const BYTE rectangleBytes[]={// RECTANGLE_BYTES
};
static void* rectangleEntry=reinterpret_cast<void*>(0x0048c4a7u);
static BYTE rectangleWorldBytes[0x38000]={}; // The map scroll, unit array and refresh flag.
static BYTE* rectangleWorld=rectangleWorldBytes;
static DWORD rectangleFirst=0,rectangleLeft=0,rectangleStack[16]={};
static const BYTE cycleBytes[]={// CYCLE_BYTES
};
static const unsigned cycleWorlds[]={// CYCLE_WORLDS
};
static void* cycleEntry=reinterpret_cast<void*>(0x0048d790u);
static unsigned menuRefreshes;
static void* shareEntry=reinterpret_cast<void*>(0x0049343fu);
static UnitStruct** shareBegin=nullptr;
static UnitStruct** shareEnd=nullptr;
static DWORD shareRestrictions[2]={};
static std::vector<UnitStruct*> givenUnits;
static DWORD beforeEsp=0,afterEsp=0;
static DWORD resultEsi=0,resultEbp=0,resultEbx=0,resultEdi=0,resultEdx=0,resultEcx=0,resultEax=0;
// SELECTION_ARRAYS
struct SelectionBlock {
    const char* name;unsigned address,gate,kind;const BYTE* bytes;std::size_t size;
};
const SelectionBlock selectionBlocks[]={
// SELECTION_TABLE
};
static void* selectionEntry=nullptr;
static DWORD selectionEsi=0,selectionEdx=0,selectionStack[16]={};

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

// The native loop reads its end pointer at [ESP+18h]. Supply that caller local
// and otherwise retain the retail iterator, filters, GiveUnit call and branch.
__declspec(naked) void __cdecl RunShare(){
    __asm {
        pushad
        pushfd
        sub esp,0x40
        mov eax,shareEnd
        mov dword ptr [esp+0x14],eax
        mov esi,shareBegin
        lea edi,shareRestrictions
        mov ebx,0x3456789a
        mov ebp,0x12345678
        mov ecx,0x56789abc
        mov eax,0x6789abcd
        mov beforeEsp,esp
        call dword ptr [shareEntry]
        mov afterEsp,esp
        mov resultEsi,esi
        mov resultEdi,edi
        mov resultEbx,ebx
        mov resultEbp,ebp
        mov resultEcx,ecx
        mov resultEdx,edx
        mov resultEax,eax
        add esp,0x40
        popfd
        popad
        ret
    }
}

// Entry state of the retail loop: ECX unit, ESI world, EDI left edge; the other
// edges, Shift flag, owner, last selected unit and count are caller locals.
__declspec(naked) void __cdecl RunCycle(){
    __asm {
        pushad
        pushfd
        mov beforeEsp,esp
        call dword ptr [cycleEntry]
        mov afterEsp,esp
        popfd
        popad
        ret
    }
}

__declspec(naked) void __cdecl RunRectangle(){
    __asm {
        pushad
        pushfd
        sub esp,0x40
        lea esi,rectangleStack
        mov edi,esp
        mov ecx,16
        rep movsd
        mov ecx,rectangleFirst
        mov esi,rectangleWorld
        mov edi,rectangleLeft
        mov beforeEsp,esp
        call dword ptr [rectangleEntry]
        mov afterEsp,esp
        lea edi,rectangleStack
        mov esi,esp
        mov ecx,16
        rep movsd
        add esp,0x40
        popfd
        popad
        ret
    }
}

void __stdcall RecordGivenUnit(UnitStruct* unit,void* recipient,unsigned reason){
    assert(recipient==reinterpret_cast<void*>(0x3456789au)&&reason==0);
    givenUnits.push_back(unit);
}

// Caller-owned locals reproduce the retail stack offsets consumed by these
// blocks. Copying them before CALL leaves the hook/branch instructions intact.
__declspec(naked) void __cdecl RunSelection() {
    __asm {
        pushad
        pushfd
        sub esp,0x40
        lea esi,selectionStack
        mov edi,esp
        mov ecx,16
        rep movsd
        mov esi,selectionEsi
        mov edx,selectionEdx
        mov ebp,0x12345678
        mov ebx,0
        mov edi,0x3456789a
        mov ecx,0x56789abc
        mov eax,0x6789abcd
        mov beforeEsp,esp
        call dword ptr [selectionEntry]
        mov afterEsp,esp
        mov resultEsi,esi
        mov resultEbp,ebp
        mov resultEbx,ebx
        mov resultEdi,edi
        mov resultEdx,edx
        mov resultEcx,ecx
        add esp,0x40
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
    UnitOrdersStruct orders[4];COBHandle handlers[32];
    Fixture(){
        world.BeginUnitsArray_p=units;world.EndOfUnitsArray_p=units+3;
        world.UnitDef=definitions;world.UNITINFOCount=3;
        world.Players[1].PlayerInfo=&info;
        for(unsigned i=1;i<4;++i){
            units[i].UnitInGameIndex=static_cast<short>(i);
            units[i].UnitType=definitions+1;
            units[i].Owner_PlayerPtr0=&world.Players[1];
        }
        handlers[1].technicalName="GetBuilt";
        handlers[2].technicalName="BuildingBuild";
        handlers[3].technicalName="Standing_MoveOrder";
        handlers[4].technicalName="Standing_FireOrder";
        actionBegin=handlers;actionEnd=handlers+32;
        currentWorld=&world;
    }
    UnitStruct* Lab(){return units+1;}
    UnitStruct* MakeProduct(){
        UnitStruct* child=units+1;UnitStruct* factory=units+2;
        factory->Nanoframe=0;factory->UnitOrders=orders+1;
        child->UnitID=2;child->UnitType=definitions+2;child->IsUnit=1;
        child->UnitSelected&=~0x20000000u;child->TransporterUnit_p=factory;
        definitions[2].bmcode=1;definitions[2].GUINum=0;definitions[2].UnitTypeMask_0=0;
        child->UnitOrders=orders;
        orders[0].COBHandler_index=1;orders[0].Unit_ptr=child;
        orders[0].AttackTargat=factory;orders[0].Order_State=0x225u;
        orders[0].StartTime=world.GameTime;
        orders[1].COBHandler_index=2;orders[1].Unit_ptr=factory;
        orders[1].AttackTargat=child;orders[1].Order_State=1;
        return child;
    }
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

void CheckSelection(Fixture& fixture,const SelectionBlock& block,bool selected,
    DWORD typeMask=2u,DWORD squad=7u,bool additive=false,bool filter=false,
    UnitStruct* unit=nullptr){
    if(!unit)unit=fixture.Lab();
    DWORD mask[16]={};mask[0]=typeMask;
    std::memset(selectionStack,0,sizeof(selectionStack));
    selectionEntry=reinterpret_cast<void*>(block.address);
    selectionEdx=reinterpret_cast<DWORD>(unit);
    if(block.kind==0){
        selectionEsi=reinterpret_cast<DWORD>(unit);
        selectionStack[4]=filter?1u:0u; // callee [esp+14h]
        selectionStack[6]=reinterpret_cast<DWORD>(mask); // [esp+1Ch]
        selectionStack[8]=squad; // [esp+24h]
        selectionStack[9]=additive?1u:0u; // [esp+28h]
    }else if(block.kind==1){
        selectionEsi=reinterpret_cast<DWORD>(mask);
        selectionStack[5]=additive?1u:0u; // [esp+18h]
    }else{
        selectionEsi=0x40000000u; // transport-state mask
        selectionStack[2]=typeMask; // inline type bitmap at [esp+0Ch]
    }
    UnitStruct expectedUnits[4];std::memcpy(expectedUnits,fixture.units,sizeof(expectedUnits));
    auto& expected=expectedUnits[unit-fixture.units];
    if(selected)expected.UnitSelected|=0x10u;else expected.UnitSelected&=~0x10u;
    const auto owner=Image(fixture.world.Players[1]);
    const auto definitions=Image(fixture.definitions);
    WORD fpBefore=0,fpAfter=0;
    __asm fnstsw fpBefore
    RunSelection();
    __asm fnstsw fpAfter
    assert(beforeEsp==afterEsp);
    assert(resultEsi==selectionEsi);
    if(block.kind!=0)assert(resultEdx==reinterpret_cast<DWORD>(unit));
    assert((fpBefore&0x3800u)==(fpAfter&0x3800u));
    assert(Image(fixture.units)==Image(expectedUnits));
    assert(Image(fixture.world.Players[1])==owner&&Image(fixture.definitions)==definitions);
    // This is the observable result before any tick or subsequent order.
    assert(RunCard(unit)==(selected?1u:0u));
}

void MissingSelectionHooksReproduce(){
    for(const auto& block:selectionBlocks){
        if(block.kind==2)continue; // Same-type never deselects natively.
        Fixture f;FactoryPrequeue::Install();assert(g_installed);
        unsigned index=kHookCount;
        for(unsigned i=0;i<kHookCount;++i)if(kSites[i].address==block.gate)index=i;
        assert(index<kHookCount&&g_hooks[index]);
        g_hooks[index].reset();Flush();
        // Without the hook, recalling another group leaves the clicked lab in it.
        f.Lab()->SquadNumber=1;CheckSelection(f,block,true,0);CheckTick(f,true);
        FactoryPrequeue::Shutdown();Flush();
        std::printf("Native stale-selection regression reproduced: %s\n",block.name);
    }
}

void NativeSelectionChanges(){
    FactoryPrequeue::Install();assert(g_installed);Flush();
    for(const auto& block:selectionBlocks){
        // An unfinished factory leaves every group, whether or not it matches,
        // was clicked before, or Shift is held.
        for(bool clicked:{false,true})for(bool matches:{false,true})for(bool additive:{false,true}){
            Fixture f;if(!clicked)f.Lab()->UnitSelected&=~0x10u;
            f.Lab()->SquadNumber=matches?7:1;
            CheckSelection(f,block,false,matches?2u:0u,7,additive);}
        // Finished factories keep the native rules.
        {Fixture f;f.Lab()->Nanoframe=0;f.Lab()->UnitSelected&=~0x10u;f.Lab()->SquadNumber=7;
            CheckSelection(f,block,true);}
        {Fixture f;f.Lab()->Nanoframe=0;f.Lab()->UnitSelected&=~0x10u;f.Lab()->SquadNumber=1;
            CheckSelection(f,block,false,0);}
        {Fixture f;f.Lab()->Nanoframe=0;f.Lab()->SquadNumber=1;
            CheckSelection(f,block,block.kind==2,0);}
        {Fixture f;f.Lab()->Nanoframe=0;f.Lab()->SquadNumber=1;
            CheckSelection(f,block,true,0,7,true);}
        // A mobile unit on the pad is never selected by a group.
        {Fixture f;auto* child=f.MakeProduct();child->UnitSelected&=~0x10u;child->SquadNumber=7;
            assert(!FactoryPrequeue::CanSelect(child));CheckSelection(f,block,false,4u,7u);}
    }
    // Recall the army: the clicked lab is gone immediately, so a command's
    // selected-unit enumeration cannot include it or change its rally point.
    const auto& squad=selectionBlocks[0];
    {Fixture f;f.Lab()->SquadNumber=1;
        f.units[0].UnitSelected&=~0x10u;f.units[3].UnitSelected&=~0x10u;
        auto* army=f.units+2;army->Nanoframe=0;army->IsUnit=1;
        army->SquadNumber=7;army->UnitSelected&=~0x10u;
        CheckSelection(f,squad,false,2,7,false,false,f.Lab());
        CheckSelection(f,squad,true,2,7,false,false,army);}
    // The native tick clears a stale selected bit on a mobile unit on the pad.
    {Fixture f;f.MakeProduct();CheckTick(f,false);}
    FactoryPrequeue::Shutdown();Flush();
}

// Runs the retail loop over slots 1..3 and returns its own selection count.
unsigned RunBox(Fixture& f,bool shift,int left,int right){
    BYTE owner[0x70]={};auto* last=f.units+3;std::memcpy(owner+0x6b,&last,sizeof(last));
    // Native stack offset N is slot (N-4)/4 before the CALL.
    std::memset(rectangleStack,0,sizeof(rectangleStack));
    rectangleStack[3]=static_cast<DWORD>(right);  // [esp+10h]
    rectangleStack[4]=0;                          // [esp+14h] top
    rectangleStack[5]=1000;                       // [esp+18h] bottom
    rectangleStack[7]=shift?1u:0u;                // [esp+20h]
    rectangleStack[8]=reinterpret_cast<DWORD>(owner); // [esp+24h]
    rectangleFirst=reinterpret_cast<DWORD>(f.units+1);
    rectangleLeft=static_cast<DWORD>(left);
    WORD fpBefore=0,fpAfter=0;
    __asm fnstsw fpBefore
    RunRectangle();
    __asm fnstsw fpAfter
    assert(beforeEsp==afterEsp&&(fpBefore&0x3800u)==(fpAfter&0x3800u));
    return rectangleStack[11];                    // [esp+30h]
}
void NativeRectangle(){
    FactoryPrequeue::Install();assert(g_installed);Flush();
    const auto place=[](UnitStruct& unit,short x){
        auto* bytes=reinterpret_cast<BYTE*>(&unit);const short z=100,height=0;
        std::memcpy(bytes+0x6c,&x,2);std::memcpy(bytes+0x70,&height,2);std::memcpy(bytes+0x74,&z,2);};
    const auto selected=[](const UnitStruct& unit){return (unit.UnitSelected&0x10u)!=0;};
    // Slot 1: unit on the pad. Slot 2: its finished factory. Slot 3: an
    // unfinished factory elsewhere. The caller clears selection without Shift.
    const auto setup=[&](Fixture& f){f.MakeProduct();
        for(unsigned i=1;i<4;++i){place(f.units[i],i==3?600:100);f.units[i].UnitSelected&=~0x10u;}};
    // One selected unit is what makes TA show that unit's build menu.
    for(bool shift:{false,true}){
        Fixture f;setup(f);assert(RunBox(f,shift,0,400)==1);
        assert(!selected(f.units[1])&&selected(f.units[2]));
        assert(rectangleStack[9]==reinterpret_cast<DWORD>(f.units+2));}
    // A finished factory beside an unfinished one is selected alone.
    {Fixture f;setup(f);assert(RunBox(f,false,0,1000)==1);
        assert(!selected(f.units[1])&&selected(f.units[2])&&!selected(f.units[3]));}
    // So is a finished constructor beside the factory it is building.
    {Fixture f;setup(f);auto& con=f.units[2];f.units[1].UnitSelected&=~0x20u;
        f.definitions[2].bmcode=1;f.definitions[2].GUINum=2;f.definitions[2].UnitTypeMask_0=builder;
        con.UnitID=2;con.UnitType=f.definitions+2;con.IsUnit=1;con.UnitOrders=nullptr;con.UnitSelected&=~0x20000000u;
        assert(FactoryPrequeue::CanSelect(f.units+3));
        assert(RunBox(f,false,0,1000)==1&&selected(con)&&!selected(f.units[3]));}
    // A box never selects an unfinished factory, even on its own.
    for(bool shift:{false,true}){
        Fixture f;setup(f);assert(RunBox(f,shift,500,1000)==0&&!selected(f.units[3]));}
    // Clicked before a Shift box: toggled off inside it, kept outside it.
    {Fixture f;setup(f);f.units[3].UnitSelected|=0x10u;
        assert(RunBox(f,true,500,1000)==0&&!selected(f.units[3]));}
    {Fixture f;setup(f);f.units[3].UnitSelected|=0x10u;
        assert(RunBox(f,true,0,400)==2&&selected(f.units[2])&&selected(f.units[3]));}
    // Finished units are untouched by the exclusion.
    {Fixture f;setup(f);f.units[1].Nanoframe=0;f.units[1].TransporterUnit_p=nullptr;f.units[3].Nanoframe=0;
        assert(RunBox(f,false,0,1000)==3);}
    FactoryPrequeue::Shutdown();Flush();
    std::puts("Native rectangle loop: finished units only, unfinished factories and products left out, Shift preserved");
}

void NativeCycle(){
    // Slot 1 is an unfinished factory; slots 2 and 3 are finished units.
    const auto cycle=[](Fixture& f){
        auto* first=f.units+1;auto* last=f.units+3; // Unit array, then player 0's units.
        std::memcpy(rectangleWorldBytes+0x14357,&first,sizeof(first));
        std::memcpy(rectangleWorldBytes+0x1435b,&last,sizeof(last));
        std::memcpy(rectangleWorldBytes+0x1bca,&first,sizeof(first));
        std::memcpy(rectangleWorldBytes+0x1bce,&last,sizeof(last));
        menuRefreshes=0;RunCycle();assert(beforeEsp==afterEsp);
        unsigned selected=0;
        for(unsigned i=1;i<4;++i)if(f.units[i].UnitSelected&0x10u)selected|=1u<<i;
        return selected;
    };
    const auto setup=[](Fixture& f,unsigned selected,bool finished=true){
        for(unsigned i=1;i<4;++i){
            f.units[i].UnitSelected&=~0x10u;if(selected&(1u<<i))f.units[i].UnitSelected|=0x10u;
            if(i>1&&finished)f.units[i].Nanoframe=0;}
    };
    FactoryPrequeue::Install();assert(g_installed);Flush();
    // Only the clicked factory: its menu goes too.
    {Fixture f;setup(f,1u<<1);assert(cycle(f)==1u<<2&&menuRefreshes==1);}
    {Fixture f;setup(f,1u<<1|1u<<2);assert(cycle(f)==1u<<2&&menuRefreshes==1);} // With a finished unit.
    {Fixture f;setup(f,1u<<2);assert(cycle(f)==1u<<3);}          // Native stepping.
    {Fixture f;setup(f,1u<<3);assert(cycle(f)==1u<<2);}          // Native wrap-around.
    {Fixture f;setup(f,0);assert(cycle(f)==1u<<2&&menuRefreshes==0);} // Never the factory itself.
    {Fixture f;setup(f,1u<<1,false);assert(cycle(f)==1u<<1);}    // No other unit: it stays.
    unsigned index=kHookCount;
    for(unsigned i=0;i<kHookCount;++i)if(kSites[i].address==0x0048d7e8u)index=i;
    assert(index<kHookCount&&g_hooks[index]);g_hooks[index].reset();Flush();
    // Without the hook the clicked factory stays beside the newly selected unit.
    {Fixture f;setup(f,1u<<1);assert(cycle(f)==(1u<<1|1u<<2)&&menuRefreshes==0);}
    FactoryPrequeue::Shutdown();Flush();
    std::puts("Native unit cycling: a clicked factory is dropped; regression reproduced without the hook");
}

void CheckShare(std::vector<UnitStruct*> entries,const std::vector<UnitStruct*>& expected,
    bool allStoppedAtHook=false){
    assert(!entries.empty());
    std::vector<std::vector<BYTE>> images;
    for(auto* unit:entries)images.push_back(Image(*unit));
    shareBegin=entries.data();shareEnd=shareBegin+entries.size();givenUnits.clear();
    WORD fpBefore=0,fpAfter=0;
    __asm fld1
    __asm fnstsw fpBefore
    RunShare();
    __asm fnstsw fpAfter
    __asm fstp st(0)
    assert(beforeEsp==afterEsp&&fpBefore==fpAfter);
    assert(givenUnits==expected);
    assert(resultEsi==reinterpret_cast<DWORD>(shareEnd)&&resultEax==reinterpret_cast<DWORD>(shareEnd));
    assert(resultEdi==reinterpret_cast<DWORD>(shareRestrictions)&&resultEbx==0x3456789au);
    if(allStoppedAtHook){
        assert(resultEbp==0x12345678u&&resultEcx==0x56789abcu);
        assert(resultEdx==reinterpret_cast<DWORD>(entries.back()));
    }
    for(unsigned i=0;i<entries.size();++i)assert(Image(*entries[i])==images[i]);
}

void NativeSharingChanges(){
    // Record the final GiveUnit invocation without creating packets or changing
    // ownership. Every preceding instruction is the actual per-unit loop.
    BYTE jump[5]={0xe9};const DWORD displacement=static_cast<DWORD>(
        reinterpret_cast<std::uintptr_t>(RecordGivenUnit)-0x00488570u-5);
    std::memcpy(jump+1,&displacement,4);
    std::memcpy(reinterpret_cast<void*>(0x00488570u),jump,sizeof(jump));
    FactoryPrequeue::Install();assert(g_installed);Flush();
    unsigned shareIndex=kHookCount;
    for(unsigned i=0;i<kHookCount;++i)if(kSites[i].address==0x00493441u)shareIndex=i;
    assert(shareIndex<kHookCount&&g_hooks[shareIndex]);
    g_hooks[shareIndex].reset();Flush();
    // Negative control: the old native share path accepts fractional factories
    // and detached products; the attached product is still blocked natively.
    {Fixture f;CheckShare({f.Lab()},{f.Lab()});}
    {Fixture f;auto* child=f.MakeProduct();child->TransporterUnit_p=nullptr;
        CheckShare({child},{child});}
    {Fixture f;auto* child=f.MakeProduct();CheckShare({child},{});}
    FactoryPrequeue::Shutdown();FactoryPrequeue::Install();assert(g_installed);Flush();
    for(bool product:{false,true})for(bool attached:{false,true}){
        Fixture f;auto* unit=product?f.MakeProduct():f.Lab();
        unit->TransporterUnit_p=attached?f.units+3:nullptr;
        for(DWORD bits:{0u,0x80000000u,1u,0x3e800000u,0x3f400000u,0x3f800000u,
                0x80000001u,0xbf000000u,0x7f800000u,0xff800000u,0x7f800001u,0x7fc00001u}){
            std::memcpy(&unit->Nanoframe,&bits,sizeof(bits));
            const bool unfinished=(bits&0x7fffffffu)!=0;
            const std::vector<UnitStruct*> expected=!unfinished&&!attached
                ?std::vector<UnitStruct*>{unit}:std::vector<UnitStruct*>{};
            CheckShare({unit},expected,unfinished);
        }
    }
    {Fixture f;auto* child=f.MakeProduct();UnitStruct units[6];
        for(auto& unit:units){unit=f.units[2];unit.TransporterUnit_p=nullptr;unit.Nanoframe=0;}
        units[1].Nanoframe=0.5f; // unfinished stationary factory
        units[2]=*child;units[2].TransporterUnit_p=nullptr; // unfinished detached product
        units[3]=*child; // unfinished attached product
        units[5].Nanoframe=-0.0f;
        CheckShare({units,units+1,units+2,units+3,units+4,units+5},
            {units,units+4,units+5});}
    // Finished units still encounter native flight, transported/carrying and
    // recipient-type restrictions; a blocked entry never aborts later entries.
    {Fixture f;UnitStruct units[6];
        for(auto& unit:units){unit=*f.Lab();unit.Nanoframe=0;}
        units[0].UnitSelected=(units[0].UnitSelected&~3u)|2u;
        *reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(units+1)+0x8a)=1;
        units[2].TransporterUnit_p=f.units+2;
        units[3].UnitID=2;shareRestrictions[0]=1u<<2;
        CheckShare({units,units+1,units+2,units+3,units+4,units+5},{units+4,units+5});
        shareRestrictions[0]=0;}
    FactoryPrequeue::Shutdown();Flush();
    std::puts("Native sharing: unfinished factories/products refused, mixed completed entries shared, native restrictions and selection/progress preserved");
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
    for(const auto& block:selectionBlocks)
        std::memcpy(reinterpret_cast<void*>(block.address),block.bytes,block.size);
    std::memcpy(reinterpret_cast<void*>(0x0049343fu),shareBytes,sizeof(shareBytes));
    std::memcpy(rectangleEntry,rectangleBytes,sizeof(rectangleBytes));
    {BYTE** world=&rectangleWorld;
        std::memcpy(reinterpret_cast<BYTE*>(rectangleEntry)+RECTANGLE_WORLD,&world,sizeof(world));
        std::memcpy(cycleEntry,cycleBytes,sizeof(cycleBytes));
        for(unsigned offset:cycleWorlds)std::memcpy(reinterpret_cast<BYTE*>(cycleEntry)+offset,&world,sizeof(world));}
    {BYTE stub[]={0xff,0x05,0,0,0,0,0xc2,0x04,0x00}; // inc [menuRefreshes]; ret 4
        const unsigned* counter=&menuRefreshes;std::memcpy(stub+2,&counter,sizeof(counter));
        std::memcpy(reinterpret_cast<void*>(0x00491d70u),stub,sizeof(stub));}
    const BYTE accepted[]={0xb8,0x01,0,0,0,0xc3};
    const BYTE rejected[]={0x31,0xc0,0xc3};
    std::memcpy(reinterpret_cast<void*>(0x0041abebu),accepted,sizeof(accepted));
    std::memcpy(reinterpret_cast<void*>(0x0041ac73u),rejected,sizeof(rejected));
    for(const auto& span:nativeSpans)
        assert(std::memcmp(reinterpret_cast<void*>(span.address),span.bytes,span.size)==0);
    Flush();
    {
        Fixture f;FactoryPrequeue::Install();assert(g_installed&&kHookCount==12);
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
    MissingSelectionHooksReproduce();NativeSelectionChanges();NativeRectangle();NativeCycle();NativeSharingChanges();
    for(const auto& span:nativeSpans)
        assert(std::memcmp(reinterpret_cast<void*>(span.address),span.bytes,span.size)==0);
    for(auto* memory:regions)assert(VirtualFree(memory,0,MEM_RELEASE));
    std::puts("Rebased native Win32 factory prequeue: real hooks, groups and boxes without unfinished factories, tick/card acceptance, fallback guards, stack/registers, x87 balance and unchanged Nano passed");
}
'''


def byte_array(data):
    return ','.join(f'0x{value:02x}' for value in data)


def check_engine(path):
    check_preflight_engine(path)
    data = path.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    optional = pe+24
    optional_size = struct.unpack_from('<H', data, pe+20)[0]
    image_base = struct.unpack_from('<I', data, optional+28)[0]
    for i in range(struct.unpack_from('<H', data, pe+6)[0]):
        header = optional+optional_size+40*i
        virtual_size, rva, raw_size, raw_offset = struct.unpack_from('<IIII', data, header+8)
        offset = SHARE_ADDRESS-image_base-rva
        if 0 <= offset and offset+len(SHARE) <= min(raw_size, virtual_size):
            assert data[raw_offset+offset:raw_offset+offset+len(SHARE)] == SHARE
            print('Read-only native sharing-loop check: 87 reviewed instruction bytes matched')
            return
    raise AssertionError('Native sharing loop is outside PE file data')


def emit(folder):
    folder.mkdir(parents=True, exist_ok=True)
    arrays, table = [], []
    for index, (address, encoded) in enumerate(SPANS):
        data = bytes.fromhex(encoded)
        is_comparison = (len(data) == 14 and data[:2] in
                         (b'\xd9\x85', b'\xd9\x82', b'\xd9\x81', b'\xd9\x86', b'\xd9\x87')
                         and data[6:8] == b'\xd8\x1d')
        relocated = relocate_x87(data) if is_comparison else data
        arrays.append(f'static const BYTE reviewedSpan{index}[]={{' + byte_array(data) + '};')
        arrays.append(f'static const BYTE span{index}[]={{' + byte_array(relocated) + '};')
        table.append(f'    {{0x{address:08x}u,0x{address + REBASE:08x}u,reviewedSpan{index},span{index},sizeof(span{index})}},')
    assert len(TICK) == 0x48AE60 - TICK_ADDRESS
    assert len(CARD) == 0x41ABEB - CARD_ADDRESS
    assert len(SHARE) == 0x493496 - SHARE_ADDRESS
    for address in (0x493441,0x49348b):
        expected = next(bytes.fromhex(encoded) for start, encoded in SPANS if start == address)
        assert SHARE[address-SHARE_ADDRESS:address-SHARE_ADDRESS+len(expected)] == expected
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
                   (0x0041ABEB, 6), (0x0041AC73, 3), (SHARE_ADDRESS, len(SHARE)+1)))
    ranges.append((RECTANGLE_ADDRESS, len(RECTANGLE)+1))
    ranges.append((CYCLE_ADDRESS, len(CYCLE)))
    ranges.extend((address, len(data)+1) for _, address, _, _, _, data in SELECTION_BLOCKS)
    regions = sorted({point & ~0xffff for address, size in ranges
                      for point in (address, address + size - 1)})
    assert regions == [0x00410000, 0x00480000, 0x00490000, 0x004f0000]
    source = source.replace('// REGION_BASES', ','.join(f'0x{base + REBASE:08x}u' for base in regions))
    relocated_tick = TICK[:16] + relocate_x87(TICK[16:30]) + TICK[30:]
    assert relocated_tick[:24] == TICK[:24] and relocated_tick[28:] == TICK[28:]
    source = source.replace('// TICK_BYTES', byte_array(relocated_tick))
    source = source.replace('// CARD_BYTES', byte_array(CARD))
    zero = 0x48C4B6 - RECTANGLE_ADDRESS
    assert RECTANGLE[RECTANGLE_WORLD-2:RECTANGLE_WORLD+4] == bytes.fromhex('8b 35 e8 1d 51 00')
    rectangle = RECTANGLE[:zero] + relocate_x87(RECTANGLE[zero:zero+14]) + RECTANGLE[zero+14:]
    source = source.replace('// RECTANGLE_BYTES', byte_array(rectangle+b'\xc3'))
    source = source.replace('RECTANGLE_WORLD', str(RECTANGLE_WORLD))
    cycle = CYCLE
    for point in CYCLE_ZEROS:
        start = point - CYCLE_ADDRESS
        cycle = cycle[:start] + relocate_x87(cycle[start:start+14]) + cycle[start+14:]
    for point in CYCLE_WORLDS:
        assert CYCLE[point-CYCLE_ADDRESS:point-CYCLE_ADDRESS+4] == bytes.fromhex('e8 1d 51 00')
    source = source.replace('// CYCLE_BYTES', byte_array(cycle))
    source = source.replace('// CYCLE_WORLDS', ','.join(str(point-CYCLE_ADDRESS) for point in CYCLE_WORLDS))
    source = source.replace('// SHARE_BYTES', byte_array(SHARE+b'\xc3'))
    selection_arrays, selection_table = [], []
    for index, (name, address, end, gate, kind, data) in enumerate(SELECTION_BLOCKS):
        assert len(data) == end-address
        guard = next(bytes.fromhex(encoded) for start, encoded in SPANS if start == gate)
        assert data[gate-address:gate-address+len(guard)] == guard
        # Each block contains exactly one already reviewed comparison. Keep
        # every other instruction byte, including all relative branches.
        comparisons = [(start-address, bytes.fromhex(encoded))
                       for start, encoded in SPANS
                       if address <= start < end and len(bytes.fromhex(encoded)) == 14]
        assert len(comparisons) == 1
        offset, comparison = comparisons[0]
        assert data[offset:offset+14] == comparison
        relocated = data[:offset] + relocate_x87(comparison) + data[offset+14:] + b'\xc3'
        assert len(relocated) == len(data)+1
        selection_arrays.append(f'static const BYTE selectionBytes{index}[]={{' + byte_array(relocated) + '};')
        selection_table.append(f'    {{"{name}",0x{address+REBASE:08x}u,0x{gate+REBASE:08x}u,{kind},selectionBytes{index},sizeof(selectionBytes{index})}},')
    source = source.replace('// SELECTION_ARRAYS', '\n'.join(selection_arrays))
    source = source.replace('// SELECTION_TABLE', '\n'.join(selection_table))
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
    parser.add_argument('--engine', type=Path, help='Read-only native PE and share-loop check')
    args = parser.parse_args()
    if args.engine:
        check_engine(args.engine)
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
