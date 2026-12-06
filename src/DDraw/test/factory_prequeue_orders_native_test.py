#!/usr/bin/env python3
"""Run native order insertion and factory completion through the real Win32 hooks.

Uses the selection fixture's synthetic, rebased memory image, not a running TA.
The reviewed 43ADC0, 439F80 and 402DA0 instruction snapshots execute unchanged
apart from the GetBuilt x87 zero operand. Allocator, order construction and
unrelated script/UI lookups are controlled bridges; native queue linkage,
protected-order retention, completion branches and return values execute here.
This does not simulate movement, nanolathing, rendering or multiplayer.
"""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile

import factory_prequeue_native_test as selection

ROOT = selection.ROOT
REBASE = selection.REBASE

NEW_ORDER = bytes.fromhex('''
    53 55 56 57 6a 56 e8 45 a1 07 00 83 c4 04 85 c0 74 28 8b 4c 24 2c 8b 54
    24 28 6a 00 51 8b 4c 24 2c 52 8b 54 24 2c 51 8b 4c 24 24 52 51 8b c8 e8
    cc f2 ff ff 89 44 24 2c eb 08 c7 44 24 2c 00 00 00 00 8b 44 24 18 85 c0
    75 51 8b 54 24 2c f6 42 42 40 75 47 8b 44 24 1c 8b 70 5c 8b 68 5c 8d 78
    5c 85 f6 74 36 b3 04 84 5e 42 74 05 8d 7e 4a eb 24 8b 4e 4a 3b f5 89 0f
    74 07 81 4e 42 00 00 01 00 85 f6 74 10 8b ce e8 a4 f3 ff ff 56 e8 ce a0
    07 00 83 c4 04 8b 37 85 f6 75 cc 8b 4c 24 2c 8b 54 24 1c bb 00 00 04 00
    bd 00 40 00 00 85 59 42 75 62 8b 72 5c 8d 7a 5c 85 f6 74 54 8b 46 42 85
    c5 74 4d 85 c3 8d 4a 60 75 02 8b cf 8b 01 85 c0 74 34 3b c6 74 0c 8d 48
    4a 8b 40 4a 85 c0 75 f2 eb 24 8b 56 4a 3b f6 89 11 74 07 81 4e 42 00 00
    01 00 85 f6 74 10 8b ce e8 33 f3 ff ff 56 e8 5d a0 07 00 83 c4 04 8b 37
    8b 54 24 1c 85 f6 75 ac 8b 4c 24 2c 8b 79 42 8b 74 24 18 83 cf 01 85 f6
    89 79 42 8b c7 75 06 80 cc 20 89 41 42 8b 41 42 a9 20 00 04 00 74 58 23
    c3 74 05 8b 52 60 eb 03 8b 52 5c 85 c0 74 09 8b 44 24 1c 8d 48 60 eb 07
    8b 4c 24 1c 83 c1 5c 8b 01 3b c2 74 0a 8d 48 4a 8b 40 4a 3b c2 75 f6 8b
    44 24 2c 89 01 8b 4c 24 1c 85 d2 89 48 0e 89 50 4a 74 72 8b 52 42 8b 48
    42 23 d5 0b ca 89 48 42 5f 5e 5d 5b c2 1c 00 8b 74 24 2c 8d 4a 5c 89 56
    0e ba 00 10 00 00 0b c2 89 46 42 8b 01 85 c0 74 3b 85 50 42 75 16 8d 48
    4a 8b 40 4a 85 c0 75 f1 89 46 4a 89 31 5f 5e 5d 5b c2 1c 00 8b 48 42 80
    e5 ef 89 48 42 8b 4c 24 1c 89 4e 0e 8b 50 4a 89 56 4a 89 70 4a 5f 5e 5d
    5b c2 1c 00 c7 46 4a 00 00 00 00 89 31 5f 5e 5d 5b c2 1c 00
''')

GET_BUILT = bytes.fromhex('''
    83 ec 08 53 55 56 57 8b 7c 24 1c d9 87 04 01 00 00 d8 1d d0 c6 4f 00 df
    e0 f6 c4 40 0f 84 4c 01 00 00 57 e8 48 93 01 00 83 3f 00 0f 84 2e 01 00
    00 8b 6c 24 20 33 db 8b 45 16 85 c0 0f 84 00 01 00 00 68 a4 10 50 00 8d
    4c 24 14 e8 70 59 03 00 68 9c 10 50 00 8d 4c 24 18 e8 62 59 03 00 8b 45
    16 8b 70 5c 85 f6 74 67 8a 4e 04 8a 54 24 10 32 c0 3a ca 88 44 24 24 75
    10 8d 46 22 8d 4c 24 20 50 6a 00 57 6a 02 51 eb 14 3a 4c 24 14 75 19 8d
    56 22 8d 44 24 1c 52 6a 00 57 6a 09 50 e8 9e c2 03 00 8a 00 88 44 24 24
    84 c0 74 1c 8b 54 24 24 6a 00 8d 4e 22 6a 00 51 6a 00 57 6a 01 52 e8 5d
    7f 03 00 bb 01 00 00 00 8b 76 4a 85 f6 75 99 8b 8f 10 01 00 00 f7 c1 00
    00 00 10 74 65 f6 c5 40 75 60 8b 45 16 8b 90 10 01 00 00 f7 c2 00 00 00
    10 74 4f f6 c6 40 75 4a 8b c2 33 c1 25 00 00 0c 00 33 c1 89 87 10 01 00
    00 8b 4d 16 8b 89 10 01 00 00 33 c8 81 e1 00 00 30 00 33 c8 8b 87 96 00
    00 00 89 8f 10 01 00 00 83 38 00 74 15 80 78 73 01 75 0f 8b 45 16 8b 90
    ac 00 00 00 89 97 ac 00 00 00 85 db 75 19 53 53 53 53 57 6a 01 51 8b cc
    68 58 13 50 00 e8 66 58 03 00 e8 c1 7e 03 00 b8 05 00 00 00 5f 5e 5d 5b
    83 c4 08 c2 0c 00 8b 74 24 20 33 c0 8a 46 05 83 e8 00 74 70 48 74 69 48
    74 0f b8 07 00 00 00 5f 5e 5d 5b 83 c4 08 c2 0c 00 8b 44 24 24 f6 c4 80
    74 21 6a 1e 8b ce e8 3d 6f 03 00 8b 46 06 80 cc 80 89 46 06 b8 02 00 00
    00 5f 5e 5d 5b 83 c4 08 c2 0c 00 a8 01 74 11 6a 0b 8b ce e8 18 6f 03 00
    6a 0b 57 e8 60 8d 01 00 8b 46 06 80 cc 80 89 46 06 b8 02 00 00 00 5f 5e
    5d 5b 83 c4 08 c2 0c 00 6a 1e eb 0e 6a 03 8b cf e8 1b 69 08 00 68 2c 01
    00 00 8b ce e8 df 6e 03 00 8b 46 06 5f 80 cc 80 89 46 06 5e 5d b8 01 00
    00 00 5b 83 c4 08 c2 0c 00
''')

REMOVE_ORDER = bytes.fromhex('''
    8b 44 24 04 56 8b 74 24 0c 8b 50 5c 8d 48 5c f7 46 42 00 00 04 00 74 03
    8d 48 60 8b 01 85 c0 74 36 3b c6 74 0e 8d 48 4a 8b 40 4a 85 c0 75 f2 5e
    c2 08 00 8b 46 4a 3b f2 89 01 74 07 81 4e 42 00 00 01 00 85 f6 74 10 8b
    ce e8 22 02 00 00 56 e8 4c af 07 00 83 c4 04 5e c2 08 00
''')



EXTRA = r'''
#include <cstdlib>
#include <cstdio>
#include <algorithm>

#pragma pack(push,1)
struct RawOrder {
    void* vtable;BYTE action,state;DWORD wake,unknown;
    UnitStruct* unit;DWORD field12;UnitStruct* target;DWORD field1a;void* self;
    DWORD position[3];BYTE middle[8];DWORD buildType,param1,param2,flags,start;
    RawOrder* next;DWORD mask,callback;
};
#pragma pack(pop)
static_assert(sizeof(RawOrder)==0x56,"Native order size");
static_assert(offsetof(RawOrder,flags)==0x42,"Native queue flags");
static_assert(offsetof(RawOrder,next)==0x4a,"Native next order");

static std::vector<void*> ownedOrders;
static unsigned refreshCalls=0,timerCalls=0;
static COBHandle orderHandlers[32]={};
static const char* orderNames[]={nullptr,"GetBuilt","BuildingBuild","Standing_MoveOrder",
    "Standing_FireOrder","Move","Patrol","Guard","Attack","Repair","Reclaim","Build","Stop"};
unsigned Action(const char* name){
    for(unsigned i=1;i<std::size(orderNames);++i)
        if(std::strcmp(orderNames[i],name)==0)return i;
    std::fprintf(stderr,"Unknown fixture action name: %s\n",name?name:"<null>");
    assert(false);return 0;
}
unsigned NativeFlags(unsigned action){
    switch(action){
    case 1:return 0x224; // GetBuilt: protected construction barrier
    case 2:return 0x10010c; // BuildingBuild: native factory production
    case 3:case 4:return 0x10060; // immediate setting handlers
    case 5:return 0x402; // Move_Ground, template 4FC71A
    case 6:return 0x412; // Patrol, template 4FC7C9
    case 7:return 0x200;
    case 8:return 0x280;
    case 9:return 0x100208; // HelpBuild, template 4FC846
    case 10:return 0x100800; // Reclaim, template 4FC8C3
    case 11:return 0x100508; // MobileBuild, template 4FC82D
    case 12:return 0;
    default:
        std::fprintf(stderr,"Unknown native constructor action: 0x%08x\n",action);
        assert(false);return 0;
    }
}
void* __cdecl AllocateOrder(std::size_t size){
    assert(size==sizeof(RawOrder));void* p=std::calloc(1,size);assert(p);
    ownedOrders.push_back(p);return p;
}
void __cdecl FreeOrder(void* p){
    const auto i=std::find(ownedOrders.begin(),ownedOrders.end(),p);
    assert(i!=ownedOrders.end());ownedOrders.erase(i);std::free(p);
}
// The real 43A0C0 reads its action argument as BYTE. Native completion passes
// a byte-valued scratch slot whose upper DWORD bytes are unspecified.
RawOrder* __fastcall ConstructOrder(RawOrder* self,void*,BYTE action,
        UnitStruct* target,const void* position,DWORD p1,DWORD p2,DWORD p3){
    self->action=static_cast<BYTE>(action);self->target=target;self->self=self;
    if(position)std::memcpy(self->position,position,sizeof(self->position));
    self->buildType=p1;self->param1=p2;self->param2=p3;
    self->flags=NativeFlags(action);return self;
}
void __fastcall DestroyOrder(RawOrder*,void*){}
void __stdcall RefreshUnit(UnitStruct*){++refreshCalls;}
void __fastcall DelayOrder(RawOrder*,void*,unsigned){++timerCalls;}
void __fastcall StartScript(UnitStruct*,void*,unsigned){}
void __stdcall SignalScript(UnitStruct*,unsigned){}
BYTE* __fastcall Lookup(BYTE* result,void*,const char* name){
    const auto p=reinterpret_cast<std::uintptr_t>(name);
    if(p==0x005010a4u)*result=static_cast<BYTE>(Action("Move"));
    else if(p==0x0050109cu)*result=static_cast<BYTE>(Action("Patrol"));
    else {
        if(p!=0x00501358u)std::fprintf(stderr,"Unknown native action-name pointer: 0x%08x\n",unsigned(p));
        assert(p==0x00501358u);*result=static_cast<BYTE>(Action("Stop"));
    }
    return result;
}
BYTE* __stdcall TypeToAction(unsigned* result,unsigned type,UnitStruct*,UnitStruct*,void*){
    assert(type==2||type==9);*result=Action(type==2?"Move":"Patrol");
    return reinterpret_cast<BYTE*>(result);
}
void Bridge(unsigned address,const void* target){
    BYTE instruction[5]={0xe9};
    const DWORD displacement=static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(target)-address-5);
    std::memcpy(instruction+1,&displacement,4);
    std::memcpy(reinterpret_cast<void*>(address),instruction,sizeof(instruction));
}
using Insert=void(__stdcall*)(unsigned,int,UnitStruct*,UnitStruct*,const void*,DWORD,DWORD);
using Complete=unsigned(__stdcall*)(UnitStruct*,RawOrder*,unsigned);
using Remove=void(__stdcall*)(UnitStruct*,RawOrder*);
RawOrder* Head(UnitStruct* unit){return reinterpret_cast<RawOrder*>(unit->UnitOrders);}
std::vector<unsigned> Queue(UnitStruct* unit){
    std::vector<unsigned> result;
    for(auto* p=Head(unit);p;p=p->next){
        assert(result.size()<32&&p->unit==unit);result.push_back(p->action);
    }
    return result;
}
void Request(UnitStruct* unit,const char* name,bool shift,UnitStruct* target=nullptr){
    DWORD position[3]={0x100000,0,0x200000};
    reinterpret_cast<Insert>(0x2043adc0u)(Action(name),shift,unit,target,position,0,0);
}
void ClearOrders(UnitStruct* unit){
    auto* p=Head(unit);unit->UnitOrders=nullptr;
    while(p){auto* next=p->next;FreeOrder(p);p=next;}
}
struct OrdersFixture {
    Fixture native;
    OrdersFixture(){
        native.MakeProduct();
        for(unsigned i=1;i<std::size(orderNames);++i){
            orderHandlers[i]={};orderHandlers[i].technicalName=orderNames[i];
        }
        *COBSciptHandler_Begin=orderHandlers;
        *COBSciptHandler_End=orderHandlers+std::size(orderNames);
        // Replace the selection fixture's non-owning bootstrap orders with
        // heap orders built and linked by the actual native insertion code.
        Child()->UnitOrders=nullptr;Factory()->UnitOrders=nullptr;
        Request(Factory(),"BuildingBuild",true,Child());
        Request(Child(),"GetBuilt",true,Factory());
        assert(Head(Child())->flags==0x225);
        assert(FactoryPrequeue::CanSelect(Child()));
    }
    ~OrdersFixture(){ClearOrders(Child());ClearOrders(Factory());}
    UnitStruct* Child(){return native.Lab();}
    UnitStruct* Factory(){return native.units+2;}
    void Released(){
        Child()->Nanoframe=0;
        // FinishConstruction detaches before GetBuilt observes completion;
        // BuildingBuild can already have cleared its production target too.
        Child()->TransporterUnit_p=nullptr;Head(Factory())->target=nullptr;
    }
    unsigned Finish(){
        auto* child=Child();auto* old=Head(child);DWORD before=0,after=0;
        WORD fpBefore=0,fpAfter=0;
        const auto refreshed=refreshCalls;
        __asm { mov before,esp }
        __asm fnstsw fpBefore
        const unsigned result=reinterpret_cast<Complete>(0x20402da0u)(child,old,0);
        __asm fnstsw fpAfter
        __asm { mov after,esp }
        assert(before==after&&(fpBefore&0x3800u)==(fpAfter&0x3800u));
        if(child->Nanoframe==0)assert(refreshCalls==refreshed+1);
        else assert(refreshCalls==refreshed);
        return result;
    }
};
void NativeOrdersAndCompletion(){
    FactoryPrequeue::Install();assert(g_installed);Flush();
    {
        OrdersFixture f; DWORD position[3]={0x100000,0,0x200000};
        reinterpret_cast<Insert>(0x2043adc0u)(0xa5a50000u|Action("Move"),1,f.Child(),nullptr,position,0,0);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Move")}));
    }
    const char* actions[]={"Move","Patrol","Guard","Attack","Repair","Reclaim","Build","Stop"};
    for(const char* action:actions){
        OrdersFixture f;auto* child=f.Child();auto* barrier=Head(child);
        const auto build=child->Nanoframe;
        const auto health=child->Health;
        Request(child,action,false);
        assert(Head(child)==barrier&&Queue(child)==std::vector<unsigned>({1,Action(action)}));
        Request(child,"Move",true);
        assert(Queue(child)==std::vector<unsigned>({1,Action(action),Action("Move")}));
        Request(child,"Guard",false);
        assert(Head(child)==barrier&&Queue(child)==std::vector<unsigned>({1,Action("Guard")}));
        assert(child->Nanoframe==build&&child->Health==health&&barrier->target==f.Factory());
        // Construction still owns dispatch while the remaining fraction is
        // non-zero; ordinary orders sit after it rather than executing early.
        assert(f.Finish()==1&&Head(child)==barrier);
    }
    // Reproduce the old completion behavior without the new rally hook.
    unsigned rallyIndex=kHookCount;
    for(unsigned i=0;i<kHookCount;++i)if(kSites[i].address==0x20402dd5u)rallyIndex=i;
    assert(rallyIndex<kHookCount&&g_hooks[rallyIndex]);
    g_hooks[rallyIndex].reset();Flush();
    {OrdersFixture f;Request(f.Child(),"Attack",false);Request(f.Factory(),"Patrol",true);
        f.Released();assert(f.Finish()==5);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Attack"),Action("Patrol")}));}
    FactoryPrequeue::Shutdown();FactoryPrequeue::Install();assert(g_installed);Flush();
    for(bool factoryRally:{false,true}){
        OrdersFixture f;Request(f.Child(),"Build",false);Request(f.Child(),"Move",true);
        if(factoryRally){Request(f.Factory(),"Move",true);Request(f.Factory(),"Patrol",true);}
        f.Released();auto* old=Head(f.Child());assert(f.Finish()==5&&Head(f.Child())==old);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Build"),Action("Move")}));
        // Return 5 requests normal native dispatcher removal of GetBuilt.
        // Execute that native removal too: the first individual order is next.
        reinterpret_cast<Remove>(0x20439f80u)(f.Child(),old);
        assert(Queue(f.Child())==std::vector<unsigned>({Action("Build"),Action("Move")}));
    }
    // A product with no individual orders still gets the factory's ordinary
    // rally sequence, or native Stop when the factory has no Move/Patrol.
    {OrdersFixture f;f.Released();assert(f.Finish()==5);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Stop")}));}
    {OrdersFixture f;Request(f.Factory(),"Move",true);Request(f.Factory(),"Patrol",true);
        f.Released();assert(f.Finish()==5);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Move"),Action("Patrol")}));}
    assert(ownedOrders.empty());FactoryPrequeue::Shutdown();Flush();
    std::puts("Native protected GetBuilt insertion/replacement, delayed dispatch, individual completion orders and default rally passed");
}
'''


def emit(folder):
    assert len(NEW_ORDER) == 0x43afb4-0x43adc0
    assert len(GET_BUILT) == 0x402fb9-0x402da0
    assert len(REMOVE_ORDER) == 0x439fdb-0x439f80
    assert GET_BUILT[0x402dd5-0x402da0:0x402dda-0x402da0] == bytes.fromhex('33 db 8b 45 16')
    cpp, hooks = selection.emit(folder)
    source = cpp.read_text()
    source = source.replace('int __cdecl main(){', EXTRA + '\nint __cdecl main(){', 1)
    source = source.replace('MissingSelectionHooksReproduce();NativeSelectionChanges();',
                            'MissingSelectionHooksReproduce();NativeSelectionChanges();NativeOrdersAndCompletion();')
    # Extend only the synthetic fixture's reserved regions. Existing selection
    # ranges and production preflight bytes keep their original behavior.
    marker = 'static const unsigned nativeRegionBases[]={'
    start = source.index(marker) + len(marker)
    end = source.index('};', start)
    regions = {int(x.strip().rstrip('u'), 16) for x in source[start:end].split(',') if x}
    regions.update((0x20400000, 0x20430000, 0x204b0000))
    source = source[:start] + ','.join(f'0x{x:08x}u' for x in sorted(regions)) + source[end:]
    get_built = GET_BUILT.replace(bytes.fromhex('d8 1d d0 c6 4f 00'),
                                 b'\xd8\x1d' + struct.pack('<I', 0x004fc6d0 + REBASE))
    assert len(get_built) == len(GET_BUILT)
    arrays = '\n'.join(f'static const BYTE {name}[]={{' + selection.byte_array(data) + '};'
                       for name, data in [('newOrderBytes', NEW_ORDER),
                                          ('getBuiltBytes', get_built),
                                          ('removeOrderBytes', REMOVE_ORDER)])
    source = source.replace('#include <cstdlib>', arrays + '\n#include <cstdlib>', 1)
    setup = r'''
    std::memcpy(reinterpret_cast<void*>(0x2043adc0u),newOrderBytes,sizeof(newOrderBytes));
    std::memcpy(reinterpret_cast<void*>(0x20402da0u),getBuiltBytes,sizeof(getBuiltBytes));
    std::memcpy(reinterpret_cast<void*>(0x20439f80u),removeOrderBytes,sizeof(removeOrderBytes));
    *reinterpret_cast<DWORD*>(0x204fc6d0u)=0;
    Bridge(0x204b4f10u,reinterpret_cast<void*>(AllocateOrder));
    Bridge(0x204b4f20u,reinterpret_cast<void*>(FreeOrder));
    Bridge(0x2043a0c0u,reinterpret_cast<void*>(ConstructOrder));
    Bridge(0x2043a1f0u,reinterpret_cast<void*>(DestroyOrder));
    Bridge(0x2041c110u,reinterpret_cast<void*>(RefreshUnit));
    Bridge(0x20439e80u,reinterpret_cast<void*>(DelayOrder));
    Bridge(0x204898b0u,reinterpret_cast<void*>(StartScript));
    Bridge(0x2041bcd0u,reinterpret_cast<void*>(SignalScript));
    Bridge(0x20438760u,reinterpret_cast<void*>(Lookup));
    Bridge(0x2043f0e0u,reinterpret_cast<void*>(TypeToAction));
    Flush();
'''
    # Install unrelated bridges only after the original selection regressions.
    source = source.replace('NativeSelectionChanges();NativeOrdersAndCompletion();',
                            'NativeSelectionChanges();' + setup + 'NativeOrdersAndCompletion();')
    cpp.write_text(source)
    return cpp, hooks


def check_engine(path):
    data = path.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    assert data[:2] == b'MZ' and data[pe:pe+4] == b'PE\0\0'
    sections = struct.unpack_from('<H', data, pe+6)[0]
    optional = pe+24
    optional_size = struct.unpack_from('<H', data, pe+20)[0]
    assert struct.unpack_from('<H', data, optional)[0] == 0x10b
    image_base = struct.unpack_from('<I', data, optional+28)[0]
    for address, expected in ((0x43adc0, NEW_ORDER), (0x402da0, GET_BUILT),
                              (0x439f80, REMOVE_ORDER)):
        for i in range(sections):
            header = optional+optional_size+40*i
            virtual_size, rva, raw_size, raw_offset = struct.unpack_from('<IIII', data, header+8)
            offset = address-image_base-rva
            if 0 <= offset and offset+len(expected) <= min(raw_size, virtual_size):
                assert data[raw_offset+offset:raw_offset+offset+len(expected)] == expected, hex(address)
                break
        else:
            raise AssertionError(f'Outside native file data: {address:x}')
    print('Read-only native order/completion check: 1128 reviewed instruction bytes matched')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--emit', type=Path)
    parser.add_argument('--engine', type=Path)
    args = parser.parse_args()
    if args.engine:
        check_engine(args.engine)
    if args.emit:
        cpp, _ = emit(args.emit.resolve())
        print(f'Generated native orders fixture: {cpp}')
        return
    if os.name != 'nt':
        raise SystemExit('This check requires the Windows Win32 MSVC toolchain')
    with tempfile.TemporaryDirectory(prefix='factory-orders-native-') as directory:
        folder = Path(directory)
        cpp, hooks = emit(folder)
        binary = folder / 'factory-orders-native.exe'
        subprocess.run(['cl', '/nologo', '/std:c++17', '/EHsc', '/W3', '/O2', '/Gz',
            '/Oy-', '/MT', '/DFACTORY_PREQUEUE_ENABLE=1', '/D_CRT_SECURE_NO_WARNINGS',
            '/I' + str(ROOT), '/I' + str(ROOT / 'hook'), str(cpp),
            *(str(hook) for hook in hooks), '/Fe:' + str(binary),
            '/link', '/BASE:0x10000000', '/DYNAMICBASE:NO', '/FIXED',
            'kernel32.lib', 'user32.lib', 'advapi32.lib'], cwd=folder, check=True)
        subprocess.run([str(binary)], cwd=folder, check=True)


if __name__ == '__main__':
    main()
