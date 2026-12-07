#!/usr/bin/env python3
"""Exercise the real unfinished-factory UI gates without launching TotalA.

The Linux fixture uses host-width unit pointers/register buffers, so only the
production Win32 layout assertions and SEH syntax are adapted. Eligibility,
selection, completion/settings routers, byte preflight and rollback run from the actual
FactoryPrequeue.cpp. ASan/UBSan check both enabled and compiled-out builds.

The native queue audit is separate static evidence: GETBUILT (0x402DA0,
template 0x4FC5D5, flags 0x224 -> 0x225) protects its current order with bit 4;
0x43B0B0 appends production behind it, and completion removes GETBUILT before
advancing to that production. This harness does not emulate or prove engine
construction, networking, rendering, x87 hook execution or Windows SEH.

Use --engine /path/to/TotalA.exe to additionally compare the reviewed preflight
byte snapshots with a PE file, read-only. No process attachment is performed.
"""
import argparse
import os
from pathlib import Path
import re
import shlex
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

# Independently reviewed executable snapshots, not values read from the module.
SPANS = (
    (0x0048D34E, 'f6 c4 40 74 47'),
    (0x0048C85E, '0f 84 44 01 00 00'),
    (0x0041AD02, '0f 84 d1 03 00 00'),
    (0x0048C9D2, 'f6 c4 40 74 20'),
    (0x0048C4C7, '0f 84 b5 00 00 00'),
    (0x0048AE31, 'f6 c4 40 74 20'),
    (0x0048BDA2, 'f6 c4 40 74 30'),
    (0x0048BEA2, 'f6 c4 40 74 46'),
    (0x0048BF8E, 'f6 c4 40 74 56'),
    (0x0048C0C4, 'f6 c4 40 74 3f'),
    (0x0048D69B, 'f6 c4 40 74 58'),
    (0x0048D7E8, 'f6 c4 40 74 2b'),
    (0x0048D895, 'f6 c4 40 74 20'),
    (0x0048DA3A, 'f6 c4 40 74 53'),
    (0x0048DAC1, 'f6 c4 40 74 3a'),
    (0x0048DB48, '0f 84 83 00 00 00'),
    (0x0048DC92, 'f6 c4 40 74 48'),
    (0x0048DD64, 'f6 c4 40 74 2c'),
    (0x004030D0, '8b 4c 24 08 8b 44 24 04'),
    (0x00403100, '8b 44 24 08 53'),
    (0x00480250, '51 8b 54 24 08'),
    (0x004029A5, 'e8 16 84 03 00'),
    (0x00402E98, '8b c2 33 c1 25 00 00 0c 00'),
    (0x00402EAC, '8b 89 10 01 00 00'),
    (0x00402ED3, '8b 45 16 8b 90 ac 00 00 00'),
    (0x00402EFF, 'b8 05 00 00 00'),
    (0x00402DD5, '33 db 8b 45 16'),
    (0x0043A420, '81 ec 64 01 00 00'),
    (0x00493441, '8b 82 10 01 00 00'),
    (0x0048D340, 'd9 85 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048C84D, 'd9 85 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0041ACF1, 'd9 85 04 01 00 00 d8 1d 88 cc 4f 00 df e0'),
    (0x0048C9C4, 'd9 82 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048C4B6, 'd9 81 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048C85B, 'f6 c4 40'),
    (0x0041ACFF, 'f6 c4 40'),
    (0x0048C4C4, 'f6 c4 40'),
    (0x004FD758, '00 00 00 00'),
    (0x004FCC88, '00 00 00 00'),
    (0x0048AE23, 'd9 86 04 01 00 00 d8 1d 48 d7 4f 00 df e0'),
    (0x004FD748, '00 00 00 00'),
    (0x0048BD94, 'd9 81 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048BE94, 'd9 82 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048BF80, 'd9 82 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048C0B6, 'd9 81 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048D68D, 'd9 87 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048D7DA, 'd9 86 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048D887, 'd9 86 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048DA2C, 'd9 82 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048DAB3, 'd9 81 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048DB37, 'd9 86 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048DC84, 'd9 82 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048DD56, 'd9 81 04 01 00 00 d8 1d 58 d7 4f 00 df e0'),
    (0x0048DB45, 'f6 c4 40'),
    (0x0048D353, '8b 85 fb 00 00 00 85 c0 75 3d 8b 85 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 27'),
    (0x0048C864, '8b 85 fb 00 00 00 85 c0 0f 85 36 01 00 00 8b 85 86 00 00 00 85 c0 74 10 f7 80 10 01 00 00 00 00 00 40 0f 84 1c 01 00 00'),
    (0x0048C9D7, '8b 82 fb 00 00 00 85 c0 75 16 8b 82 86 00 00 00 85 c0 74 2f f7 80 10 01 00 00 00 00 00 40 75 23 83 e1 ef 89 8a 10 01 00 00 a1 e8 1d 51 00 66 c7 80 9c 7e 03 00 00 00 a1 e8 1d 51 00 80 88 be 7e 03 00 10'),
    (0x0048C4CD, '8b 81 fb 00 00 00 85 c0 0f 85 a7 00 00 00 8b 81 86 00 00 00 85 c0 74 10 f7 80 10 01 00 00 00 00 00 40 0f 84 8d 00 00 00'),
    (0x0048AE36, '8b 86 fb 00 00 00 85 c0 75 16 8b 86 86 00 00 00 85 c0 74 15 f7 80 10 01 00 00 00 00 00 40 75 09 83 e1 ef 89 8e 10 01 00 00'),
    (0x0048BDA7, '39 b9 fb 00 00 00 75 28 8b 81 86 00 00 00 3b c7 74 08 85 98 10 01 00 00 74 16'),
    (0x0048BEA7, '8b 82 fb 00 00 00 85 c0 75 3c 8b 82 86 00 00 00 85 c0 74 08 85 b0 10 01 00 00 74 2a'),
    (0x0048BF93, '8b 82 fb 00 00 00 85 c0 75 4c 8b 82 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 36'),
    (0x0048C0C9, '8b 81 fb 00 00 00 85 c0 75 35 8b 81 86 00 00 00 85 c0 74 09 f6 80 13 01 00 00 40 74 22'),
    (0x0048D6A0, '8b 87 fb 00 00 00 85 c0 75 4e 8b 87 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 38'),
    (0x0048D7ED, '8b 86 fb 00 00 00 85 c0 75 21 8b 86 86 00 00 00 85 c0 74 09 f6 80 13 01 00 00 40 74 0e'),
    (0x0048D89A, '8b 86 fb 00 00 00 85 c0 75 16 8b 86 86 00 00 00 85 c0 74 18 f7 80 10 01 00 00 00 00 00 40 75 0c 81 c6 18 01 00 00 3b f1 77 30 eb b8'),
    (0x0048DA3F, '8b 82 fb 00 00 00 85 c0 75 49 8b 82 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 33'),
    (0x0048DAC6, '8b 81 fb 00 00 00 85 c0 75 30 8b 81 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 1a'),
    (0x0048DB4E, '8b 86 fb 00 00 00 85 c0 75 79 8b 86 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 63'),
    (0x0048DC97, '8b 82 fb 00 00 00 85 c0 75 3e 8b 82 86 00 00 00 85 c0 74 0c f7 80 10 01 00 00 00 00 00 40 74 28'),
    (0x0048DD69, '8b 81 fb 00 00 00 85 c0 75 22 8b 81 86 00 00 00 85 c0 74 08 85 98 10 01 00 00 74 10'),
    (0x00402992, '8b 46 16 50 6a 01 51 8b cc 68 ec 12 50 00 e8 bb 5d 03 00 e8 16 84 03 00'),
    (0x004030D0, '8b 4c 24 08 8b 44 24 04 8b 51 36 8b 88 10 01 00 00 83 e2 03 81 e1 ff ff f3 ff c1 e2 12 0b d1 89 90 10 01 00 00'),
    (0x00403100, '8b 44 24 08 53 55 8b 6c 24 0c 8b 48 36 56 8b 95 10 01 00 00 83 e1 03 c1 e1 14 81 e2 ff ff cf ff 57 0b ca 89 8d 10 01 00 00'),
    (0x00402E98, '8b c2 33 c1 25 00 00 0c 00 33 c1 89 87 10 01 00 00 8b 4d 16 8b 89 10 01 00 00 33 c8 81 e1 00 00 30 00 33 c8 8b 87 96 00 00 00 89 8f 10 01 00 00 83 38 00 74 15 80 78 73 01 75 0f 8b 45 16 8b 90 ac 00 00 00 89 97 ac 00 00 00'),
    (0x00402DD1, '8b 6c 24 20 33 db 8b 45 16'),
    (0x00402E6F, '8b 8f 10 01 00 00'),
    (0x00487588, '8d 94 24 d0 00 00 00 8b c8 52 57 56 e8 87 2e fb ff'),
    (0x0043A49E, '56 8b cb e8 fa a6 07 00 6a 00 8b cb e8 61 a7 07 00 8d 54 24 18 6a 3a 52 8b cb e8 c3 a7 07 00 83 f8 3a 0f 85 3b 04 00 00'),
    (0x0049348B, '8b 44 24 18 83 c6 04 3b f0 75 a9'),
)


def adapted_source():
    source = (ROOT / 'FactoryPrequeue.cpp').read_text()
    source = '\n'.join(line for line in source.splitlines()
                       if not line.startswith('#include'))
    source, count = re.subn(
        r'^static_assert\((?:sizeof|offsetof)\(.*?;\s*$', '', source,
        flags=re.MULTILINE)
    assert count == 26, f'Unexpected native layout assertion count: {count}'
    source = source.replace('__try', 'try').replace(
        '__except (EXCEPTION_EXECUTE_HANDLER)', 'catch (...)')
    assert '__except' not in source and '__finally' not in source
    return source


def check_engine(path):
    """Map PE sections in memory and compare snapshots without changing the file."""
    data = path.read_bytes()
    assert data[:2] == b'MZ', 'Engine is not a DOS/PE executable'
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    assert data[pe:pe + 4] == b'PE\0\0', 'Engine has no PE signature'
    machine, count = struct.unpack_from('<HH', data, pe + 4)
    optional_size = struct.unpack_from('<H', data, pe + 20)[0]
    optional = pe + 24
    assert machine == 0x14C and struct.unpack_from('<H', data, optional)[0] == 0x10B
    image_base = struct.unpack_from('<I', data, optional + 28)[0]
    sections = []
    for index in range(count):
        section = optional + optional_size + index * 40
        virtual_size, virtual_address, raw_size, raw_offset = struct.unpack_from(
            '<IIII', data, section + 8)
        sections.append((image_base + virtual_address, virtual_size,
                         raw_size, raw_offset))
    for address, encoded in SPANS:
        expected = bytes.fromhex(encoded)
        for start, virtual_size, raw_size, raw_offset in sections:
            delta = address - start
            if 0 <= delta and delta + len(expected) <= min(virtual_size, raw_size):
                actual = data[raw_offset + delta:raw_offset + delta + len(expected)]
                assert actual == expected, f'Engine signature mismatch at 0x{address:08X}'
                break
        else:
            raise AssertionError(f'Engine signature is outside file data: 0x{address:08X}')
    print(f'Read-only engine byte check: {len(SPANS)} reviewed spans matched', flush=True)


HARNESS = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cfenv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <memory>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
#include "FactoryPrequeue.h"
#define __stdcall
using SIZE_T=std::size_t;
using DWORD=std::uint32_t;
using LPVOID=void*;
constexpr int TAInGame=6,Player_LocalHuman=1;
constexpr unsigned WATCH=0x40,builder=0x40;
constexpr int INLINE_5BYTESLAGGERJMP=0x1002;
constexpr int X86STRACKBUFFERCHANGE=0x7798FFAA;
constexpr unsigned expectedHookCount=29;
struct PlayerInfo { unsigned PropertyMask=0; };
struct PlayerStruct {
    int PlayerActive=1,My_PlayerType=Player_LocalHuman;
    ::PlayerInfo* PlayerInfo=nullptr;
    unsigned char AllyFlagAry[10]={};
};
struct UnitDefStruct {
    unsigned char GUINum=1,bmcode=0;
    unsigned UnitTypeMask_0=builder;
};
struct UnitOrdersStruct {
    unsigned char COBHandler_index=0;
    UnitStruct* Unit_ptr=nullptr;
    UnitStruct* AttackTargat=nullptr;
    unsigned Order_State=0,StartTime=0;
    UnitOrdersStruct* NextOrder=nullptr;
    std::array<unsigned char,0x56> bytes={};
};
struct COBHandle {
    const char* technicalName=nullptr;
    void* orderFunctionPointer=nullptr;
    unsigned char COBScripMask=0;
};
COBHandle* actionBegin=nullptr;
COBHandle* actionEnd=nullptr;
COBHandle** COBSciptHandler_Begin=&actionBegin;
COBHandle** COBSciptHandler_End=&actionEnd;
struct UnitStruct {
    int IsUnit=0;
    UnitOrdersStruct* UnitOrders=nullptr;
    UnitStruct* TransporterUnit_p=nullptr;
    unsigned TransferCooldown=0;
    void* UnkPTR2=nullptr;
    void* Object3do=nullptr;
    UnitDefStruct* UnitType=nullptr;
    PlayerStruct* Owner_PlayerPtr0=nullptr;
    short UnitID=0,UnitInGameIndex=0;
    unsigned char cOwnerID=0;
    float Nanoframe=1.0f;
    short Health=1;
    unsigned UnitSelected=0x30000000u;
    std::array<unsigned char,32> untouched={};
};
struct TAdynmemStruct {
    UnitStruct* BeginUnitsArray_p=nullptr;
    UnitStruct* EndOfUnitsArray_p=nullptr;
    UnitDefStruct* UnitDef=nullptr;
    unsigned UNITINFOCount=0;
    int GameTime=100;
    char LocalHumanPlayer_PlayerID=1;
    PlayerStruct Players[10];
    void* FeatureMap=nullptr;
};
struct Shared { int TAProgress=TAInGame;bool PlayingDemo=false;int ehaOff=0; } shared;
Shared* DataShare=&shared;
TAdynmemStruct* currentWorld=nullptr;
TAdynmemStruct** TAmainStruct_PtrPtr=&currentWorld;
struct InlineX86StackBuffer {
    LPVOID rtnAddr_Pvoid=nullptr;
    std::uintptr_t EFlags_Dw=0,Edi=0,Esi=0,Ebp=0,Esp=0,Ebx=0,Edx=0,Ecx=0,Eax=0,RtnEsp=0;
    int EnteredFlag_I=0;
    DWORD TID_Dw=0;
    void* myInlineHookClass_Pish=nullptr;
    InlineX86StackBuffer* next=nullptr;
};
using PInlineX86StackBuffer=InlineX86StackBuffer*;
using InlineX86HookRouter=int(*)(PInlineX86StackBuffer);
struct NativeSpan { unsigned address;std::vector<unsigned char> bytes; };
const NativeSpan nativeSpans[]={
// BYTE_SNAPSHOTS
};
std::vector<NativeSpan> nativeMemory(std::begin(nativeSpans),std::end(nativeSpans));
unsigned hookAttempts=0,hookCreates=0,hookDeletes=0,throwHookNumber=0;
unsigned badAddress=0,shortReadAddress=0,failedReadAddress=0,readCalls=0;
unsigned failedWriteAddress=0,shortPatchedReadAddress=0,failedPatchedReadAddress=0,missingPatchAddress=0;
std::vector<unsigned> liveHooks,deletedHooks;
std::vector<std::string> logs;
void OverlayNative(unsigned address,const std::vector<unsigned char>& bytes){
    // Preflight ranges may overlap a splice. Model the same underlying native
    // bytes for every range rather than patching one independent snapshot.
    for(auto& span:nativeMemory)for(unsigned i=0;i<bytes.size();++i)
        if(address+i>=span.address&&address+i-span.address<span.bytes.size())
            span.bytes[address+i-span.address]=bytes[i];
}
class InlineSingleHook {
    unsigned address;
    std::vector<unsigned char> requested;
public:
    unsigned char* m_NewBytes_Pbyte=nullptr;
    InlineSingleHook(unsigned where,DWORD length,int mode,InlineX86HookRouter router):address(where){
        ++hookAttempts;
        if(hookAttempts==throwHookNumber)throw std::bad_alloc();
        assert(mode==INLINE_5BYTESLAGGERJMP&&router);
        const auto found=std::find_if(std::begin(nativeSpans),std::begin(nativeSpans)+expectedHookCount,
            [where](const NativeSpan& span){return span.address==where;});
        assert(found!=std::begin(nativeSpans)+expectedHookCount&&length==found->bytes.size());
        requested.assign(length,0x90);requested[0]=0xe9;
        for(unsigned i=1;i<5;++i)requested[i]=static_cast<unsigned char>((where>>(i*3))^0xa5);
        if(where!=missingPatchAddress)m_NewBytes_Pbyte=requested.data();
        if(where!=failedWriteAddress)OverlayNative(where,requested);
        ++hookCreates;liveHooks.push_back(where);
    }
    ~InlineSingleHook(){
        ++hookDeletes;deletedHooks.push_back(address);
        const auto found=std::find(liveHooks.begin(),liveHooks.end(),address);
        assert(found!=liveHooks.end());liveHooks.erase(found);
        const auto original=std::find_if(std::begin(nativeSpans),std::begin(nativeSpans)+expectedHookCount,
            [this](const NativeSpan& span){return span.address==address;});
        assert(original!=std::begin(nativeSpans)+expectedHookCount);
        OverlayNative(address,original->bytes);
    }
};
struct IDDrawSurface {static void OutptTxt(const char* message){logs.emplace_back(message);}};
void* GetCurrentProcess(){return nullptr;}
bool ReadProcessMemory(void*,const void* pointer,void* output,SIZE_T length,SIZE_T* read){
    ++readCalls;const auto address=reinterpret_cast<std::uintptr_t>(pointer);
    for(const auto& span:nativeMemory)if(span.address==address&&length<=span.bytes.size()){
        const bool patched=std::find(liveHooks.begin(),liveHooks.end(),address)!=liveHooks.end();
        if(address==failedReadAddress||(patched&&address==failedPatchedReadAddress)){*read=0;return false;}
        std::memcpy(output,span.bytes.data(),length);*read=length;
        if(address==badAddress)static_cast<unsigned char*>(output)[length-1]^=1;
        if(address==shortReadAddress||(patched&&address==shortPatchedReadAddress))--*read;
        return true;
    }
    *read=0;return false;
}

// PRODUCTION

template<class T>std::vector<unsigned char> BytesOf(const T& value){
    const auto* start=reinterpret_cast<const unsigned char*>(&value);
    return {start,start+sizeof(value)};
}
struct Fixture {
    TAdynmemStruct ta;
    std::array<UnitStruct,6> units={};
    std::array<UnitDefStruct,5> definitions={};
    std::array<UnitOrdersStruct,3> orders={};
    std::array<COBHandle,16> actions={};
    PlayerInfo info;
    Fixture(){
        FactoryPrequeue::Shutdown();assert(liveHooks.empty());
        shared={};DataShare=&shared;currentWorld=&ta;
        badAddress=shortReadAddress=failedReadAddress=throwHookNumber=0;
        failedWriteAddress=shortPatchedReadAddress=failedPatchedReadAddress=missingPatchAddress=0;
        ta.BeginUnitsArray_p=units.data();ta.EndOfUnitsArray_p=units.data()+units.size()-1;
        ta.UnitDef=definitions.data();ta.UNITINFOCount=definitions.size();
        ta.Players[1].PlayerInfo=&info;
        COBSciptHandler_Begin=&actionBegin;COBSciptHandler_End=&actionEnd;
        const char* names[]={"Standby","GetBuilt","BuildingBuild","Move",
            "Standing_MoveOrder","Standing_FireOrder","Activate","Deactivate",
            "Cloak_On","Cloak_Off","Paralyze","BeCarried"};
        for(unsigned i=0;i<std::size(names);++i)actions[i].technicalName=names[i];
        actionBegin=actions.data();actionEnd=actionBegin+actions.size();
        ta.Players[1].AllyFlagAry[2]=ta.Players[2].AllyFlagAry[1]=1;
        for(unsigned i=0;i<units.size();++i){
            auto& unit=units[i];unit.UnitID=1;unit.UnitInGameIndex=static_cast<short>(i);
            unit.UnitType=definitions.data()+1;unit.Owner_PlayerPtr0=&ta.Players[1];unit.cOwnerID=1;
            unit.UnitOrders=orders.data();unit.untouched.fill(static_cast<unsigned char>(0xa0+i));
        }
        for(unsigned i=0;i<orders.size();++i)orders[i].bytes.fill(static_cast<unsigned char>(0x50+i));
    }
    ~Fixture(){FactoryPrequeue::Shutdown();currentWorld=nullptr;DataShare=&shared;
        actionBegin=actionEnd=nullptr;COBSciptHandler_Begin=&actionBegin;COBSciptHandler_End=&actionEnd;}
    UnitStruct* Lab(){return units.data()+1;}
    UnitStruct* Product(bool constructor=false){
        UnitStruct* parent=Lab();UnitStruct* child=units.data()+2;
        parent->Nanoframe=0;parent->UnitOrders=orders.data();
        orders[0].COBHandler_index=2;orders[0].Unit_ptr=parent;orders[0].AttackTargat=child;
        child->IsUnit=1;child->UnitSelected=0x10000020u;
        child->UnitID=2;child->UnitType=&definitions[2];
        definitions[2].bmcode=1;definitions[2].GUINum=constructor?2:0;
        definitions[2].UnitTypeMask_0=constructor?builder:0;
        child->Nanoframe=0.75f;child->TransporterUnit_p=parent;child->UnitOrders=&orders[1];
        orders[1].COBHandler_index=1;orders[1].Unit_ptr=child;
        orders[1].AttackTargat=parent;orders[1].Order_State=0x225u;
        return child;
    }
    void Install(){FactoryPrequeue::Install();}
    std::vector<unsigned char> Snapshot()const{
        auto result=BytesOf(ta);
        const auto append=[&result](const auto& object){const auto bytes=BytesOf(object);result.insert(result.end(),bytes.begin(),bytes.end());};
        append(units);append(definitions);append(orders);append(actions);append(info);append(shared);
        return result;
    }
    void Check(UnitStruct* unit,bool expected){
        const auto before=Snapshot();const auto creates=hookCreates,deletes=hookDeletes,reads=readCalls;
        assert(FactoryPrequeue::CanSelect(unit)==expected);
        assert(Snapshot()==before&&hookCreates==creates&&hookDeletes==deletes&&readCalls==reads);
    }
    void Bits(std::uint32_t bits){std::memcpy(&Lab()->Nanoframe,&bits,sizeof(bits));}
};

#if FACTORY_PREQUEUE_ENABLE
void EligibleAndReadOnly(){
    Fixture f;f.Check(f.Lab(),false);f.Install();f.Check(f.Lab(),true);
    assert(g_installed&&kHookCount==expectedHookCount&&liveHooks.size()==expectedHookCount);
    assert(logs.back()=="[FactoryPrequeue] build=native-prequeue-v7");
    f.Check(f.units.data()+5,true); // The native pool end is inclusive.
    f.Lab()->UnitSelected|=0x10;f.Check(f.Lab(),true);
    for(std::uint32_t bits:{0x00000001u,0x007fffffu,0x00800000u,0x3f000000u,0x3f7fffffu,0x3f800000u}){
        f.Bits(bits);f.Check(f.Lab(),true);
    }
    for(std::uint32_t bits:{0u,0x80000000u,0x80000001u,0xbf000000u,0x3f800001u,
            0x7f800000u,0xff800000u,0x7f800001u,0x7fc00001u,0xffffffffu}){
        f.Bits(bits);f.Check(f.Lab(),false);
    }
    // Callback eligibility must leave x87/SSE exception status alone, including
    // when the source field holds a signalling NaN represented by integer bits.
    std::feclearexcept(FE_ALL_EXCEPT);std::feraiseexcept(FE_DIVBYZERO|FE_INVALID);
    const int before=std::fetestexcept(FE_ALL_EXCEPT);
    f.Bits(0x7f800001u);f.Check(f.Lab(),false);
    assert(std::fetestexcept(FE_ALL_EXCEPT)==before);std::feclearexcept(FE_ALL_EXCEPT);
}

void RejectUnits(){
    Fixture f;f.Install();UnitStruct valid=*f.Lab();
    const auto reject=[&](){f.Check(f.Lab(),false);*f.Lab()=valid;};
    f.Check(nullptr,false);f.Check(reinterpret_cast<UnitStruct*>(std::uintptr_t(1)),false);
    f.Check(f.units.data(),false);f.Check(f.units.data()+f.units.size(),false);
    f.Check(reinterpret_cast<UnitStruct*>(reinterpret_cast<unsigned char*>(f.Lab())+1),false);
    f.Lab()->UnitInGameIndex=2;reject();
    f.Lab()->UnitInGameIndex=-1;reject();
    f.Lab()->Owner_PlayerPtr0=&f.ta.Players[2];f.Lab()->cOwnerID=2;reject(); // Allied.
    f.Lab()->Owner_PlayerPtr0=&f.ta.Players[3];f.Lab()->cOwnerID=3;reject(); // Enemy.
    f.Lab()->Owner_PlayerPtr0=nullptr;reject();
    f.Lab()->cOwnerID=2;reject();
    f.Lab()->UnitSelected&=~0x10000000u;reject();
    f.Lab()->UnitSelected&=~0x20000000u;reject();
    f.Lab()->UnitSelected|=0x4000u;reject();
    f.Lab()->Health=0;reject();f.Lab()->IsUnit=1;reject();
    f.Lab()->UnitID=0;reject();f.Lab()->UnitID=5;reject();f.Lab()->UnitID=-1;reject();
    f.Lab()->UnitType=nullptr;reject();f.Lab()->UnitType=f.definitions.data()+2;reject();
    auto& definition=f.definitions[1];const auto goodDefinition=definition;
    definition.bmcode=1;f.Check(f.Lab(),false);definition=goodDefinition;
    definition.UnitTypeMask_0&=~builder;f.Check(f.Lab(),false);definition=goodDefinition;
    definition.GUINum=0;f.Check(f.Lab(),false);definition=goodDefinition;
    f.Check(f.Lab(),true);
}

void RejectWorlds(){
    Fixture f;f.Install();const auto valid=f.ta;const auto goodShared=shared;
    const auto reject=[&](){f.Check(f.Lab(),false);f.ta=valid;shared=goodShared;DataShare=&shared;currentWorld=&f.ta;};
    DataShare=nullptr;reject();shared.TAProgress=0;reject();shared.PlayingDemo=true;reject();shared.ehaOff=1;reject();
    currentWorld=nullptr;reject();f.ta.BeginUnitsArray_p=nullptr;reject();f.ta.EndOfUnitsArray_p=nullptr;reject();
    f.ta.UnitDef=nullptr;reject();f.ta.UNITINFOCount=0;reject();f.ta.UNITINFOCount=1;reject();f.ta.UNITINFOCount=65536;reject();
    f.ta.GameTime=-1;reject();f.ta.LocalHumanPlayer_PlayerID=10;reject();f.ta.LocalHumanPlayer_PlayerID=-1;reject();
    f.ta.EndOfUnitsArray_p=reinterpret_cast<UnitStruct*>(reinterpret_cast<std::uintptr_t>(f.units.data())-sizeof(UnitStruct));reject();
    f.ta.EndOfUnitsArray_p=reinterpret_cast<UnitStruct*>(reinterpret_cast<std::uintptr_t>(f.units.data()+5)+1);reject();
    f.ta.EndOfUnitsArray_p=reinterpret_cast<UnitStruct*>(reinterpret_cast<std::uintptr_t>(f.units.data())+65535*sizeof(UnitStruct));reject();
    f.ta.Players[1].PlayerActive=0;reject();f.ta.Players[1].My_PlayerType=2;reject();f.ta.Players[1].PlayerInfo=nullptr;reject();
    f.info.PropertyMask=WATCH;f.Check(f.Lab(),false);f.info.PropertyMask=0;
    f.Check(f.Lab(),true);
}

void RoutersPreserveContext(){
    Fixture f;f.Install();
    struct RouterCase {InlineX86HookRouter router;unsigned continuation;std::uintptr_t InlineX86StackBuffer::* unitRegister;};
    const RouterCase cases[]={
        {CursorProc,0x0048d353u,&InlineX86StackBuffer::Ebp},
        {SelectProc,0x0048c864u,&InlineX86StackBuffer::Ebp},
        {MenuProc,0x0041ad08u,&InlineX86StackBuffer::Ebp},
        {SanitizeProc,0x0048c9d7u,&InlineX86StackBuffer::Edx},
        {RectangleProc,0x0048c4cdu,&InlineX86StackBuffer::Ecx},
        {TickSelectProc,0x0048ae36u,&InlineX86StackBuffer::Esi},
        {AllSelectProc,0x0048bda7u,&InlineX86StackBuffer::Ecx},
        {SameTypeProc,0x0048bea7u,&InlineX86StackBuffer::Edx},
        {CategoryProc,0x0048bf93u,&InlineX86StackBuffer::Edx},
        {ListSelectProc,0x0048c0c9u,&InlineX86StackBuffer::Ecx},
        {NamedUnitProc,0x0048d6a0u,&InlineX86StackBuffer::Edi},
        {CycleFindProc,0x0048d7edu,&InlineX86StackBuffer::Esi},
        {CycleNextProc,0x0048d89au,&InlineX86StackBuffer::Esi},
        {SquadFindProc,0x0048da3fu,&InlineX86StackBuffer::Edx},
        {SquadFilterProc,0x0048dac6u,&InlineX86StackBuffer::Ecx},
        {SquadSelectProc,0x0048db4eu,&InlineX86StackBuffer::Esi},
        {SquadQueryProc,0x0048dc97u,&InlineX86StackBuffer::Edx},
        {SquadFilterQueryProc,0x0048dd69u,&InlineX86StackBuffer::Ecx}
    };
    for(unsigned i=0;i<std::size(cases);++i){
        const auto& item=cases[i];
        assert(kSites[i].address==nativeSpans[i].address&&kSites[i].router==item.router);
        assert(item.router(nullptr)==0);
        InlineX86StackBuffer context;
        // Distinct sentinels cover saved registers, EFlags, stack and router bookkeeping.
        std::fill_n(reinterpret_cast<unsigned char*>(&context),sizeof(context),0x5a);
        context.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(0x11223344));
        context.*(item.unitRegister)=reinterpret_cast<std::uintptr_t>(f.Lab());
        const auto world=f.Snapshot();const auto original=BytesOf(context);
        auto expected=context;expected.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(item.continuation));
        assert(item.router(&context)==X86STRACKBUFFERCHANGE);
        assert(BytesOf(context)==BytesOf(expected)&&f.Snapshot()==world);
        // Native fallthrough is required for every ineligible state; returning
        // zero lets the existing hook execute its displaced test/branch.
        f.Lab()->Health=0;context.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(0x11223344));
        const auto rejectedWorld=f.Snapshot();assert(BytesOf(context)==original);
        assert(item.router(&context)==0&&BytesOf(context)==original&&f.Snapshot()==rejectedWorld);
        f.Lab()->Health=1;
        context.*(item.unitRegister)=0;const auto noUnit=BytesOf(context);
        assert(item.router(&context)==0&&BytesOf(context)==noUnit);
    }
    FactoryPrequeue::Shutdown();assert(!g_installed);
    InlineX86StackBuffer context;context.Ebp=reinterpret_cast<std::uintptr_t>(f.Lab());
    const auto before=BytesOf(context);assert(CursorProc(&context)==0&&BytesOf(context)==before);
    context.Esi=reinterpret_cast<std::uintptr_t>(f.Lab());
    const auto tickBefore=BytesOf(context);assert(TickSelectProc(&context)==0&&BytesOf(context)==tickBefore);
}

void CheckProduct(Fixture& f,UnitStruct* child,bool selectable,
        UnitOrdersStruct* pending,UnitOrdersStruct* completed){
    const auto before=f.Snapshot();const auto reads=readCalls;
    assert(FactoryPrequeue::CanSelect(child)==selectable);
    assert(FactoryPrequeue::GetFactoryProductOrder(child,false)==pending);
    assert(FactoryPrequeue::GetFactoryProductOrder(child,true)==completed);
    assert(FactoryPrequeue::IsFactoryProduct(child,false)==bool(pending));
    assert(FactoryPrequeue::IsFactoryProduct(child,true)==bool(completed));
    assert(f.Snapshot()==before&&readCalls==reads);
}

void FactoryProductEligibility(){
    // A combat unit with no build pages and a mobile constructor both use the
    // same native product relationship. Neither needs the factory-only bit29.
    for(bool constructor:{false,true}){
        Fixture f;f.Install();auto* child=f.Product(constructor);
        assert(!(child->UnitSelected&0x20000000u)&&child->IsUnit);
        assert((child->UnitType->GUINum>0)==constructor);
        CheckProduct(f,child,true,&f.orders[1],&f.orders[1]);
        f.Check(f.Lab(),false); // Its completed parent is not an unfinished selection.
        // The registered technical names are case-insensitive, as in native lookup.
        f.actions[1].technicalName="gEtBuIlT";f.actions[2].technicalName="BUILDINGBUILD";
        CheckProduct(f,child,true,&f.orders[1],&f.orders[1]);
        // A detached incomplete product remains identifiable from the reciprocal
        // native order links; no extra transport privilege is needed then.
        child->TransporterUnit_p=nullptr;
        CheckProduct(f,child,true,&f.orders[1],&f.orders[1]);
        // FinishConstruction detaches the unit and clears the producer's target
        // before GetBuilt completes. Only the completion helper accepts this phase.
        child->Nanoframe=0;f.orders[0].AttackTargat=nullptr;f.Lab()->UnitOrders=nullptr;
        CheckProduct(f,child,false,nullptr,&f.orders[1]);
        f.actions[1].technicalName="Standby";
        CheckProduct(f,child,false,nullptr,nullptr);
    }
    const auto rejected=[](auto mutate){
        Fixture f;f.Install();auto* child=f.Product();mutate(f,*child);
        CheckProduct(f,child,false,nullptr,nullptr);
    };
    rejected([](Fixture&,UnitStruct& c){c.Health=0;});
    rejected([](Fixture&,UnitStruct& c){c.IsUnit=0;});
    rejected([](Fixture&,UnitStruct& c){c.UnitSelected|=0x20000000u;});
    rejected([](Fixture&,UnitStruct& c){c.UnitSelected&=~0x10000000u;});
    rejected([](Fixture&,UnitStruct& c){c.TransferCooldown=1;});
    rejected([](Fixture&,UnitStruct& c){c.UnitInGameIndex=3;});
    rejected([](Fixture&,UnitStruct& c){c.UnitOrders=nullptr;});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].Unit_ptr=f.Lab();});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].Order_State&=~4u;});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].Order_State|=0x40000u;});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].NextOrder=&f.orders[1];});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].AttackTargat=nullptr;});
    rejected([](Fixture& f,UnitStruct& c){f.orders[1].AttackTargat=&c;});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].AttackTargat=f.units.data();});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].AttackTargat=reinterpret_cast<UnitStruct*>(std::uintptr_t(1));});
    rejected([](Fixture& f,UnitStruct& c){c.TransporterUnit_p=&f.units[3];});
    rejected([](Fixture& f,UnitStruct& c){c.Owner_PlayerPtr0=&f.ta.Players[2];c.cOwnerID=2;});
    rejected([](Fixture& f,UnitStruct& c){c.Owner_PlayerPtr0=&f.ta.Players[3];c.cOwnerID=3;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->Owner_PlayerPtr0=&f.ta.Players[2];f.Lab()->cOwnerID=2;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->cOwnerID=2;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->UnitID=0;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->UnitInGameIndex=3;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->UnitType=&f.definitions[3];});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->Health=0;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->IsUnit=1;});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->Nanoframe=0.01f;});
    rejected([](Fixture& f,UnitStruct&){f.definitions[1].GUINum=0;});
    rejected([](Fixture& f,UnitStruct&){f.definitions[1].UnitTypeMask_0=0;});
    rejected([](Fixture& f,UnitStruct&){f.orders[0].AttackTargat=&f.units[3];});
    rejected([](Fixture& f,UnitStruct&){f.orders[0].Unit_ptr=&f.units[3];});
    rejected([](Fixture& f,UnitStruct&){f.Lab()->UnitOrders=nullptr;});
    rejected([](Fixture& f,UnitStruct&){f.actions[1].technicalName="GetBuiltOther";});
    rejected([](Fixture& f,UnitStruct&){f.actions[2].technicalName="Build";});
    rejected([](Fixture& f,UnitStruct&){f.actions[1].technicalName=nullptr;});
    rejected([](Fixture& f,UnitStruct&){f.orders[1].COBHandler_index=255;});
    rejected([](Fixture&,UnitStruct&){COBSciptHandler_Begin=nullptr;});
    rejected([](Fixture&,UnitStruct&){COBSciptHandler_End=nullptr;});
    rejected([](Fixture&,UnitStruct&){actionBegin=nullptr;});
    rejected([](Fixture&,UnitStruct&){actionEnd=actionBegin;});
    rejected([](Fixture&,UnitStruct&){actionEnd=reinterpret_cast<COBHandle*>(reinterpret_cast<std::uintptr_t>(actionBegin)+1);});
    rejected([](Fixture&,UnitStruct&){actionEnd=reinterpret_cast<COBHandle*>(reinterpret_cast<std::uintptr_t>(actionBegin)+257*sizeof(COBHandle));});
    for(std::uint32_t bits:{0x80000000u,0xbf000000u,0x3f800001u,0x7f800000u,0x7fc00001u,0xffffffffu}){
        Fixture f;f.Install();auto* child=f.Product();std::memcpy(&child->Nanoframe,&bits,sizeof(bits));
        CheckProduct(f,child,false,nullptr,nullptr);
    }
    // Product inspection, even of signalling NaNs, leaves FP status intact.
    {Fixture f;f.Install();auto* child=f.Product();std::uint32_t bits=0x7f800001u;
        std::memcpy(&child->Nanoframe,&bits,sizeof(bits));
        std::feclearexcept(FE_ALL_EXCEPT);std::feraiseexcept(FE_DIVBYZERO|FE_INVALID);
        const int fp=std::fetestexcept(FE_ALL_EXCEPT);
        CheckProduct(f,child,false,nullptr,nullptr);
        assert(std::fetestexcept(FE_ALL_EXCEPT)==fp);std::feclearexcept(FE_ALL_EXCEPT);}
    // Factory-only eligibility does not depend on the action table.
    {Fixture f;f.Install();COBSciptHandler_Begin=nullptr;f.Check(f.Lab(),true);}
}

void NativeImmediatePrefixes(){
    // Independently decoded technical names, not the user-visible labels.
    for(unsigned action:{4u,5u,6u,7u,8u,9u,10u}){
        Fixture f;f.Install();auto* child=f.Product();auto& prefix=f.orders[2];
        prefix.COBHandler_index=static_cast<unsigned char>(action);prefix.Unit_ptr=child;
        prefix.Order_State=action==10?0x24u:0x10060u;prefix.NextOrder=&f.orders[1];
        child->UnitOrders=&prefix;
        CheckProduct(f,child,true,&f.orders[1],&f.orders[1]);
        prefix.Unit_ptr=f.Lab();CheckProduct(f,child,false,nullptr,nullptr);prefix.Unit_ptr=child;
        prefix.Order_State=0;CheckProduct(f,child,false,nullptr,nullptr);
        prefix.Order_State=0x40020u;CheckProduct(f,child,false,nullptr,nullptr);
        prefix.Order_State=0x10060u;prefix.COBHandler_index=3; // Move is not an immediate setting.
        CheckProduct(f,child,false,nullptr,nullptr);
    }
    for(unsigned length:{31u,32u}){
        Fixture f;f.Install();auto* child=f.Product();std::array<UnitOrdersStruct,32> prefix={};
        for(unsigned i=0;i<length;++i){prefix[i].COBHandler_index=4;prefix[i].Unit_ptr=child;
            prefix[i].Order_State=0x10060u;prefix[i].NextOrder=i+1<length?&prefix[i+1]:&f.orders[1];}
        child->UnitOrders=prefix.data();const auto before=BytesOf(prefix);
        const auto* expected=length==31?&f.orders[1]:nullptr;
        CheckProduct(f,child,length==31,const_cast<UnitOrdersStruct*>(expected),const_cast<UnitOrdersStruct*>(expected));
        assert(BytesOf(prefix)==before);
        prefix[length-1].NextOrder=prefix.data(); // A cyclic prefix is bounded and rejected.
        CheckProduct(f,child,false,nullptr,nullptr);assert(prefix[length-1].NextOrder==prefix.data());
    }
    {Fixture f;f.Install();auto* child=f.Product();auto& prefix=f.orders[2];
        prefix.COBHandler_index=5;prefix.Unit_ptr=f.Lab();prefix.Order_State=0x10060u;
        prefix.NextOrder=&f.orders[0];f.Lab()->UnitOrders=&prefix;
        CheckProduct(f,child,true,&f.orders[1],&f.orders[1]);}
}

void ProductRoutersPreserveContext(){
    struct RouterCase {InlineX86HookRouter router;unsigned ordinary,product;
        std::uintptr_t InlineX86StackBuffer::* unitRegister;};
    const RouterCase cases[]={
        {CursorProc,0x0048d353u,0x0048d373u,&InlineX86StackBuffer::Ebp},
        {SelectProc,0x0048c864u,0x0048c88cu,&InlineX86StackBuffer::Ebp},
        {MenuProc,0x0041ad08u,0x0041ad08u,&InlineX86StackBuffer::Ebp},
        {SanitizeProc,0x0048c9d7u,0x0048ca1au,&InlineX86StackBuffer::Edx},
        {RectangleProc,0x0048c4cdu,0x0048c4f5u,&InlineX86StackBuffer::Ecx},
        {TickSelectProc,0x0048ae36u,0x0048ae5fu,&InlineX86StackBuffer::Esi},
        {AllSelectProc,0x0048bda7u,0x0048bdc1u,&InlineX86StackBuffer::Ecx},
        {SameTypeProc,0x0048bea7u,0x0048bec3u,&InlineX86StackBuffer::Edx},
        {CategoryProc,0x0048bf93u,0x0048bfb3u,&InlineX86StackBuffer::Edx},
        {ListSelectProc,0x0048c0c9u,0x0048c0e6u,&InlineX86StackBuffer::Ecx},
        {NamedUnitProc,0x0048d6a0u,0x0048d6c0u,&InlineX86StackBuffer::Edi},
        {CycleFindProc,0x0048d7edu,0x0048d80au,&InlineX86StackBuffer::Esi},
        {CycleNextProc,0x0048d89au,0x0048d8c6u,&InlineX86StackBuffer::Esi},
        {SquadFindProc,0x0048da3fu,0x0048da5fu,&InlineX86StackBuffer::Edx},
        {SquadFilterProc,0x0048dac6u,0x0048dae6u,&InlineX86StackBuffer::Ecx},
        {SquadSelectProc,0x0048db4eu,0x0048db6eu,&InlineX86StackBuffer::Esi},
        {SquadQueryProc,0x0048dc97u,0x0048dcb7u,&InlineX86StackBuffer::Edx},
        {SquadFilterQueryProc,0x0048dd69u,0x0048dd85u,&InlineX86StackBuffer::Ecx}
    };
    for(const auto& item:cases){
        Fixture f;f.Install();auto* child=f.Product();
        for(bool attached:{true,false}){
            child->TransporterUnit_p=attached?f.Lab():nullptr;
            InlineX86StackBuffer context;
            std::fill_n(reinterpret_cast<unsigned char*>(&context),sizeof(context),0x5a);
            context.*(item.unitRegister)=reinterpret_cast<std::uintptr_t>(child);
            const auto world=f.Snapshot();auto expected=context;
            expected.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(attached?item.product:item.ordinary));
            if(attached&&item.product!=item.ordinary)expected.Eax=reinterpret_cast<std::uintptr_t>(f.Lab());
            assert(item.router(&context)==X86STRACKBUFFERCHANGE);
            assert(BytesOf(context)==BytesOf(expected)&&f.Snapshot()==world);
        }
        child->TransferCooldown=1;
        InlineX86StackBuffer context;context.*(item.unitRegister)=reinterpret_cast<std::uintptr_t>(child);
        const auto before=BytesOf(context),world=f.Snapshot();
        assert(item.router(&context)==0&&BytesOf(context)==before&&f.Snapshot()==world);
    }
}

void ProductSettingIntent(){
    const struct {InlineX86HookRouter router;unsigned mask;} inputs[]={
        {ProductMoveSettingProc,ExplicitMove},
        {ProductFireSettingProc,ExplicitFire},
        {ProductSquadSettingProc,ExplicitSquad}
    };
    for(const auto& input:inputs){
        Fixture f;f.Install();auto* child=f.Product();auto* barrier=&f.orders[1];
        std::uintptr_t stack[]={0,reinterpret_cast<std::uintptr_t>(child)};
        InlineX86StackBuffer context;context.Esp=reinterpret_cast<std::uintptr_t>(stack);
        const auto saved=BytesOf(context),world=f.Snapshot();
        assert(input.router(&context)==0&&BytesOf(context)==saved&&f.Snapshot()==world);
        assert(ExplicitSettingsFor(child,barrier)==input.mask);
        // These routers record intent; the native handlers perform the edits.
        child->Nanoframe=0;child->TransporterUnit_p=nullptr;f.orders[0].AttackTargat=nullptr;
        context.Edi=reinterpret_cast<std::uintptr_t>(child);
        context.Ebp=reinterpret_cast<std::uintptr_t>(barrier);
        context.Eax=0x1357;context.Ecx=child->UnitSelected;
        const auto snapshot=f.Snapshot();
        const struct {InlineX86HookRouter router;unsigned mask,continuation;} copies[]={
            {ProductInheritMoveProc,ExplicitMove,0x00402ea9u},
            {ProductInheritFireProc,ExplicitFire,0x00402ec8u},
            {ProductInheritSquadProc,ExplicitSquad,0x00402ee2u}
        };
        for(const auto& copy:copies){
            auto actual=context,expected=context;
            if(input.mask==copy.mask){
                expected.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(copy.continuation));
                if(copy.mask==ExplicitMove)expected.Eax=expected.Ecx;
                if(copy.mask==ExplicitFire){
                    expected.Eax=reinterpret_cast<std::uintptr_t>(child->Owner_PlayerPtr0);
                    expected.Ecx=child->UnitSelected;
                }
                assert(copy.router(&actual)==X86STRACKBUFFERCHANGE);
            }else assert(copy.router(&actual)==0);
            assert(BytesOf(actual)==BytesOf(expected)&&f.Snapshot()==snapshot);
        }
        assert(ProductSettingsEndProc(&context)==0);
        assert(ExplicitSettingsFor(child,barrier)==0&&g_explicitSettings.empty());
        assert(f.Snapshot()==snapshot);
    }
    {Fixture f;f.Install();auto* child=f.Product();auto* barrier=&f.orders[1];
        // No individual choice: every copy remains native.
        InlineX86StackBuffer c;c.Edi=reinterpret_cast<std::uintptr_t>(child);
        c.Ebp=reinterpret_cast<std::uintptr_t>(barrier);const auto before=BytesOf(c);
        child->Nanoframe=0;child->TransporterUnit_p=nullptr;
        assert(ProductInheritMoveProc(&c)==0&&ProductInheritFireProc(&c)==0
            &&ProductInheritSquadProc(&c)==0&&BytesOf(c)==before);
    }
    for(unsigned change=0;change<7;++change){
        Fixture f;f.Install();auto* child=f.Product();auto* barrier=&f.orders[1];
        RememberExplicitSetting(child,ExplicitMove|ExplicitFire|ExplicitSquad);
        assert(ExplicitSettingsFor(child,barrier)==7u);
        if(change==0)child->UnkPTR2=reinterpret_cast<void*>(1);
        if(change==1)child->Object3do=reinterpret_cast<void*>(2);
        if(change==2)++barrier->StartTime;
        if(change==3)f.ta.FeatureMap=reinterpret_cast<void*>(3);
        if(change==4){
            std::uintptr_t stack[]={0,0,reinterpret_cast<std::uintptr_t>(child)};
            InlineX86StackBuffer c;c.Esp=reinterpret_cast<std::uintptr_t>(stack);
            assert(ProductBirthProc(&c)==0);
        }
        if(change==5){InlineX86StackBuffer load;assert(ProductSettingsLoadProc(&load)==0);}
        if(change==6)ResetExplicitSettings();
        assert(ExplicitSettingsFor(child,barrier)==0);
    }
    {Fixture f;f.Install();auto* child=f.Product();auto* barrier=&f.orders[1];
        RememberExplicitSetting(child,ExplicitMove);
        // A snapshot from an earlier tick must not erase another UI thread's
        // explicit choice. Save/load has its own ordered reset hook.
        --f.ta.GameTime;RememberExplicitSetting(child,ExplicitFire);
        assert(ExplicitSettingsFor(child,barrier)==(ExplicitMove|ExplicitFire));
        auto& prefix=f.orders[2];prefix.COBHandler_index=5;prefix.Unit_ptr=child;
        prefix.Order_State=0x10060;prefix.NextOrder=barrier;child->UnitOrders=&prefix;
        RememberExplicitSetting(child,ExplicitSquad);
        assert(ExplicitSettingsFor(child,barrier)==7u);
    }
}

void ProductCompletionRouting(){
    Fixture f;f.Install();auto* child=f.Product();auto* barrier=&f.orders[1];
    auto& pending=f.orders[2];pending.COBHandler_index=3;pending.Unit_ptr=child;
    pending.Order_State=1;barrier->NextOrder=&pending;
    InlineX86StackBuffer c;c.Edi=reinterpret_cast<std::uintptr_t>(child);
    c.Ebp=reinterpret_cast<std::uintptr_t>(barrier);c.Eax=0x4567;c.Ebx=0;
    const auto incomplete=BytesOf(c);assert(ProductRallyProc(&c)==0&&BytesOf(c)==incomplete);
    child->Nanoframe=0;child->TransporterUnit_p=nullptr;f.orders[0].AttackTargat=nullptr;
    const auto snapshot=f.Snapshot();auto expected=c;expected.Ebx=1;
    expected.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(0x00402e6fu));
    assert(ProductRallyProc(&c)==X86STRACKBUFFERCHANGE);
    assert(BytesOf(c)==BytesOf(expected)&&f.Snapshot()==snapshot);
    for(unsigned refusal=0;refusal<4;++refusal){
        c={};c.Edi=reinterpret_cast<std::uintptr_t>(child);
        c.Ebp=reinterpret_cast<std::uintptr_t>(barrier);
        if(refusal==0)barrier->NextOrder=nullptr;
        if(refusal==1)barrier->NextOrder=barrier;
        if(refusal==2){barrier->NextOrder=&pending;pending.Unit_ptr=f.Lab();}
        if(refusal==3){pending.Unit_ptr=child;pending.Order_State=0x40000;}
        const auto saved=BytesOf(c),world=f.Snapshot();
        assert(ProductRallyProc(&c)==0&&BytesOf(c)==saved&&f.Snapshot()==world);
    }
    assert(ProductRallyProc(nullptr)==0);

    // Ground-factory attachment installs BeCarried first, then front-inserts
    // GetBuilt. That protected tail is native construction bookkeeping. It
    // must not suppress the factory rally or the default Park after release.
    for(bool explicitSetting:{false,true}){
        Fixture ground;ground.Install();auto* product=ground.Product();
        auto* construction=&ground.orders[1];auto& move=ground.orders[2];
        UnitOrdersStruct carrier;carrier.COBHandler_index=11;carrier.Unit_ptr=product;
        // BeCarried's template lacks 0x200, so the native constructor clears
        // its supplied target; GetBuilt separately retains the parent ref.
        carrier.AttackTargat=nullptr;carrier.Order_State=0x24;
        construction->NextOrder=&carrier;
        if(explicitSetting)RememberExplicitSetting(product,ExplicitMove);
        product->Nanoframe=0;product->TransporterUnit_p=nullptr;
        ground.orders[0].AttackTargat=nullptr;
        const auto check=[&](bool individual){
            InlineX86StackBuffer actual;actual.Edi=reinterpret_cast<std::uintptr_t>(product);
            actual.Ebp=reinterpret_cast<std::uintptr_t>(construction);
            actual.Eax=0x4567;actual.Ebx=0;auto expected=actual;
            const auto world=ground.Snapshot(),transport=BytesOf(carrier);
            if(individual){expected.Ebx=1;
                expected.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(0x00402e6fu));}
            assert(ProductRallyProc(&actual)==(individual?X86STRACKBUFFERCHANGE:0));
            assert(BytesOf(actual)==BytesOf(expected)&&ground.Snapshot()==world
                &&BytesOf(carrier)==transport);
        };
        check(false); // Internal-only tail, including a settings-only choice.
        move.COBHandler_index=3;move.Unit_ptr=product;move.Order_State=0x403;
        carrier.NextOrder=&move;check(true); // Shift order after BeCarried.
        carrier.AttackTargat=ground.Lab();check(true); // A retained valid link is safe too.
        carrier.AttackTargat=nullptr;
        ground.actions[11].technicalName="bEcArRiEd";check(true);
        const auto goodCarrier=carrier,goodMove=move;
        for(unsigned malformed=0;malformed<11;++malformed){
            carrier=goodCarrier;move=goodMove;
            if(malformed==0)carrier.NextOrder=&carrier;
            if(malformed==1)carrier.NextOrder=construction;
            if(malformed==2)carrier.Unit_ptr=ground.Lab();
            if(malformed==3)carrier.AttackTargat=product;
            if(malformed==4)carrier.Order_State=0x20;
            if(malformed==5)carrier.Order_State|=0x40000;
            if(malformed==6)move.Order_State|=4;
            if(malformed==7){move.COBHandler_index=4;move.Order_State=0x10060;}
            if(malformed==8)move.COBHandler_index=16;
            if(malformed==9)move.NextOrder=&move;
            if(malformed==10)ground.actions[3].technicalName=nullptr;
            check(false);ground.actions[3].technicalName="Move";
        }
        carrier=goodCarrier;move=goodMove;
        for(unsigned length:{31u,32u}){
            std::vector<UnitOrdersStruct> prefix(length,carrier);
            for(unsigned i=0;i<length;++i)
                prefix[i].NextOrder=i+1<length?&prefix[i+1]:&move;
            construction->NextOrder=prefix.data();check(length==31);
            prefix.back().NextOrder=prefix.data();check(false);
        }
    }
}

void ShareSafetyRouting(){
    for(bool product:{false,true})for(bool attached:{false,true}){
        Fixture f;f.Install();auto* unit=product?f.Product():f.Lab();
        unit->TransporterUnit_p=attached?f.units.data()+3:nullptr;
        for(std::uint32_t bits:{0u,0x80000000u,1u,0x3e800000u,0x3f400000u,
                0x3f800000u,0x80000001u,0xbf000000u,0x7f800000u,0xff800000u,
                0x7f800001u,0x7fc00001u,0xffffffffu}){
            std::memcpy(&unit->Nanoframe,&bits,sizeof(bits));
            InlineX86StackBuffer actual;actual.Edx=reinterpret_cast<std::uintptr_t>(unit);
            actual.Eax=0x1234;actual.Ebx=0x2345;actual.Ecx=0x3456;
            actual.Esi=0x4567;actual.Edi=0x5678;actual.Ebp=0x6789;
            actual.Esp=0x789a;actual.EFlags_Dw=0x246;auto expected=actual;
            const bool incomplete=(bits&0x7fffffffu)!=0;
            if(incomplete)expected.rtnAddr_Pvoid=reinterpret_cast<void*>(std::uintptr_t(0x0049348bu));
            const auto before=f.Snapshot();
            std::feclearexcept(FE_ALL_EXCEPT);std::feraiseexcept(FE_DIVBYZERO|FE_INVALID);
            const int fpBefore=std::fetestexcept(FE_ALL_EXCEPT);
            assert(ShareUnitProc(&actual)==(incomplete?X86STRACKBUFFERCHANGE:0));
            assert(BytesOf(actual)==BytesOf(expected)&&f.Snapshot()==before);
            assert(std::fetestexcept(FE_ALL_EXCEPT)==fpBefore);
            std::feclearexcept(FE_ALL_EXCEPT);
        }
        // The safety check is independent of optional-selection eligibility:
        // malformed/dead definitions, replay state or a disabled UI cannot
        // allow a fractional nanoframe to reach the native give packet.
        unit->Health=0;unit->UnitType=nullptr;shared.PlayingDemo=true;
        unit->Nanoframe=0.5f;InlineX86StackBuffer actual;
        actual.Edx=reinterpret_cast<std::uintptr_t>(unit);const auto before=f.Snapshot();
        assert(ShareUnitProc(&actual)==X86STRACKBUFFERCHANGE&&f.Snapshot()==before);
    }
    InlineX86StackBuffer empty;const auto saved=BytesOf(empty);
    assert(ShareUnitProc(&empty)==0&&BytesOf(empty)==saved&&ShareUnitProc(nullptr)==0);
}

void InstallationGuards(){
    Fixture f;
    for(const auto& span:nativeSpans)for(unsigned failure=0;failure<3;++failure){
        FactoryPrequeue::Shutdown();const auto creates=hookCreates,attempts=hookAttempts;
        const auto before=f.Snapshot();
        if(failure==0)badAddress=span.address;
        if(failure==1)shortReadAddress=span.address;
        if(failure==2)failedReadAddress=span.address;
        f.Install();assert(!g_installed&&liveHooks.empty()&&hookCreates==creates&&hookAttempts==attempts);
        assert(f.Snapshot()==before);f.Check(f.Lab(),false);
        badAddress=shortReadAddress=failedReadAddress=0;
    }
    for(unsigned failure=1;failure<=expectedHookCount;++failure){
        const auto creates=hookCreates,deletes=hookDeletes;
        const auto before=f.Snapshot();throwHookNumber=hookAttempts+failure;
        f.Install();assert(!g_installed&&liveHooks.empty());
        assert(hookCreates-creates==failure-1&&hookDeletes-deletes==failure-1&&f.Snapshot()==before);
        for(unsigned i=0;i<std::size(nativeSpans);++i)assert(nativeMemory[i].bytes==nativeSpans[i].bytes);
        f.Check(f.Lab(),false);throwHookNumber=0;
    }
    for(unsigned site=0;site<expectedHookCount;++site)for(unsigned failure=0;failure<4;++failure){
        const auto creates=hookCreates,deletes=hookDeletes;const auto before=f.Snapshot();
        const unsigned address=nativeSpans[site].address;
        if(failure==0)failedWriteAddress=address;
        if(failure==1)shortPatchedReadAddress=address;
        if(failure==2)failedPatchedReadAddress=address;
        if(failure==3)missingPatchAddress=address;
        f.Install();assert(!g_installed&&liveHooks.empty()&&f.Snapshot()==before);
        assert(hookCreates-creates==site+1&&hookDeletes-deletes==site+1);
        for(unsigned i=0;i<std::size(nativeSpans);++i)assert(nativeMemory[i].bytes==nativeSpans[i].bytes);
        f.Check(f.Lab(),false);
        failedWriteAddress=shortPatchedReadAddress=failedPatchedReadAddress=missingPatchAddress=0;
    }
    const auto before=f.Snapshot();const auto reads=readCalls,creates=hookCreates;
    f.Install();assert(g_installed&&liveHooks.size()==expectedHookCount&&hookCreates==creates+expectedHookCount);
    assert(readCalls==reads+std::size(nativeSpans)+expectedHookCount&&f.Snapshot()==before);
    f.Check(f.Lab(),true);
    const auto installedReads=readCalls,installedCreates=hookCreates;f.Install();
    assert(readCalls==installedReads&&hookCreates==installedCreates);
    deletedHooks.clear();FactoryPrequeue::Shutdown();assert(!g_installed&&liveHooks.empty());
    for(unsigned i=0;i<expectedHookCount;++i)assert(deletedHooks[i]==nativeSpans[expectedHookCount-1-i].address);
    for(unsigned i=0;i<std::size(nativeSpans);++i)assert(nativeMemory[i].bytes==nativeSpans[i].bytes);
    assert(f.Snapshot()==before);f.Check(f.Lab(),false);
    const auto removed=hookDeletes;FactoryPrequeue::Shutdown();assert(hookDeletes==removed);
    f.Install();f.Check(f.Lab(),true);
}
int main(){
    EligibleAndReadOnly();RejectUnits();RejectWorlds();RoutersPreserveContext();
    FactoryProductEligibility();NativeImmediatePrefixes();ProductRoutersPreserveContext();
    ProductSettingIntent();ProductCompletionRouting();ShareSafetyRouting();InstallationGuards();
    assert(liveHooks.empty()&&hookCreates==hookDeletes);
    std::cout<<"Factory prequeue v7: factory/product eligibility, carrier routing, unfinished-share safety, 29 hooks, 80 preflight spans and rollback passed\n";
}
#else
int main(){
    Fixture f;const auto before=f.Snapshot();const auto reads=readCalls,creates=hookCreates,deletes=hookDeletes;
    f.Install();f.Check(f.Lab(),false);f.Check(reinterpret_cast<UnitStruct*>(std::uintptr_t(1)),false);
    for(bool completed:{false,true}){
        assert(!FactoryPrequeue::IsFactoryProduct(f.Lab(),completed));
        assert(!FactoryPrequeue::GetFactoryProductOrder(f.Lab(),completed));
        assert(!FactoryPrequeue::GetFactoryProductOrder(reinterpret_cast<UnitStruct*>(std::uintptr_t(1)),completed));
    }
    FactoryPrequeue::Shutdown();
    assert(f.Snapshot()==before&&readCalls==reads&&hookCreates==creates&&hookDeletes==deletes&&liveHooks.empty());
    std::cout<<"Compiled-out factory prequeue leaves native state untouched\n";
}
#endif
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--engine', type=Path, help='Read-only native PE signature check')
    arguments = parser.parse_args()
    if arguments.engine:
        check_engine(arguments.engine)
    spans = '\n'.join(
        f'    {{0x{address:08x}u,{{' + ','.join(f'0x{byte:02x}' for byte in bytes.fromhex(encoded)) + '}},'
        for address, encoded in SPANS)
    source = HARNESS.replace('// BYTE_SNAPSHOTS', spans).replace('// PRODUCTION', adapted_source())
    compiler = shlex.split(os.environ.get('CXX', 'g++'))
    # LeakSanitizer cannot run under the execution host's process tracing;
    # hook lifetime balance is asserted explicitly in the fixture instead.
    environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=0')
    with tempfile.TemporaryDirectory(prefix='factory-prequeue-test-') as directory:
        path = Path(directory)
        (path / 'test.cpp').write_text(source)
        for enabled in (1, 0):
            executable = path / f'factory-prequeue-{enabled}'
            subprocess.run(compiler + ['-std=c++17', '-Wall', '-Wextra', '-Werror',
                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-g',
                f'-DFACTORY_PREQUEUE_ENABLE={enabled}', '-I', str(ROOT),
                str(path / 'test.cpp'), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True, env=environment)


if __name__ == '__main__':
    main()
