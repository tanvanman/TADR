#include "config.h"
#if HARDWARE_RENDERER_ENABLE
// Developer-only diagnostic logging (periodic stall/motion counters).
// Defaults to 0 so shipped configs emit only concise startup/fallback logs.
#ifndef TDRAW_MODEL_DIAGNOSTIC_LOG
#define TDRAW_MODEL_DIAGNOSTIC_LOG 0
#endif
#define NOMINMAX
#include "DisplayBackend/FrontendWinApi.h"
#include "ModelRenderer.h"
#include "ModelCapture.h"
#include "ModelOptions.h"
#include "NativeStockDraws.h"
#include "NativeDrawGate.h"
#include "NativeModelDispatch.h"
#include "NativeGafDispatch.h"
#include "NativeSolidRectDispatch.h"
#include "NativeShadowPolicy.h"
#include "NativeShadowCut.h"
#include "ModelReplayState.h"
#include "PostSimulationScene.h"
#include "hook/hook.h"
#ifndef TADR_MODEL_TEST
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "TAConfig.h"
#include "TABugFix.h"
#include "EngineLimits.h"
#include "FastParticles.h"
#include "FastProjectiles.h"
#include "GameTickHook.h"
#if TRANSPORT_ANIMATIONS_ENABLE
#include "TransportAnimations.h"
#endif
#if FACTORY_EXIT_DEPTH_ENABLE
#include "FactoryExitDepth.h"
#endif
#else
#include "../../tools/model-test-host.h"
// Keep the production observer in the standalone tests without the DLL/UI host.
struct ModelTestLog
{
    static void OutptTxt(const char*,bool=true){}
    static void OutptFmtTxt(const char*,...){}
};
using IDDrawSurface=ModelTestLog;
#endif
#include <memory>
#include <vector>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <map>
#include <unordered_map>
#include <string>
#include <cmath>
#include <intrin.h>
#include <mmsystem.h>

namespace
{
    enum Stage { Commit=100,CommitDone,Keyed,Tinted,Compose,DisplayCopy,DisplayCopied,PieceBegin,PieceEnd,Raster,BuildPicture,NanoBegin,NanoEnd,ShadowCache,EffectModel,LightGaf,SelectionLine,ShadowCut,RemappedGaf,OpaqueGaf,GrayGaf,DitherGaf,GrayRect,DitherRect,OpaqueFillRect,QueuedPolygon,EarlySubject,ExplosionSprites,SceneInputs,SceneVisitFirst,SceneVisitSecond,FlareSprites,FireSprites,SmokeSprites,UnmaskedSmokeSprites,SimulationStart,SimulationEnd,GroundPass,EffectsPass,AirPass,OverlaysPass };
    struct Site {DWORD address;BYTE bytes[8];unsigned size;int kind;};
    const Site sites[]={
        {0x459200,{0x83,0xEC,0x20,0x53,0x55},5,Commit},
        {0x45894D,{0xFF,0x47,0x04,0x5F,0x5E},5,CommitDone},
        {0x4B7F90,{0x81,0xEC,0x94,0,0,0},6,Keyed},
        {0x4B8500,{0x81,0xEC,0x94,0,0,0},6,Tinted},
        {0x468D55,{0xE8,0x16,0x97,0x05,0},5,Compose},
        {0x4C6553,{0xE8,0x88,0x56,0,0},5,DisplayCopy},
        {0x4C6558,{0x8B,0x86,0xCE,0x01,0,0},6,DisplayCopied},
        {0x4B8150,{0x81,0xEC,0x94,0,0,0},6,OpaqueGaf},
        {0x4B8310,{0x81,0xEC,0x94,0,0,0},6,RemappedGaf},
        {0x4B86E0,{0x81,0xEC,0x94,0,0,0},6,GrayGaf},
        {0x4B88D0,{0x83,0xEC,0x60,0x53,0x55},5,DitherGaf},
        {0x4B8EC0,{0x81,0xEC,0x94,0,0,0},6,LightGaf},
        {0x4BE950,{0x83,0xEC,0x30,0x56,0x8B,0x74,0x24,0x38},8,SelectionLine},
        {0x4B9D70,{0x53,0x55,0x56,0x8B,0x74,0x24,0x10},7,ShadowCut},
        {0x4BF4D0,{0x83,0xEC,0x40,0x53,0x55},5,NativeStockDraws::Rect},
        {0x4BF6F0,{0x83,0xEC,0x40,0x8B,0x44,0x24,0x48},7,NativeStockDraws::SolidRect},
        {0x4BFE10,{0x83,0xEC,0x40,0x8B,0x44,0x24,0x48},7,GrayRect},
        {0x4BFF20,{0x83,0xEC,0x40,0x53,0x8B,0x5C,0x24,0x48},8,DitherRect},
        {0x4CCDEA,{0x55,0x8B,0xEC,0x56,0x57},5,OpaqueFillRect},
        {0x4CC7AB,{0x55,0x8B,0xEC,0x83,0xC4,0xF4},6,NativeStockDraws::Line},
        {0x4CCF60,{0x55,0x8B,0xEC,0x83,0xC4,0xF0},6,NativeStockDraws::Font},
        {0x4C0070,{0x83,0xEC,0x40,0x8B,0x44,0x24,0x48},7,NativeStockDraws::Circle},
        {0x4C01A0,{0x83,0xEC,0x40,0x8B,0x44,0x24,0x48},7,NativeStockDraws::Circle},
        {0x4CBBE0,{0x55,0x8B,0xEC,0x83,0xC4,0xE4},6,NativeStockDraws::Copy},
        {0x4CBEF1,{0x55,0x8B,0xEC,0x56,0x57},5,NativeStockDraws::Tile},
        {0x4C0310,{0x8B,0x44,0x24,0x10,0x8B,0x4C,0x24,0x0C},8,QueuedPolygon},
        {0x4C7580,{0xB8,0x8C,0x7D,0,0},5,NativeStockDraws::TexturedQuad},
        {0x471F90,{0xA1,0xE8,0x1D,0x51,0},5,NativeStockDraws::Particles},
        {0x4584B4,{0xE8,0x17,0,0,0},5,PieceBegin},
        {0x4584B9,{0x8B,0x44,0x24,0x1C,0x83,0xEE,0x36},7,PieceEnd},
        {0x458997,{0xE8,0x34,0xFB,0xFF,0xFF},5,PieceBegin},
        {0x45899C,{0x8B,0x44,0x24,0x14,0x83,0xEE,0x36},7,PieceEnd},
        {0x4593FF,{0xE8,0xCC,0xF0,0xFF,0xFF},5,PieceBegin},
        {0x459404,{0x8B,0x44,0x24,0x34,0x83,0xEE,0x36},7,PieceEnd},
        {0x459476,{0xE8,0x55,0xF0,0xFF,0xFF},5,PieceBegin},
        {0x45947B,{0x8B,0x44,0x24,0x34,0x83,0xEE,0x36},7,PieceEnd},
        {0x459830,{0xB8,0x04,0x5F,0,0},5,Raster},
        {0x459C70,{0xB8,0xD4,0x59,0x01,0},5,Raster},
        {0x4586A0,{0x83,0xEC,0x0C,0x8D,0x44,0x24,0x08},7,BuildPicture},
        {0x45A790,{0x83,0xEC,0x0C,0x8D,0x44,0x24,0x08},7,ShadowCache},
        {0x46BAE0,{0x51,0x8B,0x44,0x24,0x10},5,EffectModel}
    };
    const Site bodyCalls[]={
        {0x4593A4,{0xE8,0xE7,0xEB,0x05,0},5,Keyed},
        {0x4597AB,{0xE8,0xE0,0xE7,0x05,0},5,Keyed},
        {0x4593BA,{0xE8,0x41,0xF1,0x05,0},5,Tinted},
        {0x4597D3,{0xE8,0x28,0xED,0x05,0},5,Tinted},
        {0x4581E0,{0x83,0xEC,0x10,0x8B,0x54,0x24,0x24},7,Raster},
        {0x4582FE,{0xC2,0x18,0},3,Raster},
        {0x46BC59,{0xC2,0x10,0},3,EffectModel},
        {0x473B1D,{0xE8,0xCE,0xBB,0x04,0},5,NanoBegin},
        {0x473B22,{0x5F,0x5E,0x5D,0x5B,0x83,0xC4,0x14},7,NanoEnd},
        {0x485070,{0x8B,0x4C,0x24,0x04,0x53,0x55,0x56},7,ShadowCache},
        {0x485133,{0xC2,0x04,0},3,ShadowCache},
        {0x48513D,{0xC2,0x04,0},3,ShadowCache},
        {0x45A510,{0x83,0xEC,0x0C,0x8B,0x44,0x24,0x1C},7,ShadowCache},
        {0x45A60B,{0xC2,0x14,0},3,ShadowCache},
        {0x45A84E,{0xE8,0x1D,0xF5,0x05,0},5,ShadowCut}
    }; // Additional read-only guards, not new hooks.
    const Site outlineCallerSite={0x46A5FB,{0xE8,0x50,0xD4,0xFF,0xFF},5,SelectionLine};
    const Site earlySubjectSite={0x45AE73,{0xE8,0x98,0xD9,0xFF,0xFF},5,EarlySubject};
    const Site earlySubjectReturn={0x45AE78,{0x5D,0x5E,0x5F,0x5B,0x59,0xC2,0x08,0x00},8,EarlySubject};
    const Site explosionSpriteSite={0x420B46,{0x89,0x4C,0x24,0x10,0x89,0x74,0x24,0x14},8,ExplosionSprites};
    const Site sceneSites[]={
        {0x469745,{0x8B,0x57,0x54,0x83,0xC0,0xF0},6,SceneInputs},
        {0x469A00,{0xE8,0x1B,0x12,0xFF,0xFF},5,SceneVisitFirst},
        {0x469BA3,{0xE8,0x78,0x10,0xFF,0xFF},5,SceneVisitSecond}
    };
    const Site inPlayDraw={0x4969CD,{0xE8,0x1E,0x23,0xFD,0xFF},5,SceneInputs};
    const Site simulationSites[]={
        {0x49692D,{0xA1,0xE8,0x1D,0x51,0x00},5,SimulationStart},
        {0x496943,{0x8B,0x15,0xE8,0x1D,0x51,0x00},6,SimulationEnd}
    };
    const Site simulationCall={0x49693E,{0xE8,0x4D,0xEB,0xFF,0xFF},5,SimulationStart};
    const Site worldTimingSites[]={
        {0x469842,{0x8D,0x44,0x24,0x34,0x6A,0x00},6,GroundPass},
        {0x469AF6,{0x8D,0x54,0x24,0x34,0x6A,0x05},6,EffectsPass},
        {0x469B3D,{0x8B,0x47,0x54,0x85,0xC0},5,AirPass},
        {0x469BD0,{0x8D,0x4C,0x24,0x34,0x6A,0x08},6,OverlaysPass}
    };
    struct ParticleFamily
    {
        Site site;
        DWORD vtable;
        unsigned length;
        uint64_t hash;
        unsigned stride,frameOffset;
        bool fog;
    };
#ifndef TADR_MODEL_TEST
    constexpr unsigned SmokeSpriteStride=sizeof(SmokeGraphics);
    constexpr unsigned SmokeSpriteFrameOff=offsetof(SmokeGraphics,frame);
    static_assert(sizeof(SmokeGraphics)==0x20,"SmokeGraphics stride");
    static_assert(offsetof(SmokeGraphics,frame)==0x14,"SmokeGraphics.frame offset");
#else
    constexpr unsigned SmokeSpriteStride=0x20;
    constexpr unsigned SmokeSpriteFrameOff=0x14;
#endif
    const ParticleFamily spriteFamilies[]={
        {{0x472E30,{0x56,0x57,0x8B,0xF9,0x8B,0x77,0x10},7,FlareSprites},0x4FD588,0x40,0xdd7f39e16ed9f155ull,0x34,0x2C,true},
        {{0x4730F0,{0x56,0x57,0x8B,0xF9,0x8B,0x77,0x10},7,FireSprites},0x4FD5D8,0x40,0x2baffefb35066734ull,0x3C,0x2C,true},
        {{0x475470,{0x83,0xEC,0x18,0x8B,0x41,0x10},6,SmokeSprites},0x4FD618,0x18e,0xbc9b7e37af73d3d3ull,SmokeSpriteStride,SmokeSpriteFrameOff,true},
        {{0x475700,{0x56,0x57,0x8B,0xF9,0x8B,0x77,0x10},7,UnmaskedSmokeSprites},0x4FD638,0x6c,0x5fa2fe64182331b9ull,SmokeSpriteStride,SmokeSpriteFrameOff,false}
    };
    constexpr unsigned SpriteFamilyCount=sizeof(spriteFamilies)/sizeof(spriteFamilies[0]);
    bool outlineFrameCertified=false;
    struct Hook
    {
        std::unique_ptr<InlineSingleHook> observer;
        std::unique_ptr<SingleHook> entry;
        BYTE* gate=nullptr;BYTE* gafGate=nullptr;BYTE* rectGate=nullptr;BYTE* gafFastGate=nullptr;BYTE* particleGate=nullptr;BYTE jump[5]={0xE9};
        ~Hook(){entry.reset();observer.reset();if(gate)VirtualFree(gate,0,MEM_RELEASE);if(gafGate)VirtualFree(gafGate,0,MEM_RELEASE);if(rectGate)VirtualFree(rectGate,0,MEM_RELEASE);if(gafFastGate)VirtualFree(gafFastGate,0,MEM_RELEASE);if(particleGate)VirtualFree(particleGate,0,MEM_RELEASE);}
    };
    std::vector<std::unique_ptr<Hook>> hooks;const Hook* copyGafHook=nullptr;volatile LONG armed=0,game=0;bool enabled=true;volatile LONG viewportCovered=0;volatile LONG screenshotCpuFrame=0;
    DWORD gameThread=0;const BYTE* pending=nullptr;
    bool directPosePackets=false;
    bool simulationUnitSweeps=false;
    bool chainedOnTransportAnimations=false;
    unsigned certifiedParticleMethods=0;
    bool certifiedBlastMethod=false;
    char pendingType[64]={};
    namespace EngineOff
    {
#ifndef TADR_MODEL_TEST
        constexpr size_t UnitStride          = sizeof(UnitStruct);
        constexpr size_t PlayerStride        = sizeof(PlayerStruct);
        constexpr size_t ParticleLayerStride = sizeof(ParticleLayerStruct);

        constexpr size_t MainPlayers         = offsetof(TAdynmemStruct, Players);
        constexpr size_t MainLocalPlayer     = offsetof(TAdynmemStruct, LocalHumanPlayer_PlayerID);
        constexpr size_t MainSightPlayer     = offsetof(TAdynmemStruct, LOS_Sight_PlayerID);
        constexpr size_t MainFeatureRows     = offsetof(TAdynmemStruct, FeatureMapSizeY);
        constexpr size_t MainDrawRowWidth    = offsetof(TAdynmemStruct, DrawRowWidth);
        constexpr size_t MainDrawRows        = offsetof(TAdynmemStruct, DrawRows);
        constexpr size_t MainMappedMemory    = offsetof(TAdynmemStruct, MAPPED_MEMORY_p);
        constexpr size_t MainSeaLevel        = offsetof(TAdynmemStruct, SeaLevel);
        constexpr size_t MainMapDebugMode    = offsetof(TAdynmemStruct, mapDebugMode);
        constexpr size_t MainLosType         = offsetof(TAdynmemStruct, LosType);
        constexpr size_t MainCameraToUnit    = offsetof(TAdynmemStruct, CameraToUnit);
        constexpr size_t MainCameraToProj    = offsetof(TAdynmemStruct, CameraToProjectile);
        constexpr size_t MainCameraX         = offsetof(TAdynmemStruct, EyeBallMapXPos);
        constexpr size_t MainCameraY         = offsetof(TAdynmemStruct, EyeBallMapYPos);
        constexpr size_t MainCameraHold      = offsetof(TAdynmemStruct, CameraHold);
        constexpr size_t MainUnitArraySlots  = offsetof(TAdynmemStruct, UnitArraySlots);
        constexpr size_t MainUnitsBegin      = offsetof(TAdynmemStruct, BeginUnitsArray_p);
        constexpr size_t MainUnitsEnd        = offsetof(TAdynmemStruct, EndOfUnitsArray_p);
        constexpr size_t MainHotUnits        = offsetof(TAdynmemStruct, HotUnits);
        constexpr size_t MainNumHotUnits     = offsetof(TAdynmemStruct, NumHotUnits);
        constexpr size_t MainModelMapBuffer  = offsetof(TAdynmemStruct, ModelMapBuffer);
        constexpr size_t MainModelCorners    = offsetof(TAdynmemStruct, ModelCorners);
        constexpr size_t MainWorldPalette    = offsetof(TAdynmemStruct, WorldPalette);
        constexpr size_t MainNumExplosions   = offsetof(TAdynmemStruct, NumExplosions);
        constexpr size_t MainGameScreenRect  = offsetof(TAdynmemStruct, GameSreen_Rect);
        constexpr size_t MainPlayerUnitCap   = offsetof(TAdynmemStruct, PlayerUnitsNumber_Skim);
        constexpr size_t MainGameOptionMask  = offsetof(TAdynmemStruct, GameOptionMask);
        constexpr size_t MainDeltaTime       = offsetof(TAdynmemStruct, DeltaTime);
        constexpr size_t MainGameTime        = offsetof(TAdynmemStruct, GameTime);
        constexpr size_t MainParticleLayers  = offsetof(TAdynmemStruct, ParticleLayers);

        constexpr size_t PlayerLosMemory     = offsetof(PlayerStruct, LOS_MEMORY_p);
        constexpr size_t PlayerLosWidth      = offsetof(PlayerStruct, LOS_Tilewidth);
        constexpr size_t PlayerLosHeight     = offsetof(PlayerStruct, LOS_Tileheight);
        constexpr size_t PlayerUnitsNumber   = offsetof(PlayerStruct, UnitsNumber);

        constexpr size_t ProgramDisplayFlags = offsetof(TAProgramStruct, IsFullScreen_mask);

        constexpr size_t UnitTurn            = offsetof(UnitStruct, Turn);
        constexpr size_t UnitPos             = offsetof(UnitStruct, XPos__);
        constexpr size_t UnitAltitude        = offsetof(UnitStruct, ZPos__);
        constexpr size_t UnitFeetZ           = offsetof(UnitStruct, YPos);
        constexpr size_t UnitTransporter     = offsetof(UnitStruct, TransporterUnit_p);
        constexpr size_t UnitFirstCargo      = offsetof(UnitStruct, FirstTransportedUnit_p);
        constexpr size_t UnitType            = offsetof(UnitStruct, UnitType);
        constexpr size_t UnitCobHandle       = offsetof(UnitStruct, UnkPTR2);
        constexpr size_t UnitObject3do       = offsetof(UnitStruct, Object3do);
        constexpr size_t UnitId              = offsetof(UnitStruct, UnitID);
        constexpr size_t UnitInGameIndex     = offsetof(UnitStruct, UnitInGameIndex);
        constexpr size_t UnitNanoframe       = offsetof(UnitStruct, Nanoframe);
        constexpr size_t UnitCloaked         = offsetof(UnitStruct, cIsCloaked);
        constexpr size_t UnitStateMask       = offsetof(UnitStruct, UnitSelected);

        constexpr size_t UnitDefName         = offsetof(UnitDefStruct, UnitName);
        constexpr size_t UnitDefTypeMask0    = offsetof(UnitDefStruct, UnitTypeMask_0);

        constexpr size_t ObjectTimeVisible   = offsetof(Object3doStruct, TimeVisible);
        constexpr size_t ObjectPoseChanged   = offsetof(Object3doStruct, PoseChanged);
        constexpr size_t ObjectOwner         = offsetof(Object3doStruct, ThisUnit);
        constexpr size_t ObjectBodyImage     = offsetof(Object3doStruct, BodyImage);
        constexpr size_t ObjectModelTurn     = offsetof(Object3doStruct, ModelTurn);

        constexpr size_t ContextScratch      = offsetof(ModelDrawContext, scratch);

        constexpr size_t ParticleSysFirst    = offsetof(ParticleSystemStruct, firstDraw);
        constexpr size_t ParticleLayerBegin  = offsetof(ParticleLayerStruct, begin);
        constexpr size_t GafSeqFramePtrs     = offsetof(FXGafStruct, FramePointers);
#else
        constexpr size_t UnitStride          = 0x118;
        constexpr size_t PlayerStride        = 0x14B;
        constexpr size_t ParticleLayerStride = 0x10;

        constexpr size_t MainPlayers         = 0x1B63;
        constexpr size_t MainLocalPlayer     = 0x2A42;
        constexpr size_t MainSightPlayer     = 0x2A43;
        constexpr size_t MainFeatureRows     = 0x14237;
        constexpr size_t MainDrawRowWidth    = 0x1424B;
        constexpr size_t MainDrawRows        = 0x1424F;
        constexpr size_t MainMappedMemory    = 0x14273;
        constexpr size_t MainSeaLevel        = 0x1427F;
        constexpr size_t MainMapDebugMode    = 0x14280;
        constexpr size_t MainLosType         = 0x14281;
        constexpr size_t MainCameraToUnit    = 0x142F3;
        constexpr size_t MainCameraToProj    = 0x142F7;
        constexpr size_t MainCameraX         = 0x1431F;
        constexpr size_t MainCameraY         = 0x14323;
        constexpr size_t MainCameraHold      = 0x1434B;
        constexpr size_t MainUnitArraySlots  = 0x14351;
        constexpr size_t MainUnitsBegin      = 0x14357;
        constexpr size_t MainUnitsEnd        = 0x1435B;
        constexpr size_t MainHotUnits        = 0x1435F;
        constexpr size_t MainNumHotUnits     = 0x14367;
        constexpr size_t MainModelMapBuffer  = 0x1437B;
        constexpr size_t MainModelCorners    = 0x14383;
        constexpr size_t MainWorldPalette    = 0x143A7;
        constexpr size_t MainNumExplosions   = 0x1491B;
        constexpr size_t MainGameScreenRect  = 0x37E27;
        constexpr size_t MainPlayerUnitCap   = 0x37EE6;
        constexpr size_t MainGameOptionMask  = 0x37F06;
        constexpr size_t MainDeltaTime       = 0x38A3B;
        constexpr size_t MainGameTime        = 0x38A47;
        constexpr size_t MainParticleLayers  = 0x38D77;

        constexpr size_t PlayerLosMemory     = 0x7C;
        constexpr size_t PlayerLosWidth      = 0x80;
        constexpr size_t PlayerLosHeight     = 0x84;
        constexpr size_t PlayerUnitsNumber   = 0x144;

        constexpr size_t ProgramDisplayFlags = 0xF0;

        constexpr size_t UnitTurn            = 0x64;
        constexpr size_t UnitPos             = 0x6A;
        constexpr size_t UnitAltitude        = 0x6E;
        constexpr size_t UnitFeetZ           = 0x74;
        constexpr size_t UnitTransporter     = 0x86;
        constexpr size_t UnitFirstCargo      = 0x8A;
        constexpr size_t UnitType            = 0x92;
        constexpr size_t UnitCobHandle       = 0x9A;
        constexpr size_t UnitObject3do       = 0x9E;
        constexpr size_t UnitId              = 0xA6;
        constexpr size_t UnitInGameIndex     = 0xA8;
        constexpr size_t UnitNanoframe       = 0x104;
        constexpr size_t UnitCloaked         = 0x10E;
        constexpr size_t UnitStateMask       = 0x110;

        constexpr size_t UnitDefName         = 0x20;
        constexpr size_t UnitDefTypeMask0    = 0x241;

        constexpr size_t ObjectTimeVisible   = 0x04;
        constexpr size_t ObjectPoseChanged   = 0x08;
        constexpr size_t ObjectOwner         = 0x0C;
        constexpr size_t ObjectBodyImage     = 0x10;
        constexpr size_t ObjectModelTurn     = 0x18;

        constexpr size_t ContextScratch      = 0x10;

        constexpr size_t ParticleSysFirst    = 0x10;
        constexpr size_t ParticleLayerBegin  = 0x04;
        constexpr size_t GafSeqFramePtrs     = 0x28;
#endif
    }
    inline const void* MainStructSlot()
    {
#ifndef TADR_MODEL_TEST
        return TAmainStruct_PtrPtr;
#else
        return reinterpret_cast<const void*>(0x511DE8);
#endif
    }
    inline const void* ProgramStructSlot()
    {
#ifndef TADR_MODEL_TEST
        return TAProgramStruct_PtrPtr;
#else
        return reinterpret_cast<const void*>(0x51FBD0);
#endif
    }
    constexpr unsigned UnitStride=EngineOff::UnitStride;
    std::shared_ptr<PostSimulationScene::Packet> sceneAudit;
    const BYTE* sceneUnits=nullptr;
    WORD sceneSlots=0;
    DWORD sceneAuditAt=0;
    volatile LONG sceneTrace=0;
#ifdef TADR_MODEL_TEST
    bool testNanoLegacyDispatch=false;
    bool testPostSimulationCapture=false;
#endif
    double fps=0;unsigned fpsFrames=0;LARGE_INTEGER fpsStart={};
#ifndef TADR_MODEL_TEST
    using Screen = OFFSCREEN;
#else
    struct Screen {int Width,Height,lPitch;BYTE* lpSurface;DWORD reserved[3];RECT ScreenRect;DWORD flags;};
    static_assert(offsetof(Screen,ScreenRect)==28,"retail OFFSCREEN");
#endif
    struct Deferred
    {
        const BYTE* object=nullptr;const void* identity=nullptr;void* renderer=nullptr;Screen target={};int camera[3]={};int color=0;
        std::vector<uintptr_t> owned;bool used=false;const void* bitmap=nullptr;const BYTE* bitmapPixels=nullptr;
        bool fromPoseOnly=false;
    };
    const void* SubjectIdentity(const void* object)
    {
#if TRANSPORT_ANIMATIONS_ENABLE && !defined(TADR_MODEL_TEST)
        return TransportAnimations::CanonicalObject(object);
#else
        return object;
#endif
    }
    void RecordOwned(Deferred& draw,const HardwareFrameBridge::Unit& unit)
    {
        draw.owned.clear();auto visit=[&](auto&& self,const HardwareFrameBridge::Unit& value)->void
        {draw.owned.push_back(value.identityToken);for(const auto& child:value.attached)self(self,*child.unit);};visit(visit,unit);
    }
    VisualMotion::History worldMotion;
    std::map<std::array<int32_t,3>,std::pair<uint64_t,std::shared_ptr<const VisualMotion::Track>>> outlineMotion;
    bool lastOutlineValid=false;
    std::array<int32_t,3> lastOutlineRelative={};
    std::shared_ptr<const VisualMotion::Track> lastOutlineMotion;
    std::vector<Deferred> deferred;size_t prepared=static_cast<size_t>(-1);volatile LONG replaying=0,alwaysObserve=1;bool shadowBlitSuppressed=false;
    std::map<std::string,std::string> captureReasons;
    void CaptureRefusal(const char* reason)
    {
        if(!pendingType[0])return;
        auto found=captureReasons.find(pendingType);
        if(found!=captureReasons.end() && found->second==reason)return;
        if(captureReasons.size()>=512)captureReasons.clear();
        captureReasons[pendingType]=reason;
        IDDrawSurface::OutptFmtTxt("[Models] stock %s: %s",pendingType,reason);
    }
    template<class T>bool Read(const void* base,size_t offset,T& value)
    {
#ifdef TADR_MODEL_TEST
        base=ModelTestHost::Address(base);
#endif
        __try{if(!base)return false;memcpy(&value,static_cast<const BYTE*>(base)+offset,sizeof(value));return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    struct SimModel
    {
        HardwareFrameBridge::Unit unit;
        const BYTE* owner=nullptr;
        WORD id=0;
        std::array<WORD,3> body={};
        unsigned width=0,height=0;
        int hotX=0,hotY=0;
        BYTE key=1;
        bool depth=false;
    };
    using HardwareFrameBridge::BattleDraw;
    using HardwareFrameBridge::BattleSpriteMode;
    using HardwareFrameBridge::BattlePass;
    struct SimSprite
    {
        BattleDraw image={};
        int worldX=0,worldY=0;
    };
    struct ParticleSpan {uintptr_t first=0,last=0;};
    struct SimParticleSystem
    {
        const void* identity=nullptr;
        unsigned family=0;
        ParticleSpan span;
        std::vector<SimSprite> sprites;
    };
    struct SimParticleBank
    {
        std::vector<const void*> order;
        bool complete=false;
    };
    struct SimBlast
    {
        std::array<int,3> position={};
        const BYTE *spriteSequence=nullptr,*flashSequence=nullptr;
        WORD spriteFrame=0,flashFrame=0;
        BattleDraw sprite={},flash={};
        const void* sourceModel=nullptr;
        std::array<WORD,3> angles={};
        std::shared_ptr<const HardwareFrameBridge::Unit> model;
    };
    struct SimRenderPacket
    {
        const BYTE* root=nullptr;
        DWORD tick=0;
        unsigned scale=0,scaleY=0;
        WORD renderFlags=0;
        bool smooth=false;
        const void* blastPool=nullptr;
        std::vector<SimBlast> blasts;
        std::unordered_map<const BYTE*,SimModel> models;
        std::unordered_map<const void*,SimParticleSystem> particles;
        std::array<SimParticleBank,10> banks;
    };
    std::unique_ptr<const SimRenderPacket> postSimulation;
    unsigned postSimModelUses=0,postSimSpriteUses=0,postSimBankDraws=0,postSimUnitDraws=0;
    DWORD postSimReportAt=0;

    const SimRenderPacket* SimulationPacket(const BYTE* root)
    {
        DWORD tick=0;
        if(!postSimulation || postSimulation->root!=root ||
            !Read(root,EngineOff::MainGameTime,tick) || tick!=postSimulation->tick)return nullptr;
        return postSimulation.get();
    }
    const HardwareFrameBridge::Unit* SimulationModel(const BYTE* object,const BYTE* root,
                                                      const NativeStockDraws::Gaf& image)
    {
        const auto* packet=SimulationPacket(root);
        if(!packet || packet->scale!=ModelOptions::Scale() ||
            packet->scaleY!=ModelOptions::ScaleY() || packet->smooth!=ModelOptions::Smooth())return nullptr;
        const auto found=packet->models.find(object);
        if(found==packet->models.end())return nullptr;
        const auto& model=found->second;
        if(model.width!=image.width || model.height!=image.height ||
            model.hotX!=image.hotX || model.hotY!=image.hotY || model.key!=image.key ||
            model.depth!=(image.depth!=nullptr))return nullptr;
        const BYTE* owner=nullptr;
        WORD id=0,render=0;
        std::array<WORD,3> body={};
        if(!Read(root,EngineOff::MainGameOptionMask,render) || render!=packet->renderFlags ||
            !Read(object,EngineOff::ObjectOwner,owner) || owner!=model.owner || !Read(owner,EngineOff::UnitInGameIndex,id) || id!=model.id ||
            !Read(object,EngineOff::ObjectModelTurn,body) || body!=model.body)return nullptr;
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
        if(FactoryExitDepth::HasTemporaryExitChildren(reinterpret_cast<const UnitStruct*>(owner)))return nullptr;
#endif
        ++postSimModelUses;
        return &model.unit;
    }
    void ResetSceneAudit()
    {
        sceneTrace=0;
        sceneAudit.reset();
        sceneUnits=nullptr;
        sceneSlots=0;
    }
    void CaptureSceneInputs(const DWORD* args)
    {
        const DWORD now=GetTickCount();
        if(now-sceneAuditAt<1000 || !enabled || viewportCovered)return;
        DWORD caller=0,drawUnits=0,blit=0;
        // DrawGameScreen's locals and four saved registers are already set up.
        // Exclude screenshots, the loader, and offscreen drawing.
        if(!Read(args,0x224,caller) || caller!=0x4969D2 ||
            !Read(args,0x228,drawUnits) || !drawUnits || !Read(args,0x22C,blit) || !blit)return;

        sceneAuditAt=now;
        const BYTE *root=nullptr,*base=nullptr,*last=nullptr;
        const WORD* hot=nullptr;
        WORD slots=0;
        int count=0;
        PostSimulationScene::View view;
        if(!Read(MainStructSlot(),0,root) ||
            !Read(root,EngineOff::MainGameTime,view.tick) ||
            !Read(root,EngineOff::MainCameraX,view.cameraX) || !Read(root,EngineOff::MainCameraY,view.cameraZ) ||
            !Read(root,EngineOff::MainDrawRowWidth,view.rowWidth) || !Read(root,EngineOff::MainDrawRows,view.rows) || !Read(root,EngineOff::MainFeatureRows,view.featureRows) ||
            !Read(root,EngineOff::MainUnitArraySlots,slots) || !Read(root,EngineOff::MainUnitsBegin,base) || !Read(root,EngineOff::MainUnitsEnd,last) ||
            !Read(root,EngineOff::MainHotUnits,hot) || !Read(root,EngineOff::MainNumHotUnits,count) ||
            !base || !last || count<0 || count>slots || (count && !hot))return;
        if(!view.rowWidth || !view.rows || view.rows>PostSimulationScene::MaxRows ||
            view.rowWidth>PostSimulationScene::MaxSortSlots/view.rows)return;
        try
        {
            auto packet=std::make_shared<PostSimulationScene::Packet>();
            packet->view=view;
            packet->hotUnits.reserve(count);
            packet->stockVisits.reserve(static_cast<size_t>(count)*2);
            for(int i=0;i<count;++i)
            {
                PostSimulationScene::HotUnit entry;
                if(!Read(hot,i*sizeof(WORD),entry.slot) || entry.slot>=slots)return;
                const size_t offset=static_cast<size_t>(entry.slot)*UnitStride;
                const uintptr_t first=reinterpret_cast<uintptr_t>(base);
                const uintptr_t end=reinterpret_cast<uintptr_t>(last);
                if(first>end || offset>end-first)return;
                const BYTE* unit=base+offset;
                DWORD flags=0;
                const void* cob=nullptr;
                if(!Read(unit,EngineOff::UnitFeetZ,entry.feetZ) || !Read(unit,EngineOff::UnitStateMask,flags) || !Read(unit,EngineOff::UnitCobHandle,cob))return;
                entry.firstSweep=(flags&3)==1;entry.hasScript=cob!=nullptr;
                packet->hotUnits.push_back(entry);
            }
            sceneUnits=base;sceneSlots=slots;sceneAudit=std::move(packet);sceneTrace=1;
        }
        catch(const std::bad_alloc&){ResetSceneAudit();}
    }
    void TraceSceneVisit(const DWORD* args,bool firstSweep)
    {
        if(!sceneTrace || !sceneAudit)return;
        const BYTE* unit=nullptr;
        if(!Read(args,4,unit)){ResetSceneAudit();return;}
        const auto address=reinterpret_cast<uintptr_t>(unit);
        const auto base=reinterpret_cast<uintptr_t>(sceneUnits);
        if(address<base || (address-base)%UnitStride || (address-base)/UnitStride>=sceneSlots ||
            sceneAudit->stockVisits.size()>=sceneAudit->hotUnits.size()*2)
        {ResetSceneAudit();return;}
        sceneAudit->stockVisits.push_back({static_cast<WORD>((address-base)/UnitStride),firstSweep});
    }
    bool HudUnitCounts(unsigned& count,unsigned& limit)
    {
        // Same values used by the native Space strip, verified at 468BAD..468BD1:
        // active player UnitsNumber (Players + PlayerUnitsNumber), cap PlayerUnitsNumber_Skim.
        const BYTE* root=nullptr;BYTE player=0;WORD units=0,cap=0;
        if(!Read(MainStructSlot(),0,root) || !Read(root,EngineOff::MainLocalPlayer,player) || player>=10 ||
            !Read(root,EngineOff::MainPlayers+static_cast<size_t>(player)*EngineOff::PlayerStride+EngineOff::PlayerUnitsNumber,units) ||
            !Read(root,EngineOff::MainPlayerUnitCap,cap))return false;
        count=units;limit=cap;return true;
    }
    bool ValidImage(const NativeStockDraws::Gaf& image)
    {
        if(image.width>8192 || image.height>8192)return false;
        for(unsigned n=0;n<static_cast<unsigned>(image.subimages&255);++n)
        {
            const void* child=nullptr;NativeStockDraws::Gaf header={};
            if(!Read(image.color,n*sizeof(void*),child) || !Read(child,0,header) || header.width>8192 || header.height>8192)return false;
        }
        return !(image.width && image.height) || image.color;
    }
    void ReturnCall(PInlineX86StackBuffer b,unsigned bytes)
    {NativeModelDispatch::ReturnCall(b,bytes);}
    using ShadowMeasure=void(__thiscall*)(void*,int*,int*,int*,int*,const void*);
#ifdef TADR_MODEL_TEST
    ShadowMeasure testShadowMeasure=nullptr;
    int(__stdcall* testGround)(const void*)=nullptr;
#endif
    bool ShadowScratchSafe(void* renderer,const void* object)
    {
        ModelReplayState::Frame* buffer=nullptr;ModelReplayState::Frame header={};
        if(!ModelCapture::ShadowGeometrySafe(object) || !Read(renderer,EngineOff::ContextScratch,buffer) || !Read(buffer,0,header) || header.pixels!=reinterpret_cast<BYTE*>(buffer+1) ||
            reinterpret_cast<uintptr_t>(header.depth)<=reinterpret_cast<uintptr_t>(header.pixels))return false;
        size_t capacity=reinterpret_cast<uintptr_t>(header.depth)-reinterpret_cast<uintptr_t>(header.pixels);
        int width=0,height=0,x=0,y=0;
#ifdef TADR_MODEL_TEST
        ShadowMeasure measure=testShadowMeasure;
        if(!measure)return false;
#else
        ShadowMeasure measure=reinterpret_cast<ShadowMeasure>(0x45A510);
#endif
        __try{measure(renderer,&width,&height,&x,&y,object);}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
        return NativeShadowPolicy::FitsScratch(width,height,capacity);
    }
    void Recover()
    {
        HardwareFrameBridge::RecoverSoftwareLayers();
        prepared=static_cast<size_t>(-1);
    }
    bool Prepared(){return prepared<deferred.size() && HardwareFrameBridge::HasCandidate();}
    void RecoverRegion(const void* identity,const RECT& bounds)
    {
        if(prepared<deferred.size() && deferred[prepared].identity==identity && !deferred[prepared].used)return;
        if(!HardwareFrameBridge::ReplaySoftware(identity,nullptr,nullptr,true,&bounds))throw 1;
    }
    bool Owned(const void* object)
    {return Prepared() && std::find(deferred[prepared].owned.begin(),deferred[prepared].owned.end(),reinterpret_cast<uintptr_t>(SubjectIdentity(object)))!=deferred[prepared].owned.end();}
    NativeShadowPolicy::Path ShadowPolicy(const BYTE* object,int& dy,bool opaque,int* groundOut=nullptr,bool* aircraftOut=nullptr)
    {
        const BYTE *owner=nullptr,*definition=nullptr,*main=nullptr,*display=nullptr;DWORD flags=0,unitFlags=0;WORD render=0,air=0,displayFlags=0;BYTE sea=0;std::array<int,3> position={};
        if(!Read(object,EngineOff::ObjectOwner,owner) || !Read(owner,EngineOff::UnitType,definition) || !Read(definition,EngineOff::UnitDefTypeMask0,flags) || !Read(owner,EngineOff::UnitStateMask,unitFlags) ||
            !Read(owner,EngineOff::UnitId,air) || !Read(owner,EngineOff::UnitPos,position) || !Read(MainStructSlot(),0,main) || !Read(main,EngineOff::MainGameOptionMask,render) || !Read(main,EngineOff::MainSeaLevel,sea))return NativeShadowPolicy::Engine;
        if(aircraftOut)*aircraftOut=(flags&0x800)!=0;
        auto path=NativeShadowPolicy::Select(render,flags,unitFlags,static_cast<SHORT>(static_cast<unsigned>(position[1])>>16),sea,air,opaque);
        if(path!=NativeShadowPolicy::BodyAndShadow && path!=NativeShadowPolicy::BodyAndSilhouette)return path;
        if(!Read(ProgramStructSlot(),0,display) || !Read(display,EngineOff::ProgramDisplayFlags,displayFlags))return NativeShadowPolicy::Engine;
        if(!(displayFlags&0x20))return NativeShadowPolicy::Body;
        using Ground=int(__stdcall*)(const void*);
#ifdef TADR_MODEL_TEST
        Ground ground=testGround;if(!ground)return NativeShadowPolicy::Engine;
#else
        Ground ground=reinterpret_cast<Ground>(0x485070);
#endif
        int height=ground(position.data());if(groundOut)*groundOut=height;
        dy=(static_cast<SHORT>(static_cast<unsigned>(position[1])>>16)>>1)-(height>>1);return path;
    }
    void ObserveMotionTick()
    {
        const BYTE* main=nullptr;uint32_t tick=0;
        if(Read(MainStructSlot(),0,main) && Read(main,EngineOff::MainGameTime,tick))worldMotion.ObserveTick(tick);
        else worldMotion.Clear();
    }
    bool CameraFollowing(const void* main)
    {
        const void *cameraUnit=nullptr,*cameraProjectile=nullptr;SHORT hold=0;
        return !Read(main,EngineOff::MainCameraToUnit,cameraUnit) || !Read(main,EngineOff::MainCameraToProj,cameraProjectile) || !Read(main,EngineOff::MainCameraHold,hold) ||
            cameraUnit!=nullptr || cameraProjectile!=nullptr || hold!=0;
    }
    void AttachMotion(HardwareFrameBridge::Unit& unit,const std::shared_ptr<const VisualMotion::Track>& motion,bool preserveExisting=false)
    {
        if(!preserveExisting || !unit.skinned->motion)
        {
            if(unit.skinned.use_count()==1)const_cast<GpuModels::Instance&>(*unit.skinned).motion=motion;
            else{auto instance=std::make_shared<GpuModels::Instance>(*unit.skinned);instance->motion=motion;unit.skinned=instance;}
        }
        for(auto& child:unit.attached){auto copy=std::make_shared<HardwareFrameBridge::Unit>(*child.unit);AttachMotion(*copy,motion,true);child.unit=copy;}
    }
#ifndef TADR_MODEL_TEST
    struct LiveSubjectState
    {
        const UnitStruct* owner=nullptr;
        std::array<int,3> position={};
        DWORD flags=0,unitFlags=0;
        WORD render=0,air=0,displayFlags=0;
        BYTE sea=0,blend=0;
        bool hasDisplay=false;
        bool following=true;
    };
    bool ReadLiveSubjectState(const BYTE* object,const BYTE* main,LiveSubjectState& out)
    {
        __try
        {
            if(!object || !main)return false;
            const auto* mainStruct=reinterpret_cast<const TAdynmemStruct*>(main);
            const auto* obj=reinterpret_cast<const Object3doStruct*>(object);
            out.blend=mainStruct->mapDebugMode;
            const UnitStruct* owner=obj->ThisUnit;
            if(!owner)return false;
            out.owner=owner;
            const UnitDefStruct* definition=owner->UnitType;
            if(!definition)return false;
            out.flags=definition->UnitTypeMask_0;
            out.unitFlags=owner->UnitSelected;
            out.air=static_cast<WORD>(owner->UnitID);
            memcpy(out.position.data(),&owner->XPos__,sizeof(out.position));
            memcpy(&out.render,&mainStruct->GameOptionMask,sizeof(out.render));
            out.sea=mainStruct->SeaLevel;
            const TAProgramStruct* display=*TAProgramStruct_PtrPtr;
            if(display){memcpy(&out.displayFlags,&display->IsFullScreen_mask,sizeof(out.displayFlags));out.hasDisplay=true;}
            out.following=(mainStruct->CameraToUnit!=nullptr || mainStruct->CameraToProjectile!=nullptr || mainStruct->CameraHold!=0);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#if FACTORY_EXIT_DEPTH_ENABLE
    struct LiveExitChild
    {
        uintptr_t identityToken=0;
        std::array<int,3> position={};
        int ground=0;
        bool hasShadow=false;
        bool aircraft=false;
    };
    size_t ReadLiveExitChildren(const UnitStruct* factory,LiveExitChild* out,size_t maxCount)
    {
        if(!factory || !FactoryExitDepth::HasTemporaryExitChildren(factory))return 0;
        size_t count=0;
        __try
        {
            const UnitStruct* cargo=factory->FirstTransportedUnit_p;
            size_t hops=0;
            while(cargo && hops<64 && count<maxCount)
            {
                ++hops;
                if(FactoryExitDepth::IsAttachedExitChild(cargo) && cargo->Object3do && cargo->UnitType)
                {
                    LiveExitChild& item=out[count++];
                    item.identityToken=reinterpret_cast<uintptr_t>(SubjectIdentity(cargo->Object3do));
                    memcpy(item.position.data(),&cargo->XPos__,sizeof(item.position));
                    item.aircraft=(cargo->UnitType->UnitTypeMask_0&0x800)!=0;
                    int shadowDeltaY=0;
                    item.hasShadow=FactoryExitDepth::ShouldCastHardwareExitShadow(cargo,factory,shadowDeltaY);
                    if(item.hasShadow)
                    {
                        using Ground=int(__stdcall*)(const void*);
                        item.ground=reinterpret_cast<Ground>(0x485070)(item.position.data());
                    }
                    else item.ground=0;
                }
                cargo=cargo->pNextUnitInSortBucket;
            }
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
        return count;
    }
#endif
#endif
    bool PrepareSubject(Deferred draw,const BYTE* main,bool early,const HardwareFrameBridge::Unit* snapshot=nullptr)
    {
        // Inclusive native preparation: capture, motion, admission and shadow.
        // Keep separate from the nested ModelCapture snapshot measurement.
        struct PrepareTimer
        {
            LARGE_INTEGER start;PrepareTimer(){QueryPerformanceCounter(&start);}
            ~PrepareTimer(){LARGE_INTEGER end;QueryPerformanceCounter(&end);HardwareFrameBridge::RecordCaptureCost(2,end.QuadPart-start.QuadPart);}
        } prepareTimer;
        if(deferred.size()>=4096)return false;
        const auto* object=draw.object;
        const BYTE* bitmap=nullptr;NativeStockDraws::Gaf image={};
        BYTE blend=0;
        if(!HardwareFrameBridge::CanCaptureSubject(draw.target.lpSurface,draw.target.lPitch))return false;
        if(!early)deferred.push_back(draw); // The late observer can still use a subsequent stock blit.
        auto& record=early?draw:deferred.back();
        if(record.fromPoseOnly)
        {
            // The live engine has finished repose. The native bounds follow
            // from the mesh and owned pose instead of a software image. The
            // shared renderer header supplies the current key and depth mode.
            const void* shared=nullptr;
            NativeStockDraws::Gaf header={};
            if(!Read(record.renderer,EngineOff::ContextScratch,shared) || !Read(shared,0,header) ||
                header.compressed || header.subimages || !header.depth)return false;
            image.width=image.height=1;
            image.key=header.key;
            image.depth=header.depth; // Depth format only, never dereferenced.
        }
        else if(!Read(object,EngineOff::ObjectBodyImage,bitmap) || !Read(bitmap,0,image))
        {
            if(!early)CaptureRefusal("software cache not ready at entry");
            return false;
        }
        record.bitmap=bitmap;record.bitmapPixels=image.color;
        if(!HardwareFrameBridge::CanReplaceCPU() || image.compressed || image.subimages ||
            !Read(main,EngineOff::MainMapDebugMode,blend) || blend)return false;
        if(image.depth && !record.fromPoseOnly)
        {
            const void* composite=nullptr;NativeStockDraws::Gaf header={};
            if(!Read(record.renderer,EngineOff::ContextScratch,composite) || !Read(composite,0,header) || header.key!=image.key)return false;
        }
        HardwareFrameBridge::Unit unit;
        if(!snapshot)snapshot=SimulationModel(object,main,image);
        if(snapshot)unit=*snapshot;
        else if(!ModelCapture::Capture(object,image.width,image.height,image.hotX,image.hotY,image.key,image.depth!=nullptr,unit))
        {if(!early)CaptureRefusal(ModelCapture::LastRefusal());return false;}
        const BYTE* owner=nullptr;std::array<int,3> position={};
        int shadowDy=0,ground=0;bool aircraft=false;
        NativeShadowPolicy::Path shadowPath=NativeShadowPolicy::Engine;
        bool following=true;
#ifndef TADR_MODEL_TEST
        LiveSubjectState liveState={};
        if(!ReadLiveSubjectState(object,main,liveState))return false;
        position=liveState.position;
        aircraft=(liveState.flags&0x800)!=0;
        following=liveState.following;
        auto baseShadow=NativeShadowPolicy::Select(liveState.render,liveState.flags,liveState.unitFlags,
            static_cast<SHORT>(static_cast<unsigned>(position[1])>>16),liveState.sea,liveState.air,unit.opacity>=1);
        if(baseShadow==NativeShadowPolicy::BodyAndShadow || baseShadow==NativeShadowPolicy::BodyAndSilhouette)
        {
            if(!liveState.hasDisplay)baseShadow=NativeShadowPolicy::Engine;
            else if(!(liveState.displayFlags&0x20))baseShadow=NativeShadowPolicy::Body;
            else
            {
                using Ground=int(__stdcall*)(const void*);
                ground=reinterpret_cast<Ground>(0x485070)(position.data());
                shadowDy=(static_cast<SHORT>(static_cast<unsigned>(position[1])>>16)>>1)-(ground>>1);
            }
        }
        shadowPath=NativeShadowPolicy::ForConstruction(baseShadow,unit.skinned->constructing);
#else
        if(!Read(object,EngineOff::ObjectOwner,owner) || !Read(owner,EngineOff::UnitPos,position))return false;
        shadowPath=NativeShadowPolicy::ForConstruction(ShadowPolicy(object,shadowDy,unit.opacity>=1,&ground,&aircraft),unit.skinned->constructing);
        following=CameraFollowing(main);
#endif
        auto whole=[](int value){return static_cast<SHORT>(static_cast<unsigned>(value)>>16);};
        int x=whole(static_cast<int>(static_cast<unsigned>(position[0])-record.camera[0]))+128;
        int y=whole(static_cast<int>(static_cast<unsigned>(position[2])-record.camera[2]))-(whole(position[1])>>1)+32;
        if(!unit.attached.empty() && shadowPath==NativeShadowPolicy::BodyAndSilhouette)shadowPath=NativeShadowPolicy::Engine;
        // Enemy underwater structures without sonar erase their own body (waterMode==1),
        // exposing retail 0x45A790's body-cutout shadow (0x4B9D70); keep the cached engine shadow.
        if(shadowPath==NativeShadowPolicy::BodyAndShadow && unit.skinned->waterMode==1)shadowPath=NativeShadowPolicy::Engine;
        HardwareFrameBridge::Unit shadow;
        if(early && shadowPath==NativeShadowPolicy::Engine)return false;
        const bool hasNativeShadow=(shadowPath==NativeShadowPolicy::BodyAndShadow || shadowPath==NativeShadowPolicy::BodyAndSilhouette);
        std::shared_ptr<const VisualMotion::Track> motion;
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
        struct ExitOutlineEntry {std::array<int,3> position;uint64_t identity;std::shared_ptr<const VisualMotion::Track> motion;};
        std::vector<ExitOutlineEntry> exitOutlines;
#endif
        if(ModelOptions::Smooth())
        {
            // Follow-camera root +142F3 is compared only, never dereferenced.
            // Stock terrain/camera already use current positions; delaying unit
            // travel again makes tracked bodies slide against the current view.
            const std::array<int32_t,3> cam={{record.camera[0],record.camera[1],record.camera[2]}};
            auto track=worldMotion.Capture(unit.skinned->current,position,cam,hasNativeShadow,ground,aircraft,following);
            const bool hasRootMotion=!track.Empty();
            int px=hasRootMotion?track.PadX():0,py=hasRootMotion?track.PadY():0;
            bool hasExitMotion=false;
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
            LiveExitChild exitInfos[16]={};
            const size_t exitCount=ReadLiveExitChildren(liveState.owner,exitInfos,16);
            if(exitCount>0 && !unit.attached.empty())
            {
                for(size_t ei=0;ei<exitCount;++ei)
                {
                    const auto& info=exitInfos[ei];
                    const HardwareFrameBridge::Unit* bodyMatch=nullptr;
                    for(const auto& child:unit.attached)
                    {
                        if(child.unit && child.unit->skinned && child.unit->identityToken==info.identityToken)
                        {bodyMatch=child.unit.get();break;}
                    }
                    if(!bodyMatch)continue;
                    const uint64_t childSampleId=bodyMatch->skinned->current.identity;
                    auto childTrack=worldMotion.Capture(bodyMatch->skinned->current,info.position,cam,info.hasShadow,info.ground,info.aircraft,following);
                    auto childMotion=std::make_shared<const VisualMotion::Track>(childTrack);
                    if(!childTrack.Empty())
                    {
                        px=(std::max)(px,childTrack.PadX());
                        py=(std::max)(py,childTrack.PadY());
                    }
                    for(auto& child:unit.attached)
                    {
                        if(!child.unit || !child.unit->skinned)continue;
                        if(child.unit->skinned->current.identity!=childSampleId)continue;
                        auto copy=std::make_shared<HardwareFrameBridge::Unit>(*child.unit);
                        auto inst=std::make_shared<GpuModels::Instance>(*copy->skinned);
                        inst->motion=childMotion;
                        copy->skinned=inst;
                        child.unit=copy;
                    }
                    if(!childTrack.Empty())exitOutlines.push_back({info.position,childSampleId,childMotion});
                    hasExitMotion=true;
                }
            }
#endif
            if(hasRootMotion || hasExitMotion)
            {
                if(unit.width+2*px>2048 || unit.height+2*py>2048)return false;
                if(!hasRootMotion)track.displayGrid=false;
                auto rootMotion=std::make_shared<const VisualMotion::Track>(track);
                if(hasRootMotion)motion=rootMotion;
                AttachMotion(unit,rootMotion,false);
                if(px>0 || py>0){unit.width+=2*px;unit.height+=2*py;unit.hotX+=px;unit.hotY+=py;}
            }
        }
        if(hasNativeShadow)
        {
            shadow.height=unit.height;shadow.hotY=unit.hotY;shadow.stockSurfaces=false;memcpy(shadow.palette,unit.palette,sizeof(shadow.palette));
            auto pose=std::make_shared<GpuModels::Instance>(*unit.skinned);
            if(!motion)pose->motion.reset();
            pose->shadow=(shadowPath==NativeShadowPolicy::BodyAndShadow)?1:2;
            pose->lit=false;pose->constructing=false;pose->waterMode=0;pose->waterCut=pose->digCut=-1;pose->water.clear();
            if(shadowPath==NativeShadowPolicy::BodyAndSilhouette && unit.skinned->waterMode!=0 && unit.skinned->waterCut>=0)
            {
                shadow.heightBias=unit.heightBias;
                pose->waterMode=1;
                pose->waterCut=unit.skinned->waterCut;
            }
            shadow.skinned=pose;
            if(shadowPath==NativeShadowPolicy::BodyAndShadow)
            {
                shadow.hotX=static_cast<int>(ceilf((unit.hotX-2)*1.031f))+2;shadow.width=shadow.hotX*2;
            }
            else
            {
                shadow.hotX=unit.hotX;shadow.width=unit.width;
            }
            shadow.key=unit.key;shadow.opacity=.5f;shadow.blend=ModelCapture::BlendTable();shadow.shade.reset();
            shadow.rasterScale=(std::min)(unit.rasterScale,2u);shadow.rasterScaleY=(std::min)(unit.rasterScaleY?unit.rasterScaleY:unit.rasterScale,2u);
            shadow.sourceWidth=shadow.width;shadow.sourceHeight=shadow.height;shadow.sourceHotX=shadow.hotX;shadow.sourceHotY=shadow.hotY;
            if(!shadow.blend)shadowPath=NativeShadowPolicy::Engine;
        }
        if(early && shadowPath==NativeShadowPolicy::Engine)return false;
        RecordOwned(record,unit);
        // Allocate the recovery record before omitting any engine pixels.
        if(early)deferred.push_back(std::move(draw));
        auto& captured=deferred.back();
        const uint64_t sampleIdentity=unit.skinned->current.identity;
        if(HardwareFrameBridge::AdmitReplacement(std::move(unit),captured.target.lpSurface,static_cast<unsigned>(captured.target.Width),static_cast<unsigned>(captured.target.Height),captured.target.lPitch,captured.target.ScreenRect,x,y))
        {
            prepared=deferred.size()-1;pending=nullptr;
            if(outlineMotion.size()<4096)
            {
                std::array<int32_t,3> relative={{static_cast<int32_t>(static_cast<uint32_t>(position[0])-record.camera[0]),position[1],static_cast<int32_t>(static_cast<uint32_t>(position[2])-record.camera[2])}};
                auto found=outlineMotion.find(relative);
                if(found==outlineMotion.end())outlineMotion.emplace(relative,std::make_pair(sampleIdentity,motion));
                else if(found->second.first==sampleIdentity)found->second.second=motion;else found->second.second.reset();
            }
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
            for(const auto& eo:exitOutlines)
            {
                if(outlineMotion.size()>=4096)break;
                std::array<int32_t,3> relative={{static_cast<int32_t>(static_cast<uint32_t>(eo.position[0])-record.camera[0]),eo.position[1],static_cast<int32_t>(static_cast<uint32_t>(eo.position[2])-record.camera[2])}};
                auto found=outlineMotion.find(relative);
                if(found==outlineMotion.end())outlineMotion.emplace(relative,std::make_pair(eo.identity,eo.motion));
                else if(found->second.first==eo.identity)found->second.second=eo.motion;else found->second.second.reset();
            }
#endif
            if((shadowPath==NativeShadowPolicy::BodyAndShadow || shadowPath==NativeShadowPolicy::BodyAndSilhouette) &&
                !HardwareFrameBridge::CaptureEffect(std::move(shadow),captured.target.lpSurface,captured.target.lPitch,captured.target.ScreenRect,x+5,y+shadowDy,true))
            {HardwareFrameBridge::RejectCandidate("native-shadow-admission");return false;}
            if(shadowPath!=NativeShadowPolicy::Engine)
            {
                deferred[prepared].used=true;
#if TDRAW_MODEL_DIAGNOSTIC_LOG
                static unsigned bypasses=0;
                if(++bypasses<=3 || bypasses%10000==0)IDDrawSurface::OutptFmtTxt("[Models] whole draw bypass=%u nativeShadow=%u",bypasses,shadowPath==NativeShadowPolicy::BodyAndShadow?1u:shadowPath==NativeShadowPolicy::BodyAndSilhouette?2u:0u);
#endif
                return true;
            }
        }
        else if(early)deferred.pop_back();
        return false;
    }
    void Prepare(const BYTE* object,PInlineX86StackBuffer b,const DWORD* args)
    {
        const void* targetAddress=nullptr;
        const BYTE* main=nullptr;
        Deferred draw;
        if(!Read(args,4,targetAddress) || !Read(targetAddress,0,draw.target) ||
            !Read(args,12,draw.camera[0]) || !Read(args,16,draw.camera[1]) || !Read(args,20,draw.camera[2]) ||
            !Read(args,24,draw.color) || !Read(MainStructSlot(),0,main))return;
        draw.object=object;draw.identity=SubjectIdentity(object);draw.renderer=reinterpret_cast<void*>(b->Ecx);
        if(PrepareSubject(std::move(draw),main,false))ReturnCall(b,24);
    }
    // The presenter only rewrites body angles and posed geometry if these
    // conditions differ from its cache. Check all those branches before
    // taking the stock unit draw out of either sweep (Impure Patch pass split).
    bool RetailPoseCurrent(const BYTE* unit,const BYTE* object)
    {
        DWORD dirty=0;
        const void *parent=nullptr,*cargo=nullptr;
        std::array<WORD,3> drawAngles={},unitAngles={};
        if(!Read(unit,EngineOff::UnitTransporter,parent) || parent || !Read(unit,EngineOff::UnitFirstCargo,cargo) || cargo ||
            !Read(object,EngineOff::ObjectPoseChanged,dirty) || dirty || !Read(object,EngineOff::ObjectModelTurn,drawAngles) ||
            !Read(unit,EngineOff::UnitTurn,unitAngles))return false;
        for(unsigned i=0;i<drawAngles.size();++i)
        {
            const short delta=static_cast<short>(drawAngles[i]-unitAngles[i]);
            if(delta>7 || delta< -7)return false;
        }
        return true;
    }
    bool DrawSimulationUnit(PInlineX86StackBuffer b,const DWORD* args,const Site& site)
    {
        if(!simulationUnitSweeps || !postSimulation || !enabled ||
            !HardwareFrameBridge::CanReplaceCPU())return false;
        const BYTE *root=nullptr,*unit=nullptr,*object=nullptr,*definition=nullptr;
        const void *target=nullptr,*source=nullptr,*scratch=nullptr;
        if(!Read(MainStructSlot(),0,root) || !SimulationPacket(root) ||
            !Read(args,4,unit) || !Read(unit,EngineOff::UnitObject3do,object) || !postSimulation->models.count(object) ||
            !RetailPoseCurrent(unit,object))return false;
        Deferred draw;
        draw.object=object;draw.identity=SubjectIdentity(object);
        const BYTE* renderer=nullptr;
        if(!Read(root,EngineOff::MainModelMapBuffer,renderer) || !Read(renderer,EngineOff::ContextScratch,scratch) ||
            !Read(args,0,target) || !Read(target,0,draw.target) || !Read(object,EngineOff::ObjectBodyImage,source))return false;
        draw.renderer=const_cast<BYTE*>(renderer);
        const bool hasCache=source && ModelReplayState::ValidCachedSource(object,source);
        NativeStockDraws::Gaf image={};
        if(hasCache)
        {
            if(!Read(source,0,image))return false;
        }
        else
        {
            if(!Read(scratch,0,image))return false;
            image.width=image.height=1;
            image.hotX=image.hotY=0;
            DWORD flags=0;
            BYTE sea=0;
            int altitude=0;
            // Match the existing pose-only path's surface-cut restrictions.
            if(!Read(unit,EngineOff::UnitType,definition) || !Read(definition,EngineOff::UnitDefTypeMask0,flags) || (flags&0x40000000) ||
                !Read(root,EngineOff::MainSeaLevel,sea) || !Read(unit,EngineOff::UnitAltitude,altitude) ||
                static_cast<SHORT>(static_cast<DWORD>(altitude)>>16)<sea)return false;
            draw.fromPoseOnly=true;
        }
        const auto* snapshot=SimulationModel(object,root,image);
        if(!snapshot)return false;
        int cameraX=0,cameraZ=0;
        std::array<char,32> name={};
        char type[33]={};
        if(!Read(root,EngineOff::MainCameraX,cameraX) || !Read(root,EngineOff::MainCameraY,cameraZ) ||
            !Read(unit,EngineOff::UnitType,definition) || !Read(definition,EngineOff::UnitDefName,name))return false;
        memcpy(type,name.data(),name.size());
        if(!HardwareFrameBridge::WantsUnit(type,draw.identity))return false;
        draw.camera[0]=static_cast<int>(static_cast<unsigned>(cameraX)<<16);
        draw.camera[2]=static_cast<int>(static_cast<unsigned>(cameraZ)<<16);
        pending=nullptr;prepared=static_cast<size_t>(-1);shadowBlitSuppressed=false;
        HardwareFrameBridge::BeginSubject(draw.identity);
        const bool admitted=PrepareSubject(std::move(draw),root,true,snapshot);
        HardwareFrameBridge::EndSubject();
        prepared=static_cast<size_t>(-1);
        if(!admitted)return false;
        ++postSimUnitDraws;
        NativeModelDispatch::SkipCall(b,8,reinterpret_cast<const void*>(site.address+site.size));
        return true;
    }
    void PrepareEarly(PInlineX86StackBuffer b,const DWORD* args)
    {
        if(!enabled)return;
        const BYTE *main=nullptr,*owner=nullptr,*definition=nullptr,*unitArray=nullptr,*ownerObject=nullptr;
        const void *target=nullptr,*cargo=nullptr,*cache=nullptr;
        DWORD cacheDraws=1;
        WORD cloak=0;
        float remaining=1;
        Deferred draw;
        if(!Read(args,0,draw.object) || !Read(draw.object,EngineOff::ObjectTimeVisible,cacheDraws) || (!directPosePackets && cacheDraws!=0) ||
            !HardwareFrameBridge::CanReplaceCPU() || !Read(draw.object,EngineOff::ObjectBodyImage,cache) ||
            !Read(args,4,target) || !Read(target,0,draw.target) ||
            !Read(draw.object,EngineOff::ObjectOwner,owner) || !Read(owner,EngineOff::UnitObject3do,ownerObject) || ownerObject!=draw.object ||
            !Read(owner,EngineOff::UnitFirstCargo,cargo) || cargo || !Read(owner,EngineOff::UnitCloaked,cloak) || (cloak&4) ||
            !Read(owner,EngineOff::UnitNanoframe,remaining) || remaining!=0 ||
            !Read(MainStructSlot(),0,main) || !Read(main,EngineOff::MainUnitsBegin,unitArray))return;
        const uintptr_t unit=reinterpret_cast<uintptr_t>(owner),base=reinterpret_cast<uintptr_t>(unitArray);
        WORD slots=0;
        if(!Read(main,EngineOff::MainUnitArraySlots,slots) || !base || unit<base || (unit-base)%UnitStride ||
            (unit-base)/UnitStride>=slots)return;
        const bool hasCache=cache && ModelReplayState::ValidCachedSource(draw.object,cache);
        if(!hasCache && !directPosePackets)return;
        int cameraX=0,cameraZ=0;
        if(!Read(main,EngineOff::MainCameraX,cameraX) || !Read(main,EngineOff::MainCameraY,cameraZ))return;
        draw.camera[0]=static_cast<int>(static_cast<unsigned>(cameraX)<<16);
        draw.camera[2]=static_cast<int>(static_cast<unsigned>(cameraZ)<<16);
        draw.renderer=reinterpret_cast<void*>(b->Ecx);
        std::array<char,32> name{};
        char type[33]={};
        if(!Read(owner,EngineOff::UnitType,definition) || !Read(definition,EngineOff::UnitDefName,name))return;
        if(!hasCache)
        {
            DWORD flags=0;
            BYTE sea=0;
            int altitude=0;
            // Surface-cut and digging variants keep the stock cache as a
            // source for their specialized depth and clipping rules.
            if(!Read(definition,EngineOff::UnitDefTypeMask0,flags) || (flags&0x40000000) ||
                !Read(main,EngineOff::MainSeaLevel,sea) || !Read(owner,EngineOff::UnitAltitude,altitude) ||
                static_cast<SHORT>(static_cast<DWORD>(altitude)>>16)<sea)return;
            draw.fromPoseOnly=true;
        }
        memcpy(type,name.data(),name.size());
        draw.identity=SubjectIdentity(draw.object);
        if(!HardwareFrameBridge::WantsUnit(type,draw.identity))return;
        pending=nullptr;prepared=static_cast<size_t>(-1);shadowBlitSuppressed=false;
        HardwareFrameBridge::BeginSubject(draw.identity);
        bool admitted=PrepareSubject(std::move(draw),main,true);
        HardwareFrameBridge::EndSubject();
        prepared=static_cast<size_t>(-1);
        HardwareFrameBridge::RecordEarlySubject(admitted,cacheDraws==0, !hasCache);
        // Keep the software cache's existing generation. The next real stock
        // draw continues to use the engine's original cache ownership rules.
        if(admitted)NativeModelDispatch::SkipCall(b,8,reinterpret_cast<const void*>(0x45AE78));
    }
    bool ByteMatch(const Site& site)
    {__try{return memcmp(reinterpret_cast<const void*>(site.address),site.bytes,site.size)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
    bool KnownHookValid(const SingleHook* known)
    {
        if(!known || !known->m_AddrToHook || !known->m_LenToModify_Dw || !known->m_OrgBytes_Pbyte)return false;
        const auto* live=reinterpret_cast<const BYTE*>(known->m_AddrToHook);
        if(known->m_HookMode_I==INLINE_5BYTESLAGGERJMP || known->m_HookMode_I==INLINE_5BYTESLAGGERCALL ||
           known->m_HookMode_I==INLINE_5BYTESNOREDIECTJMP || known->m_HookMode_I==INLINE_5BYTESNOREDIECTCALL)
        {
            if(known->m_LenToModify_Dw<5 || !known->m_NewBytes_Pbyte || memcmp(live,known->m_NewBytes_Pbyte,5)!=0)return false;
            for(DWORD i=5;i<known->m_LenToModify_Dw;++i)if(live[i]!=0x90)return false;
            return true;
        }
        if(known->m_NewBytes_Pbyte)
            return memcmp(live,known->m_NewBytes_Pbyte,known->m_LenToModify_Dw)==0;
        if(known->m_LenToModify_Dw>=5 && live[0]==0xE9 && known->m_HookRouter_Pproc)
        {
            DWORD jump=0;memcpy(&jump,live+1,sizeof(jump));
            if(reinterpret_cast<DWORD>(live)+5+jump!=reinterpret_cast<DWORD>(known->m_HookRouter_Pproc))return false;
            for(DWORD i=5;i<known->m_LenToModify_Dw;++i)if(live[i]!=0x90)return false;
            return true;
        }
        return false;
    }
    bool ByteMatchWithHook(const Site& site,const SingleHook* known)
    {
        if(ByteMatch(site))return true;
        if(!known)return false;
        __try
        {
            if(!KnownHookValid(known))return false;
            const DWORD hStart=reinterpret_cast<DWORD>(known->m_AddrToHook);
            const DWORD hEnd=hStart+known->m_LenToModify_Dw;
            for(unsigned i=0;i<site.size;++i)
            {
                const DWORD addr=site.address+i;
                const BYTE actual=(addr>=hStart && addr<hEnd)
                    ?known->m_OrgBytes_Pbyte[addr-hStart]
                    :*reinterpret_cast<const BYTE*>(addr);
                if(actual!=site.bytes[i])return false;
            }
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool CodeMatches(DWORD address,unsigned length,uint64_t expected,const SingleHook* diagnostic=nullptr)
    {
        __try
        {
            const auto* bytes=reinterpret_cast<const BYTE*>(address);
            DWORD hStart=0,hEnd=0;
            const BYTE* original=nullptr;
            if(diagnostic && KnownHookValid(diagnostic))
            {
                hStart=reinterpret_cast<DWORD>(diagnostic->m_AddrToHook);
                hEnd=hStart+diagnostic->m_LenToModify_Dw;
                if(hStart>=address && hEnd<=address+length)
                    original=diagnostic->m_OrgBytes_Pbyte;
            }
            uint64_t hash=14695981039346656037ull;
            for(unsigned i=0;i<length;++i)
            {
                const DWORD addr=address+i;
                const BYTE b=(original && addr>=hStart && addr<hEnd)?original[addr-hStart]:bytes[i];
                hash=(hash^b)*1099511628211ull;
            }
            return hash==expected;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#ifndef TADR_MODEL_TEST
    bool __stdcall TryPrepareEarlyAfterTransport(void* renderer,const DWORD* args)
    {
        if(!InterlockedCompareExchange(&armed,0,0) || !InterlockedCompareExchange(&game,0,0) || replaying)return false;
        const DWORD tid=__readfsdword(0x24);
        if(!gameThread || gameThread!=tid)return false;
        DWORD error=GetLastError(),csr=0x1F80;__declspec(align(16)) BYTE saved[512];
        __asm {lea eax,saved}
        __asm {fxsave [eax]}
        __asm {fninit}
        __asm {ldmxcsr csr}
        bool admitted=false;
        __try
        {
            __try
            {
                InlineX86StackBuffer fake={};
                fake.Ecx=reinterpret_cast<DWORD>(renderer);
                fake.Esp=reinterpret_cast<DWORD>(args);
                fake.rtnAddr_Pvoid=reinterpret_cast<void*>(0x45AE73);
                PrepareEarly(&fake,args);
                admitted=(fake.rtnAddr_Pvoid==reinterpret_cast<void*>(0x45AE78));
            }
            __except(EXCEPTION_EXECUTE_HANDLER){HardwareFrameBridge::RejectCandidate("model-observer-exception");}
        }
        __finally{__asm {lea eax,saved} __asm {fxrstor [eax]} SetLastError(error);}
        return admitted;
    }
    __declspec(naked) void EarlySubjectAfterTransport()
    {
        // Entered via tail-jmp from TransportAnimations::DrawTransportStub:
        // [esp+0] = 0x45AE78, [esp+4] = selectedObject, [esp+8] = target, ecx = renderer.
        __asm
        {
            push ecx
            push edx
            lea eax,[esp+12]
            push eax
            push ecx
            call TryPrepareEarlyAfterTransport
            pop edx
            pop ecx
            test al,al
            jnz admitted_skip
            mov eax,0x00458810
            jmp eax
        admitted_skip:
            ret 8
        }
    }
#endif
    struct BlastAnimation {WORD frame;BYTE padding[6];const BYTE* sequence;};
    struct BlastRecord
    {
        const void* model;
        BlastAnimation sprite,flash;
        std::array<int,3> position;
        BYTE reserved[0x24];
        std::array<WORD,3> angles;
        BYTE tail[2];
    };
    static_assert(sizeof(BlastAnimation)==12 && offsetof(BlastAnimation,sequence)==8 &&
        sizeof(BlastRecord)==0x54 && offsetof(BlastRecord,position)==0x1c && offsetof(BlastRecord,angles)==0x4c,"retail explosion records");
#ifndef TADR_MODEL_TEST
    static_assert(sizeof(BlastRecord)==sizeof(ExplosionStruct) &&
        offsetof(BlastRecord,position)==offsetof(ExplosionStruct,XPos) &&
        offsetof(BlastRecord,angles)==offsetof(ExplosionStruct,XTurn),
        "BlastRecord layout must match tamem.h ExplosionStruct");
#endif
    bool ReadBattleSprite(const BYTE* sequence,int frame,int x,int y,BattleSpriteMode mode,BattleDraw& command)
    {
        if(!sequence)return true;
        WORD frames=0;
        const void* header=nullptr;
        NativeStockDraws::Gaf image={};
        if(!Read(sequence,0,frames) || frame<0 || frame>=frames ||
            !Read(sequence,EngineOff::GafSeqFramePtrs+frame*8,header))return false;
        if(!header)return true;
        if(!Read(header,0,image) || (image.subimages&255))return false;
        if(!image.width || !image.height)return true;
        command={x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,image.compressed!=0,mode,{}};
        return true;
    }
    bool AppendBattleSprite(std::vector<BattleDraw>& commands,const BYTE* sequence,int frame,
                            int x,int y,BattleSpriteMode mode)
    {
        BattleDraw command={};
        if(!ReadBattleSprite(sequence,frame,x,y,mode,command))return false;
        if(command.width)commands.push_back(std::move(command));
        return true;
    }
    SHORT WholePixel(DWORD fixed){return static_cast<SHORT>(fixed>>16);}
    struct ParticleFog
    {
        const BYTE* cells=nullptr;
        unsigned width=0,height=0,player=0;
        bool byteGrid=false;
    };
    bool ReadParticleFog(const BYTE* root,ParticleFog& fog)
    {
        BYTE player=0,flags=0;
        if(!Read(root,EngineOff::MainSightPlayer,player) || player>=10 || !Read(root,EngineOff::MainLosType,flags))return false;
        fog.player=player;fog.byteGrid=(flags&2)!=0;
        const size_t info=EngineOff::MainPlayers+static_cast<size_t>(player)*EngineOff::PlayerStride;
        return Read(root,info+EngineOff::PlayerLosWidth,fog.width) && Read(root,info+EngineOff::PlayerLosHeight,fog.height) &&
            fog.width<=16384 && fog.height<=16384 &&
            Read(root,fog.byteGrid?info+EngineOff::PlayerLosMemory:EngineOff::MainMappedMemory,fog.cells);
    }
    bool ParticleVisible(const ParticleFog& fog,int x,int y,bool& visible)
    {
        const auto column=static_cast<unsigned>(x>>5),row=static_cast<unsigned>(y>>5);
        visible=false;
        if(column>=fog.width || row>=fog.height)return true;
        const size_t cell=static_cast<size_t>(row)*fog.width+column;
        if(fog.byteGrid)
        {
            BYTE flags=0;
            if(!Read(fog.cells,cell,flags))return false;
            visible=flags!=0;
        }
        else
        {
            WORD flags=0;
            if(!Read(fog.cells,cell*sizeof(flags),flags))return false;
            visible=(flags&(1u<<fog.player))!=0;
        }
        return true;
    }
    // Producer entry for the four retail draw-only particle methods. Copy the
    // simulation result and own GAF bytes before the game begins its draw.
    bool GatherParticleSystem(const void* system,unsigned familyIndex,SimParticleSystem& output,
                              std::map<std::pair<const BYTE*,int>,BattleDraw>& assets,
                              size_t& budget,size_t& sourceBytes)
    {
        const auto& family=spriteFamilies[familyIndex];
        ParticleSpan span;
        if(!Read(system,EngineOff::ParticleSysFirst,span) || span.last<span.first ||
            (span.last-span.first)%family.stride)return false;
        const size_t count=(span.last-span.first)/family.stride;
        if(count>6000 || count>budget)return false;
        budget-=count;
        output.identity=system;output.family=familyIndex;output.span=span;
        output.sprites.reserve(count);
        for(size_t i=0;i<count;++i)
        {
            const auto* address=reinterpret_cast<const void*>(span.first+i*family.stride);
            struct Particle {const BYTE* sequence;DWORD x,altitude,z;};
            Particle state={};
            int frame=0;
            if(!Read(address,0,state) || !Read(address,family.frameOffset,frame))return false;
            if(!state.sequence)continue;
            const auto key=std::make_pair(state.sequence,frame);
            auto it=assets.find(key);
            if(it==assets.end())
            {
                BattleDraw sprite={};
                if(!ReadBattleSprite(state.sequence,frame,0,0,BattleSpriteMode::Blended,sprite))return false;
                size_t bytes=size_t(sprite.width)*sprite.height;
                if(bytes>sourceBytes || (sprite.width && !HardwareFrameBridge::OwnBattleSprite(sprite)))return false;
                sourceBytes-=bytes;
                it=assets.emplace(key,std::move(sprite)).first;
            }
            if(it->second.width)
                output.sprites.push_back({it->second,WholePixel(state.x),WholePixel(state.z)-(WholePixel(state.altitude)>>1)});
        }
        return true;
    }
    void GatherParticleBanks(SimRenderPacket& packet)
    {
        const BYTE* layers=nullptr;
        if(!certifiedParticleMethods || !Read(packet.root,EngineOff::MainParticleLayers,layers) || !layers)return;
        size_t systemBudget=16384,particleBudget=32768,sourceBytes=8*1024*1024;
        std::map<std::pair<const BYTE*,int>,BattleDraw> assets;
        for(unsigned bank=0;bank<packet.banks.size();++bank)
        {
            auto& output=packet.banks[bank];
            struct Bank {uintptr_t first,last,capacity;};
            Bank span={};
            if(!Read(layers,bank*EngineOff::ParticleLayerStride+EngineOff::ParticleLayerBegin,span) || !NativeStockDraws::ParticleSpan(span.first,span.last,span.capacity))continue;
            const size_t count=(span.last-span.first)/sizeof(void*);
            if(!count || count>systemBudget)continue;
            // Pre-scan vtables before allocating or copying sprites: if ANY emitter
            // in this bank is an uncertified family (e.g. 0x4FD5F8 sparks in Bank 6),
            // DrawSimulationParticleBank cannot replace the whole bank anyway.
            bool allCertified=true;
            for(size_t i=0;i<count;++i)
            {
                const void* system=nullptr;
                DWORD vtable=0;
                if(!Read(reinterpret_cast<const void*>(span.first),i*sizeof(void*),system) ||
                    !Read(system,0,vtable)){allCertified=false;break;}
                bool matched=false;
                for(unsigned family=0;family<SpriteFamilyCount;++family)
                    if((certifiedParticleMethods&(1u<<family)) && vtable==spriteFamilies[family].vtable){matched=true;break;}
                if(!matched){allCertified=false;break;}
            }
            if(!allCertified)continue;
            systemBudget-=count;
            output.order.reserve(count);
            output.complete=true;
            for(size_t i=0;i<count;++i)
            {
                const void* system=nullptr;
                DWORD vtable=0;
                if(!Read(reinterpret_cast<const void*>(span.first),i*sizeof(void*),system) ||
                    !Read(system,0,vtable)){output.complete=false;break;}
                auto saved=packet.particles.find(system);
                if(saved==packet.particles.end())
                {
                    for(unsigned family=0;family<SpriteFamilyCount;++family)
                    {
                        if(!(certifiedParticleMethods&(1u<<family)) || vtable!=spriteFamilies[family].vtable)continue;
                        SimParticleSystem state;
                        if(GatherParticleSystem(system,family,state,assets,particleBudget,sourceBytes))
                            saved=packet.particles.emplace(system,std::move(state)).first;
                        break;
                    }
                }
                if(saved!=packet.particles.end())output.order.push_back(system);
                else output.complete=false;
            }
        }
    }
    void GatherSimulationModels(SimRenderPacket& packet)
    {
        const BYTE *base=nullptr,*end=nullptr,*renderer=nullptr;
        const WORD* hot=nullptr;
        const void* shared=nullptr;
        WORD slots=0;
        int count=0;
        BYTE blend=0;
        NativeStockDraws::Gaf scratch={};
        if(!directPosePackets || !Read(packet.root,EngineOff::MainMapDebugMode,blend) || blend ||
            !Read(packet.root,EngineOff::MainUnitArraySlots,slots) || !Read(packet.root,EngineOff::MainUnitsBegin,base) ||
            !Read(packet.root,EngineOff::MainUnitsEnd,end) || !Read(packet.root,EngineOff::MainHotUnits,hot) ||
            !Read(packet.root,EngineOff::MainNumHotUnits,count) || count<=0 || count>slots || !base || !end || !hot ||
            !Read(packet.root,EngineOff::MainModelMapBuffer,renderer) || !Read(renderer,EngineOff::ContextScratch,shared) ||
            !Read(shared,0,scratch) || scratch.compressed || scratch.subimages || !scratch.depth)return;
        const auto bounded=(std::min)(count,512);
        packet.models.reserve(bounded);
        const auto firstAddress=reinterpret_cast<uintptr_t>(base);
        const auto lastAddress=reinterpret_cast<uintptr_t>(end);
        if(lastAddress<firstAddress)return;
        RECT reach={};
        DWORD cameraX=0,cameraZ=0;
        const bool cullView=Read(packet.root,EngineOff::MainGameScreenRect,reach) && reach.right>reach.left && reach.bottom>reach.top &&
            Read(packet.root,EngineOff::MainCameraX,cameraX) && Read(packet.root,EngineOff::MainCameraY,cameraZ);
        if(cullView)InflateRect(&reach,256,256);
        for(int i=0;i<bounded;++i)
        {
            const BYTE *object=nullptr,*owner=nullptr;
            const void *parent=nullptr,*cargo=nullptr,*cache=nullptr;
            WORD slot=0,cloak=0;
            float remaining=1;
            if(!Read(hot,i*sizeof(WORD),slot) || slot>=slots ||
                size_t(slot)*UnitStride>lastAddress-firstAddress)continue;
            const auto* unit=base+size_t(slot)*UnitStride;
            if(cullView)
            {
                std::array<int,3> pos={};
                if(Read(unit,EngineOff::UnitPos,pos))
                {
                    const POINT pt={WholePixel(static_cast<DWORD>(pos[0])-(cameraX<<16))+128,
                        WholePixel(static_cast<DWORD>(pos[2])-(cameraZ<<16))-(WholePixel(pos[1])>>1)+32};
                    if(!PtInRect(&reach,pt))continue;
                }
            }
            if(!Read(unit,EngineOff::UnitTransporter,parent) || parent || !Read(unit,EngineOff::UnitFirstCargo,cargo) || cargo ||
                !Read(unit,EngineOff::UnitCloaked,cloak) || (cloak&4) || !Read(unit,EngineOff::UnitNanoframe,remaining) || remaining!=0 ||
                !Read(unit,EngineOff::UnitObject3do,object) || !Read(object,EngineOff::ObjectOwner,owner) || owner!=unit ||
                !Read(object,EngineOff::ObjectBodyImage,cache) || packet.models.count(object))continue;
            SimModel model;
            model.owner=unit;
            if(!Read(unit,EngineOff::UnitInGameIndex,model.id) || !Read(object,EngineOff::ObjectModelTurn,model.body))continue;
            NativeStockDraws::Gaf image={};
            if(cache && ModelReplayState::ValidCachedSource(object,cache))
            {
                if(!Read(cache,0,image) || image.compressed || image.subimages ||
                    (image.depth && image.key!=scratch.key))continue;
            }
            else
            {
                image.width=image.height=1;image.key=scratch.key;image.depth=scratch.depth;
            }
            model.width=image.width;model.height=image.height;
            model.hotX=image.hotX;model.hotY=image.hotY;model.key=image.key;model.depth=image.depth!=nullptr;
            if(ModelCapture::Capture(object,model.width,model.height,model.hotX,model.hotY,model.key,model.depth,model.unit))
                packet.models.emplace(object,std::move(model));
        }
    }
    bool AppendSimulationParticles(const SimParticleSystem& state,const ParticleFog& fog,
                                   SHORT cameraX,SHORT cameraZ,std::vector<BattleDraw>& commands)
    {
        ParticleSpan current;
        if(!Read(state.identity,EngineOff::ParticleSysFirst,current) || current.first!=state.span.first ||
            current.last!=state.span.last)return false;
        const bool masked=spriteFamilies[state.family].fog;
        for(const auto& particle:state.sprites)
        {
            if(masked)
            {
                bool visible=false;
                if(!ParticleVisible(fog,particle.worldX,particle.worldY,visible))return false;
                if(!visible)continue;
            }
            if(commands.size()>=6000)return false;
            auto sprite=particle.image;
            sprite.x+=static_cast<SHORT>(particle.worldX-cameraX+128);
            sprite.y+=static_cast<SHORT>(particle.worldY-cameraZ+32);
            commands.push_back(std::move(sprite));
        }
        return true;
    }
    const void* SimulationBlastPool(const BYTE* root)
    {
#ifndef TADR_MODEL_TEST
        return EngineLimits::IsInstalled()?EngineLimits::ExplosionPool():root+EngineOff::MainNumExplosions;
#else
        (void)root;
        return nullptr;
#endif
    }
    POINT ProjectBlast(const std::array<int,3>& position,DWORD cameraX,DWORD cameraZ)
    {
        return {WholePixel(static_cast<DWORD>(position[0])-(cameraX<<16))+128,
                WholePixel(static_cast<DWORD>(position[2])-(cameraZ<<16))-
                    (WholePixel(position[1])>>1)+32};
    }
    void GatherSimulationBlasts(SimRenderPacket& packet,const void* pool)
    {
        DWORD count=0;
        if(!certifiedBlastMethod || !Read(pool,0,count) || !count || count>3000)return;
        std::vector<SimBlast> blasts;
        blasts.reserve(count);
        size_t sourceBytes=8*1024*1024;
        unsigned modelBudget=1024;
        RECT reach={};
        DWORD cameraX=0,cameraZ=0;
        bool hasView=Read(packet.root,EngineOff::MainGameScreenRect,reach) && Read(packet.root,EngineOff::MainCameraX,cameraX) &&
            Read(packet.root,EngineOff::MainCameraY,cameraZ);
        if(hasView)InflateRect(&reach,256,256);
        for(unsigned i=0;i<count;++i)
        {
            BlastRecord raw={};
            if(!Read(pool,4+i*sizeof(raw),raw))return;
            SimBlast blast;
            blast.position=raw.position;
            blast.sourceModel=raw.model;
            blast.angles=raw.angles;
            // Impure v0.6.2 snapshots explosion model poses with its sprite
            // and flash inputs. Keep an expanded reach so scrolling within
            // the same tick does not normally need another capture.
            if(raw.model && hasView && modelBudget && PtInRect(&reach,ProjectBlast(raw.position,cameraX,cameraZ)))
            {
                --modelBudget;
                HardwareFrameBridge::Unit model;
                if(ModelCapture::CaptureEffect(raw.model,raw.angles,model))
                    blast.model=std::make_shared<const HardwareFrameBridge::Unit>(std::move(model));
            }
            blast.spriteFrame=raw.sprite.frame;blast.spriteSequence=raw.sprite.sequence;
            blast.flashFrame=raw.flash.frame;blast.flashSequence=raw.flash.sequence;
            if(!ReadBattleSprite(raw.sprite.sequence,raw.sprite.frame,0,0,BattleSpriteMode::Keyed,blast.sprite) ||
                !ReadBattleSprite(raw.flash.sequence,raw.flash.frame,0,0,BattleSpriteMode::Light,blast.flash))return;
            const size_t bytes=size_t(blast.sprite.width)*blast.sprite.height+size_t(blast.flash.width)*blast.flash.height;
            if(bytes>sourceBytes || (blast.sprite.width && !HardwareFrameBridge::OwnBattleSprite(blast.sprite)) ||
                (blast.flash.width && !HardwareFrameBridge::OwnBattleSprite(blast.flash)))return;
            sourceBytes-=bytes;
            blasts.push_back(std::move(blast));
        }
        packet.blasts=std::move(blasts);
        packet.blastPool=pool;
    }
    void PublishPostSimulation(const BYTE* root,DWORD tick)
    {
        if(SimulationPacket(root))return;
        postSimulation.reset();
        try
        {
            auto packet=std::make_unique<SimRenderPacket>();
            packet->root=root;packet->tick=tick;
            packet->scale=ModelOptions::Scale();packet->scaleY=ModelOptions::ScaleY();packet->smooth=ModelOptions::Smooth();
            if(!Read(root,EngineOff::MainGameOptionMask,packet->renderFlags))return;
            ModelCapture::ObserveTick();
            GatherParticleBanks(*packet);
            GatherSimulationBlasts(*packet,SimulationBlastPool(root));
            GatherSimulationModels(*packet);
            const DWORD now=GetTickCount();
            if(!postSimReportAt || now-postSimReportAt>=2000)
            {
                IDDrawSurface::OutptFmtTxt("[Models] POST-SIMULATION tick=%u models=%u particleSystems=%u blasts=%u cachedModelsUsed=%u ownedSpritesUsed=%u bankDrawsSkipped=%u unitDrawsSkipped=%u",
                    tick,static_cast<unsigned>(packet->models.size()),static_cast<unsigned>(packet->particles.size()),
                    static_cast<unsigned>(packet->blasts.size()),postSimModelUses,postSimSpriteUses,postSimBankDraws,postSimUnitDraws);
                postSimReportAt=now;
                postSimModelUses=postSimSpriteUses=postSimBankDraws=postSimUnitDraws=0;
            }
            postSimulation=std::move(packet);
        }
        catch(const std::bad_alloc&){/* No stock draw has been omitted. */}
    }
    bool DrawSimulationParticleBank(const DWORD* args)
    {
        if(!postSimulation || !enabled || !HardwareFrameBridge::HasCandidate() || !HardwareFrameBridge::CanReplaceCPU())return false;
        const BYTE *root=nullptr,*program=nullptr,*layers=nullptr;
        const void* targetAddress=nullptr;
        WORD layer=0,flags=0;
        SHORT cameraX=0,cameraZ=0;
        Screen target={};
        if(!Read(args,8,layer) || layer>=10 || !Read(args,4,targetAddress) || !Read(targetAddress,0,target) ||
            !HardwareFrameBridge::TracksPixels(target.lpSurface,target.lPitch) ||
            !Read(MainStructSlot(),0,root))return false;
        const auto* packet=SimulationPacket(root);
        if(!packet || !packet->banks[layer].complete)return false;
        const auto& order=packet->banks[layer].order;
        struct Bank {uintptr_t first,last,capacity;};
        Bank live={};
        if(!Read(root,EngineOff::MainParticleLayers,layers) || !Read(layers,layer*EngineOff::ParticleLayerStride+EngineOff::ParticleLayerBegin,live) ||
            !NativeStockDraws::ParticleSpan(live.first,live.last,live.capacity) ||
            (live.last-live.first)/sizeof(void*)!=order.size() ||
            !Read(ProgramStructSlot(),0,program) || !Read(program,EngineOff::ProgramDisplayFlags,flags))return false;
        if(!(flags&0x20) && order.empty())return true;
        ParticleFog fog;
        if(!ReadParticleFog(root,fog) || !Read(root,EngineOff::MainCameraX,cameraX) || !Read(root,EngineOff::MainCameraY,cameraZ))return false;
        static std::vector<BattleDraw> commands;
        commands.clear();
        try
        {
            for(size_t i=0;i<order.size();++i)
            {
                const void* system=nullptr;
                DWORD vtable=0;
                if(!Read(reinterpret_cast<const void*>(live.first),i*sizeof(void*),system) || system!=order[i] ||
                    !Read(system,0,vtable))return false;
                const auto found=packet->particles.find(system);
                if(found==packet->particles.end() || spriteFamilies[found->second.family].vtable!=vtable)return false;
                if((flags&0x20) && !AppendSimulationParticles(found->second,fog,cameraX,cameraZ,commands))return false;
            }
            if(commands.empty() || HardwareFrameBridge::CaptureBattlePass(target.lpSurface,target.lPitch,target.ScreenRect,commands,BattlePass::Particles))
            {
                postSimSpriteUses+=static_cast<unsigned>(commands.size());
                ++postSimBankDraws;
                return true;
            }
        }
        catch(const std::bad_alloc&){/* Keep the stock bank dispatcher. */}
        return false;
    }
#ifndef TADR_MODEL_TEST
    // Pure-integer offscreen emitter preflight before Callback's 512-byte fxsave/fxrstor
    // and QPC timer. Returns true iff the entire emitter is offscreen (or alpha-blend
    // disabled) and safe to skip directly via ReturnCall(b, 4).
    bool FastSkipOffscreenParticles(const DWORD* args,const void* system,const ParticleFamily& family)
    {
        if(!enabled || postSimulation || !HardwareFrameBridge::HasCandidate() || !HardwareFrameBridge::CanReplaceCPU())return false;
        __try
        {
            if(args[0]!=0x471FBEu)return false;
            const auto* target=reinterpret_cast<const OFFSCREEN*>(args[1]);
            if(!target || !HardwareFrameBridge::TracksPixels(target->lpSurface,target->lPitch))return false;
            const auto* sys=reinterpret_cast<const ParticleSystemStruct*>(system);
            if(!sys || reinterpret_cast<DWORD>(sys->DrawFunc)!=family.vtable)return false;
            const uintptr_t first=reinterpret_cast<uintptr_t>(sys->firstDraw);
            const uintptr_t last=reinterpret_cast<uintptr_t>(sys->lastDraw);
            if(last<first || (last-first)%family.stride)return false;
            const size_t count=(last-first)/family.stride;
            if(!count || count>6000)return false;
            const TAProgramStruct* program=*TAProgramStruct_PtrPtr;
            if(!program)return false;
            WORD displayFlags=0;
            memcpy(&displayFlags,&program->IsFullScreen_mask,sizeof(displayFlags));
            if(!(displayFlags&0x20u))return true;
            const TAdynmemStruct* root=*TAmainStruct_PtrPtr;
            if(!root)return false;
            const int cameraX=static_cast<SHORT>(root->EyeBallMapXPos);
            const int cameraZ=static_cast<SHORT>(root->EyeBallMapYPos);
            const int minX=target->ScreenRect.left-256,maxX=target->ScreenRect.right+256;
            const int minY=target->ScreenRect.top-256,maxY=target->ScreenRect.bottom+256;
            const int biasX=128-cameraX,biasY=32-cameraZ;
            const BYTE* ptr=reinterpret_cast<const BYTE*>(first);
            const unsigned stride=family.stride;
            for(size_t i=0;i<count;++i,ptr+=stride)
            {
                const auto* p=reinterpret_cast<const SmokeGraphics*>(ptr);
                const int sx=WholePixel(static_cast<DWORD>(p->XPos))+biasX;
                if(sx<minX || sx>maxX)continue;
                const int sy=WholePixel(static_cast<DWORD>(p->YPos))-(WholePixel(static_cast<DWORD>(p->ZPos))>>1)+biasY;
                if(sy<minY || sy>maxY)continue;
                return false; // At least one particle is potentially onscreen.
            }
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#endif
    void PrepareParticleSprites(PInlineX86StackBuffer b,const DWORD* args,const ParticleFamily& family)
    {
        if(!enabled || !HardwareFrameBridge::HasCandidate() || !HardwareFrameBridge::CanReplaceCPU())return;
        const BYTE *root=nullptr,*program=nullptr;
        const void* targetAddress=nullptr;
        const auto* system=reinterpret_cast<const void*>(b->Ecx);
        DWORD caller=0,vtable=0;
        WORD displayFlags=0;
        SHORT cameraX=0,cameraZ=0;
        Screen target={};
        struct Span {uintptr_t first,last;};
        Span span={};
        if(!Read(args,0,caller) || caller!=0x471FBE ||
            !Read(args,4,targetAddress) || !Read(targetAddress,0,target) ||
            !HardwareFrameBridge::TracksPixels(target.lpSurface,target.lPitch) ||
            !Read(system,0,vtable) || vtable!=family.vtable || !Read(system,EngineOff::ParticleSysFirst,span) ||
            span.last<span.first || (span.last-span.first)%family.stride ||
            !Read(MainStructSlot(),0,root) ||
            !Read(root,EngineOff::MainCameraX,cameraX) || !Read(root,EngineOff::MainCameraY,cameraZ) ||
            !Read(ProgramStructSlot(),0,program) || !Read(program,EngineOff::ProgramDisplayFlags,displayFlags))return;
        const size_t count=(span.last-span.first)/family.stride;
        if(!count || count>6000)return;
        ParticleFog fog;
        if(family.fog && !ReadParticleFog(root,fog))return;

        if(const auto* packet=SimulationPacket(root))
        {
            const auto found=packet->particles.find(system);
            if(found!=packet->particles.end() && &spriteFamilies[found->second.family]==&family)
            {
                static std::vector<BattleDraw> preparedSprites;
                preparedSprites.clear();
                try
                {
                    if(!(displayFlags&0x20) ||
                        (AppendSimulationParticles(found->second,fog,cameraX,cameraZ,preparedSprites) &&
                         (preparedSprites.empty() || HardwareFrameBridge::CaptureBattlePass(
                            target.lpSurface,target.lPitch,target.ScreenRect,preparedSprites,BattlePass::Particles))))
                    {
                        postSimSpriteUses+=static_cast<unsigned>(preparedSprites.size());
                        ReturnCall(b,4);
                        return;
                    }
                }
                catch(const std::bad_alloc&){/* Use the stock draw if the packet cannot be placed. */}
                return;
            }
        }
        // These certified virtual methods only draw. Engine updates, emitter
        // creation, lifetimes and all other particle families stay in place.
        static std::vector<BattleDraw> commands;
        commands.clear();
        try
        {
            if(displayFlags&0x20)
            {
                for(size_t i=0;i<count;++i)
                {
                    const auto* address=reinterpret_cast<const void*>(span.first+i*family.stride);
                    struct Particle {const BYTE* sequence;DWORD x,altitude,z;};
                    Particle particle={};
                    if(!Read(address,0,particle))return;
                    const int x=WholePixel(particle.x);
                    const int y=WholePixel(particle.z)-(WholePixel(particle.altitude)>>1);
                    const int sx=x-cameraX+128;
                    const int sy=y-cameraZ+32;
                    // Frustum-cull offscreen particles before fog lookup, GAF header
                    // reads, and CaptureBattlePass staging. When all particles in an
                    // emitter are offscreen, commands stays empty and skips stock draw.
                    if(sx<target.ScreenRect.left-256 || sx>target.ScreenRect.right+256 ||
                        sy<target.ScreenRect.top-256 || sy>target.ScreenRect.bottom+256)continue;
                    if(family.fog)
                    {
                        bool visible=false;
                        if(!ParticleVisible(fog,x,y,visible))return;
                        if(!visible)continue;
                    }
                    int frame=0;
                    if(!Read(address,family.frameOffset,frame) ||
                        !AppendBattleSprite(commands,particle.sequence,frame,static_cast<SHORT>(sx),
                            static_cast<SHORT>(sy),BattleSpriteMode::Blended))return;
                }
            }
            if(commands.empty() || HardwareFrameBridge::CaptureBattlePass(target.lpSurface,target.lPitch,target.ScreenRect,commands,BattlePass::Particles))
                ReturnCall(b,4);
        }
        catch(const std::bad_alloc&){/* The stock method can still draw the whole system. */}
    }
    void PrepareExplosionSprites(PInlineX86StackBuffer b,DWORD* args)
    {
        // Effect-pass split informed by Code-Herder's Impure Patch. The first
        // retail loop has already updated flying debris; the following loops
        // draw light and bodies. The full packet takes both loops while
        // preserving flashes first, then each model immediately before its sprite.
        if(!enabled || !b->Edx || b->Edx>3000 || b->Esi!=b->Ecx+4 ||
            !HardwareFrameBridge::CanReplaceCPU())return;
#ifndef TADR_MODEL_TEST
        // Recorder's ExplosionsGameUIExpand splices 0x420BA2/0x420C47 after DllMain
        // to widen explosion culling past GameSreen_Rect; fall back to stock if patched.
        static const BYTE kStockExplosionCall1[8]={0x57,0x56,0x50,0xE8,0x76,0x5B,0x09,0x00};
        static const BYTE kStockExplosionCall2[8]={0x57,0x53,0x50,0xE8,0xD1,0x5A,0x09,0x00};
        if(memcmp(reinterpret_cast<const void*>(0x00420BA2u),kStockExplosionCall1,sizeof(kStockExplosionCall1))!=0 ||
           memcmp(reinterpret_cast<const void*>(0x00420C47u),kStockExplosionCall2,sizeof(kStockExplosionCall2))!=0)return;
#endif
        const BYTE *root=nullptr,*program=nullptr;
        const void* targetAddress=nullptr;
        Screen target={};
        RECT visible={};
        DWORD count=0,cameraX=0,cameraZ=0;
        WORD displayFlags=0;
        if(!Read(MainStructSlot(),0,root) || reinterpret_cast<DWORD>(root)!=b->Eax ||
            !Read(reinterpret_cast<const void*>(b->Ecx),0,count) || count!=b->Edx ||
            !Read(args,0x28,targetAddress) || !Read(targetAddress,0,target) ||
            (!HardwareFrameBridge::HasCandidate() &&
             !(HardwareFrameBridge::NativeVulkanActive() && HardwareFrameBridge::WantsEffect(target.lpSurface,target.lPitch))) ||
            !Read(root,EngineOff::MainGameScreenRect,visible) || !Read(root,EngineOff::MainCameraX,cameraX) || !Read(root,EngineOff::MainCameraY,cameraZ) ||
            !Read(ProgramStructSlot(),0,program) || !Read(program,EngineOff::ProgramDisplayFlags,displayFlags))return;
        static std::vector<HardwareFrameBridge::BattleDraw> flashes,bodies;
        flashes.clear();bodies.clear();
        bool complete=true;
        try
        {
            const auto* packet=SimulationPacket(root);
            const auto* preparedBlasts=packet && packet->blastPool==reinterpret_cast<const void*>(b->Ecx) &&
                packet->blasts.size()==count?&packet->blasts:nullptr;
            for(unsigned i=0;i<count;++i)
            {
                BlastRecord record={};
                if(!Read(reinterpret_cast<const void*>(b->Esi),i*sizeof(record),record))return;
                const auto point=ProjectBlast(record.position,cameraX,cameraZ);
                const int x=point.x,y=point.y;
                if(x<visible.left || x>visible.right || y<visible.top || y>visible.bottom)continue;
                const auto* snapshot=preparedBlasts?&(*preparedBlasts)[i]:nullptr;
                if(snapshot && (snapshot->position!=record.position || snapshot->sourceModel!=record.model))snapshot=nullptr;
                auto append=[&](std::vector<BattleDraw>& out,const BlastAnimation& animation,
                                BattleSpriteMode mode,const BattleDraw* owned)
                {
                    if(!owned)return AppendBattleSprite(out,animation.sequence,animation.frame,x,y,mode);
                    if(owned->width)
                    {
                        out.push_back(*owned);
                        out.back().x+=x;out.back().y+=y;
                    }
                    return true;
                };
                if((displayFlags&0x80) && !append(flashes,record.flash,BattleSpriteMode::Light,snapshot && snapshot->flashFrame==record.flash.frame &&
                    snapshot->flashSequence==record.flash.sequence?&snapshot->flash:nullptr))return;
                if(!complete)continue;
                if(record.model)
                {
                    std::shared_ptr<const HardwareFrameBridge::Unit> model;
                    if(snapshot && snapshot->model && snapshot->angles==record.angles &&
                        packet->scale==ModelOptions::Scale() && packet->scaleY==ModelOptions::ScaleY())
                    {
                        model=snapshot->model;
                    }
                    else if(packet && packet->scale==ModelOptions::Scale() && packet->scaleY==ModelOptions::ScaleY())
                    {
                        HardwareFrameBridge::Unit liveModel;
                        if(ModelCapture::CaptureEffect(record.model,record.angles,liveModel))
                            model=std::make_shared<const HardwareFrameBridge::Unit>(std::move(liveModel));
                    }
#ifndef TADR_MODEL_TEST
                    else if(!packet && HardwareFrameBridge::NativeVulkanActive())
                    {
                        int32_t gameTime=0;
                        FastProjectiles::DebrisMotion dm;
                        if(Read(root,EngineOff::MainGameTime,gameTime))
                        {
                            const uint64_t blastId=static_cast<uint64_t>(b->Esi)+static_cast<uint64_t>(i)*sizeof(record);
                            FastProjectiles::ResolveBlastDebris(blastId,record.model,
                                record.position[0],record.position[1],record.position[2],
                                record.angles,gameTime,static_cast<int16_t>(cameraX),static_cast<int16_t>(cameraZ),dm);
                        }
                        std::shared_ptr<const VisualMotion::Track> safeMotion;
                        if(dm.motion && dm.motion->interpolate)
                        {
                            const int px=static_cast<int>(floorf(x-dm.motion->dx));
                            const int py=static_cast<int>(floorf(y-dm.motion->dy));
                            if(x-64>=target.ScreenRect.left && x+64<=target.ScreenRect.right &&
                               y-64>=target.ScreenRect.top && y+64<=target.ScreenRect.bottom &&
                               px-64>=target.ScreenRect.left && px+64<=target.ScreenRect.right &&
                               py-64>=target.ScreenRect.top && py+64<=target.ScreenRect.bottom)
                                safeMotion=dm.motion;
                        }
                        HardwareFrameBridge::Unit liveModel;
                        if(ModelCapture::CaptureEffect(record.model,record.angles,liveModel,safeMotion,0,
                            dm.previousPose,dm.currentTick,dm.currentTickStart,dm.poseIdentity))
                            model=std::make_shared<const HardwareFrameBridge::Unit>(std::move(liveModel));
                    }
#endif
                    if(!model)
                    {
                        complete=false;
                        continue;
                    }
                    BattleDraw body={};
                    body.x=x;body.y=y;body.model=std::move(model);
                    bodies.push_back(std::move(body));
                }
                complete=append(bodies,record.sprite,BattleSpriteMode::Keyed,
                    snapshot && snapshot->spriteFrame==record.sprite.frame &&
                    snapshot->spriteSequence==record.sprite.sequence?&snapshot->sprite:nullptr);
            }
            // Replay the two displaced stores. Both jump destinations use
            // the original explosion pass's remaining stack frame.
            args[4]=b->Ecx;
            args[5]=b->Esi;
            if(complete)
            {
                const size_t flashCount=flashes.size();
                flashes.insert(flashes.end(),bodies.begin(),bodies.end());
                if(HardwareFrameBridge::CaptureBattlePass(target.lpSurface,target.lPitch,target.ScreenRect,flashes,BattlePass::Explosions))
                {
                    b->rtnAddr_Pvoid=reinterpret_cast<void*>(0x420C9A);
                    return;
                }
                flashes.resize(flashCount);
            }
            if(HardwareFrameBridge::CaptureBattlePass(target.lpSurface,target.lPitch,target.ScreenRect,flashes,BattlePass::Flashes))
                b->rtnAddr_Pvoid=reinterpret_cast<void*>(0x420BE8);
        }
        catch(const std::bad_alloc&){/* The packet has not been committed. Keep the stock draw. */}
    }
    bool Installed(const Site& site,const InlineSingleHook& hook)
    {
        __try
        {
            const BYTE* p=reinterpret_cast<const BYTE*>(site.address);
            return p[0]==0xE9 && site.address+5+*reinterpret_cast<const DWORD*>(p+1)==reinterpret_cast<DWORD>(hook.m_HookRouter_Pproc);
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool Identity()
    {
#ifdef TADR_MODEL_TEST
        return false; // A standalone harness must never install retail hooks.
#else
        // Rely on image base plus per-site byte checks and code-range FNV
        // hashes in Install() rather than reading TotalA.exe from disk under
        // DllMain loader lock or hardcoding per-mod MD5s.
        return GetModuleHandleA(nullptr)==reinterpret_cast<HMODULE>(0x400000);
#endif
    }
    std::shared_ptr<const VisualMotion::Track> OutlineMotion(const DWORD* args)
    {
        if(!outlineFrameCertified)return {};
        DWORD caller=0;const void* position=nullptr;std::array<int32_t,3> relative={};
        // Verified 467A50 frame: line args+return, five saved DWORDs,
        // then caller return/target/relative-position (48/56 bytes).
        if(Read(args,48,caller) && caller==0x46A600 && Read(args,56,position) && Read(position,0,relative))
        {auto found=outlineMotion.find(relative);if(found!=outlineMotion.end())return found->second.second;}
        return {};
    }
    struct EffectBucketTimer
    {
        unsigned bucket;
        LARGE_INTEGER start;
        explicit EffectBucketTimer(unsigned b):bucket(b){QueryPerformanceCounter(&start);}
        ~EffectBucketTimer(){LARGE_INTEGER end;QueryPerformanceCounter(&end);HardwareFrameBridge::RecordEffectBucket(bucket,end.QuadPart-start.QuadPart);}
    };
    DWORD __stdcall FastGafPreflight(const DWORD* args,DWORD kind)
    {
        if(!armed || !game)return 2;
        const DWORD tid=__readfsdword(0x24);
        if(!gameThread || gameThread!=tid)return 2;
        if(replaying || shadowBlitSuppressed || Prepared())return 0;
        __try
        {
            const DWORD caller=args[0];
            if(caller>=0x459200 && caller<=0x4597E0)return 0;
            if(kind==Keyed && caller==0x004C6882u)return 0;
            const auto* screen=reinterpret_cast<const Screen*>(args[1]);
            const auto* frame=reinterpret_cast<const NativeStockDraws::Gaf*>(args[2]);
            if(!screen || !frame)return 0;
            const NativeStockDraws::Gaf image=*frame;
            if(image.subimages&255)return 0;
            // All current argument reads are bounded; no saved engine image pointer
            // is followed. Invalid and compound frames keep the certified observer.
            if(image.width>8192 || image.height>8192 || (image.width && image.height && !image.color))return 0;
            const Screen target=*screen;
            if((target.Width<640 || target.ScreenRect.left>=128) &&
                HardwareFrameBridge::OmitRetainedWorldSprite(target.lpSurface,target.lPitch))return 1;
            // LightGaf >= 256 pixels can be captured independently even without overlap.
            if(kind==LightGaf && static_cast<size_t>(image.width)*image.height>=256)return 0;
            const int x=static_cast<int>(args[3])-image.hotX;
            const int y=static_cast<int>(args[4])-image.hotY;
            if(HardwareFrameBridge::FastSkipNonOverlappingGaf(target.lpSurface,target.lPitch,target.ScreenRect,x,y,image.width,image.height))
                return 2;
            return 0;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    }
    DWORD __stdcall FastStockPreflight(const DWORD* args,DWORD kind)
    {
        if(!armed || !game)return 2;
        const DWORD tid=__readfsdword(0x24);
        if(!gameThread || gameThread!=tid)return 2;
        if(replaying)return 0;
        if(kind==NativeStockDraws::SolidRect)
            return HardwareFrameBridge::FastObserveSolidRect(args)?2:0;
        if(kind==OpaqueFillRect)
        {
            if(args[0]==0x004BF759u || args[0]==0x004BF795u)return 2;
            return HardwareFrameBridge::FastObserveSolidRect(args)?2:0;
        }
        if(kind==GrayRect || kind==DitherRect)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return 2;
            return HardwareFrameBridge::SkipStockRectangle(NativeStockDraws::Rect,args)?2:0;
        }
        if(kind==OpaqueGaf || kind==GrayGaf || kind==DitherGaf)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return 2;
            __try
            {
                const auto* screen=reinterpret_cast<const Screen*>(args[1]);
                const auto* frame=reinterpret_cast<const NativeStockDraws::Gaf*>(args[2]);
                if(!screen || !frame)return 0;
                const NativeStockDraws::Gaf image=*frame;
                if(image.subimages&255)return 2;
                if((kind==GrayGaf || kind==DitherGaf) && image.compressed)return 2;
                if(image.width>8192 || image.height>8192)return 0;
                const Screen target=*screen;
                const int x=static_cast<int>(args[3])-image.hotX;
                const int y=static_cast<int>(args[4])-image.hotY;
                if(HardwareFrameBridge::FastSkipNonOverlappingGaf(target.lpSurface,target.lPitch,target.ScreenRect,x,y,image.width,image.height))
                    return 2;
            }
            __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
            return 0;
        }
        if(kind==NativeStockDraws::Rect || kind==NativeStockDraws::Tile)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return 2;
            return HardwareFrameBridge::SkipStockRectangle(kind,args)?2:0;
        }
        if(kind==NativeStockDraws::Font)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return 2;
            return HardwareFrameBridge::FastObserveFont(args)?2:0;
        }
        if(kind==QueuedPolygon || kind==NativeStockDraws::TexturedQuad)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return 2;
            return HardwareFrameBridge::SkipStockPolygon(kind==QueuedPolygon?NativeStockDraws::Polygon:NativeStockDraws::TexturedQuad,args)?2:0;
        }
        if(kind==NativeStockDraws::Line)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return 2;
            return HardwareFrameBridge::SkipStockLine(args)?2:0;
        }
        return 0;
    }
    std::array<float,4> OutlineFractions(const DWORD* args,const std::shared_ptr<const VisualMotion::Track>& motion)
    {
        if(!outlineFrameCertified || !motion || !motion->displayGrid || !motion->interpolate)return {};
        DWORD caller=0;const BYTE* main=nullptr;const void *position=nullptr,*corners=nullptr;std::array<int32_t,3> relative={};std::array<std::array<int32_t,3>,4> raw={};int xy[4]={};
        if(!Read(args,0,caller) || !Read(args,56,position) || !Read(position,0,relative) || !Read(args,8,xy) ||
            !Read(MainStructSlot(),0,main) || !Read(main,EngineOff::MainModelCorners,corners) || !Read(corners,0,raw))return {};
        unsigned edge=caller==0x467B07?0:caller==0x467B1E?1:caller==0x467B35?2:caller==0x467B4B?3:4;if(edge==4)return {};
        std::array<float,4> result={};
        for(unsigned end=0;end<2;++end)
        {
            const auto& corner=raw[(edge+end)%4];int64_t x=static_cast<int64_t>(relative[0])+corner[0],z=static_cast<int64_t>(relative[2])-corner[2],height=static_cast<int64_t>(relative[1])+corner[1];
            for(int64_t v:{x,z,height})if(v<INT32_MIN || v>INT32_MAX)return {};
            int expectedX=static_cast<int16_t>(static_cast<uint32_t>(x)>>16)+128;
            int expectedY=static_cast<int16_t>(static_cast<uint32_t>(z)>>16)-(static_cast<int16_t>(static_cast<uint32_t>(height)>>16)>>1)+32;
            if(xy[end*2]!=expectedX || xy[end*2+1]!=expectedY)return {};
            result[end*2]=static_cast<float>(x/65536.0+128-motion->x-expectedX);
            result[end*2+1]=static_cast<float>((z-height*.5)/65536.0+32-motion->y-expectedY);
            if(fabsf(result[end*2])>3 || fabsf(result[end*2+1])>3)return {};
        }
        return result;
    }
    struct SelectionLineInputs
    {
        unsigned edge=4;
        Screen target={};
        int xy[4]={};
        BYTE color=0;
        DWORD rgba=0;
        bool hasOutline=false;
        std::array<int32_t,3> relative={};
        std::array<std::array<int32_t,3>,4> raw={};
    };
    bool ReadSelectionLineInputs(const DWORD* args,bool wantOutline,SelectionLineInputs& out)
    {
        __try
        {
            const DWORD caller=args[0];
            out.edge=caller==0x467B07?0:caller==0x467B1E?1:caller==0x467B35?2:caller==0x467B4B?3:4;
            if(out.edge==4)return false;
            const void* screenPtr=reinterpret_cast<const void*>(args[1]);
#ifdef TADR_MODEL_TEST
            screenPtr=ModelTestHost::Address(screenPtr);
#endif
            const auto* screen=reinterpret_cast<const Screen*>(screenPtr);
            if(!screen)return false;
            out.target=*screen;
            out.xy[0]=static_cast<int>(args[2]);out.xy[1]=static_cast<int>(args[3]);
            out.xy[2]=static_cast<int>(args[4]);out.xy[3]=static_cast<int>(args[5]);
            out.color=static_cast<BYTE>(args[6]);
            const void* mainSlot=MainStructSlot();
#ifdef TADR_MODEL_TEST
            mainSlot=ModelTestHost::Address(mainSlot);
            if(!mainSlot)return false;
#endif
            const BYTE* main=*reinterpret_cast<const BYTE* const*>(mainSlot);
#ifdef TADR_MODEL_TEST
            main=static_cast<const BYTE*>(ModelTestHost::Address(main));
#endif
            if(!main)return false;
            out.rgba=*reinterpret_cast<const DWORD*>(main+EngineOff::MainWorldPalette+static_cast<size_t>(out.color)*4);
            if(wantOutline && args[12]==0x46A600)
            {
                const void* posPtr=reinterpret_cast<const void*>(args[14]);
                const void* cornersPtr=*reinterpret_cast<const void* const*>(main+EngineOff::MainModelCorners);
#ifdef TADR_MODEL_TEST
                posPtr=ModelTestHost::Address(posPtr);
                cornersPtr=ModelTestHost::Address(cornersPtr);
#endif
                const auto* position=reinterpret_cast<const std::array<int32_t,3>*>(posPtr);
                const auto* corners=reinterpret_cast<const std::array<std::array<int32_t,3>,4>*>(cornersPtr);
                if(position && corners){out.relative=*position;out.raw=*corners;out.hasOutline=true;}
            }
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    void Process(PInlineX86StackBuffer b,const Site& site)
    {
        if(!InterlockedCompareExchange(&armed,0,0))return;
        const DWORD* args=reinterpret_cast<const DWORD*>(b->Esp);
        if(site.kind<Commit)
        {
            if(site.kind==NativeStockDraws::Particles)
            {
                if(game && gameThread==__readfsdword(0x24))
                {
                    WORD layer=0;
                    if(Read(args,8,layer)){if(layer==6)HardwareFrameBridge::MarkEffectsSubPhase(0);else if(layer==7)HardwareFrameBridge::MarkEffectsSubPhase(2);}
                }
#ifndef TADR_MODEL_TEST
                if(FastParticles::IsInstalled())
                {
                    EffectBucketTimer timer(0);
                    if(FastParticles::DrawLayer(args)){ReturnCall(b,8);return;}
                }
#endif
                if(game && gameThread==__readfsdword(0x24))
                {
                    EffectBucketTimer timer(0);
                    if(DrawSimulationParticleBank(args)){ReturnCall(b,8);return;}
                }
            }
            if(site.kind==NativeStockDraws::TexturedQuad && game && gameThread==__readfsdword(0x24))
            {
                EffectBucketTimer timer(5);
                const int quadStatus=HardwareFrameBridge::CaptureOrSkipStockTexturedQuad(args);
                if(quadStatus>0)
                {
                    HardwareFrameBridge::CountStockCommand(NativeStockDraws::TexturedQuad,false);
                    ReturnCall(b,16);
                    return;
                }
                if(quadStatus==0)
                {
                    HardwareFrameBridge::CountStockCommand(NativeStockDraws::TexturedQuad,true);
                    return;
                }
            }
            if(site.kind==NativeStockDraws::Line && game && gameThread==__readfsdword(0x24))
            {
                const int lineStatus=HardwareFrameBridge::CaptureOrObserveStockLine(args);
                if(lineStatus>0)
                {
                    HardwareFrameBridge::CountStockCommand(NativeStockDraws::Line,false);
                    ReturnCall(b,0);
                    return;
                }
                if(lineStatus==0)
                {
                    HardwareFrameBridge::CountStockCommand(NativeStockDraws::Line,true);
                    return;
                }
            }
            NativeStockDraws::PreservedObserve(static_cast<NativeStockDraws::Kind>(site.kind),args);
            return;
        }
        if(!InterlockedCompareExchange(&game,0,0))return;
        const DWORD tid=__readfsdword(0x24);
        if(!gameThread){if(site.kind!=Compose)return;gameThread=tid;}if(gameThread!=tid)return;
        if(site.kind==EarlySubject){PrepareEarly(b,args);return;}
        if(site.kind==ExplosionSprites){HardwareFrameBridge::MarkEffectsSubPhase(1);EffectBucketTimer timer(2);PrepareExplosionSprites(b,reinterpret_cast<DWORD*>(b->Esp));return;}
        if(site.kind>=FlareSprites && site.kind<=UnmaskedSmokeSprites)
        {EffectBucketTimer timer(1);PrepareParticleSprites(b,args,spriteFamilies[site.kind-FlareSprites]);return;}
        if(site.kind==SimulationStart || site.kind==SimulationEnd)
        {
            const BYTE* root=nullptr;
            DWORD tick=0;
            if(!Read(MainStructSlot(),0,root) || !Read(root,EngineOff::MainGameTime,tick))return;
            if(site.kind==SimulationEnd)
            {
                HardwareFrameBridge::NoteSimulationEnd(tick);
#ifdef TADR_MODEL_TEST
                const bool ready=testPostSimulationCapture;
                if(enabled && !viewportCovered && ready)PublishPostSimulation(root,tick);
                else postSimulation.reset();
#else
                // In live gameplay, PrepareEarly, PrepareParticleSprites (viewport-culled),
                // and PrepareExplosionSprites capture only visible draw items on demand,
                // avoiding per-tick full-map SimRenderPacket allocations (~1.4 ms/frame).
                postSimulation.reset();
#endif
            }
            else
            {
                DWORD due=0;
                if(Read(root,EngineOff::MainDeltaTime,due) && due>0 && due<=5)HardwareFrameBridge::NoteSimulationStart(tick);
            }
            return;
        }
        if(site.kind>=GroundPass && site.kind<=OverlaysPass)
        {
            HardwareFrameBridge::MarkWorldDrawPhase(static_cast<unsigned>(site.kind-GroundPass));
            return;
        }
        if(site.kind==SceneInputs){CaptureSceneInputs(args);return;}
        if(site.kind==SceneVisitFirst || site.kind==SceneVisitSecond)
        {
            TraceSceneVisit(args,site.kind==SceneVisitFirst);
            DrawSimulationUnit(b,args,site);
            return;
        }
        if(site.kind==QueuedPolygon)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return;
            EffectBucketTimer timer(5);
            const int polyStatus=HardwareFrameBridge::CaptureOrSkipStockPolygon(args);
            if(polyStatus>0)
            {
                HardwareFrameBridge::CountStockCommand(NativeStockDraws::Polygon,false);
                ReturnCall(b,16);
                return;
            }
            if(polyStatus==0)
            {
                HardwareFrameBridge::CountStockCommand(NativeStockDraws::Polygon,true);
                return;
            }
            bool relevant=NativeStockDraws::Relevant(NativeStockDraws::Polygon,args);
            HardwareFrameBridge::CountStockCommand(NativeStockDraws::Polygon,!relevant);
            if(relevant)NativeStockDraws::Observe(NativeStockDraws::Polygon,args);
            return;
        }
        if(site.kind==ShadowCache)
        {
            const void* object=nullptr;if(!enabled || !Read(args,4,object))return;
            if(!ShadowScratchSafe(reinterpret_cast<void*>(b->Ecx),object))
            {shadowBlitSuppressed=true;ReturnCall(b,8);static unsigned unsafe=0;if(++unsafe<=12)IDDrawSurface::OutptFmtTxt("[Models] unsafe CPU shadow generation omitted object=%p",object);}return;
        }
        if(site.kind==ShadowCut)
        {
            DWORD caller=0;const NativeShadowCut::Frame* source=nullptr;NativeShadowCut::Frame* destination=nullptr;int x=0,y=0;
            if(!enabled || !Read(args,0,caller) || caller!=0x45A853 || !Read(args,4,source) || !Read(args,8,destination) || !Read(args,12,x) || !Read(args,16,y))return;
            if(!NativeShadowCut::Cut(source,destination,x,y)){static unsigned invalid=0;if(++invalid<=12)IDDrawSurface::OutptFmtTxt("[Models] invalid shadow cut omitted source=%p destination=%p",source,destination);}
            ReturnCall(b,16);return;
        }
        if(site.kind==SelectionLine)
        {
            if(!enabled)return;
            SelectionLineInputs in;
            if(!ReadSelectionLineInputs(args,outlineFrameCertified,in))return;
            if(HardwareFrameBridge::OmitRetainedWorldSprite(in.target.lpSurface,in.target.lPitch)){b->Eax=1;ReturnCall(b,24);return;}
            std::shared_ptr<const VisualMotion::Track> motion;
            std::array<float,4> fractions={};
            if(in.hasOutline)
            {
                if(lastOutlineValid && lastOutlineRelative==in.relative)motion=lastOutlineMotion;
                else
                {
                    auto found=outlineMotion.find(in.relative);
                    motion=found!=outlineMotion.end()?found->second.second:std::shared_ptr<const VisualMotion::Track>{};
                    lastOutlineValid=true;lastOutlineRelative=in.relative;lastOutlineMotion=motion;
                }
                if(motion && motion->displayGrid && motion->interpolate)
                {
                    bool ok=true;
                    for(unsigned end=0;end<2;++end)
                    {
                        const auto& corner=in.raw[(in.edge+end)%4];
                        int64_t x=static_cast<int64_t>(in.relative[0])+corner[0],z=static_cast<int64_t>(in.relative[2])-corner[2],height=static_cast<int64_t>(in.relative[1])+corner[1];
                        if(x<INT32_MIN || x>INT32_MAX || z<INT32_MIN || z>INT32_MAX || height<INT32_MIN || height>INT32_MAX){ok=false;break;}
                        int expectedX=static_cast<int16_t>(static_cast<uint32_t>(x)>>16)+128;
                        int expectedY=static_cast<int16_t>(static_cast<uint32_t>(z)>>16)-(static_cast<int16_t>(static_cast<uint32_t>(height)>>16)>>1)+32;
                        if(in.xy[end*2]!=expectedX || in.xy[end*2+1]!=expectedY){ok=false;break;}
                        fractions[end*2]=static_cast<float>(x/65536.0+128-motion->x-expectedX);
                        fractions[end*2+1]=static_cast<float>((z-height*.5)/65536.0+32-motion->y-expectedY);
                        if(fabsf(fractions[end*2])>3 || fabsf(fractions[end*2+1])>3){ok=false;break;}
                    }
                    if(!ok)fractions={};
                }
            }
            if(HardwareFrameBridge::CaptureSelectionLineRgba(in.target.lpSurface,in.target.lPitch,in.target.ScreenRect,in.xy[0],in.xy[1],in.xy[2],in.xy[3],in.color,in.rgba,motion,fractions)){b->Eax=1;ReturnCall(b,24);}return;
        }
        if(site.kind==EffectModel)
        {
            EffectBucketTimer timer(3);
            Screen target={};const void *screen=nullptr,*position=nullptr,*node=nullptr,*rotation=nullptr;
            std::array<int,3> offset={};std::array<WORD,3> angles={};
            if(!enabled || !Read(args,4,screen) || !Read(screen,0,target))return;
            if(HardwareFrameBridge::OmitRetainedWorldSprite(target.lpSurface,target.lPitch)){ReturnCall(b,16);return;}
            if(!HardwareFrameBridge::WantsEffect(target.lpSurface,target.lPitch) || !Read(args,8,position) || !Read(position,0,offset) ||
                !Read(args,12,node) || !Read(args,16,rotation) || !Read(rotation,0,angles))return;
            HardwareFrameBridge::Unit unit;
            auto whole=[](int value){return static_cast<SHORT>(static_cast<unsigned>(value)>>16);};
            if(ModelCapture::CaptureEffect(node,angles,unit) && HardwareFrameBridge::CaptureEffect(std::move(unit),target.lpSurface,target.lPitch,target.ScreenRect,
                whole(offset[0])+128,whole(offset[2])-(whole(offset[1])>>1)+32))ReturnCall(b,16);
            return;
        }
        if(site.kind==NanoBegin)
        {
#ifdef TADR_MODEL_TEST
            if(testNanoLegacyDispatch)
            {
                Screen target={};RECT rect={};const void *screen=nullptr,*bounds=nullptr;DWORD color=0;
                if(Read(args,0,screen) && Read(screen,0,target) && Read(args,4,bounds) && Read(bounds,0,rect) && Read(args,8,color) && rect.right!=LONG_MAX && rect.bottom!=LONG_MAX)
                {++rect.right;++rect.bottom;HardwareFrameBridge::BeginNano(target.lpSurface,target.lPitch,target.ScreenRect,rect,static_cast<BYTE>(color));}
                return;
            }
#endif
            if(HardwareFrameBridge::WriteStockNano(reinterpret_cast<const DWORD*>(args)))
            {b->Eax=1;NativeModelDispatch::SkipCall(b,12,reinterpret_cast<void*>(site.address+site.size));}
            return;
        }
        if(site.kind==NanoEnd){HardwareFrameBridge::EndNano();return;}
        if(site.kind==PieceBegin)
        {
            const void *object=nullptr,*target=nullptr;Screen surface={};
            if(Read(args,0,object) && Read(args,4,target) && Read(target,0,surface))HardwareFrameBridge::BeginDirectPiece(SubjectIdentity(object),surface.lpSurface,surface.lPitch);
            else HardwareFrameBridge::BeginDirectPiece(nullptr,nullptr,0);
            if(HardwareFrameBridge::ReplacedPiece())NativeModelDispatch::SkipPiece(b,reinterpret_cast<void*>(site.address+site.size));return;
        }
        if(site.kind==PieceEnd){HardwareFrameBridge::EndDirectPiece();return;}
        if(site.kind==Raster || site.kind==BuildPicture)
        {
            DWORD caller=0;const void* object=nullptr;unsigned offset=site.kind==Raster?8:4;
            const void* bitmap=nullptr;
            if(Read(args,0,caller) && caller>=0x459200 && caller<0x4597B0 && Read(args,offset,object) && Owned(object) &&
                (site.kind!=BuildPicture || (Read(object,EngineOff::ObjectBodyImage,bitmap) && bitmap)))
            {deferred[prepared].used=true;b->Eax=1;ReturnCall(b,site.kind==Raster?16:12);}return;
        }
        if(site.kind==Commit)
        {
            pending=nullptr;prepared=static_cast<size_t>(-1);shadowBlitSuppressed=false;DWORD caller=0;const BYTE *object=nullptr,*unit=nullptr,*definition=nullptr;
            if(!Read(args,0,caller) || caller!=0x45894D || !Read(args,8,object))return;
            const void* identity=SubjectIdentity(object);
            HardwareFrameBridge::BeginSubject(identity);
            char type[33]={};std::array<char,32> name={};
            if(enabled && Read(object,EngineOff::ObjectOwner,unit) && Read(unit,EngineOff::UnitType,definition) && Read(definition,EngineOff::UnitDefName,name))
            {memcpy(type,name.data(),name.size());if(HardwareFrameBridge::WantsUnit(type,identity)){pending=object;strcpy_s(pendingType,type);}}
            if(enabled && HardwareFrameBridge::OmitRetainedFrameModel()){ReturnCall(b,24);return;}
            if(pending && ModelReplayState::DropInvalidCachedSource(const_cast<BYTE*>(object)))
            {static unsigned badCaches=0;if(++badCaches<=12)IDDrawSurface::OutptFmtTxt("[Models] invalid model cache handles dropped object=%p type=%s",object,type);pending=nullptr;ReturnCall(b,24);return;}
            HardwareFrameBridge::BeginSubject(identity);if(pending)Prepare(object,b,args);return;
        }
        if(site.kind==CommitDone){pending=nullptr;HardwareFrameBridge::EndSubject();prepared=static_cast<size_t>(-1);return;}
        if(site.kind==Compose)
        {
            if(sceneAudit)ResetSceneAudit();
            const bool uncovered=!InterlockedCompareExchange(&viewportCovered,0,0);
            if(enabled && uncovered && InterlockedCompareExchange(&game,0,0))
                HardwareFrameBridge::SceneHardware(true);
            if(enabled && uncovered){ModelCapture::ObserveTick();ObserveMotionTick();}
            struct Prefix {unsigned width,height;int pitch;const void* pixels;};Prefix frame={};
            if(enabled && uncovered && Read(reinterpret_cast<void*>(b->Esp),0x34,frame))HardwareFrameBridge::FrameComposing(frame.pixels,frame.width,frame.height,frame.pitch);
            else HardwareFrameBridge::FrameComposing(nullptr,0,0,0);
            deferred.clear();outlineMotion.clear();lastOutlineValid=false;lastOutlineMotion.reset();prepared=static_cast<size_t>(-1);return;
        }
        if(site.kind==DisplayCopy)
        {
            Screen destination={},source={};const DWORD* callArgs=reinterpret_cast<const DWORD*>(b->Esp);
            if(Read(reinterpret_cast<void*>(callArgs[0]),0,destination) && Read(reinterpret_cast<void*>(callArgs[1]),0,source))
                HardwareFrameBridge::ObserveFrameCopy(destination.lpSurface,static_cast<unsigned>(destination.Width),static_cast<unsigned>(destination.Height),destination.lPitch,source.lpSurface,static_cast<unsigned>(source.Width),static_cast<unsigned>(source.Height),source.lPitch,callArgs[2],callArgs[3]);return;
        }
        if(site.kind==DisplayCopied)
        {
            if(sceneAudit)
            {
                HardwareFrameBridge::PublishSimulationAudit(std::move(sceneAudit));
                ResetSceneAudit();
            }
            HardwareFrameBridge::FrameCopied();
            return;
        }
        if(site.kind==OpaqueFillRect)
        {
            if(args[0]==0x004BF759u || args[0]==0x004BF795u)return;
            if(HardwareFrameBridge::HasCandidate() && !HardwareFrameBridge::OwnDirectPiece())
            {
                bool relevant=NativeStockDraws::Relevant(NativeStockDraws::SolidRect,args);
                HardwareFrameBridge::CountStockCommand(NativeStockDraws::SolidRect,!relevant);
                if(relevant)NativeStockDraws::Observe(NativeStockDraws::SolidRect,args);
            }
            return;
        }
        if(site.kind==GrayRect || site.kind==DitherRect)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return;
            if(site.kind==GrayRect?HardwareFrameBridge::CaptureGrayRect(args):HardwareFrameBridge::CaptureDitherRect(args))
            {
                HardwareFrameBridge::CountStockCommand(NativeStockDraws::Rect,false);
                return;
            }
            bool relevant=NativeStockDraws::Relevant(NativeStockDraws::Rect,args);
            HardwareFrameBridge::CountStockCommand(NativeStockDraws::Rect,!relevant);
            if(relevant)NativeStockDraws::Observe(NativeStockDraws::Rect,args);
            return;
        }
        if(site.kind==GrayGaf || site.kind==DitherGaf)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return;
            if(site.kind==GrayGaf?HardwareFrameBridge::CaptureGraySprite(args):HardwareFrameBridge::CaptureDitherSprite(args))
            {
                HardwareFrameBridge::CountStockCommand(NativeStockDraws::Image,false);
                return;
            }
            bool relevant=NativeStockDraws::Relevant(NativeStockDraws::Image,args);
            HardwareFrameBridge::CountStockCommand(NativeStockDraws::Image,!relevant);
            if(relevant)NativeStockDraws::Observe(NativeStockDraws::Image,args);
            return;
        }
        if(site.kind==OpaqueGaf)
        {
            if(!HardwareFrameBridge::HasCandidate() || HardwareFrameBridge::OwnDirectPiece())return;
            Screen target={};NativeStockDraws::Gaf image={};const void *screen=nullptr,*frame=nullptr;int x=0,y=0;
            if(Read(args,4,screen) && Read(screen,0,target) && Read(args,8,frame) && Read(frame,0,image) && Read(args,12,x) && Read(args,16,y))
            {
                if(image.subimages&255)return;
                if(image.width<=8192 && image.height<=8192)
                {
                    // Retail 0x4B8150 (DrawFrameOpaque) never reads destination pixels:
                    // uncompressed blits via FUN_004cbdd1 (opaque rect copy), compressed
                    // blits via FUN_004cc51d (RLE keyed overwrite). Zero CPU recovery.
                    HardwareFrameBridge::CountStockCommand(NativeStockDraws::Image,false);
                    const int dx=x-image.hotX,dy=y-image.hotY;
                    if(!image.compressed)
                    {
                        RECT bounds={dx,dy,dx+static_cast<LONG>(image.width),dy+static_cast<LONG>(image.height)};
                        RECT clip={target.ScreenRect.left,target.ScreenRect.top,target.ScreenRect.right+1,target.ScreenRect.bottom+1},clipped={};
                        if(IntersectRect(&clipped,&bounds,&clip))
                            HardwareFrameBridge::ObserveWrite(target.lpSurface,target.lPitch,clipped);
                    }
                    else
                    {
                        HardwareFrameBridge::ObserveImageWrite(target.lpSurface,target.lPitch,target.ScreenRect,dx,dy,image.width,image.height,image.color,image.key,true,false);
                    }
                    return;
                }
            }
            bool relevant=NativeStockDraws::Relevant(NativeStockDraws::Image,args);
            HardwareFrameBridge::CountStockCommand(NativeStockDraws::Image,!relevant);
            if(relevant)NativeStockDraws::Observe(NativeStockDraws::Image,args);
            return;
        }
        if(site.kind==RemappedGaf)
        {
            Screen target={};NativeStockDraws::Gaf image={};const void *screen=nullptr,*frame=nullptr;int x=0,y=0,row=-1;const BYTE* display=nullptr;WORD flags=0;
            if(Read(ProgramStructSlot(),0,display) && Read(display,EngineOff::ProgramDisplayFlags,flags) && !(flags&0x80))return;
            if(Read(args,4,screen) && Read(screen,0,target) && Read(args,8,frame) && Read(frame,0,image) && Read(args,12,x) && Read(args,16,y) && Read(args,20,row) && !(image.subimages&255) && ValidImage(image))
            {
                if(row>=0 && row<32 && HardwareFrameBridge::TryCpuWorldSprite(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,image.compressed!=0,row)){ReturnCall(b,20);return;}
                if(image.compressed)
                {
                    // The retail RLE path writes row[src], without reading dst.
                    // Exclude its exact emitted coverage; recovering the model
                    // first only reconstructs pixels immediately overwritten.
                    HardwareFrameBridge::CountStockCommand(NativeStockDraws::Image,false);
                    HardwareFrameBridge::ObserveRemappedSpriteWrite(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key);return;
                }
            }
            if(HardwareFrameBridge::HasCandidate() && !HardwareFrameBridge::OwnDirectPiece())
            {bool relevant=NativeStockDraws::Relevant(NativeStockDraws::Image,args);HardwareFrameBridge::CountStockCommand(NativeStockDraws::Image,!relevant);if(relevant)NativeStockDraws::Observe(NativeStockDraws::Image,args);}
            return; // Callback already preserves complete FP/SIMD state.
        }
        if(site.kind==Keyed || site.kind==Tinted || site.kind==LightGaf)
        {
            if(site.kind==Tinted && shadowBlitSuppressed)
            {
                DWORD caller=0;const void* image=nullptr;
                if(Read(args,0,caller) && caller>=0x459200 && caller<0x4597AB && caller!=0x4593BF && Read(args,8,image) && !image)
                {shadowBlitSuppressed=false;ReturnCall(b,16);return;}
            }
            DWORD bodyCaller=0;
            if(Prepared() && Read(args,0,bodyCaller) && ((site.kind==Keyed && (bodyCaller==0x4597B0 || bodyCaller==0x4593A9)) ||
                (site.kind==Tinted && (bodyCaller==0x4593BF || bodyCaller==0x4597D8))))
            {deferred[prepared].used=true;ReturnCall(b,16);return;}
            Screen target={};NativeStockDraws::Gaf image={};const void *targetAddress=nullptr,*imageAddress=nullptr;DWORD caller=0;int x=0,y=0;
            if(!Read(args,0,caller) || !Read(args,4,targetAddress) || !Read(targetAddress,0,target) || !Read(args,8,imageAddress) || !Read(imageAddress,0,image) || !Read(args,12,x) || !Read(args,16,y))return;
            if(site.kind==Keyed && caller==0x004C6882u)
            {
                const bool validCursor=!(image.subimages&255) && target.Width>0 && target.Height>0 && ValidImage(image);
                if(HardwareFrameBridge::HandleEngineCursorBlit(image.hotX,image.hotY,validCursor?image.width:0u,validCursor?image.height:0u,validCursor?image.color:nullptr,image.key,image.compressed!=0))
                {ReturnCall(b,16);return;}
            }
            if(site.kind==Keyed && !(image.subimages&255) && HardwareFrameBridge::CapturePreviewImage(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,image.compressed!=0))
            {ReturnCall(b,16);return;}
            if(HardwareFrameBridge::TracksPixels(target.lpSurface,target.lPitch) && !ValidImage(image))
            {
                static unsigned badImages=0;if(++badImages<=8)IDDrawSurface::OutptFmtTxt("[Models] omitted invalid world GAF caller=%08lX image=%p children=%u pixels=%p",caller,imageAddress,image.subimages&255,image.color);
                ReturnCall(b,16);return;
            }
            // These entry points are no-ops when their display table is disabled.
            // Preserve that gate before recording native light/alpha layers.
            if(site.kind==Tinted || site.kind==LightGaf)
            {
                const BYTE* display=nullptr;WORD flags=0;
                if(Read(ProgramStructSlot(),0,display) && Read(display,EngineOff::ProgramDisplayFlags,flags) && !(flags&(site.kind==Tinted?0x20:0x80)))return;
            }
            bool body=(site.kind==Keyed?(caller==0x4597B0 || caller==0x4593A9):(caller==0x4593BF || caller==0x4597D8)) && !image.compressed && !image.subimages;
            if(!body && !(image.subimages&255))
            {
                EffectBucketTimer timer(4);
                if((target.Width<640 || target.ScreenRect.left>=128) &&
                    HardwareFrameBridge::OmitRetainedWorldSprite(target.lpSurface,target.lPitch)){ReturnCall(b,16);return;}
                bool blended=site.kind==Tinted,lighting=site.kind==LightGaf;
                bool shadow=blended && caller>=0x459200 && caller<0x4597B0;
                if(HardwareFrameBridge::CaptureWorldSprite(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,image.compressed!=0,blended,{},shadow,lighting,lighting,true))
                {ReturnCall(b,16);return;}
                HardwareFrameBridge::RecordStockWorldSprite(target.lpSurface,target.lPitch,image.width,image.height,lighting);
                // Pure keyed writes do not read destination pixels. At an
                // admission/budget limit they can overwrite exact CPU spans
                // without reconstructing all native effects behind each span.
                if(site.kind==Keyed && HardwareFrameBridge::TryCpuWorldSprite(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,image.compressed!=0,-1,true)){ReturnCall(b,16);return;}
                if(site.kind==Tinted || site.kind==LightGaf)
                {
                    if(HardwareFrameBridge::MayOverlap(target.lpSurface,target.lPitch,x-image.hotX,y-image.hotY,x-image.hotX+image.width,y-image.hotY+image.height))
                    {
                        HardwareFrameBridge::NoteStockGaf(caller,site.address,image.width,image.height,image.compressed!=0);
                        HardwareFrameBridge::ObserveImageWrite(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,image.compressed!=0,true);
                    }
                    return;
                }
            }
            if((site.kind==Tinted || site.kind==LightGaf) && !body)
            {
                return;
            }
            if(body && pending && HardwareFrameBridge::CanCaptureSubject(target.lpSurface,target.lPitch))
            {
                HardwareFrameBridge::Unit captured;
                if(ModelCapture::Capture(pending,image.width,image.height,image.hotX,image.hotY,image.key,image.depth!=nullptr,captured))
                {
                    if(site.kind==Tinted && captured.opacity>=1)
                    {HardwareFrameBridge::ObserveImageWrite(target.lpSurface,target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,image.color,image.key,false,true);pending=nullptr;return;}
                    // First-spawn cache creation happens after the entry hook.
                    // Retain its now-valid source for any later effect recovery.
                    const void* pendingIdentity=SubjectIdentity(pending);
                    for(auto it=deferred.rbegin();it!=deferred.rend();++it)if(it->identity==pendingIdentity)
                    {const void* bitmap=nullptr;NativeStockDraws::Gaf cache={};if(Read(pending,EngineOff::ObjectBodyImage,bitmap) && Read(bitmap,0,cache)){it->bitmap=bitmap;it->bitmapPixels=cache.color;}RecordOwned(*it,captured);break;}
                    HardwareFrameBridge::Publish(std::move(captured));
                }
                else CaptureRefusal(ModelCapture::LastRefusal());
                pending=nullptr;
            }
            if(image.subimages&255)return;
            HardwareFrameBridge::ObserveBlit(target.lpSurface,static_cast<unsigned>(target.Width),static_cast<unsigned>(target.Height),target.lPitch,target.ScreenRect,x-image.hotX,y-image.hotY,image.width,image.height,caller,body,image.hotX,image.hotY,image.key,image.color,image.compressed!=0);
        }
    }
    void SafeProcess(PInlineX86StackBuffer b,const Site& site)
    {try{Process(b,site);}catch(...){HardwareFrameBridge::RejectCandidate("model-capture-allocation");pending=nullptr;}}
    int __stdcall Callback(PInlineX86StackBuffer b)
    {
        const Site* site=static_cast<const Site*>(b->myInlineHookClass_Pish->ParamOfHook);if(!site)return 0;
        if(replaying)
        {
            DWORD caller=0;
            if(site->kind==Tinted && Read(reinterpret_cast<void*>(b->Esp),0,caller) && caller>=0x459200 && caller<0x4597B0)
            {ReturnCall(b,16);return X86STRACKBUFFERCHANGE;}
            return 0;
        }
        // Stock observers already preserve FPU/SSE. Do not pay for a second
        // 512-byte save/reset/restore on every face, particle and image.
        const DWORD tid=__readfsdword(0x24);
        const bool handleStockCapture=(site->kind==NativeStockDraws::Line || site->kind==NativeStockDraws::TexturedQuad) &&
            game && gameThread==tid;
        if(site->kind<Commit && !handleStockCapture && (site->kind!=NativeStockDraws::Particles ||
            (
#ifndef TADR_MODEL_TEST
            !FastParticles::IsInstalled() &&
#endif
            (gameThread!=tid || !postSimulation))))
        {
            if(site->kind==NativeStockDraws::Particles && game && gameThread==tid)
            {
                WORD layer=0;
                if(Read(reinterpret_cast<const DWORD*>(b->Esp),8,layer)){if(layer==6)HardwareFrameBridge::MarkEffectsSubPhase(0);else if(layer==7)HardwareFrameBridge::MarkEffectsSubPhase(2);}
            }
            NativeStockDraws::PreservedObserve(static_cast<NativeStockDraws::Kind>(site->kind),reinterpret_cast<const DWORD*>(b->Esp));return 0;
        }
        if(site->kind==QueuedPolygon && armed && game && gameThread==tid &&
            HardwareFrameBridge::SkipStockPolygon(NativeStockDraws::Polygon,reinterpret_cast<const DWORD*>(b->Esp)))return 0;
#ifndef TADR_MODEL_TEST
        if(site->kind>=FlareSprites && site->kind<=UnmaskedSmokeSprites && armed && game && gameThread==tid &&
            FastSkipOffscreenParticles(reinterpret_cast<const DWORD*>(b->Esp),reinterpret_cast<const void*>(b->Ecx),spriteFamilies[site->kind-FlareSprites]))
        {
            ReturnCall(b,4);
            return X86STRACKBUFFERCHANGE;
        }
#endif
        // EndNano is an integer-only flag store. It neither enters the CRT nor
        // touches FP/SIMD state; saving/restoring 512 bytes here was paid once
        // for every particle, even when BeginNano had declined capture.
        if(site->kind==NanoEnd
#ifdef TADR_MODEL_TEST
            && !testNanoLegacyDispatch
#endif
            )
        {
            if(armed && game && gameThread==tid)HardwareFrameBridge::EndNano();
            return 0;
        }
        DWORD error=GetLastError(),csr=0x1F80,initialEsp=b->Esp;void* initialReturn=b->rtnAddr_Pvoid;__declspec(align(16)) BYTE saved[512];
        __asm {lea eax,saved}
        __asm {fxsave [eax]}
        __asm {fninit}
        __asm {ldmxcsr csr}
        __try{__try{SafeProcess(b,*site);}__except(EXCEPTION_EXECUTE_HANDLER){HardwareFrameBridge::RejectCandidate("model-observer-exception");}}
        __finally{__asm {lea eax,saved} __asm {fxrstor [eax]} SetLastError(error);}
        return b->Esp!=initialEsp || b->rtnAddr_Pvoid!=initialReturn?X86STRACKBUFFERCHANGE:0;
    }
}
namespace ModelRenderer
{
    void Install()
    {
        if(armed)return;
        if(!Identity()){IDDrawSurface::OutptTxt("[Models] refused: unsupported executable; software preserved");return;}
        outlineFrameCertified=ByteMatch(outlineCallerSite);
        const SingleHook* transportHook=nullptr;
        const SingleHook* tickHook=nullptr;
#if TRANSPORT_ANIMATIONS_ENABLE && !defined(TADR_MODEL_TEST)
        transportHook=TransportAnimations::DrawCallHook();
#endif
#ifndef TADR_MODEL_TEST
        if(GameTickHook* gth=GameTickHook::GetExistingInstance())tickHook=gth->Hook();
#endif
        const bool earlyCertified=ByteMatchWithHook(earlySubjectSite,transportHook) && ByteMatch(earlySubjectReturn) &&
            CodeMatches(0x458810,0x1ab,0x47c25c2414412357ull);
        const bool visibleSweepsCertified=ByteMatchWithHook(inPlayDraw,tickHook) && ByteMatch(sceneSites[1]) &&
            ByteMatch(sceneSites[2]) && CodeMatches(0x45AC20,0x260,0x70155fb8436e9346ull,transportHook);
        const SingleHook* gafDiagnostic=nullptr;
#ifndef TADR_MODEL_TEST
        if(FixTABug)gafDiagnostic=FixTABug->GafFrameDiagnostic();
#endif
        // The engine-limit patches retarget the two pool loads before this
        // span. Use their live registers, certifying the draw loops and helpers.
        const bool effectsCertified=ByteMatch(explosionSpriteSite) &&
            CodeMatches(0x420B41,0x163,0x1c0dd8162c441fbaull) &&
            CodeMatches(0x4B6720,0x2e,0x67f9201dfaef6463ull) &&
            CodeMatches(0x4B7EE0,0x17,0x28e765437e8beefeull,gafDiagnostic);
        unsigned particleCertified=0;
        if(CodeMatches(0x471F90,0x3e,0x4353bf1c495f62bcull) && CodeMatches(0x4B7F30,0x24,0x72671529ebcd5e5dull))
        {
            const bool flare=CodeMatches(0x473590,0x12d,0x5237b8aa65c30552ull);
            const bool fire=CodeMatches(0x474170,0x12d,0x28242c403af2d982ull);
            for(unsigned i=0;i<SpriteFamilyCount;++i)
            {
                const auto& family=spriteFamilies[i];
                DWORD method=0;
                if((i!=0 || flare) && (i!=1 || fire) && Read(reinterpret_cast<const void*>(family.vtable),8,method) &&
                    method==family.site.address && CodeMatches(family.site.address,family.length,family.hash))particleCertified|=1u<<i;
            }
        }
        int level=5;
#ifndef TADR_MODEL_TEST
        level=MyConfig?MyConfig->GetIniInt("ShadingZeroFallbackLevel",5):5;
#endif
        ModelCapture::ZeroShade(static_cast<unsigned>((std::max)(0,(std::min)(31,level))));
        for(const Site& site:bodyCalls)if(!ByteMatch(site)){IDDrawSurface::OutptFmtTxt("[Models] refused: body call differs at %08lX; software preserved",site.address);return;}
        for(const Site& site:sites)if(!ByteMatch(site)){IDDrawSurface::OutptFmtTxt("[Models] refused: existing code differs at %08lX; software preserved",site.address);return;}
        auto installSite=[](const Site& site)
        {
            auto hook=std::make_unique<Hook>();hook->observer=std::make_unique<InlineSingleHook>(site.address,site.size,INLINE_5BYTESLAGGERJMP,Callback);hook->observer->SetParamOfHook(const_cast<Site*>(&site));
            if(!Installed(site,*hook->observer))return false;
            {
                const volatile LONG* gate=(site.kind==SceneVisitFirst || site.kind==SceneVisitSecond)?HardwareFrameBridge::WorldComposeGate():
                    (site.kind==NativeStockDraws::Particles || site.kind==Compose || site.kind==DisplayCopy || site.kind==DisplayCopied || site.kind==SceneInputs ||
                     site.kind>=SimulationStart)?&alwaysObserve:
                    (site.kind==Commit || site.kind==CommitDone || site.kind==Keyed || site.kind==Tinted || site.kind==LightGaf || site.kind==EffectModel || site.kind==SelectionLine || site.kind==ShadowCut || site.kind==ShadowCache || site.kind==EarlySubject)?HardwareFrameBridge::WorldComposeGate():HardwareFrameBridge::DrawCommandGate();
                const void* observer=hook->observer->m_HookRouter_Pproc;
                if(site.kind==Keyed || site.kind==Tinted || site.kind==LightGaf)
                {
                    hook->gafGate=NativeGafDispatch::Create(FastGafPreflight,site.kind,observer,HardwareFrameBridge::WorldComposeGate(),hook->observer->RedirectedOpcodeInStub());
                    if(hook->gafGate)observer=hook->gafGate; // allocation failure retains the old observer
                    hook->gafFastGate=NativeSolidRectDispatch::CreateGafFastGate(HardwareFrameBridge::FastRectGate(),hook->observer->RedirectedOpcodeInStub(),observer,site.kind==LightGaf,site.kind==Keyed?0x004C6882u:0u);
                    if(hook->gafFastGate)observer=hook->gafFastGate;
                }
                else if(site.kind==NativeStockDraws::SolidRect || site.kind==NativeStockDraws::Rect || site.kind==NativeStockDraws::Tile ||
                    site.kind==NativeStockDraws::Font || site.kind==NativeStockDraws::Line || site.kind==QueuedPolygon || site.kind==NativeStockDraws::TexturedQuad ||
                    site.kind==GrayRect || site.kind==DitherRect || site.kind==OpaqueFillRect || site.kind==OpaqueGaf || site.kind==GrayGaf || site.kind==DitherGaf)
                {
                    hook->gafGate=NativeGafDispatch::Create(FastStockPreflight,site.kind,observer,HardwareFrameBridge::DrawCommandGate(),hook->observer->RedirectedOpcodeInStub());
                    if(hook->gafGate)observer=hook->gafGate;
                    if(site.kind==NativeStockDraws::SolidRect || site.kind==NativeStockDraws::Rect || site.kind==GrayRect || site.kind==DitherRect || site.kind==OpaqueFillRect)
                    {
                        hook->rectGate=NativeSolidRectDispatch::Create(HardwareFrameBridge::FastRectGate(),hook->observer->RedirectedOpcodeInStub(),observer,site.kind==NativeStockDraws::SolidRect,site.address==0x004CCDEAu);
                        if(hook->rectGate)observer=hook->rectGate;
                    }
                }
                else if(site.kind>=FlareSprites && site.kind<=UnmaskedSmokeSprites)
                {
                    hook->particleGate=NativeSolidRectDispatch::CreateParticleEmptyGate(HardwareFrameBridge::DrawCommandGate(),HardwareFrameBridge::RetainedCommandGate(),hook->observer->RedirectedOpcodeInStub(),observer);
                    if(hook->particleGate)observer=hook->particleGate;
                }
                hook->gate=NativeDrawGate::CreateReplayGuard(gate,hook->observer->RedirectedOpcodeInStub(),observer,&replaying,site.kind==Tinted,0x459200,0x4597B0,
                    site.kind==ShadowCache?8:0,site.kind==SelectionLine?0x467B07:0,site.kind==SelectionLine?0x467B4B:0,
                    site.kind==Keyed?HardwareFrameBridge::HardwareCursorSkipGate():nullptr,
                    site.kind==Keyed?HardwareFrameBridge::HardwareCursorObserveGate():nullptr);
                if(!hook->gate)return false;
                *reinterpret_cast<DWORD*>(hook->jump+1)=reinterpret_cast<DWORD>(hook->gate)-site.address-5;
                hook->entry=std::make_unique<SingleHook>(site.address,5,INLINE_UNPROTECTEVINMENT,hook->jump);
            }
            const Hook* installed=hook.get();
            hooks.push_back(std::move(hook));
            if(site.kind==Keyed)copyGafHook=installed;
            return true;
        };
        for(const auto& site:sites)
        {
            if(installSite(site))continue;
            copyGafHook=nullptr;while(!hooks.empty())hooks.pop_back();IDDrawSurface::OutptTxt("[Models] hook install failed; software preserved");return;
        }
        bool early=false;
        if(earlyCertified)
        {
#if TRANSPORT_ANIMATIONS_ENABLE && !defined(TADR_MODEL_TEST)
            if(transportHook)
            {
                TransportAnimations::SetDrawTarget(reinterpret_cast<unsigned long>(&EarlySubjectAfterTransport));
                chainedOnTransportAnimations=true;
                early=true;
            }
            else
#endif
            {
#ifndef TADR_MODEL_TEST
                // Patch the 5-byte `call 0x458810` at 0x45AE73 directly so [esp]
                // stays 0x0045AE78 when falling through to 0x458810 (preserving
                // TABugFix's crash-report Unit= lookup without TransportAnimations).
                auto hook=std::make_unique<Hook>();
                hook->jump[0]=0xE8;
                *reinterpret_cast<DWORD*>(hook->jump+1)=
                    reinterpret_cast<DWORD>(&EarlySubjectAfterTransport)-earlySubjectSite.address-5;
                hook->entry=std::make_unique<SingleHook>(earlySubjectSite.address,5,INLINE_UNPROTECTEVINMENT,hook->jump);
                hooks.push_back(std::move(hook));
                early=true;
#else
                early=installSite(earlySubjectSite);
#endif
            }
        }
        directPosePackets=early;
        const bool effects=effectsCertified && installSite(explosionSpriteSite);
        unsigned particles=0;
        for(unsigned i=0;i<SpriteFamilyCount;++i)
            if((particleCertified&(1u<<i)) && installSite(spriteFamilies[i].site))particles|=1u<<i;
        certifiedParticleMethods=particles;
        certifiedBlastMethod=effects;
        const auto simulationHookStart=hooks.size();
        const bool simulation=ByteMatch(simulationCall) &&
            std::all_of(std::begin(simulationSites),std::end(simulationSites),ByteMatch) &&
            std::all_of(std::begin(simulationSites),std::end(simulationSites),installSite);
        if(!simulation)hooks.resize(simulationHookStart);
        HardwareFrameBridge::EnableSimulationTiming(simulation);
        const auto worldTimingHookStart=hooks.size();
        const bool worldTiming=std::all_of(std::begin(worldTimingSites),std::end(worldTimingSites),ByteMatch) &&
            std::all_of(std::begin(worldTimingSites),std::end(worldTimingSites),installSite);
        if(!worldTiming)hooks.resize(worldTimingHookStart);
        const auto firstSweepHook=hooks.size();
        simulationUnitSweeps=simulation && early && visibleSweepsCertified &&
            installSite(sceneSites[1]) && installSite(sceneSites[2]);
        if(!simulationUnitSweeps)hooks.resize(firstSweepHook);
#ifdef TADR_MODEL_TEST
        if(GetFileAttributesA("tdraw-packet.verify")!=INVALID_FILE_ATTRIBUTES)
        {
            const auto first=hooks.size();
            const bool attached=ByteMatch(inPlayDraw) && ByteMatch(sceneSites[0]) &&
                (simulationUnitSweeps || (ByteMatch(sceneSites[1]) && ByteMatch(sceneSites[2]) &&
                    installSite(sceneSites[1]) && installSite(sceneSites[2]))) && installSite(sceneSites[0]);
            if(!attached)hooks.resize(first);
            IDDrawSurface::OutptFmtTxt("[Models] post-simulation scene audit hooks=%u",attached);
        }
#endif
        HardwareFrameBridge::SetSoftwareRecovery(Recover);HardwareFrameBridge::SetSoftwareRegionRecovery(RecoverRegion);HardwareFrameBridge::Configure();
        HardwareFrameBridge::EnableRetailSolidPolygons();InterlockedExchange(&armed,1);
        IDDrawSurface::OutptFmtTxt("[Models] installed (directPosePackets=%u unitSweeps=%u effectBatch=%u particleBatches=%u simTiming=%u worldTiming=%u)",
            directPosePackets,simulationUnitSweeps,effects,particles,simulation,worldTiming);
    }
    void Shutdown()
    {
        OnGameTeardown();
        InterlockedExchange(&armed,0);
#if TRANSPORT_ANIMATIONS_ENABLE && !defined(TADR_MODEL_TEST)
        if(chainedOnTransportAnimations)
        {
            TransportAnimations::SetDrawTarget(0);
            chainedOnTransportAnimations=false;
        }
#endif
        HardwareFrameBridge::Shutdown();copyGafHook=nullptr;while(!hooks.empty())hooks.pop_back();ModelCapture::GameState(false);
    }
    void OnGameTeardown()
    {
        if(!InterlockedCompareExchange(&armed,0,0))return;
        InterlockedExchange(&game,0);InterlockedExchange(&viewportCovered,0);InterlockedExchange(&screenshotCpuFrame,0);GpuModels::ClearRecoveryCache();HardwareFrameBridge::SceneHardware(false);HardwareFrameBridge::GameState(false);
        deferred.clear();outlineMotion.clear();lastOutlineValid=false;lastOutlineMotion.reset();worldMotion.Clear();prepared=static_cast<size_t>(-1);captureReasons.clear();
        pending=nullptr;pendingType[0]=0;shadowBlitSuppressed=false;gameThread=0;
        ResetSceneAudit();sceneAuditAt=0;
        postSimulation.reset();postSimReportAt=0;
        postSimModelUses=postSimSpriteUses=postSimBankDraws=postSimUnitDraws=0;
#ifndef TADR_MODEL_TEST
        FastParticles::ClearAll();
        FastProjectiles::ClearAll();
#endif
        ModelCapture::GameState(false);
    }
    bool HasParticlesHook(){return InterlockedCompareExchange(&armed,0,0)!=0;}
    bool CopyGafHookOriginalBytes(const unsigned char*& origBytes,unsigned long& origLen)
    {
        if(!InterlockedCompareExchange(&armed,0,0) || !copyGafHook || !copyGafHook->entry || !copyGafHook->observer)
            return false;
        const Site* keyedSite=nullptr;
        for(const Site& s:sites)if(s.kind==Keyed){keyedSite=&s;break;}
        if(!keyedSite)return false;
        const auto* live=reinterpret_cast<const BYTE*>(keyedSite->address);
        if(copyGafHook->entry->m_AddrToHook!=live || memcmp(live,copyGafHook->jump,5)!=0 || live[5]!=0x90)
            return false;
        origBytes=keyedSite->bytes;
        origLen=keyedSite->size;
        return true;
    }
    void GameFrame(bool active)
    {
        if(!InterlockedCompareExchange(&armed,0,0))return;
        if(!active)InterlockedExchange(&screenshotCpuFrame,0);
        InterlockedExchange(&game,active?1:0);HardwareFrameBridge::GameState(active);ModelCapture::GameState(active);if(!active)gameThread=0;
        int backend=HardwareFrameBridge::BackendStatus(active);
        const bool screenshotPending=InterlockedCompareExchange(&screenshotCpuFrame,0,0)!=0;
        enabled=ModelOptions::GPU() && backend==1 && !screenshotPending;
        static bool backendWarned=false;
        if(!active || backend>=0 || !ModelOptions::GPU())backendWarned=false;
        if(ModelOptions::GPU() && backend<0)
        {enabled=false;if(!backendWarned){backendWarned=true;IDDrawSurface::OutptTxt("[Models] GPU unavailable in this session: CPU renderer selected; hardware preference preserved");}}
        if(!active || !enabled || !ModelOptions::Smooth())worldMotion.Clear();
        HardwareFrameBridge::SceneHardware(active && enabled && !InterlockedCompareExchange(&viewportCovered,0,0));
    }
    void ViewportCovered(bool covered){InterlockedExchange(&viewportCovered,covered?1:0);if(covered)HardwareFrameBridge::SceneHardware(false);}
    void BeginScreenshotFrame()
    {
        if(!InterlockedCompareExchange(&armed,0,0))return;
        InterlockedExchange(&screenshotCpuFrame,1);
        enabled=false;
        HardwareFrameBridge::SceneHardware(false);
    }
    bool ConsumeScreenshotFrame()
    {
        return InterlockedExchange(&screenshotCpuFrame,0)!=0;
    }
    void FramePresented()
    {
        if(!armed)return;HardwareFrameBridge::FramePresented(!game);deferred.clear();prepared=static_cast<size_t>(-1);LARGE_INTEGER now,frequency;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
#if TDRAW_MODEL_DIAGNOSTIC_LOG && !defined(TADR_MODEL_TEST)
        static int64_t lastPresentedTick=0;static unsigned stallLogs=0;
        if(game && lastPresentedTick && frequency.QuadPart>0)
        {
            const double gapMs=(now.QuadPart-lastPresentedTick)*1000.0/frequency.QuadPart;
            if(gapMs>=250.0 && ++stallLogs<=20)
            {
                unsigned nativeUnits=0,stockUnits=0;HardwareFrameBridge::UnitCounts(nativeUnits,stockUnits);
                IDDrawSurface::OutptFmtTxt("[Models] STALL game-thread gap=%.1fms gpu=%u native=%u stock=%u",gapMs,enabled?1u:0u,nativeUnits,stockUnits);
            }
        }
        lastPresentedTick=game?now.QuadPart:0;
#endif
        if(!fpsStart.QuadPart)fpsStart=now;++fpsFrames;
        if(now.QuadPart-fpsStart.QuadPart>=frequency.QuadPart)
        {fps=fpsFrames*static_cast<double>(frequency.QuadPart)/(now.QuadPart-fpsStart.QuadPart);fpsFrames=0;fpsStart=now;}
#if TDRAW_MODEL_DIAGNOSTIC_LOG
        static int64_t motionReport=0;
        if(game && enabled && now.QuadPart-motionReport>=frequency.QuadPart*5)
        {
            motionReport=now.QuadPart;auto m=worldMotion.Stats();
            auto polygons=NativeStockDraws::PolygonStatistics();IDDrawSurface::OutptFmtTxt("[Models] POLYGON wide=%llu offscreen=%llu conservative=%llu",polygons.wide,polygons.offscreen,polygons.conservative);
            IDDrawSurface::OutptFmtTxt("[Models] MOTION observed=%llu distinct=%llu repeated=%llu gaps=%llu cameraBypasses=%llu",m.observations,m.changes,m.repeats,m.gaps,m.cameraBypasses);
        }
#endif
    }
    const char* StatusText()
    {
#ifdef TADR_MODEL_TEST
        if(!armed || !game)return nullptr;
        static char text[384];unsigned native=0,stock=0;HardwareFrameBridge::UnitCounts(native,stock);
        unsigned units=0,limit=0;char unitText[40]="UNITS --/--";
        if(HudUnitCounts(units,limit))sprintf_s(unitText,"UNITS %u/%u",units,limit);
        double presented=0,worst=0;HardwareFrameBridge::PresentationStats(presented,worst);
#if HARDWARE_RENDERER_ENABLE
        const char* backend="VK";
#else
        const char* backend="GL";
#endif
        if(!enabled)
        {sprintf_s(text,"MODELS %s: CPU | %s | Ctrl+F2 renderer/AA | LOOP FPS %.0f | PRESENT FPS %.0f | WORST %.1fms",backend,unitText,fps,presented,worst);return text;}
        unsigned samples=ModelOptions::Samples();
        sprintf_s(text,"MODELS %s: %s | %s | AA %ux | GPU %u | STOCK %u | CPU SKIP %u | LOOP FPS %.0f | PRESENT FPS %.0f | WORST %.1fms",backend,enabled?"GPU":"CPU",unitText,samples,enabled?native:0,stock,enabled?HardwareFrameBridge::ReplacedCount():0,fps,presented,worst);
        return text;
#else
        return nullptr;
#endif
    }
}
#ifdef TADR_MODEL_TEST
#include "../../tools/model-hook-checks.inl"
#endif

#endif // HARDWARE_RENDERER_ENABLE
