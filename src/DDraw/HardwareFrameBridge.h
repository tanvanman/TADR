#pragma once
#include "config.h"
#include <Windows.h>
#include <vector>
#include "GpuModels.h"
#include "NativeSolidRectDispatch.h"

namespace PostSimulationScene {struct Packet;}

// Experimental presentation module. All published data is owned; the backend
// thread never follows TotalA pointers. NativeWorld replaces eligible unit layers
// in one owned complete frame, retaining original buffers for fallback.
namespace HardwareFrameBridge
{
    struct Vertex { float x,y,z,u,v,shade; };
    struct Triangle { Vertex vertices[3]; int texture; BYTE index; bool shaded; };
    struct Texture { unsigned width,height; BYTE key; std::vector<BYTE> pixels; };
    struct Unit
    {
        struct Attached {std::shared_ptr<const Unit> unit;UnitPose::Vec3 offset;};
        std::vector<Attached> attached;
        uintptr_t identityToken=0; // comparison only, never followed on render thread
        std::shared_ptr<const GpuModels::Instance> skinned;
        unsigned width=0,height=0;
        unsigned rasterScale=4;
        unsigned rasterScaleY=0; // Zero preserves the legacy square sample grid.
        unsigned sourceWidth=0,sourceHeight=0;
        int sourceHotX=0,sourceHotY=0;
        int hotX=0,hotY=0;
        float heightBias=50;
        float textureDetail=1;
        float sharpen=0;
        bool stockSurfaces=true;
        bool hasHeight=true;
        BYTE key=1;
        float opacity=1;
        std::shared_ptr<const std::vector<BYTE>> blend; // owned retail source/destination palette LUT
        DWORD palette[256]={};
        std::shared_ptr<const std::vector<BYTE>> shade;
        const std::vector<BYTE>& Shade() const
        {
            static const std::vector<BYTE> empty;
            return shade?*shade:empty;
        }
        std::vector<BYTE> stockRGBA;
        std::vector<Texture> textures;
        std::vector<Triangle> triangles;
    };
    // Only invoked after the retail probe identity/byte guards passed.
    void Configure();
    // -1=unsupported/unavailable, 0=waiting, 1=observed OpenGL context.
    int BackendStatus(bool active=false);
    void Shutdown();
    // Engine-thread session boundary; GL objects are retired by the render thread.
    void GameState(bool active);
    bool WantsUnit(const char* type,const void* identity);
    bool Publish(Unit&& unit);
    bool RefreshUnit();
    bool HasCandidate();
    const volatile LONG* DrawCommandGate();
    const volatile LONG* RetainedCommandGate();
    const volatile LONG* WorldComposeGate();
    NativeSolidRectDispatch::State* FastRectGate();
    bool TracksPixels(const void* pixels,int pitch);
    // Admission before any replacement layer exists; does not require HasCandidate.
    bool CanCaptureSubject(const void* pixels,int pitch);
    // Stock draw commands exclude their conservative write footprint from our
    // replacement layer. Equal-colour writes are excluded too; no pixel diff.
    void ObserveWrite(const void* pixels,int pitch,const RECT& bounds);
    void ObserveLineWrite(const void* pixels,int pitch,int x0,int y0,int x1,int y1,const RECT* clip=nullptr);
    void ObserveConservativeWrite(const void* pixels,int pitch,const RECT& bounds,bool exclude=true);
    void ObserveDisplayWrite(const RECT* bounds);
    void ObserveDisplayOverwrite(const RECT& bounds);
    void ObserveDisplayKeyedOverwrite(const RECT& bounds,const BYTE* pixels,int pitch,BYTE key);
    bool CanOverwriteDisplay(const void* pixels,unsigned width,unsigned height,int pitch);
    void RejectCandidate(const char* reason);
    void SceneHardware(bool enabled);
    // Placement/background capture on the draw thread. No stock pixel writes.
    void FrameComposing(const void* pixels,unsigned width,unsigned height,int pitch);
    // Game-thread diagnostic subsets: 0=unit snapshot, 1=effect snapshot.
    void RecordCaptureCost(unsigned phase,LONGLONG ticks);
    void RecordEarlySubject(bool admitted,bool dirtyCache,bool poseOnly);
    void FrameLocked(const void* pixels,unsigned width,unsigned height,int pitch);
    void ObserveFrameCopy(const void* destination,unsigned destinationWidth,unsigned destinationHeight,int destinationPitch,
                          const void* source,unsigned sourceWidth,unsigned sourceHeight,int sourcePitch,int x,int y);
    // After the copy: the player sees width x height of that display from (left,top) on, now on another surface.
    void ObserveDisplayCrop(const void* display,const void* pixels,unsigned width,unsigned height,int pitch,int left,int top);
    void BeginSubject(const void* identity);
    void EndSubject();
    void BeginDirectPiece(const void* identity,const void* pixels,int pitch);
    void EndDirectPiece();
    bool OwnDirectPiece();
    bool BeginPreview(Unit&& unit,const void* identity,int x,int y,const RECT& clip,const void* pixels=nullptr,int pitch=0);
    void EndPreview();
    bool CapturePreviewImage(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* source,BYTE key,bool compressed);
    bool CaptureSelectionLine(const void* pixels,int pitch,const RECT& clip,int x0,int y0,int x1,int y1,BYTE color,const DWORD* palette,const std::shared_ptr<const VisualMotion::Track>& motion={},const std::array<float,4>& fractions={});
    bool CaptureSelectionLineRgba(const void* pixels,int pitch,const RECT& clip,int x0,int y0,int x1,int y1,BYTE color,DWORD rgba,const std::shared_ptr<const VisualMotion::Track>& motion={},const std::array<float,4>& fractions={});
    bool CaptureDisplayLine(const void* pixels,int pitch,const RECT& clip,int x0,int y0,int x1,int y1,BYTE color,bool onlyIfOverlapping=false);
    using SoftwareDraw=bool(*)(void* context,BYTE* frame,int pitch);
    void SetSoftwareRecovery(void(*recover)());
    void SetSoftwareRegionRecovery(void(*recover)(const void* identity,const RECT& bounds));
    bool CanReplaceCPU();
    bool OmitRetainedFrameModel();
    bool OmitRetainedWorldSprite(const void* pixels,int pitch);
    bool AdmitReplacement(Unit&& unit,const void* pixels,unsigned width,unsigned height,int pitch,const RECT& clip,int x,int y);
    bool ReplacedPiece();
    bool ReplaySoftware(const void* identity,SoftwareDraw draw,void* context,bool force=false,const RECT* region=nullptr);
    unsigned ReplacedCount();
    void RestoreSoftwareOverlays();
    void RecoverSoftwareLayers();
    bool BeginNano(const void* pixels,int pitch,const RECT& clip,const RECT& bounds,BYTE color);
    bool DrawNano(const void* pixels,int pitch,const RECT& clip,const RECT& bounds,BYTE color);
    struct ParticleDot { SHORT x, y; BYTE color; BYTE pad; };
    void DrawParticleDots(const void* pixels,int pitch,const RECT& clip,const ParticleDot* dots,size_t count);
    DWORD __stdcall WriteStockNano(const DWORD* arguments);
    const volatile LONG* StockNanoCandidateGate();
    void EnableRetailSolidPolygons();
    bool CaptureStockPolygon(const DWORD* args);
    int CaptureOrSkipStockPolygon(const DWORD* args);
    bool CaptureStockTexturedQuad(const DWORD* args);
    int CaptureOrSkipStockTexturedQuad(const DWORD* args);
    bool CaptureStockLine(const DWORD* args);
    int CaptureOrObserveStockLine(const DWORD* args);
    bool CaptureGrayRect(const DWORD* args);
    bool CaptureGraySprite(const DWORD* args);
    bool CaptureDitherRect(const DWORD* args);
    bool CaptureDitherSprite(const DWORD* args);
    void EndNano();
    void ObserveRemappedSpriteWrite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key);
    void ObserveImageWrite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed,bool recoverBackground=false);
    // Capture an existing world GAF in painter order; true replaces its CPU call.
    bool TryCpuWorldSprite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed,int remapRow=-1,bool allowOwnedOverlap=false);
    bool CaptureWorldSprite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,
        const BYTE* data,BYTE key,bool compressed,bool blended,const std::shared_ptr<const std::vector<BYTE>>& blend={},bool beforeSubject=false,bool lighting=false,bool independentLight=false,bool deferTable=false);
    void RecordStockWorldSprite(const void* pixels,int pitch,unsigned width,unsigned height,bool light);
    enum class BattleSpriteMode { Keyed, Blended, Light };
    enum class BattlePass { Explosions, Flashes, Particles, Projectiles };
    struct Sprite;
    struct BattleDraw
    {
        int x,y;
        unsigned width,height;
        const BYTE* data;
        BYTE key;
        bool compressed;
        BattleSpriteMode mode;
        std::shared_ptr<const Sprite> asset;
        std::shared_ptr<const Unit> model;
        bool isLine=false;
        int x1=0,y1=0;
        BYTE lineColor=0;
        std::shared_ptr<const VisualMotion::Track> motion;
        std::shared_ptr<const VisualMotion::Track> tailMotion;
        bool motionShadow=false;
        bool lineBoltLerp=false;
        float lineU0=0.f,lineU1=0.f;
    };
    bool NativeVulkanActive();
    bool IsIntegratedOnlyGpu();
    bool HandleEngineCursorBlit(int hotX,int hotY,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed);
    const volatile LONG* HardwareCursorSkipGate();
    const volatile LONG* HardwareCursorObserveGate();
    void NoteDialogCursor();
    bool OwnBattleSprite(BattleDraw& sprite);
    bool CanCaptureSimulation();
    bool CaptureBattlePass(const void* pixels,int pitch,const RECT& clip,
                                 const std::vector<BattleDraw>& commands,BattlePass pass);
    bool CaptureEffect(Unit&& unit,const void* pixels,int pitch,const RECT& clip,int x,int y,bool shadow=false);
    bool WantsEffect(const void* pixels,int pitch);
    void ObserveBlit(const void* pixels,int width,int height,int pitch,const RECT& clip,
                     int x,int y,unsigned sourceWidth,unsigned sourceHeight,DWORD caller,bool nativeSource=false,
                     int sourceHotX=0,int sourceHotY=0,BYTE sourceKey=1,const BYTE* sourcePixels=nullptr,bool compressed=false);
    void FramePresented(bool stockMenu=false);
#if HARDWARE_RENDERER_ENABLE
    class NativeFrameCommit
    {
    public:
        NativeFrameCommit();
        ~NativeFrameCommit();
        NativeFrameCommit(const NativeFrameCommit&)=delete;
        NativeFrameCommit& operator=(const NativeFrameCommit&)=delete;
    };
#endif
    void FrameCopied();
    void EnableSimulationTiming(bool enabled);
    void NoteSimulationStart(DWORD tick);
    void NoteSimulationEnd(DWORD tick);
    void MarkWorldDrawPhase(unsigned phase);
    void PublishSimulationAudit(std::shared_ptr<const PostSimulationScene::Packet> packet);
    bool PrepareFinalFrame();
    void FinalSurfaceUnavailable(HRESULT result);
    void CaptureFinalFrame(const void* pixels,unsigned width,unsigned height,int pitch);
    const char* WorldStatus();
    bool WorldEnabled();
    void ExternalDisplayWrite();
    bool SurfaceTimingActive();
    void RecordSurfaceCost(unsigned stage,LONGLONG ticks);
    void BeginDisplayLock();
    void EndDisplayLock();
    bool MayOverlap(const void* pixels,int pitch,int left,int top,int right,int bottom);
    bool SkipStockRectangle(unsigned kind,const DWORD* args);
    bool SkipStockFont(const DWORD* args);
    bool FastObserveFont(const DWORD* args);
    bool SkipStockPolygon(unsigned kind,const DWORD* args);
    bool SkipStockLine(const DWORD* args);
    bool FastObserveSolidRect(const DWORD* args);
    bool FastSkipNonOverlappingGaf(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height);
    void RecordEffectBucket(unsigned bucket,LONGLONG ticks);
    void MarkEffectsSubPhase(unsigned sub);
    void CountStockCommand(unsigned kind,bool rejected);
    void NoteWholeClip(const char* reason,DWORD detail);
    void NoteStockGaf(DWORD caller,DWORD path,unsigned width,unsigned height,bool compressed);
    struct DisplayUnlockGuard { ~DisplayUnlockGuard(){EndDisplayLock();} };
    bool StockRaster(const void* identity);
    bool IsNativeUnit(const void* identity);
    void UnitCounts(unsigned& native,unsigned& stock);
    void PresentationStats(double& fps,double& worstMs);
    bool TrackingActive();
    bool ObservingBlits();
    int SmokeTest();
#ifdef TADR_MODEL_TEST
    bool SimulationTimingSmoke();
    bool VerifyPublishedSceneForTest();
    int PerformanceSmokeTest();
    int BenchmarkOrderedEffects(const char* path,bool clustered);
    int ReplayCpuSprites(const char* path);
    int ReplayBurst(const char* path,unsigned target=24000,bool memoryCompare=false);
    int ReplayScene(const char* path,bool r21=false,bool r22=false,bool r23=false,bool r24=false,bool r25=false,bool r26=false,bool r27=false,bool r28=false,bool r29=false,bool r38=false,bool r39=false,bool r46=false);
#endif
    int BackendSmokeTest(const char* path);
#ifdef TADR_GPU_SMOKE
    void BeginCaptureSmoke(const void* pixels,unsigned width,unsigned height,int pitch,const void* identity,bool backendReady=false);
    bool CaptureSmokeReady();
    struct CaptureStats {unsigned models=0,shadows=0,weapons=0,sprites=0,selections=0,cachedSprites=0;size_t spriteBytes=0;};
    CaptureStats CaptureSmokeStats();
    void CaptureSmokeBackend(bool ready);
    void CaptureSmokeNanoBatch(bool enabled);
    void CaptureSmokeByteBudget(size_t bytes);
    void EndCaptureSmoke();
#endif
}
