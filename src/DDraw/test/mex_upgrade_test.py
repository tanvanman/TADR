#!/usr/bin/env python3
"""Compile real extractor-upgrade helpers with native TA calls mocked.

Mapping, builder eligibility, menu placement, exact footprint validation,
clearance, alignment and Shift cancellation run verbatim from MexUpgrade.cpp. Only fixed-address native
bridges and their process scratch guard are mocked. Windows ABI/build validation
remains a separate check. Requires g++ (or $CXX).
"""

import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile


DDRAW = Path(__file__).resolve().parent.parent


def extract(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    tokens = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', re.S)
    depth = 0
    for token in tokens.finditer(source, opening):
        if token.group() == "{":
            depth += 1
        elif token.group() == "}":
            depth -= 1
            if depth == 0:
                return source[start:token.end()]
    raise RuntimeError(f"Unclosed production definition: {signature}")


HARNESS = r'''
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <strings.h>
#include <vector>
#include <utility>
#include "MexUpgradeMenu.h"
#include "MexUpgrade.h"
#if !MEX_UPGRADE_ENABLE
#error "The behavior harness requires compiled-in extractor upgrades"
#endif
#define _strnicmp strncasecmp
#define __stdcall
#define __fastcall
#define __thiscall
using UINT=unsigned;using WPARAM=std::uintptr_t;
using BYTE=unsigned char;using DWORD=std::uint32_t;
constexpr int TRUE = 1, FALSE = 0;
constexpr unsigned builder = 1, canfly = 2, WATCH = 4, canmove = 8;
constexpr int UnitSelected_State = 0x10, Player_LocalHuman = 1, TAInGame = 1;
constexpr unsigned MK_CONTROL = 8, MK_SHIFT = 4, MK_RBUTTON = 2, MK_LBUTTON = 1;
constexpr unsigned WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202, WM_RBUTTONDOWN = 0x204, WM_RBUTTONUP = 0x205, VK_CONTROL = 0x11, VK_MENU = 0x12;
namespace ordertype { constexpr int STOP = 1, BUILD = 14; }
struct POINT { int x=0,y=0; };
struct RECT { int left=0,top=0,right=0,bottom=0; };
struct Position_Dword { std::uint16_t x_, X, z_, Z, y_, Y; };
struct GAFFrame {
    unsigned short Width, Height, xPosition, yPosition;
    unsigned char Background, Compressed;
    unsigned short FramePointers;
    unsigned Unknown0;
    unsigned char* PtrFrameBits;
    unsigned FPS;
};
struct GAFENTRY { GAFFrame* PtrFrame; int Animated; };
struct GAFSequence {
    unsigned short Frames;
    unsigned Signature;
    unsigned short Padding;
    char Name[32];
    GAFENTRY PtrFrameAry[1];
};
struct DesktopGUI { void* Cursor_3 = nullptr; };
struct _OFFSCREEN { void* lpSurface = nullptr; };
struct UnitDefStruct {
    char UnitName[32] = {};
    char Side[8] = {};
    short* CANBUILD_ptr = nullptr;
    int canbuildCount = 0, bmcode = 0, FootX = 1, FootY = 1, buildLimit = -1, GUINum = 2;
    int lRawSpeed_maxvelocity = 0;
    float extractsmetal = 0;
    unsigned short nMaxHP = 100;
    unsigned UnitTypeMask_0 = 0, UnitTypeMask_1 = 0;
    char* YardMap = nullptr;
};
struct PlayerStruct;
struct UnitOrdersStruct;
struct UnitStruct {
    short UnitID = 0;
    UnitDefStruct* UnitType = nullptr;
    PlayerStruct* Owner_PlayerPtr0 = nullptr;
    unsigned UnitSelected = 0;
    short UnitInGameIndex = 0;
    float Nanoframe = 0;
    short Health = 100;
    int IsUnit = 0;
    unsigned short XPos = 0, YPos = 0, ZPos = 0;
    int XGridPos = 0, YGridPos = 0, SizeFootX = 0, SizeFootZ = 0;
    UnitOrdersStruct* UnitOrders = nullptr;
};
struct UnitOrdersStruct {
    UnitOrdersStruct* NextOrder = nullptr;
    unsigned COBHandler_index = 0, BuildUnitID = 0, State = 0, Order_State = 0, StartTime = 0;
    UnitStruct* AttackTargat = nullptr;
    UnitStruct* Unit_ptr = nullptr;
    Position_Dword Pos = {};
};
static bool rotationEnabled=false,rotationAllowed=true;
static int rotationFacing=0;
static std::vector<std::pair<UnitOrdersStruct*,int>> taggedRotations;
struct CUnitRotate {
    static CUnitRotate* GetInstance(){static CUnitRotate instance;return rotationEnabled?&instance:nullptr;}
    int GetRotation()const{return rotationFacing;}
    bool IsRotationAllowed(unsigned,int)const{return rotationAllowed;}
    void TagOrderRotation(UnitOrdersStruct* order,int facing){taggedRotations.emplace_back(order,facing);}
};
struct PlayerInfoStruct { unsigned PropertyMask = 0; int RaceSide = 0; };
struct PlayerStruct {
    UnitStruct* Units = nullptr;
    UnitStruct* UnitsAry_End = nullptr;
    PlayerInfoStruct* PlayerInfo = nullptr;
    int My_PlayerType = Player_LocalHuman, PlayerAryIndex = 0;
};
struct FeatureStruct { unsigned occupyingUnitNumber = 0, flags = 0; bool visible = true; };
struct TAdynmemStruct {
    int PrepareOrder_Type = ordertype::STOP, BuildSpotState = 6, InterfaceType = 0;
    short BuildUnitID = 0;
    unsigned CircleSelect_Pos1TAx = 0, CircleSelect_Pos1TAy = 0, CircleSelect_Pos1TAz = 0;
    int LocalHumanPlayer_PlayerID = 0, FeatureMapSizeX = 32, FeatureMapSizeY = 32;
    unsigned GameTime = 0, LosType = 2;
    Position_Dword MouseMapPos = {};
    POINT CurtMousePostion;
    RECT GameSreen_Rect;
    void* CameraToUnit = nullptr;
    unsigned MouseOverUnit = 2, UNITINFOCount = 12;
    UnitDefStruct* UnitDef = nullptr;
    FeatureStruct* FeatureMap = nullptr;
    UnitStruct* BeginUnitsArray_p = nullptr;
    UnitStruct* EndOfUnitsArray_p = nullptr;
    PlayerStruct Players[10];
    unsigned CurrentCursora_Index = 0;
    GAFSequence* cursor_ary[4] = {};
    DesktopGUI desktopGUI;
};
struct CTAHook {
    TAdynmemStruct* TAdynmem=nullptr;
    const UnitDefStruct& GetBuildUnit()const{return TAdynmem->UnitDef[TAdynmem->BuildUnitID];}
    bool IsExtractorRowBuild()const;
};
struct MockMegaMap {
    bool active=false,inMap=true,pointValid=true;
    int PubCursorX=40,PubCursorY=40,calls=0;
    Position_Dword ground={};
    bool IsBliting()const{return active;}
    bool IsInMap()const{return inMap;}
    bool CursorGroundPoint(Position_Dword* point,int x,int y) {
        ++calls;assert(x==PubCursorX && y==PubCursorY);
        if(!pointValid)return false;
        *point=ground;return true;
    }
};
struct MockMinimap{MockMegaMap* Controler=nullptr;};
struct MockGUI{MockMinimap* myMinimap=nullptr;};
#if USEMEGAMAP
namespace selectbuttom { enum SELECTBUTTOM { down,select,up,none }; }
struct MegaMapControl {
    TAdynmemStruct* TAmainStruct_Ptr=nullptr;
    MockMegaMap* projection=nullptr;
    selectbuttom::SELECTBUTTOM SelectState=selectbuttom::down;
    bool OrderIssuedOnDown=false;
    int moves=0,lastX=0,lastY=0;
    unsigned hoveredUnit=0;
    void MouseMove(int x,int y) {
        ++moves;lastX=x;lastY=y;
        projection->PubCursorX=x;projection->PubCursorY=y;
        projection->ground.X=static_cast<unsigned short>(x*2);
        projection->ground.Y=static_cast<unsigned short>(y*2);projection->ground.Z=77;
        TAmainStruct_Ptr->MouseOverUnit=hoveredUnit;
    }
    bool UpgradeCommand(UINT,WPARAM,int,int);
};
#endif
static MockGUI* GUIExpander=nullptr;
static TAdynmemStruct* mockWorld;
static TAdynmemStruct** TAmainStruct_PtrPtr=&mockWorld;
struct ConstructionKickout {
    static bool CanEvacuate(const UnitStruct* unit,int playerIndex);
    static void ResetBuildSquareColor();
};
struct _MOUSEEVENT { unsigned x = 0, y = 0, fwKeys = 0, Msg = WM_LBUTTONUP; };
using MOUSEEVENT=_MOUSEEVENT;
struct SharedData { int TAProgress = TAInGame; bool PlayingDemo = false; } shared;
static SharedData* DataShare = &shared;
struct Config {
    bool active = true;
    int reads = 0;
    int GetIniBool(const char* key, int defaultValue) {
        assert(std::string(key) == "MexUpgrade" && defaultValue == TRUE);
        ++reads; return active;
    }
};
static Config config;
static Config* MyConfig = nullptr;
static unsigned queuedGestureLogs, cancelledGestureLogs;
static DWORD preparedCallerAddress=0x00498F9Du;
void* _AddressOfReturnAddress(){return &preparedCallerAddress;}
static unsigned nativeLeftClicks=0,nativeRightClicks=0;
static unsigned char nativeBuildColor=6;
static unsigned nativeBuildColorWrites=0;
void* GetCurrentProcess(){return nullptr;}
bool WriteProcessMemory(void*,void* address,const void* data,std::size_t size,void*) {
    assert(reinterpret_cast<std::uintptr_t>(address)==0x00469E7Fu && size==1);
    ++nativeBuildColorWrites;
    nativeBuildColor=*static_cast<const unsigned char*>(data);return true;
}
using PInlineX86StackBuffer=void*;
static bool HasSmallMap(const TAdynmemStruct*){return false;}
static void MockNativeLeftContext(void*,int*){++nativeLeftClicks;}

struct IDDrawSurface {
    static void OutptTxt(const char*) {}
    template<class... Args> static void OutptFmtTxt(const char* format, Args...) {
        if (std::strstr(format,"[MexUpgrade] queued ") == format) ++queuedGestureLogs;
        if (std::strstr(format,"[MexUpgrade] cancelled ") == format) ++cancelledGestureLogs;
    }
};
static bool controlDown, altDown;
static int cursorChanges, feedbackDrawCalls;
static unsigned mockTick, worldSerial;
static std::vector<UnitStruct*> unreclaimable, reclaimChecks;
static int MockFeedbackKeyDown(int key) { assert(key == 0xF9); return 0; }
static void MockDrawBuildSpotQueue(_OFFSCREEN* surface, const void*, UnitOrdersStruct* order, Position_Dword*, int) {
    assert(surface && surface->lpSurface && order && order->BuildUnitID);
    ++feedbackDrawCalls;
}
struct UpgradePair { const char* from; const char* to; };
struct Actions { unsigned reclaim, build; };
struct Feedback {
    const TAdynmemStruct* world; unsigned constructorSlot; short constructorType;
    unsigned action, start; int type; Position_Dword position;
} feedback = {};

// PRODUCTION_CONSTANTS_AND_TABLE

static std::vector<std::string> buildMenuPages;
static int buildMenuCalls;
bool HasBuildMenuEntry(const TAdynmemStruct&, const UnitDefStruct& constructor, const char* name) {
    ++buildMenuCalls;
    for (int page=0; page < constructor.GUINum && page < static_cast<int>(buildMenuPages.size()); ++page) {
        const auto& data = buildMenuPages[page];
        if (MexUpgradeMenu::ContainsBuildButton(data.data(),data.size(),name)) return true;
    }
    return false;
}
static bool checkingSite, gridAllowed, reclaimAllowed;
static int gridCalls, nativeSends, removedOrders, failSendAt;
static const char* originalYard;
static std::vector<char> probedYard;
static unsigned probedPacked, probedSlot;
static DWORD mockScratch[2]={};
static int nativePreparedProbes=0,nativePreparedCommands=0;
static unsigned nativePreparedPacked=0;
static const void* nativePreparedMessage=nullptr;
static bool nativeSightProbe=false;
static bool NativeGridAllows(const UnitDefStruct& preview,unsigned packed,unsigned slot,PlayerStruct* owner);
static int MockNativePreparedProbe(UnitDefStruct* definition,unsigned packed,int slot,PlayerStruct* owner) {
    ++nativePreparedProbes;nativePreparedPacked=packed;
    return nativeSightProbe ? NativeGridAllows(*definition,packed,slot,owner) : 37;
}
static void MockNativePreparedCommand(const void* message) {
    ++nativePreparedCommands;nativePreparedMessage=message;
}
static std::vector<unsigned> allowedGridSites, probedSites;
// PRODUCTION_SITE_PROBE
static int MockGridHeight() { return 77; }
// Native TestGridSpot checks occupied yard cells only when currently visible.
// The production planner never reads this mock sight field or duplicates this rule.
static bool NativeGridAllows(const UnitDefStruct& preview,unsigned packed,unsigned slot,PlayerStruct* owner) {
    assert(mockWorld);
    const int left=packed&0xffffu,top=packed>>16;
    if(left<1 || top<1 || left+preview.FootX>=mockWorld->FeatureMapSizeX
        || top+preview.FootY>=mockWorld->FeatureMapSizeY)return false;
    for(int row=0;row<preview.FootY;++row)for(int column=0;column<preview.FootX;++column) {
        const auto& cell=mockWorld->FeatureMap[(top+row)*mockWorld->FeatureMapSizeX+left+column];
        const unsigned mask=static_cast<unsigned char>(preview.YardMap[row*preview.FootX+column]);
        const bool own=cell.occupyingUnitNumber
            && cell.occupyingUnitNumber<=static_cast<unsigned>(mockWorld->EndOfUnitsArray_p-mockWorld->BeginUnitsArray_p)
            && mockWorld->BeginUnitsArray_p[cell.occupyingUnitNumber].Owner_PlayerPtr0==owner;
        const bool visible=!owner || !(mockWorld->LosType&2) || cell.visible || own;
        if((mask&1) && (cell.flags&2) && (!cell.occupyingUnitNumber || visible))return false;
        if((mask&6) && cell.occupyingUnitNumber && cell.occupyingUnitNumber!=slot && visible)return false;
    }
    return gridAllowed && (allowedGridSites.empty()
        || std::find(allowedGridSites.begin(), allowedGridSites.end(), packed) != allowedGridSites.end());
}
static int TestGridSpot(UnitDefStruct* preview, unsigned packed, unsigned slot, PlayerStruct* owner) {
    assert(checkingSite && preview->YardMap != originalYard);
    mockScratch[0]=77;mockScratch[1]=0xABCDE;
    ++gridCalls; probedPacked = packed; probedSlot = slot;
    probedSites.push_back(packed);
    probedYard.assign(preview->YardMap, preview->YardMap + preview->FootX * preview->FootY);
    return NativeGridAllows(*preview,packed,slot,owner);
}
static bool CanReclaim(UnitStruct*, UnitStruct* target) {
    reclaimChecks.push_back(target);
    return reclaimAllowed && std::find(unreclaimable.begin(),unreclaimable.end(),target) == unreclaimable.end();
}
static Actions UpgradeActions(const UnitStruct&) { return {11,12}; }
static std::vector<std::unique_ptr<UnitOrdersStruct>> allocatedOrders;
static void Append(unsigned action, int shift, UnitStruct* unit, UnitStruct* target,
    const Position_Dword* pos, int type, int) {
    ++nativeSends;
    if (failSendAt > 0 && nativeSends == failSendAt) return;
    if (!shift) unit->UnitOrders = nullptr;
    allocatedOrders.emplace_back(new UnitOrdersStruct);
    auto* order = allocatedOrders.back().get();
    order->COBHandler_index = action; order->AttackTargat = target; order->Unit_ptr = unit;
    order->BuildUnitID = type; order->Pos = *pos; order->StartTime = mockTick;
    auto** tail = &unit->UnitOrders;
    while (*tail) tail = &(*tail)->NextOrder;
    *tail = order;
}
static void Send(unsigned action, int shift, UnitStruct* unit, UnitStruct* target,
    const Position_Dword* pos, int type, int value) {
    // Native IssueOrCancelOrder toggles a Shift-matching order rather than
    // duplicating it. Clearance must use the append-only bridge instead.
    if (shift) {
        auto** current = &unit->UnitOrders;
        while (*current) {
            auto* order = *current;
            const bool match = order->COBHandler_index == action
                && ((target && order->AttackTargat == target)
                    || (!target && !order->AttackTargat && order->BuildUnitID == static_cast<unsigned>(type)
                        && order->Pos.X == pos->X && order->Pos.Y == pos->Y));
            if (match) { ++nativeSends; *current = order->NextOrder; ++removedOrders; return; }
            current = &order->NextOrder;
        }
    }
    Append(action,shift,unit,target,pos,type,value);
}
static void Remove(UnitStruct* unit, UnitOrdersStruct* victim) {
    auto** next = &unit->UnitOrders;
    while (*next && *next != victim) next = &(*next)->NextOrder;
    assert(*next == victim); *next = victim->NextOrder; ++removedOrders;
}
namespace MexUpgrade {
    void OnGameTeardown();
    bool Enabled();
    bool IsQueuedBuild(const TAdynmemStruct*, const UnitStruct*, const UnitOrdersStruct*);
    void DrawFeedback(TAdynmemStruct*, _OFFSCREEN*);
}

// PRODUCTION_FUNCTIONS

static void Name(UnitDefStruct& def, const char* name) {
    std::memset(def.UnitName, 0, sizeof(def.UnitName));
    std::strncpy(def.UnitName, name, sizeof(def.UnitName)-1);
    std::memset(def.Side,0,sizeof(def.Side));
    if (_strnicmp(name,"ARM",3)==0) std::memcpy(def.Side,"ARM",3);
    else if (_strnicmp(name,"COR",3)==0) std::memcpy(def.Side,"CORE",4);
}
static std::string BuildButton(const char* name) {
    return std::string("[GADGET8]{[COMMON]{id=1;assoc=0;name=") + name
        + ";xpos=0;ypos=128;width=64;height=64;attribs=32;colorf=15;colorb=0;"
          "texturenumber=0;fontnumber=0;active=1;commonattribs=4;}quickkey=113;}";
}
struct World {
    TAdynmemStruct ta;
    UnitDefStruct defs[12];
    UnitStruct units[8];
    PlayerInfoStruct info;
    short canbuild[3] = {3,4,0};
    std::vector<FeatureStruct> map = std::vector<FeatureStruct>(32*32);
    std::vector<char> yard;
    GAFSequence stockCursor = {}, otherCursor = {};
    World(int footX = 7, int footY = 7) : yard(footX * footY, 3) {
        MexUpgrade::SetHooksReady(true);
        gridAllowed = reclaimAllowed = true; checkingSite = false;
        ta.GameTime = mockTick = ++worldSerial * 100; unreclaimable.clear(); reclaimChecks.clear();
        gridCalls = nativeSends = removedOrders = failSendAt = 0; probedYard.clear(); allocatedOrders.clear();
        nativePreparedProbes=nativePreparedCommands=0;nativePreparedPacked=0;nativePreparedMessage=nullptr;
        nativeSightProbe=false;
        preparedCallerAddress=0x00498F9Du;nativeLeftClicks=nativeRightClicks=0;nativeBuildColor=6;
        mockScratch[0]=0x1234;mockScratch[1]=0x5678;
        rotationEnabled=false;rotationAllowed=true;rotationFacing=0;taggedRotations.clear();
        allowedGridSites.clear(); probedSites.clear();
        buildMenuCalls = 0; buildMenuPages = {"",BuildButton("ARMMAS") + BuildButton("ARMMOHO")};
        controlDown = altDown = false; cursorChanges = feedbackDrawCalls = 0; feedback = {};
        shared = SharedData{}; DataShare = &shared; GUIExpander=nullptr;
        ta.MouseMapPos.X=ta.MouseMapPos.Y=328;ta.MouseMapPos.Z=77;
        ta.CurtMousePostion.x=456;ta.CurtMousePostion.y=322;
        ta.GameSreen_Rect.left=128;ta.GameSreen_Rect.top=32;
        ta.GameSreen_Rect.right=640;ta.GameSreen_Rect.bottom=416;
        ta.UnitDef = defs; ta.FeatureMap = map.data(); mockWorld = &ta;
        ta.BeginUnitsArray_p = units; ta.EndOfUnitsArray_p = units+7; // Native range is inclusive.
        for(int player=0;player<10;++player) ta.Players[player].PlayerAryIndex=player;
        auto& owner = ta.Players[0]; owner.Units = units+1; owner.UnitsAry_End = units+7; owner.PlayerInfo = &info;
        Name(defs[1], "ARMACON"); defs[1].bmcode = 1; defs[1].UnitTypeMask_0 = builder | canmove; defs[1].lRawSpeed_maxvelocity = 10;
        defs[1].CANBUILD_ptr = canbuild; defs[1].canbuildCount = 2;
        Name(defs[2], "ARMMOHO"); defs[2].extractsmetal = .003f;
        Name(defs[3], "ARMMAS"); defs[3].extractsmetal = .009f; defs[3].UnitTypeMask_0 = kDefinitionEnabled;
        defs[3].FootX = footX; defs[3].FootY = footY; defs[3].YardMap = yard.data();
        Name(defs[4], "ARMMOHO"); defs[4].extractsmetal = .003f; defs[4].UnitTypeMask_0 = kDefinitionEnabled;
        for (int i : {1,2}) {
            units[i].UnitID = i; units[i].UnitInGameIndex = i; units[i].UnitType = &defs[i];
            units[i].Owner_PlayerPtr0 = &owner; units[i].UnitSelected = 0x10000000;
        }
        units[1].UnitSelected |= UnitSelected_State; units[1].IsUnit = 1;
        units[2].XPos = units[2].YPos = 328; units[2].XGridPos = units[2].YGridPos = 18;
        units[2].SizeFootX = units[2].SizeFootZ = 5;
        for (int y = 18; y < 23; ++y) for (int x = 18; x < 23; ++x) map[y*32+x].occupyingUnitNumber = 2;
        originalYard = yard.data();
        ta.cursor_ary[0] = &stockCursor; ta.desktopGUI.Cursor_3 = &stockCursor;
    }
    UnitStruct& old() { return units[2]; }
    UnitDefStruct& replacement() { return defs[3]; }
    PlayerStruct& owner() { return ta.Players[0]; }
    Upgrade candidate() {
        ta.PrepareOrder_Type=ordertype::BUILD;ta.BuildUnitID=3;
        Upgrade out={};Position_Dword position={};int left=0,top=0;
        assert(PreparedBuildCell(defs[3],ta.MouseMapPos,left,top,position));
        assert(FindPreparedUpgrade(ta,units[1],left,top,out));return out;
    }
};

void Aim(World& world, unsigned x, unsigned y, unsigned hover = 0) {
    world.ta.MouseMapPos.X=static_cast<unsigned short>(x);
    world.ta.MouseMapPos.Y=static_cast<unsigned short>(y);
    world.ta.MouseMapPos.Z=77;
    world.ta.MouseOverUnit=hover;
    world.ta.BuildSpotState=6; // Native main-viewport ground flags, not a unit-hover flag.
    world.ta.CurtMousePostion.x=world.ta.GameSreen_Rect.left+static_cast<int>(x);
    world.ta.CurtMousePostion.y=world.ta.GameSreen_Rect.top+static_cast<int>(y)-77/2;
}

static unsigned Packed(int left, int top) {
    return (static_cast<unsigned>(top) << 16) | static_cast<unsigned>(left);
}

// Complete build-button blocks copied from the installed Escalation GUIe pages.
// Includes vehicle, hover, submarine, ship and seaplane menus omitted by AI plans.
struct RealGuiCase { const char* constructor; const char* replacement; int page; const char* gui; };
static const RealGuiCase kRealMenus[] = {
    // TAESC.gp3/guie/armaca1.gui
    {"ARMACA","ARMMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/armack1.gui
    {"ARMACK","ARMMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/armacsub1.gui
    {"ARMACSUB","ARMUWMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/armacv1.gui
    {"ARMACV","ARMMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/coraca1.gui
    {"CORACA","CORMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/corack1.gui
    {"CORACK","CORMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/coracsub1.gui
    {"CORACSUB","CORUWMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // TAESC.gp3/guie/coracv1.gui
    {"CORACV","CORMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/armach1.gui
    {"ARMACH","ARMMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/armach3.gui
    {"ARMACH","ARMUWMOHO",3,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/armacsa1.gui
    {"ARMACSA","ARMUWMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/armacsa2.gui
    {"ARMACSA","ARMMOHO",2,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/corach1.gui
    {"CORACH","CORMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/corach3.gui
    {"CORACH","CORUWMOHO",3,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/coracsa1.gui
    {"CORACSA","CORUWMOHO",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T2ESC.ufo/guie/coracsa2.gui
    {"CORACSA","CORMOHO",2,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMOHO;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armeca1.gui
    {"ARMECA","ARMMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armech1.gui
    {"ARMECH","ARMMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armech2.gui
    {"ARMECH","ARMUWMAS",2,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armeck1.gui
    {"ARMECK","ARMMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armecs1.gui
    {"ARMECS","ARMUWMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armecsa1.gui
    {"ARMECSA","ARMMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armecsa2.gui
    {"ARMECSA","ARMUWMAS",2,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armecsub1.gui
    {"ARMECSUB","ARMUWMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/armecv1.gui
    {"ARMECV","ARMMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=ARMMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/coreca1.gui
    {"CORECA","CORMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corech1.gui
    {"CORECH","CORMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corech2.gui
    {"CORECH","CORUWMAS",2,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/coreck1.gui
    {"CORECK","CORMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corecs1.gui
    {"CORECS","CORUWMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corecsa1.gui
    {"CORECSA","CORMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corecsa2.gui
    {"CORECSA","CORUWMAS",2,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corecsub1.gui
    {"CORECSUB","CORUWMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORUWMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
    // T3ESC.ufo/guie/corecv1.gui
    {"CORECV","CORMAS",1,"[GADGET8]\r\n{\r\n\t[COMMON]\r\n\t{\r\n\t\tid=1;\r\n\t\tassoc=0;\r\n\t\tname=CORMAS;\r\n\t\txpos=0;\r\n\t\typos=128;\r\n\t\twidth=64;\r\n\t\theight=64;\r\n\t\tattribs=32;\r\n\t\tcolorf=15;\r\n\t\tcolorb=0;\r\n\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n\t\tcommonattribs=4;\r\n\t}\r\n\tquickkey=113;\r\n}"},
};

static void TestMenuParser() {
    const auto valid = BuildButton("ARMMOHO");
    assert(MexUpgradeMenu::ContainsBuildButton(valid.data(),valid.size(),"armmoho"));
    for (std::size_t length=0; length<valid.size(); ++length)
        assert(!MexUpgradeMenu::ContainsBuildButton(valid.data(),length,"ARMMOHO"));
    const char* good[] = {
        "[gAdGeT12] { [cOmMoN] { ID=\"1\"; name=\"armmoho\"; ACTIVE=+1; ATTRIBS=32; } }",
        "[GADGET8]{/* name=FAKE; */[COMMON]{id=1;name=ARMMOHO;active=1;attribs=96;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;attribs=32;active=-1;}[OTHER]{name=WRONG;}}",
        "// [GADGET8]{[COMMON]{name=WRONG;}}\n[GADGET8]{[COMMON]{id=1;name/* gap */=ARMMOHO;active=1;attribs=32;}}",
    };
    for (const char* data : good)
        assert(MexUpgradeMenu::ContainsBuildButton(data,std::strlen(data),"ARMMOHO"));
    const char* bad[] = {
        "// [GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}}",
        "/* [GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}} */",
        "[OTHER]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}}",
        "[OTHER]{[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}}}",
        "[GADGET8]{name=ARMMOHO;id=1;active=1;attribs=32;}",
        "[GADGET8]{[OTHER]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}}}",
        "[GADGET8]{[COMMON]{id=7;name=ARMMOHO;active=1;attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=0;attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;attribs=32;}}", // Native active defaults to zero.
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=0;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO2;active=1;attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=PRE_ARMMOHO;active=1;attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}",
        "[GADGET8]{[COMMON]{id=1;name=\"ARMMOHO;active=1;attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}} /* truncated",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}} [GADGET9]{",
        "[GADGET8]{[COMMON]{id=1;name=OTHER;caption=\"name=ARMMOHO; active=1;\";attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;id=7;attribs=32;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;attribs=2147483648;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;attribs=32x;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=3/*split*/2;}}",
        "[GADGET8]{[COMMON]{id=1;name=ARMMOHO;attribs=32;}[COMMON]{id=1;name=OTHER;attribs=32;}}",
        "[GADGET8suffix]{[COMMON]{id=1;name=ARMMOHO;active=1;attribs=32;}}",
    };
    for (const char* data : bad)
        assert(!MexUpgradeMenu::ContainsBuildButton(data,std::strlen(data),"ARMMOHO"));
    std::string deep;
    for (int i=0; i<40; ++i) deep += "[OTHER]{";
    deep += valid;
    for (int i=0; i<40; ++i) deep += "}";
    assert(!MexUpgradeMenu::ContainsBuildButton(deep.data(),deep.size(),"ARMMOHO"));
    const auto nul = std::string("\0",1) + valid;
    assert(!MexUpgradeMenu::ContainsBuildButton(nul.data(),nul.size(),"ARMMOHO"));
    assert(!MexUpgradeMenu::ContainsBuildButton(nullptr,10,"ARMMOHO"));
    assert(!MexUpgradeMenu::ContainsBuildButton(valid.data(),valid.size(),nullptr));
    assert(!MexUpgradeMenu::ContainsBuildButton(valid.data(),valid.size(),""));
    assert(!MexUpgradeMenu::ContainsBuildButton(valid.data(),1024*1024+1,"ARMMOHO"));
    // The length is authoritative: valid, non-NUL-terminated bytes are accepted.
    std::vector<char> bounded(valid.begin(),valid.end());
    assert(MexUpgradeMenu::ContainsBuildButton(bounded.data(),bounded.size(),"ARMMOHO"));
}

static const char* PreviousTier(const char* replacement) {
    for (const auto& pair : kUpgrades)
        if (_strnicmp(pair.to,replacement,32) == 0) return pair.from;
    assert(false); return "";
}

static void PutBuilding(World& world, int slot, int left, int top, int width = 1, int height = 1) {
    assert(slot >= 3 && slot < 8);
    auto& building = world.units[slot];
    building = UnitStruct{};
    building.UnitID = static_cast<short>(slot);
    building.UnitInGameIndex = static_cast<short>(slot);
    building.UnitType = &world.defs[8]; world.defs[8].bmcode = 0;
    Name(world.defs[8],"WINDMILL");
    building.Owner_PlayerPtr0 = &world.owner(); building.UnitSelected = 0x10000000;
    building.XGridPos = left; building.YGridPos = top;
    building.SizeFootX = width; building.SizeFootZ = height;
    building.XPos = static_cast<unsigned short>(left*16 + width*8);
    building.YPos = static_cast<unsigned short>(top*16 + height*8);
    for (int y=top; y<top+height; ++y) for (int x=left; x<left+width; ++x)
        { world.map[y*32+x].occupyingUnitNumber = static_cast<unsigned>(slot);
          world.map[y*32+x].flags |= 2; }
}

static void PutExtractor(World& world, int slot, int left, int top, int foot=5) {
    assert(slot>=3 && slot<8);
    auto& unit=world.units[slot];unit=UnitStruct{};
    unit.UnitID=2;unit.UnitInGameIndex=static_cast<short>(slot);unit.UnitType=&world.defs[2];
    unit.Owner_PlayerPtr0=&world.owner();unit.UnitSelected=0x10000000;
    unit.XGridPos=left;unit.YGridPos=top;unit.SizeFootX=unit.SizeFootZ=foot;
    unit.XPos=static_cast<unsigned short>(left*16+foot*8);
    unit.YPos=static_cast<unsigned short>(top*16+foot*8);
    for(int y=top;y<top+foot;++y)for(int x=left;x<left+foot;++x)
        world.map[y*32+x].occupyingUnitNumber=static_cast<unsigned>(slot);
}

static std::vector<UnitStruct*> DestructionTargets(const UnitStruct& constructor) {
    std::vector<UnitStruct*> result;
    for(auto* order=constructor.UnitOrders;order;order=order->NextOrder) {
        assert(result.size()<kMaxOrders);
        if(order->COBHandler_index==11)result.push_back(order->AttackTargat);
    }
    return result;
}

static void PutFriendlyMover(World& world,int slot=3) {
    PutBuilding(world,slot,17,17);
    auto& unit=world.units[slot];unit.UnitID=8;unit.IsUnit=1;
    Name(*unit.UnitType,"ARMCOM");
    unit.UnitType->bmcode=1;
    // Native low Mask_0 bits are standing-move-order, not FBI canmove.
    unit.UnitType->UnitTypeMask_0=0;unit.UnitType->UnitTypeMask_1=0x80;
    unit.UnitType->lRawSpeed_maxvelocity=10;
    world.map[17*32+17].flags=0; // Native ground movers stamp Cell.unit, not the yard reservation flag.
}

static void SelectPreparedExtractor(World& world,const char* oldName="ARMMEX",
    const char* requestedName="ARMMOHO",int requestedType=4) {
    Name(world.defs[2],oldName);world.defs[2].extractsmetal=std::strstr(oldName,"MOHO")?.003f:.001f;
    world.defs[requestedType]=world.defs[3];Name(world.defs[requestedType],requestedName);
    world.defs[requestedType].extractsmetal=std::strstr(requestedName,"MAS")?.009f:.003f;
    if(requestedType!=3 && std::strcmp(world.defs[3].UnitName,requestedName)==0)Name(world.defs[3],"OTHER");
    buildMenuPages={"",BuildButton(world.defs[3].UnitName)+BuildButton(requestedName)};
    world.ta.PrepareOrder_Type=ordertype::BUILD;world.ta.BuildUnitID=static_cast<short>(requestedType);
    world.ta.CircleSelect_Pos1TAx=world.ta.CircleSelect_Pos1TAy=328;
    world.ta.CircleSelect_Pos1TAz=77;
    // Explicit native placement must not need an auto-upgrade hover latch or
    // accidentally use the stale regular-map pointer while drawing on megamap.
    world.ta.MouseOverUnit=0;world.ta.BuildSpotState=0;
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=64;
}

static std::vector<UnitOrdersStruct*> PreparedOrders(World& world) {
    std::vector<UnitOrdersStruct*> result;
    for(auto* order=world.units[1].UnitOrders;order;order=order->NextOrder) {
        assert(result.size()<kMaxOrders);result.push_back(order);
    }
    return result;
}
bool PrepareCandidate(TAdynmemStruct& ta,Upgrade& upgrade,bool) {
    const auto& def=ta.UnitDef[upgrade.type];
    return PreparePreparedUpgrade(ta,upgrade,
        (static_cast<int>(upgrade.buildPos.X)-def.FootX*8)/16,
        (static_cast<int>(upgrade.buildPos.Y)-def.FootY*8)/16,false);
}

static void TestPreparedNativeBuildWrappersAndExactSelection() {
    for(int buildUnderOwnUnits:{0,1}) for(unsigned keys:{0u,MK_SHIFT}) {
        World world;SelectPreparedExtractor(world);
        rotationEnabled=true;rotationFacing=2;
        UnitOrdersStruct* manual=nullptr;
        if(keys) {
            Position_Dword position={};Append(99,0,&world.units[1],nullptr,&position,0,0);
            manual=world.units[1].UnitOrders;
        }
        const auto yard=world.yard;const auto map=world.map;
        const int sends=nativeSends;
        if(buildUnderOwnUnits==1) {
            // ConstructionKickout patches the native PUSH immediate to one;
            // this is the normal ESC call, rather than the retail zero flag.
            bool valid=false;
            assert(MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid) && valid);
            assert(mockScratch[0]==77 && mockScratch[1]==0xABCDE);
        }
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),buildUnderOwnUnits,&world.owner())==1);
        assert(nativePreparedProbes==0 && nativeSends==sends);
        assert(mockScratch[0]==77 && mockScratch[1]==0xABCDE);
        // TAHook supplies exactly three DWORDs. Reading MOUSEEVENT::Msg here
        // is a heap-buffer-overflow, even though it exists for ordinary input.
        std::unique_ptr<unsigned[]> message(new unsigned[3]{123,456,keys});
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        DispatchPreparedExtractorBuild(message.get());
        assert(nativePreparedCommands==0);
        assert(mockScratch[0]==77 && mockScratch[1]==0xABCDE && !checkingSite);
        const auto orders=PreparedOrders(world);assert(orders.size()==(keys?3u:2u));
        if(keys)assert(orders[0]==manual);
        assert(orders[orders.size()-2]->AttackTargat==&world.old());
        const auto* build=orders.back();
        assert(build->BuildUnitID==4 && build->Pos.X==328 && build->Pos.Y==328);
        assert(taggedRotations.size()==1 && taggedRotations[0].first==build && taggedRotations[0].second==2);
        assert(world.yard==yard);
        for(unsigned i=0;i<map.size();++i)
            assert(world.map[i].occupyingUnitNumber==map[i].occupyingUnitNumber && world.map[i].flags==map[i].flags);
    }
    const char* families[][2]={
        {"ARMMEX","ARMMOHO"},{"ARMMOHO","ARMMAS"},{"ARMMEX","ARMMAS"},
        {"CORMEX","CORMOHO"},{"CORMOHO","CORMAS"},{"CORMEX","CORMAS"},
        {"ARMUWMEX","ARMUWMOHO"},{"ARMUWMOHO","ARMUWMAS"},{"ARMUWMEX","ARMUWMAS"},
        {"CORUWMEX","CORUWMOHO"},{"CORUWMOHO","CORUWMAS"},{"CORUWMEX","CORUWMAS"},
        {"ARMMEX","CORMOHO"},{"ARMUWMEX","CORUWMOHO"}
    };
    static_assert(sizeof(families)/sizeof(families[0])==14,"All twelve family/tier paths plus cross-faction cases");
    for(const auto& family:families) {
        World world;SelectPreparedExtractor(world,family[0],family[1]);
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==1);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        const auto orders=PreparedOrders(world);assert(orders.size()==2);
        assert(orders.back()->BuildUnitID==4 && orders.back()->Pos.X==328 && orders.back()->Pos.Y==328);
    }
    // Reuse the captured ESC human GUI pages as well as the complete family
    // matrix. A real constructor's own menu authorizes the exact selected type.
    for(const auto& menu:kRealMenus) {
        World world;SelectPreparedExtractor(world,PreviousTier(menu.replacement),menu.replacement);
        Name(world.defs[1],menu.constructor);world.defs[1].GUINum=menu.page+1;
        buildMenuPages.assign(menu.page+1,"");buildMenuPages[menu.page]=menu.gui;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==1);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        const auto orders=PreparedOrders(world);assert(orders.size()==2 && orders.back()->BuildUnitID==4);
        buildMenuPages.clear();bool valid=true;
        assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid));
    }
    World world;SelectPreparedExtractor(world);
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==1);
    // A later placement uses its own fresh pointer, never a previous probe's site.
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=64;
    unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
    assert(nativePreparedCommands==1 && nativeSends==0);
}
static void TestFriendlyMobileUsesNativeEvacuationWithoutReclaim() {
    for(bool constructor:{false,true}) for(int nativeState=0;nativeState<3;++nativeState) {
        World world;
        UnitStruct* mover=nullptr;
        if(constructor) {
            mover=&world.units[1];
            world.map[17*32+17].occupyingUnitNumber=1;
        } else {PutFriendlyMover(world);mover=&world.units[3];}
        if(!constructor) mover->UnitType->UnitTypeMask_0=static_cast<unsigned>(nativeState==0?0:2);
        if(nativeState==1) {
            mover->UnitType->lRawSpeed_maxvelocity=0;
            mover->UnitType->UnitTypeMask_1=0;
        }
        if(nativeState==2 && !constructor) mover->Nanoframe=.5f; // Native kickout owns its existing incomplete-build safeguards.
        // Mobility/ownership come from native IsUnit. Static-building grid caches
        // and FBI move flags are not extra requirements of ordinary construction.
        mover->XGridPos=mover->YGridPos=-1;mover->SizeFootX=mover->SizeFootZ=0;
        assert(ConstructionKickout::CanEvacuate(mover,world.ta.LocalHumanPlayer_PlayerID));
        unreclaimable.push_back(mover);
        const auto yard=world.yard;const auto map=world.map;
        SelectPreparedExtractor(world,"ARMMOHO","ARMMAS",3);
        assert(ProbePreparedExtractorBuild(&world.defs[3],Packed(17,17),1,&world.owner())==int(bool(CONSTRUCTION_KICKOUT_ENABLE)));
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        assert(MexUpgrade::TryPreparedBuild(&world.ta,0));
        if(CONSTRUCTION_KICKOUT_ENABLE) {
            assert(probedYard[0]==1); // Preserve bit0x01; mask only the mobile occupancy bits0x06.
            const auto targets=DestructionTargets(world.units[1]);
            assert(targets.size()==1 && targets[0]==&world.old() && nativeSends==2);
            assert(std::find(reclaimChecks.begin(),reclaimChecks.end(),mover)==reclaimChecks.end());
        } else assert(nativeSends==0 && !world.units[1].UnitOrders);
        assert(world.yard==yard);
        for(unsigned i=0;i<map.size();++i)
            assert(world.map[i].occupyingUnitNumber==map[i].occupyingUnitNumber && world.map[i].flags==map[i].flags);
    }
    for(int reason=0;reason<9;++reason) {
        World world;PutFriendlyMover(world);
        if(reason==0)world.units[3].Owner_PlayerPtr0=&world.ta.Players[1];
        if(reason==1) {
            world.units[3].IsUnit=0;
            world.defs[8].UnitTypeMask_0=canmove; // Nonzero standing order cannot substitute for native mobility.
        }
        if(reason==2)world.units[3].UnitInGameIndex=4;
        if(reason==3)world.map[17*32+17].flags=2; // Unexplained yard reservation remains blocked.
        if(reason==4)world.units[3].UnitID=0;
        if(reason==5)world.units[3].UnitType=nullptr;
        if(reason==6)world.units[3].UnitSelected|=0x4000;
        if(reason==7)world.units[3].Owner_PlayerPtr0=nullptr;
        if(reason==8)world.owner().PlayerAryIndex=1;
        SelectPreparedExtractor(world,"ARMMOHO","ARMMAS",3);
        assert(ProbePreparedExtractorBuild(&world.defs[3],Packed(17,17),1,&world.owner())==0);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        assert(MexUpgrade::TryPreparedBuild(&world.ta,0));
        assert(nativeSends==0 && removedOrders==0);
    }
    assert(!ConstructionKickout::CanEvacuate(nullptr,0));
    World terrain;SelectPreparedExtractor(terrain,"ARMMOHO","ARMMAS",3);gridAllowed=false;
    assert(ProbePreparedExtractorBuild(&terrain.defs[3],Packed(17,17),1,&terrain.owner())==0 && !nativeSends);
}

static void TestPreparedDenseFootprintClearanceAndRejection() {
    {
        World world;SelectPreparedExtractor(world);
        PutExtractor(world,5,17,17,2);PutExtractor(world,3,23,22,1);
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==1);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        const auto targets=DestructionTargets(world.units[1]);
        assert(targets.size()==3);
        for(UnitStruct* expected:{&world.old(),&world.units[5],&world.units[3]})
            assert(std::find(targets.begin(),targets.end(),expected)!=targets.end());
        assert(PreparedOrders(world).back()->BuildUnitID==4);
    }
    for(int blocker=0;blocker<4;++blocker) {
        World world;SelectPreparedExtractor(world);PutExtractor(world,5,17,17,2);
        world.defs[5]=world.defs[2];world.units[5].UnitID=5;world.units[5].UnitType=&world.defs[5];
        if(blocker==0)world.units[5].Owner_PlayerPtr0=&world.ta.Players[1]; // Ally/enemy is never ours.
        if(blocker==1){Name(world.defs[5],"ARMMOHO");world.defs[5].extractsmetal=.003f;}
        if(blocker==2){Name(world.defs[5],"ARMMAS");world.defs[5].extractsmetal=.009f;}
        if(blocker==3)gridAllowed=false;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==0);
        assert(nativePreparedProbes==0);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        assert(nativePreparedCommands==0 && nativeSends==0 && removedOrders==0);
    }
}
static void TestPreparedPreviewColorAndRefusedFeedback() {
    // Private probes do not change a native UI operand; a real prepared
    // extractor preview resets it even after a yellow mobile-blocker preview.
    World color;nativeBuildColor=10;checkingSite=true;
    TestGridSpot_Start_Proc(nullptr);assert(nativeBuildColor==10);checkingSite=false;
    color.ta.PrepareOrder_Type=ordertype::BUILD;color.ta.BuildUnitID=3;
    assert(ProbePreparedExtractorBuild(&color.defs[3],Packed(17,17),1,&color.owner())==1);
    assert(nativeBuildColor==6);
    nativeBuildColor=10;nativeBuildColorWrites=0;
    TestGridSpot_Start_Proc(nullptr);assert(nativeBuildColor==6 && nativeBuildColorWrites==1);
    // Repeated TestGridSpot probes while already green must skip WriteProcessMemory.
    TestGridSpot_Start_Proc(nullptr);assert(nativeBuildColor==6 && nativeBuildColorWrites==1);
    for(int failure:{0,1,2,3,4}) {
        World world;world.ta.PrepareOrder_Type=ordertype::BUILD;world.ta.BuildUnitID=3;
        // Native preview was valid before the site/queue changed.
        assert(ProbePreparedExtractorBuild(&world.defs[3],Packed(17,17),1,&world.owner())==1);
        if(failure==1)gridAllowed=false;
        if(failure==2)reclaimAllowed=false;
        if(failure==3)failSendAt=2; // Native build insertion fails: reclaim rolls back.
        if(failure==4)gridAllowed=false,preparedCallerAddress=0x12345678u; // Unrelated caller is never redirected.
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        assert(!nativePreparedCommands);
        if(failure==0){assert(nativeSends==2 && preparedCallerAddress==0x00498F9Du);}
        else{
            assert(!world.units[1].UnitOrders);
            assert(preparedCallerAddress==(failure==4?0x12345678u:0x004990F6u));
            assert(world.ta.PrepareOrder_Type==ordertype::BUILD);
        }
    }
}
static void TestMenuPlacementOnlyAndEligibility() {
    for(int mode:{0,1})for(unsigned keys:{0u,MK_SHIFT,MK_CONTROL|MK_SHIFT})for(short health:{short(25),short(100)}) {
        World world;world.ta.InterfaceType=mode;world.old().Health=health;
        unsigned message[3]={0,0,keys};
        DispatchSmallMapCommand(nullptr,nullptr,reinterpret_cast<int*>(message));
        assert(nativeLeftClicks==1 && nativeSends==0 && removedOrders==0);
        bool valid=true;
        assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[3],Packed(17,17),1,&world.owner(),valid));
        assert(!MexUpgrade::TryPreparedBuild(&world.ta,keys));
        assert(!world.units[1].UnitOrders && gridCalls==0);
    }
    for(int reason=0;reason<13;++reason) {
        World world;SelectPreparedExtractor(world);
        if(reason==0)world.units[3]=world.units[1],world.units[3].UnitInGameIndex=3;
        if(reason==1)world.units[1].Nanoframe=.25f;
        if(reason==2)world.units[1].IsUnit=0;
        if(reason==3)world.defs[1].UnitTypeMask_0=0;
        if(reason==4)world.units[1].UnitInGameIndex=7;
        if(reason==5)world.info.PropertyMask=WATCH;
        if(reason==6)shared.PlayingDemo=true;
        if(reason==7)shared.TAProgress=0;
        if(reason==8)buildMenuPages.clear();
        if(reason==9)world.defs[4].UnitTypeMask_0=0;
        if(reason==10)world.ta.BuildUnitID=12;
        if(reason==11)world.ta.LocalHumanPlayer_PlayerID=10;
        if(reason==12)world.ta.PrepareOrder_Type=ordertype::STOP;
        bool valid=true;
        assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid));
        assert(!MexUpgrade::TryPreparedBuild(&world.ta,0));
        assert(!nativeSends && !removedOrders && !gridCalls);
    }
    World inclusive;SelectPreparedExtractor(inclusive);
    inclusive.units[7]=inclusive.units[1];inclusive.units[7].UnitInGameIndex=7;
    inclusive.units[1].UnitSelected&=~UnitSelected_State;
    inclusive.ta.MouseMapPos.X=inclusive.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&inclusive.ta,0));
    assert(inclusive.units[7].UnitOrders && inclusive.units[7].UnitOrders->NextOrder->BuildUnitID==4);
}

static void TestAllMenuTierFactionAndWaterPaths() {
    for(const auto& pair:kUpgrades)for(int mode:{0,1})for(unsigned keys:{0u,MK_SHIFT}) {
        World world;SelectPreparedExtractor(world,pair.from,pair.to);
        world.ta.InterfaceType=mode;world.old().Health=25;
        Name(world.defs[1],std::strncmp(pair.to,"COR",3)==0?"CORACV":"ARMACV");
        world.info.RaceSide=std::strncmp(pair.to,"COR",3)==0?0:1; // Gifted opposite-faction constructor.
        world.defs[1].canbuildCount=0;world.defs[1].CANBUILD_ptr=nullptr;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==1);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,keys};DispatchPreparedExtractorBuild(message);
        const auto orders=PreparedOrders(world);
        assert(orders.size()==2 && orders[0]->AttackTargat==&world.old());
        assert(orders[1]->BuildUnitID==4 && std::string(world.defs[4].UnitName)==pair.to);
    }
}

static void TestWholeFootprintBuildingRefusal() {
    const int positions[][2]={{17,17},{20,17},{23,17},{17,20},{23,20},{17,23},{20,23},{23,23}};
    for(const auto& p:positions)for(unsigned hit:{0u,2u,3u,7u})for(unsigned keys:{0u,MK_SHIFT})for(bool queued:{false,true}) {
        World world;SelectPreparedExtractor(world);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        if(queued)assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT));
        const auto existing=PreparedOrders(world);const int sends=nativeSends,removals=removedOrders;
        PutBuilding(world,3,p[0],p[1]);world.ta.MouseOverUnit=hit;
        const auto yard=world.yard;const auto map=world.map;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==0);
        bool applied=true;assert(MexUpgrade::TryPreparedBuild(&world.ta,keys,&applied) && !applied);
        assert(PreparedOrders(world)==existing && nativeSends==sends && removedOrders==removals);
        assert(world.yard==yard && !checkingSite);
        for(unsigned i=0;i<map.size();++i)
            assert(world.map[i].occupyingUnitNumber==map[i].occupyingUnitNumber && world.map[i].flags==map[i].flags);
        assert(world.ta.BuildUnitID==4 && world.ta.PrepareOrder_Type==ordertype::BUILD);
    }
    // A physical mouse hit elsewhere cannot block a synthetic row/grid cell.
    World off;SelectPreparedExtractor(off);PutBuilding(off,3,3,3);off.ta.MouseOverUnit=3;
    assert(ProbePreparedExtractorBuild(&off.defs[4],Packed(17,17),1,&off.owner())==1);
    off.ta.MouseMapPos.X=off.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&off.ta,0));
    const auto targets=DestructionTargets(off.units[1]);assert(targets.size()==1 && targets[0]==&off.old());
    for(int reason=0;reason<6;++reason) {
        World world;SelectPreparedExtractor(world);PutExtractor(world,5,17,17,1);
        world.defs[5]=world.defs[2];world.units[5].UnitID=5;world.units[5].UnitType=&world.defs[5];
        if(reason==0)world.units[5].Owner_PlayerPtr0=&world.ta.Players[1];
        if(reason==1){Name(world.defs[5],"ARMMOHO");world.defs[5].extractsmetal=.003f;}
        if(reason==2){Name(world.defs[5],"ARMMAS");world.defs[5].extractsmetal=.009f;}
        if(reason==3)world.units[5].Nanoframe=.5f;
        if(reason==4)Name(world.defs[5],"UNSUPPORTED_MEX");
        if(reason==5)world.units[5].UnitInGameIndex=6;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==0);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        bool applied=true;assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT,&applied) && !applied);
        assert(!nativeSends && !removedOrders);
    }
}

static void TestExactOffsetAndMultipleExtractors() {
    // Center is blocked by a windmill. The player chooses an offset that
    // overlaps both old extractors while leaving that windmill outside.
    World world;SelectPreparedExtractor(world);PutBuilding(world,3,17,17);PutExtractor(world,5,23,18,2);
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==0);
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(18,17),1,&world.owner())==1);
    world.ta.MouseOverUnit=3;world.ta.MouseMapPos.X=344;world.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&world.ta,0));
    const auto targets=DestructionTargets(world.units[1]);assert(targets.size()==2);
    assert(std::find(targets.begin(),targets.end(),&world.old())!=targets.end());
    assert(std::find(targets.begin(),targets.end(),&world.units[5])!=targets.end());
    const auto orders=PreparedOrders(world);assert(orders.back()->Pos.X==344 && orders.back()->Pos.Y==328);
    // Adjacent old extractors outside the chosen footprint are untouched.
    World adjacent;SelectPreparedExtractor(adjacent);PutExtractor(adjacent,5,24,18,2);
    adjacent.ta.MouseMapPos.X=adjacent.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&adjacent.ta,0));
    const auto alone=DestructionTargets(adjacent.units[1]);assert(alone.size()==1 && alone[0]==&adjacent.old());
    World invalid;SelectPreparedExtractor(invalid);Position_Dword position={};int left=0,top=0;
    invalid.ta.MouseMapPos.X=invalid.ta.MouseMapPos.Y=0;
    assert(PreparedBuildCell(invalid.defs[4],invalid.ta.MouseMapPos,left,top,position));
    assert(left==-3 && top==-3);
    assert(ProbePreparedExtractorBuild(&invalid.defs[4],Packed(-3,-3),1,&invalid.owner())==0);
    assert(!nativeSends);
}

static void TestPreparedFreeGroundAndIneligibleNativeFallback() {
    for(int reason=0;reason<4;++reason) {
        World world;SelectPreparedExtractor(world);
        if(reason==0)for(auto& tile:world.map)tile.occupyingUnitNumber=0;
        if(reason==1)Name(world.defs[4],"WINDMILL");
        if(reason==2)buildMenuPages.clear();
        if(reason==3)world.ta.PrepareOrder_Type=ordertype::STOP;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==37);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        assert(nativePreparedCommands==1 && nativeSends==0);
    }
    World world;SelectPreparedExtractor(world);checkingSite=true;
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==37);
    checkingSite=false;
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),7,&world.owner())==37);
    assert(ProbePreparedExtractorBuild(&world.defs[3],Packed(17,17),0,&world.owner())==37);
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.ta.Players[1])==37);
    assert(gridCalls==0 && nativeSends==0);
    const int before=nativePreparedCommands;DispatchPreparedExtractorBuild(nullptr);
    assert(nativePreparedCommands==before);
}

static void TestForeignOccupancyUsesNativeSight() {
    // With no owned extractor under the footprint, every foreign occupant is
    // exactly the native probe/click path, including a plain T1 build item.
    for(const char* selected:{"ARMMEX","ARMMOHO","ARMMAS"})
        for(int foreignOwner:{1,2})for(bool present:{false,true})for(bool visible:{false,true}) {
        World world;SelectPreparedExtractor(world,"ARMMEX",selected);
        world.old().UnitID=0;world.old().UnitSelected=0;
        for(auto& tile:world.map)tile=FeatureStruct{};
        nativeSightProbe=true;
        if(present){PutBuilding(world,3,17,17);world.units[3].Owner_PlayerPtr0=&world.ta.Players[foreignOwner];}
        world.map[17*32+17].visible=visible;
        const auto map=world.map;const auto yard=world.yard;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())
            ==(present&&visible?0:1));
        assert(nativePreparedProbes==1 && gridCalls==0);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        for(unsigned keys:{0u,MK_SHIFT}) {
            bool applied=true;assert(!MexUpgrade::TryPreparedBuild(&world.ta,keys,&applied) && !applied);
            unsigned message[3]={0,0,keys};DispatchPreparedExtractorBuild(message);
        }
        assert(nativePreparedCommands==2 && !nativeSends && !removedOrders && !world.units[1].UnitOrders);
        assert(world.yard==yard && std::memcmp(map.data(),world.map.data(),map.size()*sizeof(map[0]))==0);
    }
    // An eligible owned mex may be reclaimed, but non-owned yard bits remain
    // unchanged for the private native probe. Fog/LOS is interpreted there.
    for(int foreignOwner:{1,2})for(unsigned los:{0u,2u})for(bool visible:{false,true})
        for(unsigned keys:{0u,MK_SHIFT})for(bool hasDefinition:{false,true}) {
        World world;SelectPreparedExtractor(world);world.ta.LosType=los;
        PutBuilding(world,3,17,17);auto& other=world.units[3];
        other.Owner_PlayerPtr0=&world.ta.Players[foreignOwner];
        if(!hasDefinition)other.UnitType=nullptr;
        world.map[17*32+17].visible=visible;
        const bool allowed=(los&2) && !visible;
        const auto map=world.map;const auto yard=world.yard;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==(allowed?1:0));
        assert(gridCalls==1 && nativePreparedProbes==0 && probedYard[0]==world.yard[0]);
        assert(std::find(reclaimChecks.begin(),reclaimChecks.end(),&other)==reclaimChecks.end());
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        bool applied=false;assert(MexUpgrade::TryPreparedBuild(&world.ta,keys,&applied) && applied==allowed);
        const auto targets=DestructionTargets(world.units[1]);
        if(allowed){assert(targets.size()==1 && targets[0]==&world.old());
            assert(PreparedOrders(world).back()->BuildUnitID==4);}
        else assert(targets.empty() && nativeSends==0 && !world.units[1].UnitOrders);
        assert(std::find(reclaimChecks.begin(),reclaimChecks.end(),&other)==reclaimChecks.end());
        assert(world.yard==yard && std::memcmp(map.data(),world.map.data(),map.size()*sizeof(map[0]))==0);
    }
    // Own buildings are known even if the mock sight byte is clear. They retain
    // immediate refusal and cannot be converted into a reclaim prerequisite.
    World own;SelectPreparedExtractor(own);PutBuilding(own,3,17,17);
    own.map[17*32+17].visible=false;
    assert(ProbePreparedExtractorBuild(&own.defs[4],Packed(17,17),1,&own.owner())==0 && gridCalls==0);
    own.ta.MouseMapPos.X=own.ta.MouseMapPos.Y=328;
    bool applied=true;assert(MexUpgrade::TryPreparedBuild(&own.ta,MK_SHIFT,&applied) && !applied);
    assert(nativeSends==0 && !own.units[1].UnitOrders);
    // Unknown/out-of-range occupants must not be dereferenced by the planner.
    // Their original yard bits and native visibility decision are preserved.
    World unknown;SelectPreparedExtractor(unknown);
    unknown.map[17*32+17].occupyingUnitNumber=10000;
    unknown.map[17*32+17].visible=false;
    assert(ProbePreparedExtractorBuild(&unknown.defs[4],Packed(17,17),1,&unknown.owner())==1);
    assert(probedYard[0]==unknown.yard[0]);
    unknown.ta.MouseMapPos.X=unknown.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&unknown.ta,0));
    const auto targets=DestructionTargets(unknown.units[1]);assert(targets.size()==1 && targets[0]==&unknown.old());
}

static void TestRequiredHookReadiness() {
    World world;SelectPreparedExtractor(world);CTAHook row;row.TAdynmem=&world.ta;
    MexUpgrade::SetHooksReady(false);
    assert(MexUpgrade::Configured() && !MexUpgrade::Enabled() && !row.IsExtractorRowBuild());
    bool valid=true;
    assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid) && !valid);
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    assert(!MexUpgrade::TryPreparedBuild(&world.ta,0) && nativeSends==0 && removedOrders==0);
    MexUpgrade::SetHooksReady(true);assert(row.IsExtractorRowBuild());
    assert(MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid) && valid);
    assert(MexUpgrade::TryPreparedBuild(&world.ta,0) && nativeSends==2);
    assert(PreparedOrders(world).back()->BuildUnitID==4 && config.reads==1);
}

static void TestShiftCancellationUsesCurrentNativeSight() {
    for(bool oldGone:{false,true})for(bool visible:{false,true}) {
        World world;SelectPreparedExtractor(world);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        bool applied=false;assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT,&applied) && applied);
        if(oldGone) {
            Remove(&world.units[1],world.units[1].UnitOrders);
            world.old().UnitID=0;world.old().UnitSelected=0;
            for(auto& cell:world.map)if(cell.occupyingUnitNumber==2)cell.occupyingUnitNumber=0;
        }
        PutBuilding(world,3,17,17);world.units[3].Owner_PlayerPtr0=&world.ta.Players[1];
        world.map[17*32+17].visible=visible;nativeSightProbe=true;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==(visible?0:1));
        const auto existing=PreparedOrders(world);const auto map=world.map;
        const int sends=nativeSends,removals=removedOrders;
        // Removing an existing group never needs a new build-limit slot.
        world.defs[4].buildLimit=0;
        applied=false;assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT,&applied));
        if(visible) {
            assert(!applied && PreparedOrders(world)==existing && removedOrders==removals);
            unsigned message[3]={0,0,MK_SHIFT};DispatchPreparedExtractorBuild(message);
            assert(preparedCallerAddress==0x004990F6u && PreparedOrders(world)==existing);
        } else assert(applied && !world.units[1].UnitOrders && upgradeBatches.empty());
        assert(nativeSends==sends && !nativePreparedCommands);
        assert(std::memcmp(map.data(),world.map.data(),map.size()*sizeof(map[0]))==0);
    }
    // A restored two-order pair has no local batch metadata, but it must obey
    // exactly the same visible/fogged foreign-occupancy rule before toggling.
    for(bool visible:{false,true}) {
        World world;SelectPreparedExtractor(world);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT));
        upgradeBatches.clear();
        PutBuilding(world,3,17,17);world.units[3].Owner_PlayerPtr0=&world.ta.Players[2];
        world.map[17*32+17].visible=visible;
        const auto existing=PreparedOrders(world);const int sends=nativeSends,removals=removedOrders;
        world.defs[4].buildLimit=0;
        bool applied=false;assert(MexUpgrade::TryPreparedBuild(&world.ta,MK_SHIFT,&applied));
        if(visible)assert(!applied && PreparedOrders(world)==existing && removedOrders==removals);
        else assert(applied && !world.units[1].UnitOrders);
        assert(nativeSends==sends && !nativePreparedCommands);
    }
    // After the mex is gone, a friendly mover must retain normal move-aside
    // treatment rather than turning the cancellation's private probe red.
    World mobile;SelectPreparedExtractor(mobile);
    mobile.ta.MouseMapPos.X=mobile.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&mobile.ta,MK_SHIFT));
    Remove(&mobile.units[1],mobile.units[1].UnitOrders);
    mobile.old().UnitID=0;mobile.old().UnitSelected=0;
    for(auto& cell:mobile.map)if(cell.occupyingUnitNumber==2)cell.occupyingUnitNumber=0;
    PutFriendlyMover(mobile);
    const int sends=nativeSends;bool applied=false;
    assert(MexUpgrade::TryPreparedBuild(&mobile.ta,MK_SHIFT,&applied) && applied);
    assert(!mobile.units[1].UnitOrders && nativeSends==sends && upgradeBatches.empty());
}

int main(int argc, char** argv) {
    assert(argc==2);config.active=std::string(argv[1])=="1";
    assert(!MexUpgrade::Configured() && !MexUpgrade::Enabled());MyConfig=&config;
    const bool enabled=config.active;
    assert(MexUpgrade::Configured()==enabled && !MexUpgrade::Enabled() && config.reads==1);
    MexUpgrade::SetHooksReady(true);assert(MexUpgrade::Enabled()==enabled);
    TestMenuParser();
    if(enabled) {
        TestMenuPlacementOnlyAndEligibility();
        TestPreparedNativeBuildWrappersAndExactSelection();
        TestAllMenuTierFactionAndWaterPaths();
        TestWholeFootprintBuildingRefusal();
        TestExactOffsetAndMultipleExtractors();
        TestPreparedFreeGroundAndIneligibleNativeFallback();
        TestForeignOccupancyUsesNativeSight();
        TestPreparedDenseFootprintClearanceAndRejection();
        TestRequiredHookReadiness();
        TestShiftCancellationUsesCurrentNativeSight();
        TestFriendlyMobileUsesNativeEvacuationWithoutReclaim();
        TestPreparedPreviewColorAndRefusedFeedback();
    } else {
        World world;world.ta.PrepareOrder_Type=ordertype::BUILD;world.ta.BuildUnitID=3;
        bool valid=true;
        assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[3],0,0,&world.owner(),valid) && !valid);
        assert(!MexUpgrade::TryPreparedBuild(&world.ta,0) && nativeSends==0 && gridCalls==0);
    }
    std::cout<<"Menu-only extractor regression tests passed (enabled="<<enabled<<")\n";
}
'''

DISABLED_HARNESS = r'''
#include <cassert>
#include <iostream>
#include "MexUpgrade.h"
#if MEX_UPGRADE_ENABLE
#error "The disabled harness requires extractor upgrades to be excluded"
#endif
// This compiles the full production translation unit with its platform includes
// removed. No TA/config/native mocks are provided: an off build must need none.
// PRODUCTION_SOURCE
int main(int argc, char** argv) {
    assert(argc == 2); (void)argv;
    int sentinel = 0x1234;
    auto* ta = reinterpret_cast<TAdynmemStruct*>(&sentinel);
    auto* surface = reinterpret_cast<_OFFSCREEN*>(&sentinel);
    auto* unit = reinterpret_cast<UnitStruct*>(&sentinel);
    auto* order = reinterpret_cast<UnitOrdersStruct*>(&sentinel);
    MexUpgrade::SetHooksReady(true);
    assert(!MexUpgrade::Configured() && !MexUpgrade::Enabled() && !MexUpgrade::CheckingSite());
    bool valid=true;
    assert(!MexUpgrade::ProbePreparedBuild(ta,nullptr,0,0,nullptr,valid) && !valid);
    assert(!MexUpgrade::TryPreparedBuild(ta,0));
    assert(!MexUpgrade::IsQueuedBuild(ta, unit, order));
    MexUpgrade::DrawFeedback(ta, surface);
    MexUpgrade::OnGameTeardown();
    assert(!MexUpgrade::IsQueuedBuild(nullptr, nullptr, nullptr));
    MexUpgrade::DrawFeedback(nullptr, nullptr);
    assert(sentinel == 0x1234);
    std::cout << "Extractor upgrade compiled-out API tests passed\n";
}
'''

def strip_includes(source):
    return re.sub(r'^\s*#include[^\n]*$', "", source.lstrip("\ufeff"), flags=re.M)


def test_hook_guards():
    """Preprocess the actual hooks to ensure off means native input/cursors."""
    for enabled in (0, 1):
        compiler = shlex.split(os.environ.get("CXX", "g++"))
        flags = ["-E", "-P", "-x", "c++", "-DMEX_UPGRADE_ENABLE=" + str(enabled), "-"]
        result = subprocess.run(compiler + flags, input=strip_includes((DDRAW / "TABugFix.cpp").read_text()),
            text=True, capture_output=True, check=True).stdout
        for symbol in ("MexUpgrade::Configured", "MexUpgrade::SetHooksReady", "ProbePreparedExtractorBuild",
            "DispatchPreparedExtractorBuild", "MexPreparedPreview", "MexPreparedCommand"):
            assert (symbol in result) == bool(enabled), (symbol, enabled)
        assert "DispatchUpgradeCursor" not in result and "MexUpgradeCursor" not in result
        assert "DispatchSmallMapCommand" in result and "0x00498F70u" in result
        kickout = subprocess.run(compiler + flags,
            input=strip_includes((DDRAW / "ConstructionKickout.cpp").read_text()),
            text=True, capture_output=True, check=True).stdout
        assert ("MexUpgrade::CheckingSite" in kickout) == bool(enabled)
        assert ("[MexUpgrade] hooks prepared=%d" in result)==bool(enabled)
    hooks=(DDRAW / "TABugFix.cpp").read_text()
    assert hooks.index("MexUpgrade::SetHooksReady(false);")<hooks.index("if (MexUpgrade::Configured())")
    assert "const bool ready = prepared;" in hooks
    assert "MexUpgrade::SetHooksReady(ready);" in hooks
    assert "0x004198C6u" in hooks and "0x00498F98u" in hooks
    atomic=hooks[hooks.index("const size_t firstPreparedHook = m_hooks.size();"):]
    atomic=atomic[:atomic.index("IDDrawSurface::OutptFmtTxt")]
    assert atomic.index("MexPreparedPreview.expected")<atomic.index("installCall(MexPreparedPreview)")
    assert atomic.index("MexPreparedCommand.expected")<atomic.index("installCall(MexPreparedPreview)")
    assert "installCall(MexPreparedPreview) && installCall(MexPreparedCommand)" in atomic
    assert atomic.index("MexPreparedSuccessBytes")<atomic.index("installCall(MexPreparedPreview)")
    assert atomic.index("MexPreparedExitBytes")<atomic.index("installCall(MexPreparedPreview)")
    assert "if (!prepared)" in atomic and "m_hooks.resize(firstPreparedHook)" in atomic
    for name in ("MexUpgrade.cpp","TABugFix.cpp","MegamapControl.cpp","MegamapTAStuff.cpp","buildghost.cpp"):
        text=(DDRAW/name).read_text()
        for removed in ("MexUpgrade::TryCommand","DispatchRightCommand","MexUpgradeRightClick",
            "MexUpgrade::GetPreview","RenderMexUpgradePreview","UpgradeCommand("):
            assert removed not in text,(name,removed)
    print("Extractor prepared-hook guards and native ordinary clicks passed")

def build_harness(source):
    constants = "\n".join(re.findall(r'^\s*constexpr (?:unsigned|int) k(?:DefinitionEnabled|MaxOrders|MaxUpgradeFootprint|FeedbackTicks)\s*=.*?;', source, re.M))
    readiness=re.findall(r'^\s*static bool hooksReady = false;',source,re.M)
    assert len(readiness)==1
    constants += "\n"+readiness[0]
    table = extract(source, "constexpr UpgradePair kUpgrades[]") + ";"
    table += "\n\n" + extract(source,"struct Upgrade") + ";"
    signatures = (
        "bool LiveOwned(", "UnitStruct* SingleSelectedUnit(", "const char* ReplacementName(",
        "bool IsUpgradeReplacement(", "bool UnderBuildLimit(", "bool ReplacementIntersectsTarget(",
        "UnitStruct* ClearanceExtractor(", "bool EvacuatesForBuild(", "bool CheckReplacementTile(",
        "UnitStruct* OwnedExtractor(", "bool IsBuildAt(", "bool IsReplacementBuild(",
        "bool CancelUpgrade(", "void TagPreparedRotation(", "void SortReclaimsFromEdges(", "bool QueueUpgrade(",
        "bool MexUpgrade::Configured()", "bool MexUpgrade::Enabled()", "void MexUpgrade::SetHooksReady(",
        "bool MexUpgrade::CheckingSite()", "bool MexUpgrade::IsQueuedBuild(",
        "bool MexUpgrade::ProbePreparedBuild(", "bool MexUpgrade::TryPreparedBuild(",
        "void MexUpgrade::DrawFeedback(", "void MexUpgrade::OnGameTeardown(",
    )
    batch_helpers = source.split("// MEX_UPGRADE_BATCH_STATE_BEGIN", 1)[1].split(
        "// MEX_UPGRADE_BATCH_STATE_END", 1)[0]
    prepared_helpers = source.split("// MEX_UPGRADE_PREPARED_STATE_BEGIN", 1)[1].split(
        "// MEX_UPGRADE_PREPARED_STATE_END", 1)[0]
    methods = "\n\n".join((prepared_helpers + "\n\n" + batch_helpers + "\n\n"
        if signature == "bool CancelUpgrade(" else "") + extract(source,signature) for signature in signatures)
    bridge = "reinterpret_cast<int (__cdecl*)()>(0x0047C780u)"
    if methods.count(bridge) != 1:
        raise RuntimeError("Expected one native grid-height bridge to mock")
    methods = methods.replace(bridge, "MockGridHeight")
    for bridge, mock in (
        ("reinterpret_cast<int (__stdcall*)(int)>(0x004C1B80u)", "MockFeedbackKeyDown"),
        ("reinterpret_cast<DrawBuildSpotQueue>(0x00438C00u)", "static_cast<DrawBuildSpotQueue>(MockDrawBuildSpotQueue)"),
    ):
        if methods.count(bridge) != 1:
            raise RuntimeError("Expected one native feedback bridge to mock: " + bridge)
        methods = methods.replace(bridge, mock)
    kickout = (DDRAW / "ConstructionKickout.cpp").read_text()
    evacuation = extract(kickout, "bool ConstructionKickout::CanEvacuate(")
    native_eligibility = extract(kickout, "bool ConstructionKickout::IsUnitControlledByPlayerOrCheats(")
    assert "CanEvacuate(" in native_eligibility and "LocalHumanPlayer_PlayerID" in native_eligibility
    color = extract(kickout, "void ConstructionKickout::ResetBuildSquareColor()")
    color_bridge = "reinterpret_cast<const volatile char*>(0x469e7f)"
    assert color.count(color_bridge) == 1
    color = color.replace(color_bridge, "reinterpret_cast<const volatile char*>(&nativeBuildColor)")
    color += "\n" + extract(kickout, "int __stdcall TestGridSpot_Start_Proc(")
    methods = color + "\n\n" + evacuation + "\n\n" + methods
    site_probe = extract(source,"struct SiteProbe") + ";"
    scratch_bridge = "reinterpret_cast<DWORD*>(0x0051E684u)"
    assert site_probe.count(scratch_bridge)==1
    site_probe=site_probe.replace(scratch_bridge,"mockScratch")
    harness = HARNESS.replace("// PRODUCTION_SITE_PROBE",site_probe).replace(
        "// PRODUCTION_CONSTANTS_AND_TABLE", constants + "\n" + table).replace(
        "// PRODUCTION_FUNCTIONS", methods)
    hooks=(DDRAW / "TABugFix.cpp").read_text()
    wrappers=extract(hooks,"int __stdcall ProbePreparedExtractorBuild(") + "\n" + extract(
        hooks,"void __stdcall DispatchPreparedExtractorBuild(")
    wrappers += "\n"+extract(hooks,"void __fastcall DispatchSmallMapCommand(")
    bridge="reinterpret_cast<void (__thiscall*)(void*, int*)>(0x00498F70u)"
    assert wrappers.count(bridge)==1
    wrappers=wrappers.replace(bridge,"MockNativeLeftContext")
    row=extract((DDRAW/"tahook.cpp").read_text(),"bool CTAHook::IsExtractorRowBuild() const")
    wrappers += "\n"+row
    for bridge,mock in ((
        "reinterpret_cast<int (__stdcall*)(UnitDefStruct*, unsigned, int, PlayerStruct*)>(\n            0x0047D2E0u)",
        "MockNativePreparedProbe"),(
        "reinterpret_cast<void (__stdcall*)(const void*)>(0x00419670u)","MockNativePreparedCommand")):
        assert wrappers.count(bridge)==1,bridge
        wrappers=wrappers.replace(bridge,mock)
    harness = harness.replace("// PRODUCTION_FUNCTIONS", "")
    harness = harness.replace("static void Name(UnitDefStruct& def", wrappers + "\n\nstatic void Name(UnitDefStruct& def", 1)
    return harness


def main():
    source = (DDRAW / "MexUpgrade.cpp").read_text()
    harness = build_harness(source)
    with tempfile.TemporaryDirectory(prefix="mex-upgrade-test-") as temp:
        cpp = Path(temp) / "mex_upgrade_test.cpp"
        cpp.write_text(harness)
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = env.get("ASAN_OPTIONS", "") + ":detect_leaks=0"
        disabled = Path(temp) / "mex_upgrade_disabled.cpp"
        disabled.write_text(DISABLED_HARNESS.replace("// PRODUCTION_SOURCE", strip_includes(source)))
        for mod in ("ESCALATION", "PROTA", "OTA"):
            for override in (None, 0, 1):
                compiled = mod == "ESCALATION" if override is None else bool(override)
                binary = Path(temp) / ("mex_upgrade_" + mod.lower() + str(override))
                # These extracted-method harnesses omit config.h deliberately;
                # provide explicit gates instead of inferring profile defaults.
                flags = ["-DMEX_UPGRADE_ENABLE=" + str(int(compiled))]
                subprocess.run(shlex.split(os.environ.get("CXX", "g++")) + [
                    "-std=c++11", "-Wall", "-Wextra", "-Werror", "-g",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-I", str(DDRAW), "-DTDRAW_CONFIG_" + mod, "-DCONSTRUCTION_KICKOUT_ENABLE=1",
                ] + flags + [str(cpp if compiled else disabled), "-o", str(binary)], check=True)
                for configured in ("1", "0"):
                    subprocess.run([str(binary), configured], check=True, env=env)
        test_hook_guards()


if __name__ == "__main__":
    main()
