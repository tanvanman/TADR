#pragma once
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <mutex>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "../DrawnMoveGeometry.h"
using HWND=void*;
using UINT=unsigned;
using WPARAM=unsigned;
using LPARAM=unsigned;
using DWORD=unsigned;
using BOOL=int;
#undef NULL
#define NULL 0
#define TRUE 1
#define FALSE 0
#define LOWORD(x) ((x)&0xffff)
#define HIWORD(x) (((x)>>16)&0xffff)
constexpr UINT WM_LBUTTONDOWN=1, WM_LBUTTONUP=2, WM_RBUTTONDOWN=3, WM_RBUTTONUP=4,
    WM_MOUSEMOVE=5, WM_KILLFOCUS=6, WM_CANCELMODE=7, WM_CAPTURECHANGED=8,
    WM_ACTIVATEAPP=9, WM_KEYDOWN=10, WM_MOUSEWHEEL=11, WM_SYSKEYDOWN=12,
    WM_LBUTTONDBLCLK=13, WM_RBUTTONDBLCLK=14, WM_KEYUP=15, WM_SYSKEYUP=16, WM_CHAR=17;
constexpr unsigned VK_ESCAPE=27;
constexpr unsigned MK_LBUTTON=1, MK_RBUTTON=2, MK_SHIFT=4, MK_CONTROL=8, VK_SHIFT=16, VK_CONTROL=17, VK_MENU=18, VK_SPACE=32;
constexpr unsigned VK_LSHIFT=0xA0, VK_RSHIFT=0xA1, VK_LCONTROL=0xA2, VK_RCONTROL=0xA3, VK_LMENU=0xA4, VK_RMENU=0xA5;
constexpr int TAInGame=6, Player_LocalHuman=1, WATCH=0x40, UnitSelected_State=0x10,
    cursormove=14, cursornormal=19;
namespace ordertype { enum { STOP=1, MOVE=2, ATTACK=3 }; }
struct RECT { int left,top,right,bottom; };
struct POINT { int x,y; };
struct Position_Dword { unsigned short X=0,Y=0,Z=0; };
// Real layout: UnitTypeMask_0 bits 0-1 are standingmoveorder (0 Hold, 1 Maneuver,
// 2 Roam); canmove is bit 7 of UnitTypeMask_1.
enum UNITINFOMASK_1 { canmove = 0x80 };
struct UnitDef { unsigned UnitTypeMask_0=1; unsigned UnitTypeMask_1=0x80; int bmcode=1; };
using UnitDefStruct=UnitDef;
struct PlayerStruct;
struct UnitStruct {
    short UnitID=1;
    PlayerStruct* Owner_PlayerPtr0=nullptr;
    UnitDef* UnitType=nullptr;
    unsigned UnitSelected=0x10000010;
    float Nanoframe=0;
    unsigned short XPos=100,YPos=100;
};
struct PlayerInfo { unsigned PropertyMask=0; };
struct PlayerStruct {
    struct PlayerInfo* PlayerInfo=nullptr;
    int My_PlayerType=1;
    UnitStruct* Units=nullptr;
    UnitStruct* UnitsAry_End=nullptr;
};
struct TAdynmemStruct {
    int LocalHumanPlayer_PlayerID=0;
    unsigned char PrepareOrder_Type=1;
    char BuildSpotState=0;
    PlayerStruct Players[10];
    RECT GameSreen_Rect={128,32,1023,735};
    int EyeBallMapXPos=0,EyeBallMapYPos=0,MapSizeX=4096,MapSizeY=4096;
    int FeatureMapSizeX=256,FeatureMapSizeY=264,SeaLevel=0;
    unsigned short MouseOverUnit=0;
    int CurrentCursora_Index=cursormove,InterfaceType=1;
    UnitStruct* BeginUnitsArray_p=nullptr;
    UnitStruct* EndOfUnitsArray_p=nullptr;
};
TAdynmemStruct world;
TAdynmemStruct* worldPtr=&world;
TAdynmemStruct** TAmainStruct_PtrPtr=&worldPtr;
struct Share { int TAProgress=TAInGame; bool PlayingDemo=false; } share;
Share* DataShare=&share;
#ifndef DRAWN_MOVE_TEST_NO_ORDERS
#define DRAWN_MOVE_TEST_NO_ORDERS 0
#endif
#ifndef DRAWN_MOVE_TEST_PREVIEW
#define DRAWN_MOVE_TEST_PREVIEW 1
#endif
struct Config {
    unsigned noOrdersReads=0;
    BOOL GetIniBool(const char* key, BOOL fallback) {
        if (std::strcmp(key,"DrawnMovePreview")==0) return DRAWN_MOVE_TEST_PREVIEW;
        if (std::strcmp(key,"DrawnMoveFormations")==0) return fallback;
        ++noOrdersReads;
#ifdef _DEBUG
        assert(std::strcmp(key,"DrawnMoveTestNoOrders")==0);
#else
        assert(false && "Release must not request a diagnostic preference");
#endif
        return DRAWN_MOVE_TEST_NO_ORDERS;
    }
} config;
Config* MyConfig=&config;
bool altHeld=true;      // the key heldKeyCode names is down
int heldKeyCode=VK_MENU;
short GetAsyncKeyState(int key) {
    // Windows reports a generic modifier as down when either side is down.
    const bool generic=(key == VK_MENU && (heldKeyCode == VK_LMENU || heldKeyCode == VK_RMENU));
    return (key == heldKeyCode || generic) && altHeld ? static_cast<short>(0x8000) : 0;
}
namespace DisplayFrontend { using ::GetAsyncKeyState; }
HWND capture=0;
HWND GetCapture() { return capture; }
void ReleaseCapture() { capture=0; }
void SetCapture(HWND w) { capture=w; }
// As in TA: GetPosHeight (0x485070) is the seabed, negative off the map;
// GetPosition_Dword (0x484B50) picks on max(terrain, sea): screen y = y - h/2.
std::function<int(int,int)> terrainHeight;
int GetPosHeight(Position_Dword* p) { return terrainHeight ? terrainHeight(p->X,p->Y) : 0; }
void GetPosition_Dword(int x,int y,Position_Dword* p) {
    for (int worldY=y+128; ; --worldY) {
        p->X=x; p->Y=worldY;
        const int surface=std::max(GetPosHeight(p),world.SeaLevel);
        if (worldY-surface/2 <= y || worldY <= 0) { p->Z=surface; return; }
    }
}
void UpdateSelectUnitEffect() {}
struct Order { unsigned x,y,z; bool shift; std::vector<int> selected; int target; };
std::vector<Order> orders;
std::function<void(std::size_t)> dispatchCallback;
void SendOrder(unsigned x,unsigned y,unsigned z,int kind,bool shift) {
    assert(kind==ordertype::MOVE);
    Order order={x,y,z,shift,{},world.MouseOverUnit};
    // Like TA's dispatcher: the local inclusive slot block, selection bit only, and
    // never the hovered unit, which is the order's target.
    auto& owner=world.Players[world.LocalHumanPlayer_PlayerID];
    for (auto* u=owner.Units;u<=owner.UnitsAry_End;++u)
        if ((u->UnitSelected & UnitSelected_State)
            && !(order.target && u==world.BeginUnitsArray_p+order.target)) order.selected.push_back(int(u-world.BeginUnitsArray_p));
    orders.push_back(order);
    // The dispatcher may change other bits; restoring must keep them.
    if (world.BeginUnitsArray_p) world.BeginUnitsArray_p->UnitSelected |= 0x100;
    if (dispatchCallback) dispatchCallback(orders.size());
}
struct DDSURFACEDESC {
    unsigned dwSize=0,dwWidth=1024,dwHeight=768;
    int lPitch=1024;
    void* lpSurface=nullptr;
    struct { int dwRGBBitCount=8; } ddpfPixelFormat;
};
constexpr int DDLOCK_WAIT=1,DDLOCK_SURFACEMEMORYPTR=2,DD_OK=0;
struct FakeSurface {
    std::vector<unsigned char> pixels=std::vector<unsigned char>(1024*768);
    bool locked=false;
    int Lock(void*,DDSURFACEDESC* d,int,void*) { assert(!locked);locked=true;d->lpSurface=pixels.data();return DD_OK; }
    void Unlock(void*) { assert(locked);locked=false; }
};
using LPDIRECTDRAWSURFACE=FakeSurface*;
#include "../SmallMapViewport.h"

int CorretCursor_InGame(unsigned char) { return world.CurrentCursora_Index; }
// Stands in for the megamap projection, to check gestures and preview use it.
struct MegaMapControl {
    bool visible=false;
    int cursorX=0,cursorY=0;
    RECT viewport={200,100,800,600};
    bool IsBliting() { return visible; }
    bool FormationGroundPoint(Position_Dword* point,int x,int y) {
        if (!visible || x<viewport.left || x>=viewport.right || y<viewport.top || y>=viewport.bottom) return false;
        point->X=(x-viewport.left)*4;
        point->Y=(y-viewport.top)*6;
        point->Z=0;
        cursorX=x;cursorY=y;
        return true;
    }
    bool FormationScreenPoint(POINT* screen,RECT* clip,const Position_Dword& point) {
        screen->x=viewport.left+point.X/4;
        screen->y=viewport.top+(point.Y-point.Z/2)/6;
        *clip=viewport;--clip->right;--clip->bottom;
        return visible;
    }
} megaController;
struct FakeMinimap { MegaMapControl* Controler=&megaController; } fakeMinimap;
struct FakeExpander { FakeMinimap* myMinimap=&fakeMinimap; } fakeExpander;
FakeExpander* GUIExpander=&fakeExpander;

std::vector<std::string> logMessages;
struct IDDrawSurface {
    static void OutptTxt(const char* message) { logMessages.emplace_back(message); }
    static void OutptFmtTxt(const char* message,...) { logMessages.emplace_back(message); }
};
