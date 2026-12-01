#!/usr/bin/env python3
"""Run production mex nanoframe drawing, native hook and megamap compositor.

Native unit planning/model loading and platform functions are mocked. The real
preview renderer, geometry, clipping, projection and lock decisions execute.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile
from mex_upgrade_test import extract

DDRAW = Path(__file__).resolve().parent.parent
source = (DDRAW / 'buildghost.cpp').read_text()
renderer = source[source.index('// Mex upgrade hover preview.'):]
start = source.index('static int __stdcall BuildRectAfterHookProc(')
hook = source[start:source.index('\nCBuildGhost::CBuildGhost()', start)]
source = (DDRAW / 'MegamapTAStuff.cpp').read_text()
start = source.index('void MegamapTAStuff::BlitTAGameStuff(')
compositor = source[start:source.index('\nvoid MegamapTAStuff::InitSurface', start)]
source = (DDRAW / 'MegamapControl.cpp').read_text()
start = source.index('bool MegaMapControl::CursorScreenPoint(')
gate = source.rfind('#if ', 0, start)
projection = source[gate:source.index('\n#endif', start) + len('\n#endif')]
ground = extract(source, 'bool MegaMapControl::CursorGroundPoint(')
projection = projection.replace(ground, '')

STUBS = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>
#include <vector>
#include "SmallMapViewport.h"
#include "MexUpgrade.h"
#define __stdcall
using BOOL = int;
using DWORD = unsigned;
constexpr int TAInGame = 3, DD_OK = 0;
constexpr DWORD DDLOCK_WAIT = 1, DDLOCK_SURFACEMEMORYPTR = 2;
struct RECT { long left, top, right, bottom; };
struct POINT { long x, y; };
struct _Position_Dword { unsigned short x_=0,X=0,z_=0,Z=0,y_=0,Y=0; };
using Position_Dword = _Position_Dword;
struct _OFFSCREEN {
    int Width=100, Height=80, lPitch=112;
    void* lpSurface=nullptr;
    RECT ScreenRect={2,2,97,77};
};
using OFFSCREEN = _OFFSCREEN;
struct Panel { int xpos=0,ypos=0,width=0,height=0; };
struct GUIMEM { GUIMEM* per_active=nullptr; Panel* ControlsAry=nullptr; };
struct PlayerInfoStruct { unsigned char PlayerLogoColor=0; };
struct Player { PlayerInfoStruct* PlayerInfo=nullptr; };
struct UnitDefStruct { short FootX=2,FootY=2; };
struct TAdynmemStruct {
    int GameTime=0, LocalHumanPlayer_PlayerID=0;
    unsigned UNITINFOCount=4;
    UnitDefStruct* UnitDef=nullptr;
    RECT GameSreen_Rect={0,0,99,79};
    POINT CurtMousePostion={40,40};
    int EyeBallMapXPos=0,EyeBallMapYPos=0,MapSizeX=1024,MapSizeY=1024;
    int FeatureMapSizeX=10,FeatureMapSizeY=16;
    struct Desktop { GUIMEM* TheActive_GUIMEM=nullptr; } desktopGUI;
    Player Players[10];
    // Detect accidental borrowing/mutating the native build cursor state.
    unsigned PrepareOrder_Type=0x11223344,BuildUnitID=77,BuildSpotState=19;
    unsigned CircleSelect_Pos1TAx=17,CircleSelect_Pos1TAy=29,CircleSelect_Pos2TAx=37,CircleSelect_Pos2TAy=43;
} world, otherWorld;
TAdynmemStruct* currentWorld=&world;
TAdynmemStruct** TAmainStruct_PtrPtr=&currentWorld;
TAdynmemStruct* GetTA() { return currentWorld; }
struct Shared { int TAProgress=TAInGame; bool PlayingDemo=false; } shared;
Shared* DataShare=&shared;
bool dialogVisible=false;
RECT dialogRect={20,20,60,60};
struct Dialog { bool IsShow(RECT* rect) { *rect=dialogRect;return dialogVisible; } } dialog;
struct CTAHook { void DrawBuildOverlays() {} } nativeOverlays;
RECT incomeRect={0,0,-1,-1};
struct CIncome {
    bool IsPointOver(int x,int y) { return x>=incomeRect.left&&x<incomeRect.right&&y>=incomeRect.top&&y<incomeRect.bottom; }
} income;
struct Local { void* Dialog=&dialog; void* TAHook=&nativeOverlays; void* Income=&income; } local;
Local* LocalShare=&local;
namespace TeamColorNanolathe {
    bool IsEnabled() { return false; }
    unsigned char MapNanoframeColor(unsigned char, unsigned char ramp) { return ramp; }
}
enum class BuildGhostPreviewStyle { Disabled, Wireframe, Fill };
BuildGhostPreviewStyle style=BuildGhostPreviewStyle::Fill;
BuildGhostPreviewStyle GetBuildGhostPreviewStyle() { return style; }
int plans=0,cacheReads=0,normalGhosts=0,feedbackCalls=0,clearCalls=0;
unsigned diagnosticClock=2000;
unsigned GetTickCount() { return diagnosticClock; }
std::vector<std::string> diagnostics;
struct IDDrawSurface {
    static void OutptFmtTxt(const char* format,...) {
        char text[1024];va_list args;va_start(args,format);
        std::vsnprintf(text,sizeof(text),format,args);va_end(args);
        diagnostics.emplace_back(text);
    }
};
bool eligible=true,haveModel=true;
MexUpgrade::Preview requested={1,40,40,0,true};
namespace MexUpgrade {
    void ClearPreview() { ++clearCalls; }
    bool GetPreview(TAdynmemStruct* ta, Preview& out) {
        assert(ta==currentWorld); ++plans; out=requested; return eligible;
    }
    void DrawFeedback(TAdynmemStruct*,_OFFSCREEN*) { ++feedbackCalls; }
}
struct MegaMapControl {
    TAdynmemStruct* TAmainStruct_Ptr=&world;
    RECT MegaMapScreen={10,10,74,74};
    bool visible=false,inMap=true;
    int PubCursorX=40,PubCursorY=40;
    bool IsBliting() { return visible; }
    bool IsInMap() { return inMap; }
    void TAPos2ScreenPos(POINT* p,unsigned x,unsigned y,unsigned z) {
        p->x=x/2; p->y=(static_cast<int>(y)-static_cast<int>(z)/2)/2;
    }
    bool CheckInControl(int x,int y) { return x>=10&&x<74&&y>=10&&y<74; }
    bool CheckInMap(int x,int y) { return CheckInControl(x,y); }
#if MEX_UPGRADE_ENABLE
    bool CursorScreenPoint(POINT*,RECT*,const Position_Dword&);
#endif
} control;
struct Mini { MegaMapControl* Controler=&control; } mini;
struct Expanded { Mini* myMinimap=&mini; } expanded;
Expanded* GUIExpander=&expanded;
struct CBuildGhost {
    struct Frame { unsigned short Width=8,Height=8; short HotspotX=4,HotspotY=4; unsigned char ColorKey=9; };
    struct NanoframeSprite3D {
        Frame frame;
        std::vector<unsigned char> pixels,edgePixels,zCoord;
    } sprite;
    CBuildGhost() {
        sprite.pixels.assign(64,77); sprite.edgePixels.assign(64,9); sprite.zCoord.assign(64,100);
        for(int y=0;y<8;++y)for(int x=0;x<8;++x)
            if(x==0||y==0||x==7||y==7)sprite.edgePixels[y*8+x]=77;
    }
    static CBuildGhost* GetInstance() { static CBuildGhost ghost; return &ghost; }
    const NanoframeSprite3D* GetNanoframeSprite3D(unsigned id,int rotation) {
        assert(id==1&&rotation==0); ++cacheReads; return haveModel?&sprite:nullptr;
    }
    void RenderNanoframeGhost() { ++normalGhosts; }
#if MEX_UPGRADE_ENABLE
    void RenderMexUpgradePreview(OFFSCREEN*,bool=false);
#endif
};
struct Registers { std::uintptr_t Esp; };
using PInlineX86StackBuffer=Registers*;
bool g_previewDisabled=false;
std::vector<int> operations;
struct DDSURFACEDESC {
    struct Format { unsigned dwRGBBitCount=8; } ddpfPixelFormat;
    unsigned dwWidth=100,dwHeight=80;
    int lPitch=112;
    void* lpSurface=nullptr;
};
#define DDRAW_INIT_STRUCT(value) value=DDSURFACEDESC()
struct Surface {
    std::vector<unsigned char> pixels=std::vector<unsigned char>(112*80,50);
    int locks=0,unlocks=0; DWORD flags=0;
    bool busy=false; unsigned bitCount=8;
    std::function<void()> onLock;
    int IsLost() { return DD_OK; }
    void Restore() { assert(false); }
    int Lock(void*,DDSURFACEDESC* desc,DWORD f,void*) {
        ++locks; flags=f; if(busy&&!(flags&DDLOCK_WAIT))return -1;
        desc->lpSurface=pixels.data();desc->ddpfPixelFormat.dwRGBBitCount=bitCount;
        if(onLock)onLock();
        return DD_OK;
    }
    void Unlock(void*) { ++unlocks; operations.push_back(4); }
};
using LPDIRECTDRAWSURFACE=Surface*;
struct MegamapTAStuff {
    void BlitTAGameStuff(LPDIRECTDRAWSURFACE,BOOL,BOOL);
    void LockBlit_TA(void*,unsigned,unsigned,int) { operations.push_back(1); }
    void LockBlit_MEGA(void*,unsigned,unsigned,int) { operations.push_back(2); }
};
void Reset() {
    world=TAdynmemStruct();currentWorld=&world; control.TAmainStruct_Ptr=&world;
    static UnitDefStruct defs[4];world.UnitDef=defs;
    shared=Shared();DataShare=&shared;LocalShare=&local;GUIExpander=&expanded;
    control.visible=false;control.inMap=true;control.PubCursorX=control.PubCursorY=40;dialogVisible=false;dialogRect={20,20,60,60};incomeRect={0,0,-1,-1};
    style=BuildGhostPreviewStyle::Fill;requested={1,40,40,0,true};eligible=true;haveModel=true;
    plans=cacheReads=normalGhosts=feedbackCalls=clearCalls=0;g_previewDisabled=false;operations.clear();diagnosticClock+=2000;diagnostics.clear();
}
'''

TESTS = r'''
int main() {
    Reset();
#if MEX_UPGRADE_ENABLE
    constexpr int pitch=112,height=80,guard=32;
    std::vector<unsigned char> storage(guard+pitch*height+guard,199);
    auto* pixels=storage.data()+guard;
    OFFSCREEN off;off.lpSurface=pixels;
    const auto clear=[&]{std::fill(pixels,pixels+pitch*height,50);};
    const auto count=[&]{return std::count_if(pixels,pixels+pitch*height,[](unsigned char c){return c!=50;});};
    clear();TAdynmemStruct before=world;
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(pixels[24*pitch+24]==234&&pixels[40*pitch+40]>=0xA0&&pixels[40*pitch+40]<=0xAF);
    assert(cacheReads==1&&plans==1&&std::memcmp(&before,&world,sizeof(world))==0);
    const auto first=pixels[40*pitch+40];world.GameTime=10;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(pixels[40*pitch+40]!=first);
    requested.valid=false;clear();CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(pixels[40*pitch+40]==211&&pixels[24*pitch+24]==214);
    requested.valid=true;style=BuildGhostPreviewStyle::Wireframe;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);assert(pixels[40*pitch+40]==50);
    style=BuildGhostPreviewStyle::Disabled;clear();const int cached=cacheReads;
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(pixels[24*pitch+24]==234&&pixels[40*pitch+40]==50&&cacheReads==cached);
    style=BuildGhostPreviewStyle::Fill;haveModel=false;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);assert(pixels[24*pitch+24]==234);
    haveModel=true;requested.x=2;requested.y=2;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    for(int y=0;y<height;++y)for(int x=0;x<pitch;++x)
        if(x<2||x>97||y<2||y>77)assert(pixels[y*pitch+x]==50);
    for(int i=0;i<guard;++i)assert(storage[i]==199&&storage[guard+pitch*height+i]==199);
    requested={1,40,40,0,true};world.EyeBallMapXPos=10;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);assert(pixels[40*pitch+30]!=50);
    world.EyeBallMapXPos=0;requested.z=12;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);assert(pixels[34*pitch+40]!=50);
    requested.z=0;
    for(int gate=0;gate<9;++gate) {
        Reset();clear();GUIMEM previous,popup;Panel panel={20,20,40,40};popup.per_active=&previous;popup.ControlsAry=&panel;
        switch(gate){
          case 0:shared.TAProgress=1;break;
          case 1:shared.PlayingDemo=true;break;
          case 2:eligible=false;break;
          case 3:dialogVisible=true;break;
          case 4:world.desktopGUI.TheActive_GUIMEM=&popup;break;
          case 5:world.CurtMousePostion.x=101;break;
          case 6:requested.type=99;break;
          case 7:off.lPitch=0;break;
          case 8:incomeRect={20,20,60,60};break;
        }
        CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);assert(count()==0);off.lPitch=pitch;
    }
    // Real selected-constructor GUI layers can link a previous orders panel.
    // A populated left sidebar must not suppress hover previews on the map.
    Reset();
    std::vector<unsigned char> widePixels(272*96,50);
    OFFSCREEN wide;wide.Width=256;wide.Height=96;wide.lPitch=272;
    wide.lpSurface=widePixels.data();wide.ScreenRect={0,0,255,95};
    world.GameSreen_Rect={128,0,255,95};world.CurtMousePostion={168,40};
    GUIMEM previous,sidebar;Panel sidebarPanel={0,0,128,96};
    sidebar.per_active=&previous;sidebar.ControlsAry=&sidebarPanel;world.desktopGUI.TheActive_GUIMEM=&sidebar;
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&wide);
    assert(widePixels[40*272+168]!=50&&widePixels[24*272+152]==234&&clearCalls==0&&plans==1);
    for(int y=0;y<96;++y)for(int x=0;x<128;++x)assert(widePixels[y*272+x]==50);
    assert(!diagnostics.empty()&&diagnostics.back().find("state=drawn")!=std::string::npos);
    assert(diagnostics.back().find("pixels=")!=std::string::npos&&diagnostics.back().find("writes=")!=std::string::npos);
    const size_t logged=diagnostics.size();
    for(int i=0;i<50;++i)CBuildGhost::GetInstance()->RenderMexUpgradePreview(&wide);
    assert(diagnostics.size()==logged); // A stable hover never logs each frame.
    // A popup overlapping only part of the model excludes only those pixels.
    Reset();clear();Panel popupPanel={36,36,4,8};GUIMEM popup;
    popup.per_active=&previous;popup.ControlsAry=&popupPanel;world.desktopGUI.TheActive_GUIMEM=&popup;
    world.CurtMousePostion={50,50};CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(pixels[40*pitch+40]!=50&&pixels[40*pitch+38]==50&&clearCalls==0);
    for(int y=36;y<44;++y)for(int x=36;x<40;++x)assert(pixels[y*pitch+x]==50);
    clear();world.CurtMousePostion={38,40};CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(count()==0&&clearCalls==1);
    Reset();clear();dialogVisible=true;dialogRect={36,36,39,43};world.CurtMousePostion={50,50};
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);
    assert(pixels[40*pitch+40]!=50&&pixels[40*pitch+38]==50&&clearCalls==0);
    Reset();clear();Registers registers={reinterpret_cast<std::uintptr_t>(&off)-0x34};
    assert(BuildRectAfterHookProc(&registers)==0);
    assert(feedbackCalls==1&&normalGhosts==1&&pixels[40*pitch+40]!=50);
#if USEMEGAMAP
    Reset();control.visible=true;clear();
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off);assert(count()==0&&clearCalls==0);
    CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off,true);
    assert(pixels[22*pitch+22]==234&&pixels[30*pitch+30]!=50);
    // Megamap input consumes WM_MOUSEMOVE; native coordinates may still point
    // into the previous sidebar even though its live pointer is over the map.
    Panel staleSidebarPanel={0,0,10,80};GUIMEM staleSidebar;
    staleSidebar.per_active=&previous;staleSidebar.ControlsAry=&staleSidebarPanel;
    world.desktopGUI.TheActive_GUIMEM=&staleSidebar;world.CurtMousePostion={0,0};
    clear();CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off,true);
    assert(pixels[30*pitch+30]!=50&&clearCalls==0);
    control.PubCursorX=-1;clear();CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off,true);
    assert(count()==0&&clearCalls==1);
    control.PubCursorX=40;clearCalls=0;world.desktopGUI.TheActive_GUIMEM=nullptr;
    // Anisotropic map extent controls projection scale, not normal camera zoom.
    world.FeatureMapSizeY=24;clear();CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off,true);
    assert(pixels[26*pitch+22]==234);world.FeatureMapSizeY=16;
    control.inMap=false;clear();CBuildGhost::GetInstance()->RenderMexUpgradePreview(&off,true);assert(count()==0);
    control.inMap=true;
    MegamapTAStuff mega; Surface native;
    mega.BlitTAGameStuff(&native,0,0);
    assert(native.locks==1&&native.unlocks==1&&!(native.flags&DDLOCK_WAIT));
    assert(native.pixels[30*pitch+30]!=50);
    Surface busy;busy.busy=true;mega.BlitTAGameStuff(&busy,0,0);
    assert(busy.locks==1&&busy.unlocks==0&&!(busy.flags&DDLOCK_WAIT));
    Surface stale;stale.onLock=[] { eligible=false; };mega.BlitTAGameStuff(&stale,1,1);
    assert(stale.locks==1&&stale.unlocks==1&&std::all_of(stale.pixels.begin(),stale.pixels.end(),[](unsigned char c){return c==50;}));
    eligible=true;Surface changed;changed.onLock=[] {currentWorld=&otherWorld;};mega.BlitTAGameStuff(&changed,1,0);
    assert(std::all_of(changed.pixels.begin(),changed.pixels.end(),[](unsigned char c){return c==50;}));currentWorld=&world;
    Surface rgb;rgb.bitCount=32;mega.BlitTAGameStuff(&rgb,1,0);
    assert(std::all_of(rgb.pixels.begin(),rgb.pixels.end(),[](unsigned char c){return c==50;}));
    eligible=false;Surface empty;mega.BlitTAGameStuff(&empty,0,0);assert(empty.locks==0);
    eligible=true;Surface sharedSurface;operations.clear();mega.BlitTAGameStuff(&sharedSurface,1,1);
    assert(sharedSurface.locks==1&&sharedSurface.unlocks==1&&(sharedSurface.flags&DDLOCK_WAIT));
    assert(operations.front()==1&&operations[1]==2&&operations.back()==4);
#endif
#else
    OFFSCREEN off;Registers registers={reinterpret_cast<std::uintptr_t>(&off)-0x34};
    BuildRectAfterHookProc(&registers);assert(plans==0&&cacheReads==0&&feedbackCalls==0&&normalGhosts==1);
#endif
    std::cout<<"Mex preview production renderer, projections, guards and compositor passed\n";
}
'''

with tempfile.TemporaryDirectory(prefix='mex-upgrade-preview-') as directory:
    directory=Path(directory)
    cpp=directory/'preview.cpp'
    cpp.write_text(STUBS+'\n'+projection+'\n'+renderer+'\n'+hook+'\n'+compositor+'\n'+TESTS)
    for mex,mega in [(0,0),(0,1),(1,0),(1,1)]:
        output=directory/f'preview-{mex}-{mega}'
        command=shlex.split(os.environ.get('CXX','g++'))+[
            '-std=c++14','-Wall','-Wextra','-Werror','-pedantic',
            '-fsanitize=address,undefined','-fno-omit-frame-pointer','-g',
            f'-DMEX_UPGRADE_ENABLE={mex}',f'-DUSEMEGAMAP={mega}',
            '-I',str(DDRAW),str(cpp),'-o',str(output)]
        subprocess.run(command,check=True)
        subprocess.run([str(output)],check=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0'))
print('Verified mex preview disabled/enabled, both maps and isolated extractor builds')
