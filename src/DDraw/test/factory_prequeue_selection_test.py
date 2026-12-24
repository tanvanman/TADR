#!/usr/bin/env python3
"""Exercise actual tdraw selection adapters with the production factory predicate.

Host-width mocks replace native layouts, UI refreshes and semaphore calls only.
The selected-type scan, screen scan, category filter, rectangle/Shift logic,
selection count and deselection bodies are extracted unchanged from production.
The one fixed engine singleton read in DeselectUnits is redirected to the fixture.
This does not launch TA or prove rendering, engine hooks or production timing.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from factory_prequeue_test import HARNESS, ROOT, SPANS, adapted_source


def function(source, signature):
    start = source.index(signature)
    body = source.index('{', start)
    depth = 1
    end = body + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


ADAPTER_FIXTURE = r'''
using BOOL=int;
using WORD=std::uint16_t;
using LPDWORD=DWORD*;
constexpr unsigned UnitValid2_State=0x20;
constexpr int INFINITE=-1;
unsigned waits=0,releases=0,refreshes=0,menus=0;
void WaitForSingleObject(int,int){++waits;}
void ReleaseSemaphore(int,int,void*){++releases;}
void UpdateSelectUnitEffect(){++refreshes;}
void ApplySelectUnitMenu_Wapper(){++menus;}
bool SetIDMaskInTypeAry(WORD id,DWORD* mask){mask[id/32]|=1u<<(id&31);return true;}
bool MatchInTypeAry(WORD id,DWORD* mask){return (mask[id/32]&(1u<<(id&31)))!=0;}
struct RECT{int left,top,right,bottom;};
// PRODUCTION_ENUM
struct ExternQuickKey {
    TAdynmemStruct* TAMainStruct_Ptr=nullptr;
    int Semaphore_OnlyInScreenSameType=1,Semaphore_FilterSelect=2,Semaphore_OnlyInScreenWeapon=3;
    int CategroyMaskSize=16;
    LPDWORD CommanderMask=nullptr,MobileWeaponMask=nullptr;
    LPDWORD ConstructorMask=nullptr,FactoryMask=nullptr;
    int SelectOnlyInScreenSameTypeUnit(BOOL);
    int SelectOnlyInScreenWeaponUnit(unsigned);
    int FilterSelectedUnitProc(TAUnitType);
    int SelectUnitInRect(TAUnitType,RECT*,bool);
};
// PRODUCTION_ADAPTERS

struct SelectionFixture:Fixture {
    std::array<short,5> hot={{1,2,3,4,5}};
    std::array<DWORD,4> commander={},weapon={},constructor={},factory={};
    ExternQuickKey key;
    SelectionFixture(){
        ta.Players[1].Units=units.data()+1;
        ta.Players[1].UnitsAry_End=units.data()+4;
        ta.Players[1].PlayerAryIndex=1;ta.Players[2].PlayerAryIndex=2;
        ta.HotUnits=hot.data();ta.NumHotUnits=hot.size();ta.ShowRangeUnitIndex=7;
        for(unsigned i=1;i<units.size();++i){
            auto& unit=units[i];unit.UnitSelected=0x30000020u;
            unit.Owner_PlayerPtr1=&ta.Players[1];
            unit.XPos=static_cast<int>(i)*100;unit.YPos=100;unit.ZPos=0;
        }
        units[3].UnitID=2;units[3].UnitType=&definitions[2];
        units[4].UnitID=3;units[4].UnitType=&definitions[3];
        units[4].Nanoframe=0;units[4].IsUnit=1;
        definitions[3].bmcode=1;definitions[3].UnitTypeMask_0=0;
        units[5].Owner_PlayerPtr0=units[5].Owner_PlayerPtr1=&ta.Players[2];
        units[5].cOwnerID=2;
        SetIDMaskInTypeAry(3,weapon.data());
        SetIDMaskInTypeAry(1,factory.data());SetIDMaskInTypeAry(2,factory.data());
        key.TAMainStruct_Ptr=&ta;key.CommanderMask=commander.data();
        key.MobileWeaponMask=weapon.data();key.ConstructorMask=constructor.data();
        key.FactoryMask=factory.data();Install();
    }
    bool Selected(unsigned index)const{return (units[index].UnitSelected&0x10)!=0;}
    void Select(unsigned index){units[index].UnitSelected|=0x10;}
    std::vector<unsigned char> Stable()const{
        auto world=ta;world.ShowRangeUnitIndex=0;
        auto pool=units;for(auto& unit:pool)unit.UnitSelected&=~0x10u;
        auto result=BytesOf(world);
        const auto append=[&result](const auto& value){const auto b=BytesOf(value);result.insert(result.end(),b.begin(),b.end());};
        append(pool);append(definitions);append(orders);append(actions);append(info);append(shared);
        append(hot);append(commander);append(weapon);append(constructor);append(factory);append(key);
        return result;
    }
    template<class Operation>int Run(Operation operation){
        const auto before=Stable();const auto priorWaits=waits,priorReleases=releases;
        const auto answer=operation();
        assert(Stable()==before&&waits-priorWaits==releases-priorReleases);
        return answer;
    }
};

constexpr bool enabled=FACTORY_PREQUEUE_ENABLE;

void ClickedFactoryCountsAndDeselects(){
    SelectionFixture f;f.Select(1);
    assert(CountSelectedUnits()==(enabled?1:0));
    f.Run([&](){DeselectUnits();return 0;});
    assert(f.Selected(1)==!enabled&&CountSelectedUnits()==0);
}

void SameTypeExpansion(){
    // Slot 1 is a clicked unfinished factory, slot 2 an unfinished twin.
    for(int first:{0,1}){
        SelectionFixture f;f.Select(1);
        assert(f.Run([&](){return f.key.SelectOnlyInScreenSameTypeUnit(first);})==0);
        assert(f.Selected(1)==!enabled&&!f.Selected(2)&&CountSelectedUnits()==0);
    }
    // A finished factory never brings in an unfinished twin.
    {SelectionFixture f;f.units[1].Nanoframe=0;f.Select(1);
        assert(f.Run([&](){return f.key.SelectOnlyInScreenSameTypeUnit(0);})==1);
        assert(f.Selected(1)&&!f.Selected(2)&&CountSelectedUnits()==1);}
    {SelectionFixture f;f.units[1].Nanoframe=f.units[2].Nanoframe=0;f.Select(1);
        assert(f.Run([&](){return f.key.SelectOnlyInScreenSameTypeUnit(0);})==2);}
}

void CategoryFiltering(){
    for(auto type:{WEAPONUNITS,FACTORYS,static_cast<TAUnitType>(FACTORYS|WEAPONUNITS)}){
        SelectionFixture f;f.Select(1);f.Select(4);
        const int expected=(type&WEAPONUNITS)?1:0;
        assert(f.Run([&](){return f.key.FilterSelectedUnitProc(type);})==expected);
        assert(f.Selected(1)==!enabled&&f.Selected(4)==bool(expected)&&CountSelectedUnits()==expected);
    }
    {SelectionFixture f;f.units[1].Nanoframe=0;f.Select(1);f.Select(2);
        assert(f.Run([&](){return f.key.FilterSelectedUnitProc(FACTORYS);})==1);
        assert(f.Selected(1)&&f.Selected(2)==!enabled);}
    {SelectionFixture f;f.Select(1); // Ctrl+S screen army.
        assert(f.Run([&](){return f.key.SelectOnlyInScreenWeaponUnit(MOVEUNITSELECTABLE);})==1);
        assert(f.Selected(1)==!enabled&&f.Selected(4)&&CountSelectedUnits()==1);}
}

void RectangleAndShift(){
    RECT lab={90,90,110,110},labAndArmy={90,90,410,110};
    // Never added, with or without Shift, alone or beside a finished unit.
    for(bool shift:{false,true}){
        SelectionFixture f;assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&lab,shift);})==0&&!f.Selected(1));
        assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&labAndArmy,shift);})==1);
        assert(!f.Selected(1)&&!f.Selected(2)&&f.Selected(4)&&CountSelectedUnits()==1);
    }
    // Clicked before: dropped by a new box, toggled inside a Shift box, kept outside it.
    {SelectionFixture f;f.Select(1);RECT army={390,90,410,110};
        assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&army,false);})==1);
        assert(f.Selected(1)==!enabled&&f.Selected(4));}
    {SelectionFixture f;f.Select(1);assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&lab,false);})==0);
        assert(f.Selected(1)==!enabled);}
    {SelectionFixture f;f.Select(1);assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&lab,true);})==0);
        assert(f.Selected(1)==!enabled);}
    {SelectionFixture f;f.Select(1);RECT army={390,90,410,110};
        assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&army,true);})==1);
        assert(f.Selected(1)&&f.Selected(4));}
    {SelectionFixture f;assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,nullptr,false);})==0);}
}

void ProductsNeverSelected(){
    for(bool constructor:{false,true}){
        SelectionFixture f;auto* child=f.Product(constructor);
        f.factory.fill(0);SetIDMaskInTypeAry(1,f.factory.data());
        SetIDMaskInTypeAry(2,constructor?f.SelectionFixture::constructor.data():f.weapon.data());
        child->Owner_PlayerPtr1=&f.ta.Players[1];child->XPos=200;child->YPos=100;child->ZPos=0;
        child->UnitSelected|=0x20u;f.units[4].UnitID=2;f.units[4].UnitType=&f.definitions[2];
        assert(!FactoryPrequeue::CanSelect(child));
        RECT both={90,90,210,110}; // The producing factory and the unit on its pad.
        for(bool shift:{false,true}){
            f.Run([&](){DeselectUnits();return 0;});
            assert(f.Run([&](){return f.key.SelectUnitInRect(ALL,&both,shift);})==1);
            assert(f.Selected(1)&&!f.Selected(2)&&CountSelectedUnits()==1);
        }
        f.Run([&](){DeselectUnits();return 0;});f.Select(4);
        assert(f.Run([&](){return f.key.SelectOnlyInScreenSameTypeUnit(0);})==1&&!f.Selected(2)&&f.Selected(4));
        assert(f.Run([&](){return f.key.SelectOnlyInScreenWeaponUnit(MOVEUNITSELECTABLE);})==(constructor?0:1));
        assert(!f.Selected(2));
    }
}

int main(){
    ClickedFactoryCountsAndDeselects();SameTypeExpansion();CategoryFiltering();RectangleAndShift();
    ProductsNeverSelected();
    assert(waits==releases&&refreshes==menus&&liveHooks.empty());
    std::cout<<"Production selection adapters passed: enabled="<<FACTORY_PREQUEUE_ENABLE<<"\n";
}
'''


def source():
    # Reuse the actual-predicate fixture and hook-memory mocks; no prequeue logic
    # is copied or reimplemented here. Native layouts are deliberately host-width.
    prefix = HARNESS.split('#if FACTORY_PREQUEUE_ENABLE\nvoid EligibleAndReadOnly(){', 1)[0]
    assert 'struct Fixture' in prefix and 'int main' not in prefix
    prefix = prefix.replace('struct PlayerInfo {', 'struct UnitStruct;\nstruct PlayerInfo {', 1)
    prefix = prefix.replace('struct PlayerStruct {', '''struct PlayerStruct {
    int PlayerAryIndex=0;
    UnitStruct* Units=nullptr;
    UnitStruct* UnitsAry_End=nullptr;''', 1)
    prefix = prefix.replace('PlayerStruct* Owner_PlayerPtr0=nullptr;',
                            'PlayerStruct* Owner_PlayerPtr0=nullptr;\n    PlayerStruct* Owner_PlayerPtr1=nullptr;', 1)
    prefix = prefix.replace('struct UnitStruct {', 'struct UnitStruct {\n    int XPos=0,YPos=0,ZPos=0;', 1)
    prefix = prefix.replace('struct TAdynmemStruct {', '''struct TAdynmemStruct {
    int NumHotUnits=0;
    short* HotUnits=nullptr;
    unsigned ShowRangeUnitIndex=0;''', 1)
    spans = '\n'.join(
        f'    {{0x{address:08x}u,{{' + ','.join(f'0x{byte:02x}' for byte in bytes.fromhex(encoded)) + '}},'
        for address, encoded in SPANS)
    prefix = prefix.replace('// BYTE_SNAPSHOTS', spans).replace('// PRODUCTION', adapted_source())
    quick = (ROOT / 'ExternQuickKey.cpp').read_text()
    hard = (ROOT / 'HardCodeFunctions.cpp').read_text()
    header = (ROOT / 'ExternQuickKey.h').read_text()
    enum_start = header.index('enum TAUnitType\n')
    enum_end = header.index('};', enum_start) + 2
    enum = header[enum_start:enum_end]
    select_start = header.index('enum SELECTMASK\n')
    select_end = header.index('};', select_start) + 2
    enum += '\n' + header[select_start:select_end]
    deselect = function(hard, 'void DeselectUnits(void)')
    singleton = '*((TAdynmemStruct * *)0x00511de8)'
    assert deselect.count(singleton) == 1
    deselect = deselect.replace(singleton, '*TAmainStruct_PtrPtr')
    bodies = [deselect, function(hard, 'int CountSelectedUnits (void)'),
              function(quick, 'int ExternQuickKey::SelectOnlyInScreenSameTypeUnit (BOOL FirstSelect_Flag)'),
              function(quick, 'int ExternQuickKey::FilterSelectedUnitProc (TAUnitType NeededType)'),
              function(quick, 'int ExternQuickKey::SelectOnlyInScreenWeaponUnit (unsigned int SelectWay_Mask)'),
              function(quick, 'int ExternQuickKey::SelectUnitInRect (TAUnitType NeededType, RECT * rect, bool shift)')]
    return prefix + ADAPTER_FIXTURE.replace('// PRODUCTION_ENUM', enum).replace(
        '// PRODUCTION_ADAPTERS', '\n\n'.join(bodies))


def main():
    compiler = shlex.split(os.environ.get('CXX', 'g++'))
    environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=0')
    with tempfile.TemporaryDirectory(prefix='factory-prequeue-selection-') as directory:
        path = Path(directory)
        (path / 'test.cpp').write_text(source())
        for enabled in (1, 0):
            executable = path / f'selection-{enabled}'
            # The unchanged legacy adapters contain unused locals/parameters
            # and index Players with the engine's char player ID.
            subprocess.run(compiler + ['-std=c++17', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-parameter', '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-Wno-char-subscripts',
                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-g',
                f'-DFACTORY_PREQUEUE_ENABLE={enabled}', '-I', str(ROOT),
                str(path / 'test.cpp'), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True, env=environment)


if __name__ == '__main__':
    main()
