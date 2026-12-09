#!/usr/bin/env python3
"""Execute native factory-product setting handlers and completion inheritance.

Extends the independent queue/completion fixture. Native move/fire handlers,
the squad setter's entry/final write, the factory's GetBuilt-install callsite,
and GetBuilt's inheritance instructions execute through the real hook library.
Existing squad-list allocation bookkeeping is bridged out; this fixture tests
the new entry callback and the native membership field, not those containers.
The saved-order entry reset executes its reviewed prologue with a harmless
test epilogue; the test does not deserialize a game or claim persistence.
No game is launched or attached.
"""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile

import factory_prequeue_orders_native_test as orders

ROOT = orders.ROOT
REBASE = orders.REBASE

MOVE_SETTING = bytes.fromhex('''
    8b 4c 24 08 8b 44 24 04 8b 51 36 8b 88 10 01 00 00 83 e2 03
    81 e1 ff ff f3 ff c1 e2 12 0b d1 89 90 10 01 00 00 b8 05 00 00 00 c2 0c 00
''')
FIRE_SETTING = bytes.fromhex('''
    8b 44 24 08 53 55 8b 6c 24 0c 8b 48 36 56 8b 95 10 01 00 00
    83 e1 03 c1 e1 14 81 e2 ff ff cf ff 57 0b ca 89 8d 10 01 00 00
    8b 40 36 85 c0 74 05 83 f8 01 75 1d 33 f6 8d 7d 1f bb 03 00 00 00
    f6 07 10 74 07 56 55 e8 a5 6f 08 00 46 83 c7 1c 4b 75 ed
    5f 5e 5d b8 05 00 00 00 5b c2 0c 00
''')
SQUAD_ENTRY = bytes.fromhex('51 8b 54 24 08')
SQUAD_ARGUMENT = bytes.fromhex('8b 5c 24 1c')
SQUAD_WRITE = bytes.fromhex('8b 54 24 18 89 9a ac 00 00 00 5f 5e 5d 5b 59 c2 08 00')
BIRTH_CALL = bytes.fromhex('e8 16 84 03 00')
LOAD_ENTRY = bytes.fromhex('81 ec 64 01 00 00')

EXTRA = r'''
static UnitStruct* birthChild=nullptr;
static UnitStruct* birthFactory=nullptr;
static unsigned birthAction=0;
static void* birthEntry=reinterpret_cast<void*>(0x204029a5u);

__declspec(naked) void __cdecl BirthReturn(){
    __asm {
        popad
        ret
    }
}
__declspec(naked) void __cdecl RunBirth(){
    __asm {
        pushad
        push 0
        push 0
        push 0
        mov eax,birthFactory
        push eax
        mov eax,birthChild
        push eax
        push 1
        mov eax,birthAction
        push eax
        jmp dword ptr [birthEntry]
    }
}

struct SettingsFixture : OrdersFixture {
    SettingsFixture(){
        // Model the real factory install call, including its metadata reset,
        // rather than directly calling the generic insertion bridge.
        ClearOrders(Child());
        birthChild=Child();birthFactory=Factory();birthAction=Action("GetBuilt");
        DWORD before=0,after=0;
        __asm { mov before,esp }
        RunBirth();
        __asm { mov after,esp }
        assert(before==after&&Queue(Child())==std::vector<unsigned>({Action("GetBuilt")}));
        assert(FactoryPrequeue::CanSelect(Child()));
    }
};

void ChangeSetting(SettingsFixture& f,bool fire,unsigned value){
    UnitStruct* child=f.Child();
    Request(child,fire?"Standing_FireOrder":"Standing_MoveOrder",false);
    RawOrder* setting=Head(child);
    setting->buildType=value;
    assert(setting->next&&setting->next->action==Action("GetBuilt"));
    assert(FactoryPrequeue::CanSelect(child)); // Immediate prefix stays selectable.
    const auto remaining=child->Nanoframe;
    const auto health=child->Health;
    auto expected=Image(*child);
    DWORD before=0,after=0;WORD fpBefore=0,fpAfter=0;
    __asm { mov before,esp }
    __asm fnstsw fpBefore
    const unsigned result=reinterpret_cast<Complete>(fire?0x20403100u:0x204030d0u)(child,setting,0);
    __asm fnstsw fpAfter
    __asm { mov after,esp }
    assert(result==5&&before==after&&fpBefore==fpAfter);
    const unsigned mask=fire?0x300000u:0xc0000u;
    const unsigned shift=fire?20u:18u;
    auto* state=reinterpret_cast<DWORD*>(expected.data()+0x110);
    *state=(*state&~mask)|((value&3u)<<shift);
    assert(Image(*child)==expected);
    assert(child->Nanoframe==remaining&&child->Health==health);
    assert(FactoryPrequeue::CanSelect(child));
    reinterpret_cast<Remove>(0x20439f80u)(child,setting);
    assert(Head(child)->action==Action("GetBuilt")&&FactoryPrequeue::CanSelect(child));
}

void ChangeSquad(SettingsFixture& f,unsigned squad){
    auto* child=f.Child();auto expected=Image(*child);
    DWORD before=0,after=0;
    __asm { mov before,esp }
    reinterpret_cast<void(__stdcall*)(UnitStruct*,unsigned)>(0x20480250u)(child,squad);
    __asm { mov after,esp }
    std::memcpy(expected.data()+0xac,&squad,sizeof(squad));
    assert(before==after&&Image(*child)==expected&&FactoryPrequeue::CanSelect(child));
}

void SetFactoryDefaults(SettingsFixture& f,unsigned move,unsigned fire,unsigned squad){
    f.Factory()->UnitSelected=(f.Factory()->UnitSelected&~0x3c0000u)
        |((move&3u)<<18)|((fire&3u)<<20);
    f.Factory()->SquadNumber=squad;
}

void NativeIndividualSettings(){
    FactoryPrequeue::Install();assert(g_installed);Flush();
    // Each individual setting overrides only that inherited field. Unchanged
    // fields continue to inherit the factory's current values at completion.
    for(unsigned mask=0;mask<8;++mask){
        SettingsFixture f;
        SetFactoryDefaults(f,1,2,9);
        if(mask&1u)ChangeSetting(f,false,2);
        if(mask&2u)ChangeSetting(f,true,1);
        if(mask&4u)ChangeSquad(f,3);
        const auto before=Image(*f.Child());
        const unsigned move=(mask&1u)?2u:1u,fire=(mask&2u)?1u:2u,squad=(mask&4u)?3u:9u;
        auto* construction=Head(f.Child());
        assert(construction->action==Action("GetBuilt"));
        f.Released();assert(f.Finish()==5);
        assert((f.Child()->UnitSelected&0x3c0000u)==((move<<18)|(fire<<20)));
        assert(f.Child()->SquadNumber==squad&&f.Child()->Health==1);
        assert(Head(f.Child())==construction);
        assert(Queue(f.Child())==std::vector<unsigned>({Action("GetBuilt"),Action("Park")}));
        assert(g_explicitSettings.find(f.Child())==g_explicitSettings.end());
    }
    // Explicitly removing group membership is also an individual decision.
    {SettingsFixture f;SetFactoryDefaults(f,1,2,9);ChangeSquad(f,0);
        f.Released();assert(f.Finish()==5&&f.Child()->SquadNumber==0);}
    // Stance settings alone do not suppress the factory's rally orders.
    {SettingsFixture f;SetFactoryDefaults(f,1,2,9);ChangeSetting(f,true,0);
        Request(f.Factory(),"Move",true);Request(f.Factory(),"Patrol",true);
        f.Released();assert(f.Finish()==5);
        assert((f.Child()->UnitSelected&0x300000u)==0);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Move"),Action("Patrol")}));}
    // Explicit orders and all three settings coexist; neither becomes a
    // factory default nor loses the protected construction barrier.
    {SettingsFixture f;SetFactoryDefaults(f,1,2,9);ChangeSetting(f,false,2);
        ChangeSetting(f,true,1);ChangeSquad(f,3);Request(f.Child(),"Build",false);
        Request(f.Child(),"Move",true);Request(f.Factory(),"Patrol",true);
        f.Released();assert(f.Finish()==5);
        assert((f.Child()->UnitSelected&0x3c0000u)==0x180000u&&f.Child()->SquadNumber==3);
        assert(Queue(f.Child())==std::vector<unsigned>({1,Action("Build"),Action("Move")}));}

    // Reproduce the old overwrite using the real completion instructions with
    // just the three setting-copy hooks removed. All other hooks remain live.
    for(unsigned i=0;i<kHookCount;++i)
        if(kSites[i].address==0x20402e98u||kSites[i].address==0x20402eacu||kSites[i].address==0x20402ed3u)
            g_hooks[i].reset();
    Flush();
    {SettingsFixture f;SetFactoryDefaults(f,1,2,9);ChangeSetting(f,false,2);
        ChangeSetting(f,true,1);ChangeSquad(f,3);f.Released();assert(f.Finish()==5);
        assert((f.Child()->UnitSelected&0x3c0000u)==0x240000u&&f.Child()->SquadNumber==9);}
    FactoryPrequeue::Shutdown();FactoryPrequeue::Install();assert(g_installed);Flush();

    // A birth callback clears intent even if the allocator reuses every native
    // identity value. Exercise the actual callsite and its stack layout.
    {SettingsFixture f;ChangeSetting(f,false,2);ChangeSetting(f,true,1);ChangeSquad(f,3);
        assert(g_explicitSettings.find(f.Child())!=g_explicitSettings.end());
        birthChild=f.Child();birthFactory=f.Factory();birthAction=Action("GetBuilt");
        RunBirth();assert(g_explicitSettings.find(f.Child())==g_explicitSettings.end());}
    // A saved-order restore clears local intent without depending on captured
    // game-clock ordering or reusing cached native object addresses.
    {SettingsFixture f;ChangeSetting(f,false,2);assert(!g_explicitSettings.empty());
        reinterpret_cast<void(__cdecl*)()>(0x2043a420u)();assert(g_explicitSettings.empty());}
    assert(ownedOrders.empty());FactoryPrequeue::Shutdown();Flush();
    std::puts("Native factory-product settings: move/fire/squad intent, untouched inheritance, immediate prefixes, birth/load reset and completion cleanup passed");
}
'''


def emit(folder):
    cpp, hooks = orders.emit(folder)
    source = cpp.read_text()
    arrays = '\n'.join(f'static const BYTE {name}[]={{' + orders.selection.byte_array(data) + '};'
                       for name, data in [('moveSettingBytes', MOVE_SETTING),
                                          ('fireSettingBytes', FIRE_SETTING),
                                          ('squadEntryBytes', SQUAD_ENTRY),
                                          ('squadArgumentBytes', SQUAD_ARGUMENT),
                                          ('squadWriteBytes', SQUAD_WRITE),
                                          ('birthCallBytes', BIRTH_CALL),
                                          ('loadEntryBytes', LOAD_ENTRY)])
    source = source.replace('int __cdecl main(){', arrays + '\n' + EXTRA + '\nint __cdecl main(){', 1)
    setup = r'''
    std::memcpy(reinterpret_cast<void*>(0x204030d0u),moveSettingBytes,sizeof(moveSettingBytes));
    std::memcpy(reinterpret_cast<void*>(0x20403100u),fireSettingBytes,sizeof(fireSettingBytes));
    std::memcpy(reinterpret_cast<void*>(0x20480250u),squadEntryBytes,sizeof(squadEntryBytes));
    // Native prologue saves the same four callee registers as the full setter;
    // only existing group-container allocation/list bookkeeping is omitted.
    const BYTE squadSaves[]={0x53,0x55,0x56,0x57};
    std::memcpy(reinterpret_cast<void*>(0x20480255u),squadSaves,sizeof(squadSaves));
    std::memcpy(reinterpret_cast<void*>(0x20480259u),squadArgumentBytes,sizeof(squadArgumentBytes));
    Bridge(0x2048025du,reinterpret_cast<void*>(0x204803a5u));
    std::memcpy(reinterpret_cast<void*>(0x204803a5u),squadWriteBytes,sizeof(squadWriteBytes));
    std::memcpy(reinterpret_cast<void*>(0x204029a5u),birthCallBytes,sizeof(birthCallBytes));
    Bridge(0x204029aau,reinterpret_cast<void*>(BirthReturn));
    std::memcpy(reinterpret_cast<void*>(0x2043a420u),loadEntryBytes,sizeof(loadEntryBytes));
    const BYTE loadReturn[]={0x81,0xc4,0x64,0x01,0x00,0x00,0xc3};
    std::memcpy(reinterpret_cast<void*>(0x2043a426u),loadReturn,sizeof(loadReturn));
    Flush();
'''
    # Prior native suites restore their hooks before this setup. Populate the
    # real instruction bodies before the settings suite installs its hooks.
    old = 'NativeOrdersAndCompletion();'
    assert source.count(old) == 1
    source = source.replace(old, old + setup + 'NativeIndividualSettings();')
    cpp.write_text(source)
    return cpp, hooks


def check_engine(path):
    data = path.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    assert data[:2] == b'MZ' and data[pe:pe+4] == b'PE\0\0'
    count = struct.unpack_from('<H', data, pe+6)[0]
    optional = pe+24
    optional_size = struct.unpack_from('<H', data, pe+20)[0]
    assert struct.unpack_from('<H', data, optional)[0] == 0x10b
    image_base = struct.unpack_from('<I', data, optional+28)[0]
    spans = ((0x4030d0, MOVE_SETTING), (0x403100, FIRE_SETTING),
             (0x480250, SQUAD_ENTRY), (0x4802c2, SQUAD_ARGUMENT),
             (0x4803a5, SQUAD_WRITE), (0x4029a5, BIRTH_CALL), (0x43a420, LOAD_ENTRY))
    for address, expected in spans:
        for i in range(count):
            header = optional+optional_size+40*i
            virtual_size, rva, raw_size, raw_offset = struct.unpack_from('<IIII', data, header+8)
            offset = address-image_base-rva
            if 0 <= offset and offset+len(expected) <= min(raw_size, virtual_size):
                assert data[raw_offset+offset:raw_offset+offset+len(expected)] == expected, hex(address)
                break
        else:
            raise AssertionError(f'Outside native file data: {address:x}')
    print('Read-only native setting/birth/load-entry check: 177 reviewed instruction bytes matched')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--emit', type=Path)
    parser.add_argument('--engine', type=Path)
    args = parser.parse_args()
    if args.engine:
        check_engine(args.engine)
    if args.emit:
        cpp, _ = emit(args.emit.resolve())
        print(f'Generated native settings fixture: {cpp}')
        return
    if os.name != 'nt':
        raise SystemExit('This check requires the Windows Win32 MSVC toolchain')
    with tempfile.TemporaryDirectory(prefix='factory-settings-native-') as directory:
        folder = Path(directory)
        cpp, hooks = emit(folder)
        binary = folder / 'factory-settings-native.exe'
        subprocess.run(['cl', '/nologo', '/std:c++17', '/EHsc', '/W3', '/O2', '/Gz',
            '/Oy-', '/MT', '/DFACTORY_PREQUEUE_ENABLE=1', '/D_CRT_SECURE_NO_WARNINGS',
            '/I' + str(ROOT), '/I' + str(ROOT / 'hook'), str(cpp),
            *(str(hook) for hook in hooks), '/Fe:' + str(binary),
            '/link', '/BASE:0x10000000', '/DYNAMICBASE:NO', '/FIXED',
            'kernel32.lib', 'user32.lib', 'advapi32.lib'], cwd=folder, check=True)
        subprocess.run([str(binary)], cwd=folder, check=True)


if __name__ == '__main__':
    main()
