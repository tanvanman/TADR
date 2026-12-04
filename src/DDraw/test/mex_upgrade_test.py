#!/usr/bin/env python3
"""Compile real extractor-upgrade helpers with native TA calls mocked.

Mapping, builder eligibility, latched hover placement, exact footprint validation,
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
struct FeatureStruct { unsigned occupyingUnitNumber = 0, flags = 0; };
struct TAdynmemStruct {
    int PrepareOrder_Type = ordertype::STOP, BuildSpotState = 6, InterfaceType = 0;
    short BuildUnitID = 0;
    unsigned CircleSelect_Pos1TAx = 0, CircleSelect_Pos1TAy = 0, CircleSelect_Pos1TAz = 0;
    int LocalHumanPlayer_PlayerID = 0, FeatureMapSizeX = 32, FeatureMapSizeY = 32;
    unsigned GameTime = 0;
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
void* GetCurrentProcess(){return nullptr;}
bool WriteProcessMemory(void*,void* address,const void* data,std::size_t size,void*) {
    assert(reinterpret_cast<std::uintptr_t>(address)==0x00469E7Fu && size==1);
    nativeBuildColor=*static_cast<const unsigned char*>(data);return true;
}
using PInlineX86StackBuffer=void*;
static bool HasSmallMap(const TAdynmemStruct*){return false;}
static void MockNativeLeftContext(void*,int*){++nativeLeftClicks;}
static void MockNativeRightContext(void*,MOUSEEVENT*){++nativeRightClicks;}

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
static short GetAsyncKeyState(unsigned key) {
    return ((key == VK_CONTROL && controlDown) || (key == VK_MENU && altDown)) ? -32768 : 0;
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
static int MockNativePreparedProbe(UnitDefStruct*,unsigned packed,int,PlayerStruct*) {
    ++nativePreparedProbes;nativePreparedPacked=packed;return 37;
}
static void MockNativePreparedCommand(const void* message) {
    ++nativePreparedCommands;nativePreparedMessage=message;
}
static std::vector<unsigned> allowedGridSites, probedSites;
// PRODUCTION_SITE_PROBE
static int MockGridHeight() { return 77; }
static int TestGridSpot(UnitDefStruct* preview, unsigned packed, unsigned slot, PlayerStruct*) {
    assert(checkingSite && preview->YardMap != originalYard);
    mockScratch[0]=77;mockScratch[1]=0xABCDE;
    ++gridCalls; probedPacked = packed; probedSlot = slot;
    probedSites.push_back(packed);
    probedYard.assign(preview->YardMap, preview->YardMap + preview->FootX * preview->FootY);
    assert(mockWorld);
    const int left=packed&0xffffu,top=packed>>16;
    if(left<1 || top<1 || left+preview->FootX>=mockWorld->FeatureMapSizeX
        || top+preview->FootY>=mockWorld->FeatureMapSizeY)return 0;
    for(int row=0;row<preview->FootY;++row)for(int column=0;column<preview->FootX;++column) {
        const auto& cell=mockWorld->FeatureMap[(top+row)*mockWorld->FeatureMapSizeX+left+column];
        const unsigned mask=static_cast<unsigned char>(preview->YardMap[row*preview->FootX+column]);
        if((mask&1) && (cell.flags&2))return 0;
        if((mask&6) && cell.occupyingUnitNumber && cell.occupyingUnitNumber!=slot)return 0;
    }
    return gridAllowed && (allowedGridSites.empty()
        || std::find(allowedGridSites.begin(), allowedGridSites.end(), packed) != allowedGridSites.end());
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
    bool TryCommand(TAdynmemStruct*, const _MOUSEEVENT*);
    bool IsQueuedBuild(const TAdynmemStruct*, const UnitStruct*, const UnitOrdersStruct*);
    void DrawFeedback(TAdynmemStruct*, _OFFSCREEN*);
}

// PRODUCTION_FUNCTIONS

// Convenience overloads retain the earlier footprint cases while still
// executing the complete production planner with the selected constructor.
static bool CheckReplacementSite(const TAdynmemStruct& ta, PlayerStruct& owner,
    const UnitStruct& old, unsigned slot, const UnitDefStruct& def,
    Position_Dword& position, unsigned& blocker) {
    auto* constructor = SingleSelectedUnit(owner); assert(constructor);
    std::vector<UnitStruct*> clearance;
    return CheckReplacementSite(ta,owner,old,slot,def,position,blocker,*constructor,clearance);
}
static bool CheckReplacementTile(const TAdynmemStruct& ta, PlayerStruct& owner,
    const UnitStruct& old, unsigned slot, const UnitDefStruct& def, int left, int top,
    Position_Dword& position, unsigned& blocker) {
    auto* constructor = SingleSelectedUnit(owner); assert(constructor);
    std::vector<UnitStruct*> clearance;
    return CheckReplacementTile(ta,owner,old,slot,def,left,top,position,blocker,*constructor,clearance);
}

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
        MexUpgrade::ClearPreview();
    }
    UnitStruct& old() { return units[2]; }
    UnitDefStruct& replacement() { return defs[3]; }
    PlayerStruct& owner() { return ta.Players[0]; }
    Upgrade candidate() { Upgrade out = {}; assert(FindUpgradeTarget(&ta, out)); return out; }
};

static void Aim(World& world, unsigned x, unsigned y, unsigned hover = 0) {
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

static void WindmillCorner(World& world) {
    // Adjacent windmills block the centered footprint, leaving only the
    // upper-right corner placement while the source footprint stays covered.
    const auto& old = world.old();
    for (int y = old.YGridPos; y < old.YGridPos+old.SizeFootZ; ++y)
        world.map[y*32+old.XGridPos-1].occupyingUnitNumber = 99;
    for (int x = old.XGridPos; x < old.XGridPos+old.SizeFootX; ++x)
        world.map[(old.YGridPos+old.SizeFootZ)*32+x].occupyingUnitNumber = 99;
}

static void BlockAllLargerSites(World& world) {
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x)
        world.map[y*32+x].occupyingUnitNumber = (x >= 18 && x < 23 && y >= 18 && y < 23) ? 2 : 99;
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

static void TestHumanMenusIndependentOfAiPlans() {
    assert(sizeof(kRealMenus)/sizeof(kRealMenus[0]) == 34);
    for (const auto& menu : kRealMenus) for (int aiPlan : {0,1,2}) {
        const bool moho = std::string(menu.replacement).find("MOHO") != std::string::npos;
        World world(moho ? 5 : 7,moho ? 5 : 7);
        Name(world.defs[1],menu.constructor);
        Name(world.defs[2],PreviousTier(menu.replacement));
        Name(world.defs[3],menu.replacement); Name(world.defs[4],"OTHER");
        world.defs[2].extractsmetal = moho ? .001f : .003f;
        world.defs[3].extractsmetal = moho ? .003f : .009f;
        world.defs[1].GUINum = menu.page+1; // Native field is the first missing page.
        buildMenuPages.assign(menu.page+1,""); buildMenuPages[menu.page] = menu.gui;
        if (aiPlan == 0) world.defs[1].CANBUILD_ptr = nullptr;
        if (aiPlan == 1) world.defs[1].canbuildCount = 0;
        if (aiPlan == 2) { world.canbuild[0] = 4; world.defs[1].canbuildCount = 1; }
        assert(FindReplacement(world.ta,world.defs[2],world.defs[1],menu.replacement) == 3);
        auto upgrade = world.candidate();
        assert(PrepareUpgrade(world.ta,upgrade,false) && upgrade.type == 3);
        assert(buildMenuCalls > 0);
        // A unit in the AI plan does not authorize a human menu that lacks it.
        buildMenuPages.clear(); world.canbuild[0] = 3;
        world.defs[1].CANBUILD_ptr = world.canbuild; world.defs[1].canbuildCount = 1;
        assert(FindReplacement(world.ta,world.defs[2],world.defs[1],menu.replacement) == 0);
    }
}

static void TestMappingsAndTierSelection() {
    const char* pairs[][2] = {
        {"ARMMEX","ARMMOHO"}, {"CORMEX","CORMOHO"},
        {"ARMUWMEX","ARMUWMOHO"}, {"CORUWMEX","CORUWMOHO"},
        {"ARMMOHO","ARMMAS"}, {"CORMOHO","CORMAS"},
        {"ARMUWMOHO","ARMUWMAS"}, {"CORUWMOHO","CORUWMAS"}
    };
    for (const auto& pair : pairs) {
        UnitDefStruct old; Name(old, pair[0]);
        assert(ReplacementName(old) && std::string(ReplacementName(old)) == pair[1]);
    }
    UnitDefStruct old; Name(old, "armuwmoho"); assert(std::string(ReplacementName(old)) == "ARMUWMAS");
    for (const char* finalName : {"ARMMAS","CORMAS","ARMUWMAS","CORUWMAS","OTHER"}) {
        Name(old, finalName); assert(!ReplacementName(old));
    }
    World world; Name(world.defs[2], "ARMMEX"); world.defs[2].extractsmetal = .001f;
    assert(FindReplacement(world.ta, world.defs[2], world.defs[1], ReplacementName(world.defs[2])) == 4);
    const char* chosen = nullptr;
    assert(FindBestReplacement(world.ta,world.defs[2],world.defs[1],chosen) == 3);
    assert(std::string(chosen) == "ARMMAS");
    buildMenuPages = {"",BuildButton("ARMMOHO")};
    assert(FindBestReplacement(world.ta,world.defs[2],world.defs[1],chosen) == 4);
}

static void MoveUnitSlot(World& world, int from, int to) {
    assert(from > 0 && from < 8 && to > 0 && to < 8 && from != to);
    world.units[to] = world.units[from];
    world.units[to].UnitInGameIndex = static_cast<short>(to);
    world.units[from] = UnitStruct{};
    for (auto& tile : world.map)
        if (tile.occupyingUnitNumber == static_cast<unsigned>(from)) tile.occupyingUnitNumber = to;
    if (world.ta.MouseOverUnit == static_cast<unsigned>(from)) world.ta.MouseOverUnit = to;
}

static void UsePlayer(World& world, int player) {
    assert(player == 0 || player == 9);
    if (player == 0) return;
    world.ta.Players[player] = world.ta.Players[0];
    for (auto& unit : world.units)
        if (unit.Owner_PlayerPtr0 == &world.ta.Players[0]) unit.Owner_PlayerPtr0 = &world.ta.Players[player];
    world.ta.LocalHumanPlayer_PlayerID = player;
}

static void TestInclusiveUnitRanges() {
    for (int player : {0,9}) for (int finalSlot : {0,1,2}) {
        World world; UsePlayer(world,player);
        if (finalSlot == 1) MoveUnitSlot(world,1,7); // Last global slot is the constructor.
        if (finalSlot == 2) MoveUnitSlot(world,2,7); // Last global slot is the clicked extractor.
        auto& owner = world.ta.Players[player];
        assert(owner.UnitsAry_End == world.ta.EndOfUnitsArray_p);
        Upgrade upgrade = {};
        assert(FindUpgradeTarget(&world.ta,upgrade));
        assert(upgrade.constructor == &world.units[finalSlot == 1 ? 7 : 1]);
        assert(upgrade.target == &world.units[finalSlot == 2 ? 7 : 2]);
        assert(PrepareUpgrade(world.ta,upgrade,false));
    }
    for (int invalid : {0,1,2,3}) {
        World world;
        if (invalid == 0) world.ta.BeginUnitsArray_p = world.units+2; // Owner block starts before global range.
        if (invalid == 1) world.ta.EndOfUnitsArray_p = world.units+6; // Owner block ends after global range.
        if (invalid == 2) world.owner().Units = world.units+7, world.owner().UnitsAry_End = world.units+6;
        if (invalid == 3) world.ta.MouseOverUnit = 8; // One past the inclusive last slot.
        Upgrade upgrade = {};
        assert(!FindUpgradeTarget(&world.ta,upgrade) && nativeSends == 0);
    }
}

static void TestInclusiveUnitQueueAndFeedback() {
    for (int player : {0,9}) for (int finalSlot : {1,2}) for (int interface : {0,1}) {
        World world; UsePlayer(world,player);
        MoveUnitSlot(world,finalSlot,7);
        world.ta.InterfaceType = interface;
        if (interface) world.ta.BuildSpotState |= 4;
        auto* constructor = &world.units[finalSlot == 1 ? 7 : 1];
        _MOUSEEVENT click; click.Msg = interface ? WM_RBUTTONDOWN : WM_LBUTTONUP;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* reclaim = constructor->UnitOrders;
        assert(nativeSends == 2 && reclaim && reclaim->NextOrder);
        assert(MexUpgrade::IsQueuedBuild(&world.ta,constructor,reclaim));
        int pixel = 0; _OFFSCREEN surface; surface.lpSurface = &pixel;
        MexUpgrade::DrawFeedback(&world.ta,&surface);
        assert(feedbackDrawCalls == 1); // A last-slot constructor still draws the native footprint.
        click.fwKeys = MK_SHIFT;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        assert(!constructor->UnitOrders && removedOrders == 2);
    }
    World outside;
    UnitOrdersStruct reclaim = {}, build = {};
    reclaim.Unit_ptr = build.Unit_ptr = &outside.units[1];
    reclaim.AttackTargat = outside.units+8; // One-past pointer must be rejected before dereferencing.
    reclaim.COBHandler_index = 11; reclaim.NextOrder = &build;
    build.COBHandler_index = 12; build.BuildUnitID = 3;
    assert(!MexUpgrade::IsQueuedBuild(&outside.ta,&outside.units[1],&reclaim));
    auto upgrade = outside.candidate();
    assert(PrepareUpgrade(outside.ta,upgrade,false));
    assert(QueueUpgrade(outside.ta,upgrade,UpgradeActions(outside.units[1]),false));
    feedback.constructorSlot = 8;
    int pixel = 0; _OFFSCREEN surface; surface.lpSurface = &pixel;
    MexUpgrade::DrawFeedback(&outside.ta,&surface);
    assert(feedbackDrawCalls == 0); // One past the inclusive end cannot reach a native draw call.
}

static void TestBuilderAndDefinitionEligibility() {
    World world; assert(world.candidate().constructor == &world.units[1]);
    assert(FindReplacement(world.ta, world.defs[2], world.defs[1], "ARMMAS") == 3);
    for (int reason = 0; reason < 4; ++reason) {
        World rejected;
        if (reason == 0) rejected.units[1].IsUnit = 0;
        if (reason == 1) rejected.defs[1].bmcode = 0;
        if (reason == 2) rejected.defs[1].UnitTypeMask_0 &= ~builder;
        if (reason == 3) rejected.units[1].Nanoframe = .5f;
        Upgrade upgrade = {}; assert(!FindUpgradeTarget(&rejected.ta, upgrade));
    }
    for (int reason = 0; reason < 7; ++reason) {
        World rejected; auto upgrade = rejected.candidate();
        if (reason == 0) buildMenuPages.clear();
        if (reason == 1) buildMenuPages = {"",BuildButton("ARMMOHO")};
        if (reason == 2) Name(rejected.defs[3],"UNRELATED");
        if (reason == 3) rejected.defs[3].UnitTypeMask_0 = 0;
        if (reason == 4) rejected.defs[3].extractsmetal = rejected.defs[2].extractsmetal;
        if (reason == 5) rejected.defs[3].bmcode = 1;
        if (reason == 6) rejected.defs[3].buildLimit = 0;
        assert(!PrepareUpgrade(rejected.ta, upgrade, false) && gridCalls == 0);
    }
    World limited; limited.units[5].UnitID = 3; limited.units[5].Nanoframe = .5f;
    assert(!UnderBuildLimit(limited.owner(), 3, 1));
    assert(UnderBuildLimit(limited.owner(), 3, 2) && UnderBuildLimit(limited.owner(), 3, -1));
    assert(!UnderBuildLimit(limited.owner(), 3, 0));
    auto upgrade = limited.candidate(); limited.defs[3].buildLimit = 1;
    assert(!PrepareUpgrade(limited.ta, upgrade, false));
}

static void TestExpandedSiteAndPrivateYard() {
    for (const auto& size : std::vector<std::pair<int,int>>{{7,7},{7,9},{8,6}}) {
        World world(size.first, size.second);
        const auto original = world.yard;
        Position_Dword pos = {}; unsigned blocker = 0;
        assert(CheckReplacementSite(world.ta, world.owner(), world.old(), 2, world.replacement(), pos, blocker));
        assert(gridCalls == 1 && probedSlot == 2 && !checkingSite && world.yard == original);
        int left, top; assert(CursorReplacementTile(world.ta, world.replacement(), left, top, pos));
        assert(probedPacked == (static_cast<unsigned>(top)<<16 | static_cast<unsigned>(left)));
        assert(pos.X == left*16 + size.first*8 && pos.Y == top*16 + size.second*8 && pos.Z == 77);
        for (int y = 0; y < size.second; ++y) for (int x = 0; x < size.first; ++x) {
            const bool oldFoot = left+x >= 18 && left+x < 23 && top+y >= 18 && top+y < 23;
            assert(probedYard[y*size.first+x] == (oldFoot ? 0 : 3));
        }
    }
    Position_Dword pos = {}; unsigned blocker = 0;
    World ownOutside; int left, top;
    assert(CursorReplacementTile(ownOutside.ta, ownOutside.replacement(), left, top, pos));
    ownOutside.map[top*32+left].occupyingUnitNumber = 2;
    assert(!CheckReplacementTile(ownOutside.ta, ownOutside.owner(), ownOutside.old(), 2,
        ownOutside.replacement(), left, top, pos, blocker));
    assert(gridCalls == 0); // A stale same-slot occupancy outside the real footprint is rejected.

    World blocked; const auto original = blocked.yard;
    assert(CursorReplacementTile(blocked.ta, blocked.replacement(), left, top, pos));
    blocked.map[top*32+left].occupyingUnitNumber = 99;
    assert(!CheckReplacementTile(blocked.ta, blocked.owner(), blocked.old(), 2,
        blocked.replacement(), left, top, pos, blocker));
    assert(blocker == 99 && gridCalls == 0 && blocked.yard == original);
    World terrain; gridAllowed = false;
    assert(!CheckReplacementSite(terrain.ta, terrain.owner(), terrain.old(), 2, terrain.replacement(), pos, blocker));
    assert(gridCalls >= 1 && !checkingSite);
}

static void TestOffsetSites() {
    World centered; Position_Dword pos = {}; unsigned blocker = 0;
    assert(CheckReplacementSite(centered.ta, centered.owner(), centered.old(), 2,
        centered.replacement(), pos, blocker));
    assert(pos.X==328 && pos.Y==328 && gridCalls==1);
    World corner; WindmillCorner(corner); const auto original=corner.yard;
    assert(!CheckReplacementSite(corner.ta,corner.owner(),corner.old(),2,
        corner.replacement(),pos,blocker));
    assert(gridCalls==0); // Do not silently move away from the pointer's blocked footprint.
    Aim(corner,344,312,2);
    assert(CheckReplacementSite(corner.ta,corner.owner(),corner.old(),2,
        corner.replacement(),pos,blocker));
    assert(pos.X==344 && pos.Y==312 && pos.Z==77 && probedPacked==Packed(18,16));
    assert(gridCalls==1 && corner.yard==original && !checkingSite);
    assert(ReplacementIntersectsTarget(corner.old(),corner.replacement(),18,16));
    World terrain;allowedGridSites={Packed(18,17),Packed(16,16)};
    assert(!CheckReplacementSite(terrain.ta,terrain.owner(),terrain.old(),2,
        terrain.replacement(),pos,blocker));
    assert(gridCalls==1 && probedSites.size()==1 && probedSites[0]==Packed(17,17));
    Aim(terrain,344,328,2);
    assert(CheckReplacementSite(terrain.ta,terrain.owner(),terrain.old(),2,
        terrain.replacement(),pos,blocker));
    assert(pos.X==344 && pos.Y==328 && gridCalls==2);
    World partial;Aim(partial,408,328,2);
    assert(CheckReplacementSite(partial.ta,partial.owner(),partial.old(),2,
        partial.replacement(),pos,blocker));
    assert(pos.X==408 && ReplacementIntersectsTarget(partial.old(),partial.replacement(),22,17));
    Aim(partial,424,328,2);
    assert(!CheckReplacementSite(partial.ta,partial.owner(),partial.old(),2,
        partial.replacement(),pos,blocker)); // The source lies entirely outside this footprint.
    World impossible;BlockAllLargerSites(impossible);const auto yard=impossible.yard;
    assert(!CheckReplacementSite(impossible.ta,impossible.owner(),impossible.old(),2,
        impossible.replacement(),pos,blocker));
    assert(gridCalls==0 && blocker==99 && impossible.yard==yard);
}

static void TestAllPairsOffsetFootprints() {
    const char* pairs[][2] = {
        {"ARMMEX","ARMMOHO"}, {"CORMEX","CORMOHO"},
        {"ARMUWMEX","ARMUWMOHO"}, {"CORUWMEX","CORUWMOHO"},
        {"ARMMOHO","ARMMAS"}, {"CORMOHO","CORMAS"},
        {"ARMUWMOHO","ARMUWMAS"}, {"CORUWMOHO","CORUWMAS"}
    };
    for (unsigned pair = 0; pair < 8; ++pair) {
        const int sourceFoot = pair < 4 ? 3 : 5, replacementFoot = sourceFoot+2;
        World world(replacementFoot,replacementFoot);
        Name(world.defs[2],pairs[pair][0]); Name(world.defs[3],pairs[pair][1]);
        Name(world.defs[1],_strnicmp(pairs[pair][0],"COR",3)==0?"CORACON":"ARMACON");
        buildMenuPages = {"",BuildButton(pairs[pair][1])};
        world.old().SizeFootX = world.old().SizeFootZ = sourceFoot;
        world.old().XPos = world.old().YPos = 18*16+sourceFoot*8;
        world.map.assign(32*32,FeatureStruct{}); world.ta.FeatureMap = world.map.data();
        for (int y = 18; y < 18+sourceFoot; ++y) for (int x = 18; x < 18+sourceFoot; ++x)
            world.map[y*32+x].occupyingUnitNumber = 2;
        WindmillCorner(world);
        Aim(world,18*16+replacementFoot*8,16*16+replacementFoot*8,2);
        auto upgrade = world.candidate(); const auto original = world.yard;
        assert(PrepareUpgrade(world.ta,upgrade,false));
        assert(upgrade.type == 3 && upgrade.buildPos.X == 18*16+replacementFoot*8
            && upgrade.buildPos.Y == 16*16+replacementFoot*8);
        assert(world.yard == original && gridCalls == 1);
    }
}

static void TestAlignmentAndEdges() {
    for(int center:{320,328})for(int width:{6,7})for(int height:{8,9}) {
        World world(width,height);Aim(world,center,center,2);
        int left=-1,top=-1;Position_Dword pos={};
        assert(CursorReplacementTile(world.ta,world.replacement(),left,top,pos));
        assert(left==(center+8-width*8)/16 && top==(center+8-height*8)/16);
        assert(pos.X==left*16+width*8 && pos.Y==top*16+height*8);
    }
    for(const auto& size:std::vector<std::pair<int,int>>{{0,7},{7,0},{-1,7},{7,-1},
        {kMaxUpgradeFootprint+1,7},{7,kMaxUpgradeFootprint+1}}) {
        World world;world.defs[3].FootX=size.first;world.defs[3].FootY=size.second;
        int left=0,top=0;Position_Dword pos={};
        assert(!CursorReplacementTile(world.ta,world.replacement(),left,top,pos));
    }
    World negative;Aim(negative,40,40,2);
    int left=0,top=0;Position_Dword pos={};
    assert(CursorReplacementTile(negative.ta,negative.replacement(),left,top,pos));
    assert(left==-1 && top==-1 && pos.X==40 && pos.Y==40); // Native floor division, never wrapped ushort cells.
    unsigned blocker=0;
    assert(!CheckReplacementSite(negative.ta,negative.owner(),negative.old(),2,
        negative.replacement(),pos,blocker) && gridCalls==0);
    for(int edge:{0,1,2,3}) {
        World world;world.map.assign(32*32,FeatureStruct{});world.ta.FeatureMap=world.map.data();
        world.old().XGridPos=(edge==0 || edge==2)?0:27;
        world.old().YGridPos=(edge==0 || edge==1)?0:27;
        world.old().XPos=world.old().XGridPos*16+40;world.old().YPos=world.old().YGridPos*16+40;
        for(int y=world.old().YGridPos;y<world.old().YGridPos+5;++y)
            for(int x=world.old().XGridPos;x<world.old().XGridPos+5;++x)
                world.map[y*32+x].occupyingUnitNumber=2;
        const int x=(edge==0 || edge==2)?72:440,y=(edge==0 || edge==1)?72:440;
        Aim(world,x,y,2);Position_Dword at={};unsigned occupied=0;
        assert(CheckReplacementSite(world.ta,world.owner(),world.old(),2,
            world.replacement(),at,occupied));
        assert(at.X==x && at.Y==y && gridCalls==1);
    }
    World outside;Aim(outside,512,328,2);Position_Dword at={};
    assert(!CursorReplacementTile(outside.ta,outside.replacement(),left,top,at));
}

static void TestOffsetOrderRecognition() {
    World world; WindmillCorner(world); Aim(world,344,312,2); auto upgrade = world.candidate();
    assert(PrepareUpgrade(world.ta, upgrade, false));
    UnitOrdersStruct build; build.BuildUnitID = 3; build.Pos = upgrade.buildPos;
    assert(IsReplacementBuild(world.ta, build, world.old(), upgrade.replacement));
    for (int reason = 0; reason < 8; ++reason) {
        auto unrelated = build;
        if (reason == 0) unrelated.Pos.X += 112; // No source footprint intersection.
        if (reason == 1) unrelated.Pos.Y -= 112; // No source footprint intersection.
        if (reason == 2) unrelated.Pos.X += 1; // Not aligned to TA's build grid.
        if (reason == 3) unrelated.Pos.x_ = 1;
        if (reason == 4) unrelated.Pos.y_ = 1;
        if (reason == 5) unrelated.BuildUnitID = 4; // Different extractor tier.
        if (reason == 6) unrelated.State = 1;
        if (reason == 7) unrelated.AttackTargat = &world.old();
        assert(!IsReplacementBuild(world.ta, unrelated, world.old(), upgrade.replacement));
    }
}

static void TestGestureLoggingIsBounded() {
    World world; _MOUSEEVENT click;
    assert(queuedGestureLogs == 0 && cancelledGestureLogs == 0);
    for (unsigned cycle = 0; cycle < 40; ++cycle) {
        click.fwKeys = 0;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* reclaim = world.units[1].UnitOrders;
        assert(reclaim && reclaim->COBHandler_index == 11 && reclaim->NextOrder);
        assert(reclaim->NextOrder->BuildUnitID == 3);
        click.fwKeys = MK_SHIFT;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        assert(!world.units[1].UnitOrders);
        assert(nativeSends == static_cast<int>((cycle+1)*2));
        assert(removedOrders == static_cast<int>((cycle+1)*2));
        const unsigned logged = std::min(cycle+1,32u);
        assert(queuedGestureLogs == logged && cancelledGestureLogs == logged);
    }
}

static void TestShiftCancellationBeforeBlockedPreparation() {
    World world; _MOUSEEVENT click;
    assert(MexUpgrade::TryCommand(&world.ta, &click));
    assert(nativeSends == 2 && world.units[1].UnitOrders && world.units[1].UnitOrders->NextOrder);
    assert(world.units[1].UnitOrders->COBHandler_index == 11);
    assert(world.units[1].UnitOrders->NextOrder->BuildUnitID == 3);
    const int before = gridCalls;
    Position_Dword pos={};int left, top; assert(CursorReplacementTile(world.ta, world.replacement(), left, top, pos));
    world.map[top*32+left].occupyingUnitNumber = 99;
    world.defs[3].buildLimit = 0; // Even an unavailable replacement may be cancelled.
    click.fwKeys = MK_SHIFT;
    assert(MexUpgrade::TryCommand(&world.ta, &click));
    assert(removedOrders == 2 && !world.units[1].UnitOrders && nativeSends == 2 && gridCalls == before);
    assert(MexUpgrade::TryCommand(&world.ta, &click)); // Armed blocked placements are consumed, never ordinary moves.
    assert(nativeSends == 2 && removedOrders == 2);

    World right; right.ta.InterfaceType = 1; right.ta.BuildSpotState |= 4;
    click.Msg = WM_RBUTTONDOWN; click.fwKeys = 0;
    assert(MexUpgrade::TryCommand(&right.ta, &click) && nativeSends == 2);
}

static void TestOffsetQueueAndCancellation() {
    for (int interface : {0,1}) for (bool queued : {false,true}) {
        World world; WindmillCorner(world); Aim(world,344,312,2);
        world.ta.InterfaceType = interface;
        if (interface) world.ta.BuildSpotState |= 4;
        _MOUSEEVENT click; click.Msg = interface ? WM_RBUTTONDOWN : WM_LBUTTONUP;
        UnitOrdersStruct* previous = nullptr;
        if (queued) {
            Position_Dword pos = {}; Send(99,0,&world.units[1],nullptr,&pos,0,0);
            previous = world.units[1].UnitOrders; click.fwKeys = MK_SHIFT;
        }
        assert(MexUpgrade::TryCommand(&world.ta, &click));
        auto* reclaim = previous ? previous->NextOrder : world.units[1].UnitOrders;
        assert(reclaim && reclaim->COBHandler_index == 11);
        auto* build = reclaim->NextOrder;
        assert(build && build->BuildUnitID == 3 && build->Pos.X == 344 && build->Pos.Y == 312);
        assert(MexUpgrade::IsQueuedBuild(&world.ta,&world.units[1],reclaim));
        const int probes = gridCalls, sends = nativeSends;
        // Cancellation recognizes the saved shifted order, without finding
        // a new site or changing an unrelated preceding order.
        BlockAllLargerSites(world); world.defs[3].buildLimit = 0; click.fwKeys = MK_SHIFT;
        assert(MexUpgrade::TryCommand(&world.ta, &click));
        assert(removedOrders == 2 && gridCalls == probes && nativeSends == sends);
        assert(world.units[1].UnitOrders == previous && (!previous || !previous->NextOrder));
    }

    World world; auto upgrade = world.candidate();
    Position_Dword pos = {}; pos.X = 440; pos.Y = 328;
    Send(11,0,&world.units[1],&world.old(),&pos,0,0);
    Send(12,1,&world.units[1],nullptr,&pos,3,0);
    auto* reclaim = world.units[1].UnitOrders;
    // An adjacent build that does not fully cover the old metal spot is not
    // an upgrade pair and cannot be removed or trigger upgrade protection.
    assert(!CancelUpgrade(world.ta,upgrade,UpgradeActions(world.units[1])));
    assert(!MexUpgrade::IsQueuedBuild(&world.ta,&world.units[1],reclaim));
    assert(removedOrders == 0 && world.units[1].UnitOrders == reclaim && reclaim->NextOrder);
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

static void TestClearancePlanAndPrivateMask() {
    World world;
    world.yard.assign(49,static_cast<char>(0xFB)); world.defs[3].YardMap = world.yard.data(); originalYard = world.yard.data();
    PutBuilding(world,3,17,17); PutBuilding(world,4,23,22);
    const auto beforeYard = world.yard;
    const auto beforeMap = world.map;
    Position_Dword position = {}; unsigned blocker = 0; std::vector<UnitStruct*> clearance;
    assert(CheckReplacementTile(world.ta,world.owner(),world.old(),2,world.replacement(),17,17,
        position,blocker,world.units[1],clearance));
    assert(clearance.size() == 2 && clearance[0] == &world.units[3] && clearance[1] == &world.units[4]);
    for (int y=0;y<7;++y) for(int x=0;x<7;++x) {
        const unsigned occupant = beforeMap[(17+y)*32+17+x].occupyingUnitNumber;
        assert(static_cast<unsigned char>(probedYard[y*7+x]) == (occupant ? 0xF8 : 0xFB));
    }
    assert(world.yard == beforeYard);
    for (unsigned i=0;i<world.map.size();++i)
        assert(world.map[i].occupyingUnitNumber == beforeMap[i].occupyingUnitNumber && world.map[i].flags == beforeMap[i].flags);
    assert(nativeSends == 0 && removedOrders == 0 && !checkingSite);
    gridAllowed = false;
    assert(!CheckReplacementTile(world.ta,world.owner(),world.old(),2,world.replacement(),17,17,
        position,blocker,world.units[1],clearance));
    assert(world.yard == beforeYard); // Clearance cannot bypass terrain/depth/slope rejection.
}

static void TestClearanceRejectsUnsafeOccupants() {
    for (int reason=0;reason<10;++reason) {
        World world; PutBuilding(world,3,17,17);
        if(reason==0) world.units[3].Owner_PlayerPtr0 = &world.ta.Players[1]; // Enemy or ally is never ours.
        if(reason==1) world.defs[8].bmcode = 1; // Mobile unit.
        if(reason==2) world.units[3].UnitID = 0;
        if(reason==3) world.units[3].UnitType = nullptr;
        if(reason==4) world.units[3].UnitSelected |= 0x4000;
        if(reason==5) world.units[3].UnitSelected &= ~0x10000000;
        if(reason==6) world.units[3].UnitInGameIndex = 4;
        if(reason==7) world.units[3].XGridPos = 25; // Stale occupancy outside actual footprint.
        if(reason==8) unreclaimable.push_back(&world.units[3]);
        if(reason==9) world.map[17*32+17].occupyingUnitNumber = 8; // One past native last slot.
        Position_Dword position = {}; unsigned blocker = 0; std::vector<UnitStruct*> clearance;
        assert(!CheckReplacementTile(world.ta,world.owner(),world.old(),2,world.replacement(),17,17,
            position,blocker,world.units[1],clearance));
        assert(gridCalls == 0 && nativeSends == 0 && removedOrders == 0);
    }
    World incomplete; PutBuilding(incomplete,3,17,17); incomplete.units[3].Nanoframe=.75f;
    Position_Dword position={};unsigned blocker=0;std::vector<UnitStruct*> clearance;
    assert(CheckReplacementTile(incomplete.ta,incomplete.owner(),incomplete.old(),2,incomplete.replacement(),17,17,
        position,blocker,incomplete.units[1],clearance)); // Own unfinished buildings are reclaimable too.
}

static void TestClearanceSiteSelection() {
    World world;PutBuilding(world,3,17,17);
    auto plan=world.candidate();assert(PrepareUpgrade(world.ta,plan,false));
    assert(plan.buildPos.X==328 && plan.buildPos.Y==328 && plan.clearance.size()==1);
    Aim(world,344,328,2);plan=world.candidate();
    assert(PrepareUpgrade(world.ta,plan,false) && plan.clearance.empty() && plan.buildPos.X==344);
    World dense;PutBuilding(dense,3,17,18,1,5);PutBuilding(dense,4,23,18,1,5);
    PutBuilding(dense,5,18,17,5,1);PutBuilding(dense,6,18,23,5,1);
    plan=dense.candidate();assert(PrepareUpgrade(dense.ta,plan,false));
    assert(plan.clearance.size()==4 && plan.buildPos.X==328 && plan.buildPos.Y==328);
    assert(nativeSends==0 && removedOrders==0);
}

static void TestDirectT1ToT3AndMenuChoice() {
    const char* families[][3] = {
        {"ARMMEX","ARMMOHO","ARMMAS"}, {"CORMEX","CORMOHO","CORMAS"},
        {"ARMUWMEX","ARMUWMOHO","ARMUWMAS"}, {"CORUWMEX","CORUWMOHO","CORUWMAS"}
    };
    for(const auto& family:families) for(int menu:{0,1,2}) {
        World world;
        Name(world.defs[2],family[0]); world.defs[2].extractsmetal=.001f;
        Name(world.defs[1],_strnicmp(family[0],"COR",3)==0?"CORACON":"ARMACON");
        Name(world.defs[3],family[2]); Name(world.defs[4],family[1]);
        world.defs[4].FootX=world.defs[4].FootY=7;world.defs[4].YardMap=world.yard.data();
        buildMenuPages={"",menu==0?BuildButton(family[1]):menu==1?BuildButton(family[2]):BuildButton(family[1])+BuildButton(family[2])};
        auto upgrade=world.candidate(); assert(PrepareUpgrade(world.ta,upgrade,false));
        const int expected=menu==0?4:3;
        assert(upgrade.type==expected && std::string(upgrade.replacement)==family[menu==0?1:2]);
        assert(IsUpgradeReplacement(world.defs[2],world.defs[expected]));
        const auto validDef=world.defs[expected];
        Name(world.defs[expected],std::string(family[0]).find("UW")==std::string::npos?"ARMUWMAS":"ARMMAS");
        assert(!IsUpgradeReplacement(world.defs[2],world.defs[expected]));
        world.defs[expected]=validDef;
        UnitOrdersStruct build;build.BuildUnitID=expected;build.Pos=upgrade.buildPos;
        assert(IsReplacementBuild(world.ta,build,world.old(),ReplacementName(world.defs[2])));
        MexUpgrade::Preview preview;
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid && preview.type==expected);
        assert(nativeSends==0 && removedOrders==0);
    }
}

static void TestGiftedConstructorFaction() {
    const char* cases[][4] = {
        {"ARMMEX","CORMOHO","CORMAS","CORE"}, {"CORMEX","ARMMOHO","ARMMAS","ARM"},
        {"ARMUWMEX","CORUWMOHO","CORUWMAS","CORE"}, {"CORUWMEX","ARMUWMOHO","ARMUWMAS","ARM"},
        {"ARMMOHO","CORMOHO","CORMAS","CORE"}, {"CORMOHO","ARMMOHO","ARMMAS","ARM"},
        {"ARMUWMOHO","CORUWMOHO","CORUWMAS","CORE"}, {"CORUWMOHO","ARMUWMOHO","ARMUWMAS","ARM"}
    };
    for(const auto& c:cases) for(int tier:{2,3}) {
        const bool sourceT2=std::string(c[0]).find("MOHO")!=std::string::npos;
        if(sourceT2 && tier==2)continue; // A same-tier replacement is not an upgrade.
        World world;
        Name(world.defs[2],c[0]);world.defs[2].extractsmetal=sourceT2?.003f:.001f;
        Name(world.defs[3],c[2]); Name(world.defs[4],c[1]);
        world.defs[4].FootX=world.defs[4].FootY=7;world.defs[4].YardMap=world.yard.data();
        // Deliberately keep an ARM-looking internal constructor name while its
        // actual definition says CORE. Neither player race nor name wins.
        Name(world.defs[1],"ARMACON");
        std::memset(world.defs[1].Side,0,sizeof(world.defs[1].Side));
        std::memcpy(world.defs[1].Side,c[3],std::strlen(c[3]));
        world.info.RaceSide=std::string(c[3])=="CORE"?0:1;
        buildMenuPages={"",tier==2?BuildButton(c[1]):BuildButton(c[1])+BuildButton(c[2])};
        auto upgrade=world.candidate();assert(PrepareUpgrade(world.ta,upgrade,false));
        const int expected=tier==2?4:3;
        assert(upgrade.type==expected && std::string(upgrade.replacement)==c[tier==2?1:2]);
        UnitOrdersStruct build;build.BuildUnitID=expected;build.Pos=upgrade.buildPos;
        assert(IsReplacementBuild(world.ta,build,world.old(),ReplacementName(world.defs[2])));
        MexUpgrade::Preview preview;
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid && preview.type==expected);
        // A wrong-faction option present in the same human GUI must not win.
        const bool water=std::string(c[0]).find("UW")!=std::string::npos;
        Name(world.defs[5],std::string(c[3])=="CORE"?(water?"ARMUWMAS":"ARMMAS"):(water?"CORUWMAS":"CORMAS"));
        world.defs[5].bmcode=0;world.defs[5].extractsmetal=.05f;world.defs[5].UnitTypeMask_0=kDefinitionEnabled;
        world.defs[5].FootX=world.defs[5].FootY=7;world.defs[5].YardMap=world.yard.data();
        buildMenuPages[1]+=BuildButton(world.defs[5].UnitName);
        assert(PrepareUpgrade(world.ta,upgrade,false) && upgrade.type==expected);
        assert(nativeSends==0 && removedOrders==0);
    }
}

static void TestUpgradePreviewStateAndContext() {
    for(int blocked:{0,1,2}) {
        World world; const auto beforeYard=world.yard; const auto beforeMap=world.map;
        auto* cursor=world.ta.desktopGUI.Cursor_3;
        MexUpgrade::Preview preview;
        if(blocked==1) gridAllowed=false;
        if(blocked==2) world.defs[3].buildLimit=0;
        assert(MexUpgrade::GetPreview(&world.ta,preview));
        assert(preview.type==3 && preview.valid==(blocked==0));
        assert(preview.x==328 && preview.y==328 && preview.z==77);
        assert(world.ta.PrepareOrder_Type==ordertype::STOP && world.ta.BuildSpotState==6);
        assert(world.ta.desktopGUI.Cursor_3==cursor && cursorChanges==0);
        assert(nativeSends==0 && removedOrders==0 && !world.units[1].UnitOrders && world.yard==beforeYard);
        for(unsigned i=0;i<world.map.size();++i) assert(world.map[i].occupyingUnitNumber==beforeMap[i].occupyingUnitNumber && world.map[i].flags==beforeMap[i].flags);
    }
    for(int reason=0;reason<14;++reason) {
        World world;
        if(reason==0) Name(world.defs[2],"ARMMAS");
        if(reason==1) world.defs[2].extractsmetal=0;
        if(reason==2) buildMenuPages.clear();
        if(reason==3) world.info.PropertyMask|=WATCH;
        if(reason==4) world.old().Owner_PlayerPtr0=&world.ta.Players[1];
        if(reason==5) world.old().Nanoframe=.5f;
        if(reason==6) world.old().UnitSelected|=UnitSelected_State;
        if(reason==7) controlDown=true;
        if(reason==8) altDown=true;
        if(reason==9) shared.PlayingDemo=true;
        if(reason==10) world.ta.PrepareOrder_Type=99;
        if(reason==11) {world.ta.InterfaceType=1;world.ta.BuildSpotState=2;}
        if(reason==12) world.defs[3].UnitTypeMask_0=0;
        if(reason==13) world.defs[1].UnitTypeMask_0&=~builder;
        MexUpgrade::Preview preview;preview.type=999;
        assert(!MexUpgrade::GetPreview(&world.ta,preview) && !preview.type && !preview.valid);
        assert(nativeSends==0 && removedOrders==0 && cursorChanges==0);
    }
    MexUpgrade::Preview preview; preview.type=1;
    assert(!MexUpgrade::GetPreview(nullptr,preview) && !preview.type);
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
static UnitOrdersStruct* LastBuild(UnitStruct& constructor) {
    UnitOrdersStruct* result=nullptr;
    for(auto* order=constructor.UnitOrders;order;order=order->NextOrder)
        if(order->COBHandler_index==12)result=order;
    return result;
}
static void TestHoverGroundPositionAndClickMatch() {
    for(int interface:{0,1}) {
        World world;world.ta.InterfaceType=interface;
        MexUpgrade::Preview first,positioned;
        Aim(world,328,328,2);
        assert(MexUpgrade::GetPreview(&world.ta,first) && first.valid && first.type==3);
        Aim(world,365,349); // Ground has no unit hit, while the footprint still overlaps the mex.
        assert(MexUpgrade::GetPreview(&world.ta,positioned) && positioned.valid);
        assert(positioned.x==360 && positioned.y==344 && positioned.z==77);
        assert(nativeSends==0 && !world.units[1].UnitOrders);
        _MOUSEEVENT click;click.Msg=interface?WM_RBUTTONDOWN:WM_LBUTTONUP;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* build=LastBuild(world.units[1]);assert(build);
        assert(build->BuildUnitID==static_cast<unsigned>(positioned.type)
            && build->Pos.X==positioned.x && build->Pos.Y==positioned.y && build->Pos.Z==positioned.z);
        const auto targets=DestructionTargets(world.units[1]);
        assert(targets.size()==1 && targets[0]==&world.old());
    }
}
static void TestPreciseFootprintDoesNotAutomaticallyShift() {
    World world;world.map[17*32+17].occupyingUnitNumber=99;
    MexUpgrade::Preview preview;
    Aim(world,328,328,2);
    assert(MexUpgrade::GetPreview(&world.ta,preview) && !preview.valid);
    assert(preview.x==328 && preview.y==328 && nativeSends==0);
    Aim(world,344,312);
    assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
    assert(preview.x==344 && preview.y==312);
    _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
    auto* build=LastBuild(world.units[1]);
    assert(build && build->Pos.X==344 && build->Pos.Y==312);
}
static void TestRetargetingNeverReclaimsOutsideChosenFootprint() {
    World world;PutExtractor(world,3,23,18);
    MexUpgrade::Preview preview;
    Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    Aim(world,424,328); // Left cell 23: source mex2 is entirely outside, mex3 lies inside.
    assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid && preview.x==424);
    _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
    const auto targets=DestructionTargets(world.units[1]);
    assert(targets.size()==1 && targets[0]==&world.units[3]);
    assert(std::find(targets.begin(),targets.end(),&world.old())==targets.end());
    auto* build=LastBuild(world.units[1]);assert(build && build->Pos.X==preview.x && build->Pos.Y==preview.y);
}
static void TestDensePatchAndAnchorIndependentShiftCancellation() {
    World world;PutExtractor(world,3,23,18);PutExtractor(world,4,23,13);
    MexUpgrade::Preview preview;
    Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    Aim(world,376,312);
    assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid && preview.x==376 && preview.y==312);
    _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
    auto targets=DestructionTargets(world.units[1]);
    assert(targets.size()==3);
    for(auto* unit:{&world.units[2],&world.units[3],&world.units[4]})
        assert(std::count(targets.begin(),targets.end(),unit)==1);
    auto* build=LastBuild(world.units[1]);assert(build && build->Pos.X==376 && build->Pos.Y==312);
    const int before=nativeSends;
    Aim(world,376,312,3); // Another mex model receives the hit at the same planned footprint.
    click.fwKeys=MK_SHIFT;
    assert(MexUpgrade::TryCommand(&world.ta,&click));
    assert(!world.units[1].UnitOrders && nativeSends==before && removedOrders==4);
}
static void TestDifferentFootprintDoesNotCancelQueuedBuild() {
    World world;MexUpgrade::Preview preview;
    Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
    auto* original=world.units[1].UnitOrders;auto* build=LastBuild(world.units[1]);
    assert(original && build && build->Pos.X==328);
    Aim(world,344,328,2);click.fwKeys=MK_SHIFT;
    MexUpgrade::TryCommand(&world.ta,&click);
    bool retained=false;for(auto* order=world.units[1].UnitOrders;order;order=order->NextOrder)retained=retained || order==build;
    assert(world.units[1].UnitOrders==original && retained && removedOrders==0);
}
static void TestFarGroundFallsThroughAndLatchClears() {
    for(bool renderBeforeClick:{false,true}) {
        World world;MexUpgrade::Preview preview;
        Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
        Aim(world,64,64);
        if(renderBeforeClick)assert(!MexUpgrade::GetPreview(&world.ta,preview));
        _MOUSEEVENT click;assert(!MexUpgrade::TryCommand(&world.ta,&click));
        assert(nativeSends==0 && removedOrders==0 && !world.units[1].UnitOrders);
        Aim(world,360,344); // Returning over empty ground needs a new qualifying hover.
        assert(!MexUpgrade::GetPreview(&world.ta,preview));
        Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    }
}

static void TestLargePatchQueuesIndependentQuadrants() {
    const unsigned centers[][2]={{272,272},{336,272},{272,336},{336,336}};
    for(int count:{2,3,4}) {
        World world(4,4);
        Name(world.defs[2],"ARMMEX");world.defs[2].extractsmetal=.001f;
        Name(world.defs[3],"ARMMOHO");world.defs[3].extractsmetal=.003f;
        Name(world.defs[4],"OTHER");buildMenuPages={"",BuildButton("ARMMOHO")};
        world.old().SizeFootX=world.old().SizeFootZ=2;
        world.old().XPos=world.old().YPos=304;
        world.map.assign(32*32,FeatureStruct{});world.ta.FeatureMap=world.map.data();
        for(int y=18;y<20;++y)for(int x=18;x<20;++x)world.map[y*32+x].occupyingUnitNumber=2;
        MexUpgrade::Preview preview;
        Aim(world,304,304,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
        _MOUSEEVENT click;click.fwKeys=MK_SHIFT;
        for(int i=0;i<count;++i) {
            Aim(world,centers[i][0],centers[i][1]);
            assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
            assert(preview.type==3 && preview.x==static_cast<int>(centers[i][0]) && preview.y==static_cast<int>(centers[i][1]));
            assert(MexUpgrade::TryCommand(&world.ta,&click));
            int builds=0,reclaims=0;
            for(auto* order=world.units[1].UnitOrders;order;order=order->NextOrder) {
                if(order->COBHandler_index==12) {
                    assert(builds<=i && order->BuildUnitID==3
                        && order->Pos.X==centers[builds][0] && order->Pos.Y==centers[builds][1]);
                    ++builds;
                } else {
                    assert(order->COBHandler_index==11 && order->AttackTargat==&world.old());++reclaims;
                }
            }
            assert(builds==i+1 && reclaims==i+1);
        }
        const int selected=count/2,sends=nativeSends;
        Aim(world,centers[selected][0],centers[selected][1]);
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        assert(MexUpgrade::TryCommand(&world.ta,&click) && nativeSends==sends && removedOrders==2);
        int builds=0,reclaims=0;
        for(auto* order=world.units[1].UnitOrders;order;order=order->NextOrder) {
            if(order->COBHandler_index==12) {
                const int expected=builds>=selected?builds+1:builds;
                assert(order->Pos.X==centers[expected][0] && order->Pos.Y==centers[expected][1]);++builds;
            } else {assert(order->COBHandler_index==11 && order->AttackTargat==&world.old());++reclaims;}
        }
        assert(builds==count-1 && reclaims==count-1 && world.old().UnitID==2);
    }
}


static void TestMegamapUsesProjectedGroundDespiteStaleNativeFlags() {
#if USEMEGAMAP
    for(int interface:{0,1}) {
        World world;world.ta.InterfaceType=interface;
        MockMegaMap mega;mega.active=true;mega.ground.X=mega.ground.Y=328;mega.ground.Z=77;
        MockMinimap mini;mini.Controler=&mega;MockGUI gui;gui.myMinimap=&mini;GUIExpander=&gui;
        world.ta.BuildSpotState=0;world.ta.MouseMapPos={};
        MexUpgrade::Preview preview;
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        assert(preview.x==328 && preview.y==328 && mega.calls>0);
        world.ta.MouseOverUnit=0;mega.ground.X=365;mega.ground.Y=349;
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        assert(preview.x==360 && preview.y==344);
        _MOUSEEVENT click;click.Msg=interface?WM_RBUTTONUP:WM_LBUTTONUP;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* build=LastBuild(world.units[1]);assert(build && build->Pos.X==360 && build->Pos.Y==344);
        mega.inMap=false;
        assert(!MexUpgrade::GetPreview(&world.ta,preview));
        mega.inMap=true;
        assert(!MexUpgrade::GetPreview(&world.ta,preview)); // Leaving the megamap clears the arm.
        GUIExpander=nullptr;
    }
#endif
}


static void TestNativePressRenderReleaseKeepsArmedPlacement() {
    for(unsigned viewport:{2u,6u})for(bool queued:{false,true}) {
        World world;MexUpgrade::Preview preview;
        Aim(world,328,328,2);world.ta.BuildSpotState=static_cast<int>(viewport);
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        Aim(world,365,349);world.ta.BuildSpotState=static_cast<int>(viewport);
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        const auto shown=preview;
        world.ta.BuildSpotState|=8; // Native LBUTTONDOWN begins CIRCLESELECTING before the UP hook.
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        assert(preview.x==shown.x && preview.y==shown.y && nativeSends==0);
        world.ta.BuildSpotState&=~8; // Native release clears it before DispatchSmallMapCommand.
        _MOUSEEVENT click;click.fwKeys=queued?MK_SHIFT:0;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* build=LastBuild(world.units[1]);
        assert(build && build->Pos.X==shown.x && build->Pos.Y==shown.y && nativeSends==2);
    }
    World unarmed;MexUpgrade::Preview preview;
    Aim(unarmed,328,328,2);unarmed.ta.BuildSpotState|=8;
    assert(!MexUpgrade::GetPreview(&unarmed.ta,preview)); // An ordinary selection drag must not arm on a mex.
    Aim(unarmed,365,349);unarmed.ta.BuildSpotState|=8;
    assert(!MexUpgrade::GetPreview(&unarmed.ta,preview));
    unarmed.ta.BuildSpotState&=~8;_MOUSEEVENT click;
    assert(!MexUpgrade::TryCommand(&unarmed.ta,&click) && nativeSends==0);
}
static void TestArmedQueueRejectionCannotBecomeMovement() {
    World world;MexUpgrade::Preview preview;
    Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
    Aim(world,365,349);assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
    Position_Dword position={};position.X=position.Y=104;
    Append(12,0,&world.units[1],nullptr,&position,3,0);
    auto* manual=world.units[1].UnitOrders;
    UpgradeBatch seed;seed.constructorSlot=1;seed.constructorType=world.units[1].UnitID;
    seed.constructorDef=world.units[1].UnitType;seed.orders.push_back(DescribeOrder(*manual));
    batchWorld=&world.ta;batchDefinitions=world.ta.UnitDef;batchUnits=world.ta.BeginUnitsArray_p;
    batchPlayer=0;batchTick=world.ta.GameTime;upgradeBatches.assign(kMaxUpgradeBatches,seed);
    const int before=nativeSends;_MOUSEEVENT click;
    assert(MexUpgrade::TryCommand(&world.ta,&click)); // QueueUpgrade returns false, but the armed click stays consumed.
    assert(nativeSends==before && world.units[1].UnitOrders==manual && !manual->NextOrder);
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
        MexUpgrade::Preview preview;Aim(world,328,328,2);
        assert(MexUpgrade::GetPreview(&world.ta,preview));
        assert(preview.valid==bool(CONSTRUCTION_KICKOUT_ENABLE));
        _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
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
        MexUpgrade::Preview preview;Aim(world,328,328,2);
        assert(MexUpgrade::GetPreview(&world.ta,preview) && !preview.valid);
        _MOUSEEVENT click;assert(MexUpgrade::TryCommand(&world.ta,&click));
        assert(nativeSends==0 && removedOrders==0);
    }
    assert(!ConstructionKickout::CanEvacuate(nullptr,0));
    World terrain;PutFriendlyMover(terrain);gridAllowed=false;
    MexUpgrade::Preview preview;Aim(terrain,328,328,2);
    assert(MexUpgrade::GetPreview(&terrain.ta,preview) && !preview.valid && nativeSends==0);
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
    MexUpgrade::ClearPreview();world.ta.MouseOverUnit=0;world.ta.BuildSpotState=0;
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=64;
}
static std::vector<UnitOrdersStruct*> PreparedOrders(World& world) {
    std::vector<UnitOrdersStruct*> result;
    for(auto* order=world.units[1].UnitOrders;order;order=order->NextOrder) {
        assert(result.size()<kMaxOrders);result.push_back(order);
    }
    return result;
}
static void TestPreparedNativeBuildWrappersAndExactSelection() {
    {
        World world;MexUpgrade::Preview preview;
        assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        assert(mockScratch[0]==0x1234 && mockScratch[1]==0x5678 && !checkingSite);
    }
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
static void TestPreparedFreeGroundAndIneligibleNativeFallback() {
    for(int reason=0;reason<7;++reason) {
        World world;SelectPreparedExtractor(world);
        if(reason==0)for(auto& tile:world.map)tile.occupyingUnitNumber=0;
        if(reason==1)world.old().Owner_PlayerPtr0=&world.ta.Players[1];
        if(reason==2)Name(world.defs[2],"ARMMAS");
        if(reason==3)Name(world.defs[2],"ARMMOHO");
        if(reason==4)Name(world.defs[4],"WINDMILL");
        if(reason==5)buildMenuPages={"",BuildButton("ARMMAS")};
        if(reason==6)world.ta.PrepareOrder_Type=ordertype::STOP;
        assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==37);
        assert(nativePreparedProbes==1 && nativePreparedPacked==Packed(17,17));
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};DispatchPreparedExtractorBuild(message);
        assert(nativePreparedCommands==1 && nativePreparedMessage==message && nativeSends==0);
    }
    const int before=nativePreparedCommands;DispatchPreparedExtractorBuild(nullptr);
    assert(nativePreparedCommands==before);
    World world;SelectPreparedExtractor(world);
    checkingSite=true;
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.owner())==37);
    checkingSite=false;
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),7,&world.owner())==37);
    assert(ProbePreparedExtractorBuild(&world.defs[3],Packed(17,17),0,&world.owner())==37);
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),0,&world.ta.Players[1])==37);
    assert(gridCalls==0 && nativeSends==0);
}
static void TestPreparedDenseFootprintClearanceAndRejection() {
    {
        World world;SelectPreparedExtractor(world);
        PutExtractor(world,5,17,17,2);PutBuilding(world,3,23,22);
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

static void TestRequiredHookReadiness() {
    World world;MexUpgrade::Preview preview;
    assert(MexUpgrade::Configured() && MexUpgrade::GetPreview(&world.ta,preview));
    MexUpgrade::SetHooksReady(false);
    assert(MexUpgrade::Configured() && !MexUpgrade::Enabled());
    assert(!MexUpgrade::GetPreview(&world.ta,preview) && !preview.valid && preview.type==0);
    _MOUSEEVENT click;assert(!MexUpgrade::TryCommand(&world.ta,&click));
    SelectPreparedExtractor(world);CTAHook row;row.TAdynmem=&world.ta;
    assert(!row.IsExtractorRowBuild());
    bool valid=true;
    assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid) && !valid);
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    assert(!MexUpgrade::TryPreparedBuild(&world.ta,0) && nativeSends==0 && removedOrders==0);
    MexUpgrade::SetHooksReady(true);
    world.ta.PrepareOrder_Type=ordertype::STOP;Aim(world,328,328,2);
    assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
    SelectPreparedExtractor(world);
    assert(row.IsExtractorRowBuild());
    assert(MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[4],Packed(17,17),1,&world.owner(),valid) && valid);
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    assert(MexUpgrade::TryPreparedBuild(&world.ta,0) && nativeSends==2);
    assert(PreparedOrders(world).back()->BuildUnitID==4 && config.reads==1);
}


static void TestActualMegamapReleaseAdapter() {
#if USEMEGAMAP
    for(int interface:{0,1}) {
        World world;world.ta.InterfaceType=interface;world.ta.BuildSpotState=0;
        MockMegaMap projection;projection.active=true;projection.ground.X=projection.ground.Y=328;projection.ground.Z=77;
        MockMinimap mini;mini.Controler=&projection;MockGUI gui;gui.myMinimap=&mini;GUIExpander=&gui;
        MegaMapControl input;input.TAmainStruct_Ptr=&world.ta;input.projection=&projection;
        MexUpgrade::Preview preview;assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        assert(!input.UpgradeCommand(interface?WM_RBUTTONDOWN:WM_LBUTTONDOWN,0,183,175));
        assert(nativeSends==0 && input.moves==0); // Press has no upgrade; native release remains authoritative.
        assert(input.UpgradeCommand(interface?WM_RBUTTONUP:WM_LBUTTONUP,0,183,175));
        auto* build=LastBuild(world.units[1]);assert(build && build->Pos.X==360 && build->Pos.Y==344);
        assert(input.moves==1 && input.lastX==183 && input.lastY==175);
        assert(input.SelectState==selectbuttom::none && !input.OrderIssuedOnDown && nativeSends==2);
        GUIExpander=nullptr;
    }
    for(int reason=0;reason<5;++reason) {
        World world;world.ta.BuildSpotState=0;
        MockMegaMap projection;projection.active=true;projection.ground.X=projection.ground.Y=328;projection.ground.Z=77;
        MockMinimap mini;mini.Controler=&projection;MockGUI gui;gui.myMinimap=&mini;GUIExpander=&gui;
        MegaMapControl input;input.TAmainStruct_Ptr=&world.ta;input.projection=&projection;
        MexUpgrade::Preview preview;assert(MexUpgrade::GetPreview(&world.ta,preview));
        unsigned keys=0;
        if(reason==0)input.SelectState=selectbuttom::select; // Native selection drag.
        if(reason==1)input.OrderIssuedOnDown=true; // Prepared MOVE/BUILD already owned this release.
        if(reason==2)keys=MK_CONTROL;
        if(reason==3)altDown=true;
        if(reason==4)keys=MK_RBUTTON;
        assert(!input.UpgradeCommand(WM_LBUTTONUP,keys,183,175));
        assert(nativeSends==0 && removedOrders==0);
        if(reason<2)assert(input.moves==0); // Refused before reprojecting or trying a fresh upgrade.
        GUIExpander=nullptr;
    }
#endif
}

static void TestHoverContextBoundaries() {
    for(int reason=0;reason<9;++reason) {
        World world;MexUpgrade::Preview preview;
        Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
        Aim(world,360,344);
        if(reason==0)world.ta.BuildSpotState=0; // Sidebar/outside the native viewport.
        if(reason==1)world.ta.PrepareOrder_Type=99; // An explicit build/attack command replaced the context.
        if(reason==2)shared.PlayingDemo=true;
        if(reason==3)shared.TAProgress=0;
        if(reason==4)world.units[1].UnitSelected&=~UnitSelected_State;
        if(reason==5)world.ta.GameTime=0;
        if(reason==6)MexUpgrade::ClearPreview(); // Renderer hides a modal/panel and explicitly clears the latch.
        if(reason==7) {
            world.units[7]=world.units[1];world.units[7].UnitInGameIndex=7;
            world.units[1].UnitSelected&=~UnitSelected_State;
        }
        if(reason==8)world.info.PropertyMask|=WATCH;
        assert(!MexUpgrade::GetPreview(&world.ta,preview) && !preview.type);
        assert(nativeSends==0 && removedOrders==0);
        if(reason==0)world.ta.BuildSpotState=6;
        if(reason==1)world.ta.PrepareOrder_Type=ordertype::STOP;
        if(reason==2)shared.PlayingDemo=false;
        if(reason==3)shared.TAProgress=TAInGame;
        if(reason==4)world.units[1].UnitSelected|=UnitSelected_State;
        if(reason==5)world.ta.GameTime=mockTick;
        if(reason==8)world.info.PropertyMask&=~WATCH;
        assert(!MexUpgrade::GetPreview(&world.ta,preview));
        Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    }
    World world;MexUpgrade::Preview preview;
    Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview));
    const int sends=nativeSends,removals=removedOrders;
    MexUpgrade::OnGameTeardown();Aim(world,360,344);
    assert(!MexUpgrade::GetPreview(&world.ta,preview) && nativeSends==sends && removedOrders==removals);
}


// Contextual Upgrade deliberately wins over native automatic Repair/Guard and
// classic selection. Prepared explicit orders and the Alt escape stay native.
static void TestDocumentedClickContract() {
    for(int mode:{0,1}) for(short health:{short(25),short(100)})
    for(unsigned cursor:{6u,15u}) for(unsigned keys:{0u,MK_SHIFT}) {
        World world;world.ta.InterfaceType=mode;world.old().Health=health;
        world.defs[2].nMaxHP=100;world.ta.CurrentCursora_Index=cursor;
        auto* nativeCursor=world.ta.desktopGUI.Cursor_3;
        const Position_Dword previousPosition=world.ta.MouseMapPos;
        Append(20,0,&world.units[1],nullptr,&previousPosition,0,0);
        auto* previous=world.units[1].UnitOrders;nativeSends=0;
        MOUSEEVENT click;click.Msg=mode?WM_RBUTTONDOWN:WM_LBUTTONUP;click.fwKeys=keys;
        if(mode)DispatchRightCommand(nullptr,nullptr,&click);
        else DispatchSmallMapCommand(nullptr,nullptr,reinterpret_cast<int*>(&click));
        assert(nativeSends==2 && !nativeLeftClicks && !nativeRightClicks);
        auto* reclaim=world.units[1].UnitOrders;
        if(keys&MK_SHIFT){assert(reclaim==previous);reclaim=reclaim->NextOrder;}
        else assert(reclaim!=previous);
        assert(reclaim && reclaim->COBHandler_index==11 && reclaim->AttackTargat==&world.old());
        auto* build=reclaim->NextOrder;assert(build && build->COBHandler_index==12 && !build->NextOrder);
        assert(world.ta.CurrentCursora_Index==cursor && world.ta.desktopGUI.Cursor_3==nativeCursor);
        // Exact Shift toggle removes the whole upgrade, retaining the prior action.
        if(keys&MK_SHIFT){
            assert(MexUpgrade::TryCommand(&world.ta,&click));
            assert(world.units[1].UnitOrders==previous && !previous->NextOrder && removedOrders==2);
        }
    }
    for(int mode:{0,1}) for(unsigned keys:{0u,MK_SHIFT})
    for(int reason:{0,1,2,3,4,5,6}) {
        World world;world.ta.InterfaceType=mode;world.old().Health=25;
        MOUSEEVENT click;click.Msg=mode?WM_RBUTTONDOWN:WM_LBUTTONUP;click.fwKeys=keys;
        if(reason==0)altDown=true; // Native selection; Alt+Shift preserves native additive selection.
        if(reason==1){click.fwKeys|=MK_CONTROL;controlDown=true;} // Native Ctrl click retains its separate meaning.
        if(reason==2)world.ta.PrepareOrder_Type=8; // Explicit Repair.
        if(reason==3)world.ta.PrepareOrder_Type=7; // Explicit Guard.
        if(reason==4)world.ta.PrepareOrder_Type=12; // Explicit Reclaim.
        if(reason==5)world.ta.PrepareOrder_Type=2; // Explicit Move.
        if(reason==6)world.defs[1].UnitTypeMask_0&=~builder;
        if(mode)DispatchRightCommand(nullptr,nullptr,&click);
        else DispatchSmallMapCommand(nullptr,nullptr,reinterpret_cast<int*>(&click));
        assert(!nativeSends && !removedOrders && !world.units[1].UnitOrders);
        assert((mode?nativeRightClicks:nativeLeftClicks)==1);
        MexUpgrade::Preview preview;assert(!MexUpgrade::GetPreview(&world.ta,preview));
    }
    for(int mode:{0,1}) for(unsigned keys:{0u,MK_SHIFT}) {
        World world;world.ta.InterfaceType=mode;
        MOUSEEVENT click;click.fwKeys=keys;
        // The other button and the non-command phase stay native/unhandled.
        for(unsigned message:{WM_LBUTTONDOWN,WM_LBUTTONUP,WM_RBUTTONDOWN,WM_RBUTTONUP}) {
            if(message==static_cast<unsigned>(mode?WM_RBUTTONDOWN:WM_LBUTTONUP))continue;
            click.Msg=message;assert(!MexUpgrade::TryCommand(&world.ta,&click));
            assert(!nativeSends && !removedOrders);
        }
    }
#if USEMEGAMAP
    for(int mode:{0,1}) for(unsigned keys:{0u,MK_SHIFT}) for(bool bypass:{false,true}) {
        World world;world.ta.InterfaceType=mode;world.old().Health=25;
        MockMegaMap projection;projection.active=true;projection.ground.X=projection.ground.Y=328;projection.ground.Z=77;
        MockMinimap mini;mini.Controler=&projection;MockGUI gui;gui.myMinimap=&mini;GUIExpander=&gui;
        MegaMapControl input;input.TAmainStruct_Ptr=&world.ta;input.projection=&projection;
        MexUpgrade::Preview preview;assert(MexUpgrade::GetPreview(&world.ta,preview));
        altDown=bypass;
        const auto release=mode?WM_RBUTTONUP:WM_LBUTTONUP;
        assert(input.UpgradeCommand(release,keys,183,175)==!bypass);
        assert(nativeSends==(bypass?0:2));
        GUIExpander=nullptr;
    }
#endif
}

static void TestHoverTargetClickRouting() {
    for(int mode:{0,1}) for(unsigned keys:{0u,MK_SHIFT})
    for(int reason=0;reason<10;++reason) for(bool queued:{false,true})
    for(bool renderBeforeClick:{false,true}) {
        World world;world.ta.InterfaceType=mode;
        MexUpgrade::Preview preview;
        Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        MOUSEEVENT click;click.Msg=mode?WM_RBUTTONDOWN:WM_LBUTTONUP;
        if(queued)assert(MexUpgrade::TryCommand(&world.ta,&click));
        else Append(20,0,&world.units[1],nullptr,&world.ta.MouseMapPos,0,0);
        auto* previous=world.units[1].UnitOrders;
        auto* next=previous->NextOrder;
        const int sends=nativeSends,removals=removedOrders;
        PutBuilding(world,3,23,20);world.units[3].Health=25;
        auto& target=world.units[3];
        if(reason==1){target.UnitType=&world.defs[1];target.UnitID=1;target.IsUnit=1;} // Another constructor.
        if(reason==2)target.Owner_PlayerPtr0=&world.ta.Players[1]; // Enemy.
        if(reason==3)target.Owner_PlayerPtr0=&world.ta.Players[2]; // An ally is also a foreign owner.
        if(reason==4){Name(world.defs[8],"ARMMAS");world.defs[8].extractsmetal=.009f;}
        if(reason==5){Name(world.defs[8],"ARMMOHO");world.defs[8].extractsmetal=.003f;target.Nanoframe=.25f;}
        if(reason==6){Name(world.defs[8],"UNKNOWNMEX");world.defs[8].extractsmetal=.001f;}
        if(reason==7){Name(world.defs[8],"ARMUWMOHO");world.defs[8].extractsmetal=.003f;} // No compatible water build.
        if(reason==9)target.UnitSelected|=0x4000; // Stale/dead hit.
        Aim(world,365,349,reason==8?8u:3u); // Still overlaps the old extractor and the neighbouring target.
        const bool blockedBuilding=reason==0 || reason==2 || reason==3;
        if(renderBeforeClick){
            assert(MexUpgrade::GetPreview(&world.ta,preview)==blockedBuilding);
            assert(blockedBuilding?!preview.valid:!preview.type);
            if(blockedBuilding)assert(preview.x==360 && preview.y==344);
        }
        click.fwKeys=keys;
        if(mode)DispatchRightCommand(nullptr,nullptr,&click);
        else DispatchSmallMapCommand(nullptr,nullptr,reinterpret_cast<int*>(&click));
        assert((mode?nativeRightClicks:nativeLeftClicks)==(blockedBuilding?0u:1u));
        assert(nativeSends==sends && removedOrders==removals);
        assert(world.units[1].UnitOrders==previous && previous->NextOrder==next);
        // Red building hits ignore Shift too; mobile/other hits stay native.
        assert(MexUpgrade::GetPreview(&world.ta,preview)==blockedBuilding);
        if(blockedBuilding)assert(!preview.valid);
        Aim(world,365,349);assert(MexUpgrade::GetPreview(&world.ta,preview)==blockedBuilding);
        if(blockedBuilding && reason==0)assert(preview.valid); // Empty ground restores intentional placement.
        Aim(world,328,328,2);assert(MexUpgrade::GetPreview(&world.ta,preview)); // A fresh mex hover rearms it.
    }
    for(int mode:{0,1}) for(unsigned keys:{0u,MK_SHIFT}) {
        World world;world.ta.InterfaceType=mode;MOUSEEVENT click;
        click.Msg=mode?WM_RBUTTONDOWN:WM_LBUTTONUP;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* previous=world.units[1].UnitOrders;auto* next=previous->NextOrder;
        MexUpgrade::ClearPreview();PutBuilding(world,3,23,20);Aim(world,365,349,3);
        MexUpgrade::Preview preview;assert(!MexUpgrade::GetPreview(&world.ta,preview));
        click.fwKeys=keys;
        if(mode)DispatchRightCommand(nullptr,nullptr,&click);
        else DispatchSmallMapCommand(nullptr,nullptr,reinterpret_cast<int*>(&click));
        assert((mode?nativeRightClicks:nativeLeftClicks)==1 && nativeSends==2 && removedOrders==0);
        assert(world.units[1].UnitOrders==previous && previous->NextOrder==next);
    }
    World pointed;PutExtractor(pointed,3,23,18);
    MexUpgrade::Preview preview;
    Aim(pointed,328,328,2);assert(MexUpgrade::GetPreview(&pointed.ta,preview));
    Aim(pointed,376,312,3);assert(MexUpgrade::GetPreview(&pointed.ta,preview) && preview.valid);
    assert(pointed.candidate().target==&pointed.units[3]); // A compatible extractor becomes the anchor.
    MOUSEEVENT click;assert(MexUpgrade::TryCommand(&pointed.ta,&click));
    const auto reclaimed=DestructionTargets(pointed.units[1]);
    assert(reclaimed.size()==2);
}

static void TestPreparedBuildingHitParityAndExactType() {
    for(const char* faction:{"ARM","COR"}) for(bool water:{false,true}) for(int tier:{0,1,2})
    for(unsigned keys:{0u,MK_SHIFT}) for(bool queued:{false,true}) for(bool previewBeforeClick:{false,true}) {
        World world;const std::string family=std::string(faction)+(water?"UW":"");
        const std::string from=family+(tier==1?"MOHO":"MEX");
        const std::string to=family+(tier==0?"MOHO":"MAS");
        const int type=tier==0?4:3;
        Name(world.defs[1],(std::string(faction)+"ACON").c_str());
        Name(world.defs[3],(family+"MAS").c_str());
        SelectPreparedExtractor(world,from.c_str(),to.c_str(),type);
        assert(ProbePreparedExtractorBuild(&world.defs[type],Packed(17,17),1,&world.owner())==1);
        world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
        unsigned message[3]={0,0,0};
        if(queued)DispatchPreparedExtractorBuild(message);
        auto* previous=world.units[1].UnitOrders;auto* next=previous?previous->NextOrder:nullptr;
        const int sends=nativeSends,removals=removedOrders;
        PutBuilding(world,3,23,20);world.ta.MouseOverUnit=3;
        if(previewBeforeClick)
            assert(ProbePreparedExtractorBuild(&world.defs[type],Packed(17,17),1,&world.owner())==0);
        message[2]=keys;DispatchPreparedExtractorBuild(message);
        assert(nativeSends==sends && removedOrders==removals && !nativePreparedCommands);
        assert(preparedCallerAddress==0x004990F6u && world.ta.PrepareOrder_Type==ordertype::BUILD);
        assert(world.units[1].UnitOrders==previous && (!previous || previous->NextOrder==next));
        // Moving off the building restores placement and keeps the menu's
        // exact type, including T2 when this constructor can also build T3.
        world.ta.MouseOverUnit=0;
        assert(ProbePreparedExtractorBuild(&world.defs[type],Packed(17,17),1,&world.owner())==1);
        preparedCallerAddress=0x00498F9Du;message[2]=0;DispatchPreparedExtractorBuild(message);
        assert(!nativePreparedCommands && preparedCallerAddress==0x00498F9Du);
        const auto orders=PreparedOrders(world);assert(orders.size()==3 && orders.back()->BuildUnitID==static_cast<unsigned>(type));
        const auto targets=DestructionTargets(world.units[1]);
        assert(targets.size()==2 && std::find(targets.begin(),targets.end(),&world.units[3])!=targets.end());
    }
    // A stale physical hit must not block unrelated virtual row/grid cells;
    // their own footprints still determine what is reclaimed.
    World world;SelectPreparedExtractor(world);PutBuilding(world,3,0,0);PutBuilding(world,4,23,20);
    world.ta.MouseOverUnit=3;
    assert(ProbePreparedExtractorBuild(&world.defs[4],Packed(17,17),1,&world.owner())==1);
    world.ta.MouseMapPos.X=world.ta.MouseMapPos.Y=328;
    unsigned message[3]={0,0,MK_SHIFT};DispatchPreparedExtractorBuild(message);
    const auto targets=DestructionTargets(world.units[1]);
    assert(targets.size()==2 && std::find(targets.begin(),targets.end(),&world.units[4])!=targets.end());
    assert(std::find(targets.begin(),targets.end(),&world.units[3])==targets.end());
    assert(PreparedOrders(world).back()->BuildUnitID==4);
}

static void TestMegamapHoverTargetClickRouting() {
#if USEMEGAMAP
    for(int mode:{0,1}) for(unsigned keys:{0u,MK_SHIFT}) for(int reason:{0,1,2}) {
        World world;world.ta.InterfaceType=mode;world.ta.BuildSpotState=0;
        MockMegaMap projection;projection.active=true;projection.ground.X=projection.ground.Y=328;projection.ground.Z=77;
        MockMinimap mini;mini.Controler=&projection;MockGUI gui;gui.myMinimap=&mini;GUIExpander=&gui;
        MegaMapControl input;input.TAmainStruct_Ptr=&world.ta;input.projection=&projection;
        MexUpgrade::Preview preview;assert(MexUpgrade::GetPreview(&world.ta,preview) && preview.valid);
        MOUSEEVENT click;click.Msg=mode?WM_RBUTTONUP:WM_LBUTTONUP;
        assert(MexUpgrade::TryCommand(&world.ta,&click));
        auto* previous=world.units[1].UnitOrders;auto* next=previous->NextOrder;
        const int sends=nativeSends,removals=removedOrders;
        PutBuilding(world,3,23,20);world.units[3].Health=25;
        if(reason==1){world.units[3].UnitType=&world.defs[1];world.units[3].UnitID=1;world.units[3].IsUnit=1;}
        if(reason==2)world.units[3].Owner_PlayerPtr0=&world.ta.Players[1];
        input.hoveredUnit=3;
        const bool blockedBuilding=reason!=1;
        assert(input.UpgradeCommand(mode?WM_RBUTTONUP:WM_LBUTTONUP,keys,183,175)==blockedBuilding);
        assert(input.moves==1 && world.ta.MouseOverUnit==3);
        assert(input.SelectState==(blockedBuilding?selectbuttom::none:selectbuttom::down) && !input.OrderIssuedOnDown);
        assert(nativeSends==sends && removedOrders==removals);
        assert(world.units[1].UnitOrders==previous && previous->NextOrder==next);
        assert(MexUpgrade::GetPreview(&world.ta,preview)==blockedBuilding);
        if(blockedBuilding)assert(!preview.valid && preview.x==360 && preview.y==344);
        world.ta.MouseOverUnit=0;assert(MexUpgrade::GetPreview(&world.ta,preview)==blockedBuilding);
        GUIExpander=nullptr;
    }
#endif
}

static void TestPreparedPreviewColorAndRefusedFeedback() {
    // Private probes do not change a native UI operand; a real prepared
    // extractor preview resets it even after a yellow mobile-blocker preview.
    World color;nativeBuildColor=10;checkingSite=true;
    TestGridSpot_Start_Proc(nullptr);assert(nativeBuildColor==10);checkingSite=false;
    color.ta.PrepareOrder_Type=ordertype::BUILD;color.ta.BuildUnitID=3;
    assert(ProbePreparedExtractorBuild(&color.defs[3],Packed(17,17),1,&color.owner())==1);
    assert(nativeBuildColor==6);
    nativeBuildColor=10;TestGridSpot_Start_Proc(nullptr);assert(nativeBuildColor==6);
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

int main(int argc, char** argv) {
    assert(argc == 2); config.active = std::string(argv[1]) == "1";
    assert(!MexUpgrade::Configured() && !MexUpgrade::Enabled()); // Missing config does not initialize the static cache.
    MyConfig = &config;
    const bool enabled = config.active;
    assert(MexUpgrade::Configured() == enabled && !MexUpgrade::Enabled() && config.reads == 1);
    MexUpgrade::SetHooksReady(true);
    assert(MexUpgrade::Enabled()==enabled && config.reads==1);
    TestMenuParser();
    TestHumanMenusIndependentOfAiPlans();
    TestInclusiveUnitRanges();
    TestMappingsAndTierSelection();
    TestBuilderAndDefinitionEligibility();
    TestExpandedSiteAndPrivateYard();
    TestOffsetSites();
    TestAllPairsOffsetFootprints();
    TestAlignmentAndEdges();
    TestOffsetOrderRecognition();
    if (enabled) {
        TestGestureLoggingIsBounded();
        TestInclusiveUnitQueueAndFeedback();
        TestShiftCancellationBeforeBlockedPreparation();
        TestOffsetQueueAndCancellation();
        TestClearancePlanAndPrivateMask();
        TestClearanceRejectsUnsafeOccupants();
        TestClearanceSiteSelection();
        TestDirectT1ToT3AndMenuChoice();
        TestGiftedConstructorFaction();
        TestUpgradePreviewStateAndContext();
        TestHoverGroundPositionAndClickMatch();
        TestPreciseFootprintDoesNotAutomaticallyShift();
        TestRetargetingNeverReclaimsOutsideChosenFootprint();
        TestDensePatchAndAnchorIndependentShiftCancellation();
        TestDifferentFootprintDoesNotCancelQueuedBuild();
        TestFarGroundFallsThroughAndLatchClears();
        TestHoverContextBoundaries();
        TestNativePressRenderReleaseKeepsArmedPlacement();
        TestArmedQueueRejectionCannotBecomeMovement();
        TestFriendlyMobileUsesNativeEvacuationWithoutReclaim();
        TestPreparedNativeBuildWrappersAndExactSelection();
        TestPreparedFreeGroundAndIneligibleNativeFallback();
        TestPreparedDenseFootprintClearanceAndRejection();
        TestRequiredHookReadiness();
        TestLargePatchQueuesIndependentQuadrants();
        TestMegamapUsesProjectedGroundDespiteStaleNativeFlags();
        TestActualMegamapReleaseAdapter();
        TestDocumentedClickContract();
        TestPreparedPreviewColorAndRefusedFeedback();
        TestHoverTargetClickRouting();
        TestMegamapHoverTargetClickRouting();
        TestPreparedBuildingHitParityAndExactType();
    }
    else {
        World world; _MOUSEEVENT click;
        assert(!MexUpgrade::TryCommand(&world.ta, &click) && nativeSends == 0 && gridCalls == 0);
        bool valid=true;
        assert(!MexUpgrade::ProbePreparedBuild(&world.ta,&world.defs[3],0,0,&world.owner(),valid));
        assert(!MexUpgrade::TryPreparedBuild(&world.ta,0) && nativeSends==0 && gridCalls==0);
    }
    std::cout << "Extractor upgrade regression tests passed (enabled=" << enabled << ")\n";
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
    auto* mouse = reinterpret_cast<_MOUSEEVENT*>(&sentinel);
    auto* surface = reinterpret_cast<_OFFSCREEN*>(&sentinel);
    auto* unit = reinterpret_cast<UnitStruct*>(&sentinel);
    auto* order = reinterpret_cast<UnitOrdersStruct*>(&sentinel);
    MexUpgrade::SetHooksReady(true);
    assert(!MexUpgrade::Configured() && !MexUpgrade::Enabled() && !MexUpgrade::CheckingSite());
    assert(!MexUpgrade::TryCommand(ta, mouse));
    bool valid=true;
    assert(!MexUpgrade::ProbePreparedBuild(ta,nullptr,0,0,nullptr,valid) && !valid);
    assert(!MexUpgrade::TryPreparedBuild(ta,0));
    assert(!MexUpgrade::IsQueuedBuild(ta, unit, order));
    MexUpgrade::Preview preview; preview.type = 123;
    assert(!MexUpgrade::GetPreview(ta,preview) && preview.type == 0 && !preview.valid);
    MexUpgrade::DrawFeedback(ta, surface);
    MexUpgrade::OnGameTeardown();
    MexUpgrade::ClearPreview();
    assert(!MexUpgrade::TryCommand(nullptr, nullptr));
    assert(!MexUpgrade::IsQueuedBuild(nullptr, nullptr, nullptr));
    assert(!MexUpgrade::GetPreview(nullptr,preview));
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
        for symbol in ("MexUpgrade::TryCommand", "DispatchRightCommand",
            "MexUpgradeRightClick", "MexUpgrade::Configured", "MexUpgrade::SetHooksReady", "ProbePreparedExtractorBuild",
            "DispatchPreparedExtractorBuild", "MexPreparedPreview", "MexPreparedCommand"):
            assert (symbol in result) == bool(enabled), (symbol, enabled)
        assert "DispatchUpgradeCursor" not in result and "MexUpgradeCursor" not in result
        assert "DispatchSmallMapCommand" in result and "0x00498F70u" in result
        kickout = subprocess.run(compiler + flags,
            input=strip_includes((DDRAW / "ConstructionKickout.cpp").read_text()),
            text=True, capture_output=True, check=True).stdout
        assert ("MexUpgrade::CheckingSite" in kickout) == bool(enabled)
        assert ("[MexUpgrade] hooks left=%d right=%d prepared=%d" in result)==bool(enabled)
    hooks=(DDRAW / "TABugFix.cpp").read_text()
    assert hooks.index("MexUpgrade::SetHooksReady(false);")<hooks.index("if (MexUpgrade::Configured())")
    assert "const bool ready = SmallMapHooksInstalled && right && prepared;" in hooks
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
    mega = (DDRAW / "MegamapControl.cpp").read_text()
    message = extract(mega, "bool MegaMapControl::Message(")
    matched = re.search(r"if\s*\(InControl\s*&&InMap\)\s*\{", message)
    assert matched
    controlled = extract(message, matched.group()[:-1])
    call = "if (UpgradeCommand(Msg, wParam, xPos, yPos)) return true;"
    assert call in controlled
    assert controlled.index("xPos= xPos- MegaMapScreen.left;") < controlled.index(call)
    assert controlled.index("yPos= yPos- MegaMapScreen.top;") < controlled.index(call)
    assert controlled.index(call) < controlled.index("switch (Msg)")
    for enabled in (0,1):
        compiled = subprocess.run(shlex.split(os.environ.get("CXX", "g++")) + [
            "-E", "-P", "-x", "c++", "-DUSEMEGAMAP=1", "-DMEX_UPGRADE_ENABLE="+str(enabled), "-"],
            input=strip_includes(mega),text=True,capture_output=True,check=True).stdout
        assert ("bool MegaMapControl::UpgradeCommand(" in compiled)==bool(enabled)
        assert ("if (UpgradeCommand(Msg, wParam, xPos, yPos)) return true;" in compiled)==bool(enabled)
    print("Extractor upgrade native-hook and megamap release-integration guards passed")


def build_harness(source):
    constants = "\n".join(re.findall(r'^\s*constexpr (?:unsigned|int) k(?:DefinitionEnabled|MaxOrders|MaxUpgradeFootprint|FeedbackTicks)\s*=.*?;', source, re.M))
    readiness=re.findall(r'^\s*static bool hooksReady = false;',source,re.M)
    assert len(readiness)==1
    constants += "\n"+readiness[0]
    table = extract(source, "constexpr UpgradePair kUpgrades[]") + ";"
    table += "\n\n" + extract(source,"struct Upgrade") + ";"
    signatures = (
        "bool UpgradeControlHeld(",
        "bool LiveOwned(", "UnitStruct* SingleSelectedUnit(", "const char* ReplacementName(", "bool IsUpgradeReplacement(",
        "int FindReplacement(", "int FindBestReplacement(", "bool UnderBuildLimit(", "UnitStruct* ClearanceBuilding(", "bool EvacuatesForBuild(", "bool PlacementPointer(", "bool CursorReplacementTile(",
        "bool ReplacementIntersectsTarget(", "bool CheckReplacementTile(", "bool CheckReplacementSite(",
        "bool FindUpgradeTarget(", "bool PrepareUpgrade(",
        "UnitOrdersStruct* FindReclaim(", "bool IsBuildAt(", "bool IsReplacementBuild(",
        "bool CancelUpgrade(", "void TagPreparedRotation(", "bool QueueUpgrade(", "bool MexUpgrade::Configured()",
        "bool MexUpgrade::Enabled()", "void MexUpgrade::SetHooksReady(", "bool MexUpgrade::CheckingSite()",
        "bool MexUpgrade::IsQueuedBuild(", "bool MexUpgrade::TryCommand(", "bool MexUpgrade::GetPreview(",
        "bool MexUpgrade::ProbePreparedBuild(", "bool MexUpgrade::TryPreparedBuild(",
        "void MexUpgrade::DrawFeedback(", "void MexUpgrade::OnGameTeardown(", "void MexUpgrade::ClearPreview(",
    )
    batch_helpers = source.split("// MEX_UPGRADE_BATCH_STATE_BEGIN", 1)[1].split(
        "// MEX_UPGRADE_BATCH_STATE_END", 1)[0]
    hover_helpers = source.split("// MEX_UPGRADE_HOVER_STATE_BEGIN", 1)[1].split(
        "// MEX_UPGRADE_HOVER_STATE_END", 1)[0]
    prepared_helpers = source.split("// MEX_UPGRADE_PREPARED_STATE_BEGIN", 1)[1].split(
        "// MEX_UPGRADE_PREPARED_STATE_END", 1)[0]
    methods = "\n\n".join((batch_helpers + "\n\n" if signature == "bool CancelUpgrade(" else "")
        + (hover_helpers + "\n\n" if signature == "bool FindUpgradeTarget(" else "")
        + (prepared_helpers + "\n\n" if signature == "bool PrepareUpgrade(" else "")
        + extract(source, signature) for signature in signatures)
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
    color += "\n" + extract(kickout, "int __stdcall TestGridSpot_Start_Proc(")
    methods = color + "\n\n" + evacuation + "\n\n" + methods
    site_probe = extract(source,"struct SiteProbe") + ";"
    scratch_bridge = "reinterpret_cast<DWORD*>(0x0051E684u)"
    assert site_probe.count(scratch_bridge)==1
    site_probe=site_probe.replace(scratch_bridge,"mockScratch")
    harness = HARNESS.replace("// PRODUCTION_SITE_PROBE",site_probe).replace(
        "// PRODUCTION_CONSTANTS_AND_TABLE", constants + "\n" + table).replace(
        "// PRODUCTION_FUNCTIONS", methods)
    mega = (DDRAW / "MegamapControl.cpp").read_text()
    adapter = extract(mega, "bool MegaMapControl::UpgradeCommand(")
    hooks=(DDRAW / "TABugFix.cpp").read_text()
    wrappers=extract(hooks,"int __stdcall ProbePreparedExtractorBuild(") + "\n" + extract(
        hooks,"void __stdcall DispatchPreparedExtractorBuild(")
    wrappers += "\n"+extract(hooks,"void __fastcall DispatchSmallMapCommand(")
    wrappers += "\n"+extract(hooks,"void __fastcall DispatchRightCommand(")
    for bridge,mock in (
        ("reinterpret_cast<void (__thiscall*)(void*, int*)>(0x00498F70u)", "MockNativeLeftContext"),
        ("reinterpret_cast<void (__thiscall*)(void*, MOUSEEVENT*)>(0x00499100u)", "MockNativeRightContext"),
    ):
        assert wrappers.count(bridge)==1
        wrappers=wrappers.replace(bridge,mock)
    row=extract((DDRAW/"tahook.cpp").read_text(),"bool CTAHook::IsExtractorRowBuild() const")
    wrappers += "\n"+row
    for bridge,mock in ((
        "reinterpret_cast<int (__stdcall*)(UnitDefStruct*, unsigned, int, PlayerStruct*)>(\n            0x0047D2E0u)",
        "MockNativePreparedProbe"),(
        "reinterpret_cast<void (__stdcall*)(const void*)>(0x00419670u)","MockNativePreparedCommand")):
        assert wrappers.count(bridge)==1,bridge
        wrappers=wrappers.replace(bridge,mock)
    harness = harness.replace("// PRODUCTION_FUNCTIONS", "")
    harness = harness.replace("static void Name(UnitDefStruct& def", wrappers + "\n#if USEMEGAMAP\n" + adapter
        + "\n#endif\n\nstatic void Name(UnitDefStruct& def", 1)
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
        # One compiled-in variant exercises the actual megamap pointer branch;
        # the standard matrix above covers all disabled/profile combinations.
        mega_binary = Path(temp) / "mex_upgrade_megamap"
        subprocess.run(shlex.split(os.environ.get("CXX", "g++")) + [
            "-std=c++11", "-Wall", "-Wextra", "-Werror", "-g",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-I", str(DDRAW),
            "-DTDRAW_CONFIG_ESCALATION", "-DMEX_UPGRADE_ENABLE=1", "-DCONSTRUCTION_KICKOUT_ENABLE=1",
            "-DUSEMEGAMAP=1",
            str(cpp), "-o", str(mega_binary),
        ], check=True)
        subprocess.run([str(mega_binary), "1"], check=True, env=env)
        test_hook_guards()


if __name__ == "__main__":
    main()
